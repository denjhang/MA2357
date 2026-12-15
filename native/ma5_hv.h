#ifndef MA5_HV_H
#define MA5_HV_H
#include <stdint.h>

/* Each active oscillator references a caller-owned 1024-sample cycle. */
typedef struct {
  const int16_t *wave;
  uint32_t step, phase, gain;
} ma5_hv_osc;

typedef struct {
  ma5_hv_osc osc[8];
  int32_t history[4], excitation;
  uint32_t gain[2], level;
  uint8_t noisy;
  uint8_t reset, pending;
  uint32_t stage, age, duration, decay;
} ma5_hv;

/* Returns 1 when the caller must install new oscillator parameters. */
int ma5_hv_envelope(ma5_hv *v, const uint32_t *release, uint32_t count);

/* Update once per hardware block, then accumulate individual samples. */
void ma5_hv_excitation(ma5_hv *v, int16_t sample);
void ma5_hv_gain(ma5_hv *v, uint32_t bus, uint16_t level, uint16_t left,
                 uint16_t right, int mute, int center, int bypass);
void ma5_hv_mix(ma5_hv *v, int32_t *left, int32_t *right);
#endif
