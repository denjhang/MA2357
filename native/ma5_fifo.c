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

/* M5_EmuHw 0x5df0 and 0x54e4. The low-water mark is inclusive. */
uint32_t ma5_fifo_threshold(unsigned reg) {
  return (reg & 7u) << 6;
}

int ma5_fifo_refill(uint32_t unread, unsigned reg) {
  return unread <= ma5_fifo_threshold(reg);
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
      /* 0x1ad0 reads the delta and address before waiting for a
         deadline. The normal register header takes three bytes.
         With register 25h set to 4 a third packet can already be
         queued if the two previous tails leave <=256 bytes unread. */
      if (packet && prior_end == a[i].ms) {
        uint32_t remaining = 0;
        size_t q = i;
        while (q && a[q-1].ms == a[i].ms && a[q-1].packet >= packet-1)
          remaining += a[--q].bytes;
        if (!q || a[q-1].ms == a[i].ms ||
            !ma5_fifo_refill(remaining > 3 ? remaining - 3 : 0, 4))
          delay++;
      }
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
