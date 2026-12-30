#ifndef MA1_SSC_INTERVAL_H
#define MA1_SSC_INTERVAL_H

#include <stdint.h>

/* SSC-MA1 1.21 interval selection. dt and gate are unscaled differences
   in compiler ticks. Write TI, TK and mode, or return 0 for a null out. */
int ma1_ssc_interval(unsigned dt, unsigned gate, uint8_t out[3]);

#endif
