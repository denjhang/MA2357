#ifndef MA5_HV_H
#define MA5_HV_H
#include <stdint.h>

/* Each active oscillator references a caller-owned 1024-sample cycle. */
typedef struct {
  const int16_t *wave;
  uint32_t step, phase;
  int32_t gain;
} ma5_hv_osc;

typedef struct {
  ma5_hv_osc osc[8];
  int32_t history[4], excitation;
  uint32_t gain[2], level;
  uint8_t noisy;
  uint8_t reset, pending;
  uint32_t stage, age, duration, decay;
  uint32_t channel[2], latched[2];
} ma5_hv;

typedef struct {
  uint8_t data[48]; /* eight WS/sign pairs, then eight TL/block/FNUM records */
  uint8_t pending, noisy, shift, bypass;
  uint16_t frequency;
  uint32_t pitch, rate, decay[2];
} ma5_hv_patch;

/* Call on envelope restart or live parameter refresh. Keeps phase intact. */
int ma5_hv_setup(ma5_hv *v, const ma5_hv_patch *p,
                 const int16_t *const waves[32]);
/* Once per render call. A true result requests a live setup without reset. */
int ma5_hv_refresh(ma5_hv *v, uint8_t next_noisy);

/* Returns 1 when the caller must install new oscillator parameters. */
int ma5_hv_envelope(ma5_hv *v, const uint32_t *release, uint32_t count);

/* Update once per hardware block, then accumulate individual samples. */
void ma5_hv_excitation(ma5_hv *v, int16_t sample);
void ma5_hv_channel(ma5_hv *v, uint32_t level, uint32_t left,
                    uint32_t right, int mute, int center);
void ma5_hv_gain(ma5_hv *v, uint32_t bus, int bypass);
void ma5_hv_mix(ma5_hv *v, int32_t *left, int32_t *right);
#endif
