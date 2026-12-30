#include "ma_score.h"
#include <string.h>

typedef struct {
  const uint8_t *p, *end;
} cursor;
static int get(cursor *s) { return s->p == s->end ? -1 : *s->p++; }
/* M5_EmuSmw5 0xd87b0 stops the sequence on a value over 21 bits.
   Keep the parser's explicit error for invalid input. A leading zero
   group is legal within the four-byte limit. */
static int vlq(cursor *s, int ma5_sequence) {
  int x = 0;
  for (int i = 0; i < 4; i++) {
    int b = get(s);
    if (b < 0)
      return -1;
    x = x * 128 + (b & 127);
    if (b < 128)
      return ma5_sequence && x > 0x1fffff ? -1 : x;
  }
  return -1;
}
static int unit(unsigned code) {
  static const int ms[] = {1, 2, 4, 5, 10, 20, 40, 50};
  return code & ~19u ? 0 : ms[(code & 3) + ((code & 16) ? 4 : 0)];
}
static uint32_t be32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | p[2] << 8 | p[3];
}
int ma_score(const uint8_t *body, size_t bytes, ma_score_info *info,
             ma_emit emit, void *context) {
  memset(info, 0, sizeof *info);
  if (!body || bytes < 20 || bytes > UINT32_MAX)
    return -1;
  info->format = body[0];
  unsigned h = body[0] == 3 ? 36 : 20;
  unsigned tick = unit(body[2]), gate = unit(body[3]);
  if ((body[0] != 2 && body[0] != 3) || body[1] || !tick || !gate || bytes < h)
    return -2;
  int sequence = 0;
  uint8_t vel[32];
  memset(vel, 64, sizeof vel);
  for (size_t pos = h; pos < bytes;) {
    info->offset = (uint32_t)pos;
    if (bytes - pos < 8)
      return -3;
    const uint8_t *tag = body + pos;
    uint32_t size = be32(tag + 4);
    pos += 8;
    if (size > bytes - pos)
      return -3;
    cursor s = {body + pos, body + pos + size};
    pos += size;
    int setup = !memcmp(tag, "Mtsu", 4);
    if (!memcmp(tag, "Mtsp", 4))
      info->stream++;
    if (!setup && memcmp(tag, "Mtsq", 4))
      continue;
    if (!setup && sequence++)
      return -4;
    int ma5_sequence = !setup && body[0] == 2;
    while (s.p < s.end) {
      info->offset = (uint32_t)(s.p - body);
      int dt = setup ? 0 : vlq(&s, ma5_sequence), st = get(&s);
      if (dt < 0 || st < 0 || (setup && st != 240))
        return -5;
      info->ms += (uint64_t)dt * tick;
      ma_event e = {
          .ms = info->ms, .offset = info->offset, .status = st, .setup = setup};
      if (st == 240) {
        int n = vlq(&s, ma5_sequence);
        if (n < 1 || n > s.end - s.p || s.p[n - 1] != 247)
          return -6;
        e.data = s.p;
        e.length = n;
        if (n >= 6 && s.p[0] == 67 && s.p[1] == 121 && s.p[3] == 127)
          info->sysex[s.p[4]]++;
        s.p += n;
        if (setup)
          info->setup++;
        else
          info->exclusive++;
      } else if (st == 255) {
        int t = get(&s);
        if (t == 47 && get(&s) == 0)
          info->end = 1;
        else if (t != 0)
          return -7;
        e.a = t;
      } else {
        if (st < 128 && body[0] != 3)
          return -8;
        e.channel = (st & 15) + (st < 128 ? 16 : 0);
        e.status = st | 128;
        int a = get(&s);
        if (a < 0 || a >= 128)
          return -9;
        e.a = a;
        switch (e.status >> 4) {
        case 8:
        case 9: {
          if (e.status >= 144) {
            int v = get(&s);
            if (v < 0 || v > 127)
              return -10;
            vel[e.channel] = v;
          }
          e.b = vel[e.channel];
          int n = vlq(&s, ma5_sequence);
          if (n < 0 || (uint64_t)n * gate > UINT32_MAX)
            return -11;
          e.gate = n * gate;
          info->notes++;
          info->channels |= 1u << e.channel;
          break;
        }
        case 11:
        case 14: {
          int v = get(&s);
          if (v < 0 || v > 127)
            return -12;
          e.b = v;
          if (e.status < 192) {
            info->controllers[a]++;
            if (body[0] == 2 && a == 121 && !v)
              vel[e.channel] = 100;
          }
          break;
        }
        case 13:
        case 12:
          break;
        default:
          return -13;
        }
      }
      info->events++;
      if (emit && emit(context, &e))
        return 1;
      if (!setup && info->end) {
        if (s.p != s.end)
          return -14;
        break;
      }
    }
  }
  return sequence && info->end ? 0 : -15;
}

int ma_score_file(const uint8_t *data, size_t bytes, ma_score_info *info,
                  ma_emit emit, void *context, int *crc_ok) {
  if (crc_ok)
    *crc_ok = 0;
  memset(info, 0, sizeof *info);
  if (!data || bytes < 10 || memcmp(data, "MMMD", 4))
    return -16;
  size_t n = be32(data + 4);
  if (n < 2 || n > bytes - 8)
    return -16;
  n += 8;
  if (n != bytes && !(bytes - n == 1 && data[n] == 255) &&
      !(bytes - n == 2 && data[n] == 29 && data[n + 1] == 15))
    return -16;
  if (crc_ok) {
    uint16_t crc = 65535;
    for (size_t i = 0; i < n - 2; i++) {
      crc ^= (uint16_t)data[i] << 8;
      for (int j = 0; j < 8; j++)
        crc = (uint16_t)((crc << 1) ^ ((crc & 32768) ? 0x1021 : 0));
    }
    *crc_ok =
        (unsigned)(crc ^ 65535u) == (unsigned)(data[n - 2] * 256 + data[n - 1]);
  }
  const uint8_t *track = NULL;
  size_t len = 0;
  for (size_t pos = 8; pos < n - 2;) {
    if (n - 2 - pos < 8)
      return -17;
    size_t size = be32(data + pos + 4);
    if (size > n - 2 - pos - 8)
      return -17;
    if (!memcmp(data + pos, "MTR", 3)) {
      if (track)
        return -18;
      track = data + pos + 8;
      len = size;
    }
    pos += 8 + size;
  }
  if (!track)
    return -19;
  return ma_score(track, len, info, emit, context);
}

/* Optional OPDA/Pro05 cue pair, in the track's duration timebase.
   Fall back to the full score if the record is ambiguous or malformed. */
int ma5_score_window(const uint8_t *data, size_t bytes, uint64_t duration,
                     uint64_t *start, uint64_t *stop) {
  if (!start || !stop)
    return 0;
  *start = 0;
  *stop = duration;
  if (!data || bytes < 10 || memcmp(data, "MMMD", 4))
    return 0;
  size_t size = be32(data + 4);
  if (size < 2 || size > bytes - 8)
    return 0;
  const uint8_t *cue = NULL;
  unsigned tick = 0;
  for (size_t pos = 8; pos < size + 6;) {
    if (size + 6 - pos < 8)
      return 0;
    size_t len = be32(data + pos + 4);
    const uint8_t *tag = data + pos;
    pos += 8;
    if (len > size + 6 - pos)
      return 0;
    if (!memcmp(tag, "MTR", 3)) {
      if (tick || len < 20 || data[pos] != 2)
        return 0;
      tick = unit(data[pos + 2]);
      if (!tick)
        return 0;
    }
    if (!memcmp(tag, "OPDA", 4)) {
      size_t end = pos + len;
      for (size_t i = pos; i < end;) {
        if (end - i < 8)
          return 0;
        size_t n = be32(data + i + 4);
        if (n > end - i - 8)
          return 0;
        if (!memcmp(data + i, "Pro\x05", 4)) {
          if (cue || n != 12 || be32(data + i + 8) != 0)
            return 0;
          cue = data + i + 12;
        }
        i += 8 + n;
      }
    }
    pos += len;
  }
  if (!cue || !tick)
    return 0;
  uint64_t first = (uint64_t)be32(cue) * tick,
           last = (uint64_t)be32(cue + 4) * tick;
  if (first >= last || last > duration)
    return 0;
  *start = first;
  *stop = last;
  return 1;
}
