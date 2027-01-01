"""Build the x64 streaming worker from a verified g927 baseline.

Only the local build embeds an SSC table. Apply playback changes in a
temporary directory so that the pinned verification engines stay intact.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile

NATIVE = Path(__file__).resolve().parents[1]
if str(NATIVE.parent) not in sys.path:
    sys.path.insert(0, str(NATIVE.parent))
from native import build_ma123 as player


# Same stages as verify_ma23_merge764, verify_ma23_range911, verify_ma23_pool927.
# Pin the input patch and the resulting source independently at each step.
STAGES = (
    ("ma23_gate729.patch",
     "e7df51f6a62b93068ccfda84526bcae8cc070fda78d62e93026a5af5fc4eae57",
     "b3ce103fe4c9f6d5a45aaeda6fe193aadc6bdb54d3ef915a6c22d38c99fb78c5"),
    ("ma23_range911.patch",
     "406c9b79e47453b92ccf3231a832f52bea0e8343f0a871b9338ca14527c3f3d2",
     "21b692b0d11d9d2d0d5237503a343fb8246e1751a2013dfe559d3c29a4417a14"),
    ("ma23_pool927.patch",
     "b3e8be245a72ede947b417c27bfdd3454dcc869384f34288e5c3fb9d859aca23",
     "405eae0191edaba01d7f663f2dc652f0e8b0f1b6289625055b8cefd5a5cd826c"),
)


def change(src, old, new):
    if src.count(old) != 1:
        raise ValueError(f'Unexpected renderer source at {old[:60]}')
    return src.replace(old, new)


def music(path):
    s = path.read_text(encoding='utf8')
    s = change(s, 'static void audio_gain(player *p, int j) {',
               'extern unsigned winamp_atr_percent;\nstatic void audio_gain(player *p, int j) {')
    line = '  p->engine.pcm[j].right = p->engine.pcm[j].left;'
    s = change(s, line, '''  if (p->atr_rate && p->tracks && !p->mobile)
    p->engine.pcm[j].left = (int32_t)(((int64_t)p->engine.pcm[j].left * winamp_atr_percent + 50) / 100);
''' + line)
    marker = 'static int render(player *p, wave_sink sink, void *ctx) {'
    s = change(s, marker, '#include "mix.h"\n' + marker + '\n  Mixer playback = {.gain = UNITY};')
    s = change(s, '      u8 pcm[512 * 4];', '')
    s = change(s, '          le(pcm + 4 * i + 2 * j, (uint16_t)ma2_output(a[j], 0x50c3), 2);', '')
    s = change(s, '''        }
      }
      if (!sink(ctx, pcm, n * 4))
        return 0;''', '''        }
        if (!mix_write(&playback, sink, ctx, l[i], r[i]))
          return 0;
      }''')
    s = change(s, '  /* MA2 233d0', '  if (!mix_finish(&playback, sink, ctx)) return 0;\n  /* MA2 233d0')
    s = change(s, marker, marker + '''
  kb.layout.mode = p->mobile ? KB_MOBILE : p->tracks ? KB_HPS : KB_ATR;
  kb.layout.fm = p->tracks ? p->fm_count : 0;
  kb.layout.wt = p->wt_count;
  kb.layout.atr = p->atr_rate != 0;
  kb.layout.streams = p->atr_rate ? 1 : p->stream_count;''')
    # Latch the selector at key-on. Legato can retune without changing the patch.
    s = '#include "capture.h"\n' + s
    s = change(s, '  const u8 *v = mobile_resolve(page,', '''  unsigned before_custom = p->custom;
  const u8 *v = mobile_resolve(page,''')
    s = change(s, '  p->slots[j] = (slot){1, ch, (int)note, until};', '''
  unsigned id_kb = kind ? 32 + j - p->fm_count : j;
  if (connected) kb.layout.voice[id_kb].note = note;
  else kb_bind(id_kb, ch, note, s->bank, s->pc, 0, KB_NONE,
               (drum ? KB_DRUM : 0) | (before_custom != p->custom ? KB_USER : 0));
  kb.layout.voice[id_kb].velocity = val >> 8;
  p->slots[j] = (slot){1, ch, (int)note, until};''')
    s = change(s, '      v->note = note;', '''      v->note = note;
      kb.layout.voice[j].note = e->cmd == EXTEND ? KB_NONE : note;''')
    s = change(s, '    trig(p, j, freq, e->cmd == EXTEND);', '''
    kb_bind(j, j, e->cmd == EXTEND ? KB_NONE : note, s->bank, s->pc, 0, KB_NONE,
            j == 9 && !(p->hps_programs & (1u << 9)) ? KB_DRUM :
            p->hps_patch[j] ? KB_USER : KB_DEFAULT);
    trig(p, j, freq, e->cmd == EXTEND);''')
    s = change(s, '  p->stream_slot[j] = note;', '''  p->stream_slot[j] = note;
  kb_bind(40+j, ch, KB_NONE, KB_NONE, i, 0, KB_NONE, 0);''')
    s = change(s, '      audio_gain(p, j);\n      p->triggers++;', '''
      kb_bind(40+j, KB_NONE, KB_NONE, KB_NONE, id, 0, KB_NONE, 0);
      audio_gain(p, j);
      p->triggers++;''')
    path.write_text(s, encoding='utf8', newline='\n')


def instrument_mix(core):
    core = '#include "capture.h"\n' + core
    core = change(core, '      ma2_fm_add(c, w, l, r, len);', '''
      ma2_fm_add(c, w, l, r, len);
      if ((unsigned)i >= kb.phrase_base) {
        unsigned slot_id = i - kb.phrase_base;
        kb_fm(slot_id, s, NULL);
        kb_delta(slot_id, l, r, 0, len);
      }''')
    core = change(core, '      if (m->wt[i].v[0])\n        ma2_wt_add(m->wt + i, m->samples[i], l, r, len);', '''
      if (m->wt[i].v[0]) {
        ma2_wt_add(m->wt + i, m->samples[i], l, r, len);
        kb_delta(32+i, l, r, 0, len);
      }''')
    return change(core, '''    for (int i = 0; i < 2; i++)
      pcm_add(m->pcm + i, l, r, len);''', '''    for (int i = 0; i < 2; i++) {
      if (!m->pcm[i].data || m->pcm[i].stopped) continue;
      pcm_add(m->pcm + i, l, r, len);
      kb_delta(40+i, l, r, 0, len);
    }
    kb_step(len);
    memset(kb.bus, 0, sizeof kb.bus);''')


def phrase_source():
    s = (NATIVE / 'ma_phrase_render.c').read_text(encoding='utf8')
    s = change(s, '    if (s->active) {', '''    if (s->active) {
      kb.layout.voice[15-index-kb.phrase_base].note = op == 1 ? value : KB_NONE;''')
    s = change(s, '    ma2_key(fm, 1);', '''    ma2_key(fm, 1);
    kb_bind(15-index-kb.phrase_base, index & 3, op == 1 ? value : KB_NONE, s->bank, s->program,
            0, KB_NONE, s->bank ? KB_USER : 0);''')
    s = change(s, '  ma2_init(&p.engine);', '''  ma2_init(&p.engine);
  kb.layout.mode = KB_PHRASE;
  kb.layout.fm = 4;
  kb.phrase_base = 12 - 4 * phrase->slot;''')
    return '#include "capture.h"\n' + s


def worker(directory, public):
    # Maintain a separate output path. Never alter a reference build or its receipts.
    player.power.stage(directory)
    path = directory / 'ma1.c'
    s = path.read_text(encoding='utf8')
    marker = 'static int advance_stream(ma1_stream *st, unsigned ms) {'
    s = change(s, marker, 'uint64_t winamp_ma1_frames;\n' + marker)
    s = change(s, '  if (!st->sink)\n    return 1;\n  while (st->now < end)',
               '''  if (!st->sink) {
    if (end > winamp_ma1_frames) winamp_ma1_frames = end;
    return 1;
  }
  while (st->now < end)''')
    s = change(s, '  ma1_stream st = {', '  if (!sink) winamp_ma1_frames = 0;\n  ma1_stream st = {')
    s = '#include "capture.h"\n' + s
    s = change(s, '      if (st.off[j]) {\n        ma1_voice *voice', '''
      if (sink) {
        kb.layout.fm = 4;
        if (st.off[j]) kb.layout.voice[j].note = pitch;
        else {
          kb_bind(j, j, pitch, bank[j], pc[j], 2, KB_NONE, KB_MONO);
          KeyPatch patch = {.count = 2};
          memcpy(patch.words,words,sizeof words);
          kb_patch(j,&patch);
        }
      }
      if (st.off[j]) {
        ma1_voice *voice''')
    s = change(s, '    sum += c * (levels ? levels[j] : 1);', '''
    double contribution = c * (levels ? levels[j] : 1);
    if (!kb_muted(j)) sum += contribution;
    if (kb.fd >= 0) kb_peak(j, 0, (int)(contribution * 8191), 0);''')
    s = change(s, '      pcm[i] = sample_fm(&st->fm, st->rate, st->levels, st->mode);',
               '      pcm[i] = sample_fm(&st->fm, st->rate, st->levels, st->mode);\n      kb_step(1);')
    path.write_text(s, encoding='utf8', newline='\n')
    main = (NATIVE / 'ma123.c').read_text(encoding='utf8')
    main = change(main, 'typedef int (*wav_sink586)', '#include "stream.h"\n\ntypedef int (*wav_sink586)')
    main = change(main, '    s->header = 1;', '    if (s->pipe && fwrite(data,1,n,s->pipe) != n) return 0;\n    s->header = 1;')
    main = change(main, '  if (!ma1_mmf_model(b, n, 48000, samples,',
                  '  if (s->pipe && !start_wave(s->pipe,48000,1,winamp_ma1_frames)) return -1;\n  if (!ma1_mmf_model(b, n, 48000, samples,')
    main = change(main, '      !ma_phrase_render(&p, m, samples,',
                  '      (s->pipe && !start_wave(s->pipe,m == 3 ? 48000 : 44100,2,limit)) ||\n      !ma_phrase_render(&p, m, samples,')
    # Only the new worker protocol can request the WAV stream.
    main = main[:main.index('int MA_ENTRY(int argc, ma_path_char **argv) {')] + """
#define KB_IMPLEMENTATION
#include "capture.h"
int MA_ENTRY(int argc, ma_path_char **argv) {
  if (argc >= 6 && !ma_option_cmp(argv[argc-2], "--ram")) {
    if (!ram_open(wcstoul(argv[argc-1],NULL,10))) return 2;
    argc -= 2;
  }
  if (argc < 4 || (argc > 6 && argc != 8) || ma_option_cmp(argv[1], "--live")) return 2;
  unsigned model = (unsigned)_wtoi(argv[2]);
  winamp_atr_percent = (unsigned)_wtoi(argv[3]);
  if (model < 1 || model > 3 || winamp_atr_percent > 100) return 2;
#ifndef MA1_LOCAL_BANK
  uint8_t table[MA1_SSC_SIZE];
  if (model == 1 && !_waccess(L"ssc.bin", 0)) {
    if (!read_ssc(L"ssc.bin", table)) return 2;
    ma1_local_bank = table;
  }
#endif
  if (argc == 8) {
    kb.model = model;
    kb.remix = 1;
    for (int i = 0; i < 4; ++i) kb.mask[i] = wcstoul(argv[4+i], NULL, 10);
  } else {
    kb_open(model, argc >= 5 ? wcstoul(argv[4], NULL, 10) : 0,
            argc == 6 ? wcstoul(argv[5], NULL, 10) : 0);
  }
  int rc = verify_file(L"-", model, 0, 1);
  kb_flush();
  return kb.remix && rc == 4 ? 0 : rc; /* intentionally silent */
}
"""
    main = change(main, '_isatty(_fileno(stdout))', '(!ram && _isatty(_fileno(stdout)))')
    (directory / 'early.c').write_text(main.replace('fwrite(', 'ram_write('), encoding='utf8', newline='\n')
    # A multi-carrier sum can exceed the signed Q15 multiply range before
    # master attenuation. Only widen the final per-voice accumulation.
    core = (NATIVE / 'ma2.c').read_text(encoding='utf8')
    core = change(core, '(u32)q15(sample, gain)', '(u32)(((int64_t)sample * gain) >> 15)')
    (directory / 'ma2.c').write_text(instrument_mix(core), encoding='utf8', newline='\n')
    (directory / 'phrase_render.c').write_text(phrase_source(), encoding='utf8', newline='\n')
    if not public:
        player.local_header(directory, player.BANK)
    def gcc(*args):
        subprocess.run(['gcc', *player.timing.FLAGS, '-municode', '-I.', '-I', Path(__file__).parent.resolve(),
                        '-include', NATIVE / 'ma_cli_utf8.h', *args], cwd=directory, check=True)
    gcc('-Dwmain=music_main', '-DSMAF_ARCHIVE_CHECK', '-c', 'hps.c', '-o', 'music.o')
    gcc('-Dwmain=phrase_main', '-c', NATIVE / 'phrase_cli.c', '-o', 'phrase.o')
    gcc(*([] if public else ['-DMA1_LOCAL_BANK']), 'early.c', 'music.o', 'phrase.o',
        NATIVE / 'ma_phrase.c', NATIVE / 'ma_phrase_play.c', 'phrase_render.c',
        'ma1.c', 'ma2.c', NATIVE / 'libma2357.a', '-lm', '-Wl,--no-insert-timestamp', '-o', 'ma123.exe')
    return (directory / 'ma123.exe').read_bytes()


def build(dest: Path, public=False) -> Path:
    """Accept either an output directory or a path ending in .exe."""
    dest = Path(dest).resolve()
    if dest.suffix.lower() != ".exe":
        dest /= "ma123.exe"
    timing = player.timing
    with tempfile.TemporaryDirectory(prefix="ma2357_early_") as work:
        root = Path(work)
        src = timing.source(root, pin_library=not public)
        for name, patch_sha, source_sha in STAGES:
            item = NATIVE / name
            timing.verify(item, patch_sha)
            subprocess.run(["git", "-c", "core.autocrlf=false", "apply", "-p2", item],
                           cwd=root, check=True, timeout=30)
            timing.verify(src, source_sha)
        music(src)
        data = worker(root, public)
        pe = int.from_bytes(data[60:64], "little")
        if data[pe:pe+6] != b"PE\0\0\x64\x86":
            raise ValueError("Expected a Windows x64 MA123 helper")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    timing.verify(dest, hashlib.sha256(data).hexdigest())
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dest", type=Path)
    output = build(parser.parse_args().dest)
    print(output, player.timing.digest(output))
