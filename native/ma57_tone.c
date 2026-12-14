#include "ma57_tone.h"
#include "ma7_tables.h"
#include <string.h>
/* Shared numeric tables. Unused tables are eliminated at compile time. */
#include "tables.inc"

static int16_t cycle(const int16_t *v, unsigned j) {
  int a = v[(j & 256) ? 255 - (j & 255) : j & 255];
  return j & 512 ? -a : a;
}
void ma57_init_waves(ma57_waves *w, int model) {
  memcpy(w->wave, t_rom, sizeof w->wave);
  if (model != 7)
    return;
  for (unsigned j = 0; j < 1024; j++) {
    w->wave[7][j] = j < 512 ? curve[j] : -curve[1023 - j];
    for (unsigned i = 0; i <= 8; i += 8) {
      const int16_t *q = i ? boosted : quarter;
      int a = cycle(q, j), b = cycle(q, j * 2);
      w->wave[i][j] = a;
      w->wave[i + 1][j] = j < 512 ? a : 0;
      w->wave[i + 2][j] = a < 0 ? -a : a;
      w->wave[i + 3][j] = j & 256 ? 0 : w->wave[i + 2][j];
      w->wave[i + 4][j] = j < 512 ? b : 0;
      w->wave[i + 5][j] = j < 512 ? (b < 0 ? -b : b) : 0;
    }
  }
}

int ma57_load_fm(ma57_tone *t, const uint8_t *v, size_t n, int format) {
  uint8_t patch[81] = {0};
  memset(t, 0, sizeof *t);
  if (format == 8) {
    uint8_t *x = t->patch7;
    if (!ma7_patch(x, v, n, 0, 0))
      return 0;
    t->extended = 1;
    patch[0] = x[0];
    patch[1] = x[1];
    patch[2] = x[3];
    patch[3] = x[4];
    patch[4] = x[5];
    for (unsigned i = 0; i < 4; i++) {
      const uint8_t *o = x + 8 + 24 * i;
      uint8_t *p = patch + 5 + 19 * i;
      p[0] = o[6] >> 1;
      memcpy(p + 1, o, 4);
      p[5] = o[7] >> 1;
      p[6] = o[5] >> 1;
      p[7] = o[4] >> 1;
      memcpy(p + 8, o + 8, 11);
    }
    v = patch;
    n = 81;
  } else if (format == 7) {
    if (ma2_unpack_fm(patch, v, n))
      return 0;
    v = patch;
    n = 81;
  }
  return ma2_voice(&t->control, v, n) == 0;
}
static uint32_t get32(const uint8_t *p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}
static unsigned rate(unsigned x, unsigned key) {
  unsigned i = x ? 2 * x + key : 0;
  return i > 63 ? 63 : i;
}

/* Preview control path. Keep the envelope and feedback in the new kernel,
   and use the previous pitch/level control model for unverified parameters. */
void ma57_mix_fm(ma57_tone *t, const ma57_waves *waves, int model, int32_t *l,
                 int32_t *r, unsigned n) {
  if (n > 64 || !n)
    return;
  ma7_fm *f = &t->fm;
  uint8_t *s = t->control.v;
  if (!s[4])
    return;
  unsigned flags = s[0];
  ma3_tick(&t->control, n);
  if (flags & 2)
    memset(f->history, 0, sizeof f->history);
  f->volume = 32768;
  f->send[0] = get32(s + 408);
  f->send[1] = get32(s + 412);
  for (int i = 0; i < 2; i++)
    f->feedback[i] = get32(s + 372 + 4 * i);
  for (int i = 0; i < s[4]; i++) {
    const uint8_t *v = s + 28 + 84 * i;
    ma7_operator *op = f->op + i;
    op->wave = waves->wave[v[17] & 31];
    op->step = get32(v + 80);
    op->gain = get32(v + 76);
    op->hold = v[74];
    op->threshold = get32(v + 64);
    if (flags & 2) {
      op->level = 0;
      op->stage = MA7_KEY_ON;
    } else if ((flags & 4) && op->stage && !v[15])
      op->stage = MA7_RELEASE;
    if (t->extended) {
      const uint8_t *raw = t->patch7 + 8 + i * 24;
      unsigned k = v[8] ? s[400] : s[400] >> 2;
      op->attack = attack7[rate(raw[4], k)];
      op->decay = t_decay3[rate(raw[5], k)];
      op->sustain = t_decay3[rate(raw[6], k)];
      op->release = t_decay3[rate(raw[7], k)];
      op->mask = raw[19];
    } else {
      op->attack = get32(v + 48);
      op->decay = get32(v + 52);
      op->sustain = get32(v + 56);
      op->release = get32(v + 60);
    }
  }
  if (model == 5)
    ma5_fm_run(f, s[9], NULL, l, r, n, 0);
  else {
    int32_t amp[64], a[64], b[64], fx[64];
    for (unsigned j = 0; j < n; j++)
      amp[j] = 32768;
    if (ma7_fm_run(f, s[9], 0, amp, a, b, fx, n))
      for (unsigned j = 0; j < n; j++) {
        l[j] += a[j];
        r[j] += b[j];
      }
  }
}

/* Steady targets of the MA5 channel ramps and per-slot attenuator. */
void ma5_gain(uint32_t out[2], unsigned level, unsigned velocity, unsigned pan,
              unsigned fixed, unsigned index, unsigned bypass) {
  static const unsigned short channel[32] = {
      0,     131,   245,   458,   733,   1076,  1487,  1958,
      2497,  3099,  3763,  4497,  5287,  6150,  7076,  8098,
      9119,  10269, 11439, 12743, 14043, 15393, 16872, 18393,
      19944, 21626, 23323, 25153, 26982, 28787, 30879, 32768};
  static const unsigned short left[32] = {
      32768, 32768, 32591, 32416, 32068, 31723, 31214, 30713,
      30057, 29257, 28478, 27570, 26548, 25564, 24352, 23197,
      23197, 21979, 20712, 19309, 17903, 16422, 14902, 13377,
      11752, 10159, 8501,  6814,  5146,  3433,  1720,  0};
  unsigned v = t_gain[t_att[(velocity & 124) | 3]];
  unsigned a = (v * channel[(level & 127) >> 2]) >> 15;
  unsigned k = (pan & 127) >> 2;
  for (unsigned i = 0; i < 2; i++) {
    unsigned b = bypass  ? 32768
                 : fixed ? t_gain[t_fixed[2 * (index & 31) + i]]
                         : left[i ? 31 - k : k];
    out[i] = (a * b) >> 15;
  }
}

/* M5_EmuSmw5 0x100c9330: the inverse table includes a mute sentinel. */
unsigned ma5_level(unsigned a, unsigned b) {
  static const uint8_t inverse[193] = {
      127, 123, 120, 116, 113, 110, 107, 104, 101, 98, 95, 93, 90, 87, 85,
      82,  80,  78,  76,  74,  71,  69,  67,  66,  64, 62, 60, 58, 57, 55,
      54,  52,  51,  49,  48,  46,  45,  44,  43,  41, 40, 39, 38, 37, 36,
      35,  34,  33,  32,  31,  30,  29,  28,  28,  27, 26, 25, 25, 24, 23,
      23,  22,  21,  21,  20,  20,  19,  18,  18,  17, 17, 16, 16, 16, 15,
      15,  14,  14,  13,  13,  13,  12,  12,  12,  11, 11, 11, 10, 10, 10,
      10,  9,   9,   9,   8,   8,   8,   8,   8,   7,  7,  7,  7,  7,  6,
      6,   6,   6,   6,   6,   5,   5,   5,   5,   5,  5,  5,  4,  4,  4,
      4,   4,   4,   4,   4,   3,   3,   3,   3,   3,  3,  3,  3,  3,  3,
      3,   3,   2,   2,   2,   2,   2,   2,   2,   2,  2,  2,  2,  2,  2,
      2,   2,   2,   2,   2,   1,   1,   1,   1,   1,  1,  1,  1,  1,  1,
      1,   1,   1,   1,   1,   1,   1,   1,   1,   1,  1,  1,  1,  1,  1,
      1,   1,   1,   1,   1,   1,   1,   1,   1,   1,  1,  1,  0};
  unsigned db = t_att[a & 127] + t_att[b & 127];
  return inverse[db > 192 ? 192 : db];
}
