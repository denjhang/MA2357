"""Build MA1 DP + MA2/3 timing fixes + checked Phrase into a single C11 CLI.
Keep all historical builds intact. Build intermediates live in a temporary
directory. Use --public for distribution without the local SSC bank.
"""
import argparse,subprocess,tempfile
from pathlib import Path
if __package__:
    from . import build_ma1power as power, build_ma23timing as timing
    from .build_ma123compat import BANK,digest
else:
    import build_ma1power as power, build_ma23timing as timing
    from build_ma123compat import BANK,digest

N=Path(__file__).resolve().parent
EXE=N/'ma123.exe'
def local_header(d,bank):
    raw=bank.read_bytes()
    tones=raw[0x561fc:0x5687c] if len(raw)==401408 else raw
    if digest(tones)!='d814dcce021f9fb5136e9f57dbab8816a2835fd5cf1ccebc2e68fc88bd000ecb':
        raise ValueError('Expected the verified SSC-MA1 instrument table')
    if (N/'ma1_local_bank.h').exists():
        raise FileExistsError('Stale source-folder instrument header')
    (d/'ma1_local_bank.h').write_text('static const uint8_t ma1_local_bank[] = {'+
                   ','.join(map(str,tones))+'};',encoding='ascii')
def stage(d,bank,utf8=True):
    local=bank is not None
    if local:
        local_header(d,bank)
    music=timing.source(d,pin_library=local)
    ma1=power.stage(d)
    preinclude=['-include',N/'ma_cli_utf8.h'] if utf8 else []
    def gcc(*args):
        subprocess.run(['gcc',*timing.FLAGS,'-municode','-I.',*preinclude,*args],check=True,cwd=d)
    gcc('-Dwmain=music_main','-DSMAF_ARCHIVE_CHECK','-c',music,'-o','hps.o')
    gcc('-Dwmain=phrase_main','-c',N/'phrase_cli.c','-o','phrase.o')
    exe=d/'ma123.exe'
    definitions=['-DMA1_LOCAL_BANK'] if local else []
    gcc(*definitions,N/'ma123.c','hps.o','phrase.o',N/'ma_phrase.c',
        N/'ma_phrase_play.c',N/'ma_phrase_render.c',ma1,N/'libma2357.a',
        '-lm','-Wl,--no-insert-timestamp','-o',exe)
    return exe

def build(out=EXE,bank=BANK,utf8=True):
    with tempfile.TemporaryDirectory(prefix='ma123_586_') as td:
        exe=stage(Path(td),bank,utf8)
        h=timing.digest(exe)
        if not out.exists():
            with out.open('xb') as w:w.write(exe.read_bytes())
        if timing.digest(out)!=h:
            raise FileExistsError('Preserved different file '+str(out))
        return h

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output',type=Path,help='Write a new executable without replacing an existing path')
    source=p.add_mutually_exclusive_group()
    source.add_argument('--bank',type=Path,default=BANK)
    source.add_argument('--public',action='store_true',help='No embedded SSC bank. Use --ssc FILE at runtime.')
    p.add_argument('--legacy586',action='store_true',help='Reproduce the original build with CRT diagnostics')
    args=p.parse_args()
    if args.public:
        if args.legacy586:p.error('Historical build 586 requires a local bank')
        args.bank=None
    if args.output is not None and args.output.exists():
        p.error('Output already exists: '+str(args.output))
    print(build(args.output or EXE,args.bank,utf8=not args.legacy586))
