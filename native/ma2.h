#ifndef MA2_H
#define MA2_H
#include <stddef.h>
#include <stdint.h>
enum {
  MA3_RATE = 48000,
  MA2_RATE = 44100,
  MA2_FM = 32,
  MA2_WT = 8,
  MA2_BLOCK = 64
};
typedef struct {
  uint8_t v[428];
} ma2_fm;
typedef struct {
  uint8_t v[172];
} ma2_wt;
typedef struct {
  const int16_t *data;
  uint32_t count, step, position;
  int32_t left, right;
  int stopped;
} ma2_pcm;
typedef struct {
  ma2_fm fm[32];
  ma2_wt wt[8];
  int16_t custom[3][1024];
  const int16_t *samples[8];
  ma2_pcm pcm[2];
} ma2;
void ma2_init(ma2 *m);
/* Expanded voice, 43 or 81 bytes. Returns 0 on success. */
int ma2_voice(ma2_fm *c, const uint8_t *voice, size_t bytes);
void ma2_pitch(ma2_fm *c, uint8_t octave, uint16_t fnum, uint32_t ratio);
void ma2_volume(ma2_fm *c, uint8_t attenuation);
void ma2_pan(ma2_fm *c, uint8_t pan);
void ma2_key(ma2_fm *c, uint8_t mode);
void ma2_vibrato(ma2_fm *c, uint8_t depth);
void ma2_sustain(ma2_fm *c, uint8_t value);
int ma2_upload(ma2 *m, unsigned index, const uint8_t *be, size_t bytes);
/* WT data must stay alive until this slot is replaced. Count includes the
 * endpoint. */
int ma2_wt_voice(ma2 *m, unsigned ch, const uint8_t *voice, size_t bytes,
                 const int16_t *data, size_t count);
void ma2_wt_pitch(ma2_wt *c, uint32_t pitch, uint32_t ratio);
void ma2_wt_volume(ma2_wt *c, uint8_t attenuation);
void ma2_wt_pan(ma2_wt *c, uint8_t pan);
void ma2_wt_key(ma2_wt *c, uint8_t mode);
void ma2_wt_vibrato(ma2_wt *c, uint8_t depth);
void ma2_wt_sustain(ma2_wt *c, uint8_t value);
size_t ma2_decode(unsigned format, const uint8_t *data, size_t bytes,
                  int16_t *out, size_t capacity);
size_t ma2_drum(unsigned id, int16_t *out, size_t capacity);
int ma2_pcm_start(ma2_pcm *p, const int16_t *data, size_t count, uint32_t step,
                  int32_t left, int32_t right);
/* Accumulate into existing stereo buffers. n is in frames. */
void ma2_mix(ma2 *m, int32_t *l, int32_t *r, size_t n);
void ma2_render(ma2 *m, int16_t *interleaved, size_t n);
/* Low-level interfaces for traces. tick takes 1..64 frames. */
void ma2_tick(ma2_fm *c, unsigned n);
void ma2_fm_add(ma2_fm *c, const int16_t *const waves[], int32_t *l, int32_t *r,
                size_t n);
void ma2_wt_tick(ma2_wt *c, unsigned n);
void ma2_wt_add(ma2_wt *c, const int16_t *wave, int32_t *l, int32_t *r,
                size_t n);
int ma2_unpack_fm(uint8_t out[81], const uint8_t *p, size_t n);
int ma2_unpack_wt(uint8_t out[40], const uint8_t *p, size_t n,
                  uint32_t tune_value);
int ma2_unpack_vma(uint8_t out[81], const uint8_t *p, size_t n);
const uint8_t *ma2_preset(unsigned program);
const uint8_t *ma2_percussion(unsigned note, unsigned *kind, unsigned *base);
uint32_t ma2_note(unsigned note);
uint8_t ma2_attenuation(unsigned level);
void ma2_pcm_gain(ma2_pcm *p, uint8_t attenuation, uint8_t pan);
int16_t ma2_output(int32_t sample, uint16_t gain);
void ma3_tick(ma2_fm *c, unsigned n);
void ma5_fm_tick(ma2_fm *c, unsigned n, const uint8_t pitch[8]);
void ma5_wt_tick(ma2_wt *c, unsigned n);
void ma3_wt_tick(ma2_wt *c, unsigned n);
void ma3_mix(ma2 *m, int32_t *l, int32_t *r, size_t n);
void ma3_render(ma2 *m, int16_t *out, size_t n);
#endif
