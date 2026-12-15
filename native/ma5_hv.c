#include "ma5_hv.h"
#include <math.h>
#include <string.h>

/* SMW5 c946e. A partial update retains the previous waveform selectors. */
unsigned ma5_hv_command(uint8_t out[39], const uint8_t *frame, unsigned size,
                        uint8_t indicators, uint8_t channel) {
  if ((size != 1 && size != 28 && size != 36 && size != 37) ||
      (channel > 15 && channel != 127))
    return 0;
  unsigned start = size == 1 ? 536 : size == 28 ? 508 : 500;
  memmove(out + 2, frame, size);
  out[0] = start & 127;
  out[1] = 128 | (start >> 7);
  if (size != 1) {
    out[2 + 532 - start] = indicators & 3;
    if (channel != 127)
      out[2 + 533 - start] &= 63;
  }
  if (channel != 127 && (size == 1 || size == 37))
    out[size + 1] = (out[size + 1] & 112) | channel;
  out[size + 1] |= 128;
  return size + 2;
}

void ma5_hv_port_init(ma5_hv_port *h) {
  memset(h, 0, sizeof *h);
  ma5_hv_init48(&h->patch, h->release);
}

int ma5_hv_write(ma5_hv_port *h, unsigned address, uint8_t value) {
  if (address < 500 || address > 536)
    return 0;
  if (address == 536) {
    h->channel = value & 15;
    h->voice.reset |= (value >> 4) & 1;
    h->mute = (value >> 5) & 1;
    h->patch.pending = (value >> 6) & 1;
  } else {
    h->regs[address - 500] = value;
    if (address == 535) {
      ma5_hv_decode(&h->patch, h->regs);
      h->center = (value >> 1) & 1;
    }
  }
  return 1;
}

int ma5_hv_block(ma5_hv_port *h, const int16_t *const waves[32], uint32_t bus,
                 uint32_t level, uint32_t left_pan, uint32_t right_pan,
                 uint32_t pitch, int32_t *left, int32_t *right, unsigned frames) {
  h->patch.pitch = pitch;
  ma5_hv_channel(&h->voice, level, left_pan, right_pan, h->mute, h->center);
  return ma5_hv_render(&h->voice, &h->patch, waves, bus, h->release, 10,
                       left, right, frames);
}

void ma5_hv_init48(ma5_hv_patch *p, uint32_t release[10]) {
  p->rate = 48000;
  p->decay[0] = 1067870819u; /* t_decay3[44], Q30 */
  p->decay[1] = 1u << 30;
  for (unsigned i = 0; i < 10; ++i)
    release[i] = 32768u - (32768u * i) / 9;
}

static uint16_t number(const uint8_t *d) {
  return (uint16_t)(((d[0] & 7) << 7) | (d[1] & 127));
}

void ma5_hv_decode(ma5_hv_patch *p, const uint8_t regs[36]) {
  for (unsigned i = 0; i < 8; ++i) {
    p->data[2*i] = regs[i] & 31;
    p->data[2*i+1] = (regs[i] >> 5) & 1;
    const uint8_t *src = regs + 8 + i*3;
    uint8_t *dst = p->data + 16 + i*4;
    uint16_t f = number(src + 1);
    dst[0] = src[0] & 127;
    dst[1] = (src[1] >> 3) & 7;
    dst[2] = (uint8_t)f;
    dst[3] = (uint8_t)(f >> 8);
  }
  p->shift = (regs[33] >> 3) & 7;
  p->frequency = number(regs + 33);
  p->noisy = (regs[35] >> 2) & 1;
  p->bypass = regs[35] & 1;
}

int ma5_hv_render(ma5_hv *v, const ma5_hv_patch *p,
                  const int16_t *const waves[32], uint32_t bus,
                  const uint32_t *release, uint32_t count,
                  int32_t *left, int32_t *right, unsigned frames) {
  if (!frames || frames > 64 || !p->rate || (count && !release))
    return 0;
  if (ma5_hv_refresh(v, p->noisy))
    ma5_hv_setup(v, p, waves);
  /* 6ddc takes both output gains before gate transitions. A new latch
     therefore affects the next block, even on mid-block restarts. */
  ma5_hv_gain(v, bus, p->bypass);
  if (!p->pending && v->stage > 1) {
    v->age = 0;
    v->stage = 1;
    ma5_hv_setup(v, p, waves);
  } else if (p->pending && !v->stage) {
    v->stage = 3;
    ma5_hv_setup(v, p, waves);
  }
  /* 1d060 returns the old high half. All bits of the shifted word
     participate in the feedback addition. */
  uint32_t x = v->noise_state;
  v->noise_state = 2u*x + (((x >> 31) ^ (x >> 2)) | (x == 0));
  ma5_hv_excitation(v, (int16_t)(x >> 16));
  for (unsigned i = 0; i < frames; ++i) {
    if (ma5_hv_envelope(v, release, count))
      ma5_hv_setup(v, p, waves);
    ma5_hv_mix(v, left + i, right + i);
  }
  return 1;
}

/* 6b48. Switching out of noise first releases the old bank. */
int ma5_hv_refresh(ma5_hv *v, uint8_t next_noisy) {
  if (next_noisy == 1)
    return v->noisy == 1;
  if (v->noisy == 1 && v->stage > 1) {
    v->age = 0;
    v->stage = 1;
  }
  return 0;
}

/* 63d0. Parameter writes and the active oscillator bank are separate. */
int ma5_hv_setup(ma5_hv *v, const ma5_hv_patch *p,
                 const int16_t *const waves[32]) {
  if (!p->rate)
    return 0;
  uint64_t f = p->shift < 64 ? (uint64_t)p->frequency << p->shift : 0;
  uint32_t hz = (uint32_t)((f * 48000) >> 20);
  if (!p->bypass)
    hz = (uint32_t)(((uint64_t)hz * p->pitch + 32768) >> 16);
  v->duration = p->rate / (hz ? hz : 1);
  v->noisy = p->noisy;
  v->pending = p->pending;
  v->decay = p->decay[!!p->noisy];
  for (unsigned i = 0; i < 2; ++i)
    v->latched[i] = v->channel[i];
  for (unsigned i = 0; i < 8; ++i) {
    const uint8_t *d = p->data + 16 + 4 * i;
    uint32_t n = d[2] | (uint32_t)d[3] << 8;
    int32_t gain = (int32_t)(32768 * pow(10.0, -0.0425 * (d[0] & 127)) + 0.5);
    ma5_hv_osc *o = &v->osc[i];
    o->wave = waves[p->noisy ? 0 : p->data[2*i] & 31];
    o->step = (196608000u / p->rate) * (n << (d[1] & 31));
    o->gain = p->data[2*i+1] == 1 ? -gain : gain;
  }
  return 1;
}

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
void ma5_hv_channel(ma5_hv *v, uint32_t level, uint32_t left,
                    uint32_t right, int mute, int center) {
  for (unsigned i = 0; i < 2; ++i) {
    uint32_t pan = i ? right : left;
    v->channel[i] = mute ? 0 : center ? level : (level * pan) >> 15;
  }
}

void ma5_hv_gain(ma5_hv *v, uint32_t bus, int bypass) {
  for (unsigned i = 0; i < 2; ++i)
    v->gain[i] = bypass ? bus : (uint32_t)(((uint64_t)bus * v->latched[i]) >> 15);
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
