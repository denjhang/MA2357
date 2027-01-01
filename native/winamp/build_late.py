"""Build the g1021 MA5/7 worker. Public builds never copy local resources."""
import hashlib
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from native import build_ma5library as engine

# Individual verified resources are kept out of the DLL, the project and release artifacts.
ASSETS = {
    'def.vm5': ('references/smaf_20260516/libsmaf/reference_voices/DefMA5_32.vm5',
                'bda41bfb1cd29984919c282087f63ee377c97b7f7cb3c497aa88b801f6bca7f9'),
    'user.vm5': ('references/smaf_20260516/libsmaf/reference_voices/DefMA5_32U.vm5',
                 'cb070aeb6429192e084683bf0c23a7522da8c146cd653bbc7f4625b0c404c1ec'),
    'ws15.bin': ('tmp/initial_ws15.bin', '46787077acbd404e6079358fa016a60d92dbcfbe1922979e2809287d15c85cad'),
    'hv.bin': ('tmp/private100.bin', 'c0cf55bf585682c932e2ddf790418f10bdfcddb17de2a99141daa8f148d663dc'),
    'rom7.bin': ('archive_test/rom7.bin', '9de9d99125ad7d37234301bdb953b886475ce4586cf45f2c97be2a347aac6904')
}

ENTRY = r"""
#include <fcntl.h>
#include <io.h>
int main(int argc, char **argv) {
  if (argc >= 4 && !strcmp(argv[argc-2], "--ram")) {
    if (!ram_open(strtoul(argv[argc-1],NULL,10))) return 2;
    argc -= 2;
  }
  if (argc >= 3 && !strcmp(argv[1], "5") && !strcmp(argv[2], "--wide")) {
    hq_init();
    for (int i = 2; i < argc; ++i) argv[i] = argv[i+1];
    --argc;
  }
  if (argc < 2 || (argc > 4 && argc != 6) || (strcmp(argv[1], "5") && strcmp(argv[1], "7")))
    return 2;
  if (_isatty(_fileno(stdin)) || (!ram && _isatty(_fileno(stdout))) ||
      _setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1)
    return 2;
  if (argc == 6) {
    kb.model = argv[1][0] - '0';
    kb.remix = 1;
    for (int i = 0; i < 4; ++i) kb.mask[i] = strtoul(argv[2+i], NULL, 10);
  } else {
    kb_open(argv[1][0] - '0', argc >= 3 ? strtoul(argv[2], NULL, 10) : 0,
            argc == 4 ? strtoul(argv[3], NULL, 10) : 0);
  }
  if (argv[1][0] == '7') {
    char *args[] = {argv[0], "-", "-", "rom7.bin", NULL};
    int rc = render(4, args, 0);
    kb_flush();
    return rc;
  }
#ifdef MA2357_PUBLIC
  /* The normal renderer only checks the HV bank when a voice uses it. */
  if (!hv_resources("hv.bin"))
    return 2;
#endif
  if (!load_ws15("ws15.bin") || !load_bank("def.vm5", 0) || !load_bank("user.vm5", 1))
    return 2;
  char *args[] = {argv[0], "--ma5-mix=x86", "-", "-", NULL};
  int rc = render(4, args, 0);
  kb_flush();
  return rc;
}
"""

def build(dest, *, public=False):
    dest = Path(dest).resolve()
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not public:
        for filename, (rel, digest) in ASSETS.items():
            data = (ROOT / rel).read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(filename)
            (dest.parent / filename).write_bytes(data)
    with tempfile.TemporaryDirectory(prefix="ma57_winamp_") as work:
        d = Path(work)
        src = engine.stage(d, 1021)
        for header in ('voices.h', 'capture.h', 'enhance.h', 'transport.h'):
            shutil.copyfile(Path(__file__).with_name(header), d / header)
        text, sep, _ = src.read_text(encoding="utf8").partition("int main(int argc, char **argv) {")
        if not sep:
            raise ValueError("MA57 entry changed")
        # A final duration correction overwrites just the stream header.
        for old, new in (
            ('    fputc((x >> (8 * i)) & 255, fp);',
             '    ram_write((const uint8_t *)&x+i, 1, 1, fp);'),
            ('    if (fseek(p.out, 0, SEEK_SET))',
             '    if (ram ? (ram_pos[RAM_AUDIO]=0, 0) : fseek(p.out, 0, SEEK_SET))'),

            ('#include "ma_score.h"', '#include "ma_score.h"\n#include "enhance.h"'),
            ('          if (idx + 1 < s->frames || s->channels == 1 || s->duration) {',
             '''          if (hq.enabled && s->step < 65536) {
            x = hq_stream(s->pcm, s->frames, s->channels, lane, (unsigned)idx,
                          (unsigned)(frame * s->step) & 65535);
          } else if (idx + 1 < s->frames || s->channels == 1 || s->duration) {'''),
            ('          x = (x * 32767) >> 15;', '          x = (int)(((int64_t)x * 32767) >> 15);'),
            ('    for (unsigned j = 2 * begin; j < 2 * end; j++) {',
             '''    int32_t wide[128];
    for (unsigned j = 2 * begin; j < 2 * end; j++) {'''),
            ('      pcm[j] = p->model == 5 ? ma5_mix_output(x, aux, 0xf8, 1)',
             '''      /* 0xf8 is unity, with aux bypass. Take both buses before saturation. */
      if (hq.enabled) {
        wide[j] = (int32_t)mixed;
        if (j & 1) hq_measure(wide[j-1], wide[j]);
        continue;
      }
      pcm[j] = p->model == 5 ? ma5_mix_output(x, aux, 0xf8, 1)'''),
            ('    if (p->out && end > begin &&\n        fwrite(pcm',
             '''    if (hq.enabled && end > begin &&
        fwrite(wide + 2 * begin, 8, end - begin, p->out) != end - begin) return 1;
    if (!hq.enabled && p->out && end > begin &&
        fwrite(pcm'''),
            ('static void header(FILE *fp, unsigned frames) {',
             '''static void header(FILE *fp, unsigned frames) {
  if (hq.enabled) {
    const uint32_t info[] = {frames, hq.gain, (uint32_t)ceil(hq.peak)};
    fwrite("MA5W",1,4,fp);
    fwrite(info,sizeof info,1,fp);
    return;
  }'''),
            ('  if (p.out && !rc && (p.stream_tail || p.limit != event_frame(&p, limit))) {',
             '''  if (hq.enabled && !rc) hq_finish();
  if (p.out && !rc && (hq.enabled || p.stream_tail || p.limit != event_frame(&p, limit))) {'''),
            ('(!p.peak && !silent_score)', '(!p.peak && !silent_score && !kb.remix)'),
            ('  p.first = first * 48;', '''  p.first = first * 48;
  if (hq.enabled) hq_estimate(hps || atr || kb.remix ? NULL : data,(size_t)size,p.master);
  kb.layout.mode = p.model == 7 ? KB_PREVIEW : atr ? KB_ATR :
                   hps ? KB_HPS : p.mobile_gain ? KB_MOBILE : KB_PRO;
  kb.layout.atr = atr || (hps && !multi && hps_data.atr);'''),
            ('  if (!t && p->model == 5 &&', '''  int kb_user = t != NULL;
  if (!t && p->model == 5 &&'''),
            ('  p->note_master[j] = p->master;\n  p->slots[j] =', '''
  kb_bind(j, ch, note, c->bank, c->program, 0, KB_NONE,
          (drum ? KB_DRUM : 0) | (kb_user ? KB_USER : 0));
  p->note_master[j] = p->master;
  p->slots[j] ='''),
            ('    int32_t l[64] = {0}, r[64] = {0};', '''
    int32_t l[64] = {0}, r[64] = {0};
    /* Ignore preroll, discarded samples and muted synth tails. */
    unsigned kb_begin = p->frame < p->first && p->first - p->frame < n
                            ? (unsigned)(p->first - p->frame) : p->frame < p->first ? n : 0;
    unsigned kb_end = p->frame >= p->limit ? 0 :
        p->limit - p->frame < n ? (unsigned)(p->limit - p->frame) : n;
    memset(kb.bus, 0, sizeof kb.bus);
    kb.layout.fm = p->model == 7 ? FM : ma5_slot_count(p->extra_pages, 0);
    kb.layout.wt = p->model == 7 ? WT : p->mobile_gain && !p->numbered_hps ?
                   (p->mobile_wt ? p->mobile_wt : 8) : ma5_slot_count(p->extra_pages, 1);
    kb.layout.streams = p->model == 7 ? 4 : p->stream_lanes;
    kb.layout.hv = p->hv_mix;
    kb.layout.al = p->reference_mode && (p->filter_ch < 16 || p->filters);'''),
            ('#if defined(MA5_TRACE_BUSES) && defined(MA5_TRACE_POLYPHONY)\n      for (unsigned i = 0; i < n; i++) {', '''
      if (kb.remix) {
        kb.layout.voice[j].ch = s->channel;
        kb_delta(j, l, r, kb_begin, kb_end);
      } else if (kb.fd >= 0 && kb_begin < kb_end) {
        KeyVoice *kv = &kb.layout.voice[j];
        kv->ch = s->channel;
        kv->note = p->numbered_hps && j < 16 && p->hps_direct[j] ? KB_NONE : s->note;
        kv->velocity = p->numbered_hps ? 0 : s->velocity;
        kv->flags = (kv->flags & ~KB_AL) | (p->filtered[j] ? KB_AL : 0);
        if (j < FM) {
          kb_fm(j,p->fm[j].control.v,p->fm[j].extended ? p->fm[j].patch7 : NULL);
        }
        kb_delta(j, l, r, kb_begin, kb_end);
      }
#if defined(MA5_TRACE_BUSES) && defined(MA5_TRACE_POLYPHONY)
      for (unsigned i = 0; i < n; i++) {'''),
            ('    mix_streams(p, l, r, n);', ''),
            ('      if (p->hv_mix && !tail)\n        aux =',
             '      if (p->hv_mix && !tail && !kb_muted(100))\n        aux ='),
            ('#ifdef MA5_TRACE_BUSES\n    if (p->bus_out) {\n      for (unsigned i = begin;', '''
    if (tail) memset(kb.bus, 0, sizeof kb.bus);
    mix_streams(p, l, r, n, begin, end);
    if (p->hv_mix && !tail) {
      kb_bind(100, p->hv_channel, KB_NONE, KB_NONE, KB_NONE, 0, KB_NONE, 0);
      for (unsigned k = begin; kb.fd >= 0 && k < end; ++k)
        kb_peak(100, k-begin, p->aux[0][p->frame%48+k], p->aux[1][p->frame%48+k]);
    }
    if (end > begin) kb_step(end - begin);
#ifdef MA5_TRACE_BUSES
    if (p->bus_out) {
      for (unsigned i = begin;'''),
            ('static void mix_streams(player *p, int32_t *l, int32_t *r, unsigned n) {',
             'static void mix_streams(player *p, int32_t *l, int32_t *r, unsigned n, unsigned begin, unsigned end) {'),
            ('        (side ? r : l)[k] += p->stream_scale * ((x * g) >> 15);\n      }\n    }',
             '''        (side ? r : l)[k] += p->stream_scale * (int)(((int64_t)x * g) >> 15);
      }
    }
    kb_bind(96+j, v->ch, KB_NONE, KB_NONE, (unsigned)(s-p->clips), 0, KB_NONE, 0);
    kb_delta(96+j, l, r, begin, end);'''),
            ('FILE *in = fopen(argv[1], "rb");', 'FILE *in = stdin;'),
            ('p.out = ma_open_output(argv[2], 1);', 'p.out = stdout;'),
            ('getenv("MA5_HV_BANKS")', '"hv.bin"'),
            ('getenv("MA5_HV_COMMANDS")', 'NULL'),
            ('getenv("MA5_BUS_TRACE")', 'NULL'),
            ('printf("preview MA%d', 'fprintf(stderr, "preview MA%d'),
            ('p.model = info.format == 3 ? 7 : 5;',
             'if ((measured && info.format == 3) || (!measured && info.format != 3 && info.format != 2)) { free(data); return 2; }\n  p.model = measured ? 5 : 7;')
        ):
            if text.count(old) != 1:
                raise ValueError(old)
            text = text.replace(old, new)
        if text.count('remove(argv[2]);') != 2:
            raise ValueError('MA57 output cleanup changed')
        text = text.replace('remove(argv[2]);', '(void)0;')
        prefix = '\n#define MA2357_PUBLIC\n' if public else ''
        text = text.replace('fwrite(', 'ram_write(')
        src.write_bytes(('#define RAM_WRITER\n#include "transport.h"\n#define KB_IMPLEMENTATION\n'
                         '#include "capture.h"\n' + text + prefix + ENTRY).encode())
        shutil.copyfile(engine.compile_player(d), dest)
    return dest

if __name__ == '__main__':
    build(Path(sys.argv[1]))
