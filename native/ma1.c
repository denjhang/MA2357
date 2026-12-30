/* YMU757B MA-1C, 4mu757b30, musical score and timbre registers pp. 9-17. */
#include "ma1.h"
#include <math.h>
#include <fenv.h>
#include <string.h>

/* Feedback reuses the previous modulator sample. Contracting a multiply
   and add or retaining an x87 extended intermediate can change subsequent
   samples substantially. Keep the rounding of the default C11 build. */
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize ("fp-contract=off")
#if defined(__x86_64__)
#pragma GCC target ("fpmath=sse")
#endif
#elif defined(_MSC_VER)
#pragma fp_contract(off)
#endif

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
    if (s->digital_off || s->count == 32 || !valid_word(value))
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
    if (value > 7 || (value && s->clock_set))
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
  case 0x38:
    if (value > 31)
      return 0;
    s->digital_off = value & 1;
    s->analog_on = (uint8_t)(~value & 0x1e);
    if (s->digital_off)
      s->head = s->count = 0;
    return 1;
  case 0x39:
    if (value && (s->clock || value < 48 || value > 498))
      return 0;
    s->clock_set = value;
    return 1;
  default:
    return 0;
  }
}

int ma1_refill_requested(const ma1_sequencer *s) {
  /* Model the low-water level, including the special empty threshold. */
  return s && !s->digital_off && (s->irq & 32) && s->count <= (s->irq & 31);
}

double ma1_clock_hz(const ma1_sequencer *s) {
  static const unsigned hz[8] = {2688000, 19200000, 19680000, 19800000,
                                 8400000, 14400000, 27821000, 12600000};
  if (!s || s->clock > 7)
    return 0;
  return s->clock_set ? s->clock_set * 447443.0 / 8 : hz[s->clock];
}

unsigned ma1_tick_numerator(const ma1_sequencer *s) {
  return s ? 5u * (1u + s->tempo) : 0;
}

int ma1_tick(ma1_sequencer *s, ma1_tick_events *out) {
  if (!s || !out)
    return 0;
  out->count = out->key_off = 0;
  if (s->control != 1 || s->digital_off)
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
enum { SILENT, ATTACK, DECAY, HOLD, TAIL, RELEASE, DAMP, DAMP_STOP };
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
    } else if (o->stage == DAMP || o->stage == DAMP_STOP) {
      /* YMU757B p.12: forced release before re-attack. Use the
         8.94 ms / 48 dB slope from the rate table (RR=14). */
      duration = falls[14];
      next = o->stage == DAMP ? ATTACK : SILENT;
    } else if (o->stage == RELEASE) {
      duration = p->sus ? falls[6] : p->egt ? falls[p->rr] : 286000;
    }
    if (!duration && o->stage != ATTACK && target != o->attenuation)
      return;
    double delta = target - o->attenuation;
    double needed = fabs(delta) * duration / 48;
    /* Track accumulated dB rounding separately. Correct only a missed
       endpoint, not the gains feeding back into the oscillator.
       1e-7 us absorbs the final arithmetic roundoff at an exact edge. */
    if (us > 0 && needed > us) {
      double residual = fabs(delta + o->rounding) * duration / 48;
      if (residual <= us + 1e-7)
        needed = us;
    }
    if (needed > us) {
      double change = (delta < 0 ? -48 : 48) * us / duration;
      double db = o->attenuation + change;
      double lost = (db - o->attenuation) - change;
      o->rounding += lost;
      o->attenuation = db;
      return;
    }
    o->rounding = 0;
    o->attenuation = target;
    if (next == ATTACK)
      o->phase = 0;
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

static double note_hz(unsigned midi) {
  return 440 * exp2(((int)midi - 69) / 12.0);
}

static void start_note(ma1_fm *fm, ma1_event e) {
  ma1_voice *v = &fm->voices[e.part];
  *v = (ma1_voice){.note = e, .hz = note_hz(e.midi)};
  for (unsigned k = 0; k < 2; ++k)
    v->op[k] = (ma1_osc){.attenuation = 48, .stage = ATTACK};
}

static void rekey_note(ma1_fm *fm, ma1_event e, unsigned feedback_op) {
  ma1_voice *v = &fm->voices[e.part];
  ma1_voice old = *v;
  start_note(fm, e);
  for (unsigned k = 0; k < 2; ++k) {
    unsigned stage = old.op[k].stage;
    if ((stage == RELEASE || stage == DAMP || stage == DAMP_STOP) &&
        old.op[k].attenuation < 48) {
      v->op[k] = old.op[k];
      v->op[k].stage = DAMP;
      if (k == feedback_op)
        v->feedback = old.feedback;
    }
  }
}

static void dispatch(ma1_fm *fm) {
  unsigned held = fm->seq.held;
  ma1_tick_events t;
  if (!ma1_tick(&fm->seq, &t))
    return;
  held &= ~t.key_off;
  for (unsigned j = 0; j < 4; ++j)
    if (t.key_off & (1u << j))
      for (unsigned k = 0; k < 2; ++k)
        if (fm->voices[j].op[k].stage) {
          ma1_osc *o = &fm->voices[j].op[k];
          o->stage = o->stage == DAMP || o->stage == DAMP_STOP ? DAMP_STOP : RELEASE;
        }
  for (unsigned i = 0; i < t.count; ++i) {
    ma1_event e = t.events[i];
    if (e.rest)
      continue;
    ma1_voice *v = &fm->voices[e.part];
    /* SSC-MA1 splits a single note across multiple FIFO words, even
       when TK is finite. Continue while this part's gate is still open.
       Expiry at this tick precedes every word in the current burst. */
    unsigned bit = 1u << e.part;
    int continuing = (held & bit) != 0;
    held |= bit;
    if (continuing) {
      v->note = e;
      v->hz = note_hz(e.midi);
    } else {
      rekey_note(fm, e, 1);
    }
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

/* SSC-MA1 1.21, sections 3.2/4.3 and Appendix C. The SMAF column
   indexes attenuation in 0.75 dB steps. The SSC writer has already
   quantized CC7: do not run its SMF-to-SMAF conversion here. A raw
   zero (never emitted by that writer) retains the explicit mute.
   CC11 and in-song changes are extensions for existing HPS files. */
static double smaf_level(unsigned volume, unsigned expression) {
  static const uint8_t attenuation[128] = {
      63,63,63,63,63,63,63,63,63,61,58,56,54,52,51,49,
      48,46,45,44,43,42,41,40,39,38,37,36,35,34,33,33,
      32,31,31,30,29,29,28,27,27,26,26,25,25,24,24,23,
      23,22,22,21,21,20,20,19,19,19,18,18,17,17,17,16,
      16,16,15,15,14,14,14,13,13,13,13,12,12,12,11,11,
      11,10,10,10,10, 9, 9, 9, 8, 8, 8, 8, 7, 7, 7, 7,
       6, 6, 6, 6, 6, 5, 5, 5, 5, 4, 4, 4, 4, 4, 3, 3,
       3, 3, 3, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 0, 0, 0};
  if (!volume || !expression)
    return 0;
  return pow(10.0, -0.75 * attenuation[volume] / 20.0) * (expression / 127.0);
}

static int16_t sample_fm(ma1_fm *fm, unsigned rate, const double *levels,
                         int legacy_mmf) {
  double sum = 0;
  double vibrato = exp2(13.47 / 1200 * sin(2 * MA1_PI * fm->lfo));
  fm->lfo += 6.4 / rate;
  fm->lfo -= floor(fm->lfo);
  for (unsigned j = 0; j < 4; ++j) {
    ma1_voice *v = &fm->voices[j];
    if (!v->op[1].stage && (legacy_mmf == 1 || !v->op[0].stage))
      continue;
    double vib = v->note.vibrato ? vibrato : 1;
    double step = v->hz / rate;
    /* HPS and SSC-MA1 put FL on operator 0, as in the Japanese
       YMU757B manual p.16. The English p.16 specifies carrier feedback
       instead, retained for raw register writes. See batch 254.
       Feedback delay is unverified without hardware recordings. */
    double fm_index = 2 * MA1_PI;
    double feedback = v->feedback * feedback_index(
        legacy_mmf ? v->note.modulator.fl : v->note.carrier.fl);
    int mod_damping = v->op[0].stage == DAMP;
    double m = osc(v->op, &v->note.modulator, step, vib,
                   legacy_mmf ? feedback : 0, rate);
    int damping = v->op[1].stage == DAMP;
    double c = osc(v->op + 1, &v->note.carrier, step, vib,
                   fm_index * m + (legacy_mmf ? 0 : feedback), rate);
    if (mod_damping && v->op[0].stage != DAMP)
      m = 0;
    v->feedback = legacy_mmf ? m : (damping && v->op[1].stage != DAMP ? 0 : c);
    sum += c * (levels ? levels[j] : 1);
  }
  return (int16_t)lround(sum * 8191);
}

static int16_t render_frame(ma1_fm *fm, unsigned rate) {
  if (fm->seq.control != 1 || fm->seq.digital_off)
    return 0;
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
  return sample_fm(fm, rate, NULL, 0);
}

/* MinGW math functions can use the host x87 precision even with SSE
   code generation. Isolate the mixer and restore the caller before
   delivering PCM, including when a sink aborts. */
static int enter_mixer(fenv_t *saved) {
#ifdef FE_PC53_ENV
  if (fegetenv(saved))
    return 0;
  if (fesetenv(FE_PC53_ENV)) {
    fesetenv(saved);
    return 0;
  }
#else
  (void)saved;
#endif
  return 1;
}

static int leave_mixer(const fenv_t *saved) {
#ifdef FE_PC53_ENV
  return !fesetenv(saved);
#else
  (void)saved;
  return 1;
#endif
}

int ma1_render(ma1_fm *fm, unsigned rate, int16_t *mono, unsigned frames) {
  if (!fm || !mono || !rate)
    return 0;
  fenv_t saved;
  if (!enter_mixer(&saved))
    return 0;
  for (unsigned i = 0; i < frames; ++i)
    mono[i] = render_frame(fm, rate);
  return leave_mixer(&saved);
}

static double volume_gain(unsigned value) {
  return value && value <= 31 ? pow(10.0, ((int)value - 31) / 20.0) : 0;
}

int ma1_render_outputs(ma1_fm *fm, unsigned rate, ma1_outputs *out, unsigned frames) {
  if (!fm || !out || !rate)
    return 0;
  fenv_t saved;
  if (!enter_mixer(&saved))
    return 0;
  const ma1_sequencer *s = &fm->seq;
  /* YMU757B pp. 19, 21, 30. VREF and DAC feed both paths. Headphone
     volume is independent of the FM and speaker controls. */
  unsigned on = s->analog_on;
  int dac = (on & 0x12) == 0x12;
  double hp = dac ? volume_gain(s->volume[2]) : 0;
  double eq = dac && (on & 4) ? volume_gain(s->volume[1]) : 0;
  /* Combine the two dB controls before conversion. Multiplying two
     gains can move a half-integer just below the lround boundary. */
  double sp = 0;
  if (eq && s->volume[0] && s->volume[0] <= 31)
    sp = pow(10.0, ((int)s->volume[0] + s->volume[1] - 62) / 20.0);
  for (unsigned i = 0; i < frames; ++i) {
    int16_t sample = render_frame(fm, rate);
    int16_t speaker = (int16_t)lround(sample * sp);
    out[i] = (ma1_outputs){(int16_t)lround(sample * eq), speaker,
                          (on & 8) ? -speaker : 0, (int16_t)lround(sample * hp)};
  }
  return leave_mixer(&saved);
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
  double levels[4];
  int mode; /* 1 immediate restart, 2 damp before restart */
  uint64_t now, off[4];
  unsigned rate;
  ma1_sink sink;
  void *ctx;
} ma1_stream;

static void release_due(ma1_stream *st, unsigned j) {
  if (!st->off[j] || st->off[j] > st->now)
    return;
  st->off[j] = 0;
  for (unsigned k = 0; k < 2; ++k) {
    ma1_osc *o = &st->fm.voices[j].op[k];
    if (o->stage)
      o->stage = o->stage == DAMP || o->stage == DAMP_STOP ? DAMP_STOP : RELEASE;
  }
}

static int advance_stream(ma1_stream *st, unsigned ms) {
  uint64_t end = ((uint64_t)ms * st->rate + 500) / 1000;
  if (!st->sink)
    return 1;
  while (st->now < end) {
    int16_t pcm[512];
    unsigned n = end - st->now > 512 ? 512 : (unsigned)(end - st->now);
    for (unsigned i = 0; i < n; ++i, ++st->now) {
      for (unsigned j = 0; j < 4; ++j)
        release_due(st, j);
      pcm[i] = sample_fm(&st->fm, st->rate, st->levels, st->mode);
    }
    if (!st->sink(st->ctx, pcm, n))
      return 0;
  }
  return 1;
}

/* SSC 1.21 RVA 0x29b0 normalizes all valid variants to zero. */
int ma1_ssc_lookup(const uint8_t *table, size_t bytes, unsigned program,
                   unsigned variant, const uint8_t **record) {
  if (!table || !record || bytes != MA1_SSC_SIZE || program >= 128 || variant >= 128)
    return 0;
  *record = table + program * MA1_SSC_RECORD;
  return 1;
}

int ma1_mmf(const uint8_t *data, size_t size, unsigned rate,
            ma1_sink sink, void *ctx, unsigned *notes) {
  return ma1_mmf_ssc(data, size, rate, sink, ctx, notes, NULL, 0);
}

/* Some four-part files append a second CRC outside the declared MMMD.
   It covers the entire declared container, including the normal CRC. */
static int valid_trailer(const uint8_t *data, size_t size, ma1_bytes tail) {
  if (!tail.n)
    return 1;
  if (tail.n != 2)
    return 0;
  uint16_t crc = 0xffff;
  for (size_t i = 0; i < size - 2; ++i) {
    crc ^= (uint16_t)data[i] << 8;
    for (unsigned j = 0; j < 8; ++j)
      crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
  }
  return tail.p[0] == (crc >> 8) && tail.p[1] == (crc & 255);
}

static unsigned hps_ms(uint8_t code) {
  /* Legacy unit codes plus the longer time bases used by SKY.
     MA2 13550 / MA3 0b010 use 10,20,40,50 ms for 10h..13h. */
  static const unsigned units[] = {1, 2, 4, 5, 10, 20, 40, 50};
  if (code < 4)
    return units[code];
  return code >= 16 && code <= 19 ? units[code - 12] : 0;
}

/* SSC-MA1 1.21 writes st: and sp: as Mtsq byte offsets followed by
   a comma (004166e8, 0041676b). Read complete records only. Keep
   accepting the older seven-byte start without its final comma. */
static int ma1_cues(ma1_bytes cue, size_t *start, size_t *stop) {
  int found = 0;
  while (cue.n >= 7) {
    const uint8_t *v = cue.p;
    size_t width = 8;
    if (!memcmp(v, "st:", 3) || !memcmp(v, "sp:", 3)) {
      if (v[1] == 'p' && cue.n < width)
        break;
      size_t offset = ((size_t)v[3] << 24) | ((size_t)v[4] << 16) |
                      ((size_t)v[5] << 8) | v[6];
      if (v[1] == 't')
        *start = offset;
      else
        *stop = offset == UINT32_MAX ? SIZE_MAX : offset;
      found = 1;
    } else if (v[0] == 'P' && v[2] == ':' && memchr("ABEIKSR", v[1], 7)) {
      width = 12;
    } else {
      break;
    }
    if (cue.n <= width)
      break;
    cue.p += width;
    cue.n -= width;
  }
  return found;
}

static int render_mmf_ssc(const uint8_t *data, size_t size, unsigned rate,
                ma1_sink sink, void *ctx, unsigned *notes,
                const uint8_t *table, size_t table_size, int tone_octave, int damp) {
  if (table ? table_size != MA1_SSC_SIZE : table_size != 0)
    return 0;
  ma1_bytes file = {data, size}, root, tr = {0}, setup = {0}, seq = {0}, item;
  const uint8_t *tag;
  if (!data || rate < 8000 || rate > 192000 ||
      !get_chunk(&file, &tag, &root) || memcmp(tag, "MMMD", 4) ||
      root.n < 2 || !valid_trailer(data, size, file))
    return 0;
  /* The last track may fill MMMD completely, without a CRC. */
  while (root.n > 2) {
    if (!get_chunk(&root, &tag, &item))
      return 0;
    /* A hybrid HPS container can carry both arrangements. MA1 uses
       the single MTR0. The numbered parts and ATR0 belong to MA2.
       get_chunk still bounds-checks each sibling, in either order. */
    if (!memcmp(tag, "MTR", 3) && !tag[3]) {
      if (tr.p)
        return 0;
      tr = item;
    } else if ((!memcmp(tag, "MTR", 3) && tag[3] >= 1 && tag[3] <= 4) ||
               !memcmp(tag, "ATR\0", 4)) {
      if (item.n < 6)
        return 0;
    } else if (memcmp(tag, "CNTI", 4) && memcmp(tag, "OPDA", 4))
      return 0;
  }
  if (root.n == 1 || tr.n < 6 || tr.p[0] || tr.p[1])
    return 0;
  unsigned tick = hps_ms(tr.p[2]), gate = hps_ms(tr.p[3]);
  if (!tick || !gate)
    return 0;
  tr.p += 6;
  tr.n -= 6;
  /* With no MspI start, the playback clock begins at offset zero.
     Leading rests are part of the score (X300 system sound regressions). */
  size_t marker = 0, stop_at = SIZE_MAX;
  while (tr.n) {
    if (!get_chunk(&tr, &tag, &item))
      return 0;
    if (!memcmp(tag, "Mtsu", 4) && !setup.p)
      setup = item;
    else if (!memcmp(tag, "Mtsq", 4) && !seq.p)
      seq = item;
    else if (!memcmp(tag, "MspI", 4)) {
      if (!ma1_cues(item, &marker, &stop_at))
        return 0;
    } else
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
  ma1_stream st = {.mode = damp ? 2 : 1, .levels = {1,1,1,1}, .rate = rate,
                   .sink = sink, .ctx = ctx};
  uint8_t pc[4] = {0}, bank[4] = {0}, vib[4] = {0};
  uint8_t volume[4] = {127,127,127,127}, expression[4] = {127,127,127,127};
  int octave[4] = {0};
  unsigned ms = 0, end = 0, total = 0, origin = 0;
  ma1_bytes score = seq;
  if (marker >= score.n || (stop_at != SIZE_MAX &&
      (stop_at <= marker || stop_at > score.n)))
    return 0;
  unsigned limit = 0;
  int seeking = marker != 0 || stop_at != SIZE_MAX;
  int found_start = marker == 0;
  while (seq.n || seeking) {
    /* MA2 10013d76 / MA3 1000b836 resolve sp before the next delta.
       Locate both times first. Earlier entries may share their clock:
       include onsets at st, exclude all onsets at sp. An offset inside
       an event never matches the reader and leaves the natural end. */
    if (seeking) {
      size_t pos = score.n - seq.n;
      if (pos == marker) {
        origin = ms;
        found_start = 1;
      }
      if (pos == stop_at) {
        if (ms <= origin)
          return 0;
        limit = ms;
      }
      if (!seq.n || pos >= stop_at || (found_start && stop_at == SIZE_MAX)) {
        if (!found_start)
          return 0;
        seeking = 0;
        ms = 0;
        seq = score;
        continue;
      }
    }
    int delay = read_delta(&seq);
    if (delay < 0 || !seq.n)
      return 0;
    ms += delay * tick;
    if (!seeking && limit && ms >= limit) {
      end = limit - origin;
      break;
    }
    if (ms > 3600000 || (!seeking && ms >= origin && !advance_stream(&st, ms - origin)))
      return 0;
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
      if (!b && seq.n == 1 && !seq.p[0]) {
        if (seeking) {
          seq.n = 0;
          continue;
        }
        break;
      }
      if (cmd >= 33 && cmd <= 46) {
        /* CC1 also affects the sounding voice before the next onset. */
        if (!seeking)
          st.fm.voices[j].note.vibrato = vib[j] = cmd >= 41; /* Short CC1 0..56 off, 64..127 on. */
        continue;
      }
      unsigned x;
      if (cmd >= 1 && cmd <= 14) {
        /* Short HPS expression has no following data byte. */
        x = cmd == 1 ? 0 : 15 + cmd * 8;
        cmd = 59;
      } else {
        if (cmd < 48 || !seq.n)
          return 0;
        x = *seq.p++;
        --seq.n;
      }
      if (seeking)
        continue;
      if (cmd == 48)
        pc[j] = x;
      else if (cmd == 49)
        bank[j] = x;
      else if (cmd == 50 && (x <= 4 || (x >= 129 && x <= 132)))
        octave[j] = x <= 4 ? (int)x : 128 - (int)x;
      else if (cmd == 51 && x < 128)
        st.fm.voices[j].note.vibrato = vib[j] = x >= 64;
      else if ((cmd == 55 || cmd == 59) && x < 128) {
        /* CC11 at SSC 00413571 remains independent of CC7. */
        (cmd == 55 ? volume : expression)[j] = (uint8_t)x;
        st.levels[j] = smaf_level(volume[j], expression[j]);
      } else
        return 0;
    } else {
      int len = read_delta(&seq);
      if (len < 0)
        return 0;
      if (!len || seeking || ms < origin)
        continue;
      unsigned j = a >> 6;
      const uint8_t *v = NULL;
      for (unsigned k = 0; k < count; ++k)
        if (tones[k][3] == bank[j] && tones[k][4] == pc[j])
          v = tones[k] + 6;
      int embedded = v != NULL;
      if (!v && !bank[j])
        ma1_ssc_lookup(table, table_size, pc[j], 0, &v);
      if (!v)
        return 0;
      uint16_t words[4];
      for (unsigned k = 0; k < 4; ++k)
        words[k] = (uint16_t)(v[k*2] * 256 + v[1 + k*2]);
      int pitch = 36 + 12 * ((int)((a >> 4) & 3) + octave[j]) + (int)(a & 15);
      /* Embedded records start after the selector. SSC lookup returns
         the two operators first and the selector at byte 12. */
      if (tone_octave) {
        unsigned selector = (embedded ? v[-1] : v[12]) & 3;
        pitch += 12 * (1 - (int)selector);
      }
      if (pitch < 0 || pitch > 127)
        return 0;
      ma1_event e = {.part = j, .midi = pitch, .vibrato = vib[j],
                     .modulator = decode_operator(words),
                     .carrier = decode_operator(words + 2)};
      /* advance_stream stops just before this frame. Consume an expired
         gate before a same-frame retrigger overwrites its deadline. */
      release_due(&st, j);
      /* The HPS compatibility sequencer writes only the pitch while
         this part is still gated. Keep the running voice, including
         its operators, phase and feedback. At an exact gate boundary
         release_due has already cleared off. MA2 10021efc and MA3
         1001a14c test the active part even for same-time writes. */
      if (st.off[j]) {
        ma1_voice *voice = &st.fm.voices[j];
        voice->note.midi = e.midi;
        voice->hz = note_hz(e.midi);
      } else if (damp) {
        rekey_note(&st.fm, e, 0);
      } else {
        start_note(&st.fm, e);
      }
      unsigned stop = ms - origin + len * gate;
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

#ifdef FE_PC53_ENV
typedef struct {
  fenv_t saved;
  ma1_sink sink;
  void *ctx;
} ma1_delivery;

static int deliver_pcm(void *ctx, const int16_t *pcm, unsigned frames) {
  ma1_delivery *d = ctx;
  if (!leave_mixer(&d->saved))
    return 0;
  int ok = d->sink(d->ctx, pcm, frames);
  return enter_mixer(&d->saved) && ok;
}
#endif

int ma1_mmf_ssc(const uint8_t *data, size_t size, unsigned rate,
                ma1_sink sink, void *ctx, unsigned *notes,
                const uint8_t *table, size_t table_size) {
  return ma1_mmf_ex(data, size, rate, sink, ctx, notes, table, table_size, 0);
}

int ma1_mmf_ex(const uint8_t *data, size_t size, unsigned rate,
               ma1_sink sink, void *ctx, unsigned *notes,
               const uint8_t *table, size_t table_size, int tone_octave) {
  return ma1_mmf_model(data, size, rate, sink, ctx, notes, table, table_size, tone_octave, 0);
}

int ma1_mmf_model(const uint8_t *data, size_t size, unsigned rate,
                  ma1_sink sink, void *ctx, unsigned *notes,
                  const uint8_t *table, size_t table_size, int tone_octave, int damp) {
  if ((tone_octave != 0 && tone_octave != 1) || (damp != 0 && damp != 1))
    return 0;
#ifdef FE_PC53_ENV
  if (sink) {
    ma1_delivery d = {.sink = sink, .ctx = ctx};
    if (!enter_mixer(&d.saved))
      return 0;
    int ok = render_mmf_ssc(data, size, rate, deliver_pcm, &d, notes,
                            table, table_size, tone_octave, damp);
    return leave_mixer(&d.saved) && ok;
  }
#endif
  return render_mmf_ssc(data, size, rate, sink, ctx, notes, table, table_size, tone_octave, damp);
}
