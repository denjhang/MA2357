/* Small HPS file driver for the MA-2 synthesis API. */
#include "ma2.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef struct {
  const u8 *p;
  size_t n;
} span;
typedef struct {
  u32 frame, order, gate;
  int ch, cmd, value;
} event;
typedef struct {
  u8 bank, pc, volume, expression, pan, mod;
  int octave;
} channel;
typedef struct {
  u8 bank, pc, voice[81];
} patch;
typedef struct {
  int used, ch, note;
  u32 off;
} slot;
typedef struct {
  ma2 engine;
  u32 rate;
  channel ch[20];
  struct {
    int16_t *pcm;
    size_t n;
  } clips[64];
  u32 atr_rate, stop[2], triggers;
  int owner[2];
  patch bank[256];
  slot slots[32];
  event *events;
  size_t count, capacity;
  unsigned track_index, tracks, voices, notes, skipped, custom, legato,
      extended;
  u32 start, end, clock, peak, clipped;
  unsigned regs[16];
  FILE *log, *states;
} player;
enum { NOTE = 64, NOP = 65, EXTEND = 66 };
static u32 be(const u8 *p) {
  return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}
static int take(span *s, size_t n, const u8 **data) {
  if (n > s->n)
    return 0;
  *data = s->p;
  s->p += n;
  s->n -= n;
  return 1;
}
static int byte(span *s) {
  const u8 *p;
  return take(s, 1, &p) ? *p : -1;
}
static int var(span *s) {
  int a = byte(s);
  if (a < 128)
    return a;
  int b = byte(s);
  return b < 0 ? -1 : ((a - 127) * 128) | (b & 127);
}
static int chunk(span *s, const u8 **id, span *body) {
  if (!take(s, 8, id))
    return 0;
  body->n = be(*id + 4);
  return take(s, body->n, &body->p);
}
static int unit(int x) {
  static const int ms[] = {1, 2, 4, 5, 10, 20, 40, 50};
  return (x & ~19) ? 0 : ms[(x & 3) + ((x & 16) ? 4 : 0)];
}
static u32 frames(player *p, u32 ms) {
  return (u32)(((uint64_t)ms * p->rate + 500) / 1000);
}
static int push(player *p, event e) {
  if (p->count >= 1000000)
    return 0;
  if (p->count == p->capacity) {
    size_t n = p->capacity ? p->capacity * 2 : 1024;
    event *tmp = realloc(p->events, n * sizeof(event));
    if (!tmp)
      return 0;
    p->events = tmp;
    p->capacity = n;
  }

  p->events[p->count++] = e;
  if (e.frame + e.gate > p->end)
    p->end = e.frame + e.gate;
  return 1;
}
/* 100161d0 inserts after ties. Only the next event of each track
   is queued. A subsequent zero delay goes behind all pending peers. */
/* 10016ff0 queues register key-offs separately via 10016f70. */
static int is_release(const event *e) {
  return e->cmd == EXTEND && !(e->value & 8192);
}
static int merge_tracks(player *p) {
  size_t cur[5] = {0}, end[5] = {0};
  unsigned serial[5] = {0, 1, 2, 3, 4};
  for (size_t i = 0; i < p->count; i++) {
    unsigned t = p->events[i].order;
    if (!end[t])
      cur[t] = i;
    end[t] = i + 1;
  }
  event *out = malloc(p->count * sizeof *out);
  if (!out)
    return 0;
  for (size_t i = 0; i < p->count; i++) {
    int pick = -1;
    for (int t = 0; t < 5; t++) {
      if (cur[t] >= end[t])
        continue;
      u32 ms = p->events[cur[t]].frame;
      if (pick < 0) {
        pick = t;
        continue;
      }
      event *a = p->events + cur[t], *b = p->events + cur[pick];
      if (ms < b->frame || (ms == b->frame && (is_release(a) != is_release(b)
                                                   ? is_release(a)
                                                   : serial[t] < serial[pick])))
        pick = t;
    }
    if (pick < 0) {
      free(out);
      return 0;
    }
    out[i] = p->events[cur[pick]++];
    serial[pick] = (unsigned)i + 5;
  }
  free(p->events);
  p->events = out;
  return 1;
}
static int exclusive(player *p, span *s, int setup) {
  int len = byte(s);
  const u8 *v;
  if (len <= 0 || !take(s, (size_t)len, &v))
    return 0;
  if (setup && (len == 18 || len == 28) && v[0] == 67 && v[1] == 3 &&
      v[len - 1] == 247) {
    if (p->voices >= 256)
      return 0;
    patch *tone = &p->bank[p->voices];
    tone->bank = v[3];
    tone->pc = v[4] & 127;
    if (ma2_unpack_vma(tone->voice, v + 5, (size_t)len - 6))
      return 0;
    tone->voice[0] = 16;
    p->voices++;
  } else
    p->skipped++;
  return 1;
}
static int sequence(player *p, span s, int tick, int gate, int audio,
                    u32 marker) {
  size_t bytes = s.n;
  u32 ms = 0;
  while (s.n) {
    if (bytes - s.n == marker && ms < p->start)
      p->start = ms;
    int delay = var(&s), a = byte(&s);
    if (delay < 0 || a < 0)
      return 0;
    ms += (u32)(delay * tick);
    if (ms > 3600000)
      return 0;
    event e = {ms,  audio ? 4 : p->tracks,
               0,   audio ? 16 : 4 * (int)p->track_index,
               NOP, 0};
    if (a == 255) {
      int type = byte(&s);
      if (type == 240) {
        int len = byte(&s);
        const u8 *v;
        if (len < 1 || !take(&s, (size_t)len, &v))
          return 0;
        if (!audio && len == 6 && v[0] == 67 && (v[1] == 2 || v[1] == 3) &&
            v[5] == 247) {
          unsigned hi = v[3] & 240;
          if (v[2] == 144 && (hi == 176 || hi == 192)) {
            e.ch = v[3] & 15;
            unsigned *reg = p->regs + e.ch;
            *reg = hi == 176 ? (*reg & 0xff00) | v[4]
                             : (*reg & 255) | ((unsigned)v[4] << 8);
            const u8 *q = s.p;
            if (s.n >= 10 && q[0] == 0 && q[1] == 255 && q[2] == 240 &&
                q[3] == 6 && q[4] == 67 && (q[5] == 2 || q[5] == 3) &&
                q[6] == 144 && q[7] == (v[3] ^ 0x70) && q[9] == 247) {
              *reg = hi == 192 ? (*reg & 0xff00) | q[8]
                               : (*reg & 255) | ((unsigned)q[8] << 8);
              s.p += 10;
              s.n -= 10;
            }
            e.cmd = EXTEND;
            e.value = (int)*reg;
          } else if (v[2] != 145)
            p->skipped++;
        } else
          p->skipped++;
      } else if (type != 0)
        return 0;
    } else if (a) {
      int duration = var(&s);
      if (duration < 0)
        return 0;
      e.ch += a >> 6;
      e.cmd = NOTE;
      e.value = audio ? (a & 63) : 36 + 12 * ((a >> 4) & 3) + (a & 15);
      e.gate = (u32)(duration * gate);
      if (!e.gate || (audio && e.ch != 16))
        e.cmd = NOP;
    } else {
      int b = byte(&s);
      if (b < 0)
        return 0;
      if (!b && s.n == 1 && s.p[0] == 0)
        return push(p, e);
      e.ch += b >> 6;
      e.cmd = b & 63;
      if (e.cmd >= 48) {
        e.value = byte(&s);
        if (e.value < 0)
          return 0;
      }
    }
    if (!push(p, e))
      return 0;
  }
  return 1;
}
static int track(player *p, span body) {
  const u8 *header;
  if (p->tracks >= 4 || !take(&body, 6, &header) || header[0] || header[1])
    return 0;
  int tick = unit(header[2]), gate = unit(header[3]);
  if (!tick || !gate)
    return 0;
  u32 marker = UINT32_MAX;
  while (body.n) {
    span part;
    const u8 *id;
    if (!chunk(&body, &id, &part))
      return 0;
    if (!memcmp(id, "Mtsu", 4)) {
      while (part.n) {
        if (byte(&part) != 255 || byte(&part) != 240 || !exclusive(p, &part, 1))
          return 0;
      }
    } else if (!memcmp(id, "Mtsq", 4)) {
      if (!sequence(p, part, tick, gate, 0, marker))
        return 0;
    } else if (!memcmp(id, "MspI", 4)) {
      if (part.n >= 7 && !memcmp(part.p, "st:", 3))
        marker = be(part.p + 3);
    } else
      p->skipped++;
  }
  p->tracks++;
  return 1;
}
static int audio_track(player *p, span body) {
  const u8 *header;
  if (p->atr_rate || !take(&body, 6, &header) || header[0] || header[1] ||
      header[3] || (header[2] != 16 && header[2] != 17))
    return 0;
  p->atr_rate = header[2] == 16 ? 4000 : 8000;
  int tick = unit(header[4]), gate = unit(header[5]);
  if (!tick || !gate)
    return 0;
  u32 marker = UINT32_MAX;
  while (body.n) {
    span item;
    const u8 *id;
    if (!chunk(&body, &id, &item))
      return 0;
    if (!memcmp(id, "Atsq", 4)) {
      if (!sequence(p, item, tick, gate, 1, marker))
        return 0;
    } else if (!memcmp(id, "Awa", 3)) {
      unsigned i = id[3];
      if (i >= 64 || p->clips[i].pcm || !item.n || item.n > 0x7ffff)
        return 0;
      size_t n = item.n * 2;
      p->clips[i].pcm = malloc(n * sizeof(int16_t));
      if (ma2_decode(0, item.p, item.n, p->clips[i].pcm, n) != n)
        return 0;
      p->clips[i].n = n;
    } else if (!memcmp(id, "AspI", 4)) {
      if (item.n >= 7 && !memcmp(item.p, "st:", 3))
        marker = be(item.p + 3);
    } else
      p->skipped++;
  }
  return 1;
}
static void dispose(player *p) {
  if (!p)
    return;
  for (int i = 0; i < 64; i++)
    free(p->clips[i].pcm);
  free(p->events);
  free(p);
}
static int parse(player *p, const u8 *data, size_t len) {
  span input = {data, len}, body;
  const u8 *id;
  if (!chunk(&input, &id, &body) || memcmp(id, "MMMD", 4) || body.n < 2)
    return 0;
  body.n -= 2; /* CRC is not part of a child chunk. */
  while (body.n) {
    span item;
    if (!chunk(&body, &id, &item))
      return 0;
    if (!memcmp(id, "MTR", 3)) {
      p->track_index = id[3] && id[3] <= 4 ? id[3] - 1u : p->tracks;
      if (!track(p, item))
        return 0;
    } else if (!memcmp(id, "ATR", 3)) {
      if (!audio_track(p, item))
        return 0;
    }
  }
  if (!p->count || (!p->tracks && !p->atr_rate))
    return 0;
  if (!merge_tracks(p))
    return 0;
  /* MaSound positions the song at its first playable event. */
  u32 first = p->end;
  for (size_t i = 0; i < p->count; i++) {
    event *e = p->events + i;
    if (e->cmd == NOTE || (e->cmd == EXTEND && (e->value & 8192))) {
      first = e->frame;
      break;
    }
  }
  if (p->start < first)
    first = p->start;
  for (size_t i = 0; i < p->count; i++) {
    event *e = p->events + i;
    if (e->frame < first && ((e->cmd == 51 && e->value == 0) || e->cmd == 33 ||
                             (e->cmd == 58 && e->value == 64) ||
                             (e->cmd == 55 && e->value == 100) ||
                             (e->cmd == 59 && e->value == 127)))
      e->cmd = NOP;
    e->frame = e->frame < first ? 0 : e->frame - first;
  }
  p->end -= first;
  return 1;
}
static const u8 *voice(player *p, channel *ch) {
  for (int i = (int)p->voices - 1; i >= 0; i--) {
    patch *v = p->bank + i;
    if (v->bank == ch->bank && v->pc == ch->pc) {
      p->custom++;
      return v->voice;
    }
  }
  if (ch->bank)
    p->skipped++;
  return ma2_preset(ch->pc);
}
static int limit(int val, int lo, int hi) {
  return val < lo ? lo : val > hi ? hi : val;
}
static void parameter(player *p, int j, int command, int value) {
  ma2_fm *c = p->engine.fm + j;
  if (p->log)
    fprintf(p->log, "%d %d %d\n", command, j, value);
  switch (command) {
  case 1:
    ma2_key(c, (u8)value);
    break;
  case 2:
    ma2_volume(c, (u8)value);
    break;
  case 3:
    ma2_pan(c, (u8)value);
    break;
  case 8:
    ma2_sustain(c, (u8)value);
    break;
  case 4:
    ma2_vibrato(c, (u8)value);
    break;
  }
}
static int attenuation(channel *s) {
  return limit(ma2_attenuation(s->volume) + ma2_attenuation(s->expression), 0,
               192);
}
static void set_pitch(player *p, int j, u32 f) {
  ma2_pitch(&p->engine.fm[j], (u8)(f >> 16), (uint16_t)f, 65536);
  if (p->log)
    fprintf(p->log, "5 %d %u %u 65536\n", j, f >> 16, f & 65535);
}
static void trig(player *p, int j, u32 freq, int extended) {
  channel *s = &p->ch[j];
  if (!extended)
    parameter(p, j, 2, attenuation(s));
  if (!extended)
    parameter(p, j, 3, s->pan);
  parameter(p, j, 8, 0);
  parameter(p, j, 4, s->mod);
  if (extended) {
    parameter(p, j, 2, attenuation(s));
    parameter(p, j, 3, s->pan);
  }
  set_pitch(p, j, freq);
  parameter(p, j, 1, 1);
}
static void audio_gain(player *p, int j) {
  channel *s = p->ch + p->owner[j];
  int att = ma2_attenuation(s->volume) + ma2_attenuation(s->expression);
  ma2_pcm_gain(&p->engine.pcm[j], (u8)limit(att, 0, 192), 0);
  if (!att)
    p->engine.pcm[j].left = 32767;
  p->engine.pcm[j].right = p->engine.pcm[j].left;
}
static void perform(player *p, const event *e) {
  static const u8 expression[16] = {0,  0,  31, 39,  47,  55,  63,  71,
                                    79, 87, 95, 103, 111, 119, 127, 127};
  channel *s = p->ch + e->ch;
  int val = e->value & 127;
  if (e->cmd == NOTE || e->cmd == EXTEND) {
    if (e->ch >= 16) {
      if (p->stop[0] > p->clock) {
        p->stop[0] = p->clock + e->gate;
        return;
      }
      unsigned id = (unsigned)e->value;
      if (id >= 64 || !p->clips[id].pcm) {
        p->skipped++;
        return;
      }
      int j = e->ch & 1;
      p->owner[j] = e->ch;
      p->stop[j] = p->clock + e->gate;
      ma2_pcm_start(&p->engine.pcm[j], p->clips[id].pcm, p->clips[id].n,
                    (p->atr_rate << 12) / p->rate, 0, 0);
      audio_gain(p, j);
      p->triggers++;
      return;
    }
    int j = e->ch;
    slot *v = p->slots + j;
    int note = limit(val + 12 * s->octave, 0, 127);
    u32 freq = ma2_note((unsigned)note);
    if (e->cmd == EXTEND) {
      u32 fnum = ((e->value & 1023) * 0x10911u) >> 16;
      unsigned block = (unsigned)(e->value >> 10) & 7;
      if (fnum > 1023) {
        fnum >>= 1;
        if (block < 7)
          block++;
      }
      freq = (block << 16) | fnum;
      p->extended++;
      if (!(e->value & 8192)) {
        set_pitch(p, j, freq);
        parameter(p, j, 1, 0);
        v->off = 0;
        return;
      }
    } else
      p->notes++;
    u32 off =
        e->cmd == EXTEND ? (v->off ? v->off : p->end + 1) : p->clock + e->gate;
    if (v->off) {
      parameter(p, j, 2, attenuation(s));
      set_pitch(p, j, freq);
      v->off = off;
      v->note = note;
      p->legato++;
      return;
    }
    const u8 *tone = voice(p, s);
    if (!tone || ma2_voice(p->engine.fm + j, tone, 81)) {
      p->skipped++;
      return;
    }
    if (p->log) {
      fprintf(p->log, "6 %d ", j);
      for (int k = 0; k < 81; k++)
        fprintf(p->log, "%02x", tone[k]);
      fputc('\n', p->log);
    }
    /* 100227d0 sets the active flag only. Ordinary notes also bind
       the controller channel and store the velocity (10021e10). */
    if (e->cmd == EXTEND)
      v->off = off;
    else
      *v = (slot){1, j, note, off};
    trig(p, j, freq, e->cmd == EXTEND);
    return;
  }
  if (e->cmd < 16) {
    if (!e->cmd || e->cmd == 15)
      return;
    s->expression = expression[e->cmd];
  } else if (e->cmd < 32)
    return;
  else if (e->cmd < 48 || e->cmd == 51) {
    static const u8 mod[16] = {128, 0,  8,  16, 24, 32,  40,  48,
                               56,  64, 72, 80, 96, 112, 127, 128};
    int a = e->cmd == 51 ? e->value : mod[e->cmd & 15];
    if (a >= 128)
      return;
    s->mod = (u8)(!a ? 0 : a <= 16 ? 1 : a <= 48 ? 2 : a <= 80 ? 3 : 4);
  } else
    switch (e->cmd) {
    case 48:
      s->pc = (u8)val;
      return;
    case 49:
      s->bank = (u8)e->value;
      return;
    case 50:
      if (e->value < 5 || (e->value >= 129 && e->value <= 132))
        s->octave = e->value >= 128 ? 128 - e->value : e->value;
      return;
    case 52:
      return;
    case 55:
      s->volume = (u8)val;
      break;
    case 58:
      s->pan = (u8)val;
      break;
    case 59:
      s->expression = (u8)val;
      break;
    case NOP:
      return;
    default:
      p->skipped++;
      return;
    }
  if (e->ch >= 16) {
    /* ATR volume is latched at note-on. */
    return;
  }
  for (int j = 0; j < 16; j++) {
    slot *v = p->slots + j;
    if (v->ch != e->ch)
      continue;
    if (e->cmd == 58)
      parameter(p, j, 3, s->pan);
    else if (e->cmd == 51 || (e->cmd >= 32 && e->cmd < 48))
      parameter(p, j, 4, s->mod);
    else
      parameter(p, j, 2, v->used ? attenuation(s) : 192);
  }
}

static void le(FILE *f, u32 v, int bytes) {
  for (int i = 0; i < bytes; i++)
    fputc((int)((v >> (8 * i)) & 255), f);
}
static int render(player *p, FILE *f) {
  ma2_init(&p->engine);
  for (int j = 0; j < 32; ++j) {
    p->engine.fm[j].v[24] = 0;
    if (j < 16)
      ma2_pan(&p->engine.fm[j], 64);
  }
  for (int i = 0; i < 20; i++)
    p->ch[i] = (channel){0, 0, 100, 127, 64, 0, 0};
  size_t k = 0;
  u32 last = frames(p, p->end);
  for (int j = 0; j < 16; j++)
    parameter(p, j, 1, 255);
  fwrite("RIFF", 1, 4, f);
  le(f, 36 + last * 4, 4);
  fwrite("WAVEfmt ", 1, 8, f);
  le(f, 16, 4);
  le(f, 1, 2);
  le(f, 2, 2);
  le(f, p->rate, 4);
  le(f, p->rate * 4, 4);
  le(f, 4, 2);
  le(f, 16, 2);
  fwrite("data", 1, 4, f);
  le(f, last * 4, 4);
  while (p->clock < p->end) {
    for (int j = 0; j < 2; j++)
      if (p->stop[j] && p->stop[j] <= p->clock) {
        p->engine.pcm[j].stopped = 1;
        p->stop[j] = 0;
      }
    for (int j = 0; j < 32; j++) {
      slot *v = p->slots + j;
      if (v->off && v->off <= p->clock) {
        parameter(p, j, 1, 0);
        v->off = 0;
      }
    }
    while (k < p->count && p->events[k].frame == p->clock)
      perform(p, p->events + k++);
    u32 next = k < p->count ? p->events[k].frame : p->end;
    for (int j = 0; j < 32; j++) {
      u32 off = p->slots[j].off;
      if (off && off < next)
        next = off;
    }
    for (int j = 0; j < 2; j++)
      if (p->stop[j] && p->stop[j] < next)
        next = p->stop[j];
    u32 left = frames(p, next) - frames(p, p->clock);
    while (left) {
      u32 n = left;
      if (n > 512)
        n = 512;
      int32_t l[512] = {0}, r[512] = {0};
      (p->rate == MA3_RATE ? ma3_mix : ma2_mix)(&p->engine, l, r, n);
      if (p->log)
        fprintf(p->log, "0 %u\n", n);
      if (p->states && fwrite(p->engine.fm, 428, 16, p->states) != 16)
        return 0;
      for (u32 i = 0; i < n; i++) {
        int a[2] = {l[i], r[i]};
        for (int j = 0; j < 2; j++) {
          u32 mag = a[j] < 0 ? 0u - (u32)a[j] : (u32)a[j];
          if (mag > p->peak)
            p->peak = mag;
          if (mag > 32767)
            p->clipped++;
          le(f, (uint16_t)ma2_output(a[j], 0x50c3), 2);
        }
      }
      left -= n;
    }
    p->clock = next;
  }
  for (int j = 0; j < 16; j++)
    parameter(p, j, 1, 255);
  printf("pcm=%u extended=%u ", p->triggers, p->extended);
  printf("tracks=%u patches=%u notes=%u custom=%u frames=%u peak=%u clipped=%u "
         "skipped=%u legato=%u\n",
         p->tracks, p->voices, p->notes, p->custom, last, p->peak, p->clipped,
         p->skipped, p->legato);
  return (p->notes || p->triggers || p->extended) && !ferror(f) &&
         (!p->log || !ferror(p->log));
}
int main(int argc, char **argv) {
  int ma3 = argc > 1 && !strcmp(argv[1], "--ma3");
  if (ma3) {
    argc--;
    argv++;
  }
  if (argc < 3 || argc > 5) {
    fprintf(stderr, "usage: ma2render [--ma3] INPUT.mmf OUTPUT.wav [EVENTS.txt "
                    "[STATES.bin]]\n");
    return 2;
  }
  FILE *src = fopen(argv[1], "rb");
  if (!src) {
    perror(argv[1]);
    return 1;
  }
  if (fseek(src, 0, SEEK_END)) {
    fclose(src);
    return 1;
  }
  long size = ftell(src);
  rewind(src);
  if (size < 10 || size > 16777216) {
    fclose(src);
    return 1;
  }
  player *p = calloc(1, sizeof *p);
  if (p)
    p->rate = ma3 ? MA3_RATE : MA2_RATE;
  if (p)
    p->start = UINT32_MAX;
  u8 *data = malloc((size_t)size);
  int ok = p && data && fread(data, 1, (size_t)size, src) == (size_t)size &&
           parse(p, data, (size_t)size);
  fclose(src);
  free(data);
  if (!ok) {
    fprintf(stderr, "Malformed or unsupported SMAF (requires uncompressed HPS "
                    "score tracks)\n");
    dispose(p);
    return 1;
  }

  FILE *dst = fopen(argv[2], "wbx");
  if (!dst)
    perror(argv[2]);
  if (argc >= 4 && dst) {
    p->log = fopen(argv[3], "wx");
    if (!p->log)
      perror(argv[3]);
  }
  if (argc == 5 && p->log) {
    p->states = fopen(argv[4], "wbx");
    if (!p->states)
      perror(argv[4]);
  }
  ok =
      (argc < 5 || p->states) && dst && (argc == 3 || p->log) && render(p, dst);
  if (p->states && fclose(p->states))
    ok = 0;
  if (dst && fclose(dst))
    ok = 0;
  if (p->log && fclose(p->log))
    ok = 0;
  dispose(p);
  return !ok;
}
