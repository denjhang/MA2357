/* Optional numbered HPS playback. A terminal zero gate followed by four
   zero bytes collides with the end marker in MA2 13df0 / MA3 0b8b0.
   Work on the private read buffer. Do not export a modified MMF. */
#include "ma_cli_path.h"
#undef MA_ENTRY
#define MA_ENTRY ma23_stock_music_main
#define SMAF_ARCHIVE_CHECK 1
#include "hps.c"
#undef MA_ENTRY
#if defined(_WIN32) && defined(UNICODE)
#define MA_ENTRY wmain
#else
#define MA_ENTRY main
#endif

static uint16_t checksum(const u8 *p, size_t n) {
  unsigned v = 65535;
  for (size_t i = 0; i < n; ++i) {
    v ^= (unsigned)p[i] << 8;
    for (unsigned k = 0; k < 8; ++k)
      v = ((v << 1) ^ (v & 32768 ? 0x1021u : 0u)) & 65535;
  }
  return (uint16_t)(v ^ 65535);
}

/* Walk event boundaries as in 13c10 / 0b6d0. A zero-valued controller,
   a long gate, or bytes beyond an earlier terminator cannot qualify. */
static int terminal_gate(span s) {
  while (s.n) {
    if (atr_var(&s) < 0)
      return 0;
    int status = byte(&s);
    if (status < 0)
      return 0;
    if (!status) {
      int op = byte(&s);
      if (op < 0 || ((op & 48) == 48 && byte(&s) < 0))
        return 0;
    } else if (status == 255) {
      int type = byte(&s);
      if (type == 240) {
        int len = byte(&s);
        const u8 *v;
        if (len < 1 || !take(&s, (size_t)len, &v) || v[len - 1] != 247)
          return 0;
      } else if (type != 0)
        return 0;
    } else {
      if (s.n == 5 && !s.p[0] && !be(s.p + 1))
        return 1;
      if (atr_var(&s) < 0)
        return 0;
    }
  }
  return 0;
}

static void shorten(u8 *p) {
  u32 v = be(p) - 4;
  for (unsigned j = 0; j < 4; ++j)
    p[j] = (u8)(v >> (24 - 8 * j));
}

static int prepare(u8 *data, size_t n, unsigned *track_id, size_t *gate) {
  span input = {data, n}, body, item;
  const u8 *tag;
  if (!chunk(&input, &tag, &body) || memcmp(tag, "MMMD", 4) ||
      (input.n && input.n != 2) || body.n < 2)
    return 0;
  size_t end = n - input.n - 2;
  if (checksum(data, end) != ((unsigned)data[end] << 8 | data[end + 1]))
    return 0;
  body.n -= 2;
  if (!chunk(&body, &tag, &item) || memcmp(tag, "CNTI", 4) ||
      item.n < 5 || item.p[0] || item.p[1] > 1)
    return 0;
  unsigned seen = 0;
  size_t track = 0, score = 0, cut = 0;
  while (body.n) {
    if (!chunk(&body, &tag, &item) || memcmp(tag, "MTR", 3) ||
        tag[3] < 1 || tag[3] > 4 || (seen & (1u << tag[3])))
      return 0;
    unsigned id = tag[3];
    seen |= 1u << id;
    const u8 *head;
    if (!take(&item, 6, &head) || head[0] || head[1])
      return 0;
    int found = 0;
    while (item.n) {
      span part;
      if (!chunk(&item, &tag, &part))
        return 0;
      if (!memcmp(tag, "Mtsu", 4))
        continue;
      /* No cue offsets or external sample references are relocated. */
      if (memcmp(tag, "Mtsq", 4) || found++)
        return 0;
      if (terminal_gate(part)) {
        if (cut)
          return 0;
        track = (size_t)(head - data);
        score = (size_t)(part.p - data);
        cut = score + part.n - 4;
        *track_id = id;
        *gate = part.n - 5;
      }
    }
    if (!found)
      return 0;
  }
  u32 info[3] = {0};
  if (!cut || smaf_parse_check(data, n, info))
    return 0;
  /* Keep every event byte, including the last delay, key and zero gate.
     Both stock timing readers accept EOF in place of a terminator. */
  shorten(data + 4);
  shorten(data + track - 4);
  shorten(data + score - 4);
  memmove(data + cut, data + cut + 4, n - cut - 4);
  uint16_t sum = checksum(data, end - 4);
  data[end - 4] = (u8)(sum >> 8);
  data[end - 3] = (u8)sum;
  return 1;
}

typedef struct {
  FILE *f;
  uint64_t bytes;
} gate_sink;

static int collect(void *ctx, const u8 *block, size_t n) {
  gate_sink *sink = ctx;
  sink->bytes += n;
  return !sink->f || fwrite(block, 1, n, sink->f) == n;
}

int MA_ENTRY(int argc, ma_path_char **argv) {
  int model = argc > 1 && !ma_option_cmp(argv[1], "--ma3") ? 3 : 2;
  int i = model == 3 ? 2 : 1;
  int check = argc > i && !ma_option_cmp(argv[i], "--check");
  if (argc != i + 2 || argv[i + check][0] == '-' ||
      (!check && argv[i + 1][0] == '-')) {
    fprintf(stderr, "usage: ma23gate [--ma3] INPUT OUTPUT.wav\n"
                    "       ma23gate [--ma3] --check INPUT\n");
    return 2;
  }
  FILE *in = ma_input(argv[i + check]);
  u8 *data = NULL;
  gate_sink sink = {0};
  u32 info[8] = {0};
  int ok = 0;
  unsigned id = 0;
  size_t gate = 0;
  const char *status = "input_error";
  if (!in || fseek(in, 0, SEEK_END))
    goto done;
  long size = ftell(in);
  if (size < 25 || size > 16777216 || fseek(in, 0, SEEK_SET))
    goto done;
  size_t n = (size_t)size;
  data = malloc(n);
  if (!data || fread(data, 1, n, in) != n || fgetc(in) != EOF || ferror(in))
    goto done;
  status = "not_applicable";
  if (!prepare(data, n, &id, &gate))
    goto done;
  if (!check && !(sink.f = ma_cli_output(argv[i + 1], 1))) {
    status = "output_error";
    goto done;
  }
  status = "incomplete";
  if (smaf_render_check(data, n - 4, model, collect, &sink, info) != 1 ||
      !info[0] || !info[1] || info[2] || !info[3] ||
      sink.bytes != 44 + (uint64_t)info[0] * 4)
    goto done;
  ok = 1;
  status = "terminal_gate";
done:
  if (in)
    fclose(in);
  if (sink.f) {
    if (fclose(sink.f)) {
      ok = 0;
      status = "output_error";
    }
    if (!ok && ma_path_remove(argv[i + 1]))
      ma_path_error(argv[i + 1]);
  }
  free(data);
  printf("status=%s model=%d track=%u gate_offset=%zu frames=%" PRIu32
         " peak=%" PRIu32 " skipped=%" PRIu32 " notes=%" PRIu32
         " strict_credit=0\n", status, model, id, gate, info[0], info[1],
         info[2], info[3]);
  return !ok;
}
