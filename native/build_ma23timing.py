"""Isolated MA2/3 Music renderer with the HPS slot and Mobile gate fixes."""
import argparse,hashlib,shutil,subprocess,tempfile
from pathlib import Path
HERE=Path(__file__).resolve().parent
BASE='2f40ab98e6ca448bca7bf85aafdca050e4360419bf968b62dc1db2ac7df94eda'
GATE='8c8468ccb1e7dcaba096cdfe057fe0b8d22bbe004ae18fb2e4e289e2b03d7df0'
BOTH='73e6dfebfe441a6b8f103b09922b4efbba096802c4b56a3e2536d7a9737243b5'
LIB='b4472c07c4ae11549532442af28fa354c001a9a111f9e361caa5a6fc854f899f'
FLAGS=['-std=c11','-O3','-Wall','-Wextra','-Werror','-pedantic','-I',HERE]
EXE=HERE/'ma23timing.exe'

def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def verify(p,h):
    if digest(p)!=h:raise ValueError('Unexpected source or library '+str(p))
def source(d,*,pin_library=True):
    src=d/'hps.c'
    shutil.copyfile(HERE/'hps.c',src)
    verify(src,BASE)
    # Historical comparisons pin the MinGW archive. Public builds link the
    # freshly tested local archive, which varies with compiler versions.
    if pin_library:verify(HERE/'libma2357.a',LIB)
    for patch,level,expected in [('hps_g577.patch',1,GATE),('hps_g575.patch',2,BOTH)]:
        subprocess.run(['git','-c','core.autocrlf=false','apply',f'-p{level}',HERE/patch],cwd=d,check=True)
        verify(src,expected)
    return src
def build(out=EXE):
    with tempfile.TemporaryDirectory(prefix='ma23timing_') as td:
        d=Path(td)
        exe=d/'ma23timing.exe'
        subprocess.run(['gcc',*FLAGS,'-municode',source(d),HERE/'libma2357.a','-lm',
                        '-Wl,--no-insert-timestamp','-o',exe],check=True)
        if not out.exists():
            with out.open('xb') as w:w.write(exe.read_bytes())
        verify(out,digest(exe))
        return digest(out)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output',type=Path,default=EXE)
    print(build(p.parse_args().output))
