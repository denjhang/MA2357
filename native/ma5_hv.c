#include "ma5_hv.h"

/* 7240. Stage 3 keeps the age inherited from the preceding release. */
int ma5_hv_envelope(ma5_hv *v, const uint32_t *release, uint32_t count) {
  if (v->reset == 1) {
    v->reset = 0;
    v->stage = v->level = 0;
  } else if (v->stage == 2 || v->stage == 3) {
    if (v->stage == 2)
      v->age = 0;
    v->stage = 5;
    v->level = 32768;
    for (unsigned i = 0; i < 8; ++i)
      v->osc[i].phase = 0;
    return 1;
  } else if (v->stage == 5 && !v->noisy) {
    v->level = (uint32_t)(((uint64_t)v->level * v->decay) >> 30);
    if (++v->age >= v->duration) {
      v->age = 0;
      v->stage = 1;
    }
  } else if (v->stage == 1) {
    if (++v->age < count) {
      v->level = (uint32_t)(((uint64_t)v->level * release[v->age]) >> 15);
    } else {
      v->level = 0;
      v->stage = !v->noisy && v->pending ? 3 : 0;
    }
  }
  return 0;
}

/* M5_EmuHw 6e83. The last tap combines the old fourth and new third
   stages. Preserve the separate signed shifts at each stage. */
void ma5_hv_excitation(ma5_hv *v, int16_t sample) {
  int32_t *h = v->history;
  int32_t a = (h[0] + sample) >> 1;
  int32_t b = (h[1] + a) >> 1;
  int32_t c = (h[2] + b) >> 1;
  v->excitation = (h[3] + b) >> 2;
  h[0] = sample;
  h[1] = a;
  h[2] = b;
  h[3] = c;
}

/* 6ccc and 6de3. Bypass overrides both the channel mute and the pan. */
void ma5_hv_gain(ma5_hv *v, uint32_t bus, uint16_t level, uint16_t left,
                 uint16_t right, int mute, int center, int bypass) {
  for (unsigned i = 0; i < 2; ++i) {
    uint32_t pan = i ? right : left;
    uint32_t channel = mute ? 0 : center ? level : (level * pan) >> 15;
    v->gain[i] = bypass ? bus : (uint32_t)(((uint64_t)bus * channel) >> 15);
  }
}

/* 6ee8..7224. The oscillator phase wraps modulo 2^32. A silent
   oscillator still advances when the voice envelope is nonzero. */
void ma5_hv_mix(ma5_hv *v, int32_t *left, int32_t *right) {
  if (!v->level)
    return;
  int32_t sum = 0;
  for (unsigned i = 0; i < 8; ++i) {
    ma5_hv_osc *o = &v->osc[i];
    if (o->gain) {
      int32_t x = o->wave[o->phase >> 22];
      if (v->noisy) {
        x += v->excitation;
        if (x < -32768)
          x = -32768;
        if (x > 32767)
          x = 32767;
      }
      sum += (int32_t)((int64_t)x * o->gain >> 15);
    }
    o->phase += o->step;
  }
  int32_t x = (int32_t)((int64_t)sum * v->level >> 15);
  int32_t *out[2] = {left, right};
  for (unsigned i = 0; i < 2; ++i) {
    int32_t y = (int32_t)((int64_t)x * v->gain[i] >> 15);
    *out[i] = (int32_t)((uint32_t)*out[i] + (uint32_t)y);
  }
}
