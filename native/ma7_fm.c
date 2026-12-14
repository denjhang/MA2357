#include "ma7_fm.h"
#include <string.h>

static void envelope(ma7_operator *op) {
  uint32_t rate;
  switch (op->stage) {
  case MA5_SHORT_NOTE:
    op->phase = 0;
    op->level += op->attack;
    if (op->level >= 0x80000000u)
      op->level = 0x80000000u;
    op->stage = MA7_RELEASE;
    return;
  case MA7_KEY_ON:
    op->phase = 0;
    op->stage = MA7_ATTACK;
    return;
  case MA7_ATTACK:
    op->level += op->attack;
    if (op->level >= 0x80000000u) {
      op->level = 0x80000000u;
      op->stage = MA7_DECAY;
    }
    return;
  case MA7_DECAY:
    rate = op->decay;
    break;
  case MA7_SUSTAIN:
    rate = op->sustain;
    break;
  case MA7_RELEASE:
    rate = op->hold ? op->sustain : op->release;
    break;
  default:
    return;
  }
  op->level = (uint32_t)(((uint64_t)op->level * rate) >> 30);
  if (!op->level)
    op->stage = MA7_OFF;
  else if (op->stage == MA7_DECAY && op->level <= op->threshold)
    op->stage = MA7_SUSTAIN;
}

static int32_t multiply(int x, int y, int shift) {
  return (int32_t)((uint32_t)x * y) >> shift;
}
static int sample(ma7_operator *op, int modulation, int ma5) {
  if (!op->stage)
    return 0;
  envelope(op);
  static const unsigned mask[8] = {1023, 1023, 1023, 1023,
                                   1023, 1023, 1022, 1020};
  unsigned i =
      ((op->phase >> 22) + ((modulation >> 3) & mask[op->mask])) & 1023;
  if (ma5)
    i = (((op->phase >> 20) + (unsigned)(modulation >> 1)) >> 2) & 1023;
  op->phase += op->step;
  return multiply(multiply(op->level >> 16, op->gain, 15), op->wave[i], 15);
}

static int feedback(ma7_fm *v, unsigned i, int ma5) {
  int32_t *h = v->history[i];
  unsigned shift = v->feedback[i];
  int x = sample(v->op + 2 * i,
                 shift ? (int32_t)((uint32_t)h[0] + h[1]) >> shift : 0, ma5);

  h[1] = ma5 || shift ? h[0] : 0;
  h[0] = ma5 || shift ? x : 0;
  return x;
}

static int network(ma7_fm *v, unsigned alg, int ma5, ma7_lpf *f) {
  static const unsigned carriers[] = {2, 3, 15, 8, 8, 10, 9, 13};
  int op[4];
  op[0] = feedback(v, 0, ma5);
  op[1] = sample(v->op + 1, alg == 0 || alg == 4 || alg == 5 ? op[0] : 0, ma5);
  if (alg >= 2) {
    /* With both feedback paths off, MA5 algorithm 5 keeps the old second pair.
     */
    op[2] = ma5 && alg == 5 && !v->feedback[0] && !v->feedback[1]
                ? sample(v->op + 2, 0, 1)
            : alg == 2 || alg == 5 ? feedback(v, 1, ma5)
                                   : sample(v->op + 2, op[1], ma5);
    op[3] = sample(v->op + 3,
                   alg == 2 || alg == 7 ? 0
                   : alg == 3           ? op[0] + op[2]
                                        : op[2],
                   ma5);
  }
  int sum = 0;
  for (unsigned j = 0; j < 4; j++)
    if (carriers[alg] & (1u << j))
      sum += f ? ma5_lpf_step(f + j, op[j]) : op[j];
  return sum;
}
int ma5_fm_run(ma7_fm *v, unsigned alg, ma7_lpf filters[4], int32_t *l,
               int32_t *r, size_t n, unsigned shift) {
  if (alg > 7 || shift > 31 || v->feedback[0] > 31 || v->feedback[1] > 31)
    return 0;
  for (unsigned i = 0; i < (alg < 2 ? 2 : 4); i++) {
    if (v->op[i].stage > MA5_SHORT_NOTE || v->op[i].mask > 7 ||
        (v->op[i].stage && !v->op[i].wave))
      return 0;
  }
  int64_t gl = ((uint64_t)v->volume * v->send[0]) >> 15;
  int64_t gr = ((uint64_t)v->volume * v->send[1]) >> 15;
  for (size_t i = 0; i < n; i++) {
    int x = network(v, alg, 1, filters);
    l[i] = (int32_t)((uint32_t)l[i] + ((uint32_t)((x * gl) >> 15) << shift));
    r[i] = (int32_t)((uint32_t)r[i] + ((uint32_t)((x * gr) >> 15) << shift));
  }
  return 1;
}

int ma7_fm_run(ma7_fm *v, unsigned algorithm, int filtered, const int32_t *amp,
               int32_t *l, int32_t *r, int32_t *fx, size_t n) {
  if ((filtered && (!v->filter || !v->filter->coeff || !v->filter->lfo ||
                    !v->filter->noise || v->filter->stage > MA7_RELEASE)) ||
      algorithm > 7 || v->feedback[0] > 31 || v->feedback[1] > 31)
    return 0;
  for (unsigned i = 0; i < (algorithm < 2 ? 2 : 4); i++) {
    ma7_operator *op = v->op + i;
    if (op->mask >= 8 || op->stage > MA7_RELEASE || (op->stage && !op->wave))
      return 0;
  }
  int gain[3];
  for (int j = 0; j < 3; j++)
    gain[j] = (v->volume * v->send[j]) >> 15;
  const int mix_shift[] = {0, 1, 2, 1, 0, 1, 1, 2};
  int shift = filtered ? 0 : mix_shift[algorithm];
  for (size_t i = 0; i < n; i++) {
    int sum = network(v, algorithm, 0, NULL);
    int x = sum >> shift;
    if (filtered)
      x = ma7_lpf_step(v->filter, x);
    int y = filtered ? (int32_t)(((int64_t)x * amp[i]) >> 15)
                     : multiply(x, amp[i], 15);
    int32_t *out[] = {l, r, fx};
    for (int j = 0; j < 3; j++)
      out[j][i] = filtered ? (int32_t)(((int64_t)y * gain[j]) >> (15 - shift))
                           : multiply(y, gain[j], 15 - shift);
  }
  return 1;
}

static int32_t clip24(int64_t v) {
  return v > 8388607 ? 8388607 : v < -8388608 ? -8388608 : (int32_t)v;
}
static int32_t random_cutoff(ma7_lpf *f) {
  if (!f->depth)
    return 0;
  uint32_t old = *f->noise;
  *f->noise = (old << 1) + (((old >> 31) ^ (old >> 2)) | (!old));
  return (int32_t)((uint32_t)(int32_t)(int16_t)(old >> 16)
                   << ((f->depth + 7) & 31));
}
int32_t ma7_lpf_step(ma7_lpf *f, int32_t input) {
  uint32_t old = f->phase;
  if (f->stage == MA7_KEY_ON) {
    f->cutoff = f->initial;
    if (f->restart == 1)
      f->phase = 0;
    f->random_target = random_cutoff(f);
    f->random_value = 0;
    f->stage = MA7_ATTACK;
  } else {
    f->phase += f->step;
    if (!f->stage)
      f->cutoff = 0;
    else if (f->stage <= MA7_RELEASE &&
             !(f->stage == MA7_RELEASE && f->hold && f->pedal)) {
      unsigned j = f->stage - MA7_ATTACK;
      int t = f->target[j], v = f->cutoff;
      int64_t step = f->rate[j];
      int64_t next = v < t ? v + step : v > t ? v - step : v;
      if (j < 2 && step && (v < t ? next >= t : next <= t)) {
        f->cutoff = t;
        f->stage++;
      } else
        f->cutoff = (int32_t)next;
    }
  }
  uint32_t mod;
  if (f->random_mode) {
    if (old > f->phase)
      f->random_target = random_cutoff(f);
    f->random_value =
        (int32_t)((uint32_t)f->random_value +
                  (f->random_value < f->random_target ? (uint32_t)f->random_step
                                                      : 0u - f->random_step));
    mod = f->random_value;
  } else
    mod = (uint32_t)f->lfo[f->phase >> 20] << 17;
  int index = (int32_t)((uint32_t)f->cutoff + mod) >> 17;
  int k = f->coeff[index < 8 ? 8 : index > 8184 ? 8184 : index];
  int x = clip24(input + (((int64_t)f->first * f->q) >> 13));
  int y = clip24((int64_t)f->second + x);
  f->first = clip24(f->first - (((int64_t)y * k) >> 13));
  f->second = clip24(f->second + (((int64_t)f->first * k) >> 13));
  return f->second;
}
static int clip20(int64_t x) {
  return x > 524287 ? 524287 : x < -524288 ? -524288 : (int)x;
}
int32_t ma5_lpf_step(ma7_lpf *f, int32_t input) {
  uint32_t old = f->phase;
  if (f->stage == MA7_KEY_ON) {
    f->cutoff = f->initial;
    if (f->restart == 1 && !f->random_mode)
      f->phase = 0;
    f->stage = MA7_ATTACK;
  } else {
    f->phase += f->step;
    if (f->stage < MA7_ATTACK || f->stage > MA7_RELEASE)
      f->cutoff = 0;
    else {
      unsigned j = f->stage - MA7_ATTACK;
      int t = f->target[j], v = f->cutoff;
      int64_t step = f->rate[j];
      int64_t next = v < t ? v + step : v > t ? v - step : v;
      if (j < 2 && step && (v < t ? next >= t : next <= t))
        f->stage++;
      f->cutoff = (int32_t)next;
    }
  }
  if (old > f->phase)
    f->random_target = random_cutoff(f);
  uint32_t mod;
  if (f->random_mode) {
    f->random_value =
        (int32_t)((uint32_t)f->random_value +
                  (f->random_value < f->random_target ? (uint32_t)f->random_step
                                                      : 0u - f->random_step));
    mod = f->random_value;
  } else
    mod = (uint32_t)f->lfo[f->phase >> 20] << 17;
  int index = (int32_t)((uint32_t)f->cutoff + mod) >> 17;
  unsigned code = (f->coeff[index < 8      ? 8
                            : index > 8184 ? 8184
                                           : index] >>
                   1) +
                  4096u;
  int k = (((code & 255) + 256) * 16) >> ((code >> 8 & 31) ^ 31);
  int x = clip20((input >> 1) + (((int64_t)f->first * f->q) >> 13));
  int y = clip20((int64_t)f->second + x);
  f->first = clip20(f->first + ((-(int64_t)y * k) >> 13));
  f->second = clip20(f->second + (((int64_t)f->first * k) >> 13));
  int z = f->second * 2;
  return z > 32767 ? 32767 : z < -32768 ? -32768 : z;
}
/* Expand a hardware-format FM patch into the 140-byte SetVoice layout.
   The low rate bit only participates if the high nibble is nonzero. */
static uint8_t rate5(unsigned high, unsigned low) {
  return high ? (high << 1) | (low & 1) : 0;
}
int ma7_patch(uint8_t out[140], const uint8_t *p, size_t n, unsigned channel,
              int extended) {
  if (!p || n < 2 || channel >= 64)
    return 0;
  unsigned ops = (p[1] & 7) < 2 ? 2 : 4;
  size_t end = 2 + 10 * ops;
  if (n != end && n != end + 16)
    return 0;
  memset(out, 0, 140);
  out[0] = p[0] >> 3;
  out[1] = p[1] >> 5 & 1;
  out[2] = p[1] >> 4 & 1;
  out[3] = p[0] & 3;
  out[4] = p[1] >> 6;
  out[5] = p[1] & 7;
  out[6] = channel >= 32 && extended ? 0 : p[1] >> 3 & 1;
  for (unsigned j = 0; j < ops; j++) {
    const uint8_t *v = p + 2 + j * 10;
    uint8_t op[] = {v[0] >> 3 & 1,
                    v[0] >> 2 & 1,
                    v[0] >> 1 & 1,
                    v[0] & 1,
                    rate5(v[2] >> 4, v[5] >> 3),
                    rate5(v[1] & 15, v[5] >> 2),
                    rate5(v[0] >> 4, v[5] >> 1),
                    rate5(v[1] >> 4, v[5]),
                    v[2] & 15,
                    v[3] >> 2,
                    v[3] & 3,
                    v[4] >> 5 & 3,
                    v[4] >> 4 & 1,
                    v[4] >> 1 & 3,
                    v[4] & 1,
                    v[9] >> 4,
                    v[9] & 15,
                    v[6] >> 3,
                    j % 2 ? 0 : v[6] & 7,
                    v[7] >> 2 & 7,
                    v[8],
                    v[7] & 3};
    memcpy(out + 8 + 24 * j, op, sizeof op);
  }
  if (n > end) {
    const uint8_t *f = p + end;
    out[108] = f[0] & 31;
    for (int i = 0; i < 5; i++) {
      out[112 + 4 * i] = f[3 + 2 * i];
      out[113 + 4 * i] = f[2 + 2 * i] & 31;
    }
    for (int i = 0; i < 4; i++) {
      out[104 + i] = f[12 + i] >> 7;
      out[132 + i] = f[12 + i] & 31;
    }
    out[136] = f[1] >> 5;
    out[137] = f[1] >> 4 & 1;
    out[138] = f[1] & 7;
    out[139] = f[1] >> 3 & 1;
  }
  return 1;
}
