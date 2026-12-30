#ifndef MA_PHRASE_PLAY_H
#define MA_PHRASE_PLAY_H

#include "ma_phrase.h"

/* The command timestamp is a zero-based 20 ms tick. The last tick
   transmits the final releases without producing another audio block.
   A nonzero callback result accepts the command or block. */
typedef int (*ma_phrase_command)(void *context, uint32_t tick, uint32_t op,
                                 uint32_t channel, uint32_t value, uint32_t extra);
typedef int (*ma_phrase_block)(void *context, uint32_t tick);
int ma_phrase_play(const ma_phrase *phrase, ma_phrase_command command,
                   ma_phrase_block block, void *context);

#endif
