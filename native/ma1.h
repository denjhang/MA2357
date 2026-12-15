#ifndef MA1_H
#define MA1_H
#include <stdint.h>

/* YMU757B register words. These are not SMAF file bytes. */
typedef struct {
  uint8_t ml, vib, egt, sus, rr, dr, ar, sl, tl, wav, fl;
} ma1_operator;

typedef struct {
  uint16_t words[8][4];
  uint8_t part[4];
} ma1_bank;

typedef struct {
  uint8_t part, timbre, rest, midi, vibrato, interval, gate, tie;
  ma1_operator modulator, carrier;
} ma1_event;

/* Initialize the bank to zero. Only timbre and assignment writes accepted. */
int ma1_write_timbre(ma1_bank *bank, unsigned index, uint16_t value);
/* Consume one sequencer word at execution time. Invalid words leave state
   unchanged. Interval and gate use 48 units per whole note. A tie has no
   finite gate. MIDI is the nominal pitch before operator multiplication. */
int ma1_execute(ma1_bank *bank, uint16_t word, ma1_event *event);
/* Ratio in half units. */
unsigned ma1_multiple_x2(unsigned ml);
#endif
