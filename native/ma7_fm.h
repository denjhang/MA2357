#ifndef MA7_FM_H
#define MA7_FM_H
#include <stddef.h>
#include <stdint.h>
enum {
  MA7_OFF,
  MA7_KEY_ON,
  MA7_ATTACK,
  MA7_DECAY,
  MA7_SUSTAIN,
  MA7_RELEASE,
  MA5_SHORT_NOTE
};
typedef struct {
  const int16_t *wave; /* 1024 samples */
  uint32_t phase, step, level, attack, decay, sustain, release, threshold;
  int32_t gain;
  uint8_t stage, mask, hold;
} ma7_operator;
typedef struct {
  const int32_t *coeff, *lfo; /* 8192 coefficients, 4096 LFO samples */
  uint32_t *noise;            /* shared across voices */
  int32_t first, second, cutoff;
  uint32_t phase, step;
  int32_t rate[4], q, initial, target[4], random_target, random_value,
      random_step;
  uint8_t stage, restart, hold, pedal, random_mode, depth;
} ma7_lpf;
int32_t ma7_lpf_step(ma7_lpf *f, int32_t input);
typedef struct {
  ma7_operator op[4];
  int32_t history[2][2];
  uint32_t feedback[2], volume, send[3];
  ma7_lpf *filter;
} ma7_fm;
/* One voice. Output is replaced, not accumulated. Both feedback shifts
   and the algorithm must be fixed for the duration of the block. */
int ma7_fm_run(ma7_fm *voice, unsigned algorithm, int filtered,
               const int32_t *amplitude, int32_t *left, int32_t *right,
               int32_t *fx, size_t n);
/* MA5 uses the same decoded operators. Stage MA5_SHORT_NOTE advances
   directly to release. Filters, if supplied, are indexed by operator. */
int ma5_fm_run(ma7_fm *voice, unsigned algorithm, ma7_lpf filters[4],
               int32_t *left, int32_t *right, size_t n, unsigned shift);
int32_t ma5_lpf_step(ma7_lpf *f, int32_t input);
int ma7_patch(uint8_t out[140], const uint8_t *p, size_t n, unsigned channel,
              int extended);
#endif
