/* Private, little-endian Win32/x64 sidecar. No pointers or sample data. */
#ifndef MA2357_VOICES_H
#define MA2357_VOICES_H
#include <stdint.h>
#include <stddef.h>
enum { KB_MS = 20, KB_NONE = 255, KB_MAX = 101, KB_AL = 1, KB_MONO = 2 };
enum { KB_CHANNELS = 32, KB_AUX = 32, KB_SPEECH = 36, KB_UNASSIGNED = 37, KB_PARTS = 38 };
enum { KB_BOUND = 4, KB_DRUM = 8, KB_USER = 16, KB_DEFAULT = 32 };
enum { SRC_FM=1, SRC_WT=2, SRC_PCM=4, SRC_HV=8, SRC_AL=16 };
/* The top bit is outside both slot and channel address spaces. */
#define KB_MIDI_MASK UINT32_C(0x80000000)
enum { KB_DP, KB_HPS, KB_PHRASE, KB_MOBILE, KB_PRO, KB_ATR, KB_PREVIEW };
typedef struct {
    uint8_t ch, note, bank, program, ops, algorithm, flags, velocity; /* 0 = unavailable */
    uint16_t left, right;
    uint32_t patch; /* one-based index in the separate FM patch stream */
    uint16_t fnum;
    uint8_t block, key;
} KeyVoice;
typedef struct {
    uint8_t op[4][19]; /* first 19 bytes of each decoded operator */
    uint16_t words[4]; /* original timbre words for MA1 */
    uint8_t extended, count, lfo, reserved;
} KeyPatch;
typedef struct {
    uint8_t bank, program, flags, source;
} KeyPart;
typedef struct {
    uint32_t notes[4];
    uint16_t left, right;
    uint8_t sources, count, clip, reserved;
} KeyActivity;
typedef struct {
    uint32_t frame;
    uint8_t mode, fm, wt, streams, hv, al, atr, version;
    KeyPart part[KB_CHANNELS]; /* most recent pitched binding, including during rests */
    KeyActivity activity[KB_PARTS];
    KeyVoice voice[KB_MAX];
} KeyFrame;
_Static_assert(sizeof(KeyFrame) == 140 + KB_PARTS * 24 + KB_MAX * 20 && sizeof(KeyPatch) == 88, "voice record layout");

/* FM, WT, stream and speech have stable slot numbers within each worker. */
static inline unsigned kb_width(int model) { return model == 1 ? 4 : model <= 3 ? 32 : 64; }
static inline unsigned kb_pcm(int model) { return model <= 3 ? 40 : 96; }
static inline unsigned kb_part_id(int model, unsigned slot, unsigned ch, unsigned atr) {
    unsigned pcm = kb_pcm(model);
    if (slot >= pcm && slot < pcm+4 && (atr || ch >= KB_CHANNELS)) return KB_AUX+slot-pcm;
    if (ch < KB_CHANNELS) return ch;
    return slot == 100 ? KB_SPEECH : KB_UNASSIGNED;
}
static inline unsigned kb_size(int model) {
    unsigned slots = model == 1 ? 4 : model <= 3 ? 42 : KB_MAX;
    return offsetof(KeyFrame,voice) + slots * sizeof(KeyVoice);
}
#endif
