#ifndef MA_ADPCM_H
#define MA_ADPCM_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
  int32_t level;
  uint32_t step;
} ma_adpcm;
#define MA_ADPCM_INIT {0, 127}
static inline int16_t ma_adpcm_step(ma_adpcm *s, unsigned code) {
  static const uint32_t factor[8] = {14720, 14720, 14720, 14720,
                                     19648, 26176, 32768, 39296};
  uint32_t r = s->step;
  int32_t d = (int32_t)((r >> 3) + ((code & 1) ? r >> 2 : 0) +
                        ((code & 2) ? r >> 1 : 0) + ((code & 4) ? r : 0));
  int32_t v = s->level + ((code & 8) ? -d : d);
  r = (r * factor[code & 7]) >> 14;
  s->level = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
  s->step = r > 24576 ? 24576 : r < 127 ? 127 : r;
  return (int16_t)s->level;
}
typedef struct {
  uint32_t next, step;
  int32_t level;
  int16_t ring[256];
} ma5_lane;
typedef struct {
  uint32_t next, step;
  int32_t level;
  int16_t ring[16384];
} ma5_stream;
enum { MA5_MONO = 0, MA5_LEFT = 1, MA5_RIGHT = 2 };
/* Reset each lane with {0,127,0,{0}}. Return zero on success. */
int ma5_read_lane(ma5_lane *s, const uint8_t *data, size_t bytes, unsigned mode,
                  uint32_t index, uint32_t source, int16_t *sample);
int ma5_read_stream(ma5_stream *s, const uint8_t *data, size_t bytes,
                    uint32_t index, int16_t *sample);
#endif
