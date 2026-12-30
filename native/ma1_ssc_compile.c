/* MMMD -> SSC-compatible register image. No reference executable or
   serialized trace is used by the converter. */
#include "ma1_ssc_compile.h"
#include "ma1_ssc_input.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    ma1_ssc_input_info input;
    ma1_ssc_scheduler state;
    uint16_t *words;
    size_t count, capacity;
    int started, finished;
} compiler;

static int accept_event(void *ctx, const ma1_ssc_input_event *ev) {
    compiler *c = ctx;
    if (c->finished)
        return 0;
    if (!c->started) {
        c->state = c->input.initial;
        c->started = 1;
    }
    memcpy(c->state.cc1, ev->cc1, sizeof c->state.cc1);
    size_t n;
    if (!ma1_ssc_schedule(&c->state, ev->part, ev->midi, ev->ms, ev->gate_ms,
                          ev->finish, c->words + c->count, c->capacity - c->count, &n))
        return 0;
    c->count += n;
    c->finished = ev->finish;
    return 1;
}

int ma1_ssc_compile(const uint8_t *data, size_t size,
                    const uint8_t *bank, size_t bank_size,
                    uint8_t *out, size_t capacity, size_t *written,
                    uint32_t *warnings) {
    if (!written || !warnings)
        return 0;
    *written = 0;
    *warnings = 0;
    if (!data || size < 10 || !out || capacity < 86 ||
        (bank ? bank_size != 128 * 13 : bank_size != 0))
        return 0;
    /* The setup pass checks the CRC through the declared MMMD end.
       An additional two-byte residue is permitted only when intact. */
    uint32_t n = (uint32_t)data[4] << 24 | (uint32_t)data[5] << 16 |
                 (uint32_t)data[6] << 8 | data[7];
    if (n > size - 8 ||
        (n != size - 8 && (n != size - 10 || data[size - 2] != 0x1d ||
                           data[size - 1] != 0x0f)))
        return 0;
    if (capacity > 65536)
        capacity = 65536;
    compiler c = {0};
    c.capacity = (capacity - sizeof c.input.header) / 2;
    c.words = malloc(c.capacity * sizeof *c.words);
    if (!c.words)
        return 0;
    int ok = ma1_ssc_input(data, size, bank, bank_size, &c.input, accept_event, &c);
    ok = ok && c.finished && c.count > 0;
    if (ok) {
        memcpy(out, c.input.header, sizeof c.input.header);
        uint8_t *p = out + sizeof c.input.header;
        for (size_t i = 0; i < c.count; ++i) {
            *p++ = (uint8_t)(c.words[i] >> 8);
            *p++ = (uint8_t)c.words[i];
        }
        *written = sizeof c.input.header + 2 * c.count;
        *warnings = c.input.warnings;
    }
    free(c.words);
    return ok;
}
