#ifndef MA5_FIFO_H
#define MA5_FIFO_H
#include <stddef.h>
#include <stdint.h>

/* First four fields are inputs. Size includes the delay and address.
   Supply score traffic after the controller initialization passes. */
typedef struct {
  uint32_t ms, address, bytes, value;
  uint32_t packet, delay_ms;
} ma5_fifo_command;

uint32_t ma5_fifo_threshold(unsigned reg);
int ma5_fifo_refill(uint32_t unread, unsigned reg);
/* Zero-based packets, cumulative additional delay. Returns zero on
   malformed input. The output fields are undefined on failure. */
int ma5_fifo_plan(ma5_fifo_command *commands, size_t count);
typedef struct {
  uint32_t on, off, latch; /* latch is relative to stream setup */
} ma5_event_delay;
/* Extra 16-slot FIFO register pages, independently selected by CNTI. */
enum { MA5_EXTRA_FM = 1, MA5_EXTRA_WT = 2 };
static inline int ma5_extra_pages(unsigned type) {
  return (type >= 0x36 && type <= 0x38 ? MA5_EXTRA_FM : 0) |
         (type == 0x38 ? MA5_EXTRA_WT : 0);
}
static inline unsigned ma5_slot_count(int pages, int wave) {
  return (pages & (wave ? MA5_EXTRA_WT : MA5_EXTRA_FM)) ? 32 : 16;
}
ma5_event_delay *ma5_score_delays(const uint8_t *data, size_t size,
                                  uint32_t events, uint64_t end,
                                  uint32_t clips, int extended, uint32_t origin);
#endif
