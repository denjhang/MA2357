#ifndef MA_PHRASE_RENDER_H
#define MA_PHRASE_RENDER_H

#include "ma_phrase.h"

typedef int (*ma_phrase_audio)(void *ctx, const int16_t *stereo, unsigned frames);
typedef struct {
  uint32_t frames, peak, notes, extended, skipped, legato;
} ma_phrase_result;

/* One complete, single-slot Phrase_Play. The sink accepts signed
   interleaved stereo frames and returns nonzero to continue. */
int ma_phrase_render(const ma_phrase *phrase, unsigned model, ma_phrase_audio sink,
                     void *ctx, ma_phrase_result *out);
#endif
