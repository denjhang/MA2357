"""Scan Mobile Standard tracks by content hash. No audio or original files are published."""
import argparse
from collections import Counter
import csv
import ctypes as C
import hashlib
from pathlib import Path

class Info(C.Structure):
    _fields_ = [('ms', C.c_uint64)] + [
        (x, C.c_uint32) for x in 'events notes channels setup exclusive offset format stream end'.split()
    ] + [('sysex', C.c_uint32*256), ('controllers', C.c_uint32*128)]

def main():
    p=argparse.ArgumentParser()
    p.add_argument('library',type=Path,help='3onjme directory')
    p.add_argument('--catalog',type=Path,default=Path('archive_test/catalog.csv'))
    p.add_argument('--cache',type=Path)
    p.add_argument('--output',type=Path,default=Path('archive_test/score57.csv'))
    args=p.parse_args()
    lib=C.CDLL(str(Path('native/score_test.dll').resolve()))
    lib.ma_score_file.argtypes=[C.c_char_p,C.c_size_t,C.POINTER(Info),C.c_void_p,C.c_void_p,C.POINTER(C.c_int)]
    totals=Counter()
    seen=set()
    with args.catalog.open(encoding='utf-8-sig',newline='') as source,args.output.open('w',newline='',encoding='utf8') as out:
        w=csv.writer(out)
        w.writerow('sha256 cnti format rc offset crc end ms events notes channels stream setup exclusive sysex'.split())
        for row in csv.DictReader(source):
            if row['signature']!='MMMD' or row['cnti_or_melo'] not in '34 35 36 37 38 39 42 44 45'.split():
                continue
            key=row['sha256']
            if key in seen:
                continue
            seen.add(key)
            src=args.library/'retro_tones'/row['path']
            if args.cache:
                args.cache.mkdir(exist_ok=True,parents=True)
                cached=args.cache/(key+'.mmf')
                if cached.exists():
                    src=cached
            data=src.read_bytes()
            if hashlib.sha256(data).hexdigest()!=key:
                raise ValueError('catalog mismatch '+key)
            if args.cache and not cached.exists():
                cached.write_bytes(data)
            flag=C.c_int()
            info=Info()
            rc=lib.ma_score_file(data,len(data),C.byref(info),None,None,C.byref(flag))
            crc=flag.value
            sx=' '.join(f'{j:02x}={n}' for j,n in enumerate(info.sysex) if n)
            w.writerow([key,row['cnti_or_melo'],info.format,rc,info.offset,crc,info.end,info.ms,info.events,
                        info.notes,f'{info.channels:08x}',info.stream,info.setup,info.exclusive,sx])
            totals[info.format,rc,crc,bool(info.channels>>16)]+=1
    print('unique',len(seen),'by format, result, CRC, upper channels',totals)

if __name__=='__main__':
    main()
