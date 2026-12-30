/* SSC-MA1 1.21 register/FIFO verifier. This is an in-memory test entry,
   not a decoder for MMMD, and it does not provide a hardware PCM oracle.
   Build with native/ma1.c (or libma2357.a). No driver or file I/O. */
#include "ma1.h"

enum { RATE340 = 48000, HEADER340 = 84, CAP340 = 65536, DEN340 = 8739 };
enum {
  WORDS340, RESTS340, NOTES340, TIES340, TICKS340,
  FRAMES340, PEAK340, BURST340, HELD340, STARTS340
};

static uint16_t word340(const uint8_t *p) {
  return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static int header340(ma1_fm *fm, const uint8_t *p) {
  /* SSC 00408983..00408c51: unused timbres and padding are zero. */
  if (word340(p) || word340(p + 66) != 0x3210 || p[68])
    return 0;
  for (unsigned i = 34; i < 66; ++i)
    if (p[i])
      return 0;
  for (unsigned i = 70; i < HEADER340; ++i)
    if (p[i])
      return 0;
  for (unsigned i = 0; i < 32; ++i)
    if (!ma1_fm_write(fm, 0x10 + i, word340(p + 2 + 2 * i)))
      return 0;
  return ma1_fm_write(fm, 0x30, word340(p + 66)) &&
         ma1_fm_write(fm, 0x31, word340(p + 68));
}

static int inspect340(ma1_bank bank, const uint8_t *stream, uint32_t words,
                      uint32_t info[10]) {
  uint32_t at = 0, end[4] = {0}, burst = 0, held = 0;
  ma1_event event = {0};
  /* At most 32726 words. Each TI and each finite TK is at most 48
     ticks, so even the final gate endpoint fits well within uint32_t. */
  for (uint32_t i = 0; i < words; ++i) {
    if (!ma1_execute(&bank, word340(stream + 2 * i), &event))
      return 0;
    if (++burst > info[BURST340])
      info[BURST340] = burst;
    if (event.rest) {
      ++info[RESTS340];
    } else {
      ++info[NOTES340];
      uint32_t bit = UINT32_C(1) << event.part;
      /* Continue both explicit ties and still-open finite gates.
         Expiry at this tick precedes the next note in the same part. */
      if (!(held & bit) && end[event.part] <= at)
        ++info[STARTS340];
      if (event.tie) {
        ++info[TIES340];
        held |= bit;
      } else {
        held &= ~bit;
      }
      end[event.part] = at + event.gate;
    }
    at += event.interval;
    if (event.interval)
      burst = 0;
  }
  if (!event.interval)
    ++at;
  for (unsigned j = 0; j < 4; ++j)
    if (end[j] > at)
      at = end[j];
  info[WORDS340] = words;
  info[TICKS340] = at;
  info[HELD340] = held;
  return 1;
}

/* End the stream at a tick boundary. MA1 dispatches the event on the
   first frame on or after that boundary. Never round individual ticks. */
static uint64_t frame340(uint32_t ticks, uint64_t step) {
  return (ticks * step + DEN340 - 1) / DEN340;
}

/* info: words, rests, notes, ties, ticks, frames, peak, longest_same_tick,
   held_at_end (4-bit part mask), starts. NULL sink still renders and meters.
   Return 1 only after a complete render. On rejection, info[7] > 32
   identifies a valid word sequence too wide for one hardware FIFO tick.
   A rest-only input can succeed with zero notes and a zero peak. */
int ssc340(const uint8_t *p, size_t size, ma1_sink sink, void *ctx,
           uint32_t info[10]) {
  if (!info)
    return 0;
  for (unsigned j = 0; j < 10; ++j)
    info[j] = 0;
  if (!p || size <= HEADER340 || size > CAP340 || size % 2)
    return 0;
  ma1_fm fm = {0};
  if (!header340(&fm, p))
    return 0;
  const uint8_t *stream = p + HEADER340;
  uint32_t words = (uint32_t)((size - HEADER340) / 2);
  uint32_t result[10] = {0};
  if (!inspect340(fm.seq.bank, stream, words, result))
    return 0;
  if (result[BURST340] > 32) {
    for (unsigned j = 0; j < 10; ++j)
      info[j] = result[j];
    return 0;
  }
  /* 48000 * (TT+1) * 5 <= 61440000. The tick/frame product is below
     2^47 at the SSC byte limit. Check the public 32-bit frame field. */
  uint64_t step = (uint64_t)RATE340 * ma1_tick_numerator(&fm.seq);
  uint64_t total = frame340(result[TICKS340], step);
  if (!total || total > UINT32_MAX || !ma1_fm_write(&fm, 0x32, 1))
    return 0;
  uint32_t next = 0, done = 0;
  int16_t buf[512];
  for (uint32_t tick = 0; tick < result[TICKS340]; ++tick) {
    /* Fill before each dispatch. Even a 32-word simultaneous group
       which began near the old tail then fits without a spurious gap. */
    while (next < words && fm.seq.count < 32) {
      if (!ma1_fm_write(&fm, 0, word340(stream + 2 * next)))
        return 0;
      ++next;
    }
    uint32_t stop = (uint32_t)frame340(tick + 1, step);
    while (done < stop) {
      unsigned n = stop - done > 512 ? 512u : (unsigned)(stop - done);
      if (!ma1_render(&fm, RATE340, buf, n))
        return 0;
      for (unsigned i = 0; i < n; ++i) {
        int32_t s = buf[i];
        uint32_t level = (uint32_t)(s < 0 ? -s : s);
        if (level > result[PEAK340])
          result[PEAK340] = level;
      }
      if (sink && !sink(ctx, buf, n))
        return 0;
      done += n;
    }
  }
  /* No extra frame or forced release. Advance just the sequencer to
     the right endpoint, where finite gates ending there have expired. */
  ma1_tick_events end;
  if (done != total || next != words || fm.seq.count ||
      !ma1_tick(&fm.seq, &end) || end.count || fm.seq.wait ||
      fm.seq.held != result[HELD340])
    return 0;
  result[FRAMES340] = done;
  for (unsigned j = 0; j < 10; ++j)
    info[j] = result[j];
  return 1;
}
