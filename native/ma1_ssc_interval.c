#include "ma1_ssc_interval.h"

/* SSC-MA1 1.21, 0040a5c5. Each interval selects the short-gate TI
   and mode, plus a maximum TI for TK=7. The latter is also the TI
   used for an exact long gate at 16, 24, 36 or 48 ticks. */
typedef struct {
  uint8_t ti, mode, limit;
} interval;

static const interval timing[26] = {
    /*  0.. 8 */ {0, 0, 0},   {1, 0, 1},   {3, 0, 3},   {4, 0, 4},   {5, 0, 5},
    /* 10..18 */ {5, 2, 5},   {7, 0, 5},   {7, 2, 7},   {7, 2, 12},  {8, 0, 12},
    /* 20..28 */ {8, 2, 12},  {8, 2, 12},  {9, 0, 13},  {9, 2, 13},  {9, 2, 13},
    /* 30..38 */ {9, 2, 13},  {9, 2, 13},  {9, 2, 13},  {9, 2, 14},  {9, 2, 14},
    /* 40..48 */ {9, 2, 14},  {9, 2, 14},  {9, 2, 14},  {9, 2, 14},  {10, 0, 15},
    /*   >48  */ {10, 1, 15}};

int ma1_ssc_interval(unsigned dt, unsigned gate, uint8_t out[3]) {
  static const uint8_t short_tk[] = {0, 0, 1, 2, 7, 3, 7, 4, 5, 7, 7, 6};
  static const uint8_t long_gate[] = {15, 23, 29, 32, 35, 41, 47};
  static const uint8_t ten_ti[] = {1, 1, 3, 4, 5, 5};
  if (!out)
    return 0;
  /* Unsigned clamps precede division in both callers, 00409e74 and 0040a3dd. */
  unsigned row = dt > 48 ? 25 : dt / 2;
  unsigned g = gate > 48 ? 49 : gate;
  interval t = timing[row];
  unsigned ti = t.ti, mode = t.mode, tk = 7;

  if (g < sizeof short_tk && (g != 11 || (row != 5 && row <= 12))) {
    tk = short_tk[g];
    if (!g && (row == 8 || (row >= 18 && row <= 23))) {
      ti = t.limit;
      mode = row == 8 || row == 18 ? 0 : 2;
    } else if (row == 5 && g && tk < 6) {
      ti = ten_ti[tk];
    } else if (row == 12 && g == 11) {
      ti = 8;
      mode = 2;
    }
  }

  /* Zero spacing can round up to a longer TK. Other rows use the
     long-gate encoding only at an exact match. */
  if (g >= 15 && (!row || row == 8 || row == 12 || row == 18 || row >= 24)) {
    unsigned k = 0;
    while (k < sizeof long_gate && long_gate[k] < g)
      ++k;
    if (k < sizeof long_gate && long_gate[k] == g) {
      ti = row ? t.limit : 11;
      tk = k;
      mode = row == 25;
    } else if (!row && g >= 17) {
      ti = g == 17 ? 0 : 11;
      tk = g == 17 ? 7 : k;
      mode = g != 17;
    }
  }

  if (tk == 7 && (row || g < 17)) {
    /* TK=7 uses the shorter of the gate and interval limits. SSC
       chooses a smaller TI at (8,9) and (40..46,17). */
    unsigned limit = g <= 4 ? 1 : g <= 6 ? 3 : g <= 12 ? 5 : g <= 16 ? 7 :
                     g <= 24 ? 12 : g <= 36 ? 13 : g <= 48 ? 14 : 15;
    if (row == 4 && g == 9)
      limit = 4;
    if (row >= 20 && row <= 23 && g == 17)
      limit = 7;
    ti = t.limit < limit ? t.limit : limit;
    mode = 1;
  }
  out[0] = (uint8_t)ti;
  out[1] = (uint8_t)tk;
  out[2] = (uint8_t)mode;
  return 1;
}
