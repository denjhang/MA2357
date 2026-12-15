/* YMU757B MA-1C, 4mu757b30, musical score and timbre registers pp. 9-17. */
#include "ma1.h"
#include <math.h>
#include <string.h>

unsigned ma1_multiple_x2(unsigned ml) {
  return ml > 7 ? 0 : ml ? 2 * ml : 1;
}

static ma1_operator decode_operator(const uint16_t *p) {
  const uint16_t a = p[0], b = p[1];
  return (ma1_operator){
      .ml = a >> 13, .vib = a >> 12 & 1, .egt = a >> 11 & 1,
      .sus = a >> 10 & 1, .rr = a >> 6 & 15, .dr = a >> 2 & 15,
      .ar = ((a & 3) << 2) | (b >> 14), .sl = b >> 10 & 15,
      .tl = b >> 4 & 63, .wav = b >> 3 & 1, .fl = b & 7};
}

int ma1_write_timbre(ma1_bank *bank, unsigned index, uint16_t value) {
  if (!bank || index < 0x10 || index > 0x30)
    return 0;
  if (index == 0x30) {
    if (value & 0x8888)
      return 0;
    for (unsigned i = 0; i < 4; ++i)
      bank->part[i] = value >> (4 * i) & 7;
  } else {
    bank->words[(index - 0x10) / 4][index & 3] = value;
  }
  return 1;
}

static int valid_word(uint16_t word) {
  unsigned pitch = word >> 10 & 15;
  return (word >> 14) ? (pitch & 3) != 0 : pitch == 12;
}

int ma1_execute(ma1_bank *bank, uint16_t word, ma1_event *event) {
  static const uint8_t intervals[] = {0,2,3,4,6,8,9,12,18,24,48,0,16,24,36,48};
  static const uint8_t gates[] = {1,2,3,5,7,8,11,17,15,23,29,32,35,41,47,0};
  if (!bank || !event || !valid_word(word))
    return 0;
  unsigned block = word >> 14, pitch = word >> 10 & 15;
  unsigned part = word >> 8 & 3, ti = word >> 3 & 15, tk = word & 7;
  ma1_event e = {.part = part, .interval = intervals[ti]};
  if (!block) {
    e.rest = 1;
    if (ti == 0 || ti == 11)
      e.interval = ti == 0 ? 3 : 1;
    if (word & 128)
      bank->part[part] = tk;
  } else {
    e.midi = 36 + 12 * block + pitch - pitch / 4;
    e.vibrato = word >> 7 & 1;
    e.gate = gates[tk + (ti >= 11 ? 8 : 0)];
    e.tie = !e.gate;
  }
  e.timbre = bank->part[part];
  if (e.timbre >= 8)
    return 0;
  const uint16_t *voice = bank->words[e.timbre];
  e.modulator = decode_operator(voice);
  e.carrier = decode_operator(voice + 2);
  *event = e;
  return 1;
}

int ma1_write(ma1_sequencer *s, unsigned index, uint16_t value) {
  if (!s)
    return 0;
  if (index == 0x32) {
    if (value & ~3u)
      return 0;
    if (value & 2) {
      ma1_bank saved = s->bank;
      *s = (ma1_sequencer){0};
      for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j)
          s->bank.words[i][j] = saved.words[i][j];
    }
    s->control = value;
    return 1;
  }
  if (s->control & 2)
    return 0;
  if (index == 0) {
    if (s->count == 32 || !valid_word(value))
      return 0;
    s->fifo[(s->head + s->count) & 31] = value;
    ++s->count;
    return 1;
  }
  if (index >= 0x10 && index <= 0x30)
    return ma1_write_timbre(&s->bank, index, value);
  switch (index) {
  case 0x31:
    if (value > 255)
      return 0;
    s->tempo = (uint8_t)value;
    return 1;
  case 0x33:
    if (value > 7)
      return 0;
    s->clock = (uint8_t)value;
    return 1;
  case 0x34:
    if (value > 63)
      return 0;
    s->irq = (uint8_t)value;
    return 1;
  case 0x35: case 0x36: case 0x37:
    if (value > 31)
      return 0;
    s->volume[index - 0x35] = (uint8_t)value;
    return 1;
  default:
    return 0;
  }
}

int ma1_refill_requested(const ma1_sequencer *s) {
  /* Model the low-water level, including the special empty threshold. */
  return s && (s->irq & 32) && s->count <= (s->irq & 31);
}

unsigned ma1_tick_numerator(const ma1_sequencer *s) {
  return s ? 5u * (1u + s->tempo) : 0;
}

int ma1_tick(ma1_sequencer *s, ma1_tick_events *out) {
  if (!s || !out)
    return 0;
  out->count = out->key_off = 0;
  if (s->control != 1)
    return 0;
  for (unsigned part = 0; part < 4; ++part) {
    if (s->gates[part] && !--s->gates[part]) {
      out->key_off |= 1u << part;
      s->held &= ~(1u << part);
    }
  }
  if (s->wait)
    --s->wait;
  while (!s->wait && s->count) {
    ma1_event *e = out->events + out->count;
    if (!ma1_execute(&s->bank, s->fifo[s->head], e))
      return 0;
    s->head = (s->head + 1) & 31;
    --s->count;
    ++out->count;
    s->wait = e->interval;
    if (!e->rest) {
      s->held |= 1u << e->part;
      s->gates[e->part] = e->gate;
    }
  }
  return 1;
}

/* YMU757B pp. 14-15. Times in microseconds for a 48 dB excursion.
   Linear dB ramps are a model assumption; endpoints are specified. */
enum { SILENT, ATTACK, DECAY, HOLD, TAIL, RELEASE };
static const unsigned attacks[16] = {
    0, 0, 19040840, 9520420, 4760210, 2380100, 1190050, 595030,
    297510, 148760, 74380, 37190, 18590, 9300, 4650, 0};
static const unsigned falls[16] = {
    0, 0, 36617000, 18308500, 9154250, 4577120, 2288560, 1144250,
    572140, 286070, 143040, 71520, 35760, 17880, 8940, 2230};

static void envelope(ma1_osc *o, const ma1_operator *p, double us) {
  while (o->stage != SILENT && o->stage != HOLD) {
    double target = 48;
    unsigned duration = falls[p->rr];
    unsigned next = SILENT;
    if (o->stage == ATTACK) {
      if (p->ar < 2)
        return;
      target = 0;
      duration = attacks[p->ar];
      next = DECAY;
    } else if (o->stage == DECAY) {
      target = 3 * p->sl;
      duration = falls[p->dr];
      next = p->egt ? HOLD : TAIL;
    } else if (o->stage == RELEASE) {
      duration = p->sus ? falls[6] : p->egt ? falls[p->rr] : 286000;
    }
    if (!duration && o->stage != ATTACK && target != o->attenuation)
      return;
    double delta = target - o->attenuation;
    double needed = fabs(delta) * duration / 48;
    if (needed > us) {
      o->attenuation += (delta < 0 ? -48 : 48) * us / duration;
      return;
    }
    o->attenuation = target;
    o->stage = next;
    us -= needed;
  }
}

int ma1_fm_write(ma1_fm *fm, unsigned index, uint16_t value) {
  if (!fm || !ma1_write(&fm->seq, index, value))
    return 0;
  if (index == 0x32 && (value & 2))
    *fm = (ma1_fm){.seq = fm->seq};
  return 1;
}

static void start_note(ma1_fm *fm, ma1_event e) {
  ma1_voice *v = &fm->voices[e.part];
  *v = (ma1_voice){.note = e, .hz = 440 * exp2((e.midi - 69) / 12.0)};
  for (unsigned k = 0; k < 2; ++k)
    v->op[k] = (ma1_osc){.attenuation = 48, .stage = ATTACK};
}

static void dispatch(ma1_fm *fm) {
  ma1_tick_events t;
  if (!ma1_tick(&fm->seq, &t))
    return;
  for (unsigned j = 0; j < 4; ++j)
    if (t.key_off & (1u << j))
      for (unsigned k = 0; k < 2; ++k)
        if (fm->voices[j].op[k].stage)
          fm->voices[j].op[k].stage = RELEASE;
  for (unsigned i = 0; i < t.count; ++i) {
    ma1_event e = t.events[i];
    if (e.rest)
      continue;
    start_note(fm, e);
  }
}

#define MA1_PI 3.14159265358979323846
static double osc(ma1_osc *o, const ma1_operator *p, double step,
                  double vib, double pm, unsigned rate) {
  if (!o->stage)
    return 0;
  envelope(o, p, 0);
  double y = sin(2 * MA1_PI * o->phase + pm);
  if ((p->wav && y < 0) || o->attenuation >= 48)
    y = 0;
  y *= pow(10, -(o->attenuation + 0.75 * p->tl) / 20);
  o->phase += step * ma1_multiple_x2(p->ml) * 0.5 * (p->vib ? vib : 1);
  o->phase -= floor(o->phase);
  envelope(o, p, 1000000.0 / rate);
  return y;
}

static double feedback_index(unsigned fl) {
  return fl ? MA1_PI * (1u << fl) / 32 : 0;
}

static int16_t sample_fm(ma1_fm *fm, unsigned rate, const uint8_t *levels,
                         int legacy_mmf) {
  double sum = 0;
  double vibrato = exp2(13.47 / 1200 * sin(2 * MA1_PI * fm->lfo));
  fm->lfo += 6.4 / rate;
  fm->lfo -= floor(fm->lfo);
  for (unsigned j = 0; j < 4; ++j) {
    ma1_voice *v = &fm->voices[j];
    if (!v->op[1].stage)
      continue;
    double vib = v->note.vibrato ? vibrato : 1;
    double step = v->hz / rate;
    /* SSC-MA1's 13-byte records put FL on operator 0, as does the
       legacy HPS unpacker. Raw YMU757B writes follow the carrier-side
       FL assignment in 4mu757b30 p.15. The delay and index remain
       nominal pending independent hardware recordings. */
    double fm_index = 2 * MA1_PI;
    double feedback = v->feedback * feedback_index(
        legacy_mmf ? v->note.modulator.fl : v->note.carrier.fl);
    double m = osc(v->op, &v->note.modulator, step, vib,
                   legacy_mmf ? feedback : 0, rate);
    double c = osc(v->op + 1, &v->note.carrier, step, vib,
                   fm_index * m + (legacy_mmf ? 0 : feedback), rate);
    v->feedback = legacy_mmf ? m : c;
    sum += c * (levels ? levels[j] / 127.0 : 1);
  }
  return (int16_t)lround(sum * 8191);
}

int ma1_render(ma1_fm *fm, unsigned rate, int16_t *mono, unsigned frames) {
  if (!fm || !mono || !rate)
    return 0;
  for (unsigned i = 0; i < frames; ++i) {
    mono[i] = 0;
    if (fm->seq.control != 1)
      continue;
    if (!fm->started) {
      fm->countdown = 8738;
      fm->started = 1;
    }
    /* Dispatch at the first sample on or after the tick boundary. */
    while (fm->countdown < 8739) {
      dispatch(fm);
      fm->countdown += (uint64_t)rate * ma1_tick_numerator(&fm->seq);
    }
    fm->countdown -= 8739;
    mono[i] = sample_fm(fm, rate, NULL, 0);
  }
  return 1;
}

/* Legacy HPS uses absolute millisecond scheduling, independent of the
   YMU757B hardware FIFO interval table. */
typedef struct {
  const uint8_t *p;
  size_t n;
} ma1_bytes;

static int get_chunk(ma1_bytes *src, const uint8_t **tag, ma1_bytes *out) {
  if (src->n < 8)
    return 0;
  const uint8_t *p = src->p;
  size_t n = ((size_t)p[4] << 24) | ((size_t)p[5] << 16) |
             ((size_t)p[6] << 8) | p[7];
  if (n > src->n - 8)
    return 0;
  *tag = p;
  *out = (ma1_bytes){p + 8, n};
  src->p += 8 + n;
  src->n -= 8 + n;
  return 1;
}

static int read_delta(ma1_bytes *s) {
  if (!s->n)
    return -1;
  unsigned a = *s->p++;
  --s->n;
  if (a < 128)
    return (int)a;
  if (!s->n || *s->p > 127)
    return -1;
  --s->n;
  return (int)((a - 127) * 128 + *s->p++);
}

typedef struct {
  ma1_fm fm;
  uint8_t levels[4];
  uint64_t now, off[4];
  unsigned rate;
  ma1_sink sink;
  void *ctx;
} ma1_stream;

static int advance_stream(ma1_stream *st, unsigned ms) {
  uint64_t end = ((uint64_t)ms * st->rate + 500) / 1000;
  if (!st->sink)
    return 1;
  while (st->now < end) {
    int16_t pcm[512];
    unsigned n = end - st->now > 512 ? 512 : (unsigned)(end - st->now);
    for (unsigned i = 0; i < n; ++i, ++st->now) {
      for (unsigned j = 0; j < 4; ++j)
        if (st->off[j] && st->off[j] <= st->now) {
          st->off[j] = 0;
          for (unsigned k = 0; k < 2; ++k) {
            ma1_osc *o = &st->fm.voices[j].op[k];
            if (o->stage)
              o->stage = RELEASE;
          }
        }
      pcm[i] = sample_fm(&st->fm, st->rate, st->levels, 1);
    }
    if (!st->sink(st->ctx, pcm, n))
      return 0;
  }
  return 1;
}

int ma1_mmf(const uint8_t *data, size_t size, unsigned rate,
            ma1_sink sink, void *ctx, unsigned *notes) {
  ma1_bytes file = {data, size}, root, tr = {0}, setup = {0}, seq = {0}, item;
  const uint8_t *tag;
  if (!data || rate < 8000 || rate > 192000 ||
      !get_chunk(&file, &tag, &root) || file.n || memcmp(tag, "MMMD", 4) ||
      root.n < 2)
    return 0;
  root.n -= 2; /* CRC is outside the chunk list. */
  while (root.n) {
    if (!get_chunk(&root, &tag, &item))
      return 0;
    if (!memcmp(tag, "MTR", 3) && !tr.p && !tag[3])
      tr = item;
    else if (memcmp(tag, "CNTI", 4) && memcmp(tag, "OPDA", 4))
      return 0;
  }
  if (tr.n < 6 || tr.p[0] || tr.p[1] || tr.p[2] > 3 || tr.p[3] > 3)
    return 0;
  static const unsigned units[] = {1, 2, 4, 5};
  unsigned tick = units[tr.p[2]], gate = units[tr.p[3]];
  tr.p += 6;
  tr.n -= 6;
  size_t marker = SIZE_MAX;
  while (tr.n) {
    if (!get_chunk(&tr, &tag, &item))
      return 0;
    if (!memcmp(tag, "Mtsu", 4) && !setup.p)
      setup = item;
    else if (!memcmp(tag, "Mtsq", 4) && !seq.p)
      seq = item;
    else if (!memcmp(tag, "MspI", 4) && item.n >= 7 &&
             !memcmp(item.p, "st:", 3))
      marker = ((size_t)item.p[3] << 24) | ((size_t)item.p[4] << 16) |
               ((size_t)item.p[5] << 8) | item.p[6];
    else
      return 0;
  }
  const uint8_t *tones[8];
  unsigned count = 0;
  while (setup.n) {
    if (setup.n < 3 || setup.p[0] != 255 || setup.p[1] != 240)
      return 0;
    unsigned n = setup.p[2];
    const uint8_t *v = setup.p + 3;
    if (n > setup.n - 3 || n < 5 || v[0] != 67 || v[1] != 2 || v[n-1] != 247)
      return 0;
    if (n == 19 && count < 8)
      tones[count++] = v;
    else if (n != 5 || v[2] != 128)
      return 0;
    setup.p += 3 + n;
    setup.n -= 3 + n;
  }
  ma1_stream st = {.levels = {127,127,127,127}, .rate = rate,
                   .sink = sink, .ctx = ctx};
  uint8_t pc[4] = {0}, bank[4] = {0}, vib[4] = {0};
  int octave[4] = {0};
  unsigned ms = 0, end = 0, total = 0;
  size_t bytes = seq.n;
  int started = 0;
  while (seq.n) {
    if (bytes - seq.n == marker)
      started = 1;
    int delay = read_delta(&seq);
    if (delay < 0 || !seq.n)
      return 0;
    ms += delay * tick;
    if (ms > 3600000 || (started && !advance_stream(&st, ms)))
      return 0;
    if (!started)
      st.now = ((uint64_t)ms * rate + 500) / 1000;
    unsigned a = *seq.p++;
    --seq.n;
    if (a == 255) {
      if (!seq.n)
        return 0;
      unsigned type = *seq.p++;
      --seq.n;
      if (!type)
        continue;
      if (type != 240 || seq.n < 7 || memcmp(seq.p, "\006\103\001\200\061", 5)
          || seq.p[6] != 247)
        return 0;
      seq.p += 7;
      seq.n -= 7;
    } else if (!a) {
      if (!seq.n)
        return 0;
      unsigned b = *seq.p++, j = b >> 6, cmd = b & 63;
      --seq.n;
      if (!b && seq.n == 1 && !seq.p[0])
        break;
      if (cmd >= 33 && cmd <= 46) {
        vib[j] = cmd != 33;
        continue;
      }
      if (cmd < 48 || !seq.n)
        return 0;
      unsigned x = *seq.p++;
      --seq.n;
      if (cmd == 48)
        pc[j] = x;
      else if (cmd == 49)
        bank[j] = x;
      else if (cmd == 50 && (x <= 4 || (x >= 129 && x <= 132)))
        octave[j] = x <= 4 ? (int)x : 128 - (int)x;
      else if (cmd == 51 && x < 128)
        vib[j] = x != 0;
      else if (cmd == 55 && x < 128)
        st.levels[j] = x;
      else
        return 0;
    } else {
      int len = read_delta(&seq);
      if (len < 0)
        return 0;
      if (!len)
        continue;
      unsigned j = a >> 6;
      const uint8_t *v = NULL;
      for (unsigned k = 0; k < count; ++k)
        if (tones[k][3] == bank[j] && tones[k][4] == pc[j])
          v = tones[k];
      if (!v)
        return 0;
      uint16_t words[4];
      for (unsigned k = 0; k < 4; ++k)
        words[k] = (uint16_t)(v[6 + k*2] * 256 + v[7 + k*2]);
      int pitch = 36 + 12 * ((int)((a >> 4) & 3) + octave[j]) + (int)(a & 15);
      if (pitch < 0 || pitch > 127)
        return 0;
      ma1_event e = {.part = j, .midi = pitch, .vibrato = vib[j],
                     .modulator = decode_operator(words),
                     .carrier = decode_operator(words + 2)};
      started = 1;
      start_note(&st.fm, e);
      unsigned stop = ms + len * gate;
      st.off[j] = ((uint64_t)stop * rate + 500) / 1000;
      if (stop > end)
        end = stop;
      ++total;
    }
  }
  if (notes)
    *notes = total;
  return total && advance_stream(&st, end);
}
