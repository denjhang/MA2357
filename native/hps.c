/* Small HPS file driver for the MA-2 synthesis API. */
#include "ma2.h"
#include "ma_mobile_pitch.h"
#include "ma_cli_path.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8;
typedef uint32_t u32;
enum { CLIP_DUAL_MONO = 128, CLIP_CHANNEL_PAN = 255 };
typedef struct {
  const u8 *p;
  size_t n;
} span;
typedef struct {
  u32 frame, order, gate;
  int ch, cmd, value;
} event;
enum gate_kind {
  GATE_NONE, GATE_FM, GATE_WT, GATE_MONO, GATE_ZERO_VELOCITY, GATE_STREAM, GATE_MISSING_PATCH
};
typedef struct {
  u32 time, index;
  union {
    u32 previous; /* previous instance of this channel/key, one-based */
    u32 mono_id; /* one-based first gate, stable through pitch changes */
    u32 stream_mask; /* Mwa IDs released when this gate expires */
  };
  u8 kind, slot;
} pending_gate;
typedef struct {
  u8 bank, pc, volume, expression, pan, mod;
  int octave;
} channel;
typedef struct {
  u8 bank, pc, voice[81], wt_prefix[14], lsb, note, kind, base;
  int16_t *wave;
} patch;
typedef struct {
  int used, ch, note;
  u32 off;
} slot;
typedef struct {
  ma2 engine;
  int numbered, legacy, mobile, fm_count, wt_count;
  unsigned hps_programs;
  int hps_drum_silent; /* channel 9 has a gate but no active FM voice */
  u8 hps_patch[16]; /* one-based setup slot, zero for preset zero */
  u8 sensitivity[16], rpn_hi[16], rpn_lo[16];
  struct {
    u8 *raw;
    size_t n;
    int next_record;
  } samples[128];
  u8 lsb[16], pending_msb[16], pending_lsb[16], master;
  u8 clip_pan[32], clip_pair[32]; /* one-based Mwa IDs, zero if unpaired */
  int bend_delta[16];
  u8 bend_disabled[16];
  u32 bend[16], seek, stop_at;
  u32 stamp[40], gate_order[40], serial, cc_stamp;
  pending_gate *gates;
  u32 wt_head[16][128], fm_head[16][128];
  size_t last_clear[16];
  int fm_active;
  u32 mono_refs[40], mono_id[40];
  u32 wt_note_pitch[8];
  u8 wt_base[8], wt_active, fm_base[32];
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
    int muted;
  } clips[64];
  int hps_tick;
  u32 atr_rate, stop[2], triggers, stream_serial[2], stream_epoch;
  int owner[2], stream_slot[2], stream_count;
  u8 stream_pan[2], stream_velocity[2], stream_attenuation[2];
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
/* Recognized tags outside Mtsp, shared by the three directory readers. */
static int sample_or_unknown_tag(const u8 *tag) {
  static const char fixed[][5] = {
      "MMMD", "CNTI", "OPDA", "MSTR", "MspI", "Mtsu",
      "Mtsq", "Mtsp", "AspI", "Atsu", "Atsq"};
  static const char numbered[][4] = {"MTR", "ATR", "GTR", "Dch", "Awa"};
  for (size_t i = 0; i < sizeof fixed / sizeof *fixed; ++i)
    if (!memcmp(tag, fixed[i], 4))
      return 0;
  for (size_t i = 0; i < sizeof numbered / sizeof *numbered; ++i)
    if (!memcmp(tag, numbered[i], 3))
      return 0;
  return 1;
}

/* MA2 12d10 / MA3 0a7a0, context 4 (Mtsp). A recognized tag from
   another context ends this sample list. Unknown extensions are skipped. */
static int sample_chunk(span *s, const u8 **id, span *body) {
  if (s->n < 9)
    return 0;
  if (!sample_or_unknown_tag(s->p))
    return 0;
  return chunk(s, id, body);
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
/* Each part has one shared pitch latch. Apply a split B/C write
   when its track head is decoded, before deciding whether it is a
   key-off. Parsing entire MTR chunks in file order would see later
   writes from another track. The two upper bits are parse-only. */
static void hps_register(player *p, event *e) {
  if (e->cmd != EXTEND)
    return;
  unsigned *reg = p->regs + e->ch;
  unsigned mask = (e->value & 0x10000 ? 255u : 0u) |
                  (e->value & 0x20000 ? 0xff00u : 0u);
  *reg = (*reg & ~mask) | ((unsigned)e->value & mask);
  e->value = (int)*reg;
}
/* MA2 160c1/16105 and MA3 db71/dbb5 link 64 release nodes.
   Keep the lookahead pool separate from the completed release timeline.
   Only ordinary releases need a second dispatch point: a direct write
   already carries a track placeholder at the same time. */
typedef struct {
  event *head;
  u32 time, order;
} hps_node;
typedef struct {
  hps_node node[64];
  unsigned count;
} hps_pool;
static void hps_expire(player *p, hps_pool *q, u32 now) {
  unsigned n = 0;
  while (n < q->count && q->node[n].time <= now) {
    const hps_node *g = q->node + n++;
    if (g->head->cmd == NOTE)
      p->gates[p->gate_count++] =
          (pending_gate){.time = g->time, .index = g->order, .slot = (u8)g->head->ch};
  }
  if (n) {
    q->count -= n;
    memmove(q->node, q->node + n, q->count * sizeof(*q->node));
  }
}
static void hps_enqueue(player *p, hps_pool *q, event *e, u32 order) {
  if (e->cmd == NOTE && e->ch < 16) {
    /* 16fa0/ea50 takes the earliest strictly future node on this
       part. It may be a direct key-off read ahead by another track. */
    for (unsigned i = 0; i < q->count; ++i) {
      hps_node *old = q->node + i;
      if (old->time <= e->frame || old->head->ch != e->ch)
        continue;
      if (is_release(old->head))
        old->head->cmd = NOP; /* retain the timed kind 1e placeholder */
      --q->count;
      memmove(old, old + 1, (q->count - i) * sizeof(*old));
      break;
    }
  } else if (!is_release(e))
    return;
  if (q->count == 64) {
    /* 16eeb and 17146 both keep the track running on exhaustion. */
    e->cmd = NOP;
    ++p->skipped;
    return;
  }
  u32 due = e->frame + e->gate;
  unsigned i = q->count++;
  while (i && q->node[i - 1].time > due) {
    q->node[i] = q->node[i - 1];
    --i;
  }
  q->node[i] = (hps_node){e, due, order};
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
  hps_pool pool = {0};
  int active = 0;
  if (!p->mobile) {
    size_t notes = 0;
    for (size_t i = 0; i < p->count; i++)
      notes += p->events[i].cmd == NOTE && p->events[i].ch < 16;
    if (notes) {
      p->gates = calloc(notes, sizeof(*p->gates));
      if (!p->gates)
        return 0;
    }
  }
  event *out = malloc(p->count * sizeof *out);
  if (!out)
    return 0;
  if (!p->mobile) {
    /* 162da/dd8a seeks each track up to and including its first
       pending head before moving to the next track. Prefix B/C writes
       (16853/16874) update the latch only, without a synth callback. */
    for (int t = 0; t < 5; ++t) {
      for (size_t i = cur[t]; i < end[t]; ++i) {
        event *e = p->events + i;
        hps_register(p, e);
        if (p->start == UINT32_MAX || e->frame >= p->start)
          break;
        if (e->cmd == EXTEND)
          e->cmd = NOP;
      }
    }
  }
  size_t written = 0;
  unsigned released = 0;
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
      u32 earliest = p->events[cur[pick]].frame;
      if (ms < earliest || (ms == earliest && serial[t] < serial[pick]))
        pick = t;
    }
    if (pick < 0) {
      free(out);
      return 0;
    }
    /* MA2 17146 / MA3 0ebf6 enqueue both a key-off and a normal
       placeholder. Dispatch visible releases first (18faf / 10a5f),
       without advancing a track until its placeholder reaches the
       head. A zero-delay successor becomes visible only then. */
    const event *head = &p->events[cur[pick]];
    if (!p->mobile) {
      if (!active && (p->start == UINT32_MAX || head->frame >= p->start)) {
        /* The cue resets lookahead in track order, not prefix order. */
        active = 1;
        for (int t = 0; t < 5; t++)
          if (cur[t] < end[t])
            hps_enqueue(p, &pool, p->events + cur[t], serial[t]);
      }
      hps_expire(p, &pool, head->frame);
      for (;;) {
        int off = -1;
        for (int t = 0; t < 5; t++) {
          if (cur[t] == end[t] || (released & (1u << t)))
            continue;
          const event *e = &p->events[cur[t]];
          if (e->frame == head->frame && is_release(e) &&
              (off < 0 || serial[t] < serial[off]))
            off = t;
        }
        if (off < 0)
          break;
        out[written] = p->events[cur[off]];
        out[written++].order = serial[off];
        released |= 1u << off;
      }
    }
    if (!(released & (1u << pick))) {
      out[written] = *head;
      /* 16f2c/e9dc inserts the gate when the track head is read.
         Different tracks may enqueue in a different order than key-on. */
      if (!p->mobile && head->cmd == NOTE)
        out[written].order = serial[pick];
      written++;
    }
    released &= ~(1u << pick);
    cur[pick]++;
    if (active && cur[pick] < end[pick])
      hps_register(p, p->events + cur[pick]);
    /* HPS rebuilds the queue in track order at the start cue. Events
       before it must not break ties between the first audible events. */
    serial[pick] = (unsigned)i + 5;
    if (!p->mobile && head->frame < p->start && cur[pick] < end[pick] &&
        p->events[cur[pick]].frame >= p->start)
      serial[pick] = (unsigned)pick;
    if (active && cur[pick] < end[pick])
      hps_enqueue(p, &pool, p->events + cur[pick], serial[pick]);
  }
  hps_expire(p, &pool, UINT32_MAX);
  if (written != p->count) {
    free(out);
    return 0;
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
  if (setup && (len == 18 || len == 19) && v[0] == 67 && v[1] == 2 && v[len - 1] == 247) {
    /* MTR0 gain applies even when the marker is invalid. MA2 152d9
       / MA3 0cd89 accept 43 02 markers 0..7. A rejected definition
       consumes no setup slot and never binds a program. */
    p->legacy = !p->numbered;
    if (v[2] & 0xf8)
      return 1;
    if (p->voices >= 256)
      return 0;
    patch *tone = &p->bank[p->voices++];
    tone->bank = v[3];
    tone->pc = v[4] & 127;
    unpack_legacy(tone->voice, v + 5);
  } else if (setup && len == 5 && v[0] == 67 && v[1] == 2 && v[2] == 128 &&
             v[4] == 247) {
    return 1;
  } else if (setup && (len == 18 || len == 28) && v[0] == 67 && v[1] == 3 &&
             (v[len - 1] == 247 || v[len - 1] == 127)) {
    /* MA2 1553b / MA3 0cfeb admit 43 03 markers 0..15. Repeated
       markers still append in setup order. SCH-W300 terminates with 7f. */
    if (v[2] & 0xf0)
      return 1;
    if (p->voices >= 256)
      return 0;
    patch *tone = &p->bank[p->voices];
    tone->bank = v[3];
    tone->pc = v[4] & 127;
    if (ma2_unpack_vma(tone->voice, v + 5, (size_t)len - 6))
      return 0;
    /* HPS carries the program octave in the second payload byte.
       Bind it to this bank/program patch, outside the VMA converter. */
    tone->voice[2] = v[6] & 3;
    tone->voice[0] = 16;
    p->voices++;
  } else
    p->skipped++;
  return 1;
}
/* Normalize short HPS controls before reconstructing the cue state. */
static void hps_control(event *e) {
  static const u8 expression[16] = {0,  0,  31, 39,  47,  55,  63,  71,
                                    79, 87, 95, 103, 111, 119, 127, 127};
  static const u8 mod[16] = {128, 0,  8,  16, 24, 32,  40,  48,
                             56,  64, 72, 80, 96, 112, 127, 128};
  if (e->cmd > 0 && e->cmd < 15) {
    e->value = expression[e->cmd];
    e->cmd = 59;
  } else if (e->cmd > 32 && e->cmd < 47) {
    e->value = mod[e->cmd & 15];
    e->cmd = 51;
  } else if (e->cmd < 48)
    e->cmd = NOP;
}

/* MA2 13df0 / MA3 0b8b0 reserve four zero bytes for the end marker. */
static int atr_var(span *s) {
  return s->n >= 4 && !be(s->p) ? -1 : var(s);
}

enum sequence_type { HPS_SINGLE, HPS_NUMBERED, ATR_AUDIO };
static int sequence(player *p, span s, int tick, int gate, enum sequence_type type,
                    u32 marker, u32 stop) {
  int audio = type == ATR_AUDIO;
  size_t bytes = s.n;
  u32 previous_end = p->end;
  u32 ms = 0;
  while (s.n) {
    if (bytes - s.n == stop) {
      if (!audio)
        p->end = previous_end > ms ? previous_end : ms;
      break;
    }
    if (bytes - s.n == marker && ms < p->start)
      p->start = ms;
    /* MA2 13c10 / MA3 0b6d0 compare cue offsets at event boundaries.
       A terminator resolves the end even if no event matched stop. */
    if (s.n >= 4 && !be(s.p)) {
      if (type == HPS_NUMBERED)
        p->end = previous_end > ms ? previous_end : ms;
      /* merge_tracks requires each track to occupy one contiguous range. */
      return push(p, (event){.frame = ms, .order = audio ? 4 : p->tracks,
                             .ch = audio ? 16 : 4 * (int)p->track_index, .cmd = NOP});
    }
    int delay = atr_var(&s);
    int a = byte(&s);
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
        if (len < 1 || !take(&s, (size_t)len, &v) || v[len - 1] != 247)
          return 0;
        if (!audio && len == 6 && v[0] == 67 && v[1] == 1 && v[2] == 128 &&
            v[5] == 247) {
          e.cmd = NOP;
        } else if (!audio && len == 6 && v[0] == 67 &&
                   (v[1] == 2 || v[1] == 3) && v[5] == 247) {
          unsigned hi = v[3] & 240;
          if (v[2] == 144 && (hi == 176 || hi == 192)) {
            e.ch = v[3] & 15;
            e.value = hi == 176 ? 0x10000 | v[4] : 0x20000 | (v[4] << 8);
            const u8 *q = s.p;
            if (s.n >= 10 && q[0] == 0 && q[1] == 255 && q[2] == 240 &&
                q[3] == 6 && q[4] == 67 && (q[5] == 2 || q[5] == 3) &&
                q[6] == 144 && q[7] == (v[3] ^ 0x70) && q[9] == 247) {
              e.value |= 0x30000 | (hi == 192 ? q[8] : q[8] << 8);
              s.p += 10;
              s.n -= 10;
            }
            e.cmd = EXTEND;
          } else if (v[2] != 145)
            p->skipped++;
        } else
          p->skipped++;
      } else if (type != 0)
        return 0;
    } else if (a) {
      int duration = atr_var(&s);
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
      e.ch += b >> 6;
      e.cmd = b & 63;
      if (e.cmd >= 48) {
        e.value = byte(&s);
        if (e.value < 0)
          return 0;
        /* A long HPS controller outside the MIDI data range produces
           no write, including during cue setup. Bank and octave have
           their own encodings and can legitimately set the high bit. */
        if (!audio && e.value >= 128 &&
            (e.cmd == 51 || e.cmd == 55 || e.cmd == 58 || e.cmd == 59))
          e.cmd = NOP;
      } else
        hps_control(&e);
    }
    if (!push(p, e))
      return 0;
  }
  /* MA2 12fb0 / MA3 0aa70 select timing mode 1 for MTR0 and mode 2
     for MTR1..4. Only mode 1 extends a natural end by pending gates. */
  if (type == HPS_NUMBERED)
    p->end = previous_end > ms ? previous_end : ms;
  /* Without a terminator an explicit stop must match an event or EOF. */
  return stop == UINT32_MAX || bytes - s.n == stop;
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
    /* A 0C record carries a full FM period. Unlike a WT sample its bitmap
       starts immediately after the wave number, with no format byte. */
    if (v[4] == 12 && n == 2348 && (v[5] == 15 || v[5] == 23 || v[5] == 31)) {
      u8 period[2048];
      for (unsigned k = 0; k < sizeof period; ++k) {
        const u8 *group = v + 6 + (k / 7) * 8;
        period[k] = (group[1 + k % 7] & 127) | (((group[0] >> (6 - k % 7)) & 1) << 7);
      }
      if (ma2_upload(&p->engine, v[5], period, sizeof period))
        return 0;
      continue;
    }
    if (v[4] == 3 && n > 9 && v[5] < 128 && (p->rate == MA3_RATE || v[6] < 4)) {
      u8 id = v[5];
      if (p->samples[id].raw || n > 131072)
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
      /* Decode after setup. The voice can follow the sample record
         and determines the endpoint used by the interpolator. */
      p->samples[id].raw = raw;
      p->samples[id].n = len;
      p->samples[id].next_record = part.n && part.p[0] == 240;
      continue;
    }
    if (v[4] == 7 && n == 7 && v[5] <= 2) {
      p->wt_count = 8 - v[5];
      p->stream_count = v[5];
    }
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
      /* A custom WT drum stores middle C for the MA3 steal lookup.
         Its playback pitch comes from the sample rate below. */
      t->base = 60;
      memcpy(t->wt_prefix, data + 2, 13); t->wt_prefix[13] = 0;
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
static int mobile_patch_samples(player *p) {
  /* FUN_10020050 assigns the first WT block at 0x4010. */
  size_t address = 0x4010;
  for (unsigned i = 0; i < p->voices; ++i) {
    patch *t = p->bank + i;
    if (t->kind != 1)
      continue;
    unsigned id = t->voice[32], fmt = t->voice[4];
    unsigned end = t->voice[28] + 256u * t->voice[29];
    if (id >= 128 || !p->samples[id].raw || !end || fmt == 1)
      continue;
    t->wt_prefix[7] = (u8)(address >> 8);
    t->wt_prefix[8] = (u8)address;
    address += p->samples[id].n + (p->samples[id].n & 1) + 14;
    /* The decoder consumes whole ADPCM bytes. For odd endpoints the
       last high nibble supplies the interpolator's extra sample. */
    size_t bytes = fmt == 0 ? (end + 1) / 2 : end;
    size_t count = fmt == 0 ? bytes * 2 : bytes;
    t->wave = calloc(count + 1, sizeof *t->wave);
    if (!t->wave)
      return 0;
    size_t available = p->samples[id].n;
    if (available > bytes)
      available = bytes;
    u8 *src = p->samples[id].raw, *tail = NULL;
    /* FUN_10033950 receives an even-padded payload followed by the
       14-byte WT header. Only copy bytes within the declared endpoint. */
    if (!fmt && available < bytes) {
      tail = calloc(bytes, 1);
      if (!tail)
        return 0;
      memcpy(tail, src, available);
      size_t offset = available + (available & 1);
      memcpy(tail + offset, t->wt_prefix, bytes - offset < 14 ? bytes - offset : 14);
      src = tail;
      available = bytes;
    }
    int decoded = ma2_decode(fmt, src, available, t->wave, count);
    free(tail);
    if (!decoded)
      return 0;
    if (fmt == 2)
      for (size_t k = available; k < count; ++k)
        t->wave[k] = INT16_MIN;
    /* On a 16-byte boundary MA2/3 can interpolate into the next
       internal Yamaha record (F0 43), even after the last Mtsu
       sample. Model that word explicitly without reading past wave. */
    if (end % 8 == 0 && (p->samples[id].next_record || fmt == 0))
      t->wave[end] = 0x43f0;
  }
  return 1;
}
static int mobile_sequence(player *p, span s, int tick, int gate) {
  u32 ms = 0;
  size_t size = s.n;
  /* MA2 13810 / MA3 0b2d0 validate the decompressed byte range. */
  if (p->seek == UINT32_MAX)
    p->seek = 0;
  if (p->stop_at == UINT32_MAX)
    p->stop_at = 0;
  else if (!p->stop_at)
    return 0;
  if (p->seek >= size || p->stop_at > size || (p->stop_at && p->seek >= p->stop_at))
    return 0;
  int found_start = 0;
  int vel[16];
  unsigned mode_locked = 0;
  for (int i = 0; i < 16; i++)
    vel[i] = 64;
  while (s.n) {
    if (size - s.n == p->seek) {
      p->start = ms;
      found_start = 1;
    }
    /* MA2 142eb / MA3 0bd9b latch the stop time only on equality.
       An offset inside an event leaves the stop unresolved until EOT. */
    if (p->stop_at && size - s.n == p->stop_at) {
      p->end = ms;
      return found_start;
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
        /* MA2 14556 / MA3 0c006 always write the EOT clock. */
        return found_start && push(p, e);
      }
      if (a != 0)
        return 0;
    } else if (st == 240) {
      int n = mobile_vlq(&s);
      const u8 *v;
      if (n < 1 || !take(&s, n, &v) || v[n-1] != 247)
        return 0;
      if (n == 7 && v[0] == 67 && v[1] == 121 && v[2] == 6 && v[3] == 127 &&
          v[4] == 0 && v[6] == 247) {
        e.cmd = 61;
        e.value = v[5] & 127;
      } else if (n == 9 && !memcmp(v, "\x43\x79\x06\x7f\x08", 5) &&
                 v[6] && v[6] <= 32 && v[7] && v[7] <= 32 && v[6] != v[7] &&
                 v[8] == 247) {
        /* MA2 18000 / MA3 fab0, case 8. Both IDs share a note gate. */
        e.cmd = 78;
        e.value = (v[5] != 0) * 65536 + v[6] * 256 + v[7];
      } else if (n == 9 && !memcmp(v, "\x43\x79\x06\x7f\x0b", 5) &&
                 v[5] && v[5] <= 32 && v[6] <= 2 && v[7] < 128 && v[8] == 247) {
        /* Pre-roll and playback both decode stream pan. See MA2 RVAs
           17700/18000 and MA3 RVAs f1b0/fab0. */
        e.cmd = 74;
        e.value = (v[5] - 1) * 256 +
                  (v[6] == 2 ? CLIP_DUAL_MONO : v[6] == 1 ? CLIP_CHANNEL_PAN : v[7]);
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
        /* Either form of the first note locks the mode on every channel. */
        mode_locked = 0xffffu;
        e.value = a | (vel[ch] << 8);
        e.cmd = NOTE;
        e.gate = (u32)dur * gate;
        break;
      }
      /* MA2 14270 / MA3 0bd20: pressure consumes two data bytes
         for an individual key, one for a channel. Retain its clock. */
      case 10: {
        int pressure = byte(&s);
        if (pressure < 0 || pressure > 127)
          return 0;
        break;
      }
      case 13:
        break;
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
          if (e.value <= 24)
            e.cmd = 79;
          break;
        case 38:
          e.cmd = 77;
          break;
        case 32:
          e.cmd = 62;
          break;
        case 126:
        case 127:
          /* MA2 18457 / MA3 0ff07 share a per-channel lock across
             pre-roll and playback. CC127=0 only locks the channel. */
          if (e.value == (a == 126)) {
            unsigned mask = 1u << ch;
            if (a == 126 && !(mode_locked & mask))
              e.cmd = 73;
            mode_locked |= mask;
          }
          break;
        case 64:
          e.cmd = 60;
          break;
        case 120:
        case 123:
          if (!e.value)
            e.cmd = a;
          break;
        case 121:
          /* MA2 FUN_10018000 forwards only zero-valued resets.
             FUN_10028e40 handles the channel reset (case 75 below). */
          if (!e.value) {
            /* MA2 10018400 / MA3 1000feb0 reset the channel's cached
               velocity to map[64]. 0x8n reuses it until the next 0x9n.
               Only future onsets change, including after pre-roll. */
            vel[ch] = 64;
            e.cmd = 75;
          }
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
  /* With no EOT, the original still checks the final position. */
  return found_start && (!p->stop_at || p->stop_at == size);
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
/* MA2 13550 / MA3 0b010. The score track reader accepts six units. */
static int score_unit(u8 code) {
  return code < 2 ? 0 : unit(code);
}

enum { M_CUE, M_SETUP, M_SCORE, M_AUDIO, M_PARTS };
typedef struct {
  span part[M_PARTS];
  int tick, compressed;
  unsigned skipped;
} score_parts;

/* MA2 13320 / MA3 0ade0. Scan before decoding. Each later occurrence
   replaces the previous one, even when the score precedes its setup. */
static int score_parts_read(span body, int mobile, score_parts *out) {
  static const char tags[M_PARTS][5] = {"MspI", "Mtsu", "Mtsq", "Mtsp"};
  const u8 *head;
  if (!take(&body, mobile ? 20 : 6, &head) ||
      (mobile ? (head[0] != 1 && head[0] != 2) : head[0] != 0) ||
      head[1] || head[2] != head[3] || !score_unit(head[2]))
    return 2;
  out->tick = score_unit(head[2]);
  out->compressed = head[0] == 1;
  while (body.n >= 9) {
    unsigned i = 0;
    while (i < M_PARTS && memcmp(body.p, tags[i], 4))
      ++i;
    const u8 *id;
    if (i < M_PARTS) {
      if (!chunk(&body, &id, &out->part[i]))
        return 2;
    } else {
      span ignored;
      if (!memcmp(body.p, "Mwa", 3) || !sample_chunk(&body, &id, &ignored))
        return 2;
      out->skipped++;
    }
  }
  return out->part[M_SCORE].p ? 0 : 4;
}

static void hps_cues(span cue, u32 slots[32]);

static int mobile_track(player *p, span body) {
  score_parts parts = {0};
  if (p->tracks || p->atr_rate || score_parts_read(body, 1, &parts))
    return 0;
  p->mobile = 1;
  p->wt_count = 8;
  p->stream_count = 2;
  p->start = 0;
  p->skipped += parts.skipped;
  /* MA2 13ee3 / MA3 0b993 use the HPS reader for Mobile too.
     Start and stop are independent, and the last value of each wins. */
  u32 cues[32];
  hps_cues(parts.part[M_CUE], cues);
  p->seek = cues[0];
  p->stop_at = cues[1];
  if (parts.part[M_SETUP].p && !mobile_setup(p, parts.part[M_SETUP]))
    return 0;
  if (!(parts.compressed ? compressed_score : mobile_sequence)(
          p, parts.part[M_SCORE], parts.tick, parts.tick))
    return 0;
  span part = parts.part[M_AUDIO];
  while (part.n) {
    span sample;
    const u8 *tag;
    if (!sample_chunk(&part, &tag, &sample)) {
      p->skipped++;
      break;
    }
    unsigned i = tag[3];
    /* Both original loaders ignore bit 7 of the format byte. */
    unsigned encoding = sample.n ? sample.p[0] & 127 : 0;
    if (memcmp(tag, "Mwa", 3) || i < 1 || i > 32 || sample.n <= 3 ||
        /* 20.12 sample position. ADPCM expands each payload byte to
           two samples, both 8-bit formats expand it to one. */
        sample.n - 3 > (encoding == 0x20 ? 0x7ffffu : 0xfffffu) ||
        (encoding != 0x20 && encoding != 0x01 && encoding != 0x11)) {
      p->skipped++;
      continue;
    }
    /* Mwa registration retains the first accepted payload per slot. */
    if (p->clips[i].pcm)
      continue;
    unsigned rate = sample.p[1] * 256u + sample.p[2];
    /* Mono Yamaha ADPCM, signed 8-bit and offset-binary 8-bit. */
    unsigned fmt = encoding == 0x20 ? 0 : encoding == 0x01 ? 3 : 2;
    /* MA2 15860 / MA3 0d310 require more than 20 ms of payload.
       Invalid streams remain silent without falling back to drums. */
    if (rate < 4000 || rate > (fmt ? 12000u : 24000u) ||
        sample.n - 3 <= rate / (fmt ? 50u : 100u)) {
      p->clips[i].muted = 1;
      continue;
    }
    p->clips[i].muted = 0;
    p->clips[i].rate = rate;
    size_t n = (sample.n - 3) * (fmt ? 1 : 2);
    p->clips[i].pcm = malloc(n * sizeof(int16_t));
    if (!p->clips[i].pcm ||
        ma2_decode(fmt, sample.p + 3, sample.n - 3, p->clips[i].pcm, n) != n)
      return 0;
    p->clips[i].n = n;
  }
  p->tracks++;
  return mobile_patch_samples(p);
}
/* MA2 135d0 / MA3 0b090. Each cue slot contains two byte offsets
   followed by two unresolved times. Never read past the MspI chunk. */
static void hps_cues(span cue, u32 slots[32]) {
  static const char sections[] = "ABEIKSR";
  for (unsigned i = 0; i < 32; ++i)
    slots[i] = UINT32_MAX;
  while (cue.n >= 8) {
    size_t length = 8;
    if (cue.p[0] == 's' && (cue.p[1] == 't' || cue.p[1] == 'p'))
      slots[cue.p[1] == 'p'] = be(cue.p + 3);
    else {
      const char *section = memchr(sections, cue.p[1], sizeof sections - 1);
      if (cue.p[0] != 'P' || !section || cue.n < 12)
        break;
      unsigned slot = 4 * (1 + (unsigned)(section - sections));
      slots[slot] = be(cue.p + 3);
      slots[slot + 1] = be(cue.p + 7);
      length = 12;
    }
    cue.p += length;
    cue.n -= length;
  }
}

static int track(player *p, span body, unsigned number, int *voice_setup) {
  score_parts parts = {0};
  if (p->mobile || p->tracks >= 4 || score_parts_read(body, 0, &parts))
    return 0;
  p->skipped += parts.skipped + (parts.part[M_AUDIO].p != NULL);
  span setup = parts.part[M_SETUP];
  while (setup.n) {
    /* MA2 13ba0 / MA3 0b660: one setup across the selected tracks
       must contain an appropriate Yamaha instrument record. */
    if (setup.n >= 21 && setup.p[3] == 67 && setup.p[4] == (number ? 3 : 2))
      *voice_setup = 1;
    if (byte(&setup) != 255 || byte(&setup) != 240 || !exclusive(p, &setup, 1))
      return 0;
  }
  u32 cues[32];
  hps_cues(parts.part[M_CUE], cues);
  u32 marker = cues[0] == UINT32_MAX ? 0 : cues[0];
  u32 stop = cues[1];
  if (marker >= parts.part[M_SCORE].n || marker >= stop ||
      (stop != UINT32_MAX && stop > parts.part[M_SCORE].n))
    return 0;
  if (p->hps_tick && p->hps_tick != parts.tick)
    return 0;
  p->hps_tick = parts.tick;
  u32 prior = p->start;
  p->start = UINT32_MAX;
  if (!sequence(p, parts.part[M_SCORE], parts.tick, parts.tick,
                number ? HPS_NUMBERED : HPS_SINGLE, marker, stop) ||
      p->start == UINT32_MAX ||
      (p->tracks && prior != p->start))
    return 0;
  p->tracks++;
  return 1;
}
/* MA2 13840 / MA3 0b300. The last cue and score win, but the first
   sample with each valid one-based ID owns that slot. */
typedef struct {
  span cue, score, wave[63];
  unsigned rate, skipped;
  int tick;
} audio_parts;

static int audio_parts_read(span body, audio_parts *out) {
  const u8 *header;
  if (!take(&body, 6, &header) || header[0] || header[1] ||
      (header[2] != 16 && header[2] != 17) || (header[3] & 0xf0) ||
      header[4] != header[5] || !score_unit(header[4]))
    return 2;
  out->rate = header[2] == 16 ? 4000 : 8000;
  out->tick = score_unit(header[4]);
  int found = 0;
  while (body.n >= 9) {
    span item;
    const u8 *id;
    if (!chunk(&body, &id, &item))
      return 2;
    if (!memcmp(id, "Atsq", 4))
      out->score = item;
    else if (!memcmp(id, "AspI", 4))
      out->cue = item;
    else if (!memcmp(id, "Awa", 3)) {
      unsigned i = id[3];
      if (i && i < 63 && !out->wave[i].p) {
        out->wave[i] = item;
        found = 1;
      }
    } else if (memcmp(id, "Atsu", 4)) {
      if (!memcmp(id, "Mwa", 3) || !sample_or_unknown_tag(id))
        return 2;
      out->skipped++;
    }
  }
  return found && out->score.p ? 0 : 4;
}

/* MA2 13b10 / MA3 0b5d0: only the first two tag bytes matter.
   Stop at an unknown record and keep the last value for each tag. */
typedef struct {
  u32 start, stop;
} atr_cue;

static atr_cue atr_cue_read(span cue) {
  atr_cue result = {UINT32_MAX, UINT32_MAX};
  while (cue.n >= 8) {
    if (!memcmp(cue.p, "st", 2))
      result.start = be(cue.p + 3);
    else if (!memcmp(cue.p, "sp", 2))
      result.stop = be(cue.p + 3);
    else
      break;
    cue.p += 8;
    cue.n -= 8;
  }
  return result;
}

/* MA2 13810 / MA3 0b2d0. Resolve unspecified endpoints before comparison. */
static int atr_cue_bounds(atr_cue cue, u32 size, u32 *start, u32 *stop) {
  *start = cue.start == UINT32_MAX ? 0 : cue.start;
  *stop = cue.stop == UINT32_MAX ? size : cue.stop;
  return *start < *stop && *stop <= size;
}

static int audio_track(player *p, span body) {
  audio_parts parts = {0};
  if (p->mobile || p->atr_rate || audio_parts_read(body, &parts))
    return 0;
  p->atr_rate = parts.rate;
  p->skipped += parts.skipped;
  u32 marker, stop;
  if (!atr_cue_bounds(atr_cue_read(parts.cue), (u32)parts.score.n, &marker, &stop))
    return 0;
  int cut = stop < parts.score.n;
  u32 previous_end = p->end;
  size_t first_event = p->count;
  /* MA2 12fb0 / MA3 0aa70 require a common time base and cue time,
     even when cue byte offsets differ between tracks. */
  u32 prior = p->start;
  p->start = UINT32_MAX;
  if (!sequence(p, parts.score, parts.tick, parts.tick, ATR_AUDIO, marker, stop) ||
      p->start == UINT32_MAX ||
      (p->tracks && (p->hps_tick != parts.tick || p->start != prior)))
    return 0;
  /* The cue stops the ATR timeline. An already scheduled note can
     still sound for its full gate while another track is playing. */
  if (cut && first_event < p->count) {
    u32 end = p->events[p->count-1].frame;
    p->end = end > previous_end ? end : previous_end;
  }
  /* MA2 15173 / MA3 0cc23 register the first 32 occupied IDs in
     ascending order. An empty Awa still occupies a registration. */
  unsigned registered = 0;
  for (unsigned i = 1; i < 63 && registered < 32; ++i) {
    span item = parts.wave[i];
    if (!item.p)
      continue;
    ++registered;
    if (!item.n)
      continue;
    if (p->clips[i].pcm || item.n > 0x7ffff)
      return 0;
    size_t n = item.n * 2;
    p->clips[i].pcm = malloc(n * sizeof(int16_t));
    if (!p->clips[i].pcm || ma2_decode(0, item.p, item.n, p->clips[i].pcm, n) != n)
      return 0;
    p->clips[i].n = n;
  }
  return 1;
}
static void dispose(player *p) {
  if (!p)
    return;
  for (int i = 0; i < 64; i++)
    free(p->clips[i].pcm);
  for (unsigned i = 0; i < p->voices; ++i)
    free(p->bank[i].wave);
  for (int i = 0; i < 128; i++) {
    free(p->samples[i].raw);
  }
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
/* HPS and Mobile restore each control's last value at MspI start,
   omitting defaults and sending the rest in channel/controller order. */
static void cue_controls(player *p, u32 first) {
  const int cmds[] = {51, 55, 58, 59, 60, 63};
  const int defaults[] = {0, 100, 64, 127, 0, 8192};
  event pending[16][6] = {0};
  /* MA2 17700/190a0, MA3 f1b0: the wheel captures the range at
     message time. Later data entry affects the next wheel movement. */
  u8 hi[16], lo[16], range[16];
  memset(hi, 127, sizeof hi);
  memset(lo, 127, sizeof lo);
  memset(range, 2, sizeof range);
  size_t stop = 0, out = 0;
  while (stop < p->count && p->events[stop].frame < first) {
    event e = p->events[stop++];
    if (e.ch >= 16) {
      p->events[out++] = e;
      continue;
    }
    int ch = e.ch;
    if (e.cmd == 70)
      lo[ch] = (u8)e.value;
    if (e.cmd == 71)
      hi[ch] = (u8)e.value;
    if (e.cmd == 79 && !lo[ch] && !hi[ch]) {
      range[ch] = (u8)e.value;
      /* A zero pre-roll range suppresses pre-roll wheel writes only.
         At start, MA2 190a0 emits no range update for zero or two. */
      if (!range[ch])
        e.value = 2;
    }
    if (e.cmd == 63) {
      if (!range[ch])
        continue;
      e.value |= (int)range[ch] << 16;
    }
    if (e.cmd == 75) {
      pending[ch][5].cmd = 0;
      hi[ch] = lo[ch] = 127;
      pending[e.ch][0].cmd = pending[e.ch][3].cmd = pending[e.ch][4].cmd = 0;
      e.cmd = 76;
    }
    int i = 0;
    while (i < 6 && e.cmd != cmds[i])
      ++i;
    if (i == 6 || (!p->mobile && i >= 4))
      p->events[out++] = e;
    else {
      if (e.cmd == 60 && e.value < 64)
        e.value = 0;
      pending[e.ch][i] = e;
    }
  }
  for (int ch = 0; ch < 16; ++ch)
    for (int i = 0; i < 6; ++i) {
      event e = pending[ch][i];
      if (e.cmd && (e.value & 65535) != defaults[i])
        p->events[out++] = e;
    }
  while (out < stop)
    p->events[out++].cmd = NOP;
}
static int parse(player *p, const u8 *data, size_t len) {
  ma2_init(&p->engine);
  span input = {data, len}, body;
  const u8 *id;
  if (!chunk(&input, &id, &body) || memcmp(id, "MMMD", 4) || body.n < 2)
    return 0;
  span atr = {0};
  /* MA2 12820 / MA3 0a2b0 first validate CNTI, then register
     the last chunk for each track number before parsing any track. */
  span info, mtr[6] = {{0}};
  if (!chunk(&body, &id, &info) || memcmp(id, "CNTI", 4) || info.n < 5 ||
      (p->rate == MA2_RATE && info.p[0]))
    return 0;
  int content_type = info.p[1];
  int mobile = content_type >= 0x30 && (content_type & 15) >= 2;
  if (content_type >= 0x60 || (mobile && (content_type & 15) > 3))
    return 0;
  /* MA2 100129c5/10012a78 and MA3 1000a455/1000a508 scan only while
     more than a chunk header and CRC remain. This also accepts a
     complete final track without CRC or with an extra trailer word. */
  while (body.n > 10) {
    span item;
    if (!chunk(&body, &id, &item))
      return 0;
    if (!memcmp(id, "CNTI", 4))
      return 0;
    if (!memcmp(id, "MTR", 3) && id[3] < 6)
      mtr[id[3]] = item;
    else if (!memcmp(id, "ATR", 3) && !id[3])
      atr = item;
  }
  if (mobile) {
    /* MA2 13ea0 / MA3 0b950 select only MTR5, even with an ATR0. */
    if (mtr[5].n < 21 || !mobile_track(p, mtr[5]))
      return 0;
  } else {
    p->numbered = atr.p || mtr[1].p || mtr[2].p || mtr[3].p || mtr[4].p;
    int voice_setup = 0;
    for (unsigned j = p->numbered ? 1 : 0; j <= 4; ++j) {
      if (!mtr[j].p)
        continue;
      p->track_index = j ? j - 1 : 0;
      if (!mtr[j].n || mtr[j].p[0] || !track(p, mtr[j], j, &voice_setup))
        return 0;
    }
    if (p->tracks && !voice_setup)
      return 0;
    if (atr.p && !audio_track(p, atr))
      return 0;
  }
  /* CNTI selects the FM width independently of compression or patches. */
  p->fm_count = p->mobile && (content_type & 15) == 3 ? 32 : 16;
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
  /* MspI on HPS, ATR and Mobile sets the playback origin even if a
     note precedes it. Controls in the prefix still set up playback.
     Events at the cue time participate regardless of byte offset. */
  if (p->start != UINT32_MAX)
    first = p->start;
  if (first > p->end)
    return 0;
  if (first)
    for (size_t i = 0; i < p->count && p->events[i].frame < first; ++i)
      if (p->events[i].cmd == NOTE)
        p->events[i].cmd = NOP;
  if (first)
    cue_controls(p, first);
  for (size_t i = 0; i < p->count; i++) {
    event *e = p->events + i;
    /* Only the melodic channels start at volume 100. ATR starts at
       99 and must retain an explicit volume 100 before its cue. */
    if (e->ch < 16 && e->frame < first && ((e->cmd == 51 && e->value == 0) ||
                             (e->cmd == 58 && e->value == 64) ||
                             (e->cmd == 55 && e->value == 100) ||
                             (e->cmd == 59 && e->value == 127)))
      e->cmd = NOP;
    e->frame = e->frame < first ? 0 : e->frame - first;
  }
  p->end -= first;
  /* Both loaders reject a Mobile playback window of 20 ms or less, even when
     note gates extend beyond the end marker. */
  if (p->mobile && p->end <= 20)
    return 0;
  /* A queued note-off still splits the audio callback after voice stealing
     or a mono slide has detached it from its original slot. */
  if (!p->mobile) {
    for (size_t i = 0; i < p->gate_count; i++)
      p->gates[i].time -= first;
  } else {
    p->gates = calloc(p->count, sizeof(*p->gates));
    if (!p->gates)
      return 0;
    for (size_t i = 0; i < p->count; i++) {
      event *e = p->events + i;
      if (e->cmd == NOTE && e->gate)
        p->gates[p->gate_count++] =
            (pending_gate){.time = e->frame + e->gate, .index = (u32)i};
    }
    qsort(p->gates, p->gate_count, sizeof(*p->gates), compare_time);
    /* Track order is consumed by merge_tracks. Reuse it for the sorted
       gate index so each successful trigger can select a release path. */
    for (size_t i = 0; i < p->gate_count; ++i)
      p->events[p->gates[i].index].order = (u32)i;
  }
  return 1;
}
/* MA2 168d0 / MA3 0e380 search the first 16 registered HPS patches
   in setup order. A miss resets the bank used by the next program too. */
static void hps_program(player *p, int j, u8 pc) {
  channel *ch = p->ch + j;
  p->hps_programs |= 1u << j;
  /* Keep the requested key for diagnostics on a fallback note. */
  ch->bank = p->pending_msb[j];
  ch->pc = pc;
  for (unsigned i = 0; i < p->voices && i < 16; ++i) {
    const patch *v = p->bank + i;
    if (v->bank == ch->bank && v->pc == pc) {
      p->hps_patch[j] = (u8)(i + 1);
      return;
    }
  }
  p->pending_msb[j] = 0;
  p->hps_patch[j] = 0;
}
static const u8 *voice(player *p, int j) {
  channel *ch = p->ch + j;
  /* MA2 28893/2889f and MA3 20ae3/20aef initialize melodic
     channels to preset zero. Only a program change binds a patch,
     even when program zero is present in the MTR0 setup. */
  if (!p->hps_patch[j]) {
    if (ch->bank || ch->pc)
      p->skipped++;
    return ma2_preset(0);
  }
  p->custom++;
  return p->bank[p->hps_patch[j] - 1].voice;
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
  if (p->mono_refs[j]) {
    p->mono_refs[j] = 0;
    if (j < p->fm_count)
      --p->fm_active;
    else
      --p->wt_active;
  }
  if (j < p->fm_count) {
    parameter(p, j, 1, 0);
  } else
    ma2_wt_key(p->engine.wt + j - p->fm_count, 0);
  v->off = 0;
  p->stamp[j] = ++p->serial;
}
/* Mobile keeps a LIFO list of logical notes per channel. A drum steal
   looks up the stored base pitch, which need not match the score key.
   An older entry can therefore outlive reuse of its physical slot. */
static void wt_release_note(player *p, int ch, int note) {
  u32 *head = &p->wt_head[ch][note];
  if (!*head)
    return;
  pending_gate *g = p->gates + *head - 1;
  *head = g->previous;
  int j = g->slot;
  ma2_wt_key(p->engine.wt + j - p->fm_count, 0);
  p->slots[j].off = 0;
  p->stamp[j] = ++p->serial;
  --p->wt_active;
}
static void fm_release_note(player *p, int ch, int note) {
  /* A key-off consumes the newest logical note. During a steal its slot
     may differ from the slot selected to receive the next voice. */
  if (!p->mono[ch]) {
    u32 *head = &p->fm_head[ch][note];
    if (!*head)
      return;
    pending_gate *g = p->gates + *head - 1;
    *head = g->previous;
    int j = g->slot;
    parameter(p, j, 1, 0);
    p->slots[j].off = 0;
    p->stamp[j] = ++p->serial;
    --p->fm_active;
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
/* The original per-channel list searches by key across both engines.
   Gate storage is sorted by deadline, so compare the source event indices. */
static void mobile_release_key(player *p, int ch, int note) {
  u32 fm = p->fm_head[ch][note], wt = p->wt_head[ch][note];
  if (!fm && !wt) {
    for (int j = p->fm_count; j < p->fm_count + p->wt_count; ++j)
      if (p->mono_refs[j] && p->slots[j].ch == ch && p->slots[j].note == note) {
        release_mobile(p, j);
        return;
      }
  }
  if (wt && (!fm || p->gates[wt - 1].index > p->gates[fm - 1].index))
    wt_release_note(p, ch, note);
  else
    fm_release_note(p, ch, note);
}
/* MA2 21ce7 / MA3 19f37. Even a key-off which finds no node
   advances the shared command sequence. */
static void mobile_note_off(player *p, int ch, int note) {
  u32 before = p->serial;
  mobile_release_key(p, ch, note);
  if (before == p->serial)
    ++p->serial;
}
/* Original 0x21ae0 returns a slot and a separate steal flag. Logical
   active counts can disagree with the number of occupied slots. */
static int select_mobile_slot(const player *p, int wt, int *steal) {
  int lo = wt ? p->fm_count : 0;
  int count = wt ? p->wt_count : p->fm_count;
  int best = lo;
  u32 oldest = UINT32_MAX;
  *steal = (wt ? p->wt_active : p->fm_active) >= count;
  for (int j = lo; j < lo + count; ++j) {
    if ((*steal || !p->slots[j].off) && p->stamp[j] < oldest) {
      oldest = p->stamp[j];
      best = j;
    }
  }
  return best;
}
static int pick_slot(player *p, int wt) {
  int steal;
  int best = select_mobile_slot(p, wt, &steal);
  if (steal) {
    /* The selected slot supplies a base pitch. The newest note with
       that key may belong to the other engine, even for a drum. */
    int key = wt ? p->wt_base[best - p->fm_count] : p->fm_base[best];
    mobile_note_off(p, p->slots[best].ch, key);
  }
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
/* MA2 FUN_10031f60 updates only the Q16 ratio and dirty bit.
   The base pitch belongs to note-on, including on a recycled slot. */
static void wt_bend(ma2_wt *voice, u32 ratio) {
  for (unsigned i = 0; i < 4; ++i)
    voice->v[16 + i] = (u8)(ratio >> (8 * i));
  voice->v[4] |= 8;
}

static u32 bend_ratio(int delta, int sensitivity) {
  /* MA2 27f20 and MA3 20170 clamp the Q16 ratio at 4x. */
  int offset = delta * sensitivity;
  if (offset >= 2 * 98304)
    return 0x40000;
  return (u32)(0.5 + 65536.0 * exp2(offset / 98304.0));
}
/* MA2 18a20 / MA3 104d0. Drum channels use two disjoint key
   ranges for the 32 Mwa streams. A missing stream stays silent. */
enum { MOBILE_NOTE = -1, MOBILE_IGNORE = -2 };
static int mobile_stream_key(int drum, unsigned note) {
  if (!drum || (note >= 13 && note <= 91))
    return MOBILE_NOTE;
  if (note > 91)
    note -= 79;
  return note < 32 ? (int)note : MOBILE_IGNORE;
}

/* MA2 23479 -> 229c0 -> 14a0. Channel stop also runs at song end. */
static void stop_channel_streams(player *p, int ch) {
  for (int j = 0; j < 2; ++j)
    if (p->stop[j] && p->owner[j] == ch) {
      p->engine.pcm[j].stopped = 1;
      p->stop[j] = 0;
      p->stream_serial[j] = p->stream_epoch++;
    }
}

/* MA2 229c0 / MA3 1ac10 match both the channel and the Mwa index.
   A release also changes the allocation order of the two free slots. */
static void release_mobile_streams(player *p, int ch, u32 mask) {
  for (int j = 0; j < p->stream_count; ++j)
    if (p->stop[j] && p->owner[j] == ch && (mask & (UINT32_C(1) << p->stream_slot[j]))) {
      p->engine.pcm[j].stopped = 1;
      p->stop[j] = 0;
      p->stream_serial[j] = p->stream_epoch++;
    }
}

/* MA2 28d9e / MA3 20fee refresh every Mwa gain on master change.
   As at key-on, both level inputs are 127, with the original velocity
   and the pan source latched at allocation. */
static void mobile_stream_level(player *p, int j) {
  ma2_pcm *pcm = &p->engine.pcm[j];
  int att = ma2_attenuation(p->stream_velocity[j]) + ma2_attenuation(p->master) - 24;
  u8 pan = p->stream_pan[j];
  p->stream_attenuation[j] = (u8)limit(att, 0, 192);
  if (pan == CLIP_DUAL_MONO) {
    ma2_pcm_gain(pcm, p->stream_attenuation[j], 0);
    pcm->right = pcm->left;
  } else {
    if (pan == CLIP_CHANNEL_PAN)
      pan = p->ch[p->owner[j]].pan;
    ma2_pcm_gain(pcm, p->stream_attenuation[j], pan);
  }
  if (pcm->left > 32767)
    pcm->left = 32767;
  if (pcm->right > 32767)
    pcm->right = 32767;
}

static void mobile_stream(player *p, const event *e, unsigned note, u8 vel) {
  int ch = e->ch;
  unsigned i = note + 1;
  /* MA2 22ad4 / MA3 1ad24 compare ages for two free slots as well
     as for two busy slots. Equal timestamps retain the first slot. */
  int j = 0;
  if (p->stream_count == 2) {
    if (!!p->stop[0] != !!p->stop[1])
      j = !!p->stop[0];
    else
      j = p->stream_serial[1] < p->stream_serial[0];
  }
  ma2_pcm *pcm = &p->engine.pcm[j];
  if (ma2_pcm_start(pcm, p->clips[i].pcm, p->clips[i].n,
                    (p->clips[i].rate << 12) / p->rate, 0, 0)) {
    p->skipped++;
    return;
  }
  p->stream_serial[j] = p->stream_epoch++;
  p->owner[j] = ch;
  p->stream_velocity[j] = vel;
  p->stream_pan[j] = p->clip_pan[note];
  mobile_stream_level(p, j);
  p->stream_slot[j] = note;
  p->gates[e->order].stream_mask |= UINT32_C(1) << note;
  p->gates[e->order].kind = GATE_STREAM;
  p->stop[j] = p->clock + e->gate;
  p->triggers++;
}

/* MA2 22e10 / MA3 1b060. Only the low return byte is committed
   by program change. Channel 9 defaults to drums for the zero pair. */
static u8 mobile_bank(unsigned ch, u8 msb, u8 lsb) {
  if (!msb && !lsb)
    return ch == 9 ? 128 : 0;
  if (msb == 124 || msb == 125)
    return (u8)(lsb + (msb == 125 ? 128 : 0));
  return 0;
}

/* MMF program changes select ten custom pages per family. The drum
   page is keyed by the kit number, not by the bank LSB. */
static u8 mobile_page(unsigned ch, u8 msb, u8 lsb, u8 pc) {
  if (msb == 124)
    return lsb < 10 ? lsb + 1 : 0;
  if (msb == 125)
    return !lsb && pc < 10 ? 129 + pc : 128;
  return ch == 9 ? 128 : 0;
}

/* MA2 21c10 / MA3 19e60. Melodic pages use program numbers,
   drum pages use keys. Missing entries fall back within the same family. */
typedef const u8 *(*mobile_reader)(void *, unsigned, unsigned);
static const u8 *mobile_resolve(unsigned bank, unsigned pc, unsigned note,
                                mobile_reader read_patch, void *ctx) {
  unsigned key = bank < 128 ? pc : note;
  const u8 *v = read_patch(ctx, bank, key);
  if (!v && (bank & 127))
    v = read_patch(ctx, bank & 128, key);
  return v;
}

typedef struct {
  player *p;
  channel *s;
  int ch;
  unsigned *kind, *base;
  const int16_t *wave;
} mobile_patch_query;

static const u8 *mobile_lookup(void *ctx, unsigned bank, unsigned key) {
  mobile_patch_query *q = ctx;
  if (!(bank & 127))
    return bank ? ma2_percussion(key, q->kind, q->base) : ma2_preset(key);
  player *p = q->p;
  channel *s = q->s;
  int ch = q->ch;
  for (int k = (int)p->voices - 1; k >= 0; k--) {
    patch *t = p->bank + k;
    if (t->bank != s->bank || t->pc != s->pc || t->lsb != p->lsb[ch])
      continue;
    if (t->bank == 125 && t->note != key)
      continue;
    /* A reserved WT format leaves the factory program in effect. */
    if (t->kind && t->voice[4] == 1 && t->voice[32] < 128)
      continue;
    q->wave = t->wave;
    *q->kind = t->kind;
    if (t->bank == 125)
      *q->base = t->base;
    p->custom++;
    return t->voice;
  }
  return NULL;
}

static void release_channel_notes(player *p, int ch) {
  /* MA2 219d0 and the MA3 terminal path via 19be0 walk a single
     newest-first list across both engines.
     Gate nodes are sorted by deadline, so use the event index, not
     the gate offset or key number. 219f1..219f7 share one timestamp. */
  if ((p->rate == MA2_RATE || p->clock == p->end) && !p->mono[ch]) {
    for (;;) {
      u32 newest = 0;
      int note = 0;
      for (int key = 0; key < 128; ++key) {
        u32 fm = p->fm_head[ch][key], wt = p->wt_head[ch][key];
        u32 head = wt && (!fm || p->gates[wt - 1].index >
                                    p->gates[fm - 1].index) ? wt : fm;
        if (head && (!newest || p->gates[head - 1].index >
                                p->gates[newest - 1].index)) {
          newest = head;
          note = key;
        }
      }
      if (!newest)
        break;
      int j = p->gates[newest - 1].slot;
      if (!p->cc_stamp)
        p->cc_stamp = ++p->serial;
      mobile_note_off(p, ch, note);
      p->stamp[j] = p->cc_stamp;
    }
    /* A mono note may still be sounding after a return to poly mode. */
  }
  /* Both models send normal key-offs newest first, even under
     sustain. All Sound Off then silences slots in physical order. */
  int count = p->fm_count + p->wt_count;
  for (;;) {
    int last = -1;
    for (int j = 0; j < count; ++j)
      if ((j < p->fm_count || p->mono_refs[j]) &&
          p->slots[j].ch == ch && p->slots[j].off &&
          (last < 0 || p->stamp[j] > p->stamp[last]))
        last = j;
    if (last < 0)
      break;
    /* A batch of CC releases has one age. Equal ages are reused in
       physical slot order, independently of the key-off order. */
    if (!p->cc_stamp)
      p->cc_stamp = ++p->serial;
    if (last < p->fm_count && p->fm_head[ch][p->slots[last].note])
      fm_release_note(p, ch, p->slots[last].note);
    else
      release_mobile(p, last);
    p->stamp[last] = p->cc_stamp;
  }
  /* An older instance may still name a slot already reused by a
     different channel. Cancel its gate without cutting that channel. */
  for (int key = 0; key < 128; ++key) {
    u32 *head = &p->fm_head[ch][key];
    while (*head) {
      *head = p->gates[*head - 1].previous;
      --p->fm_active;
    }
  }
  for (int key = 0; key < 128; ++key)
    while (p->wt_head[ch][key])
      wt_release_note(p, ch, key);
}

/* MA2 terminal 0x78b0..0x78bf. 2341e and 2344b compare owner
   bytes even on unused slots (initial owner zero). */
static void finish_mobile_channel(player *p, int ch) {
  release_channel_notes(p, ch);
  for (int j = 0; j < p->fm_count; ++j)
    if (p->slots[j].ch == ch)
      parameter(p, j, 1, 255);
  for (int j = 0; j < p->wt_count; ++j)
    if (p->slots[p->fm_count + j].ch == ch)
      ma2_wt_key(p->engine.wt + j, 255);
  stop_channel_streams(p, ch);
}

/* MA2 223ae..2247f / MA3 1a5fe..1a6cf. In Mobile mode, exclusive
   percussion keys search every drum channel in channel order. The
   stored score key selects a logical note, including across FM and WT.
   Releasing it before allocation updates the free-slot order. */
static void mobile_exclusive(player *p, unsigned note) {
  int other = -1;
  switch (note) {
  case 42: case 44: case 46:
    break;
  case 71: case 73: case 78: case 80:
    other = (int)note + 1;
    break;
  case 72: case 74: case 79: case 81:
    other = (int)note - 1;
    break;
  default:
    return;
  }
  for (int ch = 0; ch < 16; ++ch) {
    const channel *s = p->ch + ch;
    if (mobile_page(ch, s->bank, p->lsb[ch], s->pc) < 128)
      continue;
    if (other >= 0)
      mobile_note_off(p, ch, other);
    else
      for (int hat = 42; hat <= 46; hat += 2)
        if (hat != (int)note)
          mobile_note_off(p, ch, hat);
  }
}
static void mobile_event(player *p, const event *e) {
  int ch = e->ch, val = e->value;
  channel *s = p->ch + ch;
  if (e->cmd != NOTE) {
    int op = 2;
    switch (e->cmd) {
    case 120:
    case 123: {
      p->last_clear[ch] = (size_t)(e - p->events) + 1;
      /* CC120 and the terminal stop share FUN_100233d0. CC123
         releases notes without forcing the owned slots silent. */
      if (e->cmd == 120)
        finish_mobile_channel(p, ch);
      else {
        release_channel_notes(p, ch);
        stop_channel_streams(p, ch);
      }
      return;
    }
    case 75:
    case 76: {
      /* CC121 keeps the wheel position. New notes use the default range,
         without re-pitching the voices already playing. */
      s->mod = p->hold[ch] = 0;
      s->expression = 127;
      if (e->cmd == 76) {
        p->rpn_hi[ch] = p->rpn_lo[ch] = 127;
        return;
      }
      p->sensitivity[ch] = 2;
      p->bend[ch] = bend_ratio(p->bend_delta[ch], 2);
      const int ops[] = {4, 2, 8};
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < p->fm_count + p->wt_count; ++j)
          if (p->slots[j].ch == ch)
            mobile_ctrl(p, j, ops[i]);
      return;
    }
    case 78: {
      unsigned a = (val >> 8) & 255, b = val & 255;
      /* MA2 186e4/186fd, MA3 10194/101ad ignore pair changes
         unless both Mwa slots were registered. Keep the previous link. */
      if (!p->clips[a].pcm || !p->clips[b].pcm)
        return;
      p->clip_pair[a - 1] = val >> 16 ? 0 : b;
      p->clip_pair[b - 1] = val >> 16 ? 0 : a;
      return;
    }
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
    case 77:
      /* RPN 0 uses the semitone byte only. Keep other RPNs visible. */
      if (p->rpn_hi[ch] || p->rpn_lo[ch])
        p->skipped++;
      return;
    case 79:
      /* MA2 18000 / MA3 fab0 suppress wheel messages for RPN 0
         with zero data entry, retaining the previous wheel position. */
      if (p->rpn_hi[ch] || p->rpn_lo[ch])
        return;
      p->bend_disabled[ch] = val == 0;
      if (val)
        p->sensitivity[ch] = val;
      return;
    case 72: /* Direct synth command, after sequence filtering. */
      if (!p->rpn_hi[ch] && !p->rpn_lo[ch])
        p->sensitivity[ch] = val;
      return;
    case 61:
      p->master = val;
      for (int j = 0; j < p->stream_count; ++j)
        if (p->stop[j])
          mobile_stream_level(p, j);
      return;
    case 62:
      p->pending_lsb[ch] = val;
      return;
    case 63: {
      if (p->bend_disabled[ch])
        return;
      p->bend_delta[ch] = (val & 16383) - 8192;
      int range = val >> 16;
      if (range && p->sensitivity[ch] == 2)
        p->sensitivity[ch] = (u8)range;
      u32 ratio = bend_ratio(p->bend_delta[ch], range ? range : p->sensitivity[ch]);
      p->bend[ch] = ratio;
      for (int j = 0; j < p->fm_count; j++)
        if (p->slots[j].ch == ch) {
          ma2_fm *f = p->engine.fm + j;
          ma2_pitch(f, f->v[11], f->v[12] + 256 * f->v[13], ratio);
          if (p->log)
            fprintf(p->log, "7 %d %u\n", j, ratio);
        }
      /* MA2 23220 also walks WT channel owners and calls 31f60. */
      for (int k = 0; k < p->wt_count; ++k) {
        slot *v = p->slots + p->fm_count + k;
        if (v->ch == ch)
          wt_bend(p->engine.wt + k, ratio);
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
    /* Unbound slots still receive channel zero controls before note-on. */
    for (int j = 0; j < p->fm_count + p->wt_count; j++)
      if (p->slots[j].ch == ch)
        mobile_ctrl(p, j, op);
    /* MA2 22ee0 -> 01c30 writes full Q15 gain on live CC10 changes.
       Fixed-pan and dual-mono streams retain their initial gains. */
    if (op == 3)
      for (int j = 0; j < p->stream_count; ++j)
        if (p->owner[j] == ch && p->stream_pan[j] == CLIP_CHANNEL_PAN)
          ma2_pcm_gain(p->engine.pcm + j, p->stream_attenuation[j], s->pan);
    return;
  }
  unsigned note = val & 127, kind = 0, base = note;
  unsigned selected = mobile_page(ch, s->bank, p->lsb[ch], s->pc);
  unsigned page = mobile_bank(ch, selected < 128 ? 124 : 125, selected & 127);
  int drum = page >= 128;
  u8 vel = velocity_map[val >> 8];
  /* Repeated notes may overlap. Keep the old voice until its gate expires. */
  if (!e->gate)
    return;
  int stream = mobile_stream_key(drum, note);
  if (!vel && stream != MOBILE_NOTE) {
    /* MA2 22a82 / MA3 1acd2 handle zero velocity as a stop. The
       sequencer has already queued the corresponding gate end. */
    if (stream >= 0 && p->stream_count && p->clips[stream + 1].pcm) {
      unsigned pair = p->clip_pair[stream];
      u32 primary = UINT32_C(1) << stream;
      u32 mask = primary;
      if (pair && p->clips[pair].pcm)
        mask |= UINT32_C(1) << (pair - 1);
      release_mobile_streams(p, ch, p->stream_count == 2 ? mask : primary);
      p->gates[e->order].kind = GATE_STREAM;
      p->gates[e->order].stream_mask = mask;
    }
    return;
  }
  if (stream != MOBILE_NOTE) {
    if (stream == MOBILE_IGNORE || (!p->clips[stream + 1].pcm && !p->clips[stream + 1].muted)) {
      p->skipped++;
      return;
    }
    if (!p->stream_count || p->clips[stream + 1].muted)
      return;
    /* MA2 18c18/18c6a and MA3 106c8/1071a enqueue both releases
       even when one PCM slot permits only the first key-on. */
    mobile_stream(p, e, stream, vel);
    unsigned pair = p->clip_pair[stream];
    if (pair && p->clips[pair].pcm) {
      if (p->stream_count == 2)
        mobile_stream(p, e, pair - 1, vel);
      else
        p->gates[e->order].stream_mask |= UINT32_C(1) << (pair - 1);
    }
    return;
  }
  mobile_patch_query q = {p, s, ch, &kind, &base, NULL};
  const u8 *v = mobile_resolve(page, s->pc, note, mobile_lookup, &q);
  const int16_t *wave = q.wave;
  if (!v) {
    /* MA2 21e49..21e62 / MA3 1a099..1a0b2. Lookup precedes the
       zero-velocity stop. The sequencer has already scheduled the
       key-off, even when no voice was started for this drum key. */
    p->gates[e->order].kind = GATE_MISSING_PATCH;
    if (vel)
      p->skipped++;
    return;
  }
  if (!vel) {
    p->gates[e->order].kind = GATE_ZERO_VELOCITY;
    mobile_note_off(p, ch, note);
    return;
  }
  /* The note-on advances the clock before percussion exclusions and
     before stealing. MA2 21e83, 224b2, 2250a..22513 / MA3 1a0d3,
     1a702, 1a75a..1a763 reuse the resulting sequence value. If the
     key-off freed another slot, both slots have the same age. */
  ++p->serial;
  /* MA2 21fee..21ff9 / MA3 1a23e..1a249 clear mono on a drum
     voice. Consecutive hits must each load and trigger a new voice. */
  if (drum) {
    p->mono[ch] = 0;
    mobile_exclusive(p, note);
  }
  int j = -1;
  if (p->mono[ch]) {
    /* MA2 22006, 2223b / MA3 1a256, 1a48b use the existing
       channel node. Its slot determines the engine for a slide. */
    for (int k = 0; k < p->fm_count + p->wt_count; ++k)
      if (p->slots[k].off && p->slots[k].ch == ch && p->mono_refs[k] &&
          (j < 0 || p->stamp[k] > p->stamp[j]))
        j = k;
    if (j >= 0)
      kind = j >= p->fm_count;
  }
  int connected = j >= 0;
  if (!connected)
    j = pick_slot(p, kind);
  if (kind && !connected) {
    unsigned id = v[32];
    if (id < 128) {
      size_t length = v[28] + 256u * v[29];
      if (!wave || ma2_wt_voice(&p->engine, j - p->fm_count, v, 40, wave, length + 1)) {
        p->skipped++;
        return;
      }
    } else {
      if (id > 134) {
        p->skipped++;
        return;
      }
      /* Each factory drum starts on a 16-byte boundary. Interpolation
         reads zero padding or, for aligned ends, the next drum's head. */
      if (!p->lengths[0]) {
        for (int k = 6; k >= 0; k--) {
          size_t count = ma2_drum(128 + k, p->drums[k], 5999);
          if (!count) {
            p->skipped++;
            return;
          }
          p->lengths[k] = count + 1;
          if (k < 6 && count % 8 == 0)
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
  u32 until = p->end;
  pending_gate *g = p->gates + e->order;
  if (p->mono[ch]) {
    /* MA2 222fe..22382 / MA3 1a54e..1a5d2. A connected WT note
       updates level, pan, bend and pitch on the existing sample cursor.
       Only a new onset reserves a slot and loads the voice. */
    if (!connected) {
      p->mono_id[j] = e->order + 1;
      p->mono_refs[j] = 0;
      if (kind)
        ++p->wt_active;
      else
        ++p->fm_active;
    }
    if (kind)
      p->wt_base[j - p->fm_count] = base & 127;
    ++p->mono_refs[j];
    g->kind = GATE_MONO;
    g->slot = (u8)j;
    g->mono_id = p->mono_id[j];
  } else {
    u32 *head = kind ? &p->wt_head[ch][note] : &p->fm_head[ch][note];
    g->kind = kind ? GATE_WT : GATE_FM;
    g->slot = (u8)j;
    g->previous = *head;
    *head = e->order + 1;
    if (kind) {
      p->wt_base[j - p->fm_count] = base & 127;
      ++p->wt_active;
    } else
      ++p->fm_active;
  }
  p->slots[j] = (slot){1, ch, (int)note, until};
  if (!kind) p->fm_base[j] = base & 127;
  p->vel[j] = vel;
  p->stamp[j] = p->serial;
  p->gate_order[j] = p->serial;
  p->notes++;
  mobile_ctrl(p, j, 2);
  if (p->mono[ch])
    mobile_ctrl(p, j, 3);
  if (!connected) {
    mobile_ctrl(p, j, 8);
    mobile_ctrl(p, j, 4);
  } else
    p->legato++;
  if (!p->mono[ch])
    mobile_ctrl(p, j, 3);
  if (kind) {
    int k = j - p->fm_count;
    p->wt_note_pitch[k] = !drum
        ? mobile_wt_pitch(s->pc, note) : 65536;
    ma2_wt_pitch(p->engine.wt + k, p->wt_note_pitch[k], p->bend[ch]);
    if (!connected)
      ma2_wt_key(p->engine.wt + k, 1);
  } else {
    /* A custom melodic patch still uses its program's pitch mapping. */
    u32 freq = drum ? ma2_note(base)
                                            : mobile_program_pitch(s->pc, base);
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
  channel *s = p->ch + e->ch;
  int val = e->value & 127;
  if (e->cmd == NOTE || e->cmd == EXTEND) {
    if (e->ch >= 16) {
      /* MA2 173f0 / MA3 0eea0 discard an unavailable clip before
         changing the deadline of a sample already in progress. */
      unsigned id = (unsigned)e->value;
      if (id >= 63 || !p->clips[id].pcm) {
        p->skipped++;
        return;
      }
      if (p->stop[0] > p->clock) {
        p->stop[0] = p->clock + e->gate;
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
    const u8 *tone = NULL;
    if (j == 9 && !(p->hps_programs & (1u << 9)) && e->cmd == NOTE) {
      /* MA2 21e49..21e90 / MA3 1a099..1a0e0 test the drum type
         before legato. HPS has no WT path or melodic fallback here. */
      unsigned kind = 0, base = 0;
      tone = ma2_percussion(note, &kind, &base);
      if (!tone || kind) {
        /* The sequencer still replaces the previous release time.
           An already sounding FM drum continues until that release. */
        if (!v->off)
          p->hps_drum_silent = 1;
        v->off = off;
        p->skipped++;
        return;
      }
      freq = ma2_note(base);
    }
    if (j == 9 && p->hps_drum_silent) {
      v->off = 0;
      p->hps_drum_silent = 0;
    }
    if (v->off) {
      parameter(p, j, 2, hps_level(p, s));
      set_pitch(p, j, freq);
      v->off = off;
      v->note = note;
      p->legato++;
      return;
    }
    if (!tone)
      tone = voice(p, j);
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
  if (e->cmd == 51) {
    int a = e->value;
    if (a >= 128)
      return;
    s->mod = (u8)(!a ? 0 : a <= 16 ? 1 : a <= 48 ? 2 : a <= 80 ? 3 : 4);
  } else
    switch (e->cmd) {
    case 48:
      /* 16b3a / 16b6b: bank select only affects a subsequent program
         change. The lookup key includes all eight program bits. */
      if (e->ch < 16)
        hps_program(p, e->ch, (u8)e->value);
      return;
    case 49:
      if (e->ch < 16)
        p->pending_msb[e->ch] = (u8)e->value;
      else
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
    else if (e->cmd == 51)
      parameter(p, j, 4, s->mod);
    else
      parameter(p, j, 2, v->used ? hps_level(p, s) : 192);
  }
}

typedef int (*wave_sink)(void *ctx, const u8 *bytes, size_t n);

static int file_sink(void *ctx, const u8 *bytes, size_t n) {
  return fwrite(bytes, 1, n, (FILE *)ctx) == n;
}

static void le(u8 *b, u32 v, int bytes) {
  for (int i = 0; i < bytes; i++)
    b[i] = (u8)(v >> (8 * i));
}

static int render(player *p, wave_sink sink, void *ctx) {
  p->master = 45;
  memset(p->clip_pan, CLIP_CHANNEL_PAN, sizeof p->clip_pan);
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
  /* The MA2 mobile queue starts with CC120 on all 16 channels,
     including the initial WT owners, before any score controls. */
  if (p->mobile && p->rate == MA2_RATE) {
    for (int ch = 0; ch < 16; ++ch)
      finish_mobile_channel(p, ch);
  } else {
    for (int j = 0; j < p->fm_count; j++)
      parameter(p, j, 1, 255);
  }
  u8 header[44] = {0};
  memcpy(header, "RIFF", 4);
  le(header + 4, 36 + last * 4, 4);
  memcpy(header + 8, "WAVEfmt ", 8);
  le(header + 16, 16, 4);
  le(header + 20, 1, 2);
  le(header + 22, 2, 2);
  le(header + 24, p->rate, 4);
  le(header + 28, p->rate * 4, 4);
  le(header + 32, 4, 2);
  le(header + 34, 16, 2);
  memcpy(header + 36, "data", 4);
  le(header + 40, last * 4, 4);
  if (!sink(ctx, header, sizeof header))
    return 0;
  while (p->clock < p->end) {
    for (int j = 0; j < 2; j++)
      if (!p->mobile && p->stop[j] && p->stop[j] <= p->clock) {
        p->engine.pcm[j].stopped = 1;
        p->stop[j] = 0;
      }
    if (p->mobile) {
      /* Process logical deadlines in score order. Clearing a channel
         cancels its previous gates, but stealing a slot does not. */
      while (cut < p->gate_count && p->gates[cut].time <= p->clock) {
        const pending_gate *g = &p->gates[cut++];
        const event *e = p->events + g->index;
        if (g->index < p->last_clear[e->ch])
          continue;
        int note = e->value & 127;
        switch (g->kind) {
        case GATE_FM:
        case GATE_WT:
          mobile_note_off(p, e->ch, note);
          break;
        case GATE_MONO: {
          /* MA2 21d28..21d95 / MA3 19f78..19fe5. Each gate
             consumes one reference. An old gate cannot release a
             new note which has since acquired the same slot. */
          int j = g->slot;
          if (p->mono_id[j] == g->mono_id && p->mono_refs[j]) {
            if (p->mono_refs[j] > 1)
              --p->mono_refs[j];
            else
              release_mobile(p, j);
          }
          break;
        }
        case GATE_MISSING_PATCH:
        case GATE_ZERO_VELOCITY:
          mobile_note_off(p, e->ch, note);
          break;
        case GATE_STREAM:
          release_mobile_streams(p, e->ch, g->stream_mask);
          break;
        }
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
    } else {
      while (cut < p->gate_count && p->gates[cut].time <= p->clock) {
        const pending_gate *g = p->gates + cut;
        if (k < p->count && p->events[k].frame == p->clock &&
            is_release(&p->events[k]) && p->events[k].order < g->index) {
          perform(p, p->events + k++);
          continue;
        }
        parameter(p, g->slot, 1, 0);
        p->slots[g->slot].off = 0;
        ++cut;
      }
    }
    p->cc_stamp = 0;
    while (k < p->count && p->events[k].frame == p->clock)
      perform(p, p->events + k++);
    u32 next = k < p->count ? p->events[k].frame : p->end;
    if (p->mobile)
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
      u8 pcm[512 * 4];
      for (u32 i = 0; i < n; i++) {
        int a[2] = {l[i], r[i]};
        for (int j = 0; j < 2; j++) {
          u32 mag = a[j] < 0 ? 0u - (u32)a[j] : (u32)a[j];
          if (mag > p->peak)
            p->peak = mag;
          if (mag > 32767)
            p->clipped++;
          le(pcm + 4 * i + 2 * j, (uint16_t)ma2_output(a[j], 0x50c3), 2);
        }
      }
      if (!sink(ctx, pcm, n * 4))
        return 0;
      left -= n;
    }
    p->clock = next;
  }
  /* MA2 233d0 / MA3 1b620 release logical notes before silencing the
     physical slots of each channel, after writing the last audio frame. */
  if (p->mobile) {
    for (int ch = 0; ch < 16; ++ch)
      finish_mobile_channel(p, ch);
  } else {
    for (int j = 0; j < p->fm_count; j++)
      parameter(p, j, 1, 255);
  }
  if (sink == file_sink) {
    printf("fm_slots=%d wt_slots=%d ", p->fm_count, p->wt_count);
    printf("pcm=%u extended=%u ", p->triggers, p->extended);
    printf("tracks=%u patches=%u notes=%u custom=%u frames=%u peak=%u clipped=%u "
           "skipped=%u legato=%u\n",
           p->tracks, p->voices, p->notes, p->custom, last, p->peak, p->clipped,
           p->skipped, p->legato);
  }
  return !p->log || !ferror(p->log);
}
int MA_ENTRY(int argc, ma_path_char **argv) {
  int ma3 = argc > 1 && !ma_option_cmp(argv[1], "--ma3");
  if (ma3) {
    argc--;
    argv++;
  }
  if (argc < 3 || argc > 5) {
    fprintf(stderr, "usage: ma2render [--ma3] INPUT.mmf OUTPUT.wav [EVENTS.txt "
                    "[STATES.bin]]\n");
    return 2;
  }
  FILE *src = ma_input(argv[1]);
  if (!src) {
    ma_path_error(argv[1]);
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

  FILE *dst = ma_cli_output(argv[2], 1);
  if (!dst)
    ma_path_error(argv[2]);
  if (argc >= 4 && dst) {
    p->log = ma_cli_output(argv[3], 0);
    if (!p->log)
      ma_path_error(argv[3]);
  }
  if (argc == 5 && p->log) {
    p->states = ma_cli_output(argv[4], 1);
    if (!p->states)
      ma_path_error(argv[4]);
  }
  /* If a later exclusive open fails, discard only the empty files
     created by this invocation. A retry must not hit a stale WAV. */
  if (!dst || (argc >= 4 && !p->log) || (argc == 5 && !p->states)) {
    if (p->log) {
      fclose(p->log);
      ma_path_remove(argv[3]);
      p->log = NULL;
    }
    if (dst) {
      fclose(dst);
      ma_path_remove(argv[2]);
    }
    dispose(p);
    return 1;
  }
  ok = render(p, file_sink, dst) &&
       /* MA2 can accept a timed score with no playable sample. The
          resulting silence is valid output. Preserve MA3 CLI policy. */
       (p->notes || p->triggers || p->extended || (!ma3 && p->end)) &&
       !ferror(dst);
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
/* Emit exactly the CLI WAV bytes to an archive digest sink. Preserve silent
   output for diagnosis even when the MA3 CLI reports no triggers.
   Return 1 for a rendered stream, 0 for parse rejection, -1 on sink errors. */
int smaf_render_check(const u8 *data, size_t size, int model, wave_sink sink,
                      void *ctx, u32 info[8]) {
  if (!data || !sink || !info || (model != 2 && model != 3) ||
      size < 10 || size > 16777216)
    return 0;
  player *p = calloc(1, sizeof *p);
  if (!p)
    return -1;
  p->rate = model == 3 ? MA3_RATE : MA2_RATE;
  p->start = UINT32_MAX;
  int status = 0;
  if (parse(p, data, size)) {
    status = render(p, sink, ctx) ? 1 : -1;
    info[0] = frames(p, p->end);
    info[1] = p->peak;
    info[2] = p->skipped;
    info[3] = p->notes;
    info[4] = p->triggers;
    info[5] = p->extended;
    info[6] = p->clipped;
    info[7] = (u32)p->count;
  }
  dispose(p);
  return status;
}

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
