/* YMU757B MA-1C, 4mu757b30, musical score and timbre registers pp. 9-17. */
#include "ma1.h"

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
