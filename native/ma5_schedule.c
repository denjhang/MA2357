#include "ma5_fifo.h"
#include "ma_score.h"
#include <stdlib.h>
#include <string.h>

/* Sort key-offs ahead of score events, keeping original order for ties. */
typedef struct {
  uint32_t ms, index;
  uint8_t off, channel, note, bytes, hat;
} write_op;

typedef struct {
  write_op *ops;
  size_t capacity, count, index;
  uint8_t msb[16], bank[16];
} collector;

static int compare_op(const void *a, const void *b) {
  const write_op *x = a, *y = b;
  if (x->ms != y->ms)
    return x->ms < y->ms ? -1 : 1;
  if (x->off != y->off)
    return x->off ? -1 : 1;
  return (x->index > y->index) - (x->index < y->index);
}

static int collect(void *ctx, const ma_event *e) {
  collector *c = ctx;
  unsigned ch = e->channel;
  if (ch >= 16 || c->count + 2 > c->capacity || e->ms > UINT32_MAX - e->gate)
    return 1;
  write_op op = {(uint32_t)e->ms, (uint32_t)c->index++, 0, ch, e->a, 0, 0};
  switch (e->status >> 4) {
  case 8:
  case 9: {
    int drum = c->bank[ch] == 125 || (!c->bank[ch] && ch == 9);
    if (!e->b || !e->gate || (drum && (e->a < 13 || e->a >= 92)))
      return 1;
    op.hat = drum && c->bank[ch] == 0 &&
             (e->a == 42 || e->a == 44 || e->a == 46);
    op.bytes = drum && (e->a < 24 || e->a > 84) ? 4 : 13;
    c->ops[c->count++] = op;
    op.ms += e->gate;
    op.off = 1;
    op.bytes = 4;
    break;
  }
  case 11:
    if (e->a == 0)
      c->msb[ch] = e->b;
    else if (e->a != 32 && e->a != 7 && e->a != 10 && e->a != 11)
      return 1;
    op.bytes = 4;
    break;
  case 12:
    c->bank[ch] = c->msb[ch];
    break;
  case 15:
    if (e->status == 240) {
      if (e->length != 7 || memcmp(e->data, "\x43\x79\x07\x7f", 4))
        return 1;
      if (!e->data[4])
        op.bytes = 64;
      else if (e->data[4] != 7)
        return 1;
    } else if (e->status == 255 && !e->a)
      op.bytes = 4;
    break;
  default:
    return 1;
  }
  c->ops[c->count++] = op;
  return 0;
}

/* The returned table is indexed by score event ordinal. Unsupported
   command families leave the ordinary hardware timer path unchanged. */
ma5_event_delay *ma5_score_delays(const uint8_t *data, size_t size,
                                  uint32_t events, uint64_t end) {
  if (!events || events > 1000000 || !end)
    return NULL;
  size_t cap = 2 * (size_t)events;
  collector c = {.capacity = cap, .ops = calloc(cap, sizeof(write_op))};
  ma_score_info info;
  ma5_fifo_command *cmd = NULL;
  ma5_event_delay *result = NULL;
  if (!c.ops || ma_score_file(data, size, &info, collect, &c, NULL) ||
      c.index != events)
    goto done;
  qsort(c.ops, c.count, sizeof(write_op), compare_op);
  cmd = calloc(c.count + 16, sizeof(*cmd));
  if (!cmd)
    goto done;
  size_t count = 0;
  uint8_t held[16][128] = {{0}};
  for (size_t i = 0; i < c.count; i++) {
    write_op *op = c.ops + i;
    if (op->ms >= end)
      break;
    if (op->note >= 128)
      goto done;
    uint8_t *keys = held[op->channel];
    if (op->off) {
      /* A stale gate still needs a timing NOP if it starts a tick. */
      if (!keys[op->note] && count && cmd[count - 1].ms == op->ms)
        op->bytes = 0;
      keys[op->note] = 0;
    } else if (op->bytes == 13) {
      if (op->hat)
        keys[42] = keys[44] = keys[46] = 0;
      keys[op->note] = 1;
    }
    /* Master volume emits a separate level write for each channel.
       The collector currently covers single-byte FIFO deltas. */
    if ((op->bytes == 64 && count) ||
        (op->bytes && op->ms - (count ? cmd[count - 1].ms : 0) > 508))
      goto done;
    if (!op->bytes)
      continue;
    unsigned writes = op->bytes == 64 ? 16 : 1;
    for (unsigned k = 0; k < writes; k++)
      cmd[count++] = (ma5_fifo_command){op->ms, 0, op->bytes / writes, 0, 0, 0};
  }
  if (!ma5_fifo_plan(cmd, count) || !cmd[count - 1].delay_ms)
    goto done;
  result = calloc(events, sizeof(*result));
  if (!result)
    goto done;
  size_t pos = 0;
  uint32_t delay = 0;
  for (size_t i = 0; i < c.count; i++) {
    write_op *op = c.ops + i;
    if (op->ms < end && op->bytes) {
      pos += op->bytes == 64 ? 16 : 1;
      delay = cmd[pos - 1].delay_ms;
    }
    if (op->off)
      result[op->index].off = delay;
    else
      result[op->index].on = delay;
  }
done:
  free(cmd);
  free(c.ops);
  return result;
}
