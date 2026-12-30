"""Build the optional single-MTR01 player. Use --public for external SSC data."""
import argparse,ctypes as c,_ctypes,os,subprocess,tempfile
from contextlib import contextmanager
from pathlib import Path
from hashlib import sha256
N=Path(__file__).resolve().parent
SOURCE='75e214aa571e4e22009491150b7477a27a4d4ee1876dffd298c0444e84ccd744'
UNITS=('ma1_ssc_voice.c ma1_ssc_interval.c ma1_ssc_event.c ma1_ssc_schedule.c '
       'ma1_ssc_input.c ma1_ssc_compile.c ma1.c verify_ma1_ssc340.c').split()
PATCHES=('ma1_power572.patch','ma1_track593.patch')
PUBLIC_SOURCES=(*UNITS,*(name[:-1]+'h' for name in UNITS[:7]),
                'ma1_ssc_setup.c','ma1_ssc_setup.h','ma1_ssc_time.h','ma_output.h',
                'ma_cli_path.h','ma_cli_utf8.h','ma1regplay.c','ma1track.c')
PUBLIC_INPUTS=('build_ma1track.py',*PUBLIC_SOURCES,*PATCHES)
FLAGS=['-std=c11','-O3','-Wall','-Wextra','-Werror','-pedantic']
if os.name=='nt':FLAGS+=['-Wl,--no-insert-timestamp']

def bank_bytes(bank=None):
    if bank is None:
        if __package__:from .build_ma123compat import BANK
        else:from build_ma123compat import BANK
        bank=BANK
    raw=bank.read_bytes()
    b=raw[0x561fc:0x5687c] if len(raw)==401408 else raw
    if sha256(b).hexdigest()!='d814dcce021f9fb5136e9f57dbab8816a2835fd5cf1ccebc2e68fc88bd000ecb':
        raise ValueError('Expected the verified SSC table')
    return b

def digest(p):
    return sha256(p.read_bytes()).hexdigest()

def stage(d,public=False):
    if public:
        # A standalone source distribution needs no private build modules,
        # generated headers, preset files or prebuilt archive.
        for n in (*PUBLIC_SOURCES,*PATCHES):
            (d/n).write_bytes((N/n).read_bytes().replace(b'\r\n',b'\n'))
    else:
        if __package__:from . import build_ma1regrelease as base
        else:import build_ma1regrelease as base
        files=base.snapshot()
        if base.source_sha(files)!=SOURCE:raise ValueError('Unexpected MA1 source')
        for n,b in files.items():(d/n).write_bytes(b)
    for patch in PATCHES:
        src=(d if public else N)/patch
        subprocess.run(['git','-c','core.autocrlf=false','apply',src],cwd=d,check=True)
    hashes={'ma1.c':'779bce84a8724763fd88adf018247d3cb56f20ab0c7ec7b3f2f808499470acaf',
            'ma1_ssc_setup.c':'3e6b5e0c6359caeae9a654e70ce62c4ae6e36a9f7ba62e4a39ffa65c2d2f6274',
            'ma1_ssc_input.c':'98c075a386e249e9f21da6923b20f2d8f09cb8177c1fbe470de29de655127f78'}
    for path,h in hashes.items():
        if digest(d/path)!=h:raise RuntimeError('Unexpected '+path)

@contextmanager
def probe():
    with tempfile.TemporaryDirectory(prefix='ma1track593_') as td:
        d=Path(td)
        stage(d)
        path=d/'track.dll'
        subprocess.run(['gcc',*FLAGS,'-shared',*UNITS,'-lm','-o',path],cwd=d,check=True)
        lib=c.CDLL(str(path))
        try:
            lib.ma1_ssc_compile.argtypes=[c.c_char_p,c.c_size_t,c.c_char_p,c.c_size_t,
                                         c.c_void_p,c.c_size_t,c.c_void_p,c.c_void_p]
            lib.ssc340.argtypes=[c.c_char_p,c.c_size_t,c.c_void_p,c.c_void_p,c.c_void_p]
            yield lib
        finally:_ctypes.FreeLibrary(lib._handle)

def registers(lib,b,bank):
    buf=c.create_string_buffer(65536)
    n,w=c.c_size_t(),c.c_uint32()
    ok=lib.ma1_ssc_compile(b,len(b),bank,len(bank),buf,len(buf),c.byref(n),c.byref(w))
    if not ok:return None,0
    return buf[:n.value],w.value

EXE=N/'ma1track.exe'
PUBLIC_EXE=N/('ma1track_public.exe' if os.name=='nt' else 'ma1track_public')
def build(out=None,bank=None,*,public=False):
    if public and bank is not None:
        raise ValueError('--public does not embed a bank')
    out=Path(out) if out is not None else (PUBLIC_EXE if public else EXE)
    with tempfile.TemporaryDirectory(prefix='track593_') as td:
        d=Path(td)
        stage(d,public)
        flags=['-municode'] if os.name=='nt' else []
        if public:
            flags.append('-DMA1TRACK_PUBLIC')
        else:
            for n in ('ma1regplay.c','ma1track.c','ma_cli_utf8.h'):
                (d/n).write_bytes((N/n).read_bytes())
            (d/'ma1_local_bank.h').write_text('static const uint8_t ma1_local_bank[] = {'+
                ','.join(map(str,bank_bytes(bank)))+'};',encoding='ascii')
        exe=d/EXE.name
        subprocess.run(['gcc',*FLAGS,*flags,*UNITS,'ma1track.c','-lm','-o',exe],cwd=d,check=True)
        stamp=digest(exe)
        if not out.exists():
            with out.open('xb') as fp:fp.write(exe.read_bytes())
            if os.name!='nt':out.chmod(0o755)
        if out.is_symlink() or not out.is_file() or digest(out)!=stamp:
            raise FileExistsError('Preserved different file '+str(out))
        return stamp

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output',type=Path)
    group=p.add_mutually_exclusive_group()
    group.add_argument('--bank',type=Path)
    group.add_argument('--public',action='store_true',help='Require --ssc FILE at runtime and embed no bank')
    args=p.parse_args()
    print(build(args.output,args.bank,public=args.public))
