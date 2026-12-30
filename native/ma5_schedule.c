#include "ma2.h"
#include "ma5_fifo.h"
#include "ma_score.h"
#include <stdlib.h>
#include <string.h>

enum operation { NONE, PROGRAM, LEVELS, CONTROL, PITCH, NOTE, GATE, STREAM, STOP };
typedef struct {
  uint32_t ms, index, position, filter, setup;
  uint8_t channel, note, kind, wave, hat;
} write_op;

typedef struct {
  write_op *ops;
  size_t capacity, count, index;
  uint32_t clips, origin;
  uint8_t msb[16], lsb[16], bank[16], sub[16], program[16];
  uint8_t custom[11][128];
  uint8_t drums[11][128];
} collector;

static int compare_op(const void *a, const void *b) {
  const write_op *x = a, *y = b;
  if (x->ms != y->ms)
    return x->ms < y->ms ? -1 : 1;
  int off_x = x->kind == GATE || x->kind == STOP;
  int off_y = y->kind == GATE || y->kind == STOP;
  if (off_x != off_y)
    return off_y - off_x;
  return (x->index > y->index) - (x->index < y->index);
}

static int collect(void *ctx, const ma_event *e) {
  collector *c = ctx;
  unsigned ch = e->channel;
  if (ch >= 16 || c->count + 2 > c->capacity || e->ms > UINT32_MAX - e->gate)
    return 1;
  write_op op = {.ms = (uint32_t)e->ms, .index = (uint32_t)c->index++,
                 .channel = ch, .note = e->a};
  if (op.ms < c->origin && ((e->status >> 4) == 14 ||
      ((e->status >> 4) == 11 && e->a != 0 && e->a != 32)))
    return 0;
  switch (e->status >> 4) {
  case 8:
  case 9: {
    if (op.ms < c->origin)
      return 1;
    int drum = c->bank[ch] == 125 || (!c->bank[ch] && ch == 9);
    if (!e->b || !e->gate || e->a >= 128)
      return 1;
    if (drum && (e->a < 13 || e->a >= 92)) {
      unsigned id = e->a < 13 ? e->a : e->a - 79;
      if (id >= 32 || !(c->clips & (UINT32_C(1) << id))) {
        op.kind = CONTROL;
        break;
      }
      op.kind = STREAM;
    } else {
      op.kind = NOTE;
      if (drum) {
        if (e->a < 24 || e->a > 84)
          op.kind = CONTROL;
        unsigned type = 0, key = 0;
        if ((!c->bank[ch] || c->program[ch] != 1) &&
            ma2_percussion(e->a, &type, &key))
          op.wave = type != 0;
        op.hat = e->a == 42 || e->a == 44 || e->a == 46;
        unsigned kit = c->bank[ch] ? c->program[ch] : 0;
        if (kit < 11 && c->drums[kit][e->a]) {
          op.wave = c->drums[kit][e->a] - 1;
          /* A mixed FM/WT hat group needs an extra cross-engine cut
             that the single-pool gate allocator cannot represent. */
          if (op.hat && !op.wave && kit != 1)
            return 1;
        }
      } else if (c->bank[ch] == 124 && c->sub[ch] < 11) {
        unsigned type = c->custom[c->sub[ch]][c->program[ch]];
        op.wave = type & 1;
        if (type >= 2)
          op.filter = 1 + c->sub[ch] * 128 + c->program[ch];
      }
    }
    c->ops[c->count++] = op;
    op.ms += e->gate;
    op.kind = op.kind == STREAM ? STOP : GATE;
    break;
  }
  case 11:
    if (e->a == 0)
      c->msb[ch] = e->b;
    else if (e->a == 32)
      c->lsb[ch] = e->b;
    else if (e->a == 15 && e->b <= 24)
      return 0; /* bend range is consumed by later pitch writes */
    else if (e->a != 7 && e->a != 10 && e->a != 11 &&
             e->a != 100 && e->a != 101)
      return 1;
    op.kind = CONTROL;
    break;
  case 12:
    if (e->a >= 128)
      return 1;
    c->bank[ch] = c->msb[ch];
    c->sub[ch] = c->lsb[ch];
    c->program[ch] = e->a;
    op.kind = PROGRAM;
    break;
  case 14:
    op.kind = PITCH;
    break;
  case 15:
    if (e->status == 240) {
      const uint8_t *v = e->data;
      if (e->length < 7 || memcmp(v, "\x43\x79\x07\x7f", 4))
        return 1;
      if (!v[4])
        op.kind = LEVELS;
      else if (v[4] == 1 && e->length > 12 && v[5] == 124 &&
               v[6] < 11 && v[7] < 128 && v[9] < 4)
        c->custom[v[6]][v[7]] = v[9];
      else if (op.ms < c->origin && v[4] == 1 && e->length > 12 &&
               v[5] == 125 && v[6] == 0 && v[7] < 11 && v[8] < 128 && v[9] < 2)
        c->drums[v[7]][v[8]] = v[9] + 1;
      else if (op.ms < c->origin && v[4] == 13)
        break;
      else if (v[4] != 7 && v[4] != 3 && v[4] != 11)
        return 1;
    } else if (e->status == 255 && !e->a)
      op.kind = CONTROL;
    break;
  default:
    return 1;
  }
  /* Keep bank and patch state from the setup interval. Its traffic
     precedes the two packets primed at the playback origin. */
  if (op.ms >= c->origin)
    c->ops[c->count++] = op;
  return 0;
}

typedef struct {
  unsigned channel, key, order;
} held_key;

/* Only the set of assigned keys matters for byte counts. A gate for a
   stolen key emits nothing unless it must carry the tick's delay. */
static int assign(held_key *pool, unsigned limit, const write_op *op) {
  held_key *oldest = pool;
  for (unsigned i = 0; i < limit; i++) {
    held_key *v = pool + i;
    if (v->order && v->channel == op->channel &&
        (v->key == op->note || (op->kind == NOTE && op->hat &&
         (v->key == 42 || v->key == 44 || v->key == 46)))) {
      oldest = v;
      break;
    }
    if (v->order < oldest->order)
      oldest = v;
  }
  if (op->kind == GATE) {
    if (!oldest->order || oldest->channel != op->channel || oldest->key != op->note)
      return 0;
    oldest->order = 0;
  } else
    *oldest = (held_key){op->channel, op->note, op->index + 1};
  return 1;
}

ma5_event_delay *ma5_score_delays(const uint8_t *data, size_t size,
                                  uint32_t events, uint64_t end,
                                  uint32_t clips, int extended, uint32_t origin) {
  if (!events || events > 1000000 || !end)
    return NULL;
  size_t cap = 2 * (size_t)events;
  collector c = {.capacity = cap, .ops = calloc(cap, sizeof(write_op)), .clips = clips, .origin = origin};
  ma_score_info info;
  ma5_fifo_command *cmd = NULL;
  ma5_event_delay *result = NULL;
  if (!c.ops || ma_score_file(data, size, &info, collect, &c, NULL) ||
      c.index != events)
    goto done;
  qsort(c.ops, c.count, sizeof(write_op), compare_op);
  cmd = calloc(2 * c.count + 16, sizeof(*cmd));
  if (!cmd)
    goto done;
  size_t count = 0;
  held_key held[2][32] = {0};
  unsigned stream[2] = {0}, lane = 0;
  uint32_t last = origin, filter = 0;
  for (size_t i = 0; i < c.count && c.ops[i].ms < end;) {
    uint32_t ms = c.ops[i].ms;
    size_t first = count;
    write_op *pending[2] = {0};
    for (; i < c.count && c.ops[i].ms == ms; i++) {
      write_op *op = c.ops + i;
      unsigned bytes = 4, writes = 1;
      switch (op->kind) {
      case NONE:
        writes = 0;
        break;
      case PITCH:
        bytes = 5;
        break;
      case PROGRAM:
        writes = count == first;
        break;
      case LEVELS:
        if (count)
          goto done;
        writes = 16;
        break;
      case NOTE:
      case GATE:
        if (!assign(held[op->wave], ma5_slot_count(extended, op->wave), op))
          writes = count == first;
        if (op->kind == NOTE) {
          bytes = 13;
          /* The AL register block at 537 is 30 bytes including its
             address and delta. Later changes are part of the key-on. */
          if (op->filter && op->filter != filter) {
            if (!filter) {
              cmd[count++] = (ma5_fifo_command){ms, 0, 30, 0, 0, 0};
              last = ms;
            } else
              bytes += 30;
            filter = op->filter;
          }
        }
        break;
      case STREAM:
        if (stream[lane])
          lane ^= 1;
        stream[lane] = op->index + 1;
        pending[lane] = op;
        bytes = 34;
        break;
      case STOP:
        for (unsigned l = 0; l < 2; l++)
          if (stream[l] == op->index + 1) {
            pending[l] = op;
            stream[l] = 0;
            lane = l;
          }
        break;
      }
      for (unsigned k = 0; k < writes; k++) {
        unsigned length = bytes;
        for (uint32_t ticks = (ms - last) / 4; ticks >= 128; ticks >>= 7)
          length++;
        cmd[count++] = (ma5_fifo_command){ms, 0, length, 0, 0, 0};
        last = ms;
      }
      op->position = (uint32_t)count;
      if (op->kind == STREAM)
        op->setup = op->position;
    }
    /* Stream control latches at the end of the tick. A new trigger
       supersedes a pending stop on the same lane. */
    for (unsigned l = 0; l < 2; l++) {
      write_op *op = pending[l];
      if (op) {
        cmd[count++] = (ma5_fifo_command){ms, 0, 4, 0, 0, 0};
        op->position = (uint32_t)count;
      }
    }
  }
  if (!ma5_fifo_plan(cmd, count) || !cmd[count - 1].delay_ms)
    goto done;
  result = calloc(events, sizeof(*result));
  if (!result)
    goto done;
  for (size_t i = 0; i < c.count; i++) {
    write_op *op = c.ops + i;
    size_t pos = op->ms < end ? op->position : count;
    uint32_t delay = pos ? cmd[pos - 1].delay_ms : 0;
    if (op->kind == STOP || op->kind == GATE)
      result[op->index].off = delay;
    else if (op->kind == STREAM && op->setup) {
      uint32_t setup = cmd[op->setup - 1].delay_ms;
      result[op->index].on = setup;
      result[op->index].latch = delay - setup;
    } else
      result[op->index].on = delay;
  }
done:
  free(cmd);
  free(c.ops);
  return result;
}
