#include "ma2.h"
#include "ma_adpcm.h"
#include "tables.inc"
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t i32;
typedef uint64_t u64;

/* Channel snapshots use the original x86 byte layout. No host pointer is
   ever written into a 32-bit field. */
static u32 rd16(const u8 *s) { return s[0] | (u32)s[1] << 8; }
static u32 rd(const u8 *s) { return rd16(s) | (rd16(s + 2) << 16); }
static void wr(u8 *s, u32 x) {
  for (unsigned i = 0; i < 4; i++)
    s[i] = (u8)(x >> (i * 8));
}
static u32 smaller(u32 x, u32 y) { return x < y ? x : y; }
static i32 clamp(i32 x, i32 lo, i32 hi) {
  return x < lo ? lo : x > hi ? hi : x;
}
static i32 sx(u32 x) { return x <= INT32_MAX ? (i32)x : -1 - (i32)~x; }
static i32 sar(u32 x, unsigned bits) {
  bits &= 31;
  return x >> 31 ? -1 - (i32)(~x >> bits) : (i32)(x >> bits);
}
static i32 q15(u32 x, u32 y) { return sar(x * y, 15); }
static i32 clip(i32 v) { return clamp(v, -32767, 32767); }
static void add(i32 *dst, i32 sample, u32 gain) {
  *dst = sx((u32)*dst + (u32)q15(sample, gain));
}
static u32 scale(u32 x, u32 y, unsigned shift) {
  return (u32)(((u64)x * y) >> shift);
}

void ma2_init(ma2 *m) {
  memset(m, 0, sizeof *m);
  for (int i = 0; i < 32; i++) {
    u8 *s = m->fm[i].v;
    wr(s + 16, 65536);
    wr(s + 24, 1);
    memset(s + 418, 192, 3);
    for (int b = 28; b <= 280; b += 84)
      s[b + 9] = 1;
  }
  for (int i = 0; i < 8; i++) {
    u8 *s = m->wt[i].v;
    wr(s + 16, 65536);
    s[42] = s[43] = 6;
    wr(s + 56, 0x5a9e);
    wr(s + 60, 0x5a9e);
    wr(s + 156, 1);
  }
}

int ma2_voice(ma2_fm *c, const u8 *v, size_t len) {
  static const u8 order[] = {15, 16, 5,  6,  0, 7, 8, 9,  4, 10,
                             13, 11, 14, 12, 3, 1, 2, 17, 18};
  if (!c || !v || len < 5 || v[4] > 7 || v[3] > 3 || v[0] > 31)
    return -1;
  unsigned count = v[4] < 2 ? 2 : 4;
  if (len < 5 + count * 19)
    return -1;
  u8 *s = c->v;
  s[4] = (u8)count;
  memcpy(s + 5, v, 5);
  s[7] = (u8)t_octave[v[2] & 3];
  wr(s + 424, t_entry[v[4]]);
  for (unsigned j = 0; j < count; j++) {
    const u8 *src = v + 5 + j * 19;
    u8 *op = s + 28 + j * 84;
    for (int k = 0; k < 19; k++)
      op[k] = src[order[k]];
    op[0] = (u8)t_mul[op[0] & 15];
    op[9] = (u8)t_scale[op[9] & 3];
  }
  s[0] |= 1;
  return 0;
}
void ma2_pitch(ma2_fm *c, u8 oct, uint16_t num, u32 ratio) {
  u8 *s = c->v;
  s[11] = oct;
  s[12] = (u8)num;
  s[13] = (u8)(num >> 8);
  wr(s + 16, ratio);
  s[0] |= 8;
}
static void gains(u8 *dst, const u8 *att) {
  for (int i = 0; i < 2; i++)
    wr(dst + 4 * i, t_gain[smaller(192, att[0] + att[1 + i])]);
}
static void set_pan(u8 *dst, u8 value, u8 fixed, u8 index) {
  const u32 *t = fixed ? t_fixed + 2 * (index & 31) : t_pan + 2 * (value & 127);
  dst[0] = (u8)t[0];
  dst[1] = (u8)t[1];
}
void ma2_volume(ma2_fm *c, u8 a) {
  c->v[418] = a;
  gains(c->v + 408, c->v + 418);
}
void ma2_pan(ma2_fm *c, u8 p) {
  u8 *s = c->v;
  set_pan(s + 419, p, s[6], s[5]);
  gains(s + 408, s + 418);
}
void ma2_key(ma2_fm *c, u8 mode) {
  c->v[10] = mode;
  c->v[0] |= mode == 1 ? 2 : 4;
}
void ma2_vibrato(ma2_fm *c, u8 d) {
  c->v[20] = d;
  c->v[0] |= 16;
}
void ma2_sustain(ma2_fm *c, u8 a) {
  c->v[416] = a;
  c->v[0] |= 64;
}
int ma2_upload(ma2 *m, unsigned index, const u8 *raw, size_t len) {
  if (!m || !raw || len < 2048 || (index != 15 && index != 23 && index != 31))
    return -1;
  for (int i = 0; i < 1024; i++) {
    int v = raw[2 * i] * 256 + raw[2 * i + 1];
    if (v > 32768)
      v = 65536 - v;
    m->custom[(index - 15) / 8][i] = (int16_t)(v == 32768 ? -32768 : v);
  }
  return 0;
}

static void tune(u8 *op, u32 step, u32 block, u32 num, int ma3) {
  u32 idx = (((num >> 6) << 3) | block) & 127;
  u32 gain = op[9] ? t_ksl[128 * ((op[9] - 1) & 3) + idx] : 32768;
  wr(op + 40, gain);
  wr(op + 44, (rd(op + 36) * gain) >> 15);
  if (op[1]) {
    u32 code = 4 * block + clamp((int)((num >> 6) & 15) - 6, 0, 3);
    u32 delta = t_dt[(op[1] & 3) * 32 + code];
    u32 freq = (step >> 16) * (ma3 ? 48000 : 44100);
    if (freq < 65536)
      freq = 65536;
    u32 factor = op[1] & 4 ? freq - delta : freq + delta;
    step = (u32)(((u64)step * factor) / freq);
  }
  wr(op + 28, op[0] ? step * op[0] : step >> 1);
}

static void rates(u8 *dest, u8 scale_key, u8 a, u8 d, u8 s, u8 r, int ma3) {
  u8 raw[] = {a, d, s, r};
  for (int i = 0; i < 4; i++) {
    u8 rate = (u8)(raw[i] * 4);
    u32 idx = rate ? smaller(63, (u8)(rate + scale_key)) : 0;
    wr(dest + 4 * i,
       i ? (ma3 ? t_decay3 : t_decay)[idx] : (ma3 ? t_attack3 : t_attack)[idx]);
  }
}
static void gate(u8 *stage, u8 *level, u8 mode, u8 hold, u32 reset) {
  if (mode == 1 || mode == 2) {
    wr(stage, 2);
    if (reset == 1)
      wr(level, 0);
  } else if (mode == 255) {
    wr(stage, 0);
    wr(level, 0);
  } else if (!mode && rd(stage) && !hold)
    wr(stage, 1);
}
static void vibrato(u8 *dst, u8 depth, u8 enable, u8 offset) {
  dst[0] = depth ? enable : 0;
  if (depth)
    dst[1] = (u8)smaller(3, (u8)(offset + depth - 1));
}
static u32 modulated(u32 val, u8 on, u8 depth, u32 pos, const u32 *table,
                     unsigned shift) {
  return on ? scale(val, table[(depth & 3) * 4096 + pos], shift) : val;
}

static void tick(ma2_fm *c, unsigned n, int ma3, const u8 *pitch) {
  u8 *s = c->v;
  unsigned flags = s[0], mode = flags & 6 ? s[10] : 0;
  if ((flags & 6) == 6 && !mode)
    mode = 2;
  if (mode == 1 || mode == 2)
    memset(s + 380, 0, 16);
  u32 block = (u8)(s[7] + s[11]), num = rd16(s + 12);
  block = block >= 128 ? 0 : smaller(block, 7);
  if (flags & 9) {
    s[400] = (u8)((num >> 9) | (block << 1));
    wr(s + 396,
       scale((num << block) * (ma3 ? 4096u : 0x116au), rd(s + 16), 16));
  }
  u32 phase = rd(s + 404);
  if (s[4])
    wr(s + 404, phase + (ma3 ? t_speed3 : t_speed)[s[8] & 3] * n);
  for (unsigned j = 0; j < (s[4] == 4 ? 4u : 2u); j++) {
    u8 *op = s + 28 + j * 84;
    if (flags & 65)
      op[74] = op[14] & s[416];
    if (flags & 1) {
      if (!(j & 1))
        wr(s + 372 + j * 2, t_fb[op[18] & 7]);
      wr(op + 24, t_wave[op[17] & 31]);
      wr(op + 64, t_sl[op[6] & 31]);
      wr(op + 36, t_tl[op[7] & 63]);
    }
    if (flags & 6)
      gate(op + 20, op + 68, (u8)mode, op[15], rd(s + 24));
    unsigned key = s[400];
    if (pitch && (pitch[2 * j] & 64)) {
      /* MA5 AL operator override, before detune and multiplier. */
      unsigned hi = pitch[2 * j];
      unsigned oct = (u8)(s[7] + ((hi >> 3) & 7));
      oct = oct >= 128 ? 0 : smaller(oct, 7);
      unsigned fnum = ((hi & 7) << 7) | (pitch[2 * j + 1] & 127);
      key = 2 * oct + (fnum >> 9);
      if (flags & 9)
        tune(op, scale((fnum << oct) * 4096u, rd(s + 16), 16), oct, fnum, 1);
    } else if (flags & 9)
      tune(op, rd(s + 396), block, num, ma3);
    if (flags & 0x69)
      rates(op + 48, op[8] ? key : key >> 2, op[5], op[3], op[4], op[2],
            ma3);
    if (flags & 17)
      vibrato(op + 72, s[20], op[12], op[10]);
    if (s[4]) {
      wr(op + 80,
         modulated(rd(op + 28), op[72], op[73], phase >> 20, t_pm, 20));
      wr(op + 76,
         modulated(rd(op + 44), op[13], op[11], phase >> 20, t_am, 15));
    }
  }
  wr(s, mode == 2 ? 4 : 0);
}

/* FM and WT share the same envelope transitions and Q30 decay. */
static u32 envelope(u8 *st, u8 *pos, u8 *coeff, u8 held) {
  u32 stage = rd(st), level = rd(coeff + 20);
  if (stage == 2 || stage == 3 || stage == 6) {
    if (stage != 3)
      wr(pos, 0);
    level += rd(coeff);
    stage = stage == 6 ? 1 : level >= 0x80000000u ? 4 : 3;
    level = smaller(level, 0x80000000u);
  } else if (stage == 1 || stage == 4 || stage == 5) {
    unsigned k = stage == 4 ? 4 : stage == 1 && !held ? 12 : 8;
    level = scale(level, rd(coeff + k), 30);
    if (!level)
      stage = 0;
    else if (stage == 4 && level <= rd(coeff + 16))
      stage = 5;
  }
  wr(st, stage);
  wr(coeff + 20, level);
  return level;
}
static i32 oscillator(u8 *op, const int16_t *wave, i32 input) {
  if (!rd(op + 20))
    return 0;
  u32 level = envelope(op + 20, op + 32, op + 48, op[74]), phase = rd(op + 32);
  wr(op + 32, phase + rd(op + 80));
  if (!rd(op + 76))
    return 0;
  u32 idx = (((phase >> 20) + (u32)sar((u32)input << 14, 15)) >> 2) & 1023;
  return clip(q15(wave[idx], q15(level >> 16, rd(op + 76))));
}
void ma2_fm_add(ma2_fm *c, const int16_t *const waves[], i32 *l, i32 *r,
                size_t n) {
  /* Bits 0..3 denote A..D. Columns are inputs of B,C,D, then carrier mask. */
  static const u8 route[8][4] = {{1, 0, 0, 2}, {0, 0, 0, 3}, {0, 0, 0, 15},
                                 {0, 2, 5, 8}, {1, 2, 4, 8}, {1, 0, 4, 10},
                                 {0, 2, 4, 9}, {0, 2, 0, 13}};
  u8 *s = c->v;
  unsigned alg = s[9];
  if (alg > 7 || s[4] != (alg < 2 ? 2 : 4))
    return;
  int fb2 = alg == 2 || (alg == 5 && (rd(s + 372) || rd(s + 376)));
  for (size_t i = 0; i < n; i++) {
    i32 v[4] = {0}, mix = 0;
    for (unsigned j = 0; j < s[4]; j++) {
      i32 input = 0;
      if (j)
        for (unsigned k = 0; k < j; k++)
          if (route[alg][j - 1] & (1u << k))
            input += v[k];
      int feedback = j == 0 || (j == 2 && fb2);
      u8 *h = s + 380 + 4 * j;
      if (feedback) {
        u32 shift = rd(s + 372 + 2 * j);
        if (shift)
          input = sar(rd(h) + rd(h + 4), shift);
        wr(h + 4, rd(h));
      }
      v[j] = oscillator(s + 28 + j * 84, waves[j], input);
      if (feedback)
        wr(h, (u32)v[j]);
      if (route[alg][3] & (1u << j))
        mix += v[j];
    }
    add(l + i, mix, rd(s + 408));
    add(r + i, mix, rd(s + 412));
  }
}

int ma2_wt_voice(ma2 *m, unsigned ch, const u8 *v, size_t len,
                 const int16_t *data, size_t count) {
  if (!m || ch >= 8 || !v || len < 40 || !data || count < 2 || count > 65536)
    return -1;
  u32 end = smaller((u32)count - 1, rd(v + 28)), loop = rd(v + 24);
  if (!end)
    return -1;
  if (loop > end)
    loop = end - 1;
  m->samples[ch] = data;
  u8 *s = m->wt[ch].v;
  s[0] = 1;
  wr(s + 8, 1); /* nonzero marker instead of an x86 heap address */
  wr(s + 100, rd(v + 36));
  s[96] = v[32];
  s[64] = v[0] & 31;
  memcpy(s + 66, v + 2, 6);
  s[72] = v[4];
  memcpy(s + 73, v + 9, 11);
  s[79] = (u8)t_scale[v[15] & 3];
  wr(s + 84, rd(v + 20));
  s[160] = s[37] ? s[81] : 0;
  s[162] = s[39] ? s[71] : 0;
  wr(s + 92, end);
  wr(s + 32, end);
  wr(s + 88, loop);
  wr(s + 28, loop);
  s[4] |= 1;
  return 0;
}
void ma2_wt_pitch(ma2_wt *c, u32 pitch, u32 ratio) {
  u8 *s = c->v;
  u32 f = (u32)(((u64)rd(s + 100) * pitch + 32768) >> 16);
  f = smaller(f, 65536);
  if (f < 2048)
    f = 2048;
  wr(s + 12, f);
  wr(s + 16, ratio);
  unsigned block = 0;
  while (block < 7 && (f >> (block + 1)) >= 2048)
    block++;
  u32 num = (f >> (block + 1)) - 1024;
  s[44] = (u8)block;
  s[46] = (u8)num;
  s[47] = (u8)(num >> 8);
  s[4] |= 8;
}
void ma2_wt_key(ma2_wt *c, u8 mode) {
  if (mode == 1)
    wr(c->v + 116, 0);
  c->v[36] = mode;
  c->v[4] |= mode == 1 ? 2 : 4;
}
void ma2_wt_vibrato(ma2_wt *c, u8 d) {
  c->v[37] = d;
  c->v[4] |= 16;
}
void ma2_wt_sustain(ma2_wt *c, u8 a) {
  c->v[39] = a;
  c->v[4] |= 64;
}
void ma2_wt_volume(ma2_wt *c, u8 a) {
  c->v[41] = a;
  gains(c->v + 56, c->v + 41);
}
void ma2_wt_pan(ma2_wt *c, u8 p) {
  u8 *s = c->v;
  set_pan(s + 42, p, s[66], s[64]);
  gains(s + 56, s + 41);
}

static void wt_tick(ma2_wt *c, unsigned n, int ma3, int ma5) {
  u8 *s = c->v;
  unsigned f = s[4], mode = f & 6 ? s[36] : 0;
  if (f & 64)
    s[162] = s[71] & s[39];
  if (f & 33) {
    wr(s + 148, t_sl[s[77] & 15]);
    wr(s + 120, t_tl[s[78] & 63]);
  }
  if ((f & 6) == 6 && !mode)
    mode = 2;
  if (f & 6)
    gate(s + 104, s + 152, (u8)mode, s[69], rd(s + 156));
  if (f & 9) {
    s[48] = (u8)((rd16(s + 46) >> 9) | (s[44] << 1));
    u32 idx = (((rd16(s + 46) >> 6) & 15) << 3) | (s[44] & 127);
    u32 gain = !ma5 && s[79] ? t_ksl[((s[79] - 1) & 3) * 128 + idx] : 32768;
    wr(s + 124, gain);
    wr(s + 128, (rd(s + 120) * gain) >> 15);
    u32 step = ma3 ? (rd(s + 12) & 0x1ffff) : (rd(s + 12) * 0x8b51) >> 15;
    /* M5_EmuHw 1c308, 1cb30, 1cb60 use the quantized register pair. */
    if (ma5)
      step = ((u32)rd16(s + 46) + 1024u) << ((s[44] + 1u) & 31);
    wr(s + 112, scale(step, rd(s + 16), 16));
  }
  if (f & 0x69)
    rates(s + 132, !ma5 && s[72] ? s[48] : s[48] >> 2, s[76], s[75], s[73],
          s[74], ma3);
  if (f & 16)
    vibrato(s + 160, s[37], s[81], s[80]);
  wr(s + 4, mode == 2 ? 4 : 0);
  if (rd(s + 104)) {
    u32 phase = rd(s + 52);
    wr(s + 52, phase + (ma3 ? t_speed3 : t_speed)[s[67] & 3] * n);
    wr(s + 168, modulated(rd(s + 112), s[160], s[161], phase >> 20, t_pm, 20));
    wr(s + 164, modulated(rd(s + 128), s[83], s[82], phase >> 20, t_am, 15));
  }
}
static i32 interpolate(i32 a, i32 b, u32 frac, unsigned bits) {
  int64_t x = (int64_t)(b - a) * frac;
  return a + (i32)(x < 0 ? -1 - ((-1 - x) >> bits) : x >> bits);
}
void ma2_wt_add(ma2_wt *c, const int16_t *wave, i32 *l, i32 *r, size_t n) {
  u8 *s = c->v;
  u32 loop = rd(s + 28), end = rd(s + 32), limit = end << 16;
  if (!wave || !end || end > 65535)
    return;
  for (size_t i = 0; i < n && rd(s + 104); i++) {
    u32 level = envelope(s + 104, s + 116, s + 132, s[162]), pos = rd(s + 116);
    u32 j = pos >> 16;
    if (j > end)
      j = 0;
    u32 k = j < end ? j + 1 : loop < end ? loop : j;
    i32 sample = interpolate(wave[j], wave[k], pos & 65535, 16);
    sample = clip(q15(sample, q15(level >> 16, rd(s + 164))));
    add(l + i, sample, rd(s + 56));
    add(r + i, sample, rd(s + 60));
    pos += rd(s + 168);
    if (pos >= limit)
      pos = loop < end ? (pos - limit + (loop << 16)) % limit : limit;
    wr(s + 116, pos);
  }
}
size_t ma2_decode(unsigned fmt, const u8 *src, size_t bytes, int16_t *out,
                  size_t cap) {
  ma_adpcm state = MA_ADPCM_INIT;
  if (!src || !out || (fmt < 2 && bytes > SIZE_MAX / 2))
    return 0;
  size_t n = fmt < 2 ? bytes * 2 : fmt < 4 ? bytes : bytes / 2;
  if (n > cap)
    return 0;
  int amp = 0;
  for (size_t i = 0; i < n; i++) {
    if (fmt < 2) {
      unsigned code = (src[i / 2] >> (4 * (i & 1))) & 15;
      amp = ma_adpcm_step(&state, code);
    } else if (fmt == 2)
      amp = (src[i] - 128) * 256;
    else if (fmt == 3)
      amp = (src[i] - (src[i] >= 128 ? 256 : 0)) * 256;
    else
      amp = (int)(rd16(src + 2 * i) ^ 32768) - 32768;
    out[i] = (int16_t)amp;
  }
  return n;
}
size_t ma2_drum(unsigned id, int16_t *out, size_t cap) {
  static const u8 *const data[] = {t_drum0, t_drum1, t_drum2, t_drum3,
                                   t_drum4, t_drum5, t_drum6};
  static const size_t bytes[] = {sizeof t_drum0, sizeof t_drum1, sizeof t_drum2,
                                 sizeof t_drum3, sizeof t_drum4, sizeof t_drum5,
                                 sizeof t_drum6};
  if (id < 128 || id > 134)
    return 0;
  return ma2_decode(0, data[id - 128], bytes[id - 128], out, cap);
}
int ma2_pcm_start(ma2_pcm *p, const int16_t *data, size_t count, u32 step,
                  i32 left, i32 right) {
  if (!p || !data || !count || count > 0xfffff || !step)
    return -1;
  *p = (ma2_pcm){data, (u32)count, step, 0, left, right, 0};
  return 0;
}
static void pcm_add(ma2_pcm *p, i32 *l, i32 *r, size_t n) {
  for (size_t i = 0; i < n && p->data && !p->stopped; i++) {
    u32 j = p->position >> 12;
    i32 v = interpolate(p->data[j], j + 1 < p->count ? p->data[j + 1] : 0,
                        p->position & 4095, 12);
    add(l + i, v, p->left);
    add(r + i, v, p->right);
    p->position += p->step;
    if ((p->position >> 12) >= p->count)
      p->stopped = 1;
  }
}
static void mix(ma2 *m, i32 *l, i32 *r, size_t n, int ma3) {
  while (n) {
    unsigned len = n > 64 ? 64 : (unsigned)n;
    for (int i = 0; i < 32; i++) {
      ma2_fm *c = m->fm + i;
      u8 *s = c->v;
      if (!s[4] && !s[0])
        continue;
      tick(c, len, ma3, NULL);
      const int16_t *w[4] = {0};
      for (unsigned j = 0; j < s[4] && j < 4; j++) {
        unsigned id = s[45 + 84 * j] & 31;
        w[j] = (id == 15 || id == 23 || id == 31) ? m->custom[(id - 15) / 8]
                                                  : t_rom + id * 1024;
      }
      ma2_fm_add(c, w, l, r, len);
    }
    for (int i = 0; i < 8; i++) {
      wt_tick(m->wt + i, len, ma3, 0);
      if (m->wt[i].v[0])
        ma2_wt_add(m->wt + i, m->samples[i], l, r, len);
    }
    for (int i = 0; i < 2; i++)
      pcm_add(m->pcm + i, l, r, len);
    l += len;
    r += len;
    n -= len;
  }
}
static void render(ma2 *m, int16_t *out, size_t n, int ma3) {
  while (n) {
    unsigned len = n > 64 ? 64 : (unsigned)n;
    i32 l[64] = {0}, r[64] = {0};
    mix(m, l, r, len, ma3);
    for (unsigned i = 0; i < len; i++) {
      *out++ = (int16_t)clip(l[i]);
      *out++ = (int16_t)clip(r[i]);
    }
    n -= len;
  }
}

/* Compact tone formats accepted by the original instrument loader. */
int ma2_unpack_fm(u8 out[81], const u8 *p, size_t n) {
  if (!out || !p || (n != 16 && n != 30) || ((p[1] & 7) > 1 && n != 30))
    return -1;
  memset(out, 0, 81);
  out[0] = p[0] >> 3;
  out[1] = (p[1] >> 5) & 1;
  out[2] = p[0] & 3;
  out[3] = p[1] >> 6;
  out[4] = p[1] & 7;
  for (int i = 0; i < (out[4] < 2 ? 2 : 4); i++) {
    const u8 *o = p + 2 + 7 * i;
    u8 *v = out + 5 + 19 * i;
    v[0] = o[0] >> 4;
    for (int k = 1; k <= 4; k++)
      v[k] = (o[0] >> (4 - k)) & 1;
    v[5] = o[1] >> 4;
    v[6] = o[1] & 15;
    v[7] = o[2] >> 4;
    v[8] = o[2] & 15;
    v[9] = o[3] >> 2;
    v[10] = o[3] & 3;
    v[11] = (o[4] >> 5) & 3;
    v[12] = (o[4] >> 4) & 1;
    v[13] = (o[4] >> 1) & 3;
    v[14] = o[4] & 1;
    v[15] = o[5] >> 4;
    v[16] = o[5] & 7;
    v[17] = o[6] >> 3;
    v[18] = o[6] & 7;
  }
  return 0;
}
/* 43 03 setup payload, starting at LFO/FB/ALG, before F7. */
int ma2_unpack_vma(u8 out[81], const u8 *v, size_t n) {
  if (!v || (n != 12 && n != 22))
    return -1;
  /* MA2 RVA 9370, case 1, writes a neutral octave in the converted
     instrument. The program's octave is stored separately. */
  u8 p[30] = {1, v[0] & 199};
  for (unsigned k = 0; k < (n - 2) / 5; k++) {
    const u8 *o = v + 2 + k * 5;
    u8 *d = p + 2 + k * 7;
    d[0] = (o[0] & 1) | ((o[0] & 4) ? 0 : o[1] & 240);
    d[1] = ((o[0] & 2) ? 64 : o[1] & 240) | (o[1] & 15);
    d[2] = o[2];
    d[3] = o[3];
    d[4] = ((o[4] & 56) << 1) | ((o[4] >> 5) & 6) | ((o[0] >> 3) & 1);
    d[5] = o[0] & 240;
    d[6] = ((o[4] & 7) << 3) | (k ? 0 : (v[0] >> 3) & 7);
  }
  return ma2_unpack_fm(out, p, n == 12 ? 16 : 30);
}
int ma2_unpack_wt(u8 out[40], const u8 *p, size_t n, u32 tune_value) {
  if (!out || !p || n != 14)
    return -1;
  memset(out, 0, 40);
  out[0] = p[0] >> 3;
  out[2] = p[0] & 1;
  out[3] = p[1] >> 6;
  out[4] = p[1] & 3;
  out[5] = (p[2] >> 3) & 1;
  out[7] = (p[2] >> 1) & 1;
  out[8] = p[2] & 1;
  out[9] = p[2] >> 4;
  out[10] = p[3] >> 4;
  out[11] = p[3] & 15;
  out[12] = p[4] >> 4;
  out[13] = p[4] & 15;
  out[14] = p[5] >> 2;
  out[15] = p[5] & 3;
  out[16] = (p[6] >> 1) & 3;
  out[17] = p[6] & 1;
  out[18] = (p[6] >> 5) & 3;
  out[19] = (p[6] >> 4) & 1;
  for (int i = 0; i < 3; i++)
    wr(out + 20 + 4 * i, p[7 + 2 * i] * 256u + p[8 + 2 * i]);
  out[32] = p[13];
  wr(out + 36, tune_value << 6);
  return 0;
}
const u8 *ma2_preset(unsigned program) {
  return program < 128 ? t_melody + 81 * program : NULL;
}
const u8 *ma2_percussion(unsigned note, unsigned *kind, unsigned *base) {
  if (note >= 128 || !kind || !base || t_perctype[note] > 1)
    return NULL;
  *kind = t_perctype[note];
  *base = t_percnote[note];
  return *kind ? t_percwt + 40 * note : t_percussion + 81 * note;
}
u32 ma2_note(unsigned note) { return t_pitch[smaller(127, note)]; }
u8 ma2_attenuation(unsigned level) { return t_att[smaller(127, level)]; }
void ma2_pcm_gain(ma2_pcm *p, u8 attenuation, u8 pan) {
  u8 a[3] = {attenuation, 0, 0};
  set_pan(a + 1, pan, 0, 0);
  p->left = (i32)t_gain[smaller(192, a[0] + a[1])];
  p->right = (i32)t_gain[smaller(192, a[0] + a[2])];
}
int16_t ma2_output(int32_t sample, uint16_t gain) {
  return (int16_t)q15(clip(sample), gain);
}
void ma2_tick(ma2_fm *c, unsigned n) { tick(c, n, 0, NULL); }
void ma2_wt_tick(ma2_wt *c, unsigned n) { wt_tick(c, n, 0, 0); }
void ma2_mix(ma2 *m, int32_t *l, int32_t *r, size_t n) { mix(m, l, r, n, 0); }
void ma2_render(ma2 *m, int16_t *out, size_t n) { render(m, out, n, 0); }
void ma3_tick(ma2_fm *c, unsigned n) { tick(c, n, 1, NULL); }
void ma5_fm_tick(ma2_fm *c, unsigned n, const uint8_t pitch[8]) {
  tick(c, n, 1, pitch);
}
void ma5_wt_tick(ma2_wt *c, unsigned n) { wt_tick(c, n, 1, 1); }
void ma3_wt_tick(ma2_wt *c, unsigned n) { wt_tick(c, n, 1, 0); }
void ma3_mix(ma2 *m, int32_t *l, int32_t *r, size_t n) { mix(m, l, r, n, 1); }
void ma3_render(ma2 *m, int16_t *out, size_t n) { render(m, out, n, 1); }
