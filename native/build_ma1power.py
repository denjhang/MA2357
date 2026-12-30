"""Build the DP-aware C11 ma1.h library and compare the pinned baseline.
Only the MA1 object is needed. Link it ahead of libma2357.a for a mixed build.
Run --check for a temporary test with no installed output.
"""
import argparse,hashlib,shutil,subprocess,tempfile
from pathlib import Path

HERE=Path(__file__).resolve().parent
BASE='6e88679a53bd4b15cdd286dd3a598264c42c4c1e7b2f619bcb44d025925d6bf2'
FIX='779bce84a8724763fd88adf018247d3cb56f20ab0c7ec7b3f2f808499470acaf'
HEADER='b8d9a6c8fa586001e3a5f868fec82ab8a6fd2fd1407cc476386093e657545c44'
FLAGS='-std=c11 -O3 -Wall -Wextra -Werror -pedantic'.split()

def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def stage(d):
    for f,h in [('ma1.c',BASE),('ma1.h',HEADER)]:
        shutil.copyfile(HERE/f,d/f)
        if digest(d/f)!=h:raise ValueError('Unexpected source '+f)
    src=d/'ma1.c'
    def run(*cmd):subprocess.run(cmd,check=True,cwd=d)
    def gcc(*args):run('gcc',*FLAGS,'-I.',*args)
    test=HERE/'test_ma1_power572.c'
    gcc('ma1.c',test,'-lm','-o','baseline.exe')
    run(d/'baseline.exe','--baseline')
    run('git','-c','core.autocrlf=false','apply',HERE/'ma1_power572.patch')
    if digest(src)!=FIX:raise ValueError('Unexpected patched source')
    gcc('-c','ma1.c','-o','ma1.o')
    library=d/'libma1power.a'
    run('ar','rcsD',library,'ma1.o')
    gcc(test,library,'-lm','-o','probe.exe')
    run(d/'probe.exe')
    gcc(HERE/'test.c',library,HERE/'libma2357.a','-lm','-o','test.exe')
    run(d/'test.exe')
    return library

def build(dest=None):
    with tempfile.TemporaryDirectory(prefix='ma1power572_') as temp:
        lib=stage(Path(temp))
        if dest is not None:
            if not dest.exists():
                with dest.open('xb') as out:out.write(lib.read_bytes())
            if dest.read_bytes()!=lib.read_bytes():raise FileExistsError('Preserved different '+str(dest))
        return digest(lib)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    g=p.add_mutually_exclusive_group()
    g.add_argument('--check',action='store_true')
    g.add_argument('--output',type=Path,default=HERE/'libma1power.a')
    a=p.parse_args()
    print(build(None if a.check else a.output))
