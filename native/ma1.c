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

int ma1_execute(ma1_bank *bank, uint16_t word, ma1_event *event) {
  static const uint8_t intervals[] = {0,2,3,4,6,8,9,12,18,24,48,0,16,24,36,48};
  static const uint8_t gates[] = {1,2,3,5,7,8,11,17,15,23,29,32,35,41,47,0};
  if (!bank || !event)
    return 0;
  unsigned block = word >> 14, pitch = word >> 10 & 15;
  unsigned part = word >> 8 & 3, ti = word >> 3 & 15, tk = word & 7;
  ma1_event e = {.part = part, .interval = intervals[ti]};
  if (!block) {
    if (pitch != 12)
      return 0;
    e.rest = 1;
    if (ti == 0 || ti == 11)
      e.interval = ti == 0 ? 3 : 1;
    if (word & 128)
      bank->part[part] = tk;
  } else {
    if (!(pitch & 3))
      return 0;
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
