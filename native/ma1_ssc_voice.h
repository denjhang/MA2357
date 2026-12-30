#ifndef MA1_SSC_VOICE_H
#define MA1_SSC_VOICE_H
#include <stdint.h>

/* Resolve a single MA-1 part as SSC-MA1 1.21 does when targeting the chip.
   record contains 8 operator bytes, 4 multiplier pairs and the selector.
   min_key/max_key are MIDI keys before the part transposition.
   carrier_tl is the 6-bit attenuation or 255 to retain the embedded TL.
   Returns 1 on success. The caller must still check that a transposed
   note is representable on the chip (MIDI 49..84). */
int ma1_ssc_voice(const uint8_t record[13], unsigned min_key, unsigned max_key,
                  unsigned carrier_tl, int *transpose, uint8_t operators[8]);

#endif
