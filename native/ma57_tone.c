#include "ma57_tone.h"
#include "ma7_tables.h"
#include <math.h>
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
  if (model == 5 && f->filter)
    ma5_fm_tick(&t->control, n, t->al_pitch);
  else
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
    ma5_fm_run(f, s[9], t->bypass_lpf ? NULL : f->filter, l, r, n, 0);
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
  ma5_gain_at(out, ma5_gain_index(level), velocity, pan, fixed, index, bypass);
}
/* M5_EmuHw 4354 commits the pair on the low-byte write. */
unsigned ma5_pitch_register(unsigned high, unsigned low) {
  return (((high & 127u) << 7) | (low & 126u)) << 6;
}

unsigned ma5_bend_code(unsigned high, unsigned semitones) {
  if (high > 127 || semitones > 24)
    return 1024;
  int delta = high == 127 ? 64 : (int)high - 64;
  unsigned code = (unsigned)llround(1024.0 * exp2(delta * (double)semitones / 768.0));
  return code > 4095 ? 4095 : code;
}

/* M5_EmuHw 1284 stores the last step that reaches the target back
   into the current output sample. A one-step ramp therefore starts
   at its target, but a block of n frames advances only n steps. */
unsigned ma5_gain_head(unsigned current, unsigned target) {
  unsigned gap = current > target ? current - target : target - current;
  return gap <= 1 ? target : current;
}
unsigned ma5_gain_next(unsigned current, unsigned target, unsigned frames) {
  unsigned gap = current > target ? current - target : target - current;
  if (gap <= frames)
    return target;
  return current > target ? current - frames : current + frames;
}
unsigned ma5_gain_index(unsigned level) {
  static const unsigned short target[32] = {
      0,   1,   117, 233, 320, 391, 451, 502,  547,  587, 623,
      656, 686, 714, 740, 765, 787, 809, 829,  849,  867, 884,
      901, 917, 932, 947, 961, 975, 988, 1000, 1013, 1024};
  return target[(level & 127) >> 2];
}
unsigned ma5_gain_scale(unsigned pos) {
  if (pos > 1024)
    pos = 1024;
  return pos ? (unsigned)(32768 * pow(10., ((int)pos - 1024) * 2.4 / 1024)) : 0;
}
void ma5_gain_at(uint32_t out[2], unsigned pos, unsigned velocity, unsigned pan,
                 unsigned fixed, unsigned index, unsigned bypass) {
  unsigned indices[2];
  ma5_pan_indices(indices, pan);
  ma5_gain_ramp(out, pos, velocity, indices, fixed, index, bypass);
}
void ma5_pan_indices(unsigned indices[2], unsigned pan) {
  static const uint16_t left[32] = {
      1024, 1024, 1023, 1022, 1020, 1018, 1015, 1012, 1008, 1003, 998,
      992,  985,  978,  969,  960,  960,  950,  939,  926,  912,  896,
      878,  858,  834,  807,  774,  733,  681,  606,  478,  0};
  unsigned k = (pan & 127) >> 2;
  indices[0] = left[k];
  indices[1] = left[31 - k];
}
void ma5_gain_ramp(uint32_t out[2], unsigned pos, unsigned velocity,
                   const unsigned indices[2], unsigned fixed, unsigned index,
                   unsigned bypass) {
  unsigned v = t_gain[t_att[(velocity & 124) | 3]];
  unsigned a = (v * ma5_gain_scale(pos)) >> 15;
  for (unsigned i = 0; i < 2; i++) {
    unsigned b = bypass  ? 32768
                 : fixed ? t_gain[t_fixed[2 * (index & 31) + i]]
                         : ma5_gain_scale(indices[i]);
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

/* MA5 48 kHz LPF coefficient quantization. Each bit marks index - 1. */
void ma5_filter_init(ma5_filter_tables *tables) {
  static const uint8_t down[1024] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   32,  12,  97,  8,   67,  24,
      194, 16,  134, 48,  132, 33,  12,  97,  8,   67,  24,  194, 16,  134, 48,
      60,  206, 113, 142, 115, 156, 227, 28,  231, 56,  199, 57,  206, 113, 142,
      115, 156, 227, 28,  231, 56,  199, 57,  206, 113, 142, 115, 156, 227, 28,
      231, 56,  207, 121, 206, 115, 158, 243, 156, 231, 60,  231, 57,  207, 121,
      206, 115, 158, 243, 156, 231, 60,  231, 57,  207, 121, 206, 115, 158, 243,
      156, 231, 60,  231, 57,  207, 121, 206, 115, 158, 243, 156, 231, 60,  231,
      57,  207, 121, 206, 115, 158, 243, 156, 231, 60,  231, 57,  207, 121, 206,
      115, 158, 243, 156, 231, 60,  239, 125, 239, 123, 223, 251, 222, 247, 190,
      247, 189, 239, 125, 239, 123, 223, 251, 222, 247, 190, 247, 189, 239, 125,
      239, 123, 223, 251, 222, 247, 190, 247, 189, 239, 125, 239, 123, 223, 251,
      222, 247, 190, 247, 189, 239, 125, 239, 123, 223, 251, 222, 247, 190, 247,
      189, 239, 125, 239, 123, 223, 251, 222, 247, 190, 255, 253, 239, 127, 255,
      251, 223, 255, 254, 247, 191, 255, 253, 239, 127, 255, 251, 223, 255, 254,
      247, 191, 255, 253, 239, 127, 255, 251, 223, 255, 254, 247, 191, 255, 253,
      239, 127, 255, 251, 223, 255, 254, 247, 191, 255, 253, 239, 127, 255, 251,
      223, 255, 254, 247, 207, 127, 254, 243, 159, 255, 252, 231, 63,  255, 249,
      207, 127, 254, 243, 159, 255, 252, 231, 63,  255, 249, 207, 127, 254, 243,
      159, 255, 252, 231, 63,  255, 249, 207, 127, 254, 243, 159, 255, 252, 231,
      63,  255, 193, 15,  126, 240, 131, 31,  252, 224, 7,   63,  248, 193, 15,
      126, 240, 131, 31,  252, 224, 7,   63,  248, 193, 15,  126, 240, 131, 31,
      252, 224, 7,   63,  248, 193, 15,  126, 240, 131, 31,  252, 224, 7,   63,
      248, 193, 15,  126, 240, 131, 31,  252, 224, 7,   63,  248, 193, 15,  126,
      240, 131, 31,  252, 224, 15,  127, 248, 195, 31,  254, 240, 135, 63,  252,
      225, 15,  127, 248, 195, 31,  254, 240, 135, 63,  252, 225, 15,  127, 248,
      195, 31,  254, 240, 135, 63,  252, 225, 15,  127, 248, 195, 31,  254, 240,
      135, 63,  252, 225, 15,  127, 248, 195, 31,  254, 240, 135, 63,  252, 225,
      15,  127, 248, 195, 31,  254, 240, 135, 63,  252, 225, 15,  127, 248, 195,
      31,  254, 240, 135, 63,  252, 225, 15,  127, 248, 195, 31,  254, 240, 135,
      63,  252, 225, 15,  127, 248, 195, 31,  254, 240, 135, 63,  252, 225, 15,
      127, 248, 195, 31,  254, 240, 135, 63,  252, 225, 15,  127, 248, 195, 31,
      254, 240, 135, 63,  252, 225, 15,  127, 248, 195, 31,  254, 240, 207, 127,
      254, 243, 159, 255, 252, 231, 63,  255, 249, 207, 127, 254, 243, 159, 255,
      252, 231, 63,  255, 249, 207, 127, 254, 243, 159, 255, 252, 231, 63,  255,
      249, 207, 127, 254, 243, 159, 255, 252, 231, 63,  255, 249, 207, 127, 254,
      243, 159, 255, 252, 231, 63,  255, 249, 207, 127, 254, 243, 159, 255, 252,
      231, 63,  255, 249, 207, 127, 254, 243, 159, 255, 252, 231, 63,  255, 249,
      207, 127, 254, 243, 159, 255, 252, 231, 63,  255, 249, 207, 127, 254, 243,
      159, 255, 252, 231, 63,  255, 249, 207, 127, 254, 243, 159, 255, 252, 231,
      63,  255, 249, 207, 127, 254, 243, 159, 255, 252, 231, 63,  255, 249, 207,
      127, 254, 243, 159, 255, 252, 239, 127, 255, 251, 223, 255, 254, 247, 191,
      255, 253, 239, 127, 255, 251, 223, 255, 254, 247, 191, 255, 253, 239, 127,
      255, 251, 223, 255, 254, 247, 191, 255, 253, 239, 127, 255, 251, 223, 255,
      254, 247, 191, 3};
  for (int i = 0; i < 8192; i++)
    tables->k[i] = i < 8      ? 8
                   : i > 8184 ? 8184
                              : i - ((down[i / 8] >> (i % 8)) & 1);
  for (int d = 0; d < 8; d++)
    for (int i = 0; i < 4096; i++) {
      int tri = i < 1024 ? i : i < 3072 ? 2048 - i : i - 4096;
      tables->lfo[d][i] = d ? (tri * (1 << (d - 1))) >> 4 : 0;
    }
}

unsigned ma5_filter_tracking(unsigned note, unsigned flags) {
  /* SMW5 FIFO 0x232. The high end jumps directly to full scale. */
  if (!(flags & 1) || note <= 36)
    return 0;
  return note >= 118 ? 8191 : (note - 36) * 42;
}
void ma5_filter_voice(ma7_lpf *f, const ma5_filter_tables *tables,
                      const uint8_t raw[27], uint32_t *noise) {
  static const int32_t rates[] = {
      0,     519,    649,    779,    908,    1038,   1298,   1557,
      1817,  2076,   2596,   3115,   3634,   4153,   5191,   6229,
      7268,  8306,   10382,  14535,  20764,  29070,  41529,  58140,
      83058, 116281, 166116, 232562, 332231, 465124, 664462, 930247};
  static const uint32_t speed[] = {16106,  33107,  65319,   163746,
                                   360598, 622770, 1015581, 1343072};
  memset(f, 0, sizeof *f);
  f->coeff = tables->k;
  f->depth = (raw[16] >> 4) & 7;
  f->lfo = tables->lfo[f->depth];
  f->noise = noise;
  f->random_mode = (raw[16] >> 3) & 1;
  f->random_step = rates[31];
  f->step = speed[raw[16] & 7] * (1 + f->random_mode);
  f->restart = (raw[25] >> 6) & 1;
  unsigned q = 8064 - 32 * (raw[1] & 31);
  f->q = 2 * (((q & 255) + 256) * 16 >> ((q >> 8) ^ 31));
  int offset = (raw[25] & 63) * 128 + (raw[26] & 127);
  for (int i = 0; i < 5; i++) {
    int value = (raw[2 + 2 * i] & 127) * 128 + (raw[3 + 2 * i] & 127) + offset;
    value = (value < 8 ? 8 : value > 8184 ? 8184 : value) << 17;
    if (i == 0)
      f->initial = value;
    else {
      f->target[i - 1] = value;
      f->rate[i - 1] = rates[raw[11 + i] & 31];
    }
  }
  f->stage = MA7_KEY_ON;
}
static int32_t wt_envelope(ma2_wt *v) {
  uint8_t *s = v->v;
  uint32_t stage = get32(s + 104), level = get32(s + 152),
           gain = get32(s + 164);
  if (!stage)
    return 0;
  if (stage == 2)
    stage = 3;
  else if (stage == 3) {
    level += get32(s + 132);
    if (level >= 0x80000000u) {
      level = 0x80000000u;
      stage = 4;
    }
  } else if (stage == 1 || stage == 4 || stage == 5) {
    unsigned off = stage == 4 ? 136 : stage == 1 && !s[162] ? 144 : 140;
    level = (uint32_t)(((uint64_t)level * get32(s + off)) >> 30);
    if (!level)
      stage = 0;
    else if (stage == 4 && level <= get32(s + 148))
      stage = 5;
  }
  memcpy(s + 104, &stage, 4);
  memcpy(s + 152, &level, 4);
  return (int32_t)(((level >> 16) * gain) >> 15);
}

int ma5_wt_voice(ma2 *m, unsigned ch, const uint8_t *voice, size_t bytes,
                 const int16_t *data, size_t count) {
  if (ma2_wt_voice(m, ch, voice, bytes, data, count))
    return -1;
  /* M5_EmuHw 1c13c keeps the programmed loop point. At or beyond
     the endpoint it means one-shot, not a loop on the final sample. */
  memcpy(m->wt[ch].v + 28, voice + 24, 4);
  memcpy(m->wt[ch].v + 88, voice + 24, 4);
  return 0;
}

int32_t ma5_wt_sample(ma2_wt *v, ma5_wt_tail *tail, const int16_t *wave) {
  uint8_t *s = v->v;
  uint32_t stage = get32(s + 104), end = get32(s + 32), loop = get32(s + 28);
  if (!stage || !end || end > 65535 || !wave)
    return 0;
  int32_t amp = wt_envelope(v);
  if (tail->ended)
    return (tail->last * amp) >> 15;
  uint32_t pos = stage == 2 ? 0 : get32(s + 116);
  uint32_t i = pos >> 16;
  if (i > end)
    i = end;
  uint32_t next = i + 1 < end ? i + 1 : loop < end ? loop : i;
  int32_t value =
      wave[i] + (((int64_t)(wave[next] - wave[i]) * (pos & 65535)) >> 16);
  tail->last = (value * amp) >> 15;
  pos += get32(s + 168);
  uint32_t limit = end << 16;
  if (pos >= limit) {
    if (loop < end)
      pos = (pos - limit + (loop << 16)) % limit;
    else
      tail->ended = 1;
  }
  memcpy(s + 116, &pos, 4);
  return tail->last;
}

int32_t ma5_noise_sample(ma2_wt *v, uint32_t *seed) {
  if (!get32(v->v + 104))
    return 0;
  int32_t amp = wt_envelope(v);
  if (!get32(v->v + 164))
    return 0;
  uint32_t old = *seed;
  *seed = (old << 1) + (((old >> 31) ^ (old >> 2)) | (!old));
  return ((int32_t)old >> 16) * amp >> 15;
}

/* M5_EmuSmw5 commands 0x24 and 0x25 update resonance and the
   sustain target without resetting delay history or LFO phase. */
void ma5_filter_control(ma7_lpf *f, const uint8_t raw[27], unsigned resonance,
                        unsigned cutoff) {
  int r =
      (int)(raw[1] & 31) + (resonance == 127 ? 64 : (int)resonance - 64) / 2;
  unsigned q = 8064 - 32 * (r < 0 ? 0 : r > 31 ? 31 : r);
  f->q = 2 * (((q & 255) + 256) * 16 >> ((q >> 8) ^ 31));
  int value = (raw[8] & 127) * 128 + (raw[9] & 127) +
              (cutoff == 127 ? 64 : (int)cutoff - 64) * 128;
  value = (value < 8      ? 8
           : value > 8184 ? 8184
                          : value) +
          (raw[25] & 63) * 128 + (raw[26] & 127);
  f->target[2] = (value > 8184 ? 8184 : value) << 17;
}

/* Compact in place or write to a separate buffer. The leading mask of
   each group carries the high bits in descending order. */
size_t ma5_unpack7(uint8_t *out, size_t cap, const uint8_t *src, size_t n) {
  if (!out || !src || !cap || !n)
    return 0;
  size_t written = 0;
  for (size_t j = 0; j < n;) {
    unsigned mask = src[j++];
    for (unsigned bit = 64; bit && j < n; bit >>= 1) {
      if (written == cap)
        return written;
      out[written++] = (src[j++] & 127) | ((mask & bit) ? 128 : 0);
    }
  }
  return written;
}

uint32_t ma5_bus_gain(uint8_t reg) {
  static const int32_t level[32] = {
      0,     99,    245,   457,   733,   1074,  1481,  1952,
      2488,  3090,  3756,  4487,  5284,  6145,  7072,  8063,
      9119,  10241, 11427, 12679, 13995, 15377, 16823, 18335,
      19911, 21553, 23260, 25031, 26868, 28769, 30736, 32768};
  return level[reg >> 3];
}

int16_t ma5_mix_output(int32_t main_bus, int32_t aux_bus, uint8_t reg,
                       int bypass) {
  int32_t gain = ma5_bus_gain(reg) << (reg & 3);
  int64_t sum =
      (int64_t)main_bus * gain + (int64_t)aux_bus * (bypass ? 32768 : gain);
  int32_t sample = (int32_t)(sum >> 15);
  return sample > 32767 ? 32767 : sample < -32767 ? -32767 : sample;
}

/* M5_EmuSmw5 0xc4a70, standard tuning row. The fitted Q15 reference
   reproduces all 128 rounded ratios. Preserve the 32-bit product. */
/* SMW5 uses compressed keyboard ranges for selected effects programs. */
unsigned ma5_tuning(unsigned program) {
  static const uint8_t map[] = {1, 2, 3, 4, 4, 0, 0, 5, 6, 7, 7, 6, 5};
  return program >= 115 && program <= 127 ? map[program - 115] : 0;
}
static double key_ratio(unsigned note, unsigned tuning) {
  static const unsigned octave[] = {12, 24, 24, 24, 24, 60, 240, 120};
  return exp2((double)(note & 127) / octave[tuning & 7]);
}
uint32_t ma5_fm_tuned(unsigned note, unsigned tuning) {
  static const double base[] = {0, 1101.76, 327.556, 825.39, 1310.22,
                                4331.38, 7875.23, 6452.34};
  tuning &= 7;
  if (!tuning)
    return ma5_fm_note(note);
  unsigned num = (unsigned)llround(base[tuning] * key_ratio(note, tuning));
  unsigned block = 0;
  while (num >= 1024) {
    num >>= 1;
    block++;
  }
  return (block << 16) | num;
}
unsigned ma5_wt_pitch_code(unsigned hz, unsigned note) {
  return ma5_wt_tuned(hz, note, 0);
}
unsigned ma5_wt_tuned(unsigned hz, unsigned note, unsigned tuning) {
  static const double base[] = {
      1024.10003125, 6317.513046194, 1878.207728683, 4732.786725417,
      7512.831463657, 24835.931367146, 45156.349361039, 36997.527052417};
  tuning &= 7;
  note &= 127;
  uint32_t ratio = (uint32_t)llround(base[tuning] * key_ratio(note, tuning));
  /* Boundary rounding in the original integer pitch tables. */
  if ((tuning == 1 && (note == 0 || note == 70)) ||
      (tuning == 5 && note == 1) || (tuning == 6 && note == 50))
    ratio--;
  if ((tuning == 1 && note == 87) || (tuning == 3 && note == 52) ||
      (tuning == 4 && (note == 36 || note == 81)))
    ratio++;
  uint32_t product = (((uint32_t)hz << 16) / 24000 + 1) / 2 * ratio;
  if (product >= 0x80000000u)
    return 5u << 10;
  if (product <= 0x4000000u)
    return 1;
  uint32_t rounded = (product + 32768u) >> 16;
  unsigned block = 0;
  while (block < 5 && rounded >= 2048u) {
    block++;
    rounded >>= 1;
  }
  unsigned code = (block << 10) | (rounded & 1023);
  return code ? code : 1;
}

/* The mono FIFO transfers 128-byte chunks within a 992-byte page.
   Stop on the first millisecond boundary past the last transfer. */
uint64_t ma5_adpcm_bytes(unsigned bytes) {
  unsigned tail = bytes % 992;
  unsigned chunk = (tail + 127) & ~127u;
  return (uint64_t)(bytes - tail) + (chunk > 992 ? 992 : chunk);
}
/* Stereo ADPCM consumes one byte per sample pair. The first 992 bytes
   are primed before playback. At each later refill the device reports
   complete 16-byte groups at the next millisecond cursor. The stop IRQ
   still follows the nominal boundary, independent of the fill pattern. */
uint64_t ma5_stereo_fill_end(unsigned bytes, unsigned step) {
  uint64_t boundary = ma5_adpcm_bytes(bytes);
  if (boundary <= 992 || !step)
    return boundary;
  uint64_t increment = 48ull * step;
  uint64_t ms = (((boundary - 992) << 16) + increment - 1) / increment;
  return 992 + ((ms * increment >> 16) & ~UINT64_C(15));
}
uint64_t ma5_adpcm_ms(unsigned bytes, unsigned step) {
  if (!step)
    return 0;
  uint64_t total = ma5_adpcm_bytes(bytes);
  uint64_t per_ms = (uint64_t)step * 48;
  return ((total << 17) + per_ms - 1) / per_ms;
}

/* M5_EmuHw 5dc0 / 5d08 accumulate a Q16 tick fraction every ms.
   Register pair 23h/24h is 3998h at 4 ms, 4800h at 5 ms, 9000h at 10 ms. */
static uint64_t fifo_deadline(uint64_t score_ms, uint32_t timer, unsigned tick) {
  uint32_t period = (uint32_t)((uint64_t)(timer >> 2) * 0x43d0000u / 1000000u);
  uint32_t delta = (uint32_t)((UINT64_C(1) << 32) / period);
  uint32_t scale = delta * tick;
  /* ceil(score_ms * 65536 / scale), without overflowing the product. */
  uint32_t excess = scale - 65536u;
  return score_ms - (score_ms / scale) * excess -
         ((score_ms % scale) * excess) / scale;
}
uint64_t ma5_fifo_ms(uint64_t score_ms) {
  return fifo_deadline(score_ms, 0x3998, 4);
}
uint64_t ma5_fifo_ms5(uint64_t score_ms) {
  return fifo_deadline(score_ms, 0x4800, 5);
}
uint64_t ma5_fifo_ms10(uint64_t score_ms) {
  return fifo_deadline(score_ms, 0x9000, 10);
}

/* Standard FM row of the M5 sequencer. The highest octave wraps F-number
   while the block field remains saturated. */
uint32_t ma5_fm_note(unsigned note) {
  static const uint16_t low[36] = {
      179, 189, 200, 212, 225, 238, 253,  268, 284, 300, 318, 337,
      357, 378, 401, 425, 450, 477, 505,  535, 567, 601, 636, 674,
      714, 757, 802, 850, 900, 954, 1010, 535, 567, 600, 636, 674};
  static const uint16_t upper[12] = {714,  756, 801, 849, 900, 953,
                                     1010, 535, 567, 600, 636, 674};
  if (note > 127)
    note = 127;
  unsigned block = note < 31 ? 0 : 1 + (note - 31) / 12;
  if (block > 7)
    block = 7;
  unsigned num = note < 36 ? low[note] : upper[note % 12];
  if (note >= 36 && note < 60 && (note % 12 == 1 || note % 12 == 2))
    num++;
  return (block << 16) | num;
}
