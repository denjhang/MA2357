/* Standalone MA1 model. No converter, ROM table or later-model DLL required. */
#include "ma1.h"
#include "ma_cli_path.h"
#include <stdlib.h>
#include <string.h>
#include <fenv.h>

typedef struct {
  FILE *file;
  uint32_t frames;
} output;

static void le32(uint8_t *p, uint32_t x) {
  for (unsigned i = 0; i < 4; ++i)
    p[i] = (uint8_t)(x >> (i * 8));
}

static int write_pcm(void *ctx, const int16_t *pcm, unsigned frames) {
  output *out = ctx;
  uint8_t buf[1024];
  if (frames > sizeof buf / 2 || frames > (UINT32_MAX - 36) / 2 - out->frames)
    return 0;
  for (unsigned i = 0; i < frames; ++i) {
    buf[2*i] = (uint8_t)pcm[i];
    buf[2*i+1] = (uint8_t)((uint16_t)pcm[i] >> 8);
  }
  out->frames += frames;
  return fwrite(buf, 2, frames, out->file) == frames;
}

/* Read SSC-MA1 1.21 as data only. The caller may also supply just the
   128 records at file offset 0x561fc. No program is executed or installed. */
static int read_ssc(const ma_path_char *name, uint8_t table[MA1_SSC_SIZE]) {
  FILE *f = ma_input(name);
  if (!f) {
    ma_path_error(name);
    return 0;
  }
  long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
  int ok = (n == MA1_SSC_SIZE || n == 401408) &&
           !fseek(f, n == MA1_SSC_SIZE ? 0 : 0x561fc, SEEK_SET) &&
           fread(table, 1, MA1_SSC_SIZE, f) == MA1_SSC_SIZE;
  if (fclose(f) || !ok)
    return 0;
  /* CRC-32 identifies this bank version and catches damaged records. */
  uint32_t crc = UINT32_MAX;
  for (size_t i = 0; i < MA1_SSC_SIZE; ++i) {
    crc ^= table[i];
    for (unsigned j = 0; j < 8; ++j)
      crc = (crc >> 1) ^ ((crc & 1) ? UINT32_C(0xedb88320) : 0);
  }
  return (crc ^ UINT32_MAX) == UINT32_C(0x1abbbca9);
}

static uint32_t chunk_size(const uint8_t *p) {
  return ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) |
         ((uint32_t)p[6] << 8) | p[7];
}

/* The opt-in bank accepts only complete, distinct SSC offset records.
   The legacy reader for self-contained files remains backwards compatible. */
static int ssc_cues(const uint8_t *p, size_t size) {
  unsigned seen = 0;
  if (!size || size % 8)
    return 0;
  while (size) {
    unsigned flag = !memcmp(p, "st:", 3) ? 1u :
                    !memcmp(p, "sp:", 3) ? 2u : 0u;
    if (!flag || (seen & flag) || p[7] != ',')
      return 0;
    seen |= flag;
    p += 8;
    size -= 8;
  }
  return 1;
}

/* Only a complete, single legacy MTR0 without setup may request a
   substitute bank. A malformed or partially populated Mtsu stays an error. */
static int missing_setup(const uint8_t *p, size_t size) {
  if (size < 10 || memcmp(p, "MMMD", 4) || chunk_size(p) != size - 8)
    return 0;
  uint16_t crc = 0xffff;
  for (size_t i = 0; i < size - 2; ++i) {
    crc ^= (uint16_t)p[i] << 8;
    for (unsigned j = 0; j < 8; ++j)
      crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
  }
  crc ^= 0xffff;
  if (p[size - 2] != (crc >> 8) || p[size - 1] != (crc & 255))
    return 0;
  p += 8;
  size -= 10;
  int info = 0, score = 0;
  while (size) {
    if (size < 8 || chunk_size(p) > size - 8)
      return 0;
    size_t n = chunk_size(p);
    if (!memcmp(p, "CNTI", 4)) {
      if (info || score || n != 5 || memcmp(p + 8, "\0\0\0\0\0", 5))
        return 0;
      info = 1;
    } else if (!memcmp(p, "MTR\0", 4)) {
      if (!info || score || n < 6 || p[8] || p[9])
        return 0;
      const uint8_t *part = p + 14;
      size_t left = n - 6;
      int cue = 0;
      while (left) {
        if (left < 8 || chunk_size(part) > left - 8)
          return 0;
        size_t bytes = 8u + (size_t)chunk_size(part);
        if (!score && !memcmp(part, "Mtsq", 4) && bytes > 8)
          score = 1;
        else if (!cue && !memcmp(part, "MspI", 4) &&
                 ssc_cues(part + 8, bytes - 8))
          cue = 1;
        else
          return 0;
        part += bytes;
        left -= bytes;
      }
      if (!score)
        return 0;
    } else
      return 0;
    p += 8 + n;
    size -= 8 + n;
  }
  return info && score;
}

static int convert(FILE *src, const ma_path_char *name, int tone_octave, int damp,
                   const uint8_t *ssc) {
  if (fseek(src, 0, SEEK_END))
    return 0;
  long length = ftell(src);
  if (length <= 0 || (long)(size_t)length != length || fseek(src, 0, SEEK_SET))
    return 0;
  size_t size = (size_t)length;
  uint8_t *data = malloc(size);
  if (!data)
    return 0;
  unsigned notes = 0;
  int loaded = fread(data, 1, size, src) == size;
  int valid = loaded && ma1_mmf_model(data, size, 48000, NULL, NULL, &notes,
                                      NULL, 0, tone_octave, damp);
  const uint8_t *bank = NULL;
  size_t bytes = 0;
  if (loaded && !valid && ssc && missing_setup(data, size)) {
    bank = ssc;
    bytes = MA1_SSC_SIZE;
    notes = 0;
    valid = ma1_mmf_model(data, size, 48000, NULL, NULL, &notes,
                          bank, bytes, tone_octave, damp);
  }
  if (!valid) {
    fprintf(stderr, "Unsupported or incomplete MA1 score\n");
    free(data);
    return 0;
  }
  output out = {ma_cli_output(name, 1), 0};
  if (!out.file) {
    ma_path_error(name);
    free(data);
    return 0;
  }
  uint8_t header[44] = "RIFF....WAVEfmt ";
  le32(header + 16, 16);
  header[20] = header[22] = 1;
  le32(header + 24, 48000);
  le32(header + 28, 96000);
  header[32] = 2;
  header[34] = 16;
  header[36] = 'd';
  header[37] = 'a';
  header[38] = 't';
  header[39] = 'a';
  int ok = fwrite(header, 1, sizeof header, out.file) == sizeof header &&
           ma1_mmf_model(data, size, 48000, write_pcm, &out, &notes,
                         bank, bytes, tone_octave, damp) && out.frames;
  free(data);
  le32(header + 4, 36 + 2*out.frames);
  le32(header + 40, 2*out.frames);
  ok = ok && !fseek(out.file, 0, SEEK_SET) &&
       fwrite(header, 1, sizeof header, out.file) == sizeof header;
  if (fclose(out.file) || !ok) {
    ma_path_remove(name);
    return 0;
  }
  printf("MA1 notes=%u frames=%lu rate=48000%s\n", notes, (unsigned long)out.frames,
         bank ? " ssc_fallback=1" : "");
  return 1;
}

int MA_ENTRY(int argc, ma_path_char **argv) {
#ifdef FE_PC53_ENV
  /* Match the double precision used by the MA1 baseline host. Extended
     intermediates in MinGW math routines change high-feedback patches. */
  if (fesetenv(FE_PC53_ENV))
    return 1;
#endif
  int tone_octave = 0, damp = 0;
  const ma_path_char *ssc_path = NULL;
  while (argc > 1) {
    if (!tone_octave && !ma_option_cmp(argv[1], "--tone-octave"))
      tone_octave = 1;
    else if (!damp && !ma_option_cmp(argv[1], "--damp-rekey"))
      damp = 1;
    else if (!ssc_path && argc > 2 && !ma_option_cmp(argv[1], "--ssc")) {
      ssc_path = argv[2];
      ++argv;
      --argc;
    }
    else
      break;
    ++argv;
    --argc;
  }
  if (argc != 3) {
    fprintf(stderr, "Usage: ma1render [--tone-octave] [--damp-rekey] [--ssc FILE] input.mmf output.wav\n");
    return 2;
  }
  uint8_t ssc[MA1_SSC_SIZE];
  if (ssc_path && !read_ssc(ssc_path, ssc)) {
    fprintf(stderr, "Expected SSC-MA1 1.21 or its 1664-byte instrument bank\n");
    return 1;
  }
  FILE *src = ma_input(argv[1]);
  if (!src) {
    ma_path_error(argv[1]);
    return 1;
  }
  int ok = convert(src, argv[2], tone_octave, damp, ssc_path ? ssc : NULL);
  fclose(src);
  return ok ? 0 : 1;
}
