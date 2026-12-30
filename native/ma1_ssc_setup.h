#ifndef MA1_SSC_SETUP_H
#define MA1_SSC_SETUP_H

#include <stddef.h>
#include <stdint.h>

/* Build the 84-byte SSC-MA1 register header from one HPS MTR0.
   bank is NULL with size zero, or a fallback table of 128 13-byte voices.
   shifts holds signed MIDI semitones in compacted part order. The header
   can be valid even when some notes cannot be encoded in the chip FIFO.
   Returns 1 on success. On failure neither output is modified. */
int ma1_ssc_setup(const uint8_t *data, size_t size,
                  const uint8_t *bank, size_t bank_size,
                  uint8_t out[84], int shifts[4]);

#endif
