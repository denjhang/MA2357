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
  if (argc != 2 || (strcmp(argv[1], "5") && strcmp(argv[1], "7")))
    return 2;
  if (_isatty(_fileno(stdin)) || _isatty(_fileno(stdout)) ||
      _setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1)
    return 2;
  if (argv[1][0] == '7') {
    char *args[] = {argv[0], "-", "-", "rom7.bin", NULL};
    return render(4, args, 0);
  }
#ifdef MA2357_PUBLIC
  /* The normal renderer only checks the HV bank when a voice uses it. */
  if (!hv_resources("hv.bin"))
    return 2;
#endif
  if (!load_ws15("ws15.bin") || !load_bank("def.vm5", 0) || !load_bank("user.vm5", 1))
    return 2;
  char *args[] = {argv[0], "--ma5-mix=x86", "-", "-", NULL};
  return render(4, args, 0);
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
        text, sep, _ = src.read_text(encoding="utf8").partition("int main(int argc, char **argv) {")
        if not sep:
            raise ValueError("MA57 entry changed")
        # The WAV header is seekable. The owner process closes the last handle, even on error.
        for old, new in (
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
        src.write_bytes((text + prefix + ENTRY).encode())
        shutil.copyfile(engine.compile_player(d), dest)
    return dest

if __name__ == '__main__':
    build(Path(sys.argv[1]))
