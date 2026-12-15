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

/* Zero-based packets, cumulative additional delay. Returns zero on
   malformed input. The output fields are undefined on failure. */
int ma5_fifo_plan(ma5_fifo_command *commands, size_t count);
typedef struct {
  uint32_t on, off;
} ma5_event_delay;
ma5_event_delay *ma5_score_delays(const uint8_t *data, size_t size,
                                  uint32_t events, uint64_t end,
                                  uint32_t clips, int extended, uint32_t origin);
#endif
