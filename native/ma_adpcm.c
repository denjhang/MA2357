#include "ma_adpcm.h"
/* 10018fb8, 10019e5c and 10019cd4 repeatedly consume the same source
   nibble while catching up. Retrieving a cached index leaves state alone. */
int ma5_read_lane(ma5_lane *s, const uint8_t *data, size_t bytes, unsigned mode,
                  uint32_t index, uint32_t source, int16_t *sample) {
  if (!s || !sample || mode > MA5_RIGHT || index == UINT32_MAX)
    return -1;
  if (s->next <= index) {
    size_t pos = mode == MA5_MONO ? source >> 1 : source;
    if (!data || pos >= bytes)
      return -1;
    unsigned high = mode == MA5_MONO ? (source & 1) : mode == MA5_RIGHT;
    unsigned code = data[pos] >> (4 * high);
    ma_adpcm state = {s->level, s->step};
    do {
      s->ring[s->next & 255] = ma_adpcm_step(&state, code);
      ++s->next;
    } while (s->next <= index);
    s->level = state.level;
    s->step = state.step;
  }
  *sample = s->ring[index & 255];
  return 0;
}
/* 1001bce4 uses the changing cursor for its 16K ring. */
int ma5_read_stream(ma5_stream *s, const uint8_t *data, size_t bytes,
                    uint32_t index, int16_t *sample) {
  if (!s || !sample || index == UINT32_MAX)
    return -1;
  if (s->next <= index) {
    if (!data || (index >> 1) >= bytes)
      return -1;
    ma_adpcm state = {s->level, s->step};
    do {
      uint32_t j = s->next++;
      s->ring[j & 16383] = ma_adpcm_step(&state, data[j >> 1] >> (4 * (j & 1)));
    } while (s->next <= index);
    s->level = state.level;
    s->step = state.step;
  }
  *sample = s->ring[index & 16383];
  return 0;
}
