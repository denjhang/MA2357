#ifndef MA5_HV_H
#define MA5_HV_H
#include <stdint.h>
#include <stddef.h>

/* Offset of the first command, or zero for a malformed header.
   Optional program is K (0..99), X (128..227) or absent (256). */
size_t ma5_hv_header(const uint8_t *s, size_t n, unsigned *program);

/* Compile supported Japanese script events. NULL output measures the size.
   Zero means unsupported input or insufficient space. Discard partial output. */
size_t ma5_hv_script(const uint8_t *s, size_t n, uint8_t *out, size_t cap,
                     unsigned *ticks);

/* Elapsed milliseconds on the MA5 Japanese speech timer. */
uint64_t ma5_hv_tick_ms(uint32_t tick);
int ma5_hv_service_ms(uint32_t elapsed);

/* Update eight formant pairs and the fundamental pair of a full register
   image. Wave selectors, levels and gate bits remain caller-owned. */
void ma5_hv_frequencies(uint8_t frame[36], const int32_t cents[9]);
int32_t ma5_hv_bend(int32_t position, int16_t range);

typedef struct {
  uint8_t row[26], adjacent[26], waves[8];
  int16_t tune[8], gain[8], pitch_mod[8];
  int8_t level_mod[8];
  uint8_t blend, attenuation, bypass;
  int16_t level0, level1;
  uint32_t elapsed, span;
  int32_t fundamental;
} ma5_hv_formants;

typedef struct {
  uint32_t duration, tick, phase;
  uint16_t root;
  int16_t range;
  uint8_t pitch, velocity, tail, noise, vibrato;
} ma5_hv_note;

int ma5_hv_profile(ma5_hv_formants *f, const uint8_t body[46], unsigned phase);
int ma5_hv_controls(ma5_hv_formants *f, const uint8_t body[46],
                    ma5_hv_note *note, const uint8_t *curves, size_t bytes,
                    const int16_t variation[128]);

/* Convert a selected speech row into a full register image. blend is
   0 for a single row, 4 for a 3:1 mix or 8 for a 7:1 mix. */
int ma5_hv_frame(uint8_t frame[36], const ma5_hv_formants *f);

typedef struct {
  uint32_t tick, row, stride, duration;
} ma5_hv_cursor;

typedef struct {
  uint32_t row, adjacent, blend;
} ma5_hv_selection;

/* Resolve up to two consecutive phonemes in a caller-owned Japanese HVTD
   bank. Each nonzero offset points to a 10-byte header and its 26-byte rows.
   A missing first token returns zero. An unmatched suffix ends the match. */
unsigned ma5_hv_lookup(const uint8_t *bank, size_t bytes, const uint8_t *phones,
                       size_t length, uint32_t offsets[2]);

/* Set row to the initial source position, stride to the source increment
   and duration to the number of active control ticks. next may be NULL. */
int ma5_hv_begin(ma5_hv_cursor *c, const uint8_t header[10],
                 unsigned duration, unsigned stride, int linked);
int ma5_hv_schedule(ma5_hv_cursor *c, const uint8_t header[10],
                    const uint8_t next[10], ma5_hv_selection *out);
int ma5_hv_next_frame(ma5_hv_cursor *cursor, ma5_hv_formants *controls,
                       const uint8_t *record, size_t bytes,
                       const uint8_t *next, size_t next_bytes, uint8_t frame[36]);

typedef struct {
  ma5_hv_cursor cursor;
  uint32_t link, phase;
  uint8_t vibrato;
  uint8_t bend_semitones; /* Script W1..W5. Zero selects the default 12. */
} ma5_hv_speech;

/* One active tick of an already compiled phoneme event. The caller
   supplies the selected bank, HVD voice body and local pitch variation
   table. Reset state to zero at script start and pass tick=0 on each
   new note. Failed reads leave the playback state unchanged. */
int ma5_hv_speak(ma5_hv_speech *state, const uint8_t *bank, size_t size,
                 const uint8_t body[46], const int16_t variation[128],
                 const uint8_t *phones, size_t length,
                 const uint8_t *curves, size_t bytes, unsigned tick,
                 unsigned duration, uint8_t pitch, uint8_t velocity,
                 uint8_t frame[36]);

/* Each active oscillator references a caller-owned 1024-sample cycle. */
typedef struct {
  const int16_t *wave;
  uint32_t step, phase;
  int32_t gain;
} ma5_hv_osc;

typedef struct {
  ma5_hv_osc osc[8];
  int32_t history[4], excitation;
  uint32_t gain[2], level;
  uint8_t noisy;
  uint8_t reset, pending;
  uint32_t stage, age, duration, decay;
  uint32_t channel[2], latched[2];
  uint32_t noise_state;
} ma5_hv;

typedef struct {
  uint8_t data[48]; /* eight WS/sign pairs, then eight TL/block/FNUM records */
  uint8_t pending, noisy, shift, bypass;
  uint16_t frequency;
  uint32_t pitch, rate, decay[2];
} ma5_hv_patch;

/* Latch the 500..535 register image on a write to 535. Gate (536),
   pitch, sample rate and decay coefficients are supplied separately. */
void ma5_hv_decode(ma5_hv_patch *p, const uint8_t regs[36]);

/* Initialize the 48 kHz hardware timing constants. */
void ma5_hv_init48(ma5_hv_patch *p, uint32_t release[10]);

typedef struct {
  ma5_hv voice;
  ma5_hv_patch patch;
  uint32_t release[10];
  uint8_t regs[36], channel, mute, center;
} ma5_hv_port;

void ma5_hv_port_init(ma5_hv_port *h);
/* Encode an SMW voice frame into a port-2 command (including its address).
   Channel 127 preserves the embedded channel. Returns zero on bad input. */
unsigned ma5_hv_command(uint8_t out[39], const uint8_t *frame, unsigned size,
                        uint8_t indicators, uint8_t channel);
int ma5_hv_write(ma5_hv_port *h, unsigned address, uint8_t value);
int ma5_hv_block(ma5_hv_port *h, const int16_t *const waves[32], uint32_t bus,
                 uint32_t level, uint32_t left_pan, uint32_t right_pan,
                 uint32_t pitch, int32_t *left, int32_t *right, unsigned frames);

/* One hardware block, 1..64 frames. Call ma5_hv_channel first. */
int ma5_hv_render(ma5_hv *v, const ma5_hv_patch *p,
                  const int16_t *const waves[32], uint32_t bus,
                  const uint32_t *release, uint32_t count,
                  int32_t *left, int32_t *right, unsigned frames);

/* Call on envelope restart or live parameter refresh. Keeps phase intact. */
int ma5_hv_setup(ma5_hv *v, const ma5_hv_patch *p,
                 const int16_t *const waves[32]);
/* Once per render call. A true result requests a live setup without reset. */
int ma5_hv_refresh(ma5_hv *v, uint8_t next_noisy);

/* Returns 1 when the caller must install new oscillator parameters. */
int ma5_hv_envelope(ma5_hv *v, const uint32_t *release, uint32_t count);

/* Update once per hardware block, then accumulate individual samples. */
void ma5_hv_excitation(ma5_hv *v, int16_t sample);
void ma5_hv_channel(ma5_hv *v, uint32_t level, uint32_t left,
                    uint32_t right, int mute, int center);
void ma5_hv_gain(ma5_hv *v, uint32_t bus, int bypass);
void ma5_hv_mix(ma5_hv *v, int32_t *left, int32_t *right);
#endif
