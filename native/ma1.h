#ifndef MA1_H
#define MA1_H
#include <stdint.h>
#include <stddef.h>

/* YMU757B register words. These are not SMAF file bytes. */
typedef struct {
  uint8_t ml, vib, egt, sus, rr, dr, ar, sl, tl, wav, fl;
} ma1_operator;

typedef struct {
  uint16_t words[8][4];
  uint8_t part[4];
} ma1_bank;

typedef struct {
  uint8_t part, timbre, rest, midi, vibrato, interval, gate, tie;
  ma1_operator modulator, carrier;
} ma1_event;

/* Initialize the bank to zero. Only timbre and assignment writes accepted. */
int ma1_write_timbre(ma1_bank *bank, unsigned index, uint16_t value);
/* Consume one sequencer word at execution time. Invalid words leave state
   unchanged. Interval and gate use 48 units per whole note. A tie has no
   finite gate. MIDI is the nominal pitch before operator multiplication. */
int ma1_execute(ma1_bank *bank, uint16_t word, ma1_event *event);
/* Ratio in half units. */
unsigned ma1_multiple_x2(unsigned ml);
/* Native sequencer. Start from a zeroed instance. One tick is 1/48
   of a whole note. A zero interval allows several events in one tick. */
typedef struct {
  ma1_bank bank;
  uint16_t fifo[32];
  uint8_t head, count, wait, tempo, control, clock, irq, volume[3];
  uint8_t gates[4], held;
  uint16_t clock_set;
  uint8_t digital_off, analog_on; /* enabled AP bits in positions 1..4 */
} ma1_sequencer;

typedef struct {
  ma1_event events[32];
  uint8_t count, key_off;
} ma1_tick_events;

/* Write a score word, timbre, assignment or control register. Returns
   zero on a full FIFO, invalid word, reserved bits or unsupported index. */
int ma1_write(ma1_sequencer *s, unsigned index, uint16_t value);
int ma1_refill_requested(const ma1_sequencer *s);
/* Nominal duration of a tick in seconds = (tempo+1)*5 / 8739.
   Accumulate the numerator before division to avoid per-tick drift. */
unsigned ma1_tick_numerator(const ma1_sequencer *s);
/* Nominal CLK_I input selected by registers 33h and 39h, in Hz. */
double ma1_clock_hz(const ma1_sequencer *s);
int ma1_tick(ma1_sequencer *s, ma1_tick_events *out);
/* Nominal pre-volume FM model. Initialize to zero and keep the sample
   rate fixed. Write through ma1_fm_write so reset also clears oscillators. */
typedef struct {
  double phase, attenuation;
  uint8_t stage;
  double rounding; /* accumulated attenuation error, in dB */
} ma1_osc;
typedef struct {
  ma1_event note;
  ma1_osc op[2];
  double hz, feedback;
} ma1_voice;
typedef struct {
  ma1_sequencer seq;
  ma1_voice voices[4];
  uint64_t countdown;
  double lfo;
  uint8_t started;
} ma1_fm;
int ma1_fm_write(ma1_fm *fm, unsigned index, uint16_t value);
int ma1_render(ma1_fm *fm, unsigned rate, int16_t *mono, unsigned frames);
/* Simultaneous normalized levels with unity external EQ and amplifier gain.
   Includes the 35h..38h controls. Use instead of ma1_render for the same
   interval. Both render entry points advance the same sequencer. */
typedef struct {
  int16_t fm, speaker, speaker_inverted, headphone;
} ma1_outputs;
int ma1_render_outputs(ma1_fm *fm, unsigned rate, ma1_outputs *out, unsigned frames);
/* Legacy HPS, embedded tones only. Select the sole MTR0 even when
   MA2 parts are present. Returns zero on unsupported data or sink
   failure. NULL sink validates without output. */
typedef int (*ma1_sink)(void *ctx, const int16_t *pcm, unsigned frames);
int ma1_mmf(const uint8_t *data, size_t size, unsigned rate,
            ma1_sink sink, void *ctx, unsigned *notes);
/* SSC-MA1 1.21 conversion table, supplied by the caller. The returned
   record borrows the table's lifetime. Failure leaves *record unchanged. */
enum { MA1_SSC_RECORD = 13, MA1_SSC_SIZE = 128 * MA1_SSC_RECORD };
int ma1_ssc_lookup(const uint8_t *table, size_t bytes, unsigned program,
                   unsigned variant, const uint8_t **record);
/* Optional bank-zero fallback for missing embedded programs. */
int ma1_mmf_ssc(const uint8_t *data, size_t size, unsigned rate,
                ma1_sink sink, void *ctx, unsigned *notes,
                const uint8_t *table, size_t bytes);
/* tone_octave=1 applies the compatibility player's patch octave.
   Zero preserves nominal pitch. Hardware behavior is unconfirmed. */
int ma1_mmf_ex(const uint8_t *data, size_t size, unsigned rate,
               ma1_sink sink, void *ctx, unsigned *notes,
               const uint8_t *table, size_t bytes, int tone_octave);
/* damp=1 models forced release on retrigger using the FIFO slope.
   Experimental for MMF. Zero preserves the immediate restart. */
int ma1_mmf_model(const uint8_t *data, size_t size, unsigned rate,
                  ma1_sink sink, void *ctx, unsigned *notes,
                  const uint8_t *table, size_t bytes, int tone_octave, int damp);
#endif
