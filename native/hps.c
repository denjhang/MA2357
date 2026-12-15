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
  u32 time, index;
  u32 previous;
  int wt; /* positive slot index, zero for ordinary FM, -1 for velocity zero */
} pending_gate;
typedef struct {
  u8 bank, pc, volume, expression, pan, mod;
  int octave;
} channel;
typedef struct {
  u8 bank, pc, voice[81], lsb, note, kind, base;
} patch;
typedef struct {
  int used, ch, note;
  u32 off;
} slot;
typedef struct {
  ma2 engine;
  int program9, legacy, mobile, fm_count, wt_count;
  u8 sensitivity[16], rpn_hi[16], rpn_lo[16];
  struct {
    int16_t *data;
    size_t n;
  } samples[128];
  u8 lsb[16], pending_msb[16], pending_lsb[16], master;
  u8 clip_pan[32];
  u32 bend[16], seek, stop_at;
  u32 stamp[40], gate_order[40], serial;
  pending_gate *gates;
  u32 wt_head[16][128];
  u8 wt_base[8], wt_active;
  size_t gate_count;
  u8 vel[40], hold[16], mono[16];
  int16_t drums[7][6000];
  size_t lengths[7];
  u32 rate;
  channel ch[20];
  struct {
    int16_t *pcm;
    size_t n;
    u32 rate;
  } clips[64];
  u32 atr_rate, stop[2], triggers;
  int owner[2];
  patch bank[256];
  slot slots[40];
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
/* Yamaha 43 02 legacy two-operator setup. Each operator spans four
   bytes, with envelope rates split across adjacent bytes. */
static void unpack_legacy(u8 *v, const u8 *data) {
  static const u8 decay[16] = {0, 1, 1, 2,  3,  4,  5,  6,
                               7, 8, 9, 10, 11, 12, 13, 14};
  static const u8 attack[16] = {0, 1, 1, 1, 1, 1, 2,  3,
                                4, 5, 6, 7, 8, 9, 10, 15};
  v[0] = 16;
  v[2] = data[0] & 3;
  v[3] = 2;
  for (int k = 0; k < 2; k++) {
    const u8 *o = data + 1 + k * 4;
    u8 *x = v + 5 + k * 19;
    int mode = (o[0] >> 2) & 3;
    int rate = decay[((o[0] & 3) << 2) | (o[1] >> 6)];
    x[0] = mode < 2 ? rate : 0;
    x[5] = mode == 0 ? 8 : mode == 3 ? 5 : rate;
    x[6] = decay[(o[1] >> 2) & 15];
    x[7] = attack[((o[1] & 3) << 2) | (o[2] >> 6)];
    x[8] = (o[2] >> 2) & 15;
    x[9] = ((o[2] & 3) << 4) | (o[3] >> 4);
    x[13] = 2;
    x[14] = (o[0] >> 4) & 1;
    x[15] = o[0] >> 5;
    x[17] = (o[3] >> 3) & 1;
    x[18] = k ? 0 : o[3] & 7;
  }
}
static int exclusive(player *p, span *s, int setup) {
  int len = byte(s);
  const u8 *v;
  if (len <= 0 || !take(s, (size_t)len, &v))
    return 0;
  if (setup && len == 19 && v[0] == 67 && v[1] == 2 && v[18] == 247) {
    if (p->voices >= 256)
      return 0;
    patch *tone = &p->bank[p->voices++];
    tone->bank = v[3];
    tone->pc = v[4] & 127;
    unpack_legacy(tone->voice, v + 5);
    p->legacy = 1;
  } else if (setup && len == 5 && v[0] == 67 && v[1] == 2 && v[2] == 128 &&
             v[4] == 247) {
    return 1;
  } else if (setup && (len == 18 || len == 28) && v[0] == 67 && v[1] == 3 &&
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
        if (!audio && len == 6 && v[0] == 67 && v[1] == 1 && v[2] == 128 &&
            v[5] == 247) {
          e.cmd = NOP;
        } else if (!audio && len == 6 && v[0] == 67 &&
                   (v[1] == 2 || v[1] == 3) && v[5] == 247) {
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
/* Mobile Standard uncompressed score. Time values are MIDI-style VLQs. */
static int mobile_vlq(span *s) {
  int v = 0;
  for (int i = 0; i < 4; i++) {
    int b = byte(s);
    if (b < 0)
      return -1;
    v = v * 128 + (b & 127);
    if (b < 128)
      return v;
  }
  return -1;
}

static int mobile_setup(player *p, span part) {
  while (part.n) {
    if (byte(&part) != 240)
      return 0;
    int n = mobile_vlq(&part);
    const u8 *v;
    if (n < 1 || !take(&part, n, &v) || v[n - 1] != 247)
      return 0;
    if (n < 6 || memcmp(v, "\x43\x79\x06\x7f", 4)) {
      p->skipped++;
      continue;
    }
    if (v[4] == 3 && n > 9 && v[5] < 128 && v[6] < 4) {
      u8 id = v[5];
      if (p->samples[id].data || n > 131072)
        return 0;
      u8 *raw = malloc(n);
      if (!raw)
        return 0;
      unsigned len = 0;
      for (int i = 7; i < n - 1;) {
        u8 mask = v[i++];
        for (int bit = 6; bit >= 0 && i < n - 1; bit--)
          raw[len++] = (v[i++] & 127) | (((mask >> bit) & 1) << 7);
      }
      /* Ignore ADPCM padding beyond the last referenced endpoint. */
      if (v[6] < 2) {
        unsigned end = 0;
        for (unsigned i = 0; i < p->voices; i++) {
          patch *t = p->bank + i;
          if (t->kind == 1 && t->voice[32] == id) {
            unsigned stop = t->voice[28] + 256u * t->voice[29];
            if (stop > end)
              end = stop;
          }
        }
        if (end && !(end & 1) && len == end / 2 + 1)
          len--;
        if (end && !(end & 1))
          while (len > end / 2 && raw[len - 1] == 8)
            --len;
      }
      p->samples[id].data = calloc(65536, sizeof(int16_t));
      if (p->samples[id].data)
        p->samples[id].n =
            ma2_decode(v[6], raw, len, p->samples[id].data, 65535);
      free(raw);
      if (!p->samples[id].n)
        return 0;
      /* The reference interpolator includes the endpoint. When the sample
         fills an aligned allocation, the next setup record starts there. */
      if ((p->samples[id].n % 8) == 0 && part.n && part.p[0] == 240)
        p->samples[id].data[p->samples[id].n] = 0x43f0;
      continue;
    }
    if (v[4] == 7 && n == 7 && v[5] <= 2)
      p->wt_count = 8 - v[5];
    if (v[4] == 127 || v[4] == 7)
      continue;
    if (v[4] != 1 || n < 13 || (v[5] != 124 && v[5] != 125) ||
        p->voices >= 256) {
      p->skipped++;
      continue;
    }
    /* Seven low bytes follow each MSB bitmap, most significant first. */
    u8 data[32];
    unsigned len = 0;
    for (int i = 10; i < n - 1;) {
      u8 mask = v[i++];
      for (int bit = 6; bit >= 0 && i < n - 1; bit--) {
        if (len == sizeof data)
          return 0;
        data[len++] = (v[i++] & 127) | (((mask >> bit) & 1) << 7);
      }
    }
    patch *t = p->bank + p->voices;
    t->bank = v[5];
    t->lsb = v[6];
    t->pc = v[7];
    t->note = v[8];
    t->kind = v[9];
    if (!t->kind) {
      if (len < 1 || ma2_unpack_fm(t->voice, data + 1, len - 1))
        return 0;
      t->base = data[0] & 127;
    } else if (t->kind == 1 && len == 16) {
      u32 tune = ((data[0] * 256u + data[1]) * 1024u + 24000u) / 48000u;
      if (ma2_unpack_wt(t->voice, data + 2, 14, tune))
        return 0;
    } else {
      p->skipped++;
      continue;
    }
    p->voices++;
  }
  return 1;
}
static int mobile_sequence(player *p, span s, int tick, int gate) {
  u32 ms = 0;
  size_t size = s.n;
  int vel[16], started = 0;
  for (int i = 0; i < 16; i++)
    vel[i] = 64;
  while (s.n) {
    if (size - s.n == p->seek)
      p->start = ms;
    if (p->stop_at && size - s.n >= p->stop_at) {
      p->end = ms;
      return 1;
    }
    int dt = mobile_vlq(&s), st = byte(&s);
    if (dt < 0 || dt > 3600000 / tick || st < 128)
      return 0;
    ms += (u32)dt * tick;
    if (ms > 3600000)
      return 0;
    int ch = st & 15;
    event e = {ms, 0, 0, ch, NOP, 0};
    if (st == 255) {
      int a = byte(&s);
      if (a == 47) {
        if (byte(&s) != 0)
          return 0;
        p->end = ms;
        return push(p, e);
      }
      if (a != 0)
        return 0;
    } else if (st == 240) {
      int n = mobile_vlq(&s);
      const u8 *v;
      if (n < 1 || !take(&s, n, &v))
        return 0;
      if (n == 7 && v[0] == 67 && v[1] == 121 && v[2] == 6 && v[3] == 127 &&
          v[4] == 0 && v[6] == 247) {
        e.cmd = 61;
        e.value = v[5] & 127;
      } else if (p->rate == MA3_RATE && n == 9 && !memcmp(v, "\x43\x79\x06\x7f\x0b", 5) &&
                 v[5] && v[5] <= 32 && v[6] == 0 && v[7] < 128 && v[8] == 247) {
        e.cmd = 74;
        e.value = (v[5] - 1) * 256 + v[7];
      } else
        p->skipped++;
    } else {
      int a = byte(&s);
      if (a < 0 || a > 127)
        return 0;
      switch (st >> 4) {
      case 8:
      case 9: {
        if (st >= 144)
          vel[ch] = byte(&s);
        int dur = mobile_vlq(&s);
        if (vel[ch] < 0 || vel[ch] > 127 || dur < 0 || dur > 3600000 / gate)
          return 0;
        started = 1;
        e.value = a | (vel[ch] << 8);
        e.cmd = NOTE;
        e.gate = (u32)dur * gate;
        break;
      }
      case 11:
        e.value = byte(&s);
        if (e.value < 0 || e.value > 127)
          return 0;
        switch (a) {
        case 0:
          e.cmd = 49;
          break;
        case 1:
          e.cmd = 51;
          break;
        case 7:
          e.cmd = 55;
          break;
        case 10:
          e.cmd = 58;
          break;
        case 11:
          e.cmd = 59;
          break;
        case 100:
          e.cmd = 70;
          break;
        case 101:
          e.cmd = 71;
          break;
        case 6:
          e.cmd = 72;
          break;
        case 32:
          e.cmd = 62;
          break;
        case 126:
        case 127:
          /* Mode selection is accepted only before the first note. */
          if (!started) {
            e.cmd = 73;
            e.value = a == 126;
          }
          break;
        case 64:
          e.cmd = 60;
          break;
        default:
          p->skipped++;
        }
        break;
      case 12:
        e.cmd = 48;
        e.value = a;
        break;
      case 14: {
        int b = byte(&s);
        if (b < 0 || b > 127)
          return 0;
        e.cmd = 63;
        e.value = a + 128 * b;
      } break;
      default:
        return 0;
      }
    }
    if (!push(p, e))
      return 0;
  }
  return 1;
}
/* Compressed Mobile Standard Mtsq: BE length, preorder binary tree, then
   MSB-first codes. Internal indices are 256..510 and leaves are bytes. */
typedef struct {
  span input;
  int child[255][2];
  unsigned nodes, bits;
  u8 current;
} reader;
static int read_bit(reader *r) {
  if (!r->bits) {
    int b = byte(&r->input);
    if (b < 0)
      return -1;
    r->current = (u8)b;
    r->bits = 8;
  }
  return (r->current >> --r->bits) & 1;
}
static int read_tree(reader *r) {
  int type = read_bit(r);
  if (type < 0)
    return -1;
  if (!type) {
    int v = 0;
    for (int i = 0; i < 8; i++) {
      int b = read_bit(r);
      if (b < 0)
        return -1;
      v = v * 2 + b;
    }
    return v;
  }
  if (r->nodes >= 255)
    return -1;
  unsigned k = r->nodes++;
  for (int i = 0; i < 2; i++) {
    int next = read_tree(r);
    if (next < 0)
      return -1;
    r->child[k][i] = next;
  }
  return 256 + (int)k;
}
static int compressed_score(player *p, span data, int tick, int gate) {
  const u8 *size;
  if (!take(&data, 4, &size))
    return 0;
  u32 n = be(size);
  if (!n || n > 16777216)
    return 0;
  reader r = {.input = data};
  int root = read_tree(&r);
  if (root < 0)
    return 0;
  u8 *dst = malloc(n);
  if (!dst)
    return 0;
  for (u32 i = 0; i < n; i++) {
    int k = root;
    while (k >= 256) {
      int b = read_bit(&r);
      if (b < 0) {
        free(dst);
        return 0;
      }
      k = r.child[k - 256][b];
    }
    dst[i] = (u8)k;
  }
  int ok = mobile_sequence(p, (span){dst, n}, tick, gate);
  free(dst);
  return ok;
}
static int mobile_track(player *p, span body) {
  const u8 *head;
  if (p->tracks || p->atr_rate || !take(&body, 20, &head) || head[1])
    return 0;
  int tick = unit(head[2]), gate = unit(head[3]);
  if (!tick || !gate)
    return 0;
  p->mobile = 1;
  p->wt_count = 8;
  p->start = 0;
  int found = 0;
  while (body.n) {
    span part;
    const u8 *id;
    if (!chunk(&body, &id, &part))
      return 0;
    if (!memcmp(id, "Mtsq", 4)) {
      if (found++ || !(head[0] == 1 ? compressed_score
                                    : mobile_sequence)(p, part, tick, gate))
        return 0;
    } else if (!memcmp(id, "Mtsu", 4)) {
      if (!mobile_setup(p, part))
        return 0;
    } else if (!memcmp(id, "Mtsp", 4)) {
      while (part.n) {
        span sample;
        const u8 *tag;
        if (!chunk(&part, &tag, &sample))
          return 0;
        unsigned i = tag[3];
        if (memcmp(tag, "Mwa", 3) || i >= 64 || sample.n <= 3 ||
            sample.n > 0x80002 ||
            (sample.p[0] != 0x20 && sample.p[0] != 0x01 && sample.p[0] != 0x11 &&
             !(p->rate == MA3_RATE && sample.p[0] == 0xa0))) {
          p->skipped++;
          continue;
        }
        if (p->clips[i].pcm)
          return 0;
        p->clips[i].rate = sample.p[1] * 256u + sample.p[2];
        /* Mono Yamaha ADPCM, signed 8-bit and offset-binary 8-bit.
           The MA3 loader plays the 0xa0 error probe as mono ADPCM. */
        unsigned fmt = (sample.p[0] & 127) == 0x20 ? 0 : sample.p[0] == 0x01 ? 3 : 2;
        size_t n = (sample.n - 3) * (fmt ? 1 : 2);
        p->clips[i].pcm = malloc(n * sizeof(int16_t));
        if (!p->clips[i].pcm ||
            ma2_decode(fmt, sample.p + 3, sample.n - 3, p->clips[i].pcm, n) != n)
          return 0;
        p->clips[i].n = n;
      }
    } else if (!memcmp(id, "MspI", 4)) {
      if (part.n >= 16 && !memcmp(part.p, "st:", 3) &&
          !memcmp(part.p + 8, "sp:", 3)) {
        p->seek = be(part.p + 3);
        p->stop_at = be(part.p + 11);
      }
    } else
      p->skipped++;
  }
  p->tracks++;
  return found;
}
static int track(player *p, span body) {
  const u8 *header;
  if (body.n && (body.p[0] == 1 || body.p[0] == 2))
    return mobile_track(p, body);
  if (p->mobile)
    return 0;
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
  if (p->mobile || p->atr_rate || !take(&body, 6, &header) || header[0] ||
      header[1] || header[3] || (header[2] != 16 && header[2] != 17))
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
  for (int i = 0; i < 128; i++)
    free(p->samples[i].data);
  free(p->events);
  free(p->gates);
  free(p);
}
static int compare_time(const void *a, const void *b) {
  const pending_gate *x = a, *y = b;
  if (x->time != y->time)
    return (x->time > y->time) - (x->time < y->time);
  return (x->index > y->index) - (x->index < y->index);
}
static int parse(player *p, const u8 *data, size_t len) {
  span input = {data, len}, body;
  const u8 *id;
  if (!chunk(&input, &id, &body) || memcmp(id, "MMMD", 4) || body.n < 2)
    return 0;
  int wide = 0;
  body.n -= 2; /* CRC is not part of a child chunk. */
  while (body.n) {
    span item;
    if (!chunk(&body, &id, &item))
      return 0;
    if (!memcmp(id, "CNTI", 4) && item.n >= 2)
      wide = item.p[1] == 0x33;
    else if (!memcmp(id, "MTR", 3)) {
      p->track_index = id[3] && id[3] <= 4 ? id[3] - 1u : p->tracks;
      if (!track(p, item))
        return 0;
    } else if (!memcmp(id, "ATR", 3)) {
      if (!audio_track(p, item))
        return 0;
    }
  }
  /* CNTI selects the FM width independently of compression or patches. */
  p->fm_count = p->mobile && wide ? 32 : 16;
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
  /* A queued note-off still splits the audio callback after voice stealing
     or a mono slide has detached it from its original slot. */
  if (p->mobile) {
    p->gates = calloc(p->count, sizeof(*p->gates));
    if (!p->gates)
      return 0;
    for (size_t i = 0; i < p->count; i++) {
      event *e = p->events + i;
      if (e->cmd == NOTE && e->gate)
        p->gates[p->gate_count++] = (pending_gate){e->frame + e->gate, (u32)i, 0, 0};
    }
    qsort(p->gates, p->gate_count, sizeof(*p->gates), compare_time);
    /* Track order is consumed by merge_tracks. Reuse it for the sorted
       gate index so only successfully issued WT notes queue a release. */
    for (size_t i = 0; i < p->gate_count; ++i)
      p->events[p->gates[i].index].order = (u32)i;
  }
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
static int hps_level(player *p, channel *s) {
  return limit(attenuation(s) + (p->legacy ? 18 : 0), 0, 192);
}
static void set_pitch(player *p, int j, u32 f) {
  ma2_pitch(&p->engine.fm[j], (u8)(f >> 16), (uint16_t)f, 65536);
  if (p->log)
    fprintf(p->log, "5 %d %u %u 65536\n", j, f >> 16, f & 65535);
}
static void trig(player *p, int j, u32 freq, int extended) {
  channel *s = &p->ch[j];
  if (!extended)
    parameter(p, j, 2, hps_level(p, s));
  if (!extended)
    parameter(p, j, 3, s->pan);
  parameter(p, j, 8, 0);
  parameter(p, j, 4, s->mod);
  if (extended) {
    parameter(p, j, 2, hps_level(p, s));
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
/* Measured with 127 separate note velocities through the original parser. */
static const u8 velocity_map[128] = {
    0,   0,   16,  20,  23,  25,  28,  30,  32,  34,  36,  38,  39,  40,  43,
    44,  45,  46,  48,  49,  51,  52,  54,  54,  55,  57,  57,  58,  60,  60,
    62,  64,  64,  66,  66,  67,  67,  69,  69,  69,  71,  71,  74,  74,  76,
    76,  76,  78,  78,  78,  80,  80,  80,  82,  82,  82,  85,  85,  85,  87,
    87,  87,  90,  90,  90,  90,  93,  93,  93,  93,  95,  95,  95,  95,  98,
    98,  98,  98,  101, 101, 101, 101, 101, 104, 104, 104, 104, 104, 107, 107,
    107, 107, 107, 110, 110, 110, 110, 110, 110, 113, 113, 113, 113, 113, 116,
    116, 116, 116, 116, 116, 120, 120, 120, 120, 120, 120, 120, 123, 123, 123,
    123, 123, 123, 123, 127, 127, 127, 127};
static void release_mobile(player *p, int j) {
  slot *v = p->slots + j;
  if (!v->off)
    return;
  if (j < p->fm_count)
    parameter(p, j, 1, 0);
  else
    ma2_wt_key(p->engine.wt + j - p->fm_count, 0);
  v->off = 0;
  p->stamp[j] = ++p->serial;
}
/* MA3 keeps a LIFO list of logical notes per channel. A drum steal
   looks up the stored base pitch, which need not match the score key.
   An older entry can therefore outlive reuse of its physical slot. */
static void wt_release_note(player *p, int ch, int note) {
  u32 *head = &p->wt_head[ch][note];
  if (!*head)
    return;
  pending_gate *g = p->gates + *head - 1;
  *head = g->previous;
  int j = g->wt;
  ma2_wt_key(p->engine.wt + j - p->fm_count, 0);
  p->slots[j].off = 0;
  p->stamp[j] = ++p->serial;
  --p->wt_active;
}
/* Mobile velocity is quantized before dispatch. A zero value issues
   a key-off now, but the score also retains its timed key-off. */
static void zero_velocity_off(player *p, int ch, int note) {
  if (p->wt_head[ch][note]) {
    wt_release_note(p, ch, note);
    return;
  }
  int target = -1;
  for (int j = 0; j < p->fm_count; ++j) {
    const slot *v = p->slots + j;
    if (v->off && v->ch == ch && v->note == note &&
        (target < 0 || p->stamp[j] > p->stamp[target]))
      target = j;
  }
  if (target >= 0)
    release_mobile(p, target);
}
static int pick_slot(player *p, int wt) {
  int lo = wt ? p->fm_count : 0, hi = p->fm_count + (wt ? p->wt_count : 0);
  int best = lo;
  if (wt && p->rate == MA3_RATE) {
    int steal = p->wt_active >= p->wt_count;
    for (int j = lo; j < hi; ++j)
      if ((steal || !p->slots[j].off) &&
          ((!steal && p->slots[best].off) || p->stamp[j] < p->stamp[best]))
        best = j;
    if (steal)
      wt_release_note(p, p->slots[best].ch, p->wt_base[best - lo]);
    return best;
  }
  for (int j = lo + 1; j < hi; j++) {
    int busy = p->slots[j].off != 0, selected = p->slots[best].off != 0;
    if (busy < selected || (busy == selected && p->stamp[j] < p->stamp[best]))
      best = j;
  }
  release_mobile(p, best);
  return best;
}
static void mobile_ctrl(player *p, int j, int op) {
  slot *v = p->slots + j;
  channel *s = p->ch + v->ch;
  int gain = ma2_attenuation(p->master) + ma2_attenuation(p->vel[j]);
  if (j >= p->fm_count)
    gain = limit(gain - 24, 0, 192);
  int value = op == 2   ? limit(gain + attenuation(s), 0, 192)
              : op == 3 ? s->pan
              : op == 8 ? p->hold[v->ch]
                        : s->mod;
  if (j < p->fm_count)
    parameter(p, j, op, value);
  else {
    ma2_wt *w = p->engine.wt + j - p->fm_count;
    if (op == 2)
      ma2_wt_volume(w, value);
    if (op == 3)
      ma2_wt_pan(w, value);
    if (op == 4)
      ma2_wt_vibrato(w, value);
    if (op == 8)
      ma2_wt_sustain(w, value);
  }
}
/* Measured Q16 WT pitch, with middle C at unity. */
static const u32 wt_pitch[128] = {
    2054,    2180,    2305,    2430,    2580,    2731,    2906,    3081,
    3257,    3457,    3658,    3858,    4109,    4334,    4610,    4860,
    5161,    5461,    5787,    6138,    6514,    6889,    7290,    7741,
    8192,    8693,    9194,    9745,    10321,   10948,   11599,   12275,
    13002,   13779,   14605,   15457,   16384,   17361,   18388,   19490,
    20643,   21870,   23173,   24551,   26004,   27557,   29211,   30939,
    32768,   34722,   36801,   38981,   41286,   43741,   46346,   49102,
    52033,   55114,   58396,   61878,   65536,   69444,   73578,   77937,
    82571,   87482,   92692,   98204,   104041,  110229,  116792,  123732,
    131072,  138888,  147155,  155873,  165143,  174963,  185385,  196408,
    208082,  220457,  233585,  247464,  262144,  277776,  294311,  311747,
    330285,  349926,  370769,  392815,  416164,  440915,  467169,  494927,
    524288,  555553,  588622,  623494,  660571,  699852,  741539,  785630,
    832327,  881830,  934339,  989854,  1048576, 1111106, 1177243, 1246988,
    1321142, 1399705, 1483078, 1571261, 1664654, 1763660, 1868678, 1979708,
    2097152, 2222212, 2354486, 2493976, 2642283, 2799409, 2966155, 3142521};
static void mobile_event(player *p, const event *e) {
  int ch = e->ch, val = e->value;
  channel *s = p->ch + ch;
  if (e->cmd != NOTE) {
    int op = 2;
    switch (e->cmd) {
    case 74:
      p->clip_pan[val >> 8] = (u8)val;
      return;
    case 73:
      p->mono[ch] = val;
      return;
    case 70:
      p->rpn_lo[ch] = val;
      return;
    case 71:
      p->rpn_hi[ch] = val;
      return;
    case 72:
      if (!p->rpn_hi[ch] && !p->rpn_lo[ch])
        p->sensitivity[ch] = val;
      return;
    case 61:
      p->master = val;
      return;
    case 62:
      p->pending_lsb[ch] = val;
      return;
    case 63: {
      u32 ratio = (u32)(0.5 + 65536.0 * exp2((val - 8192) * p->sensitivity[ch] /
                                             98304.0));
      p->bend[ch] = ratio;
      for (int j = 0; j < p->fm_count; j++)
        if (p->slots[j].used && p->slots[j].ch == ch) {
          ma2_fm *f = p->engine.fm + j;
          ma2_pitch(f, f->v[11], f->v[12] + 256 * f->v[13], ratio);
          if (p->log)
            fprintf(p->log, "7 %d %u\n", j, ratio);
        }
      return;
    }
    case 48:
      /* Bank select takes effect on the next program change. */
      s->bank = p->pending_msb[ch];
      p->lsb[ch] = p->pending_lsb[ch];
      s->pc = val;
      return;
    case 49:
      p->pending_msb[ch] = val;
      return;
    case 51:
      s->mod = !val ? 0 : 1 + (val >> 5);
      op = 4;
      break;
    case 55:
      s->volume = val;
      break;
    case 58:
      s->pan = val;
      op = 3;
      break;
    case 59:
      s->expression = val;
      break;
    case 60:
      p->hold[ch] = val >= 64;
      op = 8;
      break;
    default:
      return;
    }
    for (int j = 0; j < p->fm_count + p->wt_count; j++)
      if (p->slots[j].ch == ch && (op != 8 || p->slots[j].used))
        mobile_ctrl(p, j, op);
    return;
  }
  unsigned note = val & 127, kind = 0, base = note;
  u8 vel = velocity_map[val >> 8];
  /* Repeated notes may overlap. Keep the old voice until its gate expires. */
  if (!e->gate)
    return;
  if (!vel) {
    if (p->rate == MA3_RATE) {
      p->gates[e->order].wt = -1;
      zero_velocity_off(p, ch, note);
    }
    return;
  }
  if ((s->bank == 125 || ch == 9) && note < 63 && p->clips[note + 1].pcm) {
    unsigned i = note + 1;
    int j = p->stop[0] && p->stop[0] > p->stop[1];
    ma2_pcm *pcm = &p->engine.pcm[j];
    if (ma2_pcm_start(pcm, p->clips[i].pcm, p->clips[i].n,
                      (p->clips[i].rate << 12) / p->rate, 0, 0)) {
      p->skipped++;
      return;
    }
    /* MA3 Mwa starts with full channel volume/expression (1ad81).
       Keep the existing MA2 channel path. */
    int att =
        ma2_attenuation(vel) + ma2_attenuation(p->master) +
        (p->rate == MA3_RATE ? -24 : attenuation(s) - 30);
    unsigned pan = note < 32 ? p->clip_pan[note] : 255;
    ma2_pcm_gain(pcm, limit(att, 0, 192), pan == 255 ? s->pan : (u8)pan);
    if (pcm->left > 32767)
      pcm->left = 32767;
    if (pcm->right > 32767)
      pcm->right = 32767;
    p->stop[j] = p->clock + e->gate;
    p->triggers++;
    return;
  }
  const u8 *v = (ch == 9 || s->bank == 125) ? ma2_percussion(note, &kind, &base)
                                            : ma2_preset(s->pc);
  for (int k = (int)p->voices - 1; k >= 0; k--) {
    patch *t = p->bank + k;
    if (t->bank != s->bank || t->pc != s->pc || t->lsb != p->lsb[ch])
      continue;
    if (t->bank == 125 && t->note != note)
      continue;
    v = t->voice;
    kind = t->kind;
    base = t->bank == 125 ? t->base : note;
    p->custom++;
    break;
  }
  if (!v) {
    p->skipped++;
    return;
  }
  int j = -1;
  if (!kind && p->mono[ch]) {
    for (int k = 0; k < p->fm_count; k++)
      if (p->slots[k].off && p->slots[k].ch == ch) {
        j = k;
        break;
      }
  }
  int connected = j >= 0;
  if (!connected)
    j = pick_slot(p, kind);
  if (kind) {
    unsigned id = v[32];
    if (id < 128) {
      if (!p->samples[id].data ||
          ma2_wt_voice(&p->engine, j - p->fm_count, v, 40, p->samples[id].data,
                       p->samples[id].n + 1)) {
        p->skipped++;
        return;
      }
    } else {
      if (id > 134) {
        p->skipped++;
        return;
      }
      /* Factory drums occupy adjacent ranges in the original PCM bank.
         Preserve the inclusive interpolation endpoint with a guard sample. */
      if (!p->lengths[0]) {
        for (int k = 6; k >= 0; k--) {
          size_t count = ma2_drum(128 + k, p->drums[k], 5999);
          if (!count) {
            p->skipped++;
            return;
          }
          p->lengths[k] = count + 1;
          if (k < 6)
            p->drums[k][count] = p->drums[k + 1][0];
        }
      }
      unsigned drum = id - 128;
      if (ma2_wt_voice(&p->engine, j - p->fm_count, v, 40, p->drums[drum],
                       p->lengths[drum])) {
        p->skipped++;
        return;
      }
    }
  } else if (!connected) {
    if (ma2_voice(p->engine.fm + j, v, 81)) {
      p->skipped++;
      return;
    }
    if (p->log) {
      fprintf(p->log, "6 %d ", j);
      for (int k = 0; k < 81; k++)
        fprintf(p->log, "%02x", v[k]);
      fputc('\n', p->log);
    }
  }
  u32 until = p->clock + e->gate;
  if (connected) {
    u32 old = p->slots[j].off;

    if (old > until)
      until = old;
  }
  if (kind && p->rate == MA3_RATE) {
    pending_gate *g = p->gates + e->order;
    g->wt = j;
    g->previous = p->wt_head[ch][note];
    p->wt_head[ch][note] = e->order + 1;
    p->wt_base[j - p->fm_count] = base & 127;
    ++p->wt_active;
    until = p->end;
  }
  p->slots[j] = (slot){1, ch, (int)note, until};
  p->vel[j] = vel;
  p->stamp[j] = ++p->serial;
  p->gate_order[j] = p->serial;
  p->notes++;
  mobile_ctrl(p, j, 2);
  if (p->mono[ch] && !kind)
    mobile_ctrl(p, j, 3);
  if (!connected) {
    mobile_ctrl(p, j, 8);
    mobile_ctrl(p, j, 4);
  } else
    p->legato++;
  if (!p->mono[ch] || kind)
    mobile_ctrl(p, j, 3);
  if (kind) {
    ma2_wt_pitch(p->engine.wt + j - p->fm_count,
                 s->bank == 124 ? wt_pitch[note] : 65536, p->bend[ch]);
    ma2_wt_key(p->engine.wt + j - p->fm_count, 1);
  } else {
    u32 freq = ma2_note(base);
    ma2_pitch(p->engine.fm + j, freq >> 16, freq & 65535, p->bend[ch]);
    if (p->log)
      fprintf(p->log, "5 %d %u %u %u\n", j, freq >> 16, freq & 65535,
              p->bend[ch]);
    if (!connected)
      parameter(p, j, 1, 1);
  }
}
static void perform(player *p, const event *e) {
  if (p->mobile) {
    mobile_event(p, e);
    return;
  }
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
      parameter(p, j, 2, hps_level(p, s));
      set_pitch(p, j, freq);
      v->off = off;
      v->note = note;
      p->legato++;
      return;
    }
    const u8 *tone = NULL;
    if (j == 9 && !p->program9 && e->cmd == NOTE) {
      unsigned kind = 0, base = 0;
      const u8 *drum = ma2_percussion(note, &kind, &base);
      if (drum && !kind) {
        tone = drum;
        freq = ma2_note(base);
      }
    }
    if (!tone)
      tone = voice(p, s);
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
      if (e->ch == 9)
        p->program9 = 1;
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
  for (int j = 0; j < p->fm_count; j++) {
    slot *v = p->slots + j;
    if (v->ch != e->ch)
      continue;
    if (e->cmd == 58)
      parameter(p, j, 3, s->pan);
    else if (e->cmd == 51 || (e->cmd >= 32 && e->cmd < 48))
      parameter(p, j, 4, s->mod);
    else
      parameter(p, j, 2, v->used ? hps_level(p, s) : 192);
  }
}

static void le(FILE *f, u32 v, int bytes) {
  for (int i = 0; i < bytes; i++)
    fputc((int)((v >> (8 * i)) & 255), f);
}
static int render(player *p, FILE *f) {
  ma2_init(&p->engine);
  p->master = 45;
  memset(p->clip_pan, 255, sizeof p->clip_pan);
  for (int i = 0; i < 16; i++)
    p->bend[i] = 65536;
  memset(p->sensitivity, 2, 16);
  memset(p->rpn_lo, 127, 16);
  memset(p->rpn_hi, 127, 16);
  for (int j = 0; j < 32; ++j) {
    p->engine.fm[j].v[24] = p->mobile;
    if (j < p->fm_count)
      ma2_pan(&p->engine.fm[j], 64);
  }
  for (int i = 0; i < 20; i++)
    p->ch[i] = (channel){0, 0, i >= 16 ? 99 : 100, 127, 64, 0, 0};
  size_t k = 0;
  size_t cut = 0;
  u32 last = frames(p, p->end);
  for (int j = 0; j < p->fm_count; j++)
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
    if (p->mobile) {
      /* MA3 WT gate timers address a channel and note, even when the
         original slot was stolen before the deadline. */
      while (cut < p->gate_count && p->gates[cut].time <= p->clock) {
        const pending_gate *g = &p->gates[cut++];
        if (!g->wt)
          continue;
        const event *e = p->events + g->index;
        if (g->wt < 0)
          zero_velocity_off(p, e->ch, e->value & 127);
        else
          wt_release_note(p, e->ch, e->value & 127);
      }
      /* Pending releases with equal times retain their insertion order. */
      for (;;) {
        int oldest = -1;
        for (int j = 0; j < p->fm_count + p->wt_count; j++)
          if (p->slots[j].off && p->slots[j].off <= p->clock &&
              (oldest < 0 || p->gate_order[j] < p->gate_order[oldest]))
            oldest = j;
        if (oldest < 0)
          break;
        /* The note-off names a channel and key, not a slot. When two
           triggers overlap, release the most recent matching voice. */
        int target = oldest;
        slot *due = &p->slots[oldest];
        for (int j = 0; j < p->fm_count + p->wt_count; j++) {
          slot *other = p->slots + j;
          if (other->off && other->ch == due->ch && other->note == due->note &&
              p->stamp[j] > p->stamp[target])
            target = j;
        }
        due->off = p->slots[target].off;
        p->gate_order[oldest] = p->gate_order[target];
        release_mobile(p, target);
      }
    } else
      for (int j = 0; j < p->fm_count; j++) {
        slot *v = p->slots + j;
        if (v->off && v->off <= p->clock) {
          parameter(p, j, 1, 0);
          v->off = 0;
        }
      }
    while (k < p->count && p->events[k].frame == p->clock)
      perform(p, p->events + k++);
    u32 next = k < p->count ? p->events[k].frame : p->end;
    for (int j = 0; j < p->fm_count + p->wt_count; j++) {
      u32 off = p->slots[j].off;
      if (off && off < next)
        next = off;
    }
    for (int j = 0; j < 2; j++)
      if (p->stop[j] && p->stop[j] < next)
        next = p->stop[j];
    if (cut < p->gate_count && p->gates[cut].time < next)
      next = p->gates[cut].time;
    u32 left = frames(p, next) - frames(p, p->clock);
    while (left) {
      u32 n = left;
      if (n > 512)
        n = 512;
      int32_t l[512] = {0}, r[512] = {0};
      (p->rate == MA3_RATE ? ma3_mix : ma2_mix)(&p->engine, l, r, n);
      if (p->log)
        fprintf(p->log, "0 %u\n", n);
      if (p->states && fwrite(p->engine.fm, 428, p->fm_count, p->states) !=
                           (size_t)p->fm_count)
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
  for (int j = 0; j < p->fm_count; j++) {
    if (p->mobile)
      release_mobile(p, j);
    parameter(p, j, 1, 255);
  }
  printf("fm_slots=%d wt_slots=%d ", p->fm_count, p->wt_count);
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
                    "or Mobile Standard)\n");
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
#ifdef SMAF_ARCHIVE_CHECK
/* Parse without running the mixer. The caller owns the three result words. */
int smaf_parse_check(const u8 *data, size_t size, u32 info[3]) {
  if (!data || !info || size < 10 || size > 16777216)
    return 0;
  player *p = calloc(1, sizeof *p);
  if (!p)
    return 0;
  p->start = UINT32_MAX;
  p->rate = MA3_RATE;
  int ok = parse(p, data, size);
  if (ok) {
    info[0] = (u32)p->count;
    info[1] = p->end;
    info[2] = p->skipped;
  }
  dispose(p);
  return ok;
}
#endif
