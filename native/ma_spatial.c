#include "ma_spatial.h"
#include <string.h>
_Static_assert(sizeof(ma7_motion) == 516 && sizeof(ma7_control) == 152,
               "motion layout");

static int scale(int x) {
  unsigned mag = x < 0 ? ~(unsigned)x : (unsigned)x;
  int s = 1;
  while (mag >= 32768) {
    mag >>= 1;
    s *= 2;
  }
  return s;
}

static int sine(int angle) {
  static const int16_t table[] = {
      0,     572,   1144,  1715,  2286,  2856,  3425,  3993,  4560,  5126,
      5690,  6252,  6813,  7371,  7927,  8481,  9032,  9580,  10126, 10668,
      11207, 11743, 12275, 12803, 13328, 13848, 14364, 14876, 15383, 15886,
      16384, 16876, 17364, 17846, 18323, 18794, 19260, 19720, 20173, 20621,
      21062, 21497, 21925, 22347, 22762, 23170, 23571, 23964, 24351, 24730,
      25101, 25465, 25821, 26169, 26509, 26841, 27165, 27481, 27788, 28087,
      28377, 28659, 28932, 29196, 29451, 29697, 29934, 30162, 30381, 30591,
      30791, 30982, 31163, 31335, 31498, 31650, 31794, 31927, 32051, 32165,
      32269, 32364, 32448, 32523, 32587, 32642, 32687, 32722, 32747, 32762,
      32767};
  if (angle < 0)
    return -sine(-angle);
  if (angle > 180)
    return -sine(angle - 180);
  return table[angle > 90 ? 180 - angle : angle];
}

static void polar(int32_t *v) {
  int az = v[0], el = v[1], r = v[2] > 0 ? v[2] : 0;
  if (az < -180 || az > 180)
    az = 180;
  if (el < -180 || el > 180)
    el = 180;
  int s = scale(r);
  r /= s;
  int flat = r * sine(el + 90) / 32767;
  v[0] = flat * sine(az) / 32767 * s;
  v[1] = r * sine(el) / 32767 * s;
  v[2] = flat * sine(az + 90) / 32767 * s;
}

void ma7_motion_init(ma7_motion *m) {
  memset(m, 0, sizeof *m);
  m->gain = 65536;
  m->mode = m->previous = m->current = m->divisor = m->scale[0] = m->scale[1] =
      1;
  m->work[32] = INT32_MAX;
  for (int i = 0; i < 3; i++) {
    m->vector[0][i][2] = 1000;
    m->vector[3][i][2] = 1000;
    m->vector[4][i][1] = 1000;
  }
}

void ma7_motion_set(ma7_motion *m, ma7_control *c, ma7_control *e) {
  unsigned f = e->flags;
  e->flags = 0;
  m->ticks = m->remaining = m->elapsed = 0;
  if (f & 1) {
    c->duration = e->duration;
    if (c->duration > 0)
      m->ticks = ((int64_t)c->duration + 19) / 20 + 1;
    m->divisor = scale(m->ticks);
  }
  if (f & 4) {
    c->mode = m->mode = e->mode;
    if (m->current != m->mode)
      c->flags |= 4;
    m->current = m->mode;
  }
  c->flags |= f & 0x1fffa;
  if (f & 2) {
    memcpy(c->position, e->position, 12);
    if (c->mode == 2)
      polar(c->position);
  }
  if (f & 8)
    memcpy(c->velocity, e->velocity, 12);
  if (f & 16)
    memcpy(c->direction, e->direction, 12);
  if (f & 4096)
    memcpy(c->listener, e->listener, 12);
  if (f & 32768)
    c->option = e->option;
  static const unsigned scalar_bits[] = {32,  64,   128,  512,
                                         256, 1024, 1024, 65536};
  for (int i = 0; i < 8; i++)
    if (f & scalar_bits[i])
      c->scalar[i] = e->scalar[i];
  if (f & 256) {
    if ((uint32_t)c->scalar[4] < 100)
      c->scalar[4] = 100;
    m->scale[0] = scale(c->scalar[4]);
  }
  if (f & 1024)
    m->scale[1] = scale(c->scalar[5]);
  static const unsigned bits[] = {2, 16, 2048, 8192, 16384, 4104};
  static const int reset[] = {-1, 31, -1, 42, 53, -1};
  for (int i = 0; i < 6; i++) {
    if (f & (bits[i] | 1)) {
      memcpy(m->vector[i][1], m->vector[i][2], 12);
      if (reset[i] >= 0)
        m->work[reset[i]] = INT32_MAX;
    }
    if (!(f & bits[i]))
      continue;
    if (i == 5) {
      for (int j = 0; j < 3; j++) {
        int64_t v = c->velocity[j];
        if (!m->current)
          v -= c->listener[j];
        m->vector[i][0][j] = v > 524287    ? 524287
                             : v < -524288 ? -524288
                                           : (int)v;
      }
    } else {
      if (i >= 2)
        memcpy(c->vectors[i - 2], e->vectors[i - 2], 12);
      memcpy(m->vector[i][0],
             i == 0   ? c->position
             : i == 1 ? c->direction
                      : c->vectors[i - 2],
             12);
    }
  }
}
/* Direction cosines are signed Q15. The engine truncates each term before
   adding it, then scales the projected speed in a second fixed-point step. */
unsigned ma7_doppler(const ma7_motion *m, const ma7_control *c,
                     int32_t result[9]) {
  unsigned f = c->flags;
  if (!(f & 0x1100e) && (m->current || !(f & 0x6800))) {
    if (result[2] == 1024)
      return 0;
    result[2] = 1024;
    return 4;
  }
  int ratio = 1024;
  if ((unsigned)c->scalar[7] <= 1 && m->gain) {
    const int32_t *v = m->vector[5][2];
    int d = 1;
    for (int i = 0; i < 3; i++) {
      unsigned mag = v[i] < 0 ? ~(unsigned)v[i] : (unsigned)v[i];
      while (mag / (unsigned)d >= 16384)
        d *= 2;
    }
    int dot = 0;
    for (int i = 0; i < 3; i++)
      dot += (int64_t)(v[i] / d) * result[6 + i] / 32767;
    int proj = (int32_t)((unsigned)dot * d);
    int a = scale(proj), b = scale(m->gain);
    int product = (int32_t)((unsigned)(proj / a) * ((uint32_t)m->gain / b));
    int speed = (int32_t)((unsigned)(product / 65536) * a * b);
    ratio -= speed / 334;
  }
  result[2] = ratio < 1 ? 1 : ratio > 2048 ? 2048 : ratio;
  return 4;
}
/* Integer norm after the original signed 14-bit reduction. */
static int norm3(const int32_t v[3]) {
  int d = 1;
  for (int i = 0; i < 3; i++) {
    unsigned mag = v[i] < 0 ? ~(unsigned)v[i] : (unsigned)v[i];
    while (mag / (unsigned)d >= 16384)
      d *= 2;
  }
  unsigned sum = 0;
  for (int i = 0; i < 3; i++) {
    int x = v[i] / d;
    sum += x * x;
  }
  unsigned root = 0;
  for (unsigned bit = 16384; bit; bit >>= 1) {
    unsigned t = root | bit;
    if (t * t <= sum)
      root = t;
  }
  unsigned len = root * d;
  for (int j = 0; j < 3; j++) {
    unsigned mag = v[j] < 0 ? 0 : (unsigned)v[j];
    if (mag > len)
      len = mag;
  }
  return (int)len;
}
static int angle(int x, int z) {
  static const unsigned char atan64[] = {
      0,  1,  2,  3,  4,  5,  5,  6,  7,  8,  9,  10, 11, 12, 13, 13,
      14, 15, 16, 17, 18, 18, 19, 20, 21, 22, 22, 23, 24, 25, 25, 26,
      27, 28, 28, 29, 30, 30, 31, 32, 32, 33, 34, 34, 35, 36, 36, 37,
      37, 38, 38, 39, 40, 40, 41, 41, 42, 42, 43, 43, 44, 44, 45, 45};
  int a = x < 0 ? -x : x, b = z < 0 ? -z : z;
  if (!a && !b)
    return 0;
  int q =
      a > b ? 90 - atan64[(b * 32767 / a) >> 9] : atan64[(a * 32767 / b) >> 9];
  if (z < 0)
    q = 180 - q;
  return x < 0 ? -q : q;
}

static void spatial_position(const int32_t v[3], int32_t *out) {
  int d = 1;
  for (int i = 0; i < 3; i++)
    if (scale(v[i]) > d)
      d = scale(v[i]);
  int radius = norm3(v);
  int r = radius / d;
  for (int i = 0; i < 3; i++)
    out[3 + i] = out[6 + i] = r ? (v[i] / d) * 32767 / r : 0;
  int32_t plane[] = {out[3], 0, out[5]};
  int az = angle(out[3], out[5]);
  out[9] = az;
  out[10] = angle(out[4], norm3(plane));
  out[11] = radius;
  int pan = (az > 90 ? 180 - az : az < -90 ? -180 - az : az) / 2;
  out[0] = 32767 | (sine(45 - pan) << 16);
  out[1] = sine(45 + pan);
}

static void interpolate(ma7_motion *m, int k) {
  int32_t (*v)[3] = m->vector[k];
  int t = m->remaining, n = m->ticks;
  if (t >= n) {
    memcpy(v[1], v[0], 12);
    memcpy(v[2], v[0], 12);
  } else {
    for (int j = 0; j < 3; j++) {
      int delta = (int32_t)((uint32_t)v[0][j] - v[1][j]);
      int d = scale(delta);
      int step = (delta / d) * (t / m->divisor) / (n / m->divisor);
      v[2][j] = (int32_t)((uint32_t)v[1][j] + (uint32_t)step * d);
    }
  }
}
int ma7_motion_tick(ma7_motion *m, ma7_control *c, int32_t out[12]) {
  if (m->active != 1)
    return 0;
  unsigned f = c->flags;
  if ((m->current != 1 && m->current != 2) || (f & ~0x1100eu) ||
      m->divisor <= 0 || m->remaining < 0 || m->ticks < 0 ||
      m->ticks == INT32_MAX || m->ticks / m->divisor > 32767 ||
      (m->ticks > 0 && m->ticks < m->divisor))
    return -1;
  if (f & 2)
    interpolate(m, 0);
  if (f & 0x1008)
    interpolate(m, 5);
  int mask = 0;
  if (f & 6) {
    spatial_position(m->vector[0][2], out);
    mask = 3;
  }
  if (f)
    mask |= ma7_doppler(m, c, out);
  if (m->remaining <= m->ticks) {
    m->elapsed = m->remaining == m->ticks ? 1 : 2;
    if (m->elapsed == 1)
      c->flags = 0;
    m->remaining++;
  } else
    m->elapsed = 0;
  return mask;
}
/* Windows normalizes the radius into [16384,32767] before two Q15
   products.
 * The final signed right shift rounds toward negative infinity. */
int ma7_polar_windows(int32_t v[3]) {
  int az = v[0], el = v[1], r = v[2];
  if (az < -180 || az > 180 || el < -90 || el > 90 || r < 0)
    return 0;
  if (!r) {
    v[0] = v[1] = 0;
    return 1;
  }
  int shift = 0;
  while (r < 16384) {
    r *= 2;
    shift--;
  }
  while (r >= 32768) {
    r >>= 1;
    shift++;
  }
  int flat = (r * sine(el + 90)) >> 15;
  v[0] = (flat * sine(az)) >> 15;
  v[1] = (r * sine(el)) >> 15;
  v[2] = (flat * sine(az + 90)) >> 15;
  for (int j = 0; j < 3; j++)
    v[j] = shift < 0 ? v[j] >> -shift : v[j] * (1 << shift);
  return 1;
}
