#include "ma_ports.h"
static int push(ma_fifo *q, uint32_t n, uint8_t value) {
  if (n < 2 || n > 1025 || q->write >= n || q->read >= n)
    return -1;
  uint32_t next = q->write + 1;
  if (next == n)
    next = 0;
  if (next != q->read) {
    q->data[q->write] = value;
    q->write = next;
  }
  return 1;
}
void ma5_select(ma5_ports *p, uint8_t v) {
  p->address = v & 63;
  p->flag7 = v >> 7;
  if (v & 64)
    p->status &= 191;
}
int ma5_write(ma5_ports *p, uint8_t v) {
  if (!p->address) {
    p->pending &= (uint16_t)~v;
    p->reg0 = v;
    return 1;
  }
  if (p->address == 1) {
    int rc = push(&p->command, p->size, v);
    if (rc > 0 && !p->inhibit) {
      uint32_t count = (p->command.write + p->size - p->command.read) % p->size;
      if (count > p->threshold)
        p->pending &= 0xff7f;
    }
    return rc;
  }
  return 0;
}
int ma7_write(ma7_ports *p, uint8_t port, uint8_t v) {
  switch (port) {
  case 0:
    if (v & 64)
      p->status &= 191;
    if (v & p->status & 2)
      p->status &= 205;
    p->status = (p->status & 127) | (v & 128);
    break;
  case 1:
    p->control = v;
    break;
  case 4:
  case 5:
    return push(&p->commands[port - 4], port == 4 ? 1025 : 129, v);
  case 6:
  case 7:
  case 8:
  case 9: {
    unsigned j = port - 6;
    if ((j & 1) && (p->mode[j] & 64))
      break;
    ma7_pcm_fifo *q = p->samples + j;
    if (q->mask >= 2048 || q->write > q->mask || (q->mask & (q->mask + 1)))
      return -1;
    /* 10035024 writes even when the count has saturated. */
    q->data[q->write] = v;
    if (q->count <= q->mask) {
      ++q->count;
      q->write = (q->write + 1) & q->mask;
    }
    break;
  }
  case 11:
  case 12:
    p->pending &=
        (uint16_t)~(p->enable & ((unsigned)v << (port == 12 ? 8 : 0)));
    break;
  case 13:
    p->enable = (p->enable & 0xff00) | v;
    for (int j = 0; j < 4; j++)
      p->samples[j].threshold =
          (v & (1 << j))
              ? ((p->samples[j].mask + 1) >> 3) * (p->threshold_code & 7)
              : 1025;
    break;
  case 14:
    p->enable = (p->enable & 255) | ((uint16_t)v << 8);
    break;
  default:
    return 0;
  }
  return 1;
}
