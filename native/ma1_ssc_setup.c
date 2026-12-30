/* SSC-MA1 1.21, HPS score setup and timbre selection only. */
#include "ma1_ssc_setup.h"
#include "ma1_ssc_voice.h"
#include <string.h>

typedef struct {
    const uint8_t *p;
    size_t n;
} span;

typedef struct {
    const uint8_t *voice[8];
    uint8_t tempo;
    span sequence;
    size_t start, stop;
    uint64_t begin, end;
} score;

typedef struct {
    unsigned active, low, high, pc, bank, volume;
    int octave;
} part;

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8 | p[3];
}

static int crc_ok(const uint8_t *p, size_t n) {
    uint16_t crc = 0xffff;
    while (n--) {
        crc ^= (uint16_t)*p++ << 8;
        for (int b = 0; b < 8; ++b)
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    }
    return crc == 0x1d0f;
}

static int chunk(span *src, const uint8_t **tag, span *dst) {
    if (src->n < 8)
        return 0;
    size_t n = be32(src->p + 4);
    if (n > src->n - 8)
        return 0;
    *tag = src->p;
    *dst = (span){src->p + 8, n};
    src->p += 8 + n;
    src->n -= 8 + n;
    return 1;
}

static int tones(score *s, span src) {
    while (src.n) {
        if (src.n < 3 || src.p[0] != 255 || src.p[1] != 240)
            return 0;
        size_t n = src.p[2];
        const uint8_t *v = src.p + 3;
        if (n > src.n - 3 || n < 5 || v[0] != 67 || v[1] != 2 || v[n-1] != 247)
            return 0;
        if (n == 19 && v[2] < 8) {
            /* 00407cf5 keeps the first definition of each numbered slot. */
            if (!s->voice[v[2]])
                s->voice[v[2]] = v;
        } else if (n == 5 && v[2] == 128)
            s->tempo = v[3];
        else
            return 0;
        src.p += 3 + n;
        src.n -= 3 + n;
    }
    return 1;
}

static int markers(score *s, span src) {
    while (src.n) {
        const uint8_t *p = src.p;
        size_t n;
        if (src.n >= 7 && (!memcmp(p, "st:", 3) || !memcmp(p, "sp:", 3))) {
            uint32_t at = be32(p + 3);
            if (p[1] == 't')
                s->start = at;
            else
                s->stop = at == UINT32_MAX ? SIZE_MAX : (size_t)at;
            n = src.n == 7 ? 7 : 8;
        } else if (src.n >= 12 && p[0] == 'P' && p[2] == ':' && memchr("ABEIKSR", p[1], 7))
            n = 12;
        else
            return 0;
        src.p += n;
        src.n -= n;
    }
    return 1;
}

static int parse(score *s, const uint8_t *data, size_t size) {
    span file = {data, size}, body, track = {0}, item;
    const uint8_t *tag;
    if (!chunk(&file, &tag, &body) || memcmp(tag, "MMMD", 4) || body.n < 2 ||
        !crc_ok(data, size - file.n) || (file.n && file.n != 2))
        return 0;
    body.n -= 2;
    while (body.n) {
        if (!chunk(&body, &tag, &item))
            return 0;
        if (!memcmp(tag, "MTR\0", 4)) {
            if (track.p)
                return 0;
            track = item;
        } else if (memcmp(tag, "CNTI", 4) && memcmp(tag, "OPDA", 4) &&
                   memcmp(tag, "ATR\0", 4) &&
                   (memcmp(tag, "MTR", 3) || tag[3] < 1 || tag[3] > 4))
            return 0;
    }
    if (track.n < 6 || track.p[0] || track.p[1])
        return 0;
    for (unsigned i = 2; i < 4; ++i)
        if (track.p[i] > 3 && (track.p[i] < 16 || track.p[i] > 19))
            return 0;
    track.p += 6;
    track.n -= 6;
    while (track.n) {
        if (!chunk(&track, &tag, &item))
            return 0;
        if (!memcmp(tag, "Mtsu", 4)) {
            if (!tones(s, item))
                return 0;
        } else if (!memcmp(tag, "MspI", 4)) {
            if (!markers(s, item))
                return 0;
        } else if (!memcmp(tag, "Mtsq", 4) && !s->sequence.p)
            s->sequence = item;
        else
            return 0;
    }
    return s->sequence.n > 0;
}

static int get(span *src, unsigned *value) {
    if (!src->n)
        return 0;
    *value = *src->p++;
    --src->n;
    return 1;
}

static int delta(span *src, unsigned *value) {
    unsigned a;
    if (!get(src, &a))
        return 0;
    if (a < 128) {
        *value = a;
        return 1;
    }
    unsigned b;
    if (!get(src, &b) || b >= 128)
        return 0;
    *value = (a - 127) * 128 + b;
    return 1;
}

/* First resolve the byte-offset markers and identify all parts with note
   commands. The second pass measures their pitch ranges inside [st,sp).
   Tick units cancel when comparing times within a single track. */
static int scan(score *s, part parts[4], int measure) {
    span src = s->sequence;
    uint64_t now = 0;
    while (src.n) {
        size_t at = s->sequence.n - src.n;
        if (!measure) {
            if (at == s->start)
                s->begin = now;
            if (at == s->stop)
                s->end = now;
        }
        unsigned dt, op, value;
        if (!delta(&src, &dt) || !get(&src, &op))
            return 0;
        now += dt;
        if (op == 255) {
            if (!get(&src, &value))
                return 0;
            if (value == 240) {
                if (!get(&src, &value) || value > src.n)
                    return 0;
                src.p += value;
                src.n -= value;
            } else if (value)
                return 0;
        } else if (!op) {
            unsigned code;
            if (!get(&src, &code))
                return 0;
            if (!code) {
                if (!get(&src, &value))
                    return 0;
                if (!dt && !value)
                    break;
                continue;
            }
            unsigned cmd = code & 63;
            if (cmd < 48)
                continue;
            if (!get(&src, &value))
                return 0;
            if (!measure)
                continue;
            /* 00408515..004085f2 latch these three controls independently.
               The octave command is a live signed-magnitude displacement. */
            part *p = &parts[code >> 6];
            if (cmd == 48 && p->pc == 255)
                p->pc = value;
            else if (cmd == 49 && p->bank == 255)
                p->bank = value;
            else if (cmd == 55 && p->volume == 255)
                p->volume = value;
            else if (cmd == 50)
                p->octave = (int)(value & 127) * (value & 128 ? -12 : 12);
        } else {
            if (!delta(&src, &value))
                return 0;
            part *p = &parts[op >> 6];
            p->active = 1;
            if (!measure || !value || now < s->begin || now >= s->end)
                continue;
            int key = p->octave + 36 + 12 * (int)((op >> 4) & 3) + (int)(op & 15);
            if (key < 0 || key > 127)
                return 0;
            if ((unsigned)key < p->low)
                p->low = (unsigned)key;
            if ((unsigned)key > p->high)
                p->high = (unsigned)key;
        }
    }
    return 1;
}

static int resolve(const score *s, const part *p, const uint8_t *bank,
                   int *shift, uint8_t *operators) {
    /* SSC 00408b82, carrier TL in 0.75 dB units. */
    static const uint8_t attenuation[128] = {
        63,63,63,63,63,63,63,63,63,61,58,56,54,52,51,49,
        48,46,45,44,43,42,41,40,39,38,37,36,35,34,33,33,
        32,31,31,30,29,29,28,27,27,26,26,25,25,24,24,23,
        23,22,22,21,21,20,20,19,19,19,18,18,17,17,17,16,
        16,16,15,15,14,14,14,13,13,13,13,12,12,12,11,11,
        11,10,10,10,10, 9, 9, 9, 8, 8, 8, 8, 7, 7, 7, 7,
         6, 6, 6, 6, 6, 5, 5, 5, 5, 4, 4, 4, 4, 4, 3, 3,
         3, 3, 3, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 0, 0, 0};
    unsigned pc = p->pc == 255 ? 0 : p->pc;
    unsigned variant = p->bank == 255 ? 0 : p->bank;
    if (pc >= 128 || variant >= 128 || (p->volume != 255 && p->volume >= 128))
        return 0;
    unsigned tl = p->volume == 255 ? 255 : attenuation[p->volume];
    const uint8_t *record = NULL;
    uint8_t local[13];
    /* 0040ab4c searches the numbered slots in ascending order. */
    for (unsigned i = 0; i < 8; ++i) {
        const uint8_t *v = s->voice[i];
        if (v && v[3] == variant && v[4] == pc) {
            memcpy(local, v + 6, 12);
            local[12] = v[5];
            record = local;
            break;
        }
    }
    if (!record && bank)
        record = bank + 13 * pc;
    if (!record)
        return 0;
    /* No gated note inside the window gives zero overlap in every octave. */
    unsigned lo = p->low > p->high ? 0 : p->low;
    return ma1_ssc_voice(record, lo, p->high, tl, shift, operators);
}

int ma1_ssc_setup(const uint8_t *data, size_t size,
                  const uint8_t *bank, size_t bank_size,
                  uint8_t out[84], int shifts[4]) {
    if (!data || !out || !shifts || (bank ? bank_size != 128 * 13 : bank_size != 0))
        return 0;
    score s = {.tempo = 30, .stop = SIZE_MAX, .end = UINT64_MAX};
    part parts[4] = {0};
    for (unsigned i = 0; i < 4; ++i)
        parts[i].low = parts[i].pc = parts[i].bank = parts[i].volume = 255;
    if (!parse(&s, data, size) || !scan(&s, parts, 0) || !scan(&s, parts, 1))
        return 0;
    uint8_t header[84] = {0};
    int changes[4] = {0};
    unsigned count = 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (parts[i].active) {
            if (!resolve(&s, &parts[i], bank, &changes[count], header + 2 + count * 8))
                return 0;
            ++count;
        }
    }
    if (!count)
        return 0;
    /* 00408a30 maps unused output slots back to part zero. */
    for (unsigned i = count; i < 4; ++i)
        memcpy(header + 2 + i * 8, header + 2, 8);
    header[66] = 0x32;
    header[67] = 0x10;
    header[69] = s.tempo;
    memcpy(out, header, sizeof header);
    memcpy(shifts, changes, sizeof changes);
    return 1;
}
