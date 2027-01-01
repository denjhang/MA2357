/* Only included in the plugin's staged worker sources. */
#ifndef MA2357_CAPTURE_H
#define MA2357_CAPTURE_H
#include "voices.h"
#include <string.h>
#include <io.h>
#include <fcntl.h>

typedef struct {
    int fd, model, patches;
    unsigned patch_count;
    unsigned period, used, phrase_base;
    KeyFrame layout, current, next;
    int32_t bus[2][64];
    uint32_t mask[4];
    int remix, memory;
} Capture;
extern Capture kb;
int ram_append(unsigned stream, const void *data, unsigned n);
#ifdef KB_IMPLEMENTATION
Capture kb = {.fd = -1, .patches = -1};
static void kb_open(int model, uintptr_t handle, uintptr_t patches) {
    kb.model = model;
    kb.period = model == 2 ? 882 : 960;
    kb.layout.version = 4;
    if (ram) {
        kb.memory = 1;
        kb.fd = kb.patches = 0;
        return;
    }
    if (handle) kb.fd = _open_osfhandle((intptr_t)handle, _O_BINARY | _O_WRONLY);
    if (patches) kb.patches = _open_osfhandle((intptr_t)patches, _O_BINARY | _O_WRONLY);
}
#endif

static inline int kb_muted(unsigned i) {
    if (i < KB_MAX && (kb.mask[3] & KB_MIDI_MASK))
        i = kb_part_id(kb.model,i,kb.layout.voice[i].ch,kb.layout.atr);
    return i < KB_MAX && ((kb.mask[i/32] >> (i%32)) & 1u);
}

static inline void kb_bind(unsigned i, unsigned ch, unsigned note, unsigned bank,
                           unsigned pc, unsigned ops, unsigned alg, unsigned flags) {
    if (i < KB_MAX)
        kb.layout.voice[i] = (KeyVoice){ch,note,bank,pc,ops,alg,flags,0,0,0,0,0,0,0};
    if (ch < KB_CHANNELS && i < kb_pcm(kb.model))
        kb.layout.part[ch] = (KeyPart){bank,pc,flags | KB_BOUND,i < kb_width(kb.model) ? 1 : 2};
}

/* A patch is written once when bound. Inactive slots retain their last
   loaded parameters, so a backward seek cannot show a later instrument. */
static inline void kb_patch(unsigned i, const KeyPatch *p) {
    if (kb.patches < 0 || kb.patch_count >= 1000000) return;
    if (kb.memory ? !ram_append(2,p,sizeof *p) : _write(kb.patches,p,sizeof *p) != (int)sizeof *p) kb.patches = -1;
    else kb.layout.voice[i].patch = ++kb.patch_count;
}
static inline void kb_fm(unsigned i, const uint8_t *s, const uint8_t *extended) {
    if (i >= KB_MAX) return;
    KeyVoice *v = &kb.layout.voice[i];
    v->ops = s[4];
    v->algorithm = s[9];
    v->block = s[11];
    v->fnum = s[12] | ((unsigned)s[13] << 8);
    v->key = s[10];
    if (v->patch || !v->ops || kb.patches < 0) return;
    KeyPatch p = {.count = s[4], .lfo = s[8], .extended = extended != NULL};
    for (unsigned j = 0; j < s[4] && j < 4; ++j) {
        uint8_t *o = p.op[j];
        memcpy(o, s+28+j*84, 19);
        if (extended) {
            const uint8_t *raw = extended+8+j*24;
            o[5] = raw[4]; o[3] = raw[5]; o[4] = raw[6]; o[2] = raw[7];
        }
    }
    kb_patch(i,&p);
}

static inline void kb_latch_note(KeyFrame *frame, const KeyVoice *v) {
    if (v->note < 128 && v->ch < KB_CHANNELS)
        frame->activity[v->ch].notes[v->note/32] |= UINT32_C(1) << (v->note%32);
}

/* A mix block can span two display periods. Never split a synth tick. */
static inline void kb_peak(unsigned i, unsigned offset, int64_t l, int64_t r) {
    if (i >= KB_MAX || (!l && !r)) return;
    KeyFrame *dst = kb.used + offset < kb.period ? &kb.current : &kb.next;
    KeyVoice *v = &dst->voice[i];
    uint16_t left = v->left, right = v->right;
    unsigned previous = v->ch;
    /* A retune of one slot is not a chord. Latch the last pitch on
       ownership change, and the remaining pitches at the frame boundary. */
    if ((left || right) && previous != kb.layout.voice[i].ch) kb_latch_note(dst,v);
    *v = kb.layout.voice[i];
    if (l < 0) l = -l;
    if (r < 0) r = -r;
    v->left = l > 65535 ? 65535 : l > left ? (uint16_t)l : left;
    v->right = r > 65535 ? 65535 : r > right ? (uint16_t)r : right;
    /* A slot may be stolen within one display period. Attribute the peak
       and keys before the next owner can replace the physical record. */
    KeyActivity *a = dst->activity + kb_part_id(kb.model,i,v->ch,kb.layout.atr);
    if (((!left && !right) || previous != v->ch) && a->count < 255) ++a->count;
    if (l > a->left) a->left = l > 65535 ? 65535 : (uint16_t)l;
    if (r > a->right) a->right = r > 65535 ? 65535 : (uint16_t)r;
    if (i == 100) a->sources |= SRC_HV;
    else if (i >= kb_pcm(kb.model)) {
        a->sources |= SRC_PCM;
        a->clip = v->program;
    } else a->sources |= v->flags & KB_AL ? SRC_AL : i < kb_width(kb.model) ? SRC_FM : SRC_WT;
}
static inline void kb_delta(unsigned slot_id, int32_t *l, int32_t *r,
                            unsigned begin, unsigned end) {
    /* A separate audition pass advances all voices and envelopes normally.
       Undo only the masked slot's contribution before the master mixer. */
    if (kb.remix) {
        if (end <= begin) return;
        size_t bytes = (end - begin) * sizeof(*l);
        if (kb_muted(slot_id)) {
            memcpy(l + begin, kb.bus[0] + begin, bytes);
            memcpy(r + begin, kb.bus[1] + begin, bytes);
        } else {
            memcpy(kb.bus[0] + begin, l + begin, bytes);
            memcpy(kb.bus[1] + begin, r + begin, bytes);
        }
        return;
    }
    if (kb.fd < 0) return;
    for (unsigned k = begin; k < end;) {
        unsigned start = k, edge = begin + kb.period - kb.used;
        unsigned stop = k < edge && edge < end ? edge : end;
        int64_t left = 0, right = 0;
        for (; k < stop; ++k) {
            int64_t x = (int64_t)l[k] - kb.bus[0][k], y = (int64_t)r[k] - kb.bus[1][k];
            if (x < 0) x = -x;
            if (y < 0) y = -y;
            if (x > left) left = x;
            if (y > right) right = y;
            kb.bus[0][k] = l[k];
            kb.bus[1][k] = r[k];
        }
        kb_peak(slot_id,start-begin,left,right);
    }
}
static inline void kb_flush(void) {
    if (kb.fd < 0 || !kb.used) return;
    unsigned size = kb_size(kb.model);
    kb.layout.frame = kb.current.frame;
    memcpy(&kb.current, &kb.layout, offsetof(KeyFrame,activity));
    for (unsigned i = 0; i < kb_pcm(kb.model); ++i) {
        KeyVoice *v = kb.current.voice+i;
        if (v->left || v->right) kb_latch_note(&kb.current,v);
        else if (i < kb_width(kb.model)) *v = kb.layout.voice[i];
    }
    if (kb.memory ? !ram_append(1,&kb.current,size) : _write(kb.fd,&kb.current,size) != (int)size) kb.fd = -1;
    kb.next.frame = kb.current.frame + kb.period;
    kb.current = kb.next;
    memset(&kb.next, 0, sizeof kb.next);
    kb.used = kb.used > kb.period ? kb.used - kb.period : 0;
}
static inline void kb_step(unsigned frames) {
    if (kb.fd >= 0) {
        kb.used += frames;
        if (kb.used >= kb.period) kb_flush();
    }
}
#endif
