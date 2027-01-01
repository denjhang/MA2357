/* Optional MA5 Mobile format 1 adapter for ma57render. Build with
   build_ma5packed.py, which imports the same bit reader as the HPS player. */
#include "ma_score.h"
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef struct {
  const u8 *p;
  size_t n;
} span;
#include "ma5_hps_bits.h"

static void put32(u8 *p, size_t n) {
  for (int j = 3; j >= 0; --j, n >>= 8)
    p[j] = (u8)n;
}

static int expand(span input, u8 *dst, size_t n) {
  reader bits = {.input = input};
  int root = read_tree(&bits);
  if (root < 0)
    return 0;
  for (size_t i = 0; i < n; i++) {
    int k = root;
    while (k >= 256) {
      int b = read_bit(&bits);
      if (b < 0)
        return 0;
      k = bits.child[k - 256][b];
    }
    dst[i] = (u8)k;
  }
  return 1;
}

/* The original parser has checked MMMD, its trailer, and every top-level
   chunk. The adapter requires a single MTR05 and a single complete Mtsq.
   Only the caller's owned buffer can change. Keep its original CRC verdict.
   Setup, in-place SysEx updates and render callbacks must share the new base. */
int ma5_prepare_score(uint8_t **owned, long *size, ma_score_info *info, int *crc) {
  enum { MAX_BYTES = 16777216 };
  u8 *data = *owned;
  if (!data || *size < 10 || *size > MAX_BYTES)
    return -16;
  size_t bytes = (size_t)*size;
  int rc = ma_score_file(data, bytes, info, NULL, NULL, crc);
  if (rc != -2 || info->format != 1)
    return rc;

  const size_t total = (size_t)be(data + 4) + 8;
  size_t track = 0, seq = 0, packed = 0;
  for (size_t i = 8; i < total - 2;) {
    size_t n = be(data + i + 4);
    if (!memcmp(data + i, "MTR", 3)) {
      if (data[i + 3] != 5 || n < 20 || data[i + 9])
        return rc;
      track = i;
      const size_t end = i + 8 + n;
      for (size_t j = i + 28; j < end;) {
        if (end - j < 8)
          return rc;
        size_t m = be(data + j + 4);
        if (m > end - j - 8)
          return rc;
        if (!memcmp(data + j, "Mtsq", 4)) {
          if (seq || m < 6)
            return rc;
          seq = j + 8;
          packed = m;
        }
        j += 8 + m;
      }
    }
    i += 8 + n;
  }
  if (!seq)
    return rc;
  size_t plain = be(data + seq);
  if (!plain || plain > MAX_BYTES || bytes - packed > MAX_BYTES - plain)
    return rc;
  size_t used = bytes - packed + plain;
  u8 *view = malloc(used);
  if (!view)
    return rc;
  if (!expand((span){data + seq + 4, packed - 4}, view + seq, plain)) {
    free(view);
    return rc;
  }
  memcpy(view, data, seq);
  memcpy(view + seq + plain, data + seq + packed, bytes - seq - packed);
  view[track + 8] = 2;
  put32(view + 4, total - packed + plain - 8);
  put32(view + track + 4, be(data + track + 4) - packed + plain);
  put32(view + seq - 4, plain);
  /* This transient view never leaves the renderer. Its stored CRC remains
     the input's. Do not recalculate it to make a bad source appear valid. */
  rc = ma_score_file(view, used, info, NULL, NULL, NULL);
  if (rc) {
    free(view);
    return rc;
  }
  *owned = view;
  *size = (long)used;
  free(data);
  return 0;
}
