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
} ma57_tone;
int ma57_load_fm(ma57_tone *t, const uint8_t *v, size_t n, int format);
void ma57_mix_fm(ma57_tone *t, const ma57_waves *waves, int model, int32_t *l,
                 int32_t *r, unsigned n);
void ma5_gain(uint32_t out[2], unsigned level, unsigned velocity, unsigned pan,
              unsigned fixed, unsigned index, unsigned bypass);
unsigned ma5_level(unsigned a, unsigned b);
#endif
