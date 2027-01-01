/* Narrow Mobile start/stop support. MspI points into *unpacked* Mtsq.
   An event's offset precedes its delta time. Save the previous event clock.
   Leave Pro05 handling and the existing full-score fallback in place. */
#include "ma_score.h"
#include <string.h>

typedef struct {
  size_t begin, end;
  uint64_t clock, start, stop;
  unsigned found;
} cue_points;

static int locate(void *ctx, const ma_event *e) {
  cue_points *p = ctx;
  if (e->setup)
    return 0;
  if (e->offset == p->begin) {
    p->start = p->clock;
    p->found |= 1;
  }
  if (e->offset == p->end) {
    p->stop = p->clock;
    p->found |= 2;
  }
  p->clock = e->ms;
  return 0;
}

static uint32_t length32(const uint8_t *b) {
  return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}

int ma5_mspi_window(const uint8_t *data, size_t bytes, uint64_t duration,
                    uint64_t *start, uint64_t *stop, uint32_t *offset) {
  if (!data || !start || !stop || !offset || bytes < 10 || bytes > 16777216 ||
      memcmp(data, "MMMD", 4))
    return 0;
  size_t n = length32(data + 4);
  if (n < 2 || n > bytes - 8)
    return 0;
  const uint8_t *track = NULL, *cue = NULL;
  size_t length = 0, base = 0, size = 0;
  for (size_t i = 8; i < n + 6;) {
    if (n + 6 - i < 8)
      return 0;
    size_t len = length32(data + i + 4);
    if (len > n + 6 - i - 8)
      return 0;
    if (!memcmp(data + i, "MTR", 3)) {
      if (track || data[i + 3] != 5 || len < 20 || data[i + 8] != 2)
        return 0;
      track = data + i + 8;
      length = len;
    }
    i += len + 8;
  }
  if (!track)
    return 0;
  for (size_t i = 20; i < length;) {
    if (length - i < 8)
      return 0;
    size_t len = length32(track + i + 4);
    if (len > length - i - 8)
      return 0;
    if (!memcmp(track + i, "MspI", 4)) {
      if (cue || len != 16)
        return 0;
      cue = track + i + 8;
    } else if (!memcmp(track + i, "Mtsq", 4)) {
      if (base)
        return 0;
      base = i + 8;
      size = len;
    }
    i += len + 8;
  }
  if (!cue || !base || memcmp(cue, "st:", 3) || memcmp(cue + 7, ",sp:", 4) ||
      cue[15] != ',')
    return 0;
  size_t a = length32(cue + 3), b = length32(cue + 11);
  if (a >= b || b > size)
    return 0;
  ma_score_info info;
  cue_points points = {.begin = base + a, .end = base + b};
  if (ma_score(track, length, &info, locate, &points) || info.ms != duration)
    return 0;
  if (b == size) {
    points.stop = duration;
    points.found |= 2;
  }
  if (points.found != 3 || points.start >= points.stop || points.stop > duration)
    return 0;
  *start = points.start;
  *stop = points.stop;
  *offset = (uint32_t)points.begin;
  return 1;
}
