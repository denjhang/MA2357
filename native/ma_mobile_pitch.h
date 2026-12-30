#ifndef MA_MOBILE_PITCH_H
#define MA_MOBILE_PITCH_H

#include <math.h>
#include <stdint.h>

/* MA2 23660 / MA3 1b8b0. The normal A4 mapping reads measured
   frequencies directly. Other roots scale by a six-decimal ratio. */
static inline double mobile_frequency(unsigned root, unsigned cents, unsigned key) {
  static const double hz[128] = {
      8.2, 8.7, 9.2, 9.7, 10.3, 10.9, 11.6, 12.3,
      13.0, 13.8, 14.6, 15.4, 16.4, 17.3, 18.4, 19.4,
      20.6, 21.8, 23.1, 24.5, 26.0, 27.5, 29.1, 30.9,
      32.7, 34.7, 36.7, 38.9, 41.2, 43.7, 46.3, 49.0,
      51.9, 55.0, 58.3, 61.7, 65.4, 69.3, 73.4, 77.8,
      82.4, 87.3, 92.5, 98.0, 103.8, 110.0, 116.6, 123.5,
      130.8, 138.6, 146.9, 155.6, 164.8, 174.6, 185.0, 196.0,
      207.7, 220.0, 233.1, 247.0, 261.6, 277.2, 293.7, 311.1,
      329.6, 349.2, 370.0, 392.0, 415.3, 440.0, 466.2, 493.9,
      523.2, 554.4, 587.4, 622.2, 659.2, 698.4, 740.0, 784.0,
      830.6, 880.0, 932.4, 987.8, 1046.4, 1108.8, 1174.8, 1244.4,
      1318.4, 1396.8, 1480.0, 1568.0, 1661.2, 1760.0, 1864.8, 1975.6,
      2092.8, 2217.6, 2349.6, 2488.8, 2636.8, 2793.6, 2960.0, 3136.0,
      3322.4, 3520.0, 3729.6, 3951.2, 4185.6, 4435.2, 4699.2, 4977.6,
      5273.6, 5587.2, 5920.0, 6272.0, 6644.8, 7040.0, 7459.2, 7902.4,
      8371.2, 8870.4, 9398.4, 9955.2, 10547.2, 11174.4, 11840.0, 12544.0,
  };
  if (root == 69 && cents == 100)
    return hz[key];
  if (cents != 5 && cents != 10 && cents != 20 && cents != 50)
    cents = 100;
  double exponent = ((int)key - 69) * (int)cents / 1200.0;
  double ratio = floor(1000000.0 * exp2(exponent) + 0.5) / 1000000.0;
  return hz[root] * ratio;
}

static inline double mobile_program_hz(unsigned pc, unsigned key) {
  switch (pc) {
  case 115: return mobile_frequency(66, 50, key);
  case 116: return mobile_frequency(45, 50, key);
  case 117: return mobile_frequency(61, 50, key);
  case 118:
  case 119: return mobile_frequency(69, 50, key);
  case 122:
  case 127: return mobile_frequency(69, 20, key);
  case 123:
  case 126: return mobile_frequency(69, 5, key);
  case 124:
  case 125: return mobile_frequency(69, 10, key);
  default: return mobile_frequency(69, 100, key);
  }
}

static inline uint32_t mobile_program_pitch(unsigned pc, unsigned key) {
  uint32_t f = (uint32_t)(mobile_program_hz(pc, key) * (65536.0 / 3000.0) + 0.5);
  if (f > 0x1ff80)
    f = 0x1ff80;
  unsigned block = 0;
  while (f >= 1024) {
    f >>= 1;
    ++block;
  }
  return (block << 16) | f;
}

static inline uint32_t mobile_wt_pitch(unsigned pc, unsigned key) {
  return (uint32_t)(mobile_program_hz(pc, key) * 0.00382263 * 65536.0 + 0.5);
}

#endif
