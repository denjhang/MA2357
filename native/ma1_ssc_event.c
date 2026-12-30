#include "ma1_ssc_event.h"
#include "ma1_ssc_interval.h"
#include <stddef.h>

/* SSC 0040a2a1..0040a336. Codes 0, 4, 8 and 12 are reserved. */
int ma1_ssc_key(unsigned part, unsigned midi, int transpose, uint8_t *key) {
    if (!key || part >= 4 || midi > 127 || transpose < -24 || transpose > 12 ||
        transpose % 12 != 0)
        return 0;
    int semitone = (int)midi + transpose - 49;
    if (semitone < 0 || semitone >= 36)
        return 0;
    int block = semitone / 12 + 1, pitch = semitone % 12;
    *key = (uint8_t)((block << 6) | ((pitch + pitch / 3 + 1) << 2) | part);
    return 1;
}

/* 0040990a sets the end marker to 0x74 regardless of the part's
   playable range. Its remainder at 0040a300 is always zero. Keep
   the low byte even when the transposed block is zero or negative. */
int ma1_ssc_end_key(unsigned part, int transpose, uint8_t *key) {
    if (!key || part >= 4 || transpose < -24 || transpose > 12 || transpose % 12)
        return 0;
    *key = (uint8_t)((transpose / 12 + 1) * 64 + 4 + (int)part);
    return 1;
}

/* SSC 0040a339..0040a5c2 advances one part; 0040a5f7 and 0040a64e
   emit the note and rest forms, respectively. */
int ma1_ssc_issue(ma1_ssc_part *p, uint32_t limit, unsigned simultaneous,
                  uint16_t *word) {
    static const uint8_t intervals[16] = {0,2,3,4,6,8,9,12,18,24,48,0,16,24,36,48};
    /* 56 is the compiler's scheduling horizon for the tie code.
       The chip itself leaves the gate open until the next event. */
    static const uint8_t gates[16] = {1,2,3,5,7,8,11,17,15,23,29,32,35,41,47,56};
    if (!p || !word || simultaneous > 1 || (!simultaneous && p->next < p->at))
        return -1;
    uint32_t dt = simultaneous ? 0 : p->next - p->at;
    uint32_t gate = p->gate_end > p->at ? p->gate_end - p->at : 0;
    uint8_t code[3];
    if (!ma1_ssc_interval(dt, gate, code) || code[0] >= 16 ||
        code[1] >= 8 || code[2] > 2)
        return -1;
    unsigned ti = code[0], tk = code[1];
    int emit = 0;
    if (gate) {
        uint32_t end = p->at + gates[tk + (ti >= 11 ? 8 : 0)];
        if (simultaneous && code[2] && !p->pending && p->last_end > limit && end > limit) {
            end = p->last_end;
        } else {
            if (p->vibrato > 1 || (p->key >> 6) == 0 || (p->key & 12) == 0)
                return -1;
            p->pending = 0;
            *word = (uint16_t)((p->key << 8) | (p->vibrato << 7) | (ti << 3) | tk);
            emit = 1;
        }
        p->last_end = end;
    } else if (dt) {
        *word = (uint16_t)(0x3000u | ((p->key & 3u) << 8) | (ti << 3));
        emit = 1;
    }
    p->state = !code[2] && p->gate_end <= p->next ? 3u : 2u;
    if (dt)
        p->at += intervals[ti];
    return emit;
}
