#ifndef MA_PORTS_H
#define MA_PORTS_H
#include <stdint.h>
typedef struct {
  uint32_t read, write;
  uint8_t data[1025];
} ma_fifo;
typedef struct {
  uint32_t write, count, mask, threshold;
  uint8_t data[2048];
} ma7_pcm_fifo;
typedef struct {
  uint8_t status, control, threshold_code, mode[4];
  uint16_t pending, enable;
  ma_fifo commands[2];
  ma7_pcm_fifo samples[4];
} ma7_ports;
typedef struct {
  uint8_t address, status, flag7, reg0;
  uint16_t pending;
  ma_fifo command;
  uint32_t size, inhibit, threshold;
} ma5_ports;
/* Zero initialise before use. Set FIFO size or mask from device configuration.
   Return 1 if handled, 0 for unsupported ports, -1 for invalid configuration.
 */
int ma7_write(ma7_ports *p, uint8_t port, uint8_t value);
void ma5_select(ma5_ports *p, uint8_t value);
int ma5_write(ma5_ports *p, uint8_t value);
#endif
