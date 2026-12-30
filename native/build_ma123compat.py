"""Build the optional C11 compatibility player in a fresh scratch folder.
The g396 archive and both reference executables stay usable as-is.
"""
import argparse,os,subprocess,tempfile
from pathlib import Path
from hashlib import sha256

HERE=Path(__file__).resolve().parent
BANK=HERE.parent/'references/smaf_20260516/libsmaf/tools/yamaha_converter/yamaha_official/SSC-MA1-e/SscMA1_121.exe'
EXE=HERE/'ma123compat.exe'
def digest(raw):
    return sha256(raw).hexdigest()
def build(dest=EXE,bank=BANK):
    flags=['-std=c11','-O3','-Wall','-Wextra','-Werror','-pedantic',f'-I{HERE}']
    entry='main'
    if os.name=='nt':
        flags.append('-municode')
        entry='wmain'
    raw=bank.read_bytes()
    table=raw[0x561fc:0x5687c] if len(raw)==401408 else raw
    if digest(table)!='d814dcce021f9fb5136e9f57dbab8816a2835fd5cf1ccebc2e68fc88bd000ecb':
        raise ValueError('Expected the verified 1664-byte SSC bank')
    with tempfile.TemporaryDirectory(prefix='ma123compat_') as tmp:
        d=Path(tmp)
        (d/'ma1_local_bank.h').write_text('static const uint8_t ma1_local_bank[] = {'+
                    ','.join(map(str,table))+'};',encoding='ascii')
        src=d/'ma1.c'
        src.write_bytes((HERE/'ma1.c').read_bytes())
        subprocess.run(['git','-c','core.autocrlf=false','apply',HERE/'ma1_eof508.patch'],cwd=d,check=True)
        if digest(src.read_bytes())!='d42cc6a0382e257a3feb7ce23041e2a4c02ff97b4c5f85345abe6b2ddf257714':
            raise ValueError('Unexpected patched MA1 engine')
        def gcc(*args):
            subprocess.run(['gcc',*flags,'-I.',*args],cwd=d,check=True)
        # A direct ma1.o precedes the archive. Compile the regular Music CLI
        # and its gate-only mode together, sharing one copy of hps.c.
        gcc('-c',src,'-o','ma1.o')
        gcc(f'-D{entry}=ma1_main','-c',HERE/'ma1_library.c','-o','library.o')
        gcc(f'-D{entry}=gate_main','-Dma23_stock_music_main=music_main','-c',HERE/'ma23gate.c','-o','gate.o')
        gcc(f'-D{entry}=phrase_main','-c',HERE/'phrase_cli.c','-o','phrase.o')
        out=d/'ma123compat.exe'
        gcc('-DMA1_LOCAL_BANK',HERE/'ma123compat.c','ma1.o','library.o','gate.o','phrase.o',
            HERE/'ma_phrase.c',HERE/'ma_phrase_play.c',HERE/'ma_phrase_render.c',
            HERE/'libma2357.a','-lm','-Wl,--no-insert-timestamp','-o',out)
        content=out.read_bytes()
        if not dest.exists():
            with dest.open('xb') as f:f.write(content)
        if dest.read_bytes()!=content:
            raise FileExistsError(f'Preserved different file {dest}')
        return digest(content)
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--output',type=Path,default=EXE)
    p.add_argument('--bank',type=Path,default=BANK)
    args=p.parse_args()
    print(args.output,build(args.output,args.bank))
