/* Single-play Phrase timer. MA2 1dbc0 / MA3 15670, MA3 12740.
   The timer queues commands before both halves of its 20 ms audio block. */
#include "ma_phrase_play.h"

typedef struct {
  unsigned voice, volume, pan, mod, bend_range, note;
  int octave, dirty;
  uint32_t off;
  unsigned int parts, low, high;
} phrase_channel;

typedef struct {
  const ma_phrase *phrase;
  ma_phrase_command command;
  void *context;
  uint32_t tick;
  unsigned channel;
  int ok, sent;
  phrase_channel ch[4];
} timer;

static void emit(timer *t, unsigned op, unsigned ch, unsigned v, unsigned e) {
  if (t->ok && !t->command(t->context, t->tick, op, ch, v, e))
    t->ok = 0;
  t->sent = 1;
}

static void send(timer *t, unsigned op, unsigned v, unsigned e) {
  emit(t, op, t->channel + t->phrase->slot * 4u, v, e);
}

static void bind_voice(timer *t, phrase_channel *ch) {
  if (ch->dirty) {
    const ma_phrase_voice *p = &t->phrase->voice[ch->voice];
    send(t, 6, p->bank, p->program);
    ch->dirty = 0;
  }
}

static void release(timer *t, phrase_channel *ch) {
  if (ch->off != UINT32_MAX) {
    send(t, 4, ch->note, 0);
    ch->off = UINT32_MAX;
  }
}

/* 126c0, 13350. The first global commands address the mixer. */
static void start(timer *t) {
  emit(t, 24, 0, 0, 0);
  emit(t, 23, 127, 0, 0);
  for (unsigned i = 0; i < 4; ++i) {
    t->channel = i;
    t->ch[i] = (phrase_channel){.volume = 100, .pan = 64, .bend_range = 2,
                                .dirty = 1, .off = UINT32_MAX};
    send(t, 12, 0, 0);
    send(t, 8, 100, 0);
    send(t, 10, 100, 0);
    send(t, 9, 64, 0);
    send(t, 7, 0, 0);
    send(t, 18, 2, 0);
    send(t, 17, 8192, 0);
  }
}

static void change(timer *t, unsigned *reg, unsigned op, unsigned value) {
  if (*reg != value) {
    *reg = value;
    send(t, op, value, 0);
  }
}

/* 13130 latches both halves. The write to either half dispatches a new
   update once both registers have been supplied. */
static void exclusive(timer *t, const uint8_t *p, size_t n) {
  if (n != 6 || p[0] != 0x43 || p[5] != 0xf7)
    return;
  t->channel = p[3] & 3u;
  phrase_channel *ch = &t->ch[t->channel];
  if (p[1] == 4 && p[2] == 2 && p[4] < 25)
    change(t, &ch->bend_range, 18, p[4]);
  if (p[1] != 3 || p[2] != 0x90)
    return;
  switch (p[3] & 0xf0) {
  case 0xb0:
    ch->parts |= 1;
    ch->low = p[4];
    break;
  case 0xc0:
    ch->parts |= 2;
    ch->high = p[4];
    break;
  default:
    return;
  }
  if (ch->parts == 3) {
    uint32_t value = UINT32_C(0x80000000) | ((ch->high & 0xdfu) << 8) | ch->low;
    if (ch->high & 32) {
      bind_voice(t, ch);
      send(t, 2, value, 127);
    } else {
      send(t, 5, value, 0);
    }
  }
}

/* 3f740 and 3f750, then 12ea0..13010. */
static void control(timer *t, unsigned cmd, unsigned v) {
  static const uint8_t volume[16] = {0, 0, 31, 39, 47, 55, 63, 71,
                                     79, 87, 95, 103, 111, 119, 127, 127};
  static const uint8_t mod[16] = {0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4};
  t->channel = cmd >> 6;
  phrase_channel *ch = &t->ch[t->channel];
  switch (cmd & 0x30) {
  case 0:
    change(t, &ch->volume, 8, volume[cmd & 15]);
    break;
  case 0x20:
    change(t, &ch->mod, 7, mod[cmd & 15]);
    break;
  case 0x30:
    switch (cmd & 15) {
    case 0:
      if (ch->voice != (v & 3)) {
        ch->voice = v & 3;
        ch->dirty = 1;
      }
      break;
    case 2:
      ch->octave = v <= 4 ? (int)v : v >= 0x81 && v <= 0x84 ? 128 - (int)v : 0;
      break;
    case 4:
      send(t, 17, (v & 127) << 7, 0);
      break;
    case 10:
      change(t, &ch->pan, 9, v & 127);
      break;
    case 11:
      change(t, &ch->volume, 8, v & 127);
      break;
    }
    break;
  }
}

static int duration(const uint8_t **p, const uint8_t *end, uint32_t *n) {
  if (*p >= end)
    return 0;
  unsigned v = *(*p)++;
  if (v & 128) {
    if (*p >= end)
      return 0;
    v = ((v & 127) + 1) * 128 + *(*p)++;
  }
  *n = v;
  return 1;
}

static int event(timer *t, const uint8_t **cursor, const uint8_t *end) {
  const uint8_t *p = *cursor;
  if (end - p < 2)
    return 0;
  unsigned op = *p++;
  if (op == 0xff) {
    if (*p++ == 0xf0) {
      if (p == end)
        return 0;
      unsigned n = *p++;
      if ((size_t)(end - p) < n)
        return 0;
      exclusive(t, p, n);
      p += n;
    }
  } else if (!op) {
    unsigned cmd = *p++;
    unsigned v = 0;
    if ((cmd & 0x30) == 0x30) {
      if (p == end)
        return 0;
      v = *p++;
    }
    control(t, cmd, v);
  } else {
    uint32_t gate = 0;
    if (!duration(&p, end, &gate))
      return 0;
    t->channel = op >> 6;
    phrase_channel *ch = &t->ch[t->channel];
    bind_voice(t, ch);
    if (gate) {
      int note = (ch->octave + 3 + (int)((op >> 4) & 3)) * 12 + (int)(op & 15);
      ch->note = note < 0 ? 0u : note > 127 ? 127u : (unsigned)note;
      ch->off = t->tick + gate;
      send(t, 1, ch->note, 127);
    }
  }
  *cursor = p;
  return t->ok;
}

int ma_phrase_play(const ma_phrase *phrase, ma_phrase_command command,
                   ma_phrase_block block, void *context) {
  if (!phrase || !phrase->sequ.data || !command || phrase->slot > 3 ||
      phrase->ticks < 2 || phrase->ticks > INT32_MAX / 20u)
    return 0;
  timer t = {.phrase = phrase, .command = command, .context = context, .ok = 1};
  const uint8_t *p = phrase->sequ.data, *end = p + phrase->sequ.size;
  uint32_t due = 0;
  if (!duration(&p, end, &due))
    return 0;
  start(&t);
  for (; t.tick <= phrase->ticks && t.ok; ++t.tick) {
    for (t.channel = 0; t.channel < 4; ++t.channel) {
      phrase_channel *ch = &t.ch[t.channel];
      if (ch->off <= t.tick)
        release(&t, ch);
    }
    while (due == t.tick) {
      if (!event(&t, &p, end))
        return 0;
      if (p == end)
        break;
      uint32_t delta;
      if (!duration(&p, end, &delta))
        return 0;
      due += delta;
    }
    if (t.tick == phrase->ticks) {
      if (p != end || due != t.tick)
        return 0;
      for (t.channel = 0; t.channel < 4; ++t.channel)
        release(&t, &t.ch[t.channel]);
      for (unsigned i = 0; i < 16; ++i)
        emit(&t, 12, i, 0, 0);
      return t.ok;
    }
    if (!t.sent)
      emit(&t, 30, 0, 0, 0);
    if (!t.ok || (block && !block(context, t.tick)))
      return 0;
    t.sent = 0;
  }
  return 0;
}
