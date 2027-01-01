/* Playback only. Preserve wide samples until both channels share a safe gain.
   One 256-frame block of lookahead. Each gain ramp is bounded by both adjacent
   block peaks, so a transient at either edge cannot escape or move the stereo image. */
enum { MIX_BLOCK = 256, CEILING = 24576, UNITY = 0x50c3 << 8 };
typedef struct {
  int32_t lr[MIX_BLOCK][2];
  unsigned used;
  uint32_t peak;
} MixBlock;
typedef struct {
  MixBlock blocks[2];
  int filling;
  uint32_t gain;
} Mixer;

static uint32_t safe_gain(const MixBlock *b) {
  if (!b->peak) return UNITY;
  uint64_t g = ((uint64_t)CEILING << 23) / b->peak;
  return g > UNITY ? UNITY : (uint32_t)g;
}

static int emit_block(Mixer *mix, wave_sink sink, void *ctx) {
  MixBlock *b = &mix->blocks[!mix->filling];
  if (!b->used) return 1;
  uint32_t limit_now = safe_gain(b), limit_next = safe_gain(&mix->blocks[mix->filling]);
  uint32_t start = mix->gain < limit_now ? mix->gain : limit_now;
  /* Recover over ~300ms, with a linear ramp within each block. */
  uint32_t end = start + ((UNITY - start + 47) / 48);
  if (end > limit_now) end = limit_now;
  if (end > limit_next) end = limit_next;
  int16_t out[MIX_BLOCK * 2];
  for (unsigned i = 0; i < b->used; ++i) {
    int32_t g = (int32_t)start + ((int32_t)end - (int32_t)start) * (int32_t)i / (int32_t)b->used;
    for (unsigned c = 0; c < 2; ++c) {
      int64_t value = (int64_t)b->lr[i][c] * g;
      out[2*i+c] = (int16_t)(value >> 23);
    }
  }
  mix->gain = end;
  size_t bytes = b->used * 4;
  b->used = b->peak = 0;
  return sink(ctx, (const uint8_t *)out, bytes);
}

static int mix_write(Mixer *mix, wave_sink sink, void *ctx, int32_t l, int32_t r) {
  MixBlock *b = &mix->blocks[mix->filling];
  b->lr[b->used][0] = l;
  b->lr[b->used][1] = r;
  for (unsigned c = 0; c < 2; ++c) {
    int32_t s = b->lr[b->used][c];
    uint32_t mag = s < 0 ? 0u - (uint32_t)s : (uint32_t)s;
    if (mag > b->peak) b->peak = mag;
  }
  if (++b->used < MIX_BLOCK) return 1;
  if (!emit_block(mix, sink, ctx)) return 0;
  mix->filling ^= 1;
  return 1;
}

static int mix_finish(Mixer *mix, wave_sink sink, void *ctx) {
  if (!emit_block(mix, sink, ctx)) return 0;
  mix->filling ^= 1;
  return emit_block(mix, sink, ctx);
}
