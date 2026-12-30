#ifndef MA1_SSC_EVENT_H
#define MA1_SSC_EVENT_H
#include <stdint.h>

/* One active part in SSC time units. The caller owns the four-part
   scheduling order and the command sink. */
typedef struct {
    uint32_t state, at, gate_end, next, last_end;
    uint8_t key, vibrato, pending;
} ma1_ssc_part;

/* Set the high byte of a note command. The input is a MIDI key before
   the part transposition determined by ma1_ssc_setup. */
int ma1_ssc_key(unsigned part, unsigned midi, int transpose, uint8_t *key);

/* End-of-track comparison byte only. This is not a playable pitch. */
int ma1_ssc_end_key(unsigned part, int transpose, uint8_t *key);

/* One sequencer transition. Return 1 for an emitted word, 0 for a
   transition without a word, -1 for invalid arguments. */
int ma1_ssc_issue(ma1_ssc_part *part, uint32_t limit, unsigned simultaneous,
                  uint16_t *word);

#endif
