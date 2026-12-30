/* Single Phrase player for the stock MA2/MA3 software synthesizers. */
#include "ma_phrase_render.h"
#include "ma_phrase_play.h"
#include "ma2.h"
#include "ma_mobile_pitch.h"
#include <math.h>

typedef struct {
  unsigned active, bound, volume, expression, pan, mod, bank, program, range;
  uint32_t pitch, bend;
} channel;

typedef struct {
  ma2 engine;
  const ma_phrase *phrase;
  ma_phrase_audio sink;
  void *ctx;
  unsigned model;
  channel ch[4];
  ma_phrase_result stats;
} player;

static uint8_t attenuation(const channel *s) {
  unsigned att = (unsigned)ma2_attenuation(s->volume) + ma2_attenuation(s->expression);
  return (uint8_t)(att > 192 ? 192 : att);
}

static void pitch(ma2_fm *fm, const channel *s) {
  ma2_pitch(fm, (uint8_t)(s->pitch >> 16), (uint16_t)s->pitch, s->bend);
}

static uint32_t extended_pitch(unsigned value) {
  unsigned fnum = ((value & 1023u) * 0x10911u) >> 16;
  unsigned block = (value >> 10) & 7;
  if (fnum > 1023) {
    fnum >>= 1;
    if (block < 7)
      ++block;
  }
  return (block << 16) | fnum;
}

static int instrument(player *p, ma2_fm *fm, const channel *s) {
  if (s->bank == 0)
    return ma2_voice(fm, ma2_preset(s->program), 81) == 0;
  if (s->program >= 4)
    return 0;
  uint8_t raw[30], expanded[81];
  size_t n = ma_phrase_patch(&p->phrase->voice[s->program], raw);
  return n && !ma2_unpack_fm(expanded, raw, n) && !ma2_voice(fm, expanded, 81);
}

static int command(void *ctx, uint32_t tick, uint32_t op, uint32_t index,
                   uint32_t value, uint32_t extra) {
  player *p = ctx;
  (void)tick;
  if (op == 23 || op == 24 || op == 30)
    return 1;
  if ((index >> 2) != p->phrase->slot)
    return op == 12;
  channel *s = &p->ch[index & 3];
  ma2_fm *fm = &p->engine.fm[15 - index];
  switch (op) {
  case 12:
    ma2_key(fm, 255);
    s->active = 0;
    break;
  case 6:
    s->bank = value;
    s->program = extra;
    break;
  case 7:
    s->mod = value;
    if (s->bound)
      ma2_vibrato(fm, (uint8_t)value);
    break;
  case 8:
  case 10:
    if (op == 8)
      s->volume = value;
    else
      s->expression = value;
    if (s->bound)
      ma2_volume(fm, attenuation(s));
    break;
  case 9:
    s->pan = value;
    if (s->bound)
      ma2_pan(fm, (uint8_t)value);
    break;
  case 18:
    s->range = value;
    break;
  case 17:
    s->bend = (uint32_t)(0.5 + 65536.0 * exp2(((int)value - 8192) * (int)s->range / 98304.0));
    if (s->bound)
      pitch(fm, s);
    break;
  case 5:
    s->pitch = extended_pitch(value);
    pitch(fm, s);
    /* fall through */
  case 4:
    ma2_key(fm, 0);
    s->active = 0;
    break;
  case 1:
  case 2:
    if (op == 1) {
      p->stats.notes++;
      /* MA2 27910 / MA3 1fb60 retain the preset program number
         in Phrase mode. Some effect patches use a narrower key scale. */
      s->pitch = mobile_program_pitch(s->program, value);
    } else {
      p->stats.extended++;
      s->pitch = extended_pitch(value);
    }
    if (s->active) {
      ma2_volume(fm, attenuation(s));
      pitch(fm, s);
      p->stats.legato++;
      break;
    }
    if (!instrument(p, fm, s)) {
      p->stats.skipped++;
      break;
    }
    ma2_volume(fm, attenuation(s));
    ma2_pan(fm, (uint8_t)s->pan);
    ma2_sustain(fm, 0);
    ma2_vibrato(fm, (uint8_t)s->mod);
    pitch(fm, s);
    ma2_key(fm, 1);
    /* The controller binding survives key-off during the release tail. */
    s->bound = 1;
    s->active = 1;
    break;
  default:
    return 0;
  }
  return 1;
}

/* With Phrase master set to 127 the final sample is saturated at unity. */
static int block(void *ctx, uint32_t tick) {
  player *p = ctx;
  unsigned n = p->model == 3 ? 480 : 441;
  (void)tick;
  for (unsigned i = 0; i < 2; ++i) {
    int16_t pcm[960];
    (p->model == 3 ? ma3_render : ma2_render)(&p->engine, pcm, n);
    for (unsigned j = 0; j < 2 * n; ++j) {
      int x = pcm[j];
      unsigned mag = (unsigned)(x < 0 ? -x : x);
      if (mag > p->stats.peak)
        p->stats.peak = mag;
    }
    if (!p->sink(p->ctx, pcm, n))
      return 0;
    p->stats.frames += n;
  }
  return 1;
}

int ma_phrase_render(const ma_phrase *phrase, unsigned model, ma_phrase_audio sink,
                     void *ctx, ma_phrase_result *out) {
  if (!phrase || !sink || !out || (model != 2 && model != 3) ||
      phrase->ticks > UINT32_MAX / 960u)
    return 0;
  player p = {.phrase = phrase, .sink = sink, .ctx = ctx, .model = model};
  ma2_init(&p.engine);
  /* As in HPS, the FM gate at offset 24 starts in the legacy mode.
     A Mobile gate would retain a different phase on a second attack. */
  for (unsigned i = 0; i < 16; ++i) {
    p.engine.fm[i].v[24] = 0;
    ma2_key(&p.engine.fm[i], 255);
  }
  if (!ma_phrase_play(phrase, command, block, &p))
    return 0;
  *out = p.stats;
  return 1;
}
