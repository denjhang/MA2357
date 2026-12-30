/* Range selection and register programming in SSC-MA1 1.21.
   No authoring program, preset data or original runtime required. */
#include "ma1_ssc_voice.h"
#include <string.h>

int ma1_ssc_voice(const uint8_t record[13], unsigned min_key, unsigned max_key,
                  unsigned carrier_tl, int *transpose, uint8_t operators[8]) {
    if (!record || !operators || !transpose || min_key > max_key || max_key > 127 ||
        (carrier_tl > 63 && carrier_tl != 255) || !(record[12] & 0xf0))
        return 0;

    /* 0040a6d9..0040a711. Internal pitch is MIDI + 67. The original
       signed division by twelve truncates towards zero. */
    const int low = ((int)min_key - 13) / 12;
    const int high = ((int)max_key - 13) / 12;
    int best = -1, selected = -1;
    int preferred = record[12] & 3;
    /* 0040a7cd..0040aafc. Visit +d before -d. Full containment in
       either direction wins, otherwise maximize octave overlap. */
    for (int d = 0; d <= 3; ++d) {
        for (int sign = 1; sign >= -1; sign -= 2) {
            int i = preferred + sign * d;
            if ((!d && sign < 0) || i < 0 || i > 3 || !(record[12] & (16u << i)))
                continue;
            int a = i + 2, b = i + 4;
            if ((a <= low && high <= b) || (low <= a && b <= high)) {
                selected = i;
                goto found;
            }
            int overlap = (high < b ? high : b) - (low > a ? low : a) + 1;
            if (overlap < 0)
                overlap = 0;
            if (overlap > best) {
                best = overlap;
                selected = i;
            }
        }
    }
found:
    if (selected < 0)
        return 0;
    /* 00408afa..00408bce takes the multipliers from the selected
       pair, preserving all other synthesis fields except optional TL. */
    unsigned pair = record[8 + selected];
    uint8_t v[8];
    memcpy(v, record, sizeof v);
    v[0] = (uint8_t)((v[0] & 31u) | ((pair >> 4 & 7u) << 5));
    v[4] = (uint8_t)((v[4] & 31u) | ((pair & 7u) << 5));
    if (carrier_tl != 255) {
        v[6] = (uint8_t)((v[6] & 252u) | (carrier_tl >> 4));
        v[7] = (uint8_t)((v[7] & 15u) | (carrier_tl << 4));
    }
    *transpose = 12 * (1 - selected);
    memcpy(operators, v, sizeof v);
    return 1;
}
