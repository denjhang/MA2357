/* Optional SSC-MA1 FIFO release experiment, 48 kHz. Build this translation
   unit instead of verify_ma1_ssc340.c, with ma1.c and the SSC compiler.
   ssc340 itself remains available with its original exact duration.

   ma1_reg521 takes the same validated/recovered MMMD as ma1_ssc_compile.
   Preserve explicit stops, original warnings, and the original ten body
   counters. The appended frames are reported separately. Discard all PCM
   on failure. This software option makes no claim about chip output. */
#include "ma1_ssc_compile.h"
#include "ma1_ssc_input.h"
#include "verify_ma1_ssc340.c"
#include <stdlib.h>
#include <string.h>

static unsigned active521(const ma1_fm *fm) {
    unsigned mask = 0;
    for (unsigned j = 0; j < 4; ++j)
        if (fm->voices[j].op[1].stage)
            mask |= 1u << j;
    return mask;
}

/* A sustained RR 0/1 can last forever. A re-key still damping when
   its gate closes instead reaches silence within 8.94 ms. Observe the
   actual endpoint and 512 following frames in a private copy to tell
   those cases apart, without relying on private stage enum values. */
static int finite521(const ma1_fm *fm) {
    unsigned suspect = 0;
    for (unsigned j = 0; j < 4; ++j) {
        const ma1_operator *p = &fm->voices[j].note.carrier;
        if (p->egt && !p->sus && p->rr < 2)
            suspect |= 1u << j;
    }
    if (!(active521(fm) & suspect))
        return 1;
    ma1_fm test = *fm;
    int16_t pcm[512];
    return ma1_render(&test, RATE340, pcm, 512) && !(active521(&test) & suspect);
}

/* The first ma1_render below dispatches the endpoint tick itself.
   The caller inspected the tick only on a separate sequencer copy. */
static int tail521(ma1_fm *fm, ma1_sink sink, void *ctx, uint32_t *extra) {
    uint32_t left = 37u * RATE340; /* RR=2 full-scale release is 36.617 s */
    int16_t block[512];
    if (!finite521(fm))
        return 0;
    while (active521(fm)) {
        ma1_fm before = *fm;
        unsigned n = left < 512 ? left : 512;
        if (!n || !ma1_render(fm, RATE340, block, n) || fm->seq.held)
            return 0;
        if (!active521(fm)) {
            /* Replay just this last partial block up to carrier silence.
               An intermediate zero sample is not a stop condition. */
            *fm = before;
            unsigned i = 0;
            while (active521(fm)) {
                if (i >= n || !ma1_render(fm, RATE340, block + i, 1))
                    return 0;
                ++i;
            }
            n = i;
        }
        if (sink && !sink(ctx, block, n))
            return 0;
        left -= n;
        *extra += n;
    }
    return 1;
}

/* Register images lose MspI, so the caller must supply a known stop
   decision from the input. A raw image alone cannot establish it. */
int ma1_reg521_image(const uint8_t *image, size_t size, int stop,
                     ma1_sink sink, void *ctx, uint32_t info[10], uint32_t *extra) {
    if (!info || !extra)
        return 0;
    *extra = 0;
    memset(info, 0, sizeof(*info) * 10);
    if (stop == 1)
        return ssc340(image, size, sink, ctx, info);
    if (stop || !image || size <= HEADER340 || size > CAP340 || size % 2)
        return 0;
    ma1_fm fm = {0};
    uint32_t words = (uint32_t)((size - HEADER340) / 2);
    const uint8_t *p = image + HEADER340;
    if (!header340(&fm, image) || !inspect340(fm.seq.bank, p, words, info) ||
        info[BURST340] > 32 || info[HELD340] || !ma1_fm_write(&fm, 0x32, 1))
        return 0;
    uint64_t step = (uint64_t)RATE340 * ma1_tick_numerator(&fm.seq);
    uint64_t total = frame340(info[TICKS340], step);
    if (!total || total > UINT32_MAX)
        return 0;
    uint32_t next = 0, done = 0;
    int16_t buf[512];
    for (uint32_t tick = 0; tick < info[TICKS340]; ++tick) {
        while (next < words && fm.seq.count < 32) {
            if (!ma1_fm_write(&fm, 0, word340(p + 2 * next)))
                return 0;
            ++next;
        }
        uint32_t end = (uint32_t)frame340(tick + 1, step);
        while (done < end) {
            unsigned n = end - done < 512 ? end - done : 512;
            if (!ma1_render(&fm, RATE340, buf, n))
                return 0;
            for (unsigned j = 0; j < n; ++j) {
                uint32_t mag = (uint32_t)abs((int)buf[j]);
                if (mag > info[PEAK340])
                    info[PEAK340] = mag;
            }
            if (sink && !sink(ctx, buf, n))
                return 0;
            done += n;
        }
    }
    ma1_tick_events end;
    ma1_sequencer check = fm.seq;
    if (done != total || next != words || check.count || fm.countdown >= DEN340 ||
        !ma1_tick(&check, &end) || end.count || check.wait || check.held)
        return 0;
    info[FRAMES340] = done;
    return tail521(&fm, sink, ctx, extra);
}

int ma1_reg521(const uint8_t *data, size_t size, const uint8_t *bank, size_t bank_size,
               ma1_sink sink, void *ctx, uint32_t info[10], uint32_t *extra,
               uint32_t *warnings) {
    if (!info || !extra || !warnings)
        return 0;
    memset(info, 0, sizeof(*info) * 10);
    *extra = *warnings = 0;
    ma1_ssc_input_info track;
    if (!ma1_ssc_input(data, size, bank, bank_size, &track, NULL, NULL))
        return 0;
    uint8_t *image = malloc(CAP340);
    if (!image)
        return 0;
    size_t used = 0;
    int ok = ma1_ssc_compile(data, size, bank, bank_size, image, CAP340, &used, warnings) &&
             *warnings == track.warnings && !memcmp(image, track.header, HEADER340) &&
             ma1_reg521_image(image, used, track.initial.has_stop, sink, ctx, info, extra);
    free(image);
    return ok;
}
