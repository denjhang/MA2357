/* Optional HPS natural release. Include after ma1_stream and advance_stream.
   No extra score commands are dispatched. At a declared cue the caller
   returns the exact original frames, even if there are voices still held. */
static int tail_active(const ma1_stream *st) {
  for (unsigned j = 0; j < 4; ++j)
    if (st->fm.voices[j].op[1].stage != SILENT)
      return 1;
  return 0;
}

static int finish_tail(ma1_stream *st) {
  if (!st->sink)
    return 1;
  for (unsigned j = 0; j < 4; ++j) {
    /* open-ended scores are advanced to their last gate by the caller */
    if (st->off[j] > st->now)
      return 0;
    release_due(st, j);
    const ma1_voice *v = &st->fm.voices[j];
    const ma1_operator *c = &v->note.carrier;
    /* RR=0 or 1 on a sustained B-model voice can last forever. Do not
       fabricate a fade or leave an arbitrarily cut output in this mode. */
    if (v->op[1].stage == RELEASE && v->op[1].attenuation < 48 &&
        c->egt && !c->sus && c->rr < 2)
      return 0;
  }
  /* RR 2 takes at most 36.617 seconds for a full 48 dB excursion.
     Bound the work independently of the input size and mix in blocks. */
  unsigned remaining = 37u * st->rate;
  while (tail_active(st)) {
    int16_t pcm[512];
    unsigned used = 0;
    while (used < 512 && tail_active(st)) {
      if (!remaining)
        return 0;
      --remaining;
      pcm[used++] = sample_fm(&st->fm, st->rate, st->levels, st->mode);
      ++st->now;
    }
    if (!st->sink(st->ctx, pcm, used))
      return 0;
  }
  return 1;
}
