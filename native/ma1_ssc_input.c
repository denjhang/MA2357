/* MMMD to the arguments of SSC-MA1 1.21's 004097fa, not chip PCM.
   Link this file and ma1_ssc_voice.c. Keep the pinned setup implementation
   shared without requiring or shadowing an external ma1_ssc_setup symbol. */
#include "ma1_ssc_input.h"
#define ma1_ssc_setup ma1_ssc_input_setup
#include "ma1_ssc_setup.c"
#undef ma1_ssc_setup

typedef struct {
    span seq;
    uint32_t start, stop, floor_ms, ceiling_ms;
    uint8_t duration_unit, gate_unit, compact[4];
    int ceiling_set;
} input_track;

/* Setup has validated the container. Retain the timing fields that it
   does not expose, including the distinction between absent and zero. */
static int metadata(span file, input_track *t, ma1_ssc_scheduler *s) {
    static const uint8_t unit[20] = {
        [0]=1, [1]=2, [2]=4, [3]=5, [16]=10, [17]=20, [18]=40, [19]=50
    };
    span body, track = {0}, item;
    const uint8_t *tag;
    if (!chunk(&file, &tag, &body) || body.n < 2)
        return 0;
    body.n -= 2;
    while (body.n) {
        if (!chunk(&body, &tag, &item))
            return 0;
        if (!memcmp(tag, "MTR\0", 4))
            track = item;
    }
    if (track.n < 6 || track.p[2] >= sizeof unit || track.p[3] >= sizeof unit)
        return 0;
    t->duration_unit = unit[track.p[2]];
    t->gate_unit = unit[track.p[3]];
    track.p += 6;
    track.n -= 6;
    while (track.n) {
        if (!chunk(&track, &tag, &item))
            return 0;
        if (!memcmp(tag, "Mtsq", 4))
            t->seq = item;
        else if (!memcmp(tag, "Mtsu", 4)) {
            while (item.n) {
                if (item.n < 3 || item.p[2] > item.n - 3)
                    return 0;
                size_t n = 3u + item.p[2];
                if (n == 8 && item.p[5] == 128)
                    s->explicit_tempo = 1;
                item.p += n;
                item.n -= n;
            }
        } else if (!memcmp(tag, "MspI", 4)) {
            while (item.n) {
                size_t n = item.p[0] == 'P' ? 12 : item.n == 7 ? 7 : 8;
                if (n > item.n)
                    return 0;
                if (item.p[0] == 's') {
                    if (item.p[1] == 't') {
                        s->has_start = 1;
                        t->start = be32(item.p + 3);
                    } else {
                        s->has_stop = 1;
                        t->stop = be32(item.p + 3);
                    }
                }
                item.p += n;
                item.n -= n;
            }
        }
    }
    return t->seq.n && t->duration_unit && t->gate_unit;
}

enum input_kind { OTHER, END, OCTAVE, CC1, NOTE };
typedef struct {
    enum input_kind kind;
    unsigned channel, op, value;
} input_record;

/* 004091e2..004097f6. Consume all deltas, including those belonging to
   events filtered out later. Running time and gate are in different units. */
static int record(span *src, unsigned unit, uint32_t *now, input_record *r) {
    unsigned dt, op, code, arg;
    if (!delta(src, &dt) || !get(src, &op) || dt > (UINT32_MAX - *now) / unit)
        return 0;
    *now += dt * unit;
    r->kind = OTHER;
    if (op == 255) {
        if (!get(src, &code))
            return 0;
        if (code == 240) {
            if (!get(src, &arg) || arg > src->n)
                return 0;
            src->p += arg;
            src->n -= arg;
        } else if (code)
            return 0;
    } else if (!op) {
        if (!get(src, &code))
            return 0;
        if (!code) {
            if (!get(src, &arg))
                return 0;
            if (!dt && !arg)
                r->kind = END;
        } else if ((code & 63) >= 48) {
            if (!get(src, &arg))
                return 0;
            r->channel = code >> 6;
            r->value = arg;
            if ((code & 63) == 50)
                r->kind = OCTAVE;
            if ((code & 63) == 51)
                r->kind = CC1;
        }
    } else {
        if (!delta(src, &r->value))
            return 0;
        r->kind = NOTE;
        r->channel = op >> 6;
        r->op = op;
    }
    return 1;
}

static int prepare(input_track *t, ma1_ssc_scheduler *s) {
    span src = t->seq;
    uint32_t now = 0;
    int start_seen = 0, stop_seen = 0;
    unsigned used = 0;
    while (src.n) {
        size_t pos = t->seq.n - src.n;
        /* Global cues round forward to a record boundary (004075ac).
           A cue beyond the final record keeps its flag and zero time.
           Per-track filtering (0040765c) requires exact byte equality. */
        if (s->has_start && !start_seen && pos >= t->start) {
            start_seen = 1;
            s->start_ms = now;
            if (pos == t->start)
                t->floor_ms = now;
        }
        if (s->has_stop && !stop_seen && pos >= t->stop) {
            stop_seen = 1;
            s->stop_ms = now;
            if (pos == t->stop) {
                t->ceiling_set = 1;
                t->ceiling_ms = now;
            }
        }
        input_record r;
        if (!record(&src, t->duration_unit, &now, &r))
            return 0;
        if (r.kind == END)
            break;
        if (r.kind == NOTE)
            used |= 1u << r.channel;
    }
    /* 0040add1: the mapping includes zero-gate and out-of-window parts. */
    for (unsigned i = 0; i < 4; ++i) {
        t->compact[i] = used & (1u << i) ? s->parts++ : 255;
        s->part[i].state = 3;
    }
    s->first = 1;
    s->previous = -1;
    return s->parts != 0;
}

int ma1_ssc_input(const uint8_t *data, size_t size,
                  const uint8_t *bank, size_t bank_size,
                  ma1_ssc_input_info *info, ma1_ssc_input_sink sink, void *ctx) {
    if (!info || size > UINT32_MAX)
        return 0;
    ma1_ssc_input_info init = {0};
    if (!ma1_ssc_input_setup(data, size, bank, bank_size, init.header, init.initial.transpose))
        return 0;
    init.initial.tt = init.header[69];
    input_track t = {0};
    if (!metadata((span){data, size}, &t, &init.initial) || !prepare(&t, &init.initial))
        return 0;
    *info = init;
    span src = t.seq;
    uint32_t now = 0;
    int octave[4] = {0};
    ma1_ssc_input_event e = {0};
    while (src.n) {
        input_record r;
        if (!record(&src, t.duration_unit, &now, &r))
            return 0;
        if (r.kind == END)
            break;
        if (r.kind == OTHER)
            continue;
        unsigned i = t.compact[r.channel];
        if (i >= 4)
            continue;
        if (r.kind == OCTAVE) {
            octave[i] = (int)(r.value & 127) * (r.value & 128 ? -12 : 12);
        } else if (r.kind == CC1) {
            /* 0040954c. Preserve all four raw values. Only the scheduler
               applies the vibrato threshold when it receives a note. */
            e.cc1[i] = (uint8_t)r.value;
        } else if (!r.value) {
            ++info->zero_gate;
        } else if (now < t.floor_ms || (t.ceiling_set && now >= t.ceiling_ms)) {
            ++info->outside;
        } else {
            /* 00408f12..00408f71 accepts an inclusive 36-key window.
               SSC passes MIDI+67. The C scheduler takes MIDI directly. */
            int key = octave[i] + 36 + 12 * (int)((r.op >> 4) & 3) + (int)(r.op & 15);
            int shifted = key + init.initial.transpose[i];
            if (shifted < 49 || shifted > 84) {
                ++info->warnings;
                continue;
            }
            e.part = (uint8_t)i;
            e.midi = (uint8_t)key;
            e.ms = now;
            e.gate_ms = r.value * t.gate_unit;
            if (e.gate_ms > UINT32_MAX - now)
                return 0;
            ++info->notes;
            if (sink && !sink(ctx, &e))
                return 0;
        }
    }
    /* 004091c8 always drains, even if the pitch filter removed every note. */
    e.part = e.midi = 0;
    e.ms = e.gate_ms = 0;
    e.finish = 1;
    return !sink || sink(ctx, &e) != 0;
}
