#ifndef MA1_SSC_TIME_H
#define MA1_SSC_TIME_H
#include <stdint.h>

/* SSC-MA1 1.21 0040ae5e..0040b023 converts absolute milliseconds to
   register ticks. Pass TT=30 and explicit_tempo=0 if 43 02 80 is absent.
   An explicit TT=30 is different: its grid spacing is two ticks. */
static inline int ma1_ssc_ticks(uint32_t ms, unsigned tt, unsigned explicit_tempo,
                                uint32_t *out) {
    if (!out || tt > 255 || explicit_tempo > 1)
        return 0;
    uint64_t grid = 1u + explicit_tempo;
    /* 0040af4c truncates ms/2 before finding the lower candidate.
       The two distances then use the original, undivided ms. At TT=0
       this can differ from a single division rounded to the nearest grid. */
    /* SSC startup at 0042651e selects a 53-bit significand. Preserve
       its intermediate rounding: at 12500 ms, TT=4 a mathematically
       exact half step has unequal distances in binary64. */
    volatile double factor = 1.7478 / (tt + 1u);
    volatile double position = (double)(ms / grid) * factor;
    uint64_t lower = (uint64_t)position * grid;
    volatile double left = (double)lower / factor;
    volatile double right = (double)(lower + grid) / factor;
    uint64_t ticks = lower + (right - ms <= ms - left ? grid : 0);
    if (ticks > UINT32_MAX)
        return 0;
    *out = (uint32_t)ticks;
    return 1;
}
#endif
