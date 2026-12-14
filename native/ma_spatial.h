#ifndef MA_SPATIAL_H
#define MA_SPATIAL_H
#include <stdint.h>
/* ARM64 control layout. Time in ms, polar angles in degrees.
   Each motion vector contains target, origin and current XYZ. */
typedef struct {
  uint32_t flags;
  int32_t reserved, listener[3], pad, mode, position[3], duration;
  int32_t velocity[3], direction[3], scalar[8], vectors[3][3], unknown[3],
      option;
} ma7_control;
typedef struct {
  int32_t active, gain, mode, previous, current;
  int32_t vector[6][3][3];
  int32_t ticks, remaining, elapsed, divisor;
  int32_t work[64], scale[2];
} ma7_motion;
void ma7_motion_init(ma7_motion *m);
void ma7_motion_set(ma7_motion *m, ma7_control *state, ma7_control *event);
unsigned ma7_doppler(const ma7_motion *m, const ma7_control *c,
                     int32_t result[9]);
/* Position and velocity only. Returns -1 for unsupported controls. */
int ma7_motion_tick(ma7_motion *m, ma7_control *c, int32_t out[12]);
int ma7_polar_windows(int32_t v[3]);
#endif
