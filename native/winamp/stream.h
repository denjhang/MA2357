/* The local worker is a single-use process. All data sent to stdout is WAV. */
extern uint64_t winamp_ma1_frames;
unsigned winamp_atr_percent = 50;

static int start_wave(FILE *out, unsigned rate, unsigned channels, uint64_t frames) {
  uint64_t size = frames * channels * 2;
  if (!frames || size > UINT32_MAX - 36u) return 0;
  uint8_t h[44] = {0};
  memcpy(h, "RIFF", 4);
  memcpy(h+8, "WAVEfmt ", 8);
  memcpy(h+36, "data", 4);
  h[16] = 16;
  h[20] = 1;
  h[22] = (uint8_t)channels;
  h[32] = (uint8_t)(2 * channels);
  h[34] = 16;
  const uint32_t values[] = {(uint32_t)size+36,rate,rate*h[32],(uint32_t)size};
  const unsigned offsets[] = {4,24,28,40};
  for (unsigned i=0; i<4; ++i)
    memcpy(h+offsets[i], &values[i], 4);
  return fwrite(h, 1, sizeof h, out) == sizeof h;
}
