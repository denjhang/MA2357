#include "ma5_hv.h"
#include <math.h>
#include <string.h>

/* M5_EmuHw 5ff0, registers 2e=77 and 33=7. Quantize the period
   before multiplying by the tick count, including across rests. */
static const uint64_t hv_period = (UINT64_C(0x90f5) * 77 * 7 << 16) / 1000000;

uint64_t ma5_hv_tick_ms(uint32_t tick) {
  return (hv_period * tick) >> 16;
}

int ma5_hv_service_ms(uint32_t elapsed) {
  /* The first tick at or after the requested millisecond. */
  uint32_t tick = (uint32_t)((((uint64_t)elapsed << 16) + hv_period - 1) / hv_period);
  return ma5_hv_tick_ms(tick) == elapsed;
}

/* Shift-JIS HV#J. Timings are measured in 20 ms ticks at S50.
   A second low byte selects a contracted syllable. */
typedef struct {
  uint8_t first, second, ticks;
  char phones[5];
} hv_syllable;

static const hv_syllable syllables[] = {
  {0x9f, 0, 6, "a"},
  {0xa5, 0, 6, "e"},
  {0xa7, 0, 6, "o"},
  {0xa1, 0, 6, "i"},
  {0xa3, 0, 6, "M"},
  {0xa0, 0x00,  8, "a"},
  {0xa2, 0x00,  7, "i"},
  {0xa4, 0x00,  7, "M"},
  {0xa6, 0x00,  8, "e"},
  {0xa8, 0x00,  8, "o"},
  {0xa9, 0x00,  8, "ka"},
  {0xab, 0x00,  7, "k'i"},
  {0xad, 0x00,  7, "kM"},
  {0xaf, 0x00,  8, "ke"},
  {0xb1, 0x00,  8, "ko"},
  {0xaa, 0x00,  8, "ga"},
  {0xac, 0x00,  8, "g'i"},
  {0xae, 0x00,  7, "gM"},
  {0xb0, 0x00,  8, "ge"},
  {0xb2, 0x00,  8, "go"},
  {0xb3, 0x00,  8, "sa"},
  {0xb5, 0x00,  9, "Si"},
  {0xb7, 0x00,  9, "sM"},
  {0xb9, 0x00,  9, "se"},
  {0xbb, 0x00,  9, "so"},
  {0xb4, 0x00,  9, "dza"},
  {0xb6, 0x00,  9, "dZi"},
  {0xb8, 0x00,  9, "dzM"},
  {0xba, 0x00,  9, "dze"},
  {0xbc, 0x00,  9, "dzo"},
  {0xbd, 0x00,  9, "ta"},
  {0xbf, 0x00,  7, "tSi"},
  {0xc2, 0x00,  9, "tsM"},
  {0xc4, 0x00,  9, "te"},
  {0xc6, 0x00,  8, "to"},
  {0xbe, 0x00,  8, "da"},
  {0xc0, 0x00, 10, "dZi"},
  {0xc3, 0x00,  9, "dzM"},
  {0xc5, 0x00,  9, "de"},
  {0xc7, 0x00,  8, "do"},
  {0xc8, 0x00,  9, "na"},
  {0xc9, 0x00,  9, "Ji"},
  {0xca, 0x00,  8, "nM"},
  {0xcb, 0x00,  9, "ne"},
  {0xcc, 0x00,  9, "no"},
  {0xcd, 0x00,  9, "ha"},
  {0xd0, 0x00,  9, "Ci"},
  {0xd3, 0x00, 10, "p\\M"},
  {0xd6, 0x00, 11, "he"},
  {0xd9, 0x00, 11, "ho"},
  {0xce, 0x00,  9, "ba"},
  {0xd1, 0x00,  9, "b'i"},
  {0xd4, 0x00, 10, "bM"},
  {0xd7, 0x00, 11, "be"},
  {0xda, 0x00, 10, "bo"},
  {0xcf, 0x00,  9, "pa"},
  {0xd2, 0x00, 11, "p'i"},
  {0xd5, 0x00, 11, "pM"},
  {0xd8, 0x00, 11, "pe"},
  {0xdb, 0x00, 11, "po"},
  {0xdc, 0x00,  9, "ma"},
  {0xdd, 0x00,  9, "m'i"},
  {0xde, 0x00,  8, "mM"},
  {0xdf, 0x00,  9, "me"},
  {0xe0, 0x00,  9, "mo"},
  {0xe1, 0x00,  7, "ja"},
  {0xe3, 0x00,  6, "jM"},
  {0xe5, 0x00,  7, "jo"},
  {0xe2, 0x00,  9, "ja"},
  {0xe4, 0x00,  8, "jM"},
  {0xe6, 0x00,  9, "jo"},
  {0xe7, 0x00,  9, "4a"},
  {0xe8, 0x00,  9, "4'i"},
  {0xe9, 0x00,  9, "4M"},
  {0xea, 0x00, 10, "4e"},
  {0xeb, 0x00, 10, "4o"},
  {0xed, 0x00,  9, "wa"},
  {0xee, 0x00,  5, "i"},
  {0xef, 0x00,  6, "e"},
  {0xf0, 0x00,  9, "o"},
  {0xf1, 0x00,  9, "N\\"},
  {0xab, 0xe1, 10, "k'a"},
  {0xab, 0xe3,  8, "k'M"},
  {0xab, 0xe5, 10, "k'o"},
  {0xb5, 0xe1, 12, "Sa"},
  {0xb5, 0xe3, 11, "SM"},
  {0xb5, 0xe5, 12, "So"},
  {0xbf, 0xe1, 13, "tSa"},
  {0xbf, 0xe3, 11, "tSM"},
  {0xbf, 0xe5, 13, "tSo"},
  {0xbf, 0xa5, 11, "tSe"},
  {0xa2, 0xa5,  8, "je"},
  {0xc7, 0xa3,  8, "dM"},
  {0xc9, 0xe1, 11, "Ja"},
  {0xd0, 0xe1, 11, "Ca"},
  {0xdd, 0xe1, 10, "m'a"},
  {0xe8, 0xe1, 11, "4'a"},
  {0xac, 0xe1, 10, "g'a"},
  {0xb6, 0xe1, 11, "dZa"},
  {0xb6, 0xe3, 11, "dZM"},
  {0xb6, 0xe5, 12, "dZo"},
  {0xe8, 0xe5, 11, "4'o"},
  {0xb6, 0xa5, 12, "dZe"},
  {0xd1, 0xe1, 11, "b'a"},
  {0xd2, 0xe1, 11, "p'a"},
  {0xd3, 0x9f, 11, "p\\a"},
  {0xd3, 0xa1, 11, "p\\'i"},
  {0xd3, 0xa5, 11, "p\\e"},
  {0xd3, 0xa7, 11, "p\\o"},
  {0xa4, 0xa1,  9, "wi"},
  {0xa4, 0xa7,  8, "wo"},
  {0xa4, 0xa5,  8, "we"},
  {0xc6, 0xa3,  8, "tM"},
  {0xb8, 0xa1, 11, "dzi"},
  {0xc3, 0xa1, 10, "dzi"},
  {0xb7, 0xa1, 12, "si"},
  {0xc4, 0xa1,  8, "t'i"},
  {0xc4, 0xa5,  9, "t'e"},
  {0xc5, 0xa5,  8, "d'e"},
  {0xc5, 0xa1,  9, "d'i"},
};

static const hv_syllable *hv_lookup(const uint8_t *s, size_t n) {
  const hv_syllable *single = NULL;
  if (n < 2 || s[0] != 0x82)
    return NULL;
  for (size_t i = 0; i < sizeof syllables / sizeof *syllables; ++i) {
    const hv_syllable *v = syllables + i;
    if (v->first != s[1])
      continue;
    if (!v->second)
      single = v;
    else if (n >= 4 && s[2] == 0x82 && s[3] == v->second)
      return v;
  }
  return single;
}

/* A leading '+' selects automatic intonation for the phrase. SMW5
   indexes the contour by the buffered phrase length plus the current
   event position. Count contracted kana as one event and rests as slots. */
static unsigned hv_phrase_slots(const uint8_t *s, size_t n) {
  unsigned slots = 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned c = s[i];
    if (c == '.' || c == ',' || c == '?' || c == '*')
      return slots + 1;
    if (c == 0x81 && i + 1 < n) {
      unsigned b = s[++i];
      if (b == 0x41 || b == 0x42 || b == 0x48)
        return slots + 1;
      slots += b == 0x40 || b == 0x5b || b == 0x7c || b == 0x60;
    } else if (c == 0x82 && i + 1 < n) {
      const hv_syllable *v = hv_lookup(s + i, n - i);
      slots += v != NULL || s[i + 1] == 0xc1;
      i += v && v->second ? 3 : 1;
    } else if (c == ' ' || c == '-' || c == '~' || c == 0xb0 ||
               c == 'K' || c == 'X' || c == 'k' || c == 'x')
      ++slots;
  }
  return slots;
}

enum { HV_AUTO_QUICK = 2 };

static void hv_auto_bend(unsigned index, int *bend, unsigned *quick) {
  /* Signed steps of 700. A zero step still emits a pitch point at 20. */
  static const int8_t steps[32] = {
      2,-1,1,-1,2,-1,0,-2, 2,0,-2,1,-1,0,-2,0,
      0,-2,2,-1,2,-1,1,-1, 2,2,-1,0,1,-2,2,-2};
  static const uint8_t quick_step[32] = {
      1,0,0,1,1,0,1,1, 0,1,1,1,0,1,1,1,
      1,0,0,0,0,1,0,0, 1,0,0,1,0,1,1,0};
  *bend += 700 * steps[index & 31];
  *quick = quick_step[index & 31] ? HV_AUTO_QUICK : 0;
}

/* Each held segment contributes a time interval to a single note.
   Keep unscaled times until the final duration is known. */
typedef struct {
  unsigned end, gain, control, slur;
  int bend;
  unsigned quick_bend;
} hv_segment;

typedef struct {
  hv_segment parts[48];
  unsigned count, initial_gain, last_control, reset;
  int ending;
  int initial_bend;
} hv_contour;

static int hv_point(uint8_t *buf, unsigned width, unsigned pos, int value) {
  if (*buf >= 32)
    return 0;
  uint8_t *p = buf + 1 + width * (*buf)++;
  p[0] = (uint8_t)pos;
  /* The relative bend accumulator continues past either wire limit. */
  if (value < 0)
    value = 0;
  if (value > 16383)
    value = 16383;
  p[1] = value & 127;
  if (width == 3)
    p[2] = value >> 7;
  return 1;
}

static unsigned hv_curve(uint8_t result[192], const hv_contour *shape,
                         unsigned duration) {
  uint8_t pitch[97] = {0}, gain[65] = {0}, slurs[49] = {0};
  int bend = shape->initial_bend;
  unsigned level = shape->initial_gain, start = 0;
  unsigned last_pitch = 0, last_gain = 0, slur = 0;
  hv_point(pitch, 3, 0, bend);
  hv_point(gain, 2, 0, level);
  /* An ampersand preserves the previous endpoints on the wire, then
     emits the new origin at the same timestamp. */
  if (shape->reset) {
    bend = 8192;
    if (shape->reset == 1)
      level = 96;
    if (shape->initial_bend != bend)
      hv_point(pitch, 3, 0, bend);
    if (shape->initial_gain != level)
      hv_point(gain, 2, 0, level);
  }
  for (unsigned i = 0; i < shape->count; ++i) {
    const hv_segment *part = shape->parts + i;
    unsigned span = part->end - start, pos = start * 127 / duration;
    if (shape->ending && i+1 == shape->count) {
      /* Punctuation replaces the last segment, retaining the preceding
         held vowel and its control points. */
      int sign = shape->ending;
      unsigned mid = (start * 127 + 64 * span) / duration;
      unsigned late = (start * 127 + 96 * span) / duration;
      if ((start && !hv_point(pitch, 3, pos, bend)) ||
          (start && !hv_point(gain, 2, pos, level)) ||
          !hv_point(pitch, 3, mid, bend + sign * 300) ||
          !hv_point(pitch, 3, late, bend + sign * 700) ||
          !hv_point(pitch, 3, 127, bend + sign * 1700) ||
          !hv_point(gain, 2, mid, level))
        return 0;
      level = sign > 0 ? level + (unsigned)sign : level >= 10 ? level - 10 : 0;
      last_pitch = duration;
      break;
    }
    if (bend != part->bend || part->quick_bend == HV_AUTO_QUICK) {
      if (start != last_pitch && !hv_point(pitch, 3, pos, bend))
        return 0;
      unsigned fraction = part->quick_bend ? 20 : 127;
      if (!hv_point(pitch, 3, (start * 127 + fraction * span) / duration, part->bend))
        return 0;
      last_pitch = fraction == 127 ? part->end : 0;
      bend = part->bend;
    }
    if (level != part->gain) {
      if (start != last_gain && !hv_point(gain, 2, pos, level))
        return 0;
      if (!hv_point(gain, 2, (start * 127 + 64 * span) / duration, part->gain))
        return 0;
      last_gain = 0;
      level = part->gain;
    }
    if (i && part->slur != slur) {
      slurs[++slurs[0]] = (uint8_t)pos;
      slur = part->slur;
    }
    start = part->end;
  }
  if (last_pitch != duration && !hv_point(pitch, 3, 127, bend))
    return 0;
  if (!hv_point(gain, 2, 127, level))
    return 0;
  unsigned a = 1 + 3 * pitch[0], b = 1 + 2 * gain[0], c = 1 + slurs[0];
  if (a + b + c > 192)
    return 0;
  memcpy(result, pitch, a);
  memcpy(result + a, gain, b);
  memcpy(result + a + b, slurs, c);
  return a + b + c;
}

static int hv_range_event(uint8_t *out, size_t cap, size_t *used,
                          unsigned delay, unsigned semitones) {
  if (delay > 127 || cap - *used < 4)
    return 0;
  if (out) {
    out[*used] = (uint8_t)delay;
    out[*used+1] = 0xb0;
    out[*used+2] = 0x14;
    out[*used+3] = (uint8_t)semitones;
  }
  *used += 4;
  return 1;
}

static int hv_record(uint8_t *out, size_t cap, size_t *used, unsigned delay,
                     unsigned pitch, unsigned level, unsigned duration,
                     const char *phones, const char *link, const hv_contour *shape) {
  uint8_t tail[192];
  size_t a = strlen(phones), b = strlen(link);
  unsigned bytes = a ? hv_curve(tail, shape, duration) : 0;
  if (a && (!bytes || bytes + 2 + a + b > 127))
    return 0;
  size_t len = (a ? 8 + bytes + a + b + (duration >= 128) : 3) + (delay >= 128);
  if (delay > 16383 || duration > 16383 || cap - *used < len)
    return 0;
  if (out) {
    uint8_t *p = out + *used;
    if (delay >= 128)
      *p++ = (uint8_t)(128 | (delay >> 7));
    p[0] = delay & 127;
    if (a) {
      p[1] = 0x90;
      p[2] = (uint8_t)pitch;
      p[3] = (uint8_t)level;
      if (duration >= 128) {
        p[4] = (uint8_t)(128 | (duration >> 7));
        ++p;
      }
      p[4] = duration & 127;
      p[5] = (uint8_t)(2 + bytes + a + b);
      p[6] = 0;
      p[7] = (uint8_t)(a + b);
      memcpy(p + 8, phones, a);
      memcpy(p + 8 + a, link, b);
      memcpy(p + 8 + a + b, tail, bytes);
    } else {
      p[1] = 0xff;
      p[2] = 0;
    }
  }
  *used += len;
  unsigned last = 0;
  for (unsigned i = 1; a && i < shape->count; ++i) {
    if (!shape->parts[i].control)
      continue;
    unsigned at = shape->parts[i-1].end;
    if (!hv_range_event(out, cap, used, at - last, shape->parts[i].control))
      return 0;
    last = at;
  }
  return 1;
}

size_t ma5_hv_header(const uint8_t *s, size_t n, unsigned *program) {
  if (!s || n < 6 || memcmp(s, "HV#J", 4))
    return 0;
  size_t i = 4;
  while (i < n && (s[i] == '\r' || s[i] == '\n'))
    ++i;
  if (i == n)
    return 0;
  unsigned value = 256; /* No explicit selector. */
  if (s[i] == 'K' || s[i] == 'X' || s[i] == 'x') {
    if (n-i < 3 || s[i+1] < '0' || s[i+1] > '9')
      return 0;
    unsigned flag = s[i] == 'K' ? 0 : 128;
    value = s[i+1] - '0';
    i += 2;
    if (s[i] >= '0' && s[i] <= '9')
      value = 10 * value + s[i++] - '0';
    value |= flag;
  }
  if (program)
    *program = value;
  return i;
}

size_t ma5_hv_script(const uint8_t *s, size_t n, uint8_t *out, size_t cap,
                     unsigned *ticks) {
  static const unsigned note[] = {9,11,0,2,4,5,7};
  static const unsigned volume[] = {32,45,64,89,127};
  unsigned pitch = 128, octave = 2, level = 89, speed = 50, delay = 0, total = 0;
  unsigned prev_pitch = 0, prev_level = 0, duration = 0, gap = 0, base = 0;
  int to = 8192, bend = 8192;
  unsigned control = 0, gain = 96, last_gain = 96;
  hv_contour shape = {0};
  size_t used = 0;
  const char *prev = "";
  if (!out)
    cap = SIZE_MAX;
  size_t first = ma5_hv_header(s, n, NULL);
  if (!first)
    return 0;
  unsigned quick_bend = 0, reset = 0, control_gap = 0;
  unsigned fixed_length = 0;
  unsigned accent = 0, automatic = 0, contour_pos = 0, stopped = 0;
  unsigned program = 0, program_gap = 0, prior_range = 0;
  int pitch_dir = 0, gain_dir = 0;
  for (size_t i = first; i < n;) {
    unsigned c = s[i];
    if (n-i >= 4 && !memcmp(s+i, "HV#J", 4)) {
      i += 4;
      continue;
    }
    if (c == 0x81 && n-i >= 2 && (s[i+1] == 0x41 || s[i+1] == 0x42))
      c = s[++i] == 0x41 ? ',' : '.';
    if (c == 0xb0)
      c = '-';
    if ((!duration || gap) && c == 0x81 && n-i >= 2 && s[i+1] == 0x60) {
      i += 2;
      continue;
    }
    /* Japanese title punctuation and ideographs do not quote the ASCII
       commands between them. In particular "space" ends on note E. */
    if (i+1 < n && ((c == 0x81 && (s[i+1] == 0x75 || s[i+1] == 0x76 ||
                                   s[i+1] == 0x49)) ||
                    (c >= 0x89 && c <= 0x9f && s[i+1] >= 0x40 && s[i+1] <= 0xfc))) {
      i += 2;
      continue;
    }
    if (c == '!' || (!duration && c == '-') || (c >= '0' && c <= '9')) {
      ++i;
      continue;
    }
    if (c == 0x82 && i+1 < n && s[i+1] >= 0x81 && s[i+1] <= 0x9a)
      c = 'a' + s[++i] - 0x81; /* Shift-JIS full-width lowercase */
    if (c == 0x81 && i+1 < n && (s[i+1] == 0x4f || s[i+1] == 0x48)) {
      c = s[++i] == 0x4f ? '^' : '?';
    }
    if (c == '+') {
      if (!duration && !automatic) {
        /* The initial phrase has two setup slots. A pending program
           contributes once to the length and once to the position. */
        automatic = 1;
        contour_pos = hv_phrase_slots(s + i + 1, n - i - 1) +
                      (used ? 1u : 3u) + (program ? 2u : 0u);
      }
      ++i;
      continue;
    }
    if (c == ';') {
      if (!duration)
        accent = 2;
      ++i;
      continue;
    }
    if (c == '&' || c == '/') {
      reset = c == '&' ? 1 : 2;
      bend = 8192;
      if (c == '&')
        gain = 96;
      pitch_dir = gain_dir = 0;
      ++i;
      continue;
    }
    if (c == '\r' || c == '\n') {
      ++i;
      continue;
    }
    if (c >= 'a' && c <= 'z')
      c -= 'a' - 'A';
    if (c == 'P' || (c == 'S' && i+1 < n && (s[i+1] == 'p' || s[i+1] == 'P'))) {
      ++i;
      continue;
    }
    if ((c == 'X' || c == 'K') && n-i >= 2 && s[i+1] >= '0' && s[i+1] <= '9') {
      program_gap = gap;
      program = s[i+1] - '0';
      i += 2;
      if (i < n && s[i] >= '0' && s[i] <= '9')
        program = 10 * program + s[i++] - '0';
      /* Bit 8 keeps K0 distinct from no pending event. Only the low
         byte is emitted, with bit 7 selecting a score-defined HVD. */
      program |= c == 'X' ? 128 : 256;
    } else if (c == 'S' && n-i >= 3 && s[i+1] >= '0' && s[i+1] <= '9' &&
        s[i+2] >= '0' && s[i+2] <= '9') {
      speed = 10 * (s[i+1]-'0') + s[i+2]-'0';
      i += 3;
      /* S544 has the same timing as S54. */
      while (i < n && s[i] >= '0' && s[i] <= '9')
        ++i;
      /* A speed-only phrase after a stop still schedules a final tick. */
      if (i == n && used && !duration && !gap)
        gap = 1;
    } else if (c == '^' || c == '_' || c == '$' || c == '\'') {
      quick_bend = c == '_' || c == '\'';
      unsigned count = 1;
      ++i;
      if (i < n && s[i] >= '1' && s[i] <= '9')
        count = s[i++] - '0';
      if (i < n && s[i] >= '0' && s[i] <= '9')
        count = 10 * count + s[i++] - '0';
      if (bend < -1000000 || bend > 1000000)
        return 0;
      /* A different bend command replaces the pending excursion, even
         across a space. Repeated commands of the same kind accumulate. */
      if (pitch_dir && pitch_dir != (int)c)
        bend = reset ? 8192 : to;
      pitch_dir = (int)c;
      bend += (c == '^' || c == '\'' ? 700 : -700) * (int)count;
    } else if (c == '<' || c == '>') {
      ++i;
      unsigned count = 1;
      if (i < n && s[i] >= '1' && s[i] <= '9') {
        count = s[i++] - '0';
        if (i < n && s[i] >= '0' && s[i] <= '9')
          count = count * 10 + s[i++] - '0';
      }
      if (gain_dir && gain_dir != (int)c)
        gain = last_gain;
      gain_dir = (int)c;
      gain = c == '<' ? gain + count : gain - count;
      if (gain > 127)
        return 0;
    } else if (c == 'L' && n-i >= 2 && (s[i+1] == '0' || s[i+1] == '1')) {
      fixed_length = s[i+1] == '1';
      i += 2;
    } else if (c == 'W' && n-i >= 2 && s[i+1] >= '1' && s[i+1] <= '5') {
      static const unsigned levels[] = {2,6,12,24,60};
      if (control) {
        if (prior_range || control_gap != gap)
          return 0;
        prior_range = control;
      }
      control = levels[s[i+1]-'1'];
      control_gap = gap;
      i += 2;
    } else if (c >= 'A' && c <= 'G' && n-i >= 2) {
      unsigned sharp = s[i+1] == '#';
      i += 1 + sharp;
      /* An unfinished pitch can be superseded before the syllable. */
      if (!sharp && i < n && s[i] >= 'A' && s[i] <= 'G')
        continue;
      /* An omitted octave inherits the last explicit one, even across
         a timed stop. Each script starts in octave 2. */
      if (i < n && s[i] >= '1' && s[i] <= '3')
        octave = s[i++] - '0';
      pitch = 176 + note[c-'A'] + sharp + 12 * (octave-1);
    } else if (c == 'V' && n-i >= 2 && s[i+1] >= '1' && s[i+1] <= '5') {
      level = volume[s[i+1]-'1'];
      i += 2;
      /* The velocity selector consumes one digit. Ignore an extra
         digit before the next command, as in V52C2. */
      if (i < n && s[i] >= '0' && s[i] <= '9')
        ++i;
    } else if (c == ' ' || (n-i >= 2 && ((c == 0x82 && s[i+1] == 0xc1) ||
                                         (c == 0x81 && s[i+1] == 0x40)))) {
      unsigned length = c != 0x82 ? 60 : fixed_length ? 58 : 56;
      gap += length > speed ? length - speed : 1;
      if (gap > 127)
        return 0;
      ++contour_pos;
      if (c == 0x82) {
        stopped = 1;
        last_gain = gain;
        to = bend;
        pitch_dir = gain_dir = 0;
      }
      i += c == ' ' ? 1 : 2;
    } else if (c == '-' && gap && fixed_length) {
      gap += speed < 58 ? 58 - speed : 1;
      if (gap > 127)
        return 0;
      ++i;
    } else if (c == '-' && !duration && used && i+1 == n) {
      /* A trailing continuation after a timed stop has no active note. */
      ++i;
    } else if (duration && !gap && (c == '-' || c == '~' || (n-i >= 2 && c == 0x81 &&
               (s[i+1] == 0x5b || s[i+1] == 0x7c || s[i+1] == 0x60)))) {
      if (shape.count >= 48)
        return 0;
      if (control)
        shape.last_control = duration;
      if (automatic) {
        bend = to;
        hv_auto_bend(contour_pos++, &bend, &quick_bend);
      }
      duration += base > speed ? base - speed : 1;
      shape.parts[shape.count++] = (hv_segment){duration, gain, control,
                                                c == '~' || (c == 0x81 && s[i+1] == 0x60), bend, quick_bend};
      /* A decimal suffix does not repeat a continuation. */
      while ((c == '-' || c == '~') && i+1 < n && s[i+1] >= '0' && s[i+1] <= '9')
        ++i;
      control = 0;
      to = bend;
      last_gain = gain;
      pitch_dir = gain_dir = 0;
      i += c == 0x81 ? 2 : 1;
    } else if ((c == '.' || c == ',' || c == '?' || c == '*') && (!control || !duration)) {
      shape.ending = c == '?' ? 1 : c == '*' ? -1 : 0;
      if (c == '?' && i+1 < n && s[i+1] >= '1' && s[i+1] <= '9')
        shape.ending = s[++i] - '0';
      if (stopped)
        shape.ending = 0;
      unsigned pause = duration + gap + (speed < 60 ? (c == ',' ? 1 : 2) * (60-speed) : 1);
      if (control) {
        if (!hv_range_event(out, cap, &used, control_gap, control))
          return 0;
        shape.last_control = control_gap;
        control = 0;
      }
      if ((duration && !hv_record(out, cap, &used, delay, prev_pitch, prev_level,
                                  duration, prev, "", &shape)) ||
          !hv_record(out, cap, &used, pause - shape.last_control, 0, 0, 0, "", "", NULL))
        return 0;
      total += pause;
      duration = gap = 0;
      automatic = stopped = quick_bend = 0;
      reset = 0;
      to = bend = 8192;
      gain = last_gain = 96;
      pitch_dir = gain_dir = 0;
      shape.last_control = 0;
      ++i;
    } else {
      const hv_syllable *v = hv_lookup(s+i, n-i);
      if (!v)
        return 0;
      if (duration) {
        const char *link = !gap && !program && (v->phones[1] == 0 || v->phones[0] == 'N')
                           ? v->phones : "";
        if (!hv_record(out, cap, &used, delay, prev_pitch, prev_level, duration, prev, link, &shape))
          return 0;
      }
      delay = duration + gap;
      if (delay > 16383 || total > UINT32_MAX - 65536)
        return 0;
      total += delay;
      delay -= shape.last_control;
      if (program) {
        unsigned after = gap - program_gap;
        if (delay < after || delay - after > 127 || cap - used < 3)
          return 0;
        if (out) {
          out[used] = (uint8_t)(delay - after);
          out[used+1] = 0xc0;
          out[used+2] = (uint8_t)program;
        }
        used += 3;
        program = 0;
        delay = after;
      }
      if (control) {
        unsigned after = gap - control_gap;
        if (prior_range) {
          if (!hv_range_event(out, cap, &used, delay - after, prior_range))
            return 0;
          prior_range = 0;
          delay = after;
        }
        if (!hv_range_event(out, cap, &used, delay - after, control))
          return 0;
        control = 0;
        delay = after;
      }
      gap = 0;
      stopped = 0;
      shape.count = 1;
      shape.ending = 0;
      if (accent) {
        to = bend = accent == 2 ? 7192 : 9292;
        --accent;
      }
      shape.reset = reset;
      reset = 0;
      shape.initial_bend = to;
      shape.initial_gain = last_gain;
      shape.last_control = 0;
      if (automatic) {
        if (to < -1000000 || to > 1000000)
          return 0;
        bend = to;
        hv_auto_bend(contour_pos++, &bend, &quick_bend);
      }
      to = bend;
      last_gain = gain;
      pitch_dir = gain_dir = 0;
      base = fixed_length ? 58 : v->ticks + 50;
      duration = base > speed ? base - speed : 1;
      shape.parts[0] = (hv_segment){duration, gain, 0, 0, bend, quick_bend};
      prev = v->phones;
      prev_pitch = pitch;
      prev_level = level;
      i += v->second ? 4 : 2;
    }
  }
  if (duration && !hv_record(out, cap, &used, delay, prev_pitch, prev_level, duration, prev, "", &shape))
    return 0;
  if (control || (!duration && !gap && !used))
    return 0;
  /* A final punctuation mark has already emitted its timed stop. */
  if ((duration || gap) &&
      !hv_record(out, cap, &used, duration+gap-shape.last_control, 0, 0, 0, "", "", NULL))
    return 0;
  if (ticks)
    *ticks = total + duration + gap;
  return used;
}

/* SMW5 af020, b0435 and b0695. The reciprocal multipliers and the
   rounded anchors affect the low bits near semitone boundaries. */
static void hv_frequency(uint8_t *out, unsigned cents, unsigned flags) {
  static const int anchors[] = {
    357,378,401,425,450,477,505,535,567,601,637,674,
    714,757,802,850,900,954,1010
  };
  unsigned octave = ((cents >> 4) * 436) >> 15;
  int residual = (int)cents - 1200 * (int)octave;
  int step = residual * 328 / 32768;
  int fine = residual - step * 100;
  if (octave > 7) {
    octave = 7;
    step += 12;
  }
  if (step >= 18)
    step -= 12;
  int delta = (anchors[step+1] - anchors[step]) * fine * 328;
  int f = anchors[step] + (delta >= 0 ? delta / 32768 : -((-delta + 32767) / 32768));
  if (f > 1023)
    f = 1023;
  out[0] = (uint8_t)(flags | (octave << 3) | ((unsigned)f >> 7));
  out[1] = f & 127;
}

/* Pitch bend is signed around centre and rounds toward zero. */
int32_t ma5_hv_bend(int32_t position, int16_t range) {
  if (position < 0)
    position = 0;
  if (position > 16383)
    position = 16383;
  int32_t delta = (position - 8192) * range / 8192;
  return delta < -6000 ? -6000 : delta > 6000 ? 6000 : delta;
}

void ma5_hv_frequencies(uint8_t frame[36], const int32_t cents[9]) {
  for (unsigned i = 0; i < 9; ++i) {
    int32_t limit = i == 8 ? 16383 : 10199;
    unsigned value = cents[i] < 0 ? 0 : cents[i] > limit ? (unsigned)limit : (unsigned)cents[i];
    hv_frequency(frame + 9 + i * 3, value, i == 8 ? 64 : 0);
  }
}

/* The HVD selector precedes a 46-byte voice body. Pitch pairs in this
   body are least-significant first, unlike the HVTD directory. */
static int hv_little_pair(const uint8_t *p) {
  return (p[0] & 127) | (p[1] & 127) << 7;
}

int ma5_hv_profile(ma5_hv_formants *f, const uint8_t body[46], unsigned phase) {
  static const int cycles[] = {1, 2, 3, 6};
  static const int depth[] = {40, 80, 160, 240};
  f->bypass = body[37] == 0;
  for (unsigned i = 0; i < 8; ++i) {
    unsigned wave = body[27+i], mod = body[38+i];
    if (wave > 31 || wave == 15 || wave == 23 || wave == 31 ||
        (body[3+2*i] | body[4+2*i]) >= 128)
      return 0;
    f->waves[i] = (uint8_t)wave;
    f->tune[i] = (int16_t)(hv_little_pair(body+3+2*i) - 8192);
    int gain = body[19+i];
    f->gain[i] = gain ? (int16_t)((gain-64) * 43688 / 32768) : INT16_MIN;
    int t = (int)(phase % 24) * cycles[mod >> 6] % 24;
    int tri = t < 6 ? t : t < 18 ? 12-t : t-24;
    f->pitch_mod[i] = (int16_t)((mod & 4) ? tri * depth[mod & 3] : 0);
    f->level_mod[i] = (int8_t)((mod & 32) ? tri * (1 + ((mod >> 3) & 3)) : 0);
  }
  return 1;
}

static unsigned hv_time(unsigned duration, unsigned pos) {
  return (duration * pos * 258u) >> 15;
}

static int hv_event_curve(const uint8_t **data, size_t *bytes, unsigned width,
                          unsigned duration, unsigned tick, int *value) {
  if (!*bytes)
    return 0;
  const uint8_t *p = *data;
  unsigned count = *p++;
  if (!count || count > (*bytes - 1) / width)
    return 0;
  *bytes -= 1 + count * width;
  *data = p + count * width;
  unsigned start = 0;
  int prev = 0;
  for (unsigned i = 0; i < count; ++i, p += width) {
    unsigned at = hv_time(duration, p[0]);
    if (p[0] > 127 || p[1] > 127 || (width == 3 && p[2] > 127) ||
        at < start || (!i && at))
      return 0;
    int v = width == 3 ? hv_little_pair(p+1) : ((int)p[1]-96)*4;
    if (width == 2) {
      v = (v + (v < 0 ? -1 : 1)) / 3;
      if (p[1] == 1)
        v = -126;
      if (v < -127)
        v = -127;
    }
    if (at > tick) {
      *value = prev + (int)((int64_t)(v-prev) * (tick-start) / (at-start));
      return 1;
    }
    start = at;
    prev = v;
  }
  *value = prev;
  return 1;
}

/* Curves start immediately after the phoneme name. tail is true when
   the scheduler has run past the last row, before clamping the index. */
int ma5_hv_controls(ma5_hv_formants *f, const uint8_t body[46],
                    ma5_hv_note *note, const uint8_t *curves, size_t bytes,
                    const int16_t variation[128]) {
  static const int16_t vibrato[17] = {
    0,36,67,89,99,96,79,52,18,-18,-52,-79,-96,-99,-89,-67,-36
  };
  if (!note->duration || note->duration > 16383 || note->tick >= note->duration ||
      !ma5_hv_profile(f, body, note->phase))
    return 0;
  if (note->velocity > 127)
    return 0;
  f->attenuation = note->velocity ?
      (uint8_t)(0.5 + (20.0 / 0.375) * log10(127.0 / note->velocity)) : 127;
  int bend, gain;
  if (!hv_event_curve(&curves, &bytes, 3, note->duration, note->tick, &bend) ||
      !hv_event_curve(&curves, &bytes, 2, note->duration, note->tick, &gain) ||
      !bytes || curves[0] != bytes-1)
    return 0;
  f->level0 = f->level1 = (int16_t)gain;
  f->span = f->elapsed = 0;
  int pitch = hv_little_pair(body+35);
  if (pitch == 16383) {
    if (note->pitch == 128)
      pitch = note->root;
    else if (note->pitch > 128) {
      int octave = ((note->root >> 4) * 436) >> 15;
      pitch = (octave > 7 ? 7 : octave)*1200 + ((int)note->pitch-188)*100;
    } else
      pitch = ((int)note->pitch-12)*100;
    pitch += hv_little_pair(body+1) - 8192 + ma5_hv_bend(bend, note->range);
    if (note->tail)
      pitch += variation[note->tick & 127];
    unsigned changes = 0;
    while (changes < curves[0]) {
      unsigned at = hv_time(note->duration, curves[1+changes]);
      if (at > note->tick)
        break;
      ++changes;
    }
    /* Noise skips the fundamental stage, including its phase counter. */
    if (!note->noise) {
      if (changes & 1) {
        pitch += vibrato[note->vibrato % 17];
        note->vibrato = (uint8_t)((note->vibrato + 1) % 17);
      } else {
        note->vibrato = 0;
      }
    }
  }
  f->fundamental = pitch;
  return 1;
}

static unsigned hv_pair(const uint8_t *p) {
  return ((unsigned)(p[0] & 127) << 7) | (p[1] & 127);
}

/* SMW5 b0192. Source levels are attenuation, so a positive gain
   reduces the encoded value. The silence marker precedes modulation. */
int ma5_hv_frame(uint8_t frame[36], const ma5_hv_formants *f) {
  unsigned mix = f->blend;
  if (mix && mix != 4 && mix != 8)
    return 0;
  int gain = f->level0;
  if (f->span) {
    if (f->elapsed > f->span)
      return 0;
    gain += (int)((int64_t)(f->level1 - gain) * f->elapsed / f->span);
  }
  gain = (gain > 42 ? 42 : gain < -128 ? -128 : gain) - f->attenuation;
  if (f->bypass)
    gain = 0;
  if (f->attenuation == 127)
    gain = -128;
  int noise = hv_pair(f->row) == 16383;
  int32_t cents[9];
  for (unsigned i = 0; i < 8; ++i) {
    unsigned pos = 2 + 3*i;
    int level = f->row[pos];
    unsigned freq = hv_pair(f->row + pos + 1);
    if (mix) {
      level = (int)(((mix - 1) * level + f->adjacent[pos]) / mix);
      if (!noise)
        freq = ((mix - 1) * freq + hv_pair(f->adjacent + pos + 1)) / mix;
    }
    if (gain <= -128 || f->gain[i] == INT16_MIN)
      level = 127;
    else if (level != 127)
      level += 8 * noise - gain - f->gain[i] + f->level_mod[i];
    frame[i] = f->waves[i] | ((i & 1) << 5);
    frame[8 + 3*i] = (uint8_t)(level < 0 ? 0 : level > 127 ? 127 : level);
    cents[i] = (int32_t)freq + f->tune[i] + f->pitch_mod[i];
  }
  cents[8] = noise ? 0 : f->fundamental;
  ma5_hv_frequencies(frame, cents);
  frame[32] = 0;
  frame[35] = noise ? 4 : 0;
  if (noise) {
    frame[33] = 64;
    frame[34] = 0;
  }
  return 1;
}

static unsigned hv_offset(const uint8_t *p) {
  return (hv_pair(p) << 14) | hv_pair(p + 2);
}

/* SMW5 af220 and af910. Directory offsets are relative to HVTD, not
   the end of the directory. The longer match wins (e.g. Si before S). */
unsigned ma5_hv_lookup(const uint8_t *bank, size_t bytes, const uint8_t *phones,
                       size_t length, uint32_t offsets[2]) {
  offsets[0] = offsets[1] = 0;
  if (!bank || !phones || bytes < 24 || memcmp(bank, "HVTD", 4) ||
      hv_offset(bank + 4) != bytes - 8 || hv_pair(bank + 8) != 1 ||
      hv_pair(bank + 10) != 0)
    return 0;
  unsigned groups = hv_pair(bank + 18), names = hv_pair(bank + 20);
  unsigned first = 24 + 5 * groups, end = first + 14 * names;
  if (!groups || !names || !hv_pair(bank + 22) || end > bytes)
    return 0;
  unsigned found = 0;
  while (length && found < 2) {
    unsigned start = 0;
    for (unsigned i = 24; i < first; i += 5) {
      if (bank[i] == *phones) {
        start = hv_offset(bank + i + 1);
        break;
      }
    }
    if (!start)
      break;
    if (start < first || start >= end || (start - first) % 14)
      return 0;
    unsigned longest = 0, record = 0;
    for (unsigned i = start; i < end && bank[i] == *phones; i += 14) {
      unsigned n = 0;
      while (n < 10 && bank[i+n])
        ++n;
      if (n > longest && n <= length && !memcmp(bank + i, phones, n)) {
        longest = n;
        record = hv_offset(bank + i + 10);
      }
    }
    if (!longest)
      break;
    if (record < end || record > bytes - 10 ||
        hv_pair(bank + record + 2) > (bytes - record - 10) / 26) {
      offsets[0] = 0;
      return 0;
    }
    offsets[found++] = record;
    phones += longest;
    length -= longest;
  }
  return found;
}

/* The source record begins with five 14-bit pairs, followed by 26-byte
   rows. Keep the unbounded cursor separate from the clamped read index. */
int ma5_hv_begin(ma5_hv_cursor *c, const uint8_t header[10],
                 unsigned duration, unsigned stride, int linked) {
  unsigned count = hv_pair(header + 2);
  if (!count || !duration || !stride || stride > 65535)
    return 0;
  unsigned row = 0;
  if (linked && !hv_pair(header)) {
    unsigned limit = hv_pair(header + 6);
    row = hv_pair(header + 4);
    if (row >= limit)
      row = limit ? limit - 1 : 0;
  }
  *c = (ma5_hv_cursor){0, row, stride, duration};
  return 1;
}

int ma5_hv_schedule(ma5_hv_cursor *c, const uint8_t header[10],
                    const uint8_t next[10], ma5_hv_selection *out) {
  unsigned count = hv_pair(header + 2);
  if (!count || !c->duration || c->tick >= c->duration || !c->stride ||
      c->stride > 65535 || c->row > 65535 + count)
    return 0;
  unsigned row = c->row;
  if (c->duration == 1) {
    row = count - 1;
  } else if (row && row < count && c->duration < count) {
    unsigned left = c->duration - c->tick;
    unsigned remaining = count - row;
    /* SMW5 aef20 truncates the Q15 reciprocal before multiplication. */
    unsigned advance = left <= 128 ? (remaining * (32768u / left)) >> 15
                                   : remaining / left;
    if (advance > c->stride)
      row += advance - c->stride;
  }
  out->row = row < count ? row : count - 1;
  out->blend = 0;
  out->adjacent = 0;
  if (next && ((c->duration >= 6 && c->tick >= c->duration - 2) ||
               (c->duration == 5 && c->tick == 4))) {
    unsigned index = hv_pair(next) ? 0 : hv_pair(next + 4);
    if (index >= hv_pair(next + 2))
      return 0;
    out->adjacent = index;
    out->blend = c->duration == 5 || c->tick == c->duration - 2 ? 8 : 4;
  }
  c->row = out->row + c->stride;
  ++c->tick;
  return 1;
}

int ma5_hv_next_frame(ma5_hv_cursor *cursor, ma5_hv_formants *controls,
                       const uint8_t *record, size_t bytes,
                       const uint8_t *next, size_t next_bytes, uint8_t frame[36]) {
  ma5_hv_selection selection;
  ma5_hv_cursor c = *cursor;
  if (bytes < 10 || (next && next_bytes < 10) ||
      !ma5_hv_schedule(&c, record, next, &selection) ||
      selection.row >= (bytes - 10) / 26 ||
      (selection.blend && selection.adjacent >= (next_bytes - 10) / 26))
    return 0;
  controls->blend = (uint8_t)selection.blend;
  memcpy(controls->row, record + 10 + 26 * selection.row, 26);
  if (selection.blend)
    memcpy(controls->adjacent, next + 10 + 26 * selection.adjacent, 26);
  if (!ma5_hv_frame(frame, controls))
    return 0;
  *cursor = c;
  return 1;
}

/* One active tick of an already compiled phoneme event. The caller
   supplies the selected bank, HVD voice body and local pitch variation
   table. Reset state to zero at script start and pass tick=0 on each
   new note. Failed reads leave the playback state unchanged. */
int ma5_hv_speak(ma5_hv_speech *state, const uint8_t *bank, size_t size,
                 const uint8_t body[46], const int16_t variation[128],
                 const uint8_t *phones, size_t length,
                 const uint8_t *curves, size_t bytes, unsigned tick,
                 unsigned duration, uint8_t pitch, uint8_t velocity,
                 uint8_t frame[36]) {
  ma5_hv_speech next = *state;
  uint32_t offsets[2];
  if (!duration || duration > 16383 || tick >= duration ||
      !ma5_hv_lookup(bank, size, phones, length, offsets))
    return 0;
  const uint8_t *record = bank + offsets[0];
  const uint8_t *other = offsets[1] ? bank + offsets[1] : NULL;
  if (!tick) {
    unsigned period = hv_pair(bank + 12);
    if (!period || !ma5_hv_begin(&next.cursor, record, duration,
                                 period < 20 ? 20 / period : 1,
                                 next.link == offsets[0]))
      return 0;
    next.vibrato = 0;
  }
  if (next.cursor.tick != tick || next.cursor.duration != duration)
    return 0;
  ma5_hv_cursor probe = next.cursor;
  ma5_hv_selection selected;
  if (!ma5_hv_schedule(&probe, record, other, &selected))
    return 0;
  ma5_hv_note note = {duration, tick, next.phase, (uint16_t)hv_pair(bank+16),
                      next.bend_semitones ? 100 * next.bend_semitones : 1200,
                      pitch, velocity, next.cursor.row >= hv_pair(record+2),
                      hv_pair(record + 10 + 26*selected.row) == 16383, next.vibrato};
  ma5_hv_formants controls = {0};
  if (!ma5_hv_controls(&controls, body, &note, curves, bytes, variation) ||
      !ma5_hv_next_frame(&next.cursor, &controls, record, size-offsets[0],
                         other, other ? size-offsets[1] : 0, frame))
    return 0;
  next.link = offsets[1];
  next.vibrato = note.vibrato;
  next.phase = (next.phase + 1) % 24;
  *state = next;
  return 1;
}

/* SMW5 c946e. A partial update retains the previous waveform selectors. */
unsigned ma5_hv_command(uint8_t out[39], const uint8_t *frame, unsigned size,
                        uint8_t indicators, uint8_t channel) {
  if ((size != 1 && size != 28 && size != 36 && size != 37) ||
      (channel > 15 && channel != 127))
    return 0;
  unsigned start = size == 1 ? 536 : size == 28 ? 508 : 500;
  memmove(out + 2, frame, size);
  out[0] = start & 127;
  out[1] = 128 | (start >> 7);
  if (size != 1) {
    out[2 + 532 - start] = indicators & 3;
    if (channel != 127)
      out[2 + 533 - start] &= 63;
  }
  if (channel != 127 && (size == 1 || size == 37))
    out[size + 1] = (out[size + 1] & 112) | channel;
  out[size + 1] |= 128;
  return size + 2;
}

void ma5_hv_port_init(ma5_hv_port *h) {
  memset(h, 0, sizeof *h);
  ma5_hv_init48(&h->patch, h->release);
}

int ma5_hv_write(ma5_hv_port *h, unsigned address, uint8_t value) {
  if (address < 500 || address > 536)
    return 0;
  if (address == 536) {
    h->channel = value & 15;
    h->voice.reset |= (value >> 4) & 1;
    h->mute = (value >> 5) & 1;
    h->patch.pending = (value >> 6) & 1;
  } else {
    h->regs[address - 500] = value;
    if (address == 535) {
      ma5_hv_decode(&h->patch, h->regs);
      h->center = (value >> 1) & 1;
    }
  }
  return 1;
}

void ma5_hv_init48(ma5_hv_patch *p, uint32_t release[10]) {
  p->rate = 48000;
  p->decay[0] = 1067870819u; /* t_decay3[44], Q30 */
  p->decay[1] = 1u << 30;
  for (unsigned i = 0; i < 10; ++i)
    release[i] = 32768u - (32768u * i) / 9;
}

static uint16_t number(const uint8_t *d) {
  return (uint16_t)(((d[0] & 7) << 7) | (d[1] & 127));
}

void ma5_hv_decode(ma5_hv_patch *p, const uint8_t regs[36]) {
  for (unsigned i = 0; i < 8; ++i) {
    p->data[2*i] = regs[i] & 31;
    p->data[2*i+1] = (regs[i] >> 5) & 1;
    const uint8_t *src = regs + 8 + i*3;
    uint8_t *dst = p->data + 16 + i*4;
    uint16_t f = number(src + 1);
    dst[0] = src[0] & 127;
    dst[1] = (src[1] >> 3) & 7;
    dst[2] = (uint8_t)f;
    dst[3] = (uint8_t)(f >> 8);
  }
  p->shift = (regs[33] >> 3) & 7;
  p->frequency = number(regs + 33);
  p->noisy = (regs[35] >> 2) & 1;
  p->bypass = regs[35] & 1;
}

static int hv_samples(ma5_hv *v, const ma5_hv_patch *p,
                  const int16_t *const waves[32], uint32_t bus,
                  const uint32_t *release, uint32_t count,
                  int32_t *left, int32_t *right, unsigned frames) {
  /* 6ddc takes both output gains before gate transitions. A new latch
     therefore affects the next block, even on mid-block restarts. */
  ma5_hv_gain(v, bus, p->bypass);
  if (!p->pending && v->stage > 1) {
    v->age = 0;
    v->stage = 1;
    ma5_hv_setup(v, p, waves);
  } else if (p->pending && !v->stage) {
    v->stage = 3;
    ma5_hv_setup(v, p, waves);
  }
  /* 1d060 returns the old high half. All bits of the shifted word
     participate in the feedback addition. */
  uint32_t x = v->noise_state;
  v->noise_state = 2u*x + (((x >> 31) ^ (x >> 2)) | (x == 0));
  ma5_hv_excitation(v, (int16_t)(x >> 16));
  for (unsigned i = 0; i < frames; ++i) {
    if (ma5_hv_envelope(v, release, count))
      ma5_hv_setup(v, p, waves);
    ma5_hv_mix(v, left + i, right + i);
  }
  return 1;
}

int ma5_hv_render(ma5_hv *v, const ma5_hv_patch *p,
                  const int16_t *const waves[32], uint32_t bus,
                  const uint32_t *release, uint32_t count,
                  int32_t *left, int32_t *right, unsigned frames) {
  if (!frames || frames > 64 || !p->rate || (count && !release))
    return 0;
  if (ma5_hv_refresh(v, p->noisy))
    ma5_hv_setup(v, p, waves);
  return hv_samples(v, p, waves, bus, release, count, left, right, frames);
}

int ma5_hv_block(ma5_hv_port *h, const int16_t *const waves[32], uint32_t bus,
                 uint32_t level, uint32_t left_pan, uint32_t right_pan,
                 uint32_t pitch, int32_t *left, int32_t *right, unsigned frames) {
  if (!frames || frames > 64 || !h->patch.rate)
    return 0;
  h->patch.pitch = pitch;
  /* Live noise refresh samples the previous channel. Envelope restarts
     inside this block will instead see the incoming pan and level. */
  if (ma5_hv_refresh(&h->voice, h->patch.noisy))
    ma5_hv_setup(&h->voice, &h->patch, waves);
  ma5_hv_channel(&h->voice, level, left_pan, right_pan, h->mute, h->center);
  return hv_samples(&h->voice, &h->patch, waves, bus, h->release, 10,
                       left, right, frames);
}

/* 6b48. Switching out of noise first releases the old bank. */
int ma5_hv_refresh(ma5_hv *v, uint8_t next_noisy) {
  if (next_noisy == 1)
    return v->noisy == 1;
  if (v->noisy == 1 && v->stage > 1) {
    v->age = 0;
    v->stage = 1;
  }
  return 0;
}

/* 63d0. Parameter writes and the active oscillator bank are separate. */
int ma5_hv_setup(ma5_hv *v, const ma5_hv_patch *p,
                 const int16_t *const waves[32]) {
  if (!p->rate)
    return 0;
  uint64_t f = p->shift < 64 ? (uint64_t)p->frequency << p->shift : 0;
  uint32_t hz = (uint32_t)((f * 48000) >> 20);
  if (!p->bypass)
    hz = (uint32_t)(((uint64_t)hz * p->pitch + 32768) >> 16);
  v->duration = p->rate / (hz ? hz : 1);
  v->noisy = p->noisy;
  v->pending = p->pending;
  v->decay = p->decay[!!p->noisy];
  for (unsigned i = 0; i < 2; ++i)
    v->latched[i] = v->channel[i];
  for (unsigned i = 0; i < 8; ++i) {
    const uint8_t *d = p->data + 16 + 4 * i;
    uint32_t n = d[2] | (uint32_t)d[3] << 8;
    int32_t gain = (int32_t)(32768 * pow(10.0, -0.0425 * (d[0] & 127)) + 0.5);
    ma5_hv_osc *o = &v->osc[i];
    o->wave = waves[p->noisy ? 0 : p->data[2*i] & 31];
    o->step = (196608000u / p->rate) * (n << (d[1] & 31));
    o->gain = p->data[2*i+1] == 1 ? -gain : gain;
  }
  return 1;
}

/* 7240. Stage 3 keeps the age inherited from the preceding release. */
int ma5_hv_envelope(ma5_hv *v, const uint32_t *release, uint32_t count) {
  if (v->reset == 1) {
    v->reset = 0;
    v->stage = v->level = 0;
  } else if (v->stage == 2 || v->stage == 3) {
    if (v->stage == 2)
      v->age = 0;
    v->stage = 5;
    v->level = 32768;
    for (unsigned i = 0; i < 8; ++i)
      v->osc[i].phase = 0;
    return 1;
  } else if (v->stage == 5 && !v->noisy) {
    v->level = (uint32_t)(((uint64_t)v->level * v->decay) >> 30);
    if (++v->age >= v->duration) {
      v->age = 0;
      v->stage = 1;
    }
  } else if (v->stage == 1) {
    if (++v->age < count) {
      v->level = (uint32_t)(((uint64_t)v->level * release[v->age]) >> 15);
    } else {
      v->level = 0;
      v->stage = !v->noisy && v->pending ? 3 : 0;
    }
  }
  return 0;
}

/* M5_EmuHw 6e83. The last tap combines the old fourth and new third
   stages. Preserve the separate signed shifts at each stage. */
void ma5_hv_excitation(ma5_hv *v, int16_t sample) {
  int32_t *h = v->history;
  int32_t a = (h[0] + sample) >> 1;
  int32_t b = (h[1] + a) >> 1;
  int32_t c = (h[2] + b) >> 1;
  v->excitation = (h[3] + b) >> 2;
  h[0] = sample;
  h[1] = a;
  h[2] = b;
  h[3] = c;
}

/* 6ccc and 6de3. Bypass overrides both the channel mute and the pan. */
void ma5_hv_channel(ma5_hv *v, uint32_t level, uint32_t left,
                    uint32_t right, int mute, int center) {
  for (unsigned i = 0; i < 2; ++i) {
    uint32_t pan = i ? right : left;
    v->channel[i] = mute ? 0 : center ? level : (level * pan) >> 15;
  }
}

void ma5_hv_gain(ma5_hv *v, uint32_t bus, int bypass) {
  for (unsigned i = 0; i < 2; ++i)
    v->gain[i] = bypass ? bus : (uint32_t)(((uint64_t)bus * v->latched[i]) >> 15);
}

/* 6ee8..7224. The oscillator phase wraps modulo 2^32. A silent
   oscillator still advances when the voice envelope is nonzero. */
void ma5_hv_mix(ma5_hv *v, int32_t *left, int32_t *right) {
  if (!v->level)
    return;
  int32_t sum = 0;
  for (unsigned i = 0; i < 8; ++i) {
    ma5_hv_osc *o = &v->osc[i];
    if (o->gain) {
      int32_t x = o->wave[o->phase >> 22];
      if (v->noisy) {
        x += v->excitation;
        if (x < -32768)
          x = -32768;
        if (x > 32767)
          x = 32767;
      }
      sum += (int32_t)((int64_t)x * o->gain >> 15);
    }
    o->phase += o->step;
  }
  int32_t x = (int32_t)((int64_t)sum * v->level >> 15);
  int32_t *out[2] = {left, right};
  for (unsigned i = 0; i < 2; ++i) {
    int32_t y = (int32_t)((int64_t)x * v->gain[i] >> 15);
    *out[i] = (int32_t)((uint32_t)*out[i] + (uint32_t)y);
  }
}
