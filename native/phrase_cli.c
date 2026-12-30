/* Standalone single-slot Phrase player. Never overwrite an existing path. */
#include "ma_cli_path.h"
#include "ma_phrase_render.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  FILE *file;
  uint32_t limit, written;
  int io_error;
} wav_sink;

static void le32(uint8_t *out, uint32_t value) {
  for (unsigned i = 0; i < 4; i++)
    out[i] = (uint8_t)(value >> (8u * i));
}

static int header(wav_sink *wav, uint32_t rate) {
  uint8_t h[44] = "RIFF....WAVEfmt ";
  le32(h + 4, 36u + 4u * wav->limit);
  le32(h + 16, 16);
  h[20] = 1;
  h[22] = 2;
  le32(h + 24, rate);
  le32(h + 28, 4u * rate);
  h[32] = 4;
  h[34] = 16;
  memcpy(h + 36, "data", 4);
  le32(h + 40, 4u * wav->limit);
  return fwrite(h, 1, sizeof h, wav->file) == sizeof h;
}

static int output(void *ctx, const int16_t *stereo, unsigned frames) {
  wav_sink *wav = ctx;
  uint8_t buf[512 * 4];
  if (!stereo || !frames || frames > wav->limit - wav->written)
    return 0;
  while (frames) {
    unsigned n = frames > 512 ? 512 : frames;
    for (unsigned i = 0; i < 2 * n; i++) {
      uint16_t sample = (uint16_t)*stereo++;
      buf[2 * i] = (uint8_t)sample;
      buf[2 * i + 1] = (uint8_t)(sample >> 8);
    }
    if (fwrite(buf, 4, n, wav->file) != n) {
      wav->io_error = 1;
      return 0;
    }
    wav->written += n;
    frames -= n;
  }
  return 1;
}

static int play(const ma_path_char *src, const ma_path_char *dest, unsigned model, int check) {
  const uint32_t rate = model == 3 ? 48000u : 44100u;
  ma_phrase phrase = {0};
  ma_phrase_result stats = {0};
  wav_sink wav = {0};
  const char *status = "input_error";
  uint8_t *data = NULL;
  int rc = 1;
  FILE *f = ma_input(src);
  if (!f) {
    ma_path_error(src);
    goto done;
  }
  if (fseek(f, 0, SEEK_END))
    goto done;
  long length = ftell(f);
  if (length < 0 || (uintmax_t)length > UINT32_MAX ||
      (uintmax_t)length > SIZE_MAX || fseek(f, 0, SEEK_SET))
    goto done;
  size_t size = (size_t)length;
  if (size < 25) {
    status = "reject";
    goto done;
  }
  data = malloc(size);
  if (!data || fread(data, 1, size, f) != size || fgetc(f) != EOF || ferror(f))
    goto done;
  int failed = fclose(f);
  f = NULL;
  if (failed)
    goto done;
  status = "reject";
  if (ma_phrase_load(data, size, 0, check, &phrase) != 0)
    goto done;
  status = "size_error";
  uint64_t expected = (uint64_t)phrase.ticks * (rate / 50u);
  if (!expected || expected > (UINT32_MAX - 36u) / 4u)
    goto done;
  wav.limit = (uint32_t)expected;
  status = "output_error";
  wav.file = ma_cli_output(dest, 1);
  if (!wav.file) {
    ma_path_error(dest);
    goto done;
  }
  if (!header(&wav, rate))
    goto done;
  status = "render_error";
  if (!ma_phrase_render(&phrase, model, output, &wav, &stats) ||
      wav.written != wav.limit || stats.frames != wav.written)
    goto done;
  rc = stats.skipped ? 3 : stats.peak ? 0 : 4;
  status = rc == 3 ? "skipped" : rc == 4 ? "silent" : "audio";
done:
  if (f)
    fclose(f);
  if (wav.file) {
    if (fclose(wav.file) || wav.io_error) {
      status = "output_error";
      rc = 1;
    }
    if (rc == 1 && ma_path_remove(dest))
      ma_path_error(dest);
  }
  free(data);
  printf("status=%s model=%u slot=0 check=%d unchecked=%d rate=%" PRIu32
         " milliseconds=%" PRIu32 " ticks=%" PRIu32 " events=%" PRIu32
         " frames=%" PRIu32 " peak=%" PRIu32 " notes=%" PRIu32
         " extended=%" PRIu32 " skipped=%" PRIu32 " legato=%" PRIu32
         " strict_credit=0\n",
         status, model, check, !check, rate, phrase.length_ms, phrase.ticks,
         phrase.event_count, stats.frames, stats.peak, stats.notes, stats.extended,
         stats.skipped, stats.legato);
  return rc;
}

int MA_ENTRY(int argc, ma_path_char **argv) {
  unsigned model = 2;
  int check = 1, i = 1;
  while (i < argc && argv[i][0] == '-') {
    if (!ma_option_cmp(argv[i], "--")) {
      ++i;
      break;
    }
    if (model == 2 && !ma_option_cmp(argv[i], "--ma3"))
      model = 3;
    else if (check && !ma_option_cmp(argv[i], "--unchecked"))
      check = 0;
    else
      goto usage;
    ++i;
  }
  if (argc - i != 2 || !argv[i][0] || !argv[i + 1][0] ||
      (argv[i + 1][0] == '-' && (i == 1 || ma_option_cmp(argv[i - 1], "--"))))
    goto usage;
  return play(argv[i], argv[i + 1], model, check);
usage:
  fprintf(stderr,
          "Usage: ma23phrase.exe [--ma3] [--unchecked] [--] input output.wav\n"
          "Default: MA2, slot 0, strict validation. --unchecked disables CRC, CNTI"
          " and MMMG header checks.\n"
          "Exit 0 audio, 1 error, 2 usage, 3 skipped, 4 silent.\n");
  return 2;
}
