#ifndef MA_PHRASE_H
#define MA_PHRASE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
  const uint8_t *data;
  size_t size;
} ma_phrase_span;

typedef struct {
  /* bank zero selects a preset. Kinds 1 and 2 are EXVO 43 03 and 43 04 01. */
  uint8_t bank, program, kind, size;
  const uint8_t *data;
} ma_phrase_voice;

typedef struct {
  uint32_t ticks, length_ms, event_count;
  uint8_t slot, cnti[5];
  ma_phrase_span contents, opda, info, voic, sequ;
  ma_phrase_voice voice[4];
} ma_phrase;

/* Stateless SetData for one free Phrase slot (0..3). Returns 0 on success
   or -1 on rejection. The spans borrow the input for their lifetime. A
   nonzero check enables the original CRC, CNTI and MMMG header checks.
   Failed loads leave out unchanged. No playback or audio is implied. */
int ma_phrase_load(const uint8_t *data, size_t size, unsigned slot, int check,
                   ma_phrase *out);

/* Convert an EXVO into a 16- or 30-byte FM definition. Returns 0 for
   presets or invalid records. The destination must hold 30 bytes. */
size_t ma_phrase_patch(const ma_phrase_voice *v, uint8_t out[30]);

#endif
