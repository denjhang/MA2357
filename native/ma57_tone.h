#ifndef MA57_TONE_H
#define MA57_TONE_H
#include "ma2.h"
#include "ma7_fm.h"
typedef struct {
  int16_t wave[32][1024];
} ma57_waves;
void ma57_init_waves(ma57_waves *waves, int model);
typedef struct {
  ma2_fm control;
  ma7_fm fm;
  uint8_t patch7[140], extended;
  uint8_t al_pitch[8], bypass_lpf;
} ma57_tone;
int ma57_load_fm(ma57_tone *t, const uint8_t *v, size_t n, int format);
void ma57_mix_fm(ma57_tone *t, const ma57_waves *waves, int model, int32_t *l,
                 int32_t *r, unsigned n);
unsigned ma5_gain_head(unsigned current, unsigned target);
unsigned ma5_gain_next(unsigned current, unsigned target, unsigned frames);
unsigned ma5_gain_index(unsigned level);
/* SMW5 pitch multiplier before hardware truncation, unity = 1024. */
unsigned ma5_pitch_register(unsigned high, unsigned low);
unsigned ma5_bend_code(unsigned high, unsigned semitones);
unsigned ma5_gain_scale(unsigned pos);
void ma5_pan_indices(unsigned indices[2], unsigned pan);
void ma5_gain_ramp(uint32_t out[2], unsigned pos, unsigned velocity,
                   const unsigned indices[2], unsigned fixed, unsigned index,
                   unsigned bypass);
void ma5_gain_at(uint32_t out[2], unsigned pos, unsigned velocity, unsigned pan,
                 unsigned fixed, unsigned index, unsigned bypass);
void ma5_gain(uint32_t out[2], unsigned level, unsigned velocity, unsigned pan,
              unsigned fixed, unsigned index, unsigned bypass);
unsigned ma5_level(unsigned a, unsigned b);

typedef struct {
  int32_t k[8192], lfo[8][4096];
} ma5_filter_tables;
void ma5_filter_init(ma5_filter_tables *tables);
unsigned ma5_filter_tracking(unsigned note, unsigned flags);
void ma5_filter_voice(ma7_lpf *f, const ma5_filter_tables *tables,
                      const uint8_t raw[27], uint32_t *noise);
typedef struct {
  uint32_t ended;
  int32_t last;
} ma5_wt_tail;
unsigned ma5_wt_pitch_code(unsigned hz, unsigned note);
unsigned ma5_tuning(unsigned program);
unsigned ma5_wt_tuned(unsigned hz, unsigned note, unsigned tuning);
uint32_t ma5_fm_tuned(unsigned note, unsigned tuning);
int ma5_wt_voice(ma2 *m, unsigned ch, const uint8_t *voice, size_t bytes,
                 const int16_t *data, size_t count);
int32_t ma5_wt_sample(ma2_wt *v, ma5_wt_tail *tail, const int16_t *wave);
int32_t ma5_noise_sample(ma2_wt *v, uint32_t *seed);
void ma5_filter_control(ma7_lpf *f, const uint8_t raw[27], unsigned resonance,
                        unsigned cutoff);
size_t ma5_unpack7(uint8_t *out, size_t cap, const uint8_t *src, size_t n);
uint32_t ma5_bus_gain(uint8_t reg);
int16_t ma5_mix_output(int32_t main_bus, int32_t aux_bus, uint8_t reg,
                       int bypass);
uint64_t ma5_fifo_ms(uint64_t score_ms);
uint64_t ma5_fifo_ms5(uint64_t score_ms);
uint64_t ma5_fifo_ms10(uint64_t score_ms);
uint64_t ma5_adpcm_bytes(unsigned bytes);
uint64_t ma5_stereo_fill_end(unsigned bytes, unsigned step);
uint64_t ma5_adpcm_ms(unsigned bytes, unsigned step);
uint32_t ma5_fm_note(unsigned note);
#endif
