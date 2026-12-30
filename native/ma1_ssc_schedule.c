/* Four-part command scheduling in SSC-MA1 1.21, 004097fa..0040a2a0. */
#include "ma1_ssc_schedule.h"
#include "ma1_ssc_interval.h"
#include "ma1_ssc_time.h"

/* 00409808..0040992c. A stop cue clips gates before alignment. With no
   cue the first part seeds the maximum even if it is already idle. */
static int boundary(ma1_ssc_scheduler *s, uint32_t ms, unsigned finish,
                    uint32_t *target) {
    uint32_t end;
    if (!finish) {
        if (!ma1_ssc_ticks(ms, s->tt, s->explicit_tempo, &end))
            return 0;
    } else if (s->has_stop) {
        if (!ma1_ssc_ticks(s->stop_ms, s->tt, s->explicit_tempo, &end))
            return 0;
        for (unsigned i = 0; i < s->parts; ++i) {
            ma1_ssc_part *p = &s->part[i];
            if (p->state != 3 && p->gate_end > end)
                p->gate_end = end;
        }
    } else {
        end = s->part[0].gate_end;
        for (unsigned i = 0; i < s->parts; ++i) {
            const ma1_ssc_part *p = &s->part[i];
            if (p->state != 3 && p->gate_end > end)
                end = p->gate_end;
        }
    }
    *target = end & ~UINT32_C(1);
    return 1;
}

/* 00409bb5..00409db1. Collect the earliest outstanding parts in index
   order. A new minimum resets count but leaves unused order slots intact. */
static unsigned earliest(ma1_ssc_scheduler *s, uint32_t target) {
    unsigned done = 0;
    uint32_t first = target;
    s->count = 0;
    for (unsigned i = 0; i < s->parts; ++i) {
        const ma1_ssc_part *p = &s->part[i];
        if (p->state == 3 || p->at >= target) {
            done |= 1u << i;
            continue;
        }
        if (p->at < first) {
            s->count = 0;
            first = p->at;
        }
        if (p->at == first)
            s->order[s->count++] = (uint8_t)i;
    }
    return done;
}

/* 00409dc4..00409ef3. The first part wins a tie. Other parts at the
   same tick are issued first, without advancing time. */
static int choose(const ma1_ssc_scheduler *s, unsigned *winner, uint32_t *limit) {
    static const uint8_t ticks[16] = {0,2,3,4,6,8,9,12,18,24,48,0,16,24,36,48};
    const ma1_ssc_part *first = &s->part[s->order[0]];
    uint32_t step = first->next - first->at;
    *winner = 0;
    for (unsigned j = 0; j < s->count; ++j) {
        const ma1_ssc_part *p = &s->part[s->order[j]];
        uint32_t gate = p->gate_end > p->at ? p->gate_end - p->at : 0;
        uint8_t code[3];
        if (!ma1_ssc_interval(p->next - p->at, gate, code) || code[0] >= 16)
            return 0;
        if (step > ticks[code[0]]) {
            step = ticks[code[0]];
            *winner = j;
        }
    }
    *limit = first->at + step;
    return 1;
}

static int issue(ma1_ssc_part *p, uint32_t limit, unsigned same,
                 uint16_t *words, size_t capacity, size_t *n) {
    uint16_t word;
    int emitted = ma1_ssc_issue(p, limit, same, &word);
    if (emitted < 0)
        return 0;
    if (emitted) {
        if (*n == capacity)
            return 0;
        words[(*n)++] = word;
    }
    return 1;
}

/* 00409b2e..0040a0e9. Each group takes its final time from the advancing
   part. If the last group completes all parts, preserve its count and order. */
static int drain(ma1_ssc_scheduler *s, unsigned part, uint8_t key, uint32_t target,
                 uint16_t *words, size_t capacity, size_t *n) {
    const unsigned all = (1u << s->parts) - 1;
    unsigned done = 0;
    while (done != all) {
        done |= earliest(s, target);
        if (!s->count)
            break;
        unsigned winner;
        uint32_t limit;
        if (!choose(s, &winner, &limit))
            return 0;
        for (unsigned j = 0; j < s->count; ++j) {
            if (j != winner &&
                !issue(&s->part[s->order[j]], limit, 1, words, capacity, n))
                return 0;
        }
        ma1_ssc_part *lead = &s->part[s->order[winner]];
        uint32_t before = lead->at;
        if (!issue(lead, limit, 0, words, capacity, n))
            return 0;
        for (unsigned j = 0; j < s->count; ++j) {
            unsigned i = s->order[j];
            ma1_ssc_part *p = &s->part[i];
            p->at = lead->at;
            if (i == part && p->at >= target && p->key != key)
                p->state = 3;
            if (p->state == 3 || p->at >= target)
                done |= 1u << i;
        }
        /* Invalid input must not spin on a stationary advancing part. */
        if (lead->at < before || (lead->at == before && lead->state != 3))
            return 0;
    }
    return 1;
}

int ma1_ssc_schedule(ma1_ssc_scheduler *s, unsigned part, unsigned midi,
                     uint32_t ms, uint32_t gate_ms, unsigned finish,
                     uint16_t *words, size_t capacity, size_t *written) {
    if (!written)
        return 0;
    *written = 0;
    if (!s || s->parts > 4 || part >= s->parts || finish > 1 ||
        s->first > 1 || s->explicit_tempo > 1 || s->has_start > 1 ||
        s->has_stop > 1 || (capacity && !words))
        return 0;
    ma1_ssc_scheduler next = *s;
    ma1_ssc_part *p = &next.part[part];
    uint32_t target;
    uint8_t key;
    if (!boundary(&next, ms, finish, &target))
        return 0;
    if (finish) {
        if (!ma1_ssc_end_key(part, next.transpose[part], &key))
            return 0;
    } else if (!ma1_ssc_key(part, midi, next.transpose[part], &key)) {
        return 0;
    }

    /* 00409943..00409a1c. A leading silence uses the event's own part. */
    if (next.first) {
        uint32_t start = 0;
        if (next.has_start && !ma1_ssc_ticks(next.start_ms, next.tt,
                                             next.explicit_tempo, &start))
            return 0;
        if (target != start) {
            p->at = p->gate_end = start;
            p->vibrato = 0;
            p->state = 2;
            p->key = (uint8_t)part;
            next.previous = (int16_t)part;
        }
        next.first = 0;
    }

    /* 00409a1c..00409b2e. Joining an overlapping key replaces its gate
       before the previous interval is emitted. Only the onset is aligned. */
    int joined = 0;
    if (p->state != 3 && p->gate_end > target) {
        if (p->key == key) {
            joined = 1;
            if (!ma1_ssc_ticks(ms + gate_ms, next.tt, next.explicit_tempo,
                               &p->gate_end))
                return 0;
        } else if (p->at == target) {
            p->state = 3;
        }
    }
    if (next.previous >= 0)
        for (unsigned i = 0; i < next.parts; ++i)
            next.part[i].next = target;
    size_t n = 0;
    if (!drain(&next, part, key, target, words, capacity, &n))
        return 0;

    /* 0040a0ee..0040a298. Reissue a joined note on a CC1 threshold
       crossing. A zero-length gate does not replace the active key. */
    if (!finish) {
        uint8_t vibrato = next.cc1[part] >= 64;
        if (joined && p->vibrato != vibrato)
            p->pending = 1;
        p->vibrato = vibrato;
        if (!joined) {
            p->at = p->last_end = target;
            if (!ma1_ssc_ticks(ms + gate_ms, next.tt, next.explicit_tempo,
                               &p->gate_end))
                return 0;
            if (p->at != p->gate_end) {
                p->key = key;
                p->state = 0;
            }
        }
    }
    next.previous = (int16_t)part;
    *s = next;
    *written = n;
    return 1;
}
