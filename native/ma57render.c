/* Experimental 48 kHz software renderer. Score parsing and the FM kernels
   are separate from the provisional voice allocator and mix law. */
#include "ma57_tone.h"
#include "ma_adpcm.h"
#include "ma_score.h"
#include "ma5_fifo.h"
#include "ma5_hv.h"
#include "ma_output.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  int16_t *pcm;
  unsigned frames, rate, channels, step;
  uint64_t duration, payload_ms;
} clip;
typedef struct {
  clip *source;
  /* The sequencer owns the lane until key-off or theft, even when
     the ADPCM payload has already stopped producing samples. */
  uint64_t begin, end, audio_end;
  unsigned ch, velocity, serial;
} playback;
enum { RATE = 48000, FM = 64, WT = 32, VOICES = FM + WT, MAX_PATCH = 1024 };
typedef struct {
  uint8_t msb, lsb, bank, sub, program, vol, exp, pan, mod, pedal, bend_range,
      rpn1, rpn2;
  unsigned bend, mono, gain_pos, gain_target, gain_set;
  unsigned pan_pos[2], pan_target[2];
} channel;
static void pan_head(const channel *c, unsigned pos[2]) {
  for (unsigned side = 0; side < 2; ++side)
    pos[side] = ma5_gain_head(c->pan_pos[side], c->pan_target[side]);
}
typedef struct {
  uint8_t bank, sub, program, note, type, format, base;
  const uint8_t *payload;
  size_t size;
} patch;
typedef struct {
  int active, released;
  unsigned channel, note, velocity, key, tuning;
  uint64_t start, off;
} slot;
typedef struct {
  int16_t *p;
  size_t n;
} sample;
typedef struct {
  unsigned channel, note, order;
  uint64_t off;
} gate;

typedef struct {
  gate *pending;
  size_t gate_count, gate_capacity;
  int model;
  FILE *out;
  unsigned char bypass[VOICES];
  unsigned wt_scale, stream_scale, bus_gain;
  uint8_t *input;
  unsigned started;
  ma57_waves waves;
  ma5_filter_tables table5;
  ma7_lpf filters5[VOICES][4];
  uint32_t filter_noise[VOICES][4], wave_noise[WT];
  uint8_t filter_ch, resonance, cutoff;
  uint8_t filter_patch[VOICES][27];
  const uint8_t *filter_data[VOICES];
  ma5_wt_tail tail[WT];
  unsigned wt_hz[WT];
  uint8_t clear_filter[VOICES];
  uint8_t filtered[VOICES], noise_mode[WT];
  ma57_tone fm[FM];
  ma2 wt[WT / 8];
  channel ch[32];
  slot slots[VOICES];
  unsigned issued[VOICES], note_order[VOICES], serial;
  sample samples[157];
  clip clips[256];
  uint8_t declared[256], stream_pan[256];
  playback stream[4];
  unsigned stream_lane;
  gate *stream_off;
  size_t stream_count, stream_capacity;
  uint64_t hv_tick;
  unsigned hv_ms, hv_sustain[128];
  uint8_t hv_channel;
  uint32_t stream_pair[4][2];
  unsigned triggers, inactive_streams, stream_lanes, muted_streams;
  patch bank[MAX_PATCH];
  unsigned count, master, fm_notes, wt_notes, fallback, skipped, steals,
      unknown, filters, peak, clipped;
  uint64_t frame, first, limit;
  unsigned cue_stop, stream_tail, fifo_tick;
  int reference_mode, extra_pages;
  ma5_event_delay *delays;
  unsigned event_index, gate_delay, latch_delay;
#ifdef MA5_TRACE_BUSES
  FILE *bus_out;
#ifdef MA5_TRACE_POLYPHONY
  uint64_t all64;
#endif
  FILE *hv_commands;
  uint32_t hv_next[3], hv_control[6];
#endif
  int hv_enabled, hv_mix;
  ma5_hv_port hv_port;
  int32_t aux[2][48];
  const uint8_t *script[128], *hv_profiles[128], *hv_body, *hv_note, *hv_payload;
  size_t script_len[128], hv_bytes, hv_pos;
  uint8_t *hv_events;
  unsigned hv_remaining, hv_duration, hv_age, hv_stop, hv_missing;
  uint64_t hv_due, hv_start;
  uint32_t hv_ticks;
  ma5_hv_speech hv_speech;
} player;

#ifdef MA5_TRACE_BUSES
/* Diagnostic input for isolating the missing script compiler. No PCM,
   oscillator states or envelope values are read from the command file. */
static int hv_next_command(player *p) {
  size_t n = fread(p->hv_next, 1, sizeof p->hv_next, p->hv_commands);
  if (!n && feof(p->hv_commands)) {
    p->hv_next[0] = UINT32_MAX;
    return 1;
  }
  return n == sizeof p->hv_next && p->hv_next[1] >= 500 &&
         p->hv_next[1] <= 536 && p->hv_next[2] < 256;
}

static int hv_output(player *p) {
  memset(p->aux, 0, sizeof p->aux);
  if (p->frame < p->first)
    return 1;
  uint64_t ms = (p->frame - p->first) / 48;
  if (ms < p->hv_control[0] || ms >= p->hv_control[5])
    return 1;
  while (p->hv_next[0] != UINT32_MAX && p->hv_next[0] <= ms) {
    if (p->hv_next[0] != ms ||
        !ma5_hv_write(&p->hv_port, p->hv_next[1], (uint8_t)p->hv_next[2]) ||
        !hv_next_command(p))
      return 0;
  }
  const int16_t *waves[32];
  for (int i = 0; i < 32; ++i)
    waves[i] = p->waves.wave[i];
  return ma5_hv_block(&p->hv_port, waves, p->bus_gain * 8,
                      p->hv_control[1], p->hv_control[2], p->hv_control[3],
                      p->hv_control[4], p->aux[0], p->aux[1], 48);
}
#endif

/* Optional local HVTD resources: two Japanese banks followed by 128
   little-endian pitch offsets. No runtime DLL or captured commands. */
static uint8_t hv_banks[37148 + 37798];
static int16_t hv_variation[128];

static uint8_t hv_presets[16][46];
static int hv_have_presets;

static int hv_resources(const char *path) {
  FILE *fp = fopen(path, "rb");
  if (!fp)
    return 0;
  uint8_t tail[256 + sizeof hv_presets + 1];
  int ok = fread(hv_banks, 1, sizeof hv_banks, fp) == sizeof hv_banks;
  size_t n = fread(tail, 1, sizeof tail, fp);
  hv_have_presets = n == 256 + sizeof hv_presets;
  ok = ok && (n == 256 || hv_have_presets) && !ferror(fp);
  if (hv_have_presets)
    memcpy(hv_presets, tail + 256, sizeof hv_presets);
  fclose(fp);
  if (!ok || memcmp(hv_banks, "HVTD", 4) || memcmp(hv_banks+37148, "HVTD", 4))
    return 0;
  for (unsigned i = 0; i < 128; ++i) {
    int v = tail[2*i] + 256*tail[2*i+1];
    hv_variation[i] = (int16_t)(v >= 32768 ? v-65536 : v);
  }
  return 1;
}

static void hv_next_tick(player *p) {
  p->hv_due = p->hv_tick + 48 * ma5_hv_tick_ms(++p->hv_ticks);
}

static const uint8_t *hv_profile(const player *p, unsigned voice) {
  /* An unassigned Japanese voice uses bank zero and neutral tuning.
     Keep explicit HVD entries (including slot zero) independent. */
  static const uint8_t neutral[46] = {
      0, 0, 64, 0, 64, 0, 64, 0, 64, 0, 64, 0, 64, 0, 64, 0, 64, 0, 64,
      64, 64, 64, 64, 64, 64, 64, 64, 0, 0, 0, 0, 0, 0, 0, 0, 127, 127, 1};
  return voice < 128 && p->hv_profiles[voice] ? p->hv_profiles[voice] : neutral;
}

/* The high bit distinguishes user HVD slots from factory programs.
   K0 is neutral even without the optional preset table. */
static const uint8_t *hv_program(const player *p, unsigned program) {
  if (program & 128)
    return hv_profile(p, program & 127);
  if (program >= 16 || (!program && !hv_have_presets))
    return hv_profile(p, 128);
  return hv_have_presets ? hv_presets[program] : NULL;
}

static void hv_trigger(player *p, unsigned id) {
  /* Selecting an absent Msc interrupts speech without starting another
     service clock. An existing but unsupported script is diagnostic. */
  if (!p->script[id]) {
    p->hv_due = 0;
    return;
  }
  size_t n = ma5_hv_script(p->script[id], p->script_len[id], NULL, 0, NULL);
  /* K selects a factory body independently of user HVD slots. */
  unsigned program = 256;
  ma5_hv_header(p->script[id], p->script_len[id], &program);
  const uint8_t *profile = hv_program(p, program);
  if (!n || !profile || profile[0] > 1) {
    ++p->hv_missing;
    return;
  }
  uint8_t *events = malloc(n);
  if (!events || ma5_hv_script(p->script[id], p->script_len[id], events, n, NULL) != n) {
    free(events);
    ++p->hv_missing;
    return;
  }
  p->hv_body = profile;
  free(p->hv_events);
  p->hv_events = events;
  p->hv_bytes = n;
  p->hv_pos = p->hv_age = p->hv_stop = p->hv_remaining = 0;
  if (!p->hv_start)
    p->hv_start = p->hv_tick - 48;
  p->hv_ticks = 0;
  hv_next_tick(p);
  p->hv_speech = (ma5_hv_speech){0};
}

static int hv_step(player *p) {
  if (p->hv_stop) {
    if (p->hv_stop == 1) {
      p->hv_stop = 2;
      return ma5_hv_write(&p->hv_port, 536, 128 | p->hv_channel);
    }
    p->hv_due = 0;
    return ma5_hv_write(&p->hv_port, 536, 0xb0 | p->hv_channel) &&
           ma5_hv_write(&p->hv_port, 536, 0xa0);
  }
  while (p->hv_pos < p->hv_bytes) {
    const uint8_t *e = p->hv_events + p->hv_pos;
    unsigned delta = *e++;
    if (delta >= 128)
      delta = (delta-128)*128 + *e++;
    if (p->hv_age < delta)
      break;
    p->hv_age -= delta;
    if (*e == 0xff) {
      e += 2;
      if ((size_t)(e - p->hv_events) == p->hv_bytes) {
        p->hv_stop = 1;
        return hv_step(p);
      }
      p->hv_remaining = 0;
    } else if (*e == 0xc0) {
      const uint8_t *profile = hv_program(p, e[1]);
      if (!profile || profile[0] > 1) {
        ++p->hv_missing;
        return 0;
      }
      p->hv_speech.phase = 0;
      p->hv_body = profile;
      e += 2;
    } else if (*e == 0xb0) {
      if (e[1] == 0x14)
        p->hv_speech.bend_semitones = e[2];
      e += 3;
    } else if (*e == 0x90) {
      p->hv_note = e;
      e += 3;
      unsigned duration = *e++;
      if (duration >= 128)
        duration = (duration-128)*128 + *e++;
      p->hv_remaining = p->hv_duration = duration;
      p->hv_payload = e;
      e += 1 + *e;
    } else {
      return 0;
    }
    p->hv_pos = (size_t)(e - p->hv_events);
  }
  ++p->hv_age;
  if (!p->hv_remaining)
    return ma5_hv_write(&p->hv_port, 536, 128 | p->hv_channel);
  const uint8_t *q = p->hv_payload;
  unsigned tick = p->hv_duration - p->hv_remaining;
  unsigned second = p->hv_body[0];
  uint8_t image[37], cmd[39];
  if (!ma5_hv_speak(&p->hv_speech, hv_banks + (second ? 37148 : 0),
                    second ? 37798 : 37148, p->hv_body, hv_variation,
                    q+3, q[2], q+3+q[2], q[0]-2-q[2], tick, p->hv_duration,
                    p->hv_note[1], p->hv_note[2], image))
    return 0;
  --p->hv_remaining;
  image[36] = 64;
  unsigned start = tick ? 508 : 500;
  unsigned n = ma5_hv_command(cmd, image + (start - 500), tick ? 28 : 37, 0, p->hv_channel);
  for (unsigned i = 2; i < n; ++i)
    if (!ma5_hv_write(&p->hv_port, start+i-2, cmd[i]))
      return 0;
  return n != 0;
}

/* The x86 pitch register discards the low code bit for both ordinary
   voices and speech. A one-bit error can shorten the HV period. */
static unsigned ma5_pitch_ratio(const channel *c) {
  unsigned code = ma5_bend_code(c->bend >> 7, c->bend_range);
  return ma5_pitch_register(code >> 7, code & 127u);
}

static int hv_live(player *p) {
  memset(p->aux, 0, sizeof p->aux);
  if (!p->hv_start || p->frame < p->hv_start)
    return 1;
  /* A replacement script mutes the previous voice one block before
     the script clock starts. Keep its release and oscillator state. */
  if (p->frame + 48 == p->hv_tick) {
    if (!ma5_hv_write(&p->hv_port, 536, 0xa0))
      return 0;
    if (!p->hv_due) {
      /* No new service request. Preserve the noise state until restart. */
      p->hv_start = 0;
      return 1;
    }
  }
  if (p->hv_due && p->frame >= p->hv_due) {
    hv_next_tick(p);
    if (!hv_step(p))
      return 0;
  }
  const int16_t *waves[32];
  for (int i = 0; i < 32; ++i)
    waves[i] = p->waves.wave[i];
  channel *c = p->ch + p->hv_channel;
  unsigned pan[2];
  pan_head(c, pan);
  unsigned gain = ma5_gain_head(c->gain_pos, c->gain_target);
  /* The last latched samples during mute use the unboosted bus. */
  unsigned bus = p->bus_gain * (p->hv_port.mute ? 1 : 8);
  return ma5_hv_block(&p->hv_port, waves, bus, ma5_gain_scale(gain),
                      ma5_gain_scale(pan[0]), ma5_gain_scale(pan[1]),
                      ma5_pitch_ratio(c),
                      p->aux[0], p->aux[1], 48);
}

/* The x86 emulator can read an uninitialized RAM waveform. A private
   initial state may be supplied without loading the emulator or its heap. */
static int16_t initial_ws15[1024];
static int load_ws15(const char *path) {
  FILE *fp = fopen(path, "rb");
  if (!fp)
    return 0;
  uint8_t data[2049];
  size_t n = fread(data, 1, sizeof data, fp);
  int valid = n == 2048 && !ferror(fp);
  fclose(fp);
  if (!valid)
    return 0;
  for (unsigned i = 0; i < 1024; i++) {
    int v = data[2 * i] + 256 * data[2 * i + 1];
    initial_ws15[i] = (int16_t)(v >= 32768 ? v - 65536 : v);
  }
  return 1;
}
static unsigned clamp(unsigned x, unsigned max) { return x > max ? max : x; }
static unsigned be32(const uint8_t *p) {
  return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | p[2] << 8 | p[3];
}
/* Both stereo decoders alternate 0 and 8. The fill pattern starts
   again at the next transfer, even when the last payload was odd. */
static unsigned pad_code(unsigned channels, unsigned sample, size_t n,
                         uint64_t boundary) {
  if (channels == 1)
    return (sample & 1) * 8;
  unsigned byte = sample / 2;
  return ((byte - (byte < boundary ? n : boundary)) & 1) * 8;
}
static int decode_clip(clip *s, const uint8_t *p, size_t n, int reference) {
  if (n <= 3 || s->pcm)
    return 0;
  unsigned type = p[0] & 127;
  s->channels = (p[0] & 128) ? 2 : 1;
  s->rate = p[1] * 256 + p[2];
  if (!s->rate)
    return 0;
  unsigned code = ma5_wt_pitch_code(s->rate, 60);
  s->step = ((code & 1023) + 1024) << (1 + (code >> 10));
  n -= 3;
  p += 3;
  unsigned count;
  switch (type) {
  case 0x20:
  case 0x28:
    count = (unsigned)n * 2;
    if (reference) {
      s->duration = ma5_adpcm_ms((unsigned)n, s->step * s->channels) * 48;
      /* The HV service checks the nominal payload on a four-ms grid.
         Interpolation and normal refill still use the quantized pitch. */
      uint64_t rate = (uint64_t)s->rate * s->channels;
      s->payload_ms = (((uint64_t)n * 500 + rate - 1) / rate) * 4;
      /* On long clips the quantized cursor can still be reading the
         payload when the nominal service deadline is reached. */
      uint64_t cursor_ms = ((uint64_t)n << 17) / (48ull * s->step * s->channels);
      if (cursor_ms > s->payload_ms)
        s->payload_ms = cursor_ms;
      count = (unsigned)((s->duration * s->step + 65535) >> 16) * s->channels;
    }
    break;
  case 0x01:
  case 0x11:
  case 9:
    count = (unsigned)n;
    break;
  case 3:
    count = (unsigned)n / 2;
    break;
  default:
    return 0;
  }
  s->frames = count / s->channels;
  if (!s->frames)
    return 0;
  s->pcm = malloc(((size_t)count + s->channels) * sizeof(int16_t));
  if (!s->pcm)
    return 0;
  ma_adpcm state[2] = {MA_ADPCM_INIT, MA_ADPCM_INIT};
  uint64_t boundary = reference && s->channels == 2
                          ? ma5_stereo_fill_end((unsigned)n, s->step)
                          : ma5_adpcm_bytes((unsigned)n);
  for (unsigned j = 0; j < count; j++) {
    if (type == 0x20 || type == 0x28) {
      unsigned code = j / 2 < n ? (unsigned)p[j / 2] >> (4 * (j & 1))
                                : pad_code(s->channels, j, n, boundary);
      s->pcm[j] = ma_adpcm_step(&state[j % s->channels], code);
    } else if (type == 3)
      s->pcm[j] = (int16_t)(p[2 * j] | p[2 * j + 1] << 8);
    else
      s->pcm[j] = (int16_t)(((int)p[j] - (type == 17    ? 128
                                          : p[j] >= 128 ? 256
                                                        : 0)) *
                            256);
  }
  for (unsigned lane = 0; lane < s->channels; lane++) {
    s->pcm[count + lane] = s->pcm[count - s->channels + lane];
    if (reference && (type == 0x20 || type == 0x28)) {
      unsigned code = pad_code(s->channels, count + lane, n, boundary);
      s->pcm[count + lane] = ma_adpcm_step(state + lane, code);
    }
  }
  return 1;
}

/* The stream service clock also runs without external speech banks. */
static unsigned hv_service_duration(unsigned ticks) {
  uint64_t ms = ma5_hv_tick_ms(ticks > UINT32_MAX - 2 ? UINT32_MAX : ticks + 2);
  return ms > UINT32_MAX ? UINT32_MAX : (unsigned)ms;
}

static unsigned hv_script_ms(const uint8_t *s, size_t n) {
  unsigned ticks;
  if (ma5_hv_script(s, n, NULL, 0, &ticks))
    return hv_service_duration(ticks);
  /* Scripts with unimplemented controls retain the older estimate. */
  unsigned speed = 50, steps = 0;
  int join = 0;
  for (size_t k = 4; k < n; k++) {
    unsigned c = s[k];
    if ((c == 'S' || c == 's') && k + 2 < n && s[k+1] >= '0' && s[k+1] <= '9' &&
        s[k+2] >= '0' && s[k+2] <= '9') {
      unsigned value = 10 * (s[k+1] - '0') + s[k+2] - '0';
      speed = value > 57 ? 57 : value;
      k += 2;
      continue;
    }
    if ((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc)) {
      if (++k == n)
        break;
      c = (c << 8) | s[k];
    }
    unsigned unit = 58 - speed;
    if (c >= 0x829f && c <= 0x82f1) {
      int small = (c <= 0x82a7 && (c & 1)) ||
                  c == 0x82e1 || c == 0x82e3 || c == 0x82e5;
      if (!small || !join)
        steps += unit;
      join = !small;
    } else {
      join = 0;
      if (c == 0x817c || c == 0x815b || c == 0x8160 || c == '-')
        steps += unit;
      else if (c == ' ' || c == 0x8140)
        steps += 60 - speed;
      else if (c == '.')
        steps += 2 * (60 - speed);
    }
  }
  return steps ? hv_service_duration(steps) : 0;
}

static void hv_scripts(player *p, const uint8_t *data, size_t size) {
  for (size_t i = 0; i + 8 <= size;) {
    const uint8_t *tag = data + i, *v = tag + 8;
    size_t n = be32(tag + 4);
    if (n > size - i - 8)
      return;
    if (!memcmp(tag, "Mhvs", 4) && n >= 5 && !memcmp(v, "CH\0\1", 4) &&
        v[4] < 16)
      p->hv_channel = v[4];
    if (!memcmp(tag, "HVP", 3)) {
      for (size_t j = 0; j + 8 <= n;) {
        size_t bytes = be32(v + j + 4);
        if (bytes > n - j - 8)
          return;
        if (!memcmp(v+j, "HVD", 3) && bytes >= 48)
          for (size_t k = 0; k + 48 <= bytes; k += 48) {
            const uint8_t *entry = v+j+8+k;
            if (entry[0] < 128 && !entry[1])
              p->hv_profiles[entry[0]] = entry+2;
          }
        j += bytes + 8;
      }
    }
    if (!memcmp(tag, "Mhsc", 4)) {
      for (size_t j = 0; j + 8 <= n;) {
        const uint8_t *script = v + j, *text = script + 8;
        size_t len = be32(script + 4);
        if (len > n - j - 8)
          return;
        if (!memcmp(script, "Msc", 3) && script[3] < 128 && len >= 4 &&
            !memcmp(text, "HV#J", 4)) {
          p->script[script[3]] = text;
          p->script_len[script[3]] = len;
          p->hv_sustain[script[3]] = hv_script_ms(text, len);
        }
        j += 8 + len;
      }
    }
    i += 8 + n;
  }
}
static void streams(player *p, const uint8_t *data, size_t size) {
  p->hv_channel = 255;
  /* The outer file was validated before this pass. */
  for (size_t i = 8; i + 8 <= size;) {
    size_t n = be32(data + i + 4);
    if (n > size - i - 8)
      return;
    /* CNTI content type selects the extra FIFO pages (FM 0x110, WT 0x170).
       SysEx 07 alone does not determine the slot count. */
    if (n >= 2 && !memcmp(data + i, "CNTI", 4))
      p->extra_pages = ma5_extra_pages(data[i + 9]);
    if (!memcmp(data + i, "MTR", 3)) {
      const uint8_t *body = data + i + 8;
      if (n >= 4 && body[2] == body[3]) {
        if (body[2] == 3)
          p->fifo_tick = 5;
        /* The sequencer encodes 20 ms as two 10 ms FIFO ticks. */
        if (body[2] == 16 || body[2] == 17)
          p->fifo_tick = 10;
      }
      for (size_t j = body[0] == 3 ? 36 : 20; j + 8 <= n;) {
        size_t len = be32(body + j + 4);
        if (len > n - j - 8)
          return;
        if (!memcmp(body + j, "Mthv", 4))
          hv_scripts(p, body + j + 8, len);
        if (!memcmp(body + j, "Mtsp", 4)) {
          const uint8_t *q = body + j + 8;
          for (size_t k = 0; k + 8 <= len;) {
            size_t bytes = be32(q + k + 4);
            if (bytes > len - k - 8) {
              p->unknown++;
              break;
            }
            if (!memcmp(q + k, "Mwa", 3))
              p->declared[q[k + 3]] = 1;
            if (memcmp(q + k, "Mwa", 3) ||
                !decode_clip(p->clips + q[k + 3], q + k + 8, bytes,
                             p->reference_mode))
              p->unknown++;
            k += 8 + bytes;
          }
        }
        j += 8 + len;
      }
    }
    i += 8 + n;
  }
}
static void mix_streams(player *p, int32_t *l, int32_t *r, unsigned n) {
  for (int j = 0; j < 4; j++) {
    playback *v = p->stream + j;
    clip *s = v->source;
    if (!s || p->frame >= v->audio_end || p->frame >= v->end || p->frame + n <= v->begin)
      continue;
    /* HV control callbacks also service the mono stream ring. The
       callback after payload exhaustion can precede the 128-byte IRQ.
       One ms for the stream latch and one for the rounded read cursor.
       The initial HV latch is not itself a stream service callback. */
    if (p->hv_ms && s->channels == 1 && s->payload_ms &&
        p->frame >= v->begin + (s->payload_ms + 1) * 48 &&
        p->frame > p->hv_tick && p->frame - p->hv_tick < p->hv_ms * 48ull &&
        !(p->frame % 48) && ma5_hv_service_ms((uint32_t)((p->frame - p->hv_tick) / 48))) {
      v->end = p->frame;
      continue;
    }
    channel *c = &p->ch[v->ch];
    unsigned a = ma2_attenuation(c->vol) + ma2_attenuation(c->exp) +
                 ma2_attenuation(p->master) + ma2_attenuation(v->velocity);
    ma2_pcm gain = {0};
    if (p->model == 5) {
      unsigned level =
          p->reference_mode
              ? ma5_level(p->master, v->velocity)
              : ma5_level(ma5_level(ma5_level(c->vol, p->master), c->exp),
                          v->velocity);
      uint32_t pair[2];
      unsigned pan = p->stream_pan[s - p->clips];
      /* Stream gains latch once per ms, not at the FM block split. */
      if (p->reference_mode && c->gain_set) {
        if (p->frame % 48 == 0) {
          unsigned pos[2];
          pan_head(c, pos);
          ma5_gain_ramp(p->stream_pair[j], 1024, level, pos,
                        pan < 128, pan >> 2, pan == 128);
        }
        memcpy(pair, p->stream_pair[j], sizeof pair);
      } else {
        ma5_gain(pair, 127, level, c->pan, pan < 128, pan >> 2, pan == 128);
      }
      gain.left = (pair[0] * p->bus_gain) >> 15;
      gain.right = (pair[1] * p->bus_gain) >> 15;
    } else {
      ma2_pcm_gain(&gain, clamp(a, 192), c->pan);
    }
    for (unsigned k = 0; k < n && p->frame + k < v->end; k++) {
      if (p->frame + k < v->begin)
        continue;
      uint64_t frame = p->frame + k - v->begin;
      uint64_t idx =
          p->reference_mode ? (frame * s->step) >> 16 : frame * s->rate / RATE;
      if (idx >= s->frames) {
        v->source = NULL;
        break;
      }
      const int16_t *src = s->pcm + idx * s->channels;
      for (int side = 0; side < 2; side++) {
        unsigned lane = side ? s->channels - 1 : 0;
        int x = src[lane];
        if (p->reference_mode) {
          /* M5_EmuHw 18e59: interpolate before the Q15 stream gain. */
          if (idx + 1 < s->frames || s->channels == 1 || s->duration) {
            unsigned frac = (frame * s->step) & 65535;
            x += (int)(((int64_t)(src[lane + s->channels] - x) * frac) >> 16);
          }
          x = (x * 32767) >> 15;
        }
        int g = side ? gain.right : gain.left;
        (side ? r : l)[k] += p->stream_scale * ((x * g) >> 15);
      }
    }
  }
}

static void gain5(player *p, int j) {
  slot *s = p->slots + j;
  channel *c = p->ch + s->channel;
  /* M5_EmuSmw5 c4de0. Unity device volume still rounds via attenuation. */
  unsigned velocity = ma5_level(s->velocity, 127);
  unsigned gain = ma5_gain_head(c->gain_pos, c->gain_target);
  unsigned pan[2];
  pan_head(c, pan);
  uint32_t pair[2];
  if (j < FM) {
    uint8_t *v = p->fm[j].control.v;
    ma5_gain_ramp(pair, gain, velocity, pan, v[6], v[5],
                  p->bypass[j]);
    for (int side = 0; side < 2; side++)
      pair[side] = (pair[side] * p->bus_gain) >> 15;
    memcpy(v + 408, pair, 8);
  } else {
    uint8_t *v = p->wt[(j - FM) / 8].wt[j % 8].v;
    ma5_gain_ramp(pair, gain, velocity, pan, v[66], v[64],
                  p->bypass[j]);
    memcpy(v + 56, pair, 8);
  }
}

static void set_gain_target(channel *c, unsigned master) {
  c->gain_target = ma5_gain_index(ma5_level(ma5_level(c->vol, master), c->exp));
}

static void controls(player *p, int j) {
  slot *s = p->slots + j;
  channel *c = p->ch + s->channel;
  unsigned a = ma2_attenuation(c->vol) + ma2_attenuation(c->exp) +
               ma2_attenuation(p->master) + ma2_attenuation(s->velocity);
  a = clamp(a, 192);
  unsigned ratio;
  if (p->model == 5) {
    /* M5_EmuHw 4354 drops bit zero of the 12-bit FIFO multiplier. */
    ratio = ma5_pitch_ratio(c);
    set_gain_target(c, p->master);
    ma5_pan_indices(c->pan_target, c->pan);
    if (!c->gain_set || !p->reference_mode) {
      c->gain_pos = c->gain_target;
      memcpy(c->pan_pos, c->pan_target, sizeof c->pan_pos);
    }
    c->gain_set = 1;
  } else
    ratio = (unsigned)llround(
        65536.0 * exp2(((int)c->bend - 8192) * c->bend_range / 98304.0));
  if (j < FM) {
    ma2_fm *v = &p->fm[j].control;
    unsigned key = p->model == 5 ? ma5_fm_tuned(s->key, s->tuning) : ma2_note(s->key);
    ma2_volume(v, a);
    ma2_pan(v, c->pan);
    if (p->model == 5)
      gain5(p, j);
    ma2_pitch(v, key >> 16, key & 65535, ratio);
    ma2_vibrato(v, c->mod);
    ma2_sustain(v, c->pedal);
  } else {
    ma2_wt *v = &p->wt[(j - FM) / 8].wt[j % 8];
    ma2_wt_volume(v, a);
    ma2_wt_pan(v, c->pan);
    if (p->model == 5)
      gain5(p, j);
    ma2_wt_pitch(v, (unsigned)llround(65536 * exp2(((int)s->key - 60) / 12.0)),
                 ratio);
    if (p->model == 5 && p->wt_hz[j - FM]) {
      unsigned code = ma5_wt_tuned(p->wt_hz[j - FM], s->key, s->tuning);
      v->v[44] = code >> 10;
      v->v[46] = (uint8_t)code;
      v->v[47] = (code >> 8) & 3;
    }
    ma2_wt_vibrato(v, c->mod);
    ma2_wt_sustain(v, c->pedal);
  }
}
static void release(player *p, int j) {
  slot *s = p->slots + j;
  if (!s->active || s->released)
    return;
  s->released = 1;
  if (p->filtered[j]) {
    for (int k = 0; k < 4; k++) {
      /* On MA5 an FM operator with XOF set ignores key-off on both
         the amplitude envelope and its own filter envelope. */
      if (p->reference_mode && j < FM &&
          p->fm[j].control.v[28 + 84 * k + 15])
        continue;
      p->filters5[j][k].stage = MA7_RELEASE;
    }
  }
  if (j < FM)
    ma2_key(&p->fm[j].control, 0);
  else
    ma2_wt_key(&p->wt[(j - FM) / 8].wt[j % 8], 0);
}
static int advance_gain(unsigned *current, unsigned target, unsigned n) {
  if (*current == target)
    return 0;
  *current = ma5_gain_next(*current, target, n);
  return 1;
}
/* M5_EmuSmw5 0xd8850 queues command 0x14 by channel and clip.
   Stealing the audio lane does not cancel its scheduled command. */
static void stream_release(player *p) {
  size_t used = 0;
  for (size_t i = 0; i < p->stream_count; ++i) {
    gate g = p->stream_off[i];
    if (g.off > p->frame) {
      p->stream_off[used++] = g;
      continue;
    }
    for (int j = 0; j < 2; ++j) {
      playback *a = &p->stream[j];
      if (a->source == &p->clips[g.note] && a->ch == g.channel &&
          a->end > p->frame + 48) {
        p->stream_lane = (unsigned)j;
        a->end = p->frame + 48;
        break;
      }
    }
  }
  p->stream_count = used;
}

static int run(player *p, uint64_t until) {
  if (until > 3600ull * RATE)
    return 1;
  while (p->frame < until) {
    if (p->stream_count && !(p->frame % 48))
      stream_release(p);
    unsigned n = (unsigned)(until - p->frame);
    unsigned block = p->model == 5 ? 32 : 64;
    /* The host requests one millisecond, split into 32 + 16 frames. */
    if (p->reference_mode && p->frame % 48 == 32)
      block = 16;
    if (p->hv_mix && block > 48 - p->frame % 48)
      block = (unsigned)(48 - p->frame % 48);
    if (n > block)
      n = block;
    for (int j = 0; j < VOICES; j++) {
      slot *s = p->slots + j;
      if (!s->active || s->released)
        continue;
      if (s->off <= p->frame) {
        /* MA5 dispatches both FM and WT gates even with CC64 down.
           The voice receives sustain separately from key-off. */
        if (p->reference_mode || !p->ch[s->channel].pedal)
          release(p, j);
      } else if (s->off - p->frame < n)
        n = (unsigned)(s->off - p->frame);
    }
    int32_t l[64] = {0}, r[64] = {0};
#ifdef MA5_TRACE_BUSES
    int32_t fm_bus[2][64];
#ifdef MA5_TRACE_POLYPHONY
    unsigned sounding[64] = {0};
    int32_t previous[64] = {0};
#endif
#endif
#ifdef MA5_TRACE_PEAKS
    int32_t buses[2][2][64] = {0};
    int32_t by_ch[32][2][64] = {0}, last[2][64] = {0};
#endif
    for (int j = 0; j < VOICES; j++) {
      slot *s = p->slots + j;
#ifdef MA5_TRACE_BUSES
      if (j == FM && p->bus_out) {
        memcpy(fm_bus[0], l, n * sizeof(*l));
        memcpy(fm_bus[1], r, n * sizeof(*r));
      }
#endif
#ifdef MA5_TRACE_PEAKS
      if (j == FM) {
        memcpy(buses[0][0], l, n * sizeof(*l));
        memcpy(buses[0][1], r, n * sizeof(*r));
      }
#endif
      if (!s->active) {
        if (p->reference_mode && j < FM && p->issued[j])
          ma3_tick(&p->fm[j].control, n);
        continue;
      }
      if (p->clear_filter[j]) {
        for (int k = 0; k < (j < FM ? 4 : 1); k++)
          p->filters5[j][k].first = p->filters5[j][k].second = 0;
        p->clear_filter[j] = 0;
      }
      if (j < FM) {
        ma57_tone *t = p->fm + j;
        ma57_mix_fm(t, &p->waves, p->model, l, r, n);
        int alive = 0;
        for (int k = 0; k < 4; k++)
          alive |= t->fm.op[k].stage;
        /* The MA5 filter keeps running on zero input after operator decay. */
        if (!alive && !p->filtered[j])
          s->active = 0;
      } else {
        ma2 *m = &p->wt[(j - FM) / 8];
        ma2_wt *v = m->wt + j % 8;
        if (p->model == 5) {
          ma5_wt_tick(v, n);
          uint32_t gain[2];
          memcpy(gain, v->v + 56, 8);
          for (int side = 0; side < 2; side++)
            gain[side] = (gain[side] * p->bus_gain) >> 15;
          for (unsigned i = 0; i < n; i++) {
            int x = p->noise_mode[j - FM]
                        ? ma5_noise_sample(v, &p->wave_noise[j - FM])
                        : ma5_wt_sample(v, &p->tail[j - FM], m->samples[j % 8]);
            if (p->filtered[j])
              x = ma5_lpf_step(&p->filters5[j][0], x);
            l[i] += (int)p->wt_scale * (int32_t)(((int64_t)x * gain[0]) >> 15);
            r[i] += (int)p->wt_scale * (int32_t)(((int64_t)x * gain[1]) >> 15);
          }
        } else {
          ma3_wt_tick(v, n);
          ma2_wt_add(v, m->samples[j % 8], l, r, n);
        }
        /* A filtered WT slot continues clocking on zero input. */
        if (!v->v[104] && !(p->reference_mode && p->filtered[j]))
          s->active = 0;
      }
#if defined(MA5_TRACE_BUSES) && defined(MA5_TRACE_POLYPHONY)
      for (unsigned i = 0; i < n; i++) {
        sounding[i] += previous[i] != l[i];
        previous[i] = l[i];
      }
#endif
#ifdef MA5_TRACE_PEAKS
      for (unsigned i = 0; i < n; i++) {
        by_ch[s->channel][0][i] += l[i] - last[0][i];
        by_ch[s->channel][1][i] += r[i] - last[1][i];
        last[0][i] = l[i];
        last[1][i] = r[i];
      }
#endif
    }
#ifdef MA5_TRACE_PEAKS
    memcpy(buses[1][0], l, n * sizeof(*l));
    memcpy(buses[1][1], r, n * sizeof(*r));
#endif
    /* At an explicit stop the synth is muted immediately. An active
       stream latches its stop on the next millisecond, just like a gate.
       Keep the original score limit for scheduling and speech service. */
    if (p->cue_stop && p->frame == p->limit) {
      for (int j = 0; j < 4; ++j) {
        const playback *v = p->stream + j;
        if (v->source && v->begin < p->frame && p->frame < v->end &&
            p->frame < v->audio_end)
          p->stream_tail = 48;
      }
    }
    uint64_t output_end = p->limit + p->stream_tail;
    int tail = p->frame >= p->limit && p->frame < output_end;
    if (tail) {
      memset(l, 0, sizeof l);
      memset(r, 0, sizeof r);
    }
    mix_streams(p, l, r, n);
    int16_t pcm[128];
    unsigned begin = p->frame < p->first ? (unsigned)(p->first - p->frame) : 0;
    if (begin > n)
      begin = n;
    unsigned end = p->frame >= output_end      ? 0
                   : output_end - p->frame < n ? (unsigned)(output_end - p->frame)
                                             : n;
#ifdef MA5_TRACE_BUSES
    if (p->bus_out) {
      for (unsigned i = begin; i < end; i++) {
#ifdef MA5_TRACE_POLYPHONY
        p->all64 += sounding[i] == 64;
#endif
        int32_t pair[4] = {tail ? 0 : fm_bus[0][i], tail ? 0 : fm_bus[1][i], l[i], r[i]};
        if (fwrite(pair, sizeof pair, 1, p->bus_out) != 1)
          return 1;
      }
    }
#endif
#ifdef MA5_TRACE_BUSES
    if (p->hv_commands && !(p->frame % 48) && !hv_output(p))
      return 1;
#endif
    if (p->hv_enabled && !(p->frame % 48) && !hv_live(p))
      return 1;
    for (unsigned j = 2 * begin; j < 2 * end; j++) {
      int x = ((j & 1) ? r : l)[j / 2];
      int32_t aux = 0;
      if (p->hv_mix && !tail)
        aux = p->aux[j & 1][p->frame % 48 + j / 2];
      if (!p->reference_mode)
        x /= 4;
      int64_t mixed = (int64_t)x + aux;
      unsigned mag = (unsigned)(mixed < 0 ? -mixed : mixed);
      if (mag > p->peak)
        p->peak = mag;
      if (mixed > 32767 || mixed < (p->model == 5 ? -32767 : -32768)) {
        p->clipped++;
#ifdef MA5_TRACE_PEAKS
        unsigned side = j & 1, i = j / 2;
        int fm = buses[0][side][i], dry = buses[1][side][i];
        fprintf(stderr, "%llu,%u,%d,%d,%d", (unsigned long long)p->frame + i,
                side, fm, dry - fm, (side ? r : l)[i] - dry);
        for (int ch = 0; ch < 32; ch++)
          fprintf(stderr, ",%d", by_ch[ch][side][i]);
        fputc('\n', stderr);
#endif
      }
      pcm[j] = p->model == 5 ? ma5_mix_output(x, aux, 0xf8, 1)
               : x > 32767   ? 32767
               : x < -32768  ? -32768
                             : x;
      /* The Windows capture path applies unity-minus-one after saturation. */
      if (p->reference_mode)
        pcm[j] = ((int32_t)pcm[j] * 32767) >> 15;
    }
    if (p->out && end > begin &&
        fwrite(pcm + 2 * begin, 4, end - begin, p->out) != end - begin)
      return 1;
    /* M5_EmuHw 1284: one gain index per frame, sampled at block start. */
    if (p->reference_mode) {
      for (unsigned ch = 0; ch < 32; ch++) {
        channel *c = p->ch + ch;
        int changed = advance_gain(&c->gain_pos, c->gain_target, n);
        for (int side = 0; side < 2; side++)
          changed |= advance_gain(&c->pan_pos[side], c->pan_target[side], n);
        if (!changed)
          continue;
        for (int j = 0; j < VOICES; j++)
          if (p->slots[j].active && p->slots[j].channel == ch)
            gain5(p, j);
      }
    }
    p->frame += n;
  }
  return 0;
}
static int allocate(player *p, int wave, int filter) {
  int first = wave ? FM : 0, last = wave ? VOICES : p->model == 7 ? FM : 32;
  if (p->reference_mode) {
    last = first + ma5_slot_count(p->extra_pages, wave);
    if (filter) {
      if (p->slots[first].active && !p->slots[first].released &&
          p->slots[first].off > p->frame)
        p->steals++;
      return first;
    }
    if (p->filter_ch < 16 || p->filters)
      first++;
  }
  int best = first;
  for (int j = first; j < last; j++) {
    slot *s = p->slots + j, *b = p->slots + best;
    if (p->reference_mode) {
      /* FIFO of released slots. Simultaneous gates retain issue order.
         A decayed oscillator can remain assigned until the gate closes. */
      if (!p->issued[j])
        return j;
      uint64_t at = s->off, bt = b->off;
      /* When all slots are held, steal in issue order. */
      if (at > p->frame)
        at = UINT64_MAX;
      if (bt > p->frame)
        bt = UINT64_MAX;
      const unsigned *order = at == UINT64_MAX ? p->note_order : p->issued;
      if (at < bt || (at == bt && order[j] < order[best]))
        best = j;
      continue;
    }
    if (!s->active)
      return j;
    if (s->released > b->released ||
        (s->released == b->released && s->start < b->start))
      best = j;
  }
  if (p->slots[best].active && !p->slots[best].released &&
      p->slots[best].off > p->frame)
    p->steals++;
  return best;
}
static void latch_initial_levels(player *p) {
  for (int i = 0; i < 16; i++) {
    channel *q = p->ch + i;
    ma5_pan_indices(q->pan_pos, q->pan);
    ma5_pan_indices(q->pan_target, q->pan);
    q->gain_set = 1;
    q->gain_pos = q->gain_target =
        ma5_gain_index(ma5_level(ma5_level(q->vol, p->master), q->exp));
  }
}
static int exclusive(player *p, const ma_event *e) {
  const uint8_t *v = e->data;
  size_t n = e->length;
  if (p->model == 5 && n >= 6 && !memcmp(v, "\x43\x79\x06\x7f", 4)) {
    if (n == 6 && v[4] == 127)
      return 0;
    /* Input is a private copy. Compact within the consumed SysEx only,
       preserving the score cursor and all subsequent event offsets. */
    uint8_t *dst = p->input + (v - p->input);
    unsigned head = v[4] == 1 ? 10 : v[4] == 3 ? 7 : 0;
    if (head && n > head + 1) {
      size_t z = ma5_unpack7(dst + head, n - head - 1, v + head, n - head - 1);
      n = head + z + 1;
      dst[n - 1] = 247;
    }
    dst[2] = 7;
  }
  if (n < 7 || v[0] != 67 || v[1] != 121 || v[3] != 127 ||
      (v[2] != 7 && v[2] != 8)) {
    p->unknown++;
    return 0;
  }
  int m7 = v[2] == 8;
  unsigned cmd = v[4];
  if (p->reference_mode && !m7 && e->setup && cmd == 7 &&
      n == 7 && v[5] <= 2 && v[6] == 247) {
    p->stream_lanes = v[5];
  } else if (!m7 && cmd == 13 && n == 7 && v[5] < 16) {
    p->filter_ch = v[5];
  } else if (!m7 && cmd == 11 && n == 9 && v[5] >= 1 && v[5] <= 32 &&
             v[6] <= 2) {
    p->stream_pan[v[5]] = v[6] == 0 ? (v[7] & 127) : v[6] == 1 ? 255 : 128;
  } else if (cmd == (m7 ? 32u : 0u)) {
    p->master = v[5] & 127;
    /* The initial master write commits the channel levels. Subsequent
       CC7/CC10 writes at the same timestamp ramp from these values. */
    if (p->reference_mode && !p->frame && !p->started)
      latch_initial_levels(p);
    /* A master write updates all 16 channel registers. Ramps continue
       while a channel has no assigned oscillator. */
    if (p->reference_mode)
      for (unsigned ch = 0; ch < 16; ch++)
        if (p->ch[ch].gain_set)
          set_gain_target(p->ch + ch, p->master);
    for (int j = 0; j < VOICES; j++)
      if (p->slots[j].active)
        controls(p, j);
  } else if (cmd == (m7 ? 35u : 3u) && n > 8 && v[5] < 128 && v[6] < 5) {
    sample *s = p->samples + v[5];
    if (s->p || n > 131080) {
      p->unknown++;
      return 0;
    }
    s->p = calloc(65536, sizeof *s->p);
    if (!s->p)
      return 1;
    s->n = ma2_decode(v[6], v + 7, n - 8, s->p, 65535);
    if (!s->n)
      p->unknown++;
  } else if (cmd == (m7 ? 33u : 1u) && n > 12) {
    if (p->count == MAX_PATCH)
      return 1;
    unsigned off = m7 ? 11 : 10;
    uint8_t type = v[off - 1];
    if (type > (m7 ? 7 : 3)) {
      p->unknown++;
      return 0;
    }
    if (type >= 2)
      p->filters++;
    if (type >= 2 && !m7)
      off += 27;
    if (n <= off + 1) {
      p->unknown++;
      return 0;
    }
    patch *t = &p->bank[p->count++];
    *t = (patch){v[5], v[6],   v[7],    v[8],       type,
                 v[2], v[off], v + off, n - off - 1};
  } else if (cmd != (m7 ? 34u : 7u))
    p->unknown++;
  return 0;
}
static unsigned char rom7[65536];
static int have_rom;
static size_t rom_sample(unsigned id, int16_t *out) {
  static const unsigned offsets[] = {
      0x301c, 0x2a4e, 0x31f2, 0x38d6, 0x3b42, 0x4cae, 0x41c0, 0xd4b4,
      0xdc74, 0xcbf2, 0xdf52, 0xe240, 0xd17e, 0xe686, 0xe81a, 0xe9e4,
      0xeb92, 0xef8c, 0xf790, 0xfb84, 0xfd76, 0xf55c, 0x560e, 0x637e,
      0x74aa, 0x8646, 0x95b6, 0xa814, 0xbbca};
  unsigned begin = offsets[id - 128], end = sizeof rom7;
  for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; i++)
    if (offsets[i] > begin && offsets[i] < end)
      end = offsets[i];
  return ma2_decode(0, rom7 + begin, end - begin, out, 65535);
}

/* Factory VOM5 banks are local user data. Keep the backing buffers alive for
   as long as their indexed patch payloads may be referenced. */
static patch factory[2][11][128];
static uint8_t drum_pad[11][128];
static uint8_t banks[2][262144];
static int load_bank(const char *path, unsigned slot) {
  FILE *fp = fopen(path, "rb");
  if (!fp)
    return 0;
  uint8_t *b = banks[slot];
  size_t size = fread(b, 1, sizeof banks[slot], fp);
  int ok = !ferror(fp) && fgetc(fp) == EOF;
  fclose(fp);
  if (!ok || size < 8 || memcmp(b, "VOM5", 4) || be32(b + 4) > size - 8)
    return 0;
  size_t end = 8 + be32(b + 4);
  if (end == 8)
    return 0;
  for (size_t i = 8; i < end;) {
    if (end - i < 19)
      return 0;
    unsigned len = b[i + 17] * 256u + b[i + 18];
    i += 19;
    if (len > end - i || len < 5)
      return 0;
    uint8_t *v = b + i;
    if ((v[0] != 124 && v[0] != 125) || v[2] > 127 || v[3] > 127 ||
        !((v[4] == 0 && len == 36) || (v[4] == 1 && len == 21)))
      return 0;
    unsigned drum = v[0] == 125, group = drum ? v[2] : v[1],
             key = drum ? v[3] : v[2];
    if (group > 10)
      return 0;
    if (drum)
      drum_pad[group][key] = (key < 24 || key > 84) &&
                             !memcmp(b + i - 19 + 2, "Default", 8);
    factory[drum][group][key] =
        (patch){v[0], v[1], v[2], v[3], v[4], 7, v[5], v + 5, len - 5};
    i += len;
  }
  return 1;
}
static void adjust_filter(player *p, int j) {
  const uint8_t *raw = p->filter_data[j];
  if (!raw || p->slots[j].channel != p->filter_ch)
    return;
  for (int k = 0; k < (j < FM ? 4 : 1); k++)
    ma5_filter_control(&p->filters5[j][k], raw, p->resonance, p->cutoff);
}
static uint64_t event_frame(const player *p, uint64_t ms) {
  uint64_t origin = p->first / 48;
  if (p->reference_mode && ms > origin) {
    uint64_t elapsed = ms - origin;
    if (p->fifo_tick == 10)
      ms = origin + ma5_fifo_ms10(elapsed);
    else if (p->fifo_tick == 5)
      ms = origin + ma5_fifo_ms5(elapsed);
    else
      ms = origin + ma5_fifo_ms(elapsed);
  }
  return ms * 48;
}
static uint64_t gate_frame(const player *p, const ma_event *e) {
  return event_frame(p, e->ms + e->gate) + 48ull * p->gate_delay;
}
/* Each note schedules its own key-off. A retrigger may consume the
   earlier gate, leaving a later one to release a subsequent note.
   Simultaneous releases keep the order of the original gate writes. */
static void schedule_gate(player *p, int j, gate next) {
  slot *s = p->slots + j;
  if (!p->reference_mode) {
    p->issued[j] = next.order;
    return;
  }
  p->note_order[j] = next.order;
  size_t used = 0;
  for (size_t i = 0; i < p->gate_count; i++) {
    gate g = p->pending[i];
    if (g.off <= p->frame)
      continue;
    if (g.channel == next.channel && g.note == next.note &&
        (g.off < next.off || (g.off == next.off && g.order < next.order))) {
      gate tmp = next;
      next = g;
      g = tmp;
    }
    p->pending[used++] = g;
  }
  p->gate_count = used;
  s->off = next.off;
  p->issued[j] = next.order;
}

static int note(player *p, const ma_event *e) {
  unsigned ch = e->channel, note = e->a;
  channel *c = &p->ch[ch];
  const patch *t = NULL;
  int drum = c->bank == 125 || (c->bank == 0 && ch == 9);
  for (unsigned i = p->count; i; i--) {
    const patch *v = &p->bank[i - 1];
    /* The extended FM page uses two operators per voice. Ignore a
       four-operator FM definition rather than shadowing the factory bank. */
    if (p->reference_mode && (p->extra_pages & MA5_EXTRA_FM) && v->format == 7 &&
        v->type == 0 && v->size >= 3 && (v->payload[2] & 7) >= 2)
      continue;
    if (v->bank == c->bank && v->sub == c->sub && v->program == c->program &&
        (drum ? note == v->note
              : v->format != 8 || !(v->note & 128) ||
                    (note >= (v->note & 127) && note <= v->payload[-2]))) {
      t = v;
      break;
    }
  }
  /* M5_EmuSmw5 100d88e0 dispatches drum keys 0..12 and 92..110
     to stream slots 0..31. Unassigned slots emit command 0x1e. */
  unsigned clip_id = note + 1;
  int stream_key = drum && !t && p->clips[clip_id].pcm;
  if (p->model == 5) {
    stream_key = drum && (note < 13 || note >= 92);
    if (note >= 92)
      clip_id = note - 79 + 1;
    if (stream_key && (clip_id > 32 || !p->clips[clip_id].pcm)) {
      if (clip_id <= 32 && p->declared[clip_id])
        return 0;
      p->inactive_streams++;
      return 1;
    }
  }
  if (stream_key) {
    if (p->model == 5 && p->reference_mode) {
      /* Stereo transitions stop both lanes. When full, replace the
         first issued stream, even for simultaneous triggers. */
      if (!p->stream_lanes) {
        p->muted_streams++;
        return 1;
      }
      stream_release(p);
      if (p->stream_count == p->stream_capacity) {
        size_t cap = p->stream_capacity ? 2 * p->stream_capacity : 8;
        if (cap < p->stream_capacity || cap > SIZE_MAX / sizeof(gate))
          return 0;
        gate *more = realloc(p->stream_off, cap * sizeof(gate));
        if (!more)
          return 0;
        p->stream_off = more;
        p->stream_capacity = cap;
      }
      p->stream_off[p->stream_count++] =
          (gate){ch, clip_id, p->triggers, gate_frame(p, e)};
      playback *oldest = NULL;
      unsigned active = 0;
      for (int i = 0; i < 4; i++) {
        playback *v = &p->stream[i];
        if (!v->source || v->end <= p->frame)
          continue;
        if (p->clips[clip_id].channels == 2 || v->source->channels == 2) {
          v->end = p->frame;
          continue;
        }
        if (v->end == p->frame + 48)
          continue;
        if (!oldest || v->serial < oldest->serial)
          oldest = v;
        active++;
      }
      if (active >= p->stream_lanes)
        oldest->end = p->frame;
    }
    int j = 0;
    uint64_t end = gate_frame(p, e);
    if (p->model == 5 && p->reference_mode) {
      /* The last released lane is preferred. Only a reused lane
         loses its final millisecond before the control latch. */
      j = (int)p->stream_lane;
      if (p->stream[j].source && p->stream[j].end > p->frame + 48)
        j ^= 1;
      p->stream_lane = (unsigned)j;
      end = UINT64_MAX;
    } else {
      for (int i = 1; i < 4; i++)
        if (!p->stream[i].source || p->stream[i].end < p->stream[j].end)
          j = i;
      if (p->reference_mode)
        end += 48;
    }
    playback *v = &p->stream[j];
    *v = (playback){&p->clips[clip_id], p->frame, end, UINT64_MAX,
                    ch, e->b, p->triggers};
    /* Stream key-on and key-off latch one millisecond after the FIFO. */
    if (p->reference_mode) {
      v->begin += 48ull * (1 + p->latch_delay);
      if (v->source->duration)
        v->audio_end = v->begin + v->source->duration;
    }
    p->triggers++;
    return 1;
  }
  if (!t && p->model == 5 &&
      (c->bank == 0 || c->bank == 124 || c->bank == 125)) {
    /* The implicit channel-10 kit stays on the standard bank. Explicit
       bank 125 still uses the requested drum program. */
    unsigned group = drum ? (c->bank == 0 ? 0 : c->program) : c->sub;
    if (group <= 10) {
      const patch *v = &factory[drum][group][drum ? note : c->program];
      /* VM5 pads the kit outside the named keys with Default entries.
         A pad consumes no oscillator. Song-defined patches above take
         precedence, including custom keys in the same range. */
      if (p->reference_mode && drum && drum_pad[group][note])
        return 1;
      if (v->payload)
        t = v;
    }
  }
  unsigned kind = 0, key = note;
  const uint8_t *fallback = NULL;
  if (!t) {
    fallback =
        drum ? ma2_percussion(note, &kind, &key) : ma2_preset(c->program);
    if (!fallback)
      return 0;
    p->fallback++;
  } else {
    kind = t->type & 1;
    if (drum)
      key = t->base & 127;
  }
  /* A hat on the other engine must be choked explicitly. */
  if (p->reference_mode && drum && (note == 42 || note == 44 || note == 46)) {
    for (int i = kind ? 0 : FM; i < (kind ? 32 : FM + WT); i++) {
      slot *s = p->slots + i;
      if (s->active && s->channel == ch && s->off > p->frame &&
          (s->note == 42 || s->note == 44 || s->note == 46)) {
        s->active = 0;
        s->off = p->frame;
      }
    }
  }
  const uint8_t *filter = p->model == 5 && t && t->format == 7 && t->type >= 2
                              ? t->payload - 27
                              : NULL;
  /* A drum key selects the patch. The patch's base note supplies the
     filter tracking pitch, even when the WT playback key becomes 60. */
  const unsigned tracking_note = filter && drum ? t->base & 127 : note;
  /* A plain FM program on the designated AL channel still uses slot
     zero. The engine switch silences the previous filtered WT tail. */
  int plain_al_fm = p->reference_mode && !filter && !kind && !drum &&
                    p->filter_ch == ch;
  if (p->reference_mode && (filter || plain_al_fm)) {
    /* The two AL engines share the filter channel. A change of engine
       cuts the old tail. Overlapping keys on one patch retune the held
       slot without resetting its phase, sample cursor or envelopes. */
    int i = kind ? FM : 0, other = kind ? 0 : FM;
    if (p->filtered[other] && p->slots[other].channel == ch) {
      p->slots[other].active = 0;
      p->filtered[other] = 0;
    }
    slot *old = p->slots + i;
    uint8_t *patch = p->filter_patch[i];
    if (filter && old->active && !old->released && old->channel == ch &&
        old->off > p->frame && p->filtered[i] &&
        !memcmp(patch, filter, 25)) {
      unsigned offset = ma5_filter_tracking(tracking_note, filter[26]);
      patch[25] = (filter[25] & 64) | (offset >> 7);
      patch[26] = offset & 127;
      ma7_lpf targets;
      ma5_filter_voice(&targets, &p->table5, patch, &p->filter_noise[i][0]);
      for (int k = 0; k < (kind ? 1 : 4); k++)
        memcpy(p->filters5[i][k].target, targets.target, sizeof targets.target);
      adjust_filter(p, i);
      old->note = note;
      old->key = kind ? (drum ? 60 : note) : key;
      old->velocity = e->b;
      /* A shorter overlapping AL note retunes the held key without
         cancelling the longer gate. */
      uint64_t end = gate_frame(p, e);
      if (end > old->off)
        old->off = end;
      controls(p, i);
      if (kind)
        p->wt_notes++;
      else
        p->fm_notes++;
      return 1;
    }
  }
  /* In mono mode a melodic WT voice retunes in place, preserving
     sample cursor and envelope just as FM retains oscillator phase. */
  if ((c->mono || plain_al_fm) && (!kind || (p->reference_mode && !drum))) {
    for (int i = kind ? FM : 0; i < (kind ? FM + WT : 32); i++) {
      slot *old = p->slots + i;
      if (plain_al_fm && (i != 0 || p->filtered[i]))
        continue;
      if (old->active && !old->released && old->channel == ch &&
          (!p->reference_mode || old->off > p->frame)) {
        uint64_t end = gate_frame(p, e);
        /* Legato extends the gate without reallocating the oscillator.
           Equal deadlines follow the order of the replacement gates. */
        if (old->off <= end) {
          old->off = end;
          if (p->reference_mode)
            p->issued[i] = ++p->serial;
        }
        old->note = note;
        old->key = key;
        old->velocity = e->b;
        controls(p, i);
        if (kind)
          p->wt_notes++;
        else
          p->fm_notes++;
        return 1;
      }
    }
  }

  int j = -1;

  /* A repeated key retriggers its held slot, even across FIFO ticks. */
  if (p->reference_mode) {
    for (int i = kind ? FM : 0; i < (kind ? FM + WT : 32); i++) {
      slot *s = p->slots + i;
      if (!s->active || s->off <= p->frame || s->channel != ch)
        continue;
      if (s->note == note) {
        j = i;
        break;
      }
      /* A WT hat takes over any held WT hat. The previous
         key's release must not shorten the new key's gate. */
      if (kind && drum && (note == 42 || note == 44 || note == 46) &&
          (s->note == 42 || s->note == 44 || s->note == 46)) {
        j = i;
        break;
      }
    }
  }
  if (j < 0)
    j = allocate(p, kind, filter != NULL || p->filter_ch == ch);
  if (p->reference_mode) {
    slot *s = p->slots + j;
    /* FM stealing replaces the oscillator, but the sequencer still
       delivers its old channel/key gate. WT hats only inherit gates
       for a repeated key, never from another hat. */
    if (s->active && !s->released && s->off > p->frame &&
        (j < FM || (s->channel == ch && s->note == note))) {
      if (p->gate_count == p->gate_capacity) {
        size_t cap = p->gate_capacity ? 2 * p->gate_capacity : 8;
        if (cap < p->gate_capacity || cap > SIZE_MAX / sizeof(gate))
          return 0;
        gate *more = realloc(p->pending, cap * sizeof(gate));
        if (!more)
          return 0;
        p->pending = more;
        p->gate_capacity = cap;
      }
      p->pending[p->gate_count++] =
          (gate){s->channel, s->note, p->issued[j], s->off};
    }
  }
  int noise = kind && filter && (filter[0] & 2);
  if (kind) {
    uint8_t wt[40];
    unsigned sample_hz = 0;
    const uint8_t *v = fallback;
    if (t) {
      const uint8_t *src = t->payload;
      int m7 = t->format == 8;
      if (t->size < (size_t)(16 + m7))
        return 0;
      unsigned hz = src[0] * 256u + src[1];
      sample_hz = hz;
      uint8_t tmp[14];
      memcpy(tmp, src + 2, 7);
      memcpy(tmp + 7, src + 9 + m7, 7);
      tmp[13] = src[t->size - 1];
      if (ma2_unpack_wt(wt, tmp, 14, (hz * 1024 + 24000) / 48000))
        return 0;
      v = wt;
    }
    /* An all-zero WT descriptor after the sample rate still receives
       a slot and key-off in SMW5. It has no playable sample interval. */
    int empty = p->model == 5 && t && t->type == 1 && t->size == 16 &&
                !memcmp(t->payload + 2, (const uint8_t[14]){0}, 14);
    if (noise || empty) {
      /* Supply a silent range for the shared WT control initializer. */
      wt[28] = 1;
      wt[29] = wt[30] = wt[31] = 0;
    }
    unsigned id = v[32];
    if (!noise && id >= 157)
      return 0;
    static int16_t dummy[2];
    sample placeholder = {.p = dummy, .n = 1};
    sample *s = noise || empty ? &placeholder : p->samples + id;
    if (id >= 128 && !s->p) {
      s->p = calloc(65536, sizeof *s->p);
      if (!s->p)
        return 0;
      s->n = have_rom && p->model == 7 ? rom_sample(id, s->p)
             : id < 135                ? ma2_drum(id, s->p, 65535)
                                       : 0;
    }
    if (!s->n)
      return 0;
    ma2 *m = &p->wt[(j - FM) / 8];
    uint32_t phase;
    memcpy(&phase, m->wt[j % 8].v + 52, 4);
    memset(m->wt + j % 8, 0, sizeof(ma2_wt));
    if ((p->model == 5 ? ma5_wt_voice : ma2_wt_voice)(
            m, j % 8, v, 40, s->p, s->n + 1))
      return 0;
    if (p->reference_mode)
      memcpy(m->wt[j % 8].v + 52, &phase, 4);
    p->wt_hz[j - FM] = sample_hz;
    p->tail[j - FM] = (ma5_wt_tail){0};
    p->noise_mode[j - FM] = noise;
    key = drum ? 60 : note;
    ma2_wt_key(m->wt + j % 8, 1);
    p->wt_notes++;
  } else {
    ma57_tone voice;
    if (!ma57_load_fm(&voice, t ? t->payload + 1 : fallback,
                      t ? t->size - 1 : 81, t ? t->format : 0))
      return 0;
    /* The modulation clock belongs to the slot and survives SetVoice. */
    if (p->reference_mode)
      memcpy(voice.control.v + 404, p->fm[j].control.v + 404, 4);
    p->fm[j] = voice;
    ma2_key(&p->fm[j].control, 1);
    p->fm_notes++;
  }
  /* A new AL patch replaces the filter delay state on both engines.
     Retriggering the same patch retains it. Ignore per-key tracking. */
  int reload = filter && p->reference_mode &&
               (!p->filtered[j] ||
                memcmp(p->filter_patch[j] + 1, filter + 1, 24) != 0);
  if (filter && (!kind || p->reference_mode)) {
    unsigned offset = ma5_filter_tracking(tracking_note, filter[26]);
    uint8_t *patch = p->filter_patch[j];
    memcpy(patch, filter, 27);
    patch[25] = (filter[25] & 64) | (offset >> 7);
    patch[26] = offset & 127;
    filter = patch;
  }
  p->filter_data[j] = filter;
  p->filtered[j] = filter != NULL;
  p->clear_filter[j] = reload;
  if (filter) {
    for (int k = 0; k < (kind ? 1 : 4); k++) {
      ma7_lpf *f = &p->filters5[j][k];
      int32_t first = f->first, second = f->second;
      uint32_t phase = f->phase;
      int32_t random_value = f->random_value, random_target = f->random_target;
      ma5_filter_voice(f, &p->table5, filter, &p->filter_noise[j][k]);
      /* The key-on step applies the restart flag. Random FM modulation
         keeps interpolating toward the previous target across patches. */
      if (p->reference_mode) {
        f->phase = phase;
        if (!kind) {
          f->random_value = random_value;
          f->random_target = random_target;
        }
      }
      if (!kind || p->reference_mode) {
        f->first = first;
        f->second = second;
      }
    }
    if (!kind) {
      memcpy(p->fm[j].al_pitch, filter + 17, 8);
      /* The AL operator tuning remains active when bit 4 disables the
         low-pass stage. SMW5 maps this bit to FM slot byte 462. */
      p->fm[j].bypass_lpf = !(filter[0] & 0x10);
      p->fm[j].fm.filter = p->filters5[j];
    }
  }
  p->bypass[j] = t && t->format == 7 &&
                 (kind ? (t->payload[3] & 4) : (t->payload[2] & 16));
  unsigned tuning = p->reference_mode && !drum ? ma5_tuning(c->program) : 0;
  p->slots[j] = (slot){1, 0, ch, note, e->b, key, tuning, p->frame,
                       gate_frame(p, e)};
  schedule_gate(p, j, (gate){ch, note, ++p->serial, p->slots[j].off});
  adjust_filter(p, j);
  controls(p, j);
  return 1;
}
static int event(void *ctx, const ma_event *e) {
  player *p = ctx;
  uint64_t target = event_frame(p, e->ms);
  if (p->delays) {
    ma5_event_delay d = p->delays[p->event_index++];
    p->gate_delay = d.off;
    p->latch_delay = d.latch;
    target += 48ull * d.on;
    if (!p->cue_stop && target > p->limit)
      target = p->limit;
  }
  if (run(p, target))
    return 1;
  unsigned ch = e->channel;
  channel *c = &p->ch[ch];
  switch (e->status >> 4) {
  case 15:
    /* A zero-time NOP can separate the initial controller levels from
       the first ramped writes even before the first note. */
    if (p->reference_mode && !p->started && e->status == 255 && e->a == 0 &&
        p->frame == p->first)
      latch_initial_levels(p);
    return e->status == 240 ? exclusive(p, e) : 0;
  case 8:
  case 9:
    /* During a Pro05 seek, retain setup and controller events but do
       not carry a pre-cue voice or its pending key-off into playback. */
    if (p->reference_mode && p->frame < p->first)
      return 0;
    p->started = 1;
    if (e->b && e->gate && !note(p, e))
      p->skipped++;
    return 0;
  case 12:
    c->bank = c->msb;
    c->sub = c->lsb;
    c->program = e->a;
    return 0;
  case 13:
    /* The assigned HV channel writes script selection register 474.
       Other channels retain the empty-command behavior. */
    if (p->reference_mode && ch == p->hv_channel && e->a < 128) {
      p->hv_tick = p->frame + 96;
      p->hv_ms = p->hv_sustain[e->a];
      if (p->hv_enabled)
        hv_trigger(p, e->a);
    }
    if (p->model != 5)
      p->unknown++;
    return 0;
  case 14:
    /* M5_EmuSmw5 100d7de0 and 100d8ee0 consume but discard the LSB. */
    c->bend = (p->model == 5 ? 0 : e->a) + 128 * e->b;
    break;
  case 11:
    switch (e->a) {
    case 0:
      c->msb = e->b;
      return 0;
    case 32:
      c->lsb = e->b;
      return 0;
    case 1:
      c->mod = (e->b >> 5) + (p->model == 5 && e->b != 0);
      break;
    case 7:
      c->vol = e->b;
      break;
    case 10:
      if (p->reference_mode && !c->gain_set && p->first &&
          p->frame >= p->first) {
        c->gain_set = 1;
        c->gain_pos = c->gain_target =
            ma5_gain_index(ma5_level(ma5_level(c->vol, p->master), c->exp));
        ma5_pan_indices(c->pan_pos, c->pan);
      }
      c->pan = e->b;
      ma5_pan_indices(c->pan_target, c->pan);
      if (!c->gain_set)
        ma5_pan_indices(c->pan_pos, c->pan);
      break;
    case 11:
      c->exp = e->b;
      break;
    case 15:
      if (p->model != 5 || e->b > 24) {
        p->unknown++;
        return 0;
      }
      c->bend_range = e->b;
      break;
    case 71:
    case 74:
      if (p->model != 5) {
        p->unknown++;
        return 0;
      }
      if (ch == p->filter_ch) {
        if (e->a == 71)
          p->resonance = e->b;
        else
          p->cutoff = e->b;
        for (int j = 0; j < VOICES; j++)
          if (p->slots[j].active && p->filtered[j]) {
            /* A later partial AL write replaces the one-shot clear bit
               before the oscillator consumes the new register record. */
            p->clear_filter[j] = 0;
            adjust_filter(p, j);
          }
      }
      return 0;
    case 64:
      c->pedal = e->b >= 64;
      break;
    case 100:
      c->rpn1 = e->b;
      return 0;
    case 101:
      c->rpn2 = e->b;
      return 0;
    case 38:
      /* Both observed MA5 sequence dispatchers ignore Data Entry LSB. */
      if (p->model != 5)
        p->unknown++;
      return 0;
    case 6:
      if (p->model == 5 && e->b > 24)
        return 0;
      if (!c->rpn1 && !c->rpn2)
        c->bend_range = clamp(e->b, 24);
      break;
    case 126:
      if (p->model != 5) {
        p->unknown++;
        return 0;
      }
      if (!p->started && e->b == 1)
        c->mono = 1;
      return 0;
    case 121:
      if (p->model != 5 || e->b) {
        p->unknown++;
        return 0;
      }
      c->exp = 127;
      c->mod = 0;
      c->pedal = 0;
      c->bend = 8192;
      c->rpn1 = c->rpn2 = 127;
      break;
    case 120:
    case 123:
      if (p->model == 5 && e->a == 120)
        for (int i = 0; i < 4; i++)
          if (p->stream[i].ch == ch)
            p->stream[i].source = NULL;
      for (int i = 0; i < VOICES; i++)
        if (p->slots[i].channel == ch) {
          if (e->a == 120)
            p->slots[i].active = 0;
          else
            release(p, i);
        }
      return 0;
    default:
      p->unknown++;
      return 0;
    }
    break;
  default:
    p->unknown++;
    return 0;
  }
  if (p->reference_mode && c->gain_set)
    set_gain_target(c, p->master);
  for (int j = 0; j < VOICES; j++)
    if (p->slots[j].active && p->slots[j].channel == ch)
      controls(p, j);
  return 0;
}
static void le(FILE *fp, unsigned x, unsigned n) {
  for (unsigned i = 0; i < n; i++)
    fputc((x >> (8 * i)) & 255, fp);
}
static void header(FILE *fp, unsigned frames) {
  fwrite("RIFF", 1, 4, fp);
  le(fp, 36 + 4 * frames, 4);
  fwrite("WAVEfmt ", 1, 8, fp);
  le(fp, 16, 4);
  le(fp, 1, 2);
  le(fp, 2, 2);
  le(fp, RATE, 4);
  le(fp, 4 * RATE, 4);
  le(fp, 4, 2);
  le(fp, 16, 2);
  fwrite("data", 1, 4, fp);
  le(fp, frames * 4, 4);
}
static int render(int argc, char **argv, int check) {
  unsigned wt = 4, stream = 1, measured = 0;
  if (argc >= 4 && !strncmp(argv[1], "--ma5-mix=", 10)) {
    const char *mode = argv[1] + 10;
    if (!strcmp(mode, "x86")) {
      stream = 4;
      measured = 1;
    } else if (!strcmp(mode, "flat"))
      wt = 1;
    else if (!strcmp(mode, "both"))
      stream = 4;
    else if (strcmp(mode, "wt"))
      return 2;
    argc--;
    argv++;
  }
  if (argc == 4) {
    FILE *f = fopen(argv[3], "rb");
    if (!f)
      return 2;
    have_rom = fread(rom7, 1, sizeof rom7, f) == sizeof rom7 &&
               fgetc(f) == EOF && !ferror(f);
    fclose(f);
    if (!have_rom)
      return 2;
  }
  if (argc != 3 && argc != 4) {
    fprintf(stderr, "usage: ma57render [--ma5-mix=flat|wt|both|x86] INPUT.mmf "
                    "NEW.wav [ROM7.bin] (experimental)\n");
    return 2;
  }
  FILE *in = fopen(argv[1], "rb");
  if (!in) {
    perror("input");
    return 2;
  }
  if (fseek(in, 0, SEEK_END)) {
    fclose(in);
    return 2;
  }
  long size = ftell(in);
  rewind(in);
  if (size <= 0 || size > 16777216) {
    fclose(in);
    return 2;
  }
  uint8_t *data = malloc((size_t)size);
  if (!data || fread(data, 1, size, in) != (size_t)size) {
    free(data);
    fclose(in);
    return 2;
  }
  fclose(in);
  ma_score_info info;
  int crc = 0;
  int rc = ma_score_file(data, size, &info, NULL, NULL, &crc);
  if (rc || info.ms > 3600000 || info.events > 1000000) {
    fprintf(stderr, "unsupported score rc=%d offset=%u\n", rc, info.offset);
    free(data);
    return 2;
  }
  static player p;
  memset(&p, 0, sizeof p);
  p.model = info.format == 3 ? 7 : 5;
  /* Captured 0x29=C8, 0x2A=CA and 0x2B=CA. Gain precedes bus shifts. */
  p.bus_gain = p.model == 5 && measured ? ma5_bus_gain(0xc8) : 32768;
  p.wt_scale = wt;
  p.stream_scale = p.model == 5 ? stream : 1;
  p.stream_lanes = 2;
  memset(p.stream_pan, 255, sizeof p.stream_pan);
  p.filter_ch = 255;
  p.resonance = p.cutoff = 64;
  /* Before the first master SysEx, the x86 setup pass writes level
     80 for CC7=100 and level 100 for CC7=127. */
  p.master = p.model == 5 && measured ? 100 : 127;
  for (int i = 0; i < 32; i++)
    p.ch[i] = (channel){.vol = 100,
                        .exp = 127,
                        .pan = 64,
                        .bend_range = 2,
                        .bend = 8192,
                        .rpn1 = 127,
                        .rpn2 = 127};
  ma57_init_waves(&p.waves, p.model);
  if (p.model == 5)
    ma5_filter_init(&p.table5);
  if (!check)
    p.out = ma_open_output(argv[2], 1);
  if (!check && !p.out) {
    perror("output");
    free(data);
    return 2;
  }
  p.input = data;
  p.reference_mode = p.model == 5 && measured;
  if (p.reference_mode)
    memcpy(p.waves.wave[15], initial_ws15, sizeof initial_ws15);
  streams(&p, data, size);
  const char *banks = getenv("MA5_HV_BANKS");
  if (banks && p.reference_mode && p.hv_channel < 16) {
    if (!hv_resources(banks)) {
      fprintf(stderr, "Invalid MA5_HV_BANKS file\n");
      if (p.out) {
        fclose(p.out);
        remove(argv[2]);
      }
      free(data);
      return 2;
    }
    p.hv_enabled = p.hv_mix = 1;
    ma5_hv_port_init(&p.hv_port);
  }
  uint64_t first = 0, limit = info.ms;
  int has_window = p.model == 5 && measured &&
                   ma5_score_window(data, size, info.ms, &first, &limit);
  p.first = first * 48;
  p.limit = event_frame(&p, limit);
  /* A valid Pro05 stop remains explicit when it coincides with EOF.
     Its FIFO delay precedes the final stream mute latch. */
  p.cue_stop = p.reference_mode && has_window;
  if (p.reference_mode && first <= UINT32_MAX) {
    uint32_t clips = 0;
    for (unsigned i = 0; i < 32; i++)
      if (p.clips[i + 1].pcm)
        clips |= UINT32_C(1) << i;
    p.delays = ma5_score_delays(data, size, info.events, limit, clips,
                                p.extra_pages, (uint32_t)first);
    if (p.cue_stop && p.delays)
      p.limit += 48ull * p.delays[info.events - 1].on;
  }
  if (p.out)
    header(p.out, (unsigned)(p.limit - p.first));
#ifdef MA5_TRACE_BUSES
  const char *trace = getenv("MA5_BUS_TRACE");
  const char *hv = getenv("MA5_HV_COMMANDS");
  int hv_error = 0;
  if (hv && !check && p.reference_mode) {
    ma5_hv_port_init(&p.hv_port);
    p.hv_enabled = 0;
    p.hv_mix = 1;
    p.hv_commands = fopen(hv, "rb");
    hv_error = !p.hv_commands ||
               fread(p.hv_control, sizeof p.hv_control, 1, p.hv_commands) != 1 ||
               p.hv_control[0] >= p.hv_control[5] || !hv_next_command(&p);
  }
  if (trace && !check)
    p.bus_out = ma_open_output(trace, 1);
  if (hv_error || (trace && !check && !p.bus_out))
    rc = 1;
  else
#endif
    rc = ma_score_file(data, size, &info, event, &p, NULL);
  /* A final speech script can outlive the score (K-profile probe).
     Preserve explicit stop markers. Service the last mute block too. */
  uint64_t score_end = event_frame(&p, info.ms);
  if (p.cue_stop && p.delays)
    score_end += 48ull * p.delays[info.events - 1].on;
  if (!rc && p.hv_enabled && p.hv_due && p.frame == score_end &&
      p.limit == score_end) {
    while (p.hv_due && !rc) {
      p.limit = p.frame + 48;
      rc = run(&p, p.limit);
    }
    score_end = p.limit;
  }
  /* Early cues reach the mute latch during the rest of the song.
     A cue exactly at EOF has no later event to advance the clock. */
  if (!rc && p.cue_stop && limit == info.ms && p.frame == p.limit && p.triggers) {
    score_end += 48;
    rc = run(&p, score_end);
  }
  /* At natural EOF the sequencer sends releases due now, but no later
     ones. The decoder applies the stop at its next millisecond boundary.
     A longer gate leaves ADPCM running to its hardware refill deadline. */
  if (!rc && p.reference_mode && !p.cue_stop && p.frame == score_end &&
      p.limit == score_end && p.triggers) {
    stream_release(&p);
    p.stream_count = 0;
    uint64_t end = p.limit;
    for (int j = 0; j < 4; ++j) {
      const playback *v = p.stream + j;
      if (!v->source || !v->source->duration || v->begin >= p.limit)
        continue;
      uint64_t stop = v->end < v->audio_end ? v->end : v->audio_end;
      if (stop > end)
        end = stop;
    }
    if (end > p.limit) {
      p.stream_tail = (unsigned)(end - p.limit);
      rc = run(&p, end);
      score_end = end;
    }
  }
  p.limit += p.stream_tail;
  if (p.out && !rc && (p.stream_tail || p.limit != event_frame(&p, limit))) {
    if (fseek(p.out, 0, SEEK_SET))
      rc = 1;
    else
      header(p.out, (unsigned)(p.limit - p.first));
  }
#ifdef MA5_TRACE_BUSES
  if (p.bus_out && fclose(p.bus_out))
    rc = 1;
  if (p.hv_commands && fclose(p.hv_commands))
    rc = 1;
#endif
  free(p.hv_events);
  if (p.hv_missing)
    fprintf(stderr, "MA5 unsupported speech triggers: %u\n", p.hv_missing);
  free(p.delays);
  if (p.out && ferror(p.out))
    rc = 1;
  if (p.out && fclose(p.out))
    rc = 1;
  for (unsigned i = 0; i < 157; i++)
    free(p.samples[i].p);
  for (int i = 0; i < 256; i++)
    free(p.clips[i].pcm);
  free(p.stream_off);
  free(p.pending);
  free(data);
#if defined(MA5_TRACE_BUSES) && defined(MA5_TRACE_POLYPHONY)
  printf("all64_left=%llu\n", (unsigned long long)p.all64);
#endif
  printf("preview MA%d crc=%d frames=%llu fm=%u wt=%u fallback=%u skipped=%u "
         "steals=%u unhandled=%u filter_patches=%u stream_blocks=%u peak=%u "
         "clipped=%u streams=%u inactive_streams=%u\n",
         p.model, crc, (unsigned long long)(p.limit - p.first), p.fm_notes,
         p.wt_notes, p.fallback, p.skipped, p.steals, p.unknown, p.filters,
         info.stream, p.peak, p.clipped, p.triggers, p.inactive_streams);
  /* A valid reference score may be silent even with assigned FM notes.
     Keep peak=0 visible to batch diagnostics and reject empty renders. */
  int silent_score = p.reference_mode && p.model == 5 && p.limit > p.first &&
                     (p.fm_notes || p.wt_notes || p.triggers || p.muted_streams) &&
                     !p.skipped && !p.unknown;
  if (rc || (!p.peak && !silent_score) || p.frame != score_end) {
    if (!check)
      remove(argv[2]);
    return 1;
  }
  return 0;
}

int main(int argc, char **argv) {
  const char *ws15 = getenv("MA5_X86_WS15");
  if (ws15 && *ws15 && !load_ws15(ws15)) {
    fprintf(stderr, "Expected 2048 bytes of little-endian MA5 WS15 state\n");
    return 2;
  }
  const char *paths[2] = {getenv("MA5_VM5"), getenv("MA5_VM5_USER")};
  for (unsigned i = 0; i < 2; i++)
    if (paths[i] && *paths[i] && !load_bank(paths[i], i)) {
      fprintf(stderr, "Invalid VOM5 bank: %s\n", paths[i]);
      return 2;
    }
  if ((argc == 2 || argc == 3) && !strcmp(argv[1], "--check-list")) {
    if (argc == 3 && strcmp(argv[2], "--ma5-mix=x86"))
      return 2;
    char path[4096];
    char *args[] = {argv[0], argv[2], path, NULL};
    while (fgets(path, sizeof path, stdin)) {
      path[strcspn(path, "\r\n")] = 0;
      int status = render(argc + 1, args + (argc == 2), 1);
      printf("status=%d\n", status);
      fflush(stdout);
    }
    return ferror(stdin) ? 2 : 0;
  }
  return render(argc, argv, 0);
}
