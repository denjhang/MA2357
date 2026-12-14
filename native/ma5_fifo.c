#include "ma5_fifo.h"

/* Keep the writes issued by one sequencer operation together. */
static size_t operation(const ma5_fifo_command *a, size_t n) {
  unsigned r = a->address;
  if (r == 22528 || r == 23552)
    return 4; /* stream setup */
  if (r == 562 && n > 1 && (a[1].address == 2 || a[1].address == 98))
    return 2;
  if (a->bytes != 4)
    return 1;
  size_t j = 1;
  /* Closed FM hat choking an open WT hat on the percussion channel. */
  if (r >= 96 && r < 192 && r % 6 == 5 && a->value == 169 && j < n &&
      a[j].ms == a->ms)
    r = a[j++].address;
  if ((r == 5 || r == 101) && j < n && a[j].address == 537) {
    j++;
    if (j < n && a[j].address == 562)
      j++;
  }
  if (j < n && r >= 5 && a[j].address == r - 5 && a[j].bytes == 9 &&
      a[j].ms == a->ms)
    j++;
  return j;
}

int ma5_fifo_plan(ma5_fifo_command *a, size_t n) {
  if (!a || !n || n > UINT32_MAX)
    return 0;
  uint32_t packet = 0, used = 0, delay = 0, prior_end = 0;
  for (size_t i = 0; i < n;) {
    size_t k = operation(a + i, n - i);
    if (k > n - i || (i && a[i].ms < a[i - 1].ms))
      return 0;
    uint32_t bytes = 0;
    for (size_t j = i; j < i + k; j++) {
      if (a[j].ms != a[i].ms || !a[j].bytes || a[j].bytes > 256 - bytes)
        return 0;
      bytes += a[j].bytes;
    }
    if (used + bytes > 256) {
      /* Two packets can be ready at once. If this tick also consumed
         the tail two packets back, the next refill costs one ms. */
      if (packet && prior_end == a[i].ms)
        delay++;
      prior_end = a[i - 1].ms;
      packet++;
      used = 0;
    }
    used += bytes;
    for (size_t j = i; j < i + k; j++) {
      a[j].packet = packet;
      a[j].delay_ms = delay;
    }
    i += k;
  }
  return 1;
}
