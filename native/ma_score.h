#ifndef MA_SCORE_H
#define MA_SCORE_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
  uint64_t ms;
  uint32_t gate, offset, length;
  const uint8_t *data;
  uint8_t status, channel, a, b, setup;
} ma_event;
typedef struct {
  uint64_t ms;
  uint32_t events, notes, channels, setup, exclusive, offset, format, stream,
      end;
  uint32_t sysex[256], controllers[128];
} ma_score_info;
/* Input is one MTR body, without chunk ID and length. Callbacks see borrowed
   data valid for the lifetime of the input. Nonzero callback stops parsing. */
typedef int (*ma_emit)(void *context, const ma_event *e);
int ma_score(const uint8_t *body, size_t bytes, ma_score_info *info,
             ma_emit emit, void *context);
/* Single-track MMMD with optional observed trailer. CRC is reported separately.
 */
int ma_score_file(const uint8_t *data, size_t bytes, ma_score_info *info,
                  ma_emit emit, void *context, int *crc_ok);
int ma5_score_window(const uint8_t *data, size_t bytes, uint64_t duration,
                     uint64_t *start, uint64_t *stop);
#endif
