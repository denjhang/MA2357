/* A single C11 player for the library. Keep the existing exclusive WAV
   writer and explicit Phrase validation switch. Verification can read a
   member on stdin and send signed little-endian PCM to a caller without
   making a second copy of either file. */
#include "ma_cli_path.h"
#include "ma_phrase_render.h"
#include <inttypes.h>
#undef MA_ENTRY
#define MA_ENTRY ma123_file_main
#include "ma123play.c"
#undef MA_ENTRY
#ifdef MA1_LOCAL_BANK
#include "ma1_library.c"
#else
#define MA_ENTRY ma1_main
#include "ma1render.c"
#undef MA_ENTRY
/* The public CLI uses the embedded setup unless the caller supplies a
   validated external instrument table. Only one input is handled per run. */
static const uint8_t *ma1_local_bank;
#endif

#if defined(_WIN32) && defined(UNICODE)
#define MA_ENTRY wmain
#else
#define MA_ENTRY main
#endif

typedef int (*wav_sink586)(void *, const uint8_t *, size_t);
int smaf_render_check(const uint8_t *, size_t, int, wav_sink586, void *, uint32_t [8]);

typedef struct {
  FILE *pipe;
  uint32_t frames, peak, skipped, notes, extended, triggers;
  unsigned channels, ssc, header;
} measurement;

static int samples(void *ctx, const int16_t *pcm, unsigned frames) {
  measurement *s = ctx;
  if (!pcm || frames > UINT32_MAX - s->frames)
    return 0;
  while (frames) {
    uint8_t bytes[2048];
    unsigned n = frames < 512 ? frames : 512;
    unsigned count = n * s->channels;
    for (unsigned i = 0; i < count; ++i) {
      int32_t v = *pcm++;
      uint32_t mag = (uint32_t)(v < 0 ? -v : v);
      if (mag > s->peak)
        s->peak = mag;
      bytes[2*i] = (uint8_t)v;
      bytes[2*i+1] = (uint8_t)((uint16_t)v >> 8);
    }
    if (s->pipe && fwrite(bytes, 2, count, s->pipe) != count)
      return 0;
    s->frames += n;
    frames -= n;
  }
  return 1;
}

static int stereo_bytes(void *ctx, const uint8_t *data, size_t n) {
  measurement *s = ctx;
  if (!s->header) {
    if (n != 44 || memcmp(data, "RIFF", 4) ||
        memcmp(data + 8, "WAVEfmt ", 8) || memcmp(data + 36, "data", 4))
      return 0;
    s->header = 1;
    return 1;
  }
  if (n % 4 || n / 4 > UINT32_MAX - s->frames)
    return 0;
  if (s->pipe && fwrite(data, 1, n, s->pipe) != n)
    return 0;
  s->frames += (uint32_t)(n / 4);
  return 1;
}

/* Return -1 for an incomplete render, 0 for parser refusal and 1 for a
   complete timeline. A successful render can still be skipped or silent. */
static int stream_ma1(const uint8_t *b, size_t n, measurement *s) {
#ifdef FE_PC53_ENV
  if (fesetenv(FE_PC53_ENV))
    return -1;
#endif
  unsigned notes = 0;
  const uint8_t *bank = NULL;
  size_t bytes = 0;
  if (!ma1_mmf_model(b, n, 48000, NULL, NULL, &notes, NULL, 0, 0, 0)) {
    if (!missing_setup(b, n))
      return 0;
#ifndef MA1_LOCAL_BANK
    if (!ma1_local_bank)
      return 0;
#endif
    bank = ma1_local_bank;
    bytes = MA1_SSC_SIZE;
    notes = 0;
    if (!ma1_mmf_model(b, n, 48000, NULL, NULL, &notes, bank, bytes, 0, 0))
      return 0;
    s->ssc = 1;
  }
  if (!ma1_mmf_model(b, n, 48000, samples, s, &notes, bank, bytes, 0, 0) || !s->frames)
    return -1;
  s->notes = notes;
  return 1;
}

static int stream_phrase(const uint8_t *b, size_t n, unsigned m, int unchecked,
                         measurement *s) {
  ma_phrase p = {0};
  ma_phrase_result stats = {0};
  if (n < 25 || ma_phrase_load(b, n, 0, !unchecked, &p))
    return 0;
  uint64_t limit = (uint64_t)p.ticks * (m == 3 ? 960u : 882u);
  if (!limit || limit > (UINT32_MAX - 36u) / 4u ||
      !ma_phrase_render(&p, m, samples, s, &stats) ||
      s->frames != stats.frames || s->frames != limit)
    return -1;
  s->peak = stats.peak;
  s->skipped = stats.skipped;
  s->notes = stats.notes;
  s->extended = stats.extended;
  return 1;
}

static int stream_music(const uint8_t *b, size_t n, int m, measurement *s) {
  uint32_t info[8] = {0};
  int rc = smaf_render_check(b, n, m, stereo_bytes, s, info);
  if (rc != 1)
    return rc;
  if (!s->header || s->frames != info[0])
    return -1;
  s->peak = info[1];
  s->skipped = info[2];
  s->notes = info[3];
  s->triggers = info[4];
  s->extended = info[5];
  return 1;
}

static uint8_t *load_input(const ma_path_char *path, size_t *out_n) {
  int from_pipe = !ma_option_cmp(path, "-");
  FILE *f = from_pipe ? stdin : ma_input(path);
  if (!f)
    return NULL;
#if defined(_WIN32)
  if (from_pipe && (_isatty(_fileno(stdin)) || _setmode(_fileno(stdin), _O_BINARY) == -1))
    return NULL;
#endif
  size_t used = 0, cap = 4096, limit = 16777216;
  uint8_t *b = malloc(cap);
  int ok = 0;
  while (b) {
    size_t got = fread(b + used, 1, cap - used, f);
    used += got;
    if (ferror(f))
      break;
    if (feof(f)) {
      ok = 1;
      break;
    }
    if (!got)
      break;
    if (used == cap) {
      if (cap == limit) {
        ok = fgetc(f) == EOF && !ferror(f);
        break;
      }
      cap *= 2;
      uint8_t *larger = realloc(b, cap);
      if (!larger)
        break;
      b = larger;
    }
  }
  if (!from_pipe && fclose(f))
    ok = 0;
  if (!ok) {
    free(b);
    return NULL;
  }
  *out_n = used;
  return b;
}

static int verify_file(const ma_path_char *input, unsigned m, int unchecked, int raw) {
  FILE *log = raw ? stderr : stdout;
  measurement s = {0};
  s.channels = m == 1 ? 1u : 2u;
  if (raw) {
#if defined(_WIN32)
    if (_isatty(_fileno(stdout)) || _setmode(_fileno(stdout), _O_BINARY) == -1) {
      fputs("PCM output needs a binary pipe.\n", stderr);
      return 1;
    }
#endif
    s.pipe = stdout;
  }
  size_t n = 0;
  uint8_t *b = load_input(input, &n);
  if (!b) {
    fprintf(log, "status=input_error model=%u\n", m);
    return 1;
  }
  int phrase = m != 1 && (unchecked || (n >= 18 && !memcmp(b, "MMMD", 4) &&
               !memcmp(b + 8, "CNTI", 4) && b[16] == 0 && b[17] == 0xf0));
  int rc = m == 1 ? stream_ma1(b, n, &s) :
           phrase ? stream_phrase(b, n, m, unchecked, &s) : stream_music(b, n, (int)m, &s);
  free(b);
  if (raw && fflush(stdout))
    rc = -1;
  int code = rc < 1 ? 1 : !s.peak ? 4 : s.skipped ? 3 : 0;
  const char *status = rc < 0 ? "render_error" : !rc ? "reject" :
                       code == 4 ? "silent" : code == 3 ? "skipped" : "audio";
  fprintf(log, "status=%s model=%u route=%s unchecked=%d rendered=%d rate=%u "
          "channels=%u frames=%" PRIu32 " peak=%" PRIu32 " notes=%" PRIu32
          " pcm=%" PRIu32 " extended=%" PRIu32 " skipped=%" PRIu32
          " ssc_fallback=%u\n", status, m, m == 1 ? "ma1" : phrase ? "phrase" : "music",
          unchecked, rc == 1, m == 2 ? 44100u : 48000u, s.channels,
          s.frames, s.peak, s.notes, s.triggers, s.extended, s.skipped, s.ssc);
  return code;
}

int MA_ENTRY(int argc, ma_path_char **argv) {
  int mode = 0, bad = 0, unchecked = 0, i = 1;
  unsigned model = 0;
#ifndef MA1_LOCAL_BANK
  const ma_path_char *ssc_path = NULL;
  uint8_t table[MA1_SSC_SIZE];
#endif
  for (; i < argc && argv[i][0] == '-'; ++i) {
    const ma_path_char *a = argv[i];
    if (!ma_option_cmp(a, "--")) {
      ++i;
      break;
    }
    if (!ma_option_cmp(a, "-"))
      break;
    if (!mode && !ma_option_cmp(a, "--check"))
      mode = 1;
    else if (!mode && !ma_option_cmp(a, "--pcm"))
      mode = 2;
    else if (!unchecked && !ma_option_cmp(a, "--unchecked"))
      unchecked = 1;
    else if (!model && !ma_option_cmp(a, "--ma1"))
      model = 1;
    else if (!model && !ma_option_cmp(a, "--ma2"))
      model = 2;
    else if (!model && !ma_option_cmp(a, "--ma3"))
      model = 3;
#ifndef MA1_LOCAL_BANK
    else if (!ssc_path && i + 1 < argc && !ma_option_cmp(a, "--ssc"))
      ssc_path = argv[++i];
#endif
    else
      bad = 1;
  }
  if (!mode && argc > 1)
    return ma123_file_main(argc, argv);
#ifndef MA1_LOCAL_BANK
  if (ssc_path && model != 1)
    bad = 1;
#endif
  if (!mode || bad || (model == 1 && unchecked) || argc - i != 1 || !argv[i][0]) {
    fputs("ma123 [--ma1|--ma2|--ma3] INPUT NEW.wav\n"
          "ma123 [--ma1|--ma2|--ma3] [--check|--pcm] INPUT\n"
          "Use - for a binary input pipe in verification mode. Default MA2.\n"
          "Only --unchecked selects the unchecked MA2/3 Phrase route.\n", stderr);
    return 2;
  }
#ifndef MA1_LOCAL_BANK
  if (ssc_path) {
    if (!read_ssc(ssc_path, table)) {
      fputs("Expected SSC-MA1 1.21 or its 1664-byte instrument bank\n", stderr);
      return 1;
    }
    ma1_local_bank = table;
  }
#endif
  return verify_file(argv[i], model ? model : 2, unchecked, mode == 2);
}
