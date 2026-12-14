#ifndef MA5_VOICE_H
#define MA5_VOICE_H
#include <stdint.h>
enum { MA5_NONE, MA5_FM, MA5_WAVE, MA5_RAM_WAVE, MA5_AUX };
typedef struct {
  uint8_t engine, channel, field, value;
  uint16_t argument;
} ma5_event;
typedef struct {
  uint32_t phase, address, count;
} ma5_cursor;
typedef struct {
  ma5_cursor tx, rx;
  uint8_t memory[0x6000], reg[0x234], mode, status, latch;
  ma5_event event;
} ma5_bus;
/* Zero-initialize, seed memory and mode, then reset the cursors. */
void ma5_bus_reset(ma5_bus *b);
int ma5_bus_write(ma5_bus *b, unsigned port, uint8_t data);
int ma5_route(unsigned address, unsigned mode, ma5_event *event);
int ma5_patch(const ma5_bus *b, unsigned engine, unsigned address,
              uint8_t out[78]);
#endif
