#ifndef MA1_SSC_COMPILE_H
#define MA1_SSC_COMPILE_H

#include "ma1.h"
#include <stddef.h>
#include <stdint.h>

/* One HPS MTR0 to the 84-byte register image followed by big-endian
   MA1 FIFO words. Provide up to 65536 bytes of private output storage.
   Nonzero warnings counts omitted out-of-range notes. On failure discard
   the output buffer. No preset bank is built into the converter. */
int ma1_ssc_compile(const uint8_t *data, size_t size,
                    const uint8_t *bank, size_t bank_size,
                    uint8_t *out, size_t capacity, size_t *written,
                    uint32_t *warnings);

/* Render the resulting buffer in the software chip model at 48000 Hz.
   See verify_ma1_ssc340.c for the ten counters. */
int ssc340(const uint8_t *p, size_t size, ma1_sink sink, void *ctx,
           uint32_t info[10]);
#endif
