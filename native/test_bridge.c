#include "ma2.h"
/* Test-only wrappers. */
static ma2 engine;
ma2 *test_reset(void) {
  ma2_init(&engine);
  return &engine;
}
ma2_pcm *test_pcm(int i) { return &engine.pcm[i]; }
size_t test_size(void) { return sizeof engine; }
#include "ma_adpcm.h"
int test_step(ma_adpcm *s, unsigned code) { return ma_adpcm_step(s, code); }
