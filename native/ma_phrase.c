#include "ma_phrase.h"

#include <string.h>

/* MA3 RVAs. MA2 uses the same Phrase chunk tags and length unit. */
static uint32_t big32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
         (uint32_t)p[2] << 8 | p[3];
}

static uint16_t phrase_crc(const uint8_t *p, size_t n) {
  uint32_t c = 0xffff;
  for (size_t i = 0; i < n; ++i) {
    c ^= (uint32_t)p[i] << 8;
    for (int j = 0; j < 8; ++j)
      c = ((c << 1) ^ ((c & 0x8000) ? 0x1021u : 0u)) & 0xffff;
  }
  return (uint16_t)~c;
}

static int take_chunk(ma_phrase_span *s, ma_phrase_span *body) {
  if (s->size < 8)
    return 0;
  size_t n = big32(s->data + 4);
  if (n > s->size - 8)
    return 0;
  body->data = s->data + 8;
  body->size = n;
  s->data += 8 + n;
  s->size -= 8 + n;
  return 1;
}

/* 06360 uses the sum of delta times, independent of the final gate.
   In two-byte fields the second byte contributes all eight bits. */
static int length_scan(ma_phrase *phrase, ma_phrase_span sequ) {
  size_t pos = 0;
  uint32_t ticks = 0, events = 0;
  const uint8_t *s = sequ.data;
  while (pos < sequ.size) {
    if (sequ.size - pos < 3)
      return 0;
    uint32_t delay = s[pos++];
    if (delay & 0x80)
      delay = ((delay & 0x7f) + 1) * 128 + s[pos++];
    if (sequ.size - pos < 2 || delay > INT32_MAX / 20u - ticks)
      return 0;
    ticks += delay;
    ++events;
    unsigned status = s[pos++], value = s[pos++];
    if (status == 0xff) {
      if (value == 0xf0) {
        if (pos == sequ.size)
          return 0;
        size_t n = s[pos++];
        if (n > sequ.size - pos)
          return 0;
        pos += n;
      }
    } else if (!status ? (value & 0x30) == 0x30 : (value & 0x80) != 0) {
      if (pos == sequ.size)
        return 0;
      ++pos;
    }
  }
  if (ticks < 2)
    return 0;
  phrase->sequ = sequ;
  phrase->ticks = ticks;
  phrase->length_ms = ticks * 20;
  phrase->event_count = events;
  return 1;
}

/* 06050..06353. Only recognized voice entries consume a position. An
   unrecognized EXVO still occupies its position as preset zero. */
static int voices(ma_phrase *phrase, ma_phrase_span voic) {
  phrase->voic = voic;
  for (unsigned i = 0; i < 4; ++i)
    phrase->voice[i] = (ma_phrase_voice){0};
  unsigned count = 0;
  while (voic.size > 8) {
    const uint8_t *tag = voic.data;
    ma_phrase_span item;
    if (!take_chunk(&voic, &item))
      return 0;
    if (count >= 4)
      continue;
    const uint8_t *p = item.data;
    if (memcmp(tag, "DEVO", 4) == 0) {
      if (item.size)
        phrase->voice[count].program = p[0] & 127;
      ++count;
    } else if (memcmp(tag, "EXVO", 4) == 0) {
      unsigned index = count++;
      if (item.size < 21)
        continue;
      unsigned length = p[2];
      if (length > item.size - 3)
        return 0;
      if (p[0] != 0xff || p[1] != 0xf0 || p[3] != 0x43 ||
          p[length + 2] != 0xf7)
        continue;
      ma_phrase_voice *v = phrase->voice + index;
      if (p[4] == 3 && (length == 18 || length == 28)) {
        v->kind = 1;
        v->data = p + 5;
        v->size = (uint8_t)(length - 3);
      } else if (p[4] == 4 && p[5] == 1 && (length == 20 || length == 34)) {
        v->kind = 2;
        v->data = p + 6;
        v->size = (uint8_t)(length - 4);
      } else {
        continue;
      }
      v->bank = (uint8_t)(phrase->slot + 1);
      v->program = (uint8_t)index;
    }
  }
  return 1;
}

/* 05e70 skips unknown subchunks and keeps the last INFO/VOIC/SEQU.
   The original loop only enters with a header plus at least one byte. */
static int group(ma_phrase *phrase, ma_phrase_span body, int check) {
  if (body.size < 2 || (check && (body.data[0] != 1 || body.data[1] != 20)))
    return 0;
  body.data += 2;
  body.size -= 2;
  while (body.size > 8) {
    const uint8_t *tag = body.data;
    ma_phrase_span item;
    if (!take_chunk(&body, &item))
      return 0;
    if (!memcmp(tag, "INFO", 4))
      phrase->info = item;
    else if (!memcmp(tag, "VOIC", 4)) {
      if (!voices(phrase, item))
        return 0;
    } else if (!memcmp(tag, "SEQU", 4) && !length_scan(phrase, item)) {
      return 0;
    }
  }
  return phrase->ticks >= 2;
}

int ma_phrase_load(const uint8_t *data, size_t size, unsigned slot, int check,
                   ma_phrase *out) {
  /* 05bf0, 05ca0, 05d40, 05df0. SetData(0) still requires exact
     container length and the two CRC bytes at the end of MMMD. */
  if (!data || !out || slot >= 4 || size < 25 || size > UINT32_MAX ||
      memcmp(data, "MMMD", 4) || big32(data + 4) != size - 8)
    return -1;
  if (check && phrase_crc(data, size - 2) !=
                   ((uint32_t)data[size - 2] << 8 | data[size - 1]))
    return -1;
  ma_phrase phrase = {0};
  ma_phrase_span top = {data + 8, size - 10}, cnti;
  if (memcmp(top.data, "CNTI", 4) || !take_chunk(&top, &cnti) || cnti.size < 5)
    return -1;
  phrase.slot = (uint8_t)slot;
  memcpy(phrase.cnti, cnti.data, 5);
  if (check && (phrase.cnti[0] || phrase.cnti[1] != 0xf0))
    return -1;
  /* 05ca0 stores only the low word of the variable contents length. */
  size_t n = (cnti.size - 5) & 0xffff;
  phrase.contents = (ma_phrase_span){cnti.data + 5, n};
  top.data = phrase.contents.data + n;
  top.size += cnti.size - 5 - n;
  if (top.size >= 8 && !memcmp(top.data, "OPDA", 4) &&
      !take_chunk(&top, &phrase.opda))
    return -1;
  while (top.size > 8) {
    const uint8_t *tag = top.data;
    ma_phrase_span body;
    if (!take_chunk(&top, &body))
      return -1;
    if (!memcmp(tag, "MMMG", 4)) {
      if (!group(&phrase, body, check))
        return -1;
      *out = phrase;
      return 0;
    }
  }
  return -1;
}

size_t ma_phrase_patch(const ma_phrase_voice *v, uint8_t out[30]) {
  if (!v || !out || !v->bank || !v->data)
    return 0;
  const uint8_t *p = v->data;
  if (v->kind == 2 && (v->size == 16 || v->size == 30)) {
    /* 13a80 removes bit 3 from the first byte of each operator. */
    memmove(out, p, v->size);
    for (unsigned j = 2; j < v->size; j += 7)
      out[j] &= 0xf7;
    return v->size;
  }
  if (v->kind != 1 || (v->size != 15 && v->size != 25))
    return 0;
  /* 13bd0 expands the compact five-byte operators independently. */
  unsigned control = p[3];
  unsigned count = (v->size == 25 && (control & 6)) ? 4 : 2;
  uint8_t converted[30];
  converted[0] = (uint8_t)(0x80 | (p[4] & 3));
  converted[1] = (uint8_t)(control & 0xc7);
  for (unsigned j = 0; j < count; ++j) {
    const uint8_t *s = p + 5 + j * 5;
    uint8_t *d = converted + 2 + j * 7;
    d[0] = (uint8_t)(((s[0] & 4) ? 0 : (s[1] & 0xf0)) | (s[0] & 1) | 4);
    d[1] = (uint8_t)((s[0] & 2) ? (0x40 | (s[1] & 15)) : s[1]);
    d[2] = s[2];
    d[3] = s[3];
    d[4] = (uint8_t)(((s[4] & 0x38) << 1) | ((s[4] >> 6) << 1) |
                     ((s[0] >> 3) & 1));
    d[5] = s[0] & 0xf0;
    d[6] = (uint8_t)(((s[4] & 7) << 3) | (j ? 0 : ((control >> 3) & 7)));
  }
  size_t length = 2 + count * 7;
  memcpy(out, converted, length);
  return length;
}
