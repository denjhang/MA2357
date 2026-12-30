/* YMU757 A2 p.21, YMU757B B2 p.22. Same probe for the old and new builds. */
#include "ma1.h"
#include <stdio.h>
#include <string.h>

#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); return 1; } } while (0)

static uint16_t word(unsigned reg) {
  if (reg == 0) return 0xac5f;
  if (reg >= 0x10 && reg <= 0x2f) return 0x4000u + reg;
  if (reg == 0x30) return 0x3211;
  if (reg == 0x31) return 72;
  if (reg == 0x34) return 33;
  return 0;
}

static int step(ma1_fm *fm, unsigned reg, uint16_t v, int api) {
  return api ? ma1_fm_write(fm, reg, v) : ma1_write(&fm->seq, reg, v);
}

static int probe(int api, unsigned dp, int old) {
  ma1_fm x = {0};
  REQUIRE(step(&x, 0x12, 0x2bc3, api) && step(&x, 0x13, 0xc000, api));
  REQUIRE(step(&x, 0x30, 0x3210, api) && step(&x, 0x31, 61, api));
  REQUIRE(step(&x, 0x34, 36, api) && step(&x, 0, 0xac5f, api));
  REQUIRE(step(&x, 0x38, dp, api) && x.seq.digital_off && x.seq.count == 0);
  REQUIRE(x.seq.bank.words[0][2] == 0x2bc3 && x.seq.bank.part[0] == 0);
  REQUIRE(x.seq.tempo == 61 && x.seq.irq == 36 && !ma1_refill_requested(&x.seq));

  unsigned char saved[sizeof x];
  memcpy(saved, &x, sizeof x);
  unsigned count = 0, changed = 0;
  for (unsigned r = 0; r <= 0x39; ++r) {
    if (!word(r)) continue;
    ma1_fm control = x;
    REQUIRE(step(&control, 0x38, dp & ~1u, api));
    REQUIRE(step(&control, r, word(r), api));
    int accepted = step(&x, r, word(r), api);
    REQUIRE(accepted == (old && r != 0));
    REQUIRE(accepted == (memcmp(saved, &x, sizeof x) != 0));
    changed += (unsigned)accepted;
    ++count;
  }
  REQUIRE(count == 36 && changed == (old ? 35u : 0u));
  /* Analog volume, clock selection, reset and DP itself stay accessible. */
  ma1_fm reset = x;
  REQUIRE(step(&reset, 0x33, 3, api));
  for (unsigned r = 0x35; r <= 0x37; ++r)
    REQUIRE(step(&reset, r, 31, api) && reset.seq.volume[r - 0x35] == 31);
  REQUIRE(step(&reset, 0x32, 2, api) && !reset.seq.digital_off);
  REQUIRE(reset.seq.bank.words[0][2] == x.seq.bank.words[0][2]);
  ma1_fm ref;
  memcpy(&ref, saved, sizeof ref);
  int16_t a[4096], b[4096];
  for (int i = 0; i < 2; ++i) {
    ma1_fm *fm = i ? &ref : &x;
    REQUIRE(step(fm, 0x38, dp & ~1u, api));
    /* Model the first host access after the documented 64-cycle wait. */
    REQUIRE(ma1_refill_requested(&fm->seq));
    REQUIRE(step(fm, 0, 0xac5f, api) && step(fm, 0x32, 1, api));
    REQUIRE(ma1_render(fm, 48000, i ? b : a, 4096));
  }
  unsigned audible = 0;
  for (unsigned i = 0; i < 4096; ++i) audible += b[i] != 0;
  REQUIRE(audible && ((memcmp(a, b, sizeof a) != 0) == old));
  return 0;
}

int main(int argc, char **argv) {
  int old = argc == 2 && strcmp(argv[1], "--baseline") == 0;
  REQUIRE(argc == 1 || old);
  for (int api = 0; api < 2; ++api)
    for (unsigned dp = 1; dp < 32; dp += 2)
      REQUIRE(!probe(api, dp, old));
  printf("MA1 DP writes=1152 accepted=%d changed=%d wake_equal=%d/32\n",
         old ? 1120 : 0, old ? 1120 : 0, old ? 0 : 32);
  return 0;
}
