#include "ma5_voice.h"
#include <string.h>

int ma5_route(unsigned a, unsigned mode, ma5_event *e) {
  *e = (ma5_event){0};
  if (a >= 0x1d0 || (a >= 0xc0 && a < 0x110))
    return 0;
  unsigned n = a >= 0x110 ? a - 0x110 : a;
  e->channel = n % 96 / 6 + (a >= 0x110 ? 16 : 0);
  e->field = n % 6;
  e->engine = n < 96 ? MA5_FM : MA5_WAVE;
  if (a >= 0x170) {
    if (a < 0x1a6 && (mode & 4))
      e->engine = MA5_NONE;
    if (a >= 0x1a6 && a < 0x1b2 && (mode & 2)) {
      e->engine = MA5_RAM_WAVE;
      e->channel -= 25;
    }
    if (a >= 0x1b2 && (mode & 8)) {
      e->engine = MA5_AUX;
      e->channel -= 27;
    }
  }
  return 1;
}

void ma5_bus_reset(ma5_bus *b) { b->tx.phase = b->rx.phase = 3; }

static int reg_write(ma5_bus *b, unsigned a, uint8_t v) {
  ma5_event *e = &b->event;
  if (!ma5_route(a, b->mode, e))
    return 0;
  b->reg[a] = v;
  e->value = v;
  switch (e->field) {
  case 1:
    e->argument = (b->reg[a - 1] << 8) | (v << 1);
    break;
  case 2:
    e->argument = v >> 2;
    break;
  case 4:
    e->argument = (b->reg[a - 1] << 7) | v;
    break;
  case 5:
    e->argument = v;
    break;
  }
  return 1;
}

/* Port 2 writes, port 3 queries. Bit 7 terminates a short address or
   register sequence. Long addresses use a separate 14-bit byte count. */
int ma5_bus_write(ma5_bus *b, unsigned port, uint8_t v) {
  b->event = (ma5_event){0};
  if (port != 2 && port != 3)
    return 0;
  ma5_cursor *p = port == 2 ? &b->tx : &b->rx;
  unsigned low = v & 127, end = v & 128;
  if (p->phase >= 3 && p->phase <= 5) {
    if (p->phase == 3)
      p->address = low;
    else
      p->address |= low << (7 * (p->phase - 3));
    if (p->phase == 5)
      p->phase = port == 2 ? 6 : 10;
    else
      p->phase = end ? 8 : p->phase + 1;
    return 1;
  }
  unsigned a = p->address;
  if (port == 3) {
    if (p->phase != 8 && p->phase != 10)
      return 0;
    int reg = p->phase == 8;
    p->phase = 3;
    if (a < (reg ? sizeof b->reg : sizeof b->memory)) {
      b->status |= 64;
      b->latch = reg ? b->reg[a] & 127 : b->memory[a];
    }
    return 1;
  }
  switch (p->phase) {
  case 6:
    p->count = low;
    p->phase = end ? (low ? 10 : 3) : 7;
    break;
  case 7:
    p->count |= low << 7;
    p->phase = p->count ? 10 : 3;
    break;
  case 8:
    if (end)
      p->phase = 3;
    p->address++;
    return reg_write(b, a, low);
  case 10:
    if (a >= 0x4000 && a < 0x6000)
      b->memory[a] = v;
    if (--p->count)
      p->address++;
    else
      p->phase = 3;
    break;
  default:
    return 0;
  }
  return 1;
}

static unsigned be16(const uint8_t *p) { return p[0] * 256u + p[1]; }
static void little32(uint8_t *p, unsigned x) {
  for (int i = 0; i < 4; i++)
    p[i] = (uint8_t)(x >> (8 * i));
}

/* Wave offsets stay relative to memory, independent of host pointer width. */
int ma5_patch(const ma5_bus *b, unsigned engine, unsigned a, uint8_t out[78]) {
  memset(out, 0, 78);
  if (a >= sizeof b->memory)
    return 0;
  const uint8_t *p = b->memory + a;
  if (engine == MA5_FM) {
    if (a > 0x6000 - 16)
      return 0;
    unsigned ops = (p[1] & 7) < 2 ? 2 : 4;
    if (a + 2 + 7 * ops > 0x6000)
      return 0;
    uint8_t head[] = {p[0] >> 3, p[1] >> 5 & 1, p[1] >> 4 & 1,
                      p[0] & 3,  p[1] >> 6,     p[1] & 7};
    memcpy(out, head, 6);
    p += 2;
    for (unsigned i = 0; i < ops; i++, p += 7) {
      uint8_t op[] = {p[0] >> 4,     p[0] >> 3 & 1, p[0] >> 1 & 1,
                      p[0] & 1,      p[1] >> 4,     p[1] & 15,
                      p[2] >> 4,     p[2] & 15,     p[3] >> 2,
                      p[3] & 3,      p[4] >> 5 & 3, p[4] >> 4 & 1,
                      p[4] >> 1 & 3, p[4] & 1,      p[5] >> 4,
                      p[5] & 7,      p[6] >> 3,     i % 2 ? 0 : p[6] & 7};
      memcpy(out + 6 + i * 18, op, 18);
    }
    return 1;
  }
  if ((engine != MA5_WAVE && engine != MA5_RAM_WAVE) || a >= 0x5ff3 ||
      (engine == MA5_RAM_WAVE && a < 0x4000))
    return 0;
  unsigned start = be16(p + 7), x = be16(p + 9), y = be16(p + 11);
  static const unsigned units[] = {1, 4, 2, 2};
  unsigned unit = units[p[1] & 3];
  if (start >= 0x6000 || start + (x * unit + 1) / 2 > 0x6000 ||
      start + (y * unit + 1) / 2 > 0x6000)
    return 0;
  uint8_t wave[] = {p[0] >> 3,     p[0] >> 1 & 1, p[0] & 1,      p[1] >> 2 & 1,
                    p[1] >> 6,     p[1] & 3,      p[2] >> 3 & 1, p[2] >> 1 & 1,
                    p[2] >> 4,     p[3] >> 4,     p[3] & 15,     p[4] >> 4,
                    p[4] & 15,     p[5] >> 2,     p[6] >> 1 & 3, p[6] & 1,
                    p[6] >> 5 & 3, p[6] >> 4 & 1};
  memcpy(out, wave, sizeof wave);
  little32(out + 20, start);
  little32(out + 24, x);
  little32(out + 28, y);
  return 1;
}
