#ifndef MA1_SSC_INPUT_H
#define MA1_SSC_INPUT_H

#include "ma1_ssc_schedule.h"

/* SSC-MA1 1.21, single HPS MTR0. Other arrangements are not played. */
typedef struct {
    ma1_ssc_scheduler initial;
    uint8_t header[84];
    uint32_t notes, warnings, zero_gate, outside;
} ma1_ssc_input_info;

typedef struct {
    uint32_t ms, gate_ms;
    uint8_t track, part, midi, finish, cc1[4];
} ma1_ssc_input_event;

typedef int (*ma1_ssc_input_sink)(void *ctx, const ma1_ssc_input_event *e);

/* Returns 1 on success. A sink may return zero to abort. On failure discard
   all output, including earlier callbacks. NULL sink checks and counts only.
   The bank is NULL/0 or a 128 x 13 byte fallback table, as for ma1_ssc_setup.
   On the first callback copy info->initial. Before every ma1_ssc_schedule
   call copy e->cc1 into the live scheduler, including the final drain event.
   Counts are final only on return. warnings counts discarded out-of-range
   pitches (SSC status bit 0), outside counts nonzero gates outside the cues. */
int ma1_ssc_input(const uint8_t *data, size_t size,
                  const uint8_t *bank, size_t bank_size,
                  ma1_ssc_input_info *info, ma1_ssc_input_sink sink, void *ctx);

#endif
