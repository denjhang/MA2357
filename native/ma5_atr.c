/* Standalone SMAF ATR tracks. Share the bounded HPS directory and event
   readers. Only the MA5 renderer consumes the emitted original ADPCM data. */
#include "ma_cli_path.h"
#undef MA_ENTRY
#define MA_ENTRY ma5_legacy_hps_main
#include "hps.c"
#include "ma_score.h"

static int emit_atr(span body, player *seq, ma_score_info *info,
                    ma_emit emit, void *ctx) {
  audio_parts parts = {0};
  u32 marker, stop;
  if (audio_parts_read(body, &parts) || parts.skipped ||
      !atr_cue_bounds(atr_cue_read(parts.cue), (u32)parts.score.n, &marker, &stop))
    return -19;
  seq->start = UINT32_MAX;
  if (!sequence(seq, parts.score, parts.tick, parts.tick, ATR_AUDIO, marker, stop) ||
      seq->start == UINT32_MAX || !seq->count || seq->skipped)
    return -19;
  u32 last = seq->events[seq->count - 1].frame;
  if (last <= seq->start || last > 3600000)
    return -19;
  ma_score_info parsed = {0};
  parsed.ms = last - seq->start;
  parsed.events = (u32)seq->count;
  parsed.channels = 1;
  for (unsigned id = 1; id < 63; ++id) {
    span wav = parts.wave[id];
    if (!wav.p)
      continue;
    if (id > 32 || !wav.n || wav.n > 0x7ffff)
      return -19;
    ma_event clip = {.data = wav.p, .length = (u32)wav.n, .setup = 1,
                     .status = 0xf0, .a = (u8)id, .gate = parts.rate};
    if (emit && emit(ctx, &clip))
      return -19;
    parsed.stream++;
  }
  for (size_t i = 0; i < seq->count; ++i) {
    const event *src = &seq->events[i];
    if (src->cmd == NOP)
      continue;
    if (src->ch != 16)
      return -19;
    ma_event e = {.channel = 9, .ms = src->frame > seq->start ? src->frame - seq->start : 0};
    if (src->cmd == NOTE) {
      unsigned id = src->value;
      if (src->frame < seq->start)
        continue;
      if (!id || id > 32 || !parts.wave[id].p)
        return -19;
      e.status = 0x90;
      e.a = (u8)(id <= 13 ? id - 1 : id + 78);
      e.b = 127;
      e.gate = src->gate;
      parsed.notes++;
    } else if (src->cmd == 55 || src->cmd == 58 || src->cmd == 59) {
      if ((unsigned)src->value > 127)
        return -19;
      e.status = 0xb0;
      e.a = src->cmd == 55 ? 7 : src->cmd == 58 ? 10 : 11;
      e.b = (u8)src->value;
      parsed.controllers[e.a]++;
    } else {
      return -19;
    }
    if (emit && emit(ctx, &e))
      return -19;
  }
  if (!parsed.notes)
    return -19;
  *info = parsed;
  return 0;
}

/* Entry is restricted to files already validated by ma_score_file whose
   outer directory contains no MTR. Never mix in a second timed track. */
int ma5_atr_score(const uint8_t *raw, size_t bytes, ma_score_info *info,
                  ma_emit emit, void *ctx) {
  if (!raw || bytes < 10 || memcmp(raw, "MMMD", 4) ||
      be(raw + 4) < 2 || be(raw + 4) > bytes - 8)
    return -19;
  span file = {raw + 8, be(raw + 4) - 2}, track_body = {0};
  while (file.n) {
    span part;
    const u8 *tag;
    if (!chunk(&file, &tag, &part) || !memcmp(tag, "MTR", 3))
      return -19;
    if (!memcmp(tag, "ATR", 3)) {
      if (tag[3] || track_body.p)
        return -19;
      track_body = part;
    }
  }
  if (!track_body.p)
    return -19;
  player *seq = calloc(1, sizeof *seq);
  if (!seq)
    return -19;
  int result = emit_atr(track_body, seq, info, emit, ctx);
  dispose(seq);
  return result;
}
