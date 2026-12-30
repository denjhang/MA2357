#ifndef MA1_SSC_SCHEDULE_H
#define MA1_SSC_SCHEDULE_H

#include "ma1_ssc_event.h"
#include <stddef.h>

/* Persistent state across calls to SSC-MA1 1.21's 004097fa. Offsets are
   those of the compiler object, not offsets within this portable struct. */
typedef struct {
    ma1_ssc_part part[4];              /* 124h + 24*i, pending at 183ah+i */
    int transpose[4];                  /* negative of signed word 18ch + 2*i */
    uint32_t start_ms, stop_ms;        /* 26ch, 274h */
    int16_t previous;                  /* 184h */
    uint8_t parts, tt, explicit_tempo;  /* b3h, b4h, b1h */
    uint8_t first, has_start, has_stop; /* 30h, 261h, 262h */
    uint8_t cc1[4];                    /* 11dh + i */
    uint8_t count, order[4];           /* 186h, 187h + i */
} ma1_ssc_scheduler;

/* Submit a note at an absolute time in ms, with its duration in ms.
   Supply the untransposed MIDI key and current cc1[part]. For the final
   drain pass part=0, midi=0, ms=0, gate_ms=0, finish=1.

   Return 1 on success. Each call writes up to capacity FIFO words, with
   the first command byte in bits 15..8, and sets *written to their count.
   On error return 0, leave s unchanged and discard any output prefix.
   words may be NULL only with zero capacity. */
int ma1_ssc_schedule(ma1_ssc_scheduler *s, unsigned part, unsigned midi,
                     uint32_t ms, uint32_t gate_ms, unsigned finish,
                     uint16_t *words, size_t capacity, size_t *written);

#endif
