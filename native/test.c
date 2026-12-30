#include "ma1.h"
#include "ma2.h"
#include "ma5_hv.h"
#include "ma5_voice.h"
#include "ma5_fifo.h"
#include "ma57_tone.h"
#include "ma7_fm.h"
#include "ma_adpcm.h"
#include "ma_ports.h"
#include "ma_mobile_pitch.h"
#include "ma_score.h"
#include "ma_spatial.h"
#include <inttypes.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "line %d failed %s\n", __LINE__, #x);                    \
      return 1;                                                                \
    }                                                                          \
  } while (0)
int main(void) {
  {
    uint8_t table[MA1_SSC_SIZE] = {0};
    const uint8_t *record = NULL;
    for (unsigned pc = 0; pc < 256; ++pc) {
      for (unsigned variant = 0; variant < 256; ++variant) {
        record = table + 1;
        int valid = pc < 128 && variant < 128;
        CHECK(ma1_ssc_lookup(table, sizeof table, pc, variant, &record) == valid);
        CHECK(record == (valid ? table + pc * MA1_SSC_RECORD : table + 1));
      }
    }
    CHECK(!ma1_ssc_lookup(table, sizeof table - 1, 0, 0, &record));
    CHECK(!ma1_ssc_lookup(NULL, sizeof table, 0, 0, &record));
    CHECK(!ma1_ssc_lookup(table, sizeof table, 0, 0, NULL));
    /* MTR0 selects program 127 without an embedded setup. */
    uint8_t score[] = {
        'M','M','M','D',0,0,0,38, 'M','T','R',0,0,0,0,28,
        0,0,2,2,0,0, 'M','t','s','q',0,0,0,14,
        0,0,48,127, 0,0x29,4, 5,255,0, 0,0,0,0, 0,0};
    unsigned notes = 0;
    CHECK(!ma1_mmf(score, sizeof score, 48000, NULL, NULL, &notes));
    CHECK(ma1_mmf_ssc(score, sizeof score, 48000, NULL, NULL, &notes, table, sizeof table));
    CHECK(notes == 1);
    CHECK(!ma1_mmf_ssc(score, sizeof score, 48000, NULL, NULL, &notes, table, sizeof table - 1));
    /* A hybrid must contain exactly one legacy part. Siblings before
       and after it cannot supply notes or overrun the top-level chunk. */
    uint8_t hybrid[sizeof score + 28] = {0};
    memcpy(hybrid, score, 8);
    hybrid[7] += 28;
    memcpy(hybrid + 8, "MTR\1", 4);
    hybrid[15] = 6;
    memcpy(hybrid + 22, score + 8, sizeof score - 10);
    memcpy(hybrid + 58, "ATR\0", 4);
    hybrid[65] = 6;
    CHECK(ma1_mmf_ssc(hybrid, sizeof hybrid, 48000, NULL, NULL, &notes, table, sizeof table));
    CHECK(notes == 1);
    hybrid[11] = 0;
    CHECK(!ma1_mmf_ssc(hybrid, sizeof hybrid, 48000, NULL, NULL, &notes, table, sizeof table));
    hybrid[11] = 4;
    hybrid[25] = 1;
    CHECK(!ma1_mmf_ssc(hybrid, sizeof hybrid, 48000, NULL, NULL, &notes, table, sizeof table));
    hybrid[25] = 0;
    hybrid[65] = 9;
    CHECK(!ma1_mmf_ssc(hybrid, sizeof hybrid, 48000, NULL, NULL, &notes, table, sizeof table));
    score[33] = 128;
    CHECK(!ma1_mmf_ssc(score, sizeof score, 48000, NULL, NULL, &notes, table, sizeof table));
  }
  /* Word-wise hashes of the original MA2 and MA3 synth returns, ordered
     by program then key. Both engines use the same frequency mapping. */
  uint32_t mobile_fm = 2166136261u, mobile_wt = 2166136261u;
  for (unsigned pc = 0; pc < 128; ++pc) {
    for (unsigned key = 0; key < 128; ++key) {
      mobile_fm = (mobile_fm ^ mobile_program_pitch(pc, key)) * 16777619u;
      mobile_wt = (mobile_wt ^ mobile_wt_pitch(pc, key)) * 16777619u;
    }
  }
  CHECK(mobile_fm == 0x862b6200u && mobile_wt == 0xa14c7f84u);
  CHECK(mobile_frequency(69, 100, 60) == 261.6);
  CHECK(mobile_frequency(69, 100, 127) == 12544.0);
  CHECK(mobile_frequency(69, 20, 69) == 440.0);
  CHECK(mobile_program_pitch(0, 127) == 0x703ffu);

  {
    ma1_fm fm = {0};
    int16_t a[4800], b[4800];
    /* Instant attack, sustained sine, silent modulator, A4. */
    CHECK(ma1_fm_write(&fm, 0x12, 0x2bc3));
    CHECK(ma1_fm_write(&fm, 0x13, 0xc000));
    CHECK(ma1_fm_write(&fm, 0x31, 72));
    CHECK(ma1_fm_write(&fm, 0, 0xac00));
    CHECK(ma1_fm_write(&fm, 0x32, 1));
    ma1_fm other = fm;
    CHECK(ma1_render(&fm, 48000, a, 4800));
    CHECK(ma1_render(&other, 48000, b, 2005));
    CHECK(other.seq.held == 1 && other.voices[0].hz == 440);
    CHECK(ma1_render(&other, 48000, b + 2005, 1));
    CHECK(!other.seq.held);
    CHECK(ma1_render(&other, 48000, b + 2006, 2794));
    CHECK(!memcmp(a, b, sizeof a));
    CHECK(a[0] == 0 && a[27] > 8180 && a[82] < -8180);
    CHECK(a[2200] == 0 && a[4799] == 0);
    /* AR=14 reaches zero attenuation at 4.65 ms. DR=15 needs
       1.115 ms to reach SL=8. SUS overrides RR=15 on key-off. */
    ma1_fm env = {0};
    CHECK(ma1_fm_write(&env, 0x12, 0x2fff));
    CHECK(ma1_fm_write(&env, 0x13, 0xa000));
    CHECK(ma1_fm_write(&env, 0x31, 72));
    CHECK(ma1_fm_write(&env, 0, 0xac00));
    CHECK(ma1_fm_write(&env, 0x32, 1));
    CHECK(ma1_render(&env, 100000, b, 465));
    double level = env.voices[0].op[1].attenuation;
    CHECK(level >= 0 && level < 0.000001);
    CHECK(ma1_render(&env, 100000, b, 112));
    CHECK(env.voices[0].op[1].attenuation == 24);
    CHECK(ma1_render(&env, 100000, b, 4000));
    level = env.voices[0].op[1].attenuation;
    CHECK(!env.seq.held && level > 24.08 && level < 24.09);
    CHECK(ma1_fm_write(&fm, 0x32, 2));
    CHECK(!fm.started && !fm.voices[0].hz && fm.seq.bank.words[0][2] == 0x2bc3);
    CHECK(ma1_fm_write(&fm, 0x32, 0));
    CHECK(ma1_fm_write(&fm, 0x13, 0xc008));
    for (unsigned j = 0; j < 4; ++j)
      CHECK(ma1_fm_write(&fm, 0, 0xac5f | (j << 8)));
    CHECK(ma1_fm_write(&fm, 0x32, 1));
    CHECK(ma1_render(&fm, 48000, a, 4800));
    CHECK(fm.seq.held == 15 && a[27] > 32720 && a[82] == 0);
    for (unsigned j = 0; j < 4800; ++j)
      CHECK(a[j] >= 0);
  }
  {
    ma1_fm fm = {0};
    ma1_sequencer *s = &fm.seq;
    CHECK(ma1_clock_hz(s) == 2688000);
    CHECK(ma1_write(s, 0x33, 6) && ma1_clock_hz(s) == 27821000);
    CHECK(!ma1_write(s, 0x39, 54) && ma1_write(s, 0x33, 0));
    for (unsigned n = 1; n < 512; ++n)
      CHECK(ma1_write(s, 0x39, n) == (n >= 48 && n <= 498));
    CHECK(ma1_clock_hz(s) == 27853326.75 && !ma1_write(s, 0x33, 1));
    CHECK(ma1_write(s, 0x39, 48) && ma1_clock_hz(s) == 2684658);
    CHECK(ma1_write(s, 0x39, 54) && ma1_clock_hz(s) == 3020240.25);
    CHECK(ma1_write(s, 0x39, 0) && ma1_clock_hz(s) == 2688000);
    CHECK(ma1_fm_write(&fm, 0x12, 0x2bc3) && ma1_fm_write(&fm, 0x13, 0xc000));
    CHECK(ma1_fm_write(&fm, 0, 0xac5f) && ma1_fm_write(&fm, 0x32, 1));
    CHECK(ma1_write(s, 0x35, 31) && ma1_write(s, 0x36, 31) && ma1_write(s, 0x37, 31));
    ma1_outputs out[64];
    int16_t dry[64];
    ma1_fm reference = fm;
    CHECK(ma1_render(&reference, 48000, dry, 64));
    CHECK(ma1_render_outputs(&fm, 48000, out, 64));
    CHECK(!out[27].fm && !out[27].speaker && !out[27].speaker_inverted && !out[27].headphone);
    CHECK(fm.voices[0].op[1].phase == reference.voices[0].op[1].phase);
    CHECK(ma1_write(s, 0x38, 0) && !ma1_write(s, 0x38, 32));
    for (unsigned n = 0; n <= 31; ++n) {
      CHECK(ma1_write(s, 0x35, 25) && ma1_write(s, 0x36, n) && ma1_write(s, 0x37, 31));
      CHECK(ma1_render_outputs(&fm, 48000, out, 64));
      CHECK(ma1_render(&reference, 48000, dry, 64));
      double gain = n ? pow(10, ((double)n - 31) / 20) : 0;
      for (unsigned i = 0; i < 64; ++i) {
        CHECK(out[i].headphone == dry[i]);
        CHECK(fabs(out[i].fm - dry[i] * gain) <= 0.500001);
        CHECK(fabs(out[i].speaker - dry[i] * gain * 0.5011872336272722) <= 0.500001);
        CHECK(out[i].speaker_inverted == -out[i].speaker);
      }
    }
    CHECK(ma1_write(s, 0x37, 0) && ma1_write(s, 0x38, 8));
    CHECK(ma1_render_outputs(&fm, 48000, out, 64));
    CHECK(out[0].speaker && !out[0].speaker_inverted && !out[0].headphone);
    CHECK(ma1_write(s, 0x37, 31) && ma1_write(s, 0x38, 4));
    CHECK(ma1_render_outputs(&fm, 48000, out, 64));
    CHECK(!out[0].speaker && !out[0].fm && out[0].headphone);
    CHECK(ma1_write(s, 0, 0xac00) && ma1_write(s, 0x38, 1));
    uint64_t clock = fm.countdown;
    CHECK(!s->count && !ma1_write(s, 0, 0xac00) && s->volume[1] == 31);
    CHECK(ma1_render_outputs(&fm, 48000, out, 64) && fm.countdown == clock);
    CHECK(!out[0].headphone && !out[0].speaker);
    CHECK(ma1_fm_write(&fm, 0x32, 2) && !s->analog_on && !s->digital_off);
    CHECK(!s->volume[0] && !s->volume[1] && !s->volume[2] && s->bank.words[0][2] == 0x2bc3);
  }
  {
    ma1_sequencer seq = {0};
    ma1_tick_events tick;
    CHECK(ma1_write(&seq, 0x10, 0x1234) && ma1_write(&seq, 0x30, 0x3210));
    CHECK(ma1_write(&seq, 0x31, 72) && ma1_tick_numerator(&seq) == 365);
    CHECK(ma1_write(&seq, 0x33, 3) && ma1_write(&seq, 0x36, 31));
    CHECK(!ma1_write(&seq, 0x36, 32) && seq.volume[1] == 31);
    CHECK(ma1_write(&seq, 0x34, 33) && ma1_refill_requested(&seq));
    CHECK(!ma1_write(&seq, 0, 0x4000));
    CHECK(ma1_write(&seq, 0, 0x4400) && ma1_write(&seq, 0, 0x455f));
    CHECK(ma1_write(&seq, 0, 0x4611) && ma1_write(&seq, 0, 0x4788));
    CHECK(!ma1_tick(&seq, &tick) && seq.count == 4);
    CHECK(ma1_write(&seq, 0x32, 1) && !ma1_refill_requested(&seq));
    CHECK(ma1_tick(&seq, &tick) && tick.count == 3 && seq.held == 7);
    CHECK(tick.events[1].tie && ma1_refill_requested(&seq));
    CHECK(ma1_tick(&seq, &tick) && tick.key_off == 1 && !tick.count);
    CHECK(ma1_tick(&seq, &tick) && tick.key_off == 4 && !tick.count);
    CHECK(ma1_tick(&seq, &tick) && tick.count == 1 && seq.held == 10);
    CHECK(ma1_write(&seq, 0x32, 2) && !seq.held && !seq.bank.part[1]);
    CHECK(seq.bank.words[0][0] == 0x1234 && !seq.volume[1] && !seq.tempo);
    CHECK(!ma1_write(&seq, 0, 0x4400) && ma1_write(&seq, 0x32, 0));
    CHECK(ma1_write(&seq, 0x32, 1) && ma1_write(&seq, 0x34, 32));
    for (unsigned i = 0; i < 32; ++i)
      CHECK(ma1_write(&seq, 0, 0x4400));
    CHECK(!ma1_write(&seq, 0, 0x4400) && !ma1_refill_requested(&seq));
    CHECK(ma1_tick(&seq, &tick) && tick.count == 32 && ma1_refill_requested(&seq));
    CHECK(ma1_write(&seq, 0, 0x3087) && ma1_write(&seq, 0, 0x4400));
    CHECK(ma1_tick(&seq, &tick) && tick.events[0].rest && seq.bank.part[0] == 7);
    CHECK(ma1_tick(&seq, &tick) && ma1_tick(&seq, &tick) && ma1_tick(&seq, &tick));
    CHECK(tick.count == 1 && tick.events[0].timbre == 7);
  }
  CHECK(ma5_slot_count(ma5_extra_pages(0x35), 0) == 16);
  CHECK(ma5_slot_count(ma5_extra_pages(0x36), 0) == 32);
  CHECK(ma5_slot_count(ma5_extra_pages(0x37), 1) == 16);
  CHECK(ma5_slot_count(ma5_extra_pages(0x38), 0) == 32);
  CHECK(ma5_slot_count(ma5_extra_pages(0x38), 1) == 32);
  CHECK(ma5_slot_count(ma5_extra_pages(0x45), 1) == 16);
  {
    ma1_bank bank = {0};
    ma1_event e;
    CHECK(ma1_multiple_x2(0) == 1 && ma1_multiple_x2(7) == 14);
    CHECK(ma1_write_timbre(&bank, 0x30, 0x3210));
    CHECK(!ma1_write_timbre(&bank, 0x30, 0x8000));
    CHECK(ma1_execute(&bank, 0x4600, &e) && e.part == 2 && e.timbre == 2);
    CHECK(e.midi == 49 && e.interval == 0 && e.gate == 1);
    CHECK(ma1_write_timbre(&bank, 0x2c, 0xb6ad));
    CHECK(ma1_write_timbre(&bank, 0x2d, 0xb55e));
    CHECK(ma1_write_timbre(&bank, 0x2f, 0xc000));
    CHECK(ma1_execute(&bank, 0x3287, &e) && e.rest && e.interval == 3);
    CHECK(bank.part[2] == 7 && bank.part[3] == 3);
    CHECK(ma1_execute(&bank, 0xfedf, &e) && e.timbre == 7 && e.midi == 84);
    CHECK(e.vibrato && e.tie && !e.interval && !e.gate);
    CHECK(e.modulator.ml == 5 && e.modulator.vib && !e.modulator.egt);
    CHECK(e.modulator.sus && e.modulator.rr == 10 && e.modulator.dr == 11);
    CHECK(e.modulator.ar == 6 && e.modulator.sl == 13 && e.modulator.tl == 21);
    CHECK(e.modulator.wav && e.modulator.fl == 6 && e.carrier.ar == 3);
    CHECK(!ma1_execute(&bank, 0x4000, &e) && e.midi == 84);
    CHECK(ma1_execute(&bank, 0x3258, &e) && e.interval == 1 && e.timbre == 7);
    CHECK(ma1_execute(&bank, 0x6c56, &e) && e.midi == 57 && e.gate == 11);
  }
  {
    /* A missing X selector leaves the event stream unchanged. */
    const uint8_t factory[] = "HV#JK11L0S54\x82\xb6\x82\xe3-";
    const uint8_t implicit[] = "HV#JL0S544\x82\xb6\x82\xe3-10";
    const uint8_t explicit_voice[] = "HV#JX0L0S54\x82\xb6\x82\xe3-";
    uint8_t a[64], b[64];
    unsigned ticks;
    size_t n = ma5_hv_script(implicit, sizeof implicit - 1, a, sizeof a, &ticks);
    CHECK(n >= 11 && ticks == 14 && !memcmp(a + 8, "dZM", 3));
    CHECK(ma5_hv_script(factory, sizeof factory - 1, b, sizeof b, NULL) == n);
    CHECK(!memcmp(a, b, n));
    CHECK(!ma5_hv_script((const uint8_t *)"HV#JKS50", 8, b, sizeof b, NULL));
    CHECK(ma5_hv_script(explicit_voice, sizeof explicit_voice - 1, b, sizeof b, NULL) == n);
    CHECK(!memcmp(a, b, n));
  }
  {
    const uint8_t script[] = "HV#JK2S15\x82\xa0K0W5S50\x82\xa4\x82\xa7";
    uint8_t out[96];
    size_t n = ma5_hv_script(script, sizeof script - 1, out, sizeof out, NULL);
    CHECK(n == 55 && out[4] == 43);
    CHECK(!memcmp(out + 22, "\x2b\xc0\x00\x00\xb0\x14\x3c", 7));
    CHECK(out[33] == 8 && !memcmp(out + 37, "wo", 2));
  }
  {
    const uint8_t script[] = "HV#J\r\nK2\x82\xa0" "52*";
    uint8_t out[64];
    unsigned program, ticks;
    CHECK(ma5_hv_header(script, sizeof script - 1, &program) == 8 && program == 2);
    CHECK(!ma5_hv_header(script, 6, NULL));
    CHECK(ma5_hv_script(script, sizeof script - 1, out, sizeof out, &ticks) == 33);
    CHECK(ticks == 28 && !memcmp(out + 13, "\x40\x54\x3d\x60\x44\x3a\x7f\x5c\x32", 9));
    CHECK(out[28] == 86 && out[30] == 28);
  }
  CHECK(ma5_hv_tick_ms(0) == 0 && ma5_hv_tick_ms(574) == 11480);
  CHECK(ma5_hv_tick_ms(575) == 11501 && ma5_hv_tick_ms(1150) == 23002);
  CHECK(ma5_hv_service_ms(0) && ma5_hv_service_ms(11480));
  CHECK(!ma5_hv_service_ms(11500) && ma5_hv_service_ms(11501));
  CHECK(!ma5_hv_service_ms(23001) && ma5_hv_service_ms(23002));
  {
    const uint8_t script[] = "HV#JX1L1W3S70.S50E2\x82\xcd";
    const uint8_t start[] = {0, 0xb0, 20, 12, 1, 255, 0, 0, 0x90, 192, 89, 8};
    uint8_t out[64];
    unsigned ticks = 0;
    size_t n = ma5_hv_script(script, sizeof script - 1, out, sizeof out, &ticks);
    CHECK(n >= sizeof start && ticks == 9 && !memcmp(out, start, sizeof start));
    for (size_t i = 0; i < n; ++i)
      CHECK(!ma5_hv_script(script, sizeof script - 1, out, i, NULL));
  }
  {
    /* W2 precedes the rest. A quick upward bend reaches its target
       at position 20, and L1 gives the contracted syllable eight ticks. */
    const uint8_t script[] = "HV#Jx8W2S53'\x81\x40S50L1\x82\xbf\x82\xa5";
    const uint8_t expected[] = {
        0, 0xb0, 20, 6, 7, 0x90, 128, 89, 8, 21, 0, 3, 't', 'S', 'e',
        3, 0, 0, 64, 20, 60, 69, 127, 60, 69, 2, 0, 96, 127, 96, 0, 8, 255, 0};
    uint8_t out[sizeof expected];
    unsigned ticks = 0;
    CHECK(ma5_hv_script(script, sizeof script - 1, out, sizeof out, &ticks) == sizeof out);
    CHECK(ticks == 15 && !memcmp(out, expected, sizeof out));
  }
  {
    /* SMW5 script events at 6ddde. A bare note retains the octave. */
    const uint8_t script[] = "HV#JK2S55E1\x82\xa0" "B\x82\xa2";
    const uint8_t expected[] = {
        0, 0x90, 180, 89, 3, 17, 0, 2, 'a', 'i', 2, 0, 0, 64, 127, 0, 64,
        2, 0, 96, 127, 96, 0,
        3, 0x90, 187, 89, 2, 16, 0, 1, 'i', 2, 0, 0, 64, 127, 0, 64,
        2, 0, 96, 127, 96, 0, 2, 255, 0};
    uint8_t out[sizeof expected];
    unsigned ticks = 0;
    CHECK(ma5_hv_script(script, sizeof script - 1, out, sizeof out, &ticks) == sizeof out);
    CHECK(ticks == 5 && !memcmp(out, expected, sizeof out));
  }
  {
    /* The rest adds five ticks. The rising bend replaces the pending dip. */
    const uint8_t script[] = "HV#JK2S55\x82\xa0_ ^\x82\xa2";
    const uint8_t expected[] = {
        0, 0x90, 128, 89, 3, 16, 0, 1, 'a', 2, 0, 0, 64, 127, 0, 64,
        2, 0, 96, 127, 96, 0,
        8, 0x90, 128, 89, 2, 16, 0, 1, 'i', 2, 0, 0, 64, 127, 60, 69,
        2, 0, 96, 127, 96, 0, 2, 255, 0};
    uint8_t out[sizeof expected];
    unsigned ticks = 0;
    CHECK(ma5_hv_script(script, sizeof script - 1, out, sizeof out, &ticks) == sizeof out);
    CHECK(ticks == 10 && !memcmp(out, expected, sizeof out));
  }
  {
    /* B3 at S57 occupies one tick for this vowel. */
    const uint8_t script[] = "HV#Jx0\r\ns57b3^5\x82\xa0";
    const uint8_t expected[] = {
        0, 0x90, 211, 89, 1, 16, 0, 1, 'a', 2, 0, 0, 64, 127, 44, 91,
        2, 0, 96, 127, 96, 0, 1, 255, 0};
    uint8_t out[sizeof expected];
    unsigned ticks = 0;
    CHECK(ma5_hv_script(script, sizeof script - 1, out, sizeof out, &ticks) == sizeof out);
    CHECK(ticks == 1 && !memcmp(out, expected, sizeof out));
    CHECK(!ma5_hv_script(script, sizeof script - 1, out, sizeof out - 1, NULL));
  }
  {
    ma5_hv_port h;
    ma5_hv_port_init(&h);
    CHECK(!ma5_hv_write(&h, 499, 0) && !ma5_hv_write(&h, 537, 0));
    CHECK(ma5_hv_write(&h, 500, 38));
    CHECK(ma5_hv_write(&h, 509, 0x15) && ma5_hv_write(&h, 510, 0x26));
    CHECK(!h.patch.data[0] && !h.patch.data[18]);
    CHECK(ma5_hv_write(&h, 535, 0x84));
    CHECK(h.patch.data[0] == 6 && h.patch.data[1] == 1 && h.patch.noisy);
    CHECK(h.patch.data[17] == 2 && h.patch.data[18] == 166 && h.patch.data[19] == 2);
    CHECK(ma5_hv_write(&h, 536, 0xcf) && h.channel == 15 && h.patch.pending);
    CHECK(ma5_hv_write(&h, 536, 0xbf) && ma5_hv_write(&h, 536, 0xa0));
    CHECK(!h.patch.pending && h.voice.reset && h.mute);
  }
  {
    ma5_hv v = {0};
    ma5_hv_patch p = {.pending = 1, .pitch = 65536};
    uint32_t release[10];
    int16_t wave[1024] = {1000};
    const int16_t *waves[32] = {wave};
    uint8_t regs[36] = {32};
    regs[35] = 4;
    for (unsigned i = 1; i < 8; ++i)
      regs[8 + 3*i] = 127;
    ma5_hv_init48(&p, release);
    ma5_hv_decode(&p, regs);
    ma5_hv_channel(&v, 32768, 32768, 16384, 0, 0);
    int32_t l[48] = {0}, r[48] = {0};
    CHECK(ma5_hv_render(&v, &p, waves, 32768, release, 10, l, r, 48));
    CHECK(!l[0] && !r[47] && v.noise_state == 1 && v.level == 32768);
    CHECK(ma5_hv_render(&v, &p, waves, 32768, release, 10, l, r, 48));
    CHECK(l[0] == -1000 && r[47] == -500 && v.noise_state == 2);
    p.pending = 0;
    CHECK(ma5_hv_render(&v, &p, waves, 32768, release, 10, l, r, 48));
    CHECK(l[0] == -1889 && l[9] == -1000 && !v.stage && !v.level);
  }
  {
    ma5_hv v = {0};
    const int16_t cycle[1024] = {-1001};
    const uint32_t release[] = {0, 16384};
    v.osc[0] = (ma5_hv_osc){cycle, 1, 42, 32768};
    v.stage = 2;
    CHECK(ma5_hv_envelope(&v, release, 2) && !v.osc[0].phase);
    ma5_hv_channel(&v, 32768, 32768, 16384, 0, 0);
    ma5_hv_patch patch = {.rate = 48000, .frequency = 1024, .shift = 10,
                          .bypass = 1, .decay = {1u << 29, 0}};
    const int16_t *waves[32] = {cycle};
    for (unsigned i = 1; i < 8; ++i)
      patch.data[16 + i * 4] = 127;
    patch.data[18] = 1;
    CHECK(ma5_hv_setup(&v, &patch, waves));
    ma5_hv_channel(&v, 0, 0, 0, 1, 0);
    ma5_hv_gain(&v, 32768, 0);
    int32_t l = 1, r = 1;
    ma5_hv_mix(&v, &l, &r);
    CHECK(l == -1000 && r == -500 && v.osc[0].phase == 4096);
    ma5_hv_excitation(&v, -17);
    CHECK(v.excitation == -2 && v.history[3] == -3);
    CHECK(!ma5_hv_envelope(&v, release, 2) && v.stage == 1);
    CHECK(!ma5_hv_envelope(&v, release, 2) && v.level == 8192);
    CHECK(!ma5_hv_envelope(&v, release, 2) && !v.level && !v.stage);
  }
  {
    CHECK(ma5_fifo_ms(8192) == 8192);
    CHECK(ma5_fifo_ms(8196) == 8195);
    CHECK(ma5_fifo_ms5(8195) == 8195);
    CHECK(ma5_fifo_ms5(16380) == 16380);
    CHECK(ma5_fifo_ms5(16385) == 16384);
    CHECK(ma5_fifo_ms5(31470) == 31469);
    CHECK(ma5_fifo_ms5(32770) == 32768);
    ma5_fifo_command q[] = {
        {4, 192, 256, 0, 0, 0}, {4, 208, 244, 0, 0, 0},
        {4, 5, 4, 176, 0, 0},   {4, 0, 9, 64, 0, 0},
        {8, 224, 244, 0, 0, 0}, {8, 240, 256, 0, 0, 0},
        {8, 12, 9, 64, 0, 0}};
    CHECK(ma5_fifo_plan(q, 7));
    CHECK(q[0].packet == 0 && q[1].packet == 1 && !q[1].delay_ms);
    CHECK(q[2].packet == 2 && q[3].packet == 2 && q[2].delay_ms == 1);
    CHECK(q[4].packet == 3 && q[4].delay_ms == 1);
    CHECK(q[5].packet == 4 && q[5].delay_ms == 1);
    CHECK(q[6].packet == 5 && q[6].delay_ms == 2);
    /* With three header bytes already fetched, 259 bytes at the
       deadline still allow a refill. One more byte stalls the FIFO. */
    for (unsigned n = 258; n <= 260; ++n) {
      ma5_fifo_command edge[] = {
          {0, 192, 240, 0, 0, 0}, {4, 208, n-251, 0, 0, 0},
          {4, 224, 251, 0, 0, 0}, {4, 240, 13, 0, 0, 0}};
      CHECK(ma5_fifo_plan(edge, 4));
      CHECK(edge[3].packet == 2 && edge[3].delay_ms == (n > 259));
    }
    q[0].bytes = 257;
    CHECK(!ma5_fifo_plan(q, 7));
    q[0].bytes = 1;
    q[0].address = 22528;
    CHECK(!ma5_fifo_plan(q, 3));
  }
  unsigned pan5[2];
  ma5_pan_indices(pan5, 64);
  CHECK(pan5[0] == 960 && pan5[1] == 960);
  ma5_pan_indices(pan5, 127);
  CHECK(pan5[0] == 0 && pan5[1] == 1024);
  CHECK(ma5_gain_scale(0) == 0 && ma5_gain_scale(1024) == 32768);
  CHECK(ma5_gain_index(84) == 884 && ma5_gain_index(93) == 917);
  CHECK(ma5_pitch_register(0x80, 0x81) == 0);
  CHECK(ma5_pitch_register(0xff, 0xff) == (16382u << 6));
  CHECK(ma5_pitch_register(8, 1) == (1024u << 6));
  CHECK(ma5_bend_code(126, 2) == 1145);
  CHECK(ma5_bend_code(127, 2) == 1149);
  CHECK(ma5_bend_code(127, 24) == 4095);
  /* Word-wise checksum of 3,200 captured x86 FIFO pitch writes. */
  uint32_t bend_hash = 2166136261u;
  for (unsigned range = 0; range <= 24; range++)
    for (unsigned high = 0; high < 128; high++)
      bend_hash = (bend_hash ^ ma5_bend_code(high, range)) * 16777619u;
  CHECK(bend_hash == 0x0baf5362u);
  CHECK(ma5_gain_scale(884) == 15393 && ma5_gain_scale(917) == 18393);
  CHECK(ma5_filter_tracking(74, 0) == 0);
  CHECK(ma5_filter_tracking(74, 1) == 1596);
  /* Drum key 42 selects a patch rooted at 90. The observed 0x232
     payload is 81,92 including the restart bit. */
  CHECK(ma5_filter_tracking(90, 1) == ((81 - 64) << 7) + 92);
  CHECK(ma5_filter_tracking(117, 1) == 3402);
  CHECK(ma5_filter_tracking(118, 1) == 8191);
  CHECK(ma5_bus_gain(0xc8) == 21553);
  CHECK(ma5_wt_pitch_code(8000, 60) == 2389);
  CHECK(ma5_wt_pitch_code(24000, 60) == 4096);
  CHECK(ma5_adpcm_ms(992, 32768) == 83);
  CHECK(ma5_adpcm_bytes(155431) == 155520);
  CHECK(ma5_adpcm_bytes(991) == 992);
  CHECK(ma5_stereo_fill_end(991, 32768) == 992);
  CHECK(ma5_stereo_fill_end(993, 32768) == 992 + 144);
  CHECK(ma5_stereo_fill_end(1121, 32768) == 992 + 256);
  CHECK(ma5_stereo_fill_end(43501, 32768) == 43568);
  CHECK(ma5_adpcm_ms(43501, 65536) == 1815);
  CHECK(ma5_adpcm_ms(993, 32768) == 94);
  CHECK(ma5_adpcm_ms(1120, 32768) == 94);
  CHECK(ma5_adpcm_ms(1121, 32768) == 104);
  CHECK(ma5_adpcm_ms(17763, 32768) == 1488);
  CHECK(ma5_adpcm_ms(5444, 15048) == 993);
  CHECK(ma5_adpcm_ms(2248, 21840) == 297);
  CHECK(ma5_tuning(127) == 5 && ma5_tuning(255) == 0);
  CHECK(ma5_wt_tuned(8000, 11, 5) == 2199);
  CHECK(ma5_wt_tuned(11000, 11, 5) == 2639);
  CHECK(ma5_fm_tuned(0, 1) == (1u << 16 | 551));
  uint8_t cue[66] = {'M', 'M', 'M', 'D', 0,   0,   0,   58,  'O', 'P', 'D', 'A',
                     0,   0,   0,   20,  'P', 'r', 'o', 5,   0,   0,   0,   12,
                     0,   0,   0,   0,   0,   0,   1,   244, 0,   0,   2,   88,
                     'M', 'T', 'R', 6,   0,   0,   0,   20,  2,   0,   2,   2};
  uint64_t first, limit;
  CHECK(ma5_score_window(cue, sizeof cue, 2500, &first, &limit));
  CHECK(first == 2000 && limit == 2400);
  for (size_t i = 0; i < sizeof cue; i++) {
    CHECK(!ma5_score_window(cue, i, 2500, &first, &limit));
    CHECK(first == 0 && limit == 2500);
  }
  CHECK(ma5_score_window(cue, sizeof cue, 2400, &first, &limit));
  CHECK(first == 2000 && limit == 2400);
  CHECK(!ma5_score_window(cue, sizeof cue, 2300, &first, &limit));
  cue[23] = 13;
  CHECK(!ma5_score_window(cue, sizeof cue, 2500, &first, &limit));
  cue[23] = 12;
  cue[44] = 3;
  CHECK(!ma5_score_window(cue, sizeof cue, 2500, &first, &limit));
  static ma5_bus b;
  ma5_bus_reset(&b);
  const uint8_t bytes[] = {0, 0, 1, 0x82, 0xab, 0xcd};
  for (unsigned i = 0; i < sizeof bytes; i++)
    CHECK(ma5_bus_write(&b, 2, bytes[i]));
  CHECK(b.memory[0x4000] == 0xab && b.memory[0x4001] == 0xcd &&
        b.tx.phase == 3);
  CHECK(ma5_route(0x1a8, 2, &b.event) && b.event.engine == MA5_RAM_WAVE &&
        !b.event.channel);
  CHECK(ma5_route(0x1cf, 8, &b.event) && b.event.engine == MA5_AUX &&
        b.event.channel == 4);
  CHECK(ma5_route(0x170, 4, &b.event) && !b.event.engine);
  uint8_t patch[78];
  CHECK(!ma5_patch(&b, MA5_FM, 0x5fff, patch));
  CHECK(ma5_patch(&b, MA5_FM, 0x4000, patch) && patch[0] == 21 &&
        patch[5] == 5);
  ma7_motion motion;
  ma7_control c = {0}, e = {.flags = 11,
                            .duration = 100,
                            .position = {3000, 4000, 0},
                            .velocity = {10000, 0, 0}};
  int32_t result[12] = {0};
  ma7_motion_init(&motion);
  ma7_motion_set(&motion, &c, &e);
  CHECK(!ma7_motion_tick(&motion, &c, result));
  motion.active = 1;
  for (int i = 0; i < 7; i++)
    CHECK(ma7_motion_tick(&motion, &c, result) == 7);
  CHECK(result[2] == 1007 && result[9] == 90 && result[10] == 53 &&
        result[11] == 5000);
  CHECK(!ma7_motion_tick(&motion, &c, result));
  for (int sign = -1; sign <= 1; sign += 2) {
    e = (ma7_control){.flags = 2, .position = {sign * 568194, 1, 1}};
    ma7_motion_set(&motion, &c, &e);
    CHECK(ma7_motion_tick(&motion, &c, result) == 7);
    CHECK(result[11] == (sign > 0 ? 568194 : 568192));
  }
  {
    ma2_fm voice = {0};
    const uint8_t pitch[8] = {0, 0, 0x1d, 0x4a, 0x74, 0x41, 0x4d, 0x45};
    voice.v[4] = 4;
    voice.v[28 + 3 * 84] = 5;
    ma2_pitch(&voice, 4, 849, 65536);
    ma5_fm_tick(&voice, 32, pitch);
    uint32_t step[4];
    for (int i = 0; i < 4; i++)
      memcpy(step + i, voice.v + 28 + 84 * i + 80, 4);
    CHECK(step[0] == 27820032 && step[1] == step[0]);
    CHECK(step[2] == 75628544 && step[3] == 29040640);
  }
  {
    /* Nineteen 13-byte triggers fit in each preloaded packet. */
    uint8_t mmf[250] = {'M', 'M', 'M', 'D', 0, 0, 0, 242,
                        'M', 'T', 'R', 0, 0, 0, 0, 232, 2, 0, 2, 2,
                        [36] = 'M', 't', 's', 'q', 0, 0, 0, 204,
                        [244] = 4, 255, 47, 0};
    for (int i = 0; i < 40; i++) {
      uint8_t *e = mmf + 44 + i * 5;
      e[1] = 0x90;
      e[2] = (uint8_t)(40 + i);
      e[3] = 100;
      e[4] = 2;
    }
    ma5_event_delay *d = ma5_score_delays(mmf, sizeof mmf, 41, 16, 0, 0, 0);
    CHECK(d && !d[37].on && d[38].on == 1 && d[39].on == 1);
    CHECK(d[0].off == 1 && d[39].off == 1);
    free(d);
    /* Pick an AL voice before the playback window. Its initial filter
       upload leaves room for 17 triggers instead of 19 in packet one. */
    uint8_t al[333] = {0};
    memcpy(al, mmf, 44);
    al[6] = al[14] = al[42] = 1;
    al[7] = 69;
    al[15] = 59;
    al[43] = 31;
    const uint8_t setup[83] = {
        0, 240, 69, 67, 121, 7, 127, 1, 124, 3, 3, 0, 2,
        [71] = 247, 0, 176, 0, 124, 0, 176, 32, 3, 0, 192, 3};
    memcpy(al + 44, setup, sizeof setup);
    memcpy(al + 127, mmf + 44, sizeof mmf - 44);
    al[127] = 50;
    for (int i = 1; i < 40; i++)
      al[128 + 5 * i] = 0x91;
    d = ma5_score_delays(al, sizeof al, 45, 216, 0, 0, 200);
    CHECK(d && !d[39].on && d[40].on == 1 && d[4].off == 1);
    free(d);
    mmf[44 + 38 * 5] = 1;
    CHECK(!ma5_score_delays(mmf, sizeof mmf, 41, 20, 0, 0, 0));
    /* After 36 notes a 34-byte stream setup fits, but its 4-byte
       end-of-tick latch needs a refill. Missing clips cost no setup. */
    mmf[44 + 38 * 5] = 0;
    mmf[44 + 37 * 5] = 1;
    mmf[44 + 36 * 5 + 1] = 0x99;
    mmf[44 + 36 * 5 + 2] = 0;
    CHECK(!ma5_score_delays(mmf, sizeof mmf, 41, 20, 0, 0, 0));
    d = ma5_score_delays(mmf, sizeof mmf, 41, 20, 1, 0, 0);
    CHECK(d && !d[35].on && !d[36].on && d[36].latch == 1 && d[37].on == 1);
    CHECK(d[36].off == 1);
    free(d);
  }
  static const uint8_t score[] = {
      [0] = 3, [2] = 2, [3] = 2, [36] = 'M', 't', 's',  'q', 0, 0, 0,   13, 0,
      0x1f,    60,      90,      8,          2,   0x0f, 61,  1, 0, 255, 47, 0};
  ma_score_info info;
  CHECK(!ma_score(score, sizeof score, &info, NULL, NULL));
  CHECK(info.channels == 0x80000000u && info.notes == 2 && info.ms == 8 &&
        info.end);
  CHECK(ma_score(score, sizeof score - 1, &info, NULL, NULL) < 0);
  /* M5_EmuSmw5 0xd87b0 limits the decoded value, not the byte count
     alone. Exercise both the time delta and note gate in a complete Mtsq. */
  uint8_t bound[] = {[0] = 2, [20] = 'M', 't', 's', 'q', 0, 0, 0, 15,
                     0x80, 0xff, 0xff, 0x7f, 0x90, 60, 100,
                     0x80, 0xff, 0xff, 0x7f, 0, 255, 47, 0};
  CHECK(!ma_score(bound, sizeof bound, &info, NULL, NULL));
  CHECK(info.ms == 0x1fffff && info.notes == 1 && info.end);
  static const uint8_t too_large[] = {0x81, 0x80, 0x80, 0};
  memcpy(bound + 35, too_large, 4);
  CHECK(ma_score(bound, sizeof bound, &info, NULL, NULL) == -11);
  memcpy(bound + 28, too_large, 4);
  CHECK(ma_score(bound, sizeof bound, &info, NULL, NULL) == -5);
  static const int16_t sine[1024] = {128, 256, -123, -124};
  ma7_fm v = {.volume = 32768, .send = {32768, 16384, 8192}};
  v.op[1] = (ma7_operator){.wave = sine,
                           .level = 0x80000000u,
                           .sustain = 1u << 30,
                           .step = 1u << 22,
                           .gain = 32768,
                           .stage = MA7_SUSTAIN};
  int32_t l[4] = {0}, right[4] = {0}, fx[4],
          amp[4] = {32768, 32768, 32768, 32768};
  CHECK(ma7_fm_run(&v, 0, 0, amp, l, right, fx, 4));
  CHECK(l[0] == 128 && right[1] == 128 && fx[2] == -31);
  v.op[1].phase = 0;
  CHECK(ma5_fm_run(&v, 0, NULL, l, right, 4, 0));
  CHECK(l[2] == -246 && right[3] == -124);
  int32_t win[3] = {0, 0, 1000};
  CHECK(ma7_polar_windows(win) && win[2] == 999);
  uint8_t raw7[58] = {0, 2}, voice7[140];
  CHECK(ma7_patch(voice7, raw7, 58, 0, 0) && voice7[5] == 2);
  CHECK(!ma7_patch(voice7, raw7, 41, 0, 0));
  static ma2 m;
  static int16_t buf[65536];
  uint32_t hash = 2166136261u;
  ma2_init(&m);
  CHECK(!ma2_preset(128));
  CHECK(ma2_voice(m.fm, ma2_preset(0), 1) != 0);
  CHECK(!ma2_drum(127, buf, 65536));
  for (unsigned i = 128; i <= 134; i++) {
    size_t count = ma2_drum(i, buf, 65536);
    CHECK(count > 0 && count <= 65536);
    for (size_t k = 0; k < count; k++)
      hash = (hash ^ (uint16_t)buf[k]) * 16777619u;
  }
  for (unsigned batch = 0; batch < 4; batch++) {
    for (unsigned i = 0; i < 32; i++) {
      ma2_fm *c = &m.fm[i];
      CHECK(!ma2_voice(c, ma2_preset(32 * batch + i), 81));
      ma2_pitch(c, 3, 512 + i, 65536);
      ma2_pan(c, i * 4);
      ma2_volume(c, 32);
      ma2_key(c, 1);
    }
    for (unsigned block = 0; block < 100; block++) {
      if (block == 60)
        for (unsigned i = 0; i < 32; i++)
          ma2_key(&m.fm[i], 0);
      ma2_render(&m, buf, 64);
      for (int k = 0; k < 128; k++)
        hash = (hash ^ (uint16_t)buf[k]) * 16777619u;
    }
  }
  printf("drums + 128 presets %08" PRIx32 "\n", hash);
  CHECK(hash == 0x9c30aa50u);
  ma2_init(&m);
  int16_t data[] = {1000, -1000};
  CHECK(!ma2_pcm_start(m.pcm, data, 2, 2048, 32768, 0));
  ma2_render(&m, buf, 5);
  CHECK(buf[0] == 1000 && !buf[1] && !buf[2] && buf[4] == -1000 &&
        buf[6] == -500 && !buf[8]);
  ma5_lane lane = {0, 127, 0, {0}};
  const uint8_t codes[] = {0x87};
  int16_t sample;
  CHECK(!ma5_read_lane(&lane, codes, 1, MA5_LEFT, 0, 0, &sample));
  CHECK(sample == 236 && lane.next == 1);
  CHECK(!ma5_read_lane(&lane, codes, 1, MA5_LEFT, 0, 1, &sample));
  CHECK(sample == 236 && lane.next == 1);
  ma5_ports m5 = {0};
  m5.size = 3;
  ma5_select(&m5, 1);
  for (int i = 0; i < 4; i++)
    CHECK(ma5_write(&m5, i) == 1);
  CHECK(m5.command.write == 2 && m5.command.data[1] == 1);
  ma7_ports m7 = {0};
  m7.samples[0].mask = 7;
  for (int i = 0; i < 9; i++)
    CHECK(ma7_write(&m7, 6, i) == 1);
  CHECK(m7.samples[0].count == 8 && m7.samples[0].data[0] == 8);
  CHECK(!ma7_write(&m7, 2, 0));
  ma2_init(&m);
  CHECK(!ma2_voice(m.fm, ma2_preset(0), 81));
  ma2_pitch(m.fm, 4, 682, 65536);
  ma2_key(m.fm, 1);
  ma3_render(&m, buf, 64);
  CHECK(m.fm[0].v[396] == 0 && m.fm[0].v[397] == 0 && m.fm[0].v[398] == 0xaa &&
        m.fm[0].v[399] == 2);
  puts("MA2/3/5/7 smoke tests passed");
  return 0;
}
