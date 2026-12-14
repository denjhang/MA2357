"""Compare original MA7 coefficient tables and coordinate conversions."""
import ctypes as C
from pathlib import Path
from random import Random
from struct import pack,unpack
from unicorn.x86_const import UC_X86_REG_EDI
import verify_family as f
from ma7_oracle import a,b,m,words,call,put

lib=C.CDLL(str(Path("native/spatial_test.dll").resolve()))
for key in ('9943a62862e2','d1aec3bbc9bb'):
    f.load('dll/'+key+'/M7_EmuHw.dll')
    for j,rate in enumerate((48000,44100,32000,24000,22050)):
        v=unpack('<8192i',f.cpu.mem_read(0x10115420+j*0x8100,32768))
        e=unpack('<8192i',f.cpu.mem_read(0x1013d920+j*0x8100,32768))
        k=words(0x3cf4e0+j*32768,8192)
        diff=[i for i in range(8192) if (v[i]<<4)>>e[i]!=k[i]]
        assert diff==(list(range(8185,8192)) if j==0 else []),(key,rate,diff[:10])
        print(key,rate,'LPF matches at all reachable indices')

rng=Random(757)
cases=[(0,0,1000),(90,0,1000),(60,-15,1000),(45,45,1000000),(0,0,0)]
cases.extend((rng.randint(-180,180),rng.randint(-90,90),rng.randint(0,1000000)) for _ in range(4091))
for key,fn in [('0c9024ea2282',0x6a060),('9e032c141a3d',0x68a40)]:
    f.load('dll/'+key+'/M7_EmuSmw7.dll')
    cpu=f.cpu
    count=maximum=0
    for xyz in cases:
        cpu.mem_write(f.S+12,pack('<3i',*xyz))
        cpu.reg_write(UC_X86_REG_EDI,f.S)
        cpu.mem_write(f.SP,pack('<I',f.STOP))
        cpu.reg_write(f.UC_X86_REG_ESP,f.SP)
        cpu.emu_start(0x10000000+fn,f.STOP,count=10000)
        assert cpu.reg_read(f.UC_X86_REG_EIP)==f.STOP
        put(a,[6]+[0]*5+[2,*xyz])
        call(0x24f550,m)
        call(0x24f768,a,b,m)
        win=unpack('<3i',cpu.mem_read(f.S+320,12))
        arm=words(m+20,3)
        v=(C.c_int32*3)(*xyz)
        assert lib.ma7_polar_windows(v) and tuple(v)==win,(xyz,win,tuple(v))
        count+=win!=arm
        maximum=max(maximum,max(abs(x-y) for x,y in zip(win,arm)))
    print(key,'4096 polar cases OK, Windows/Android mismatches',count,'max delta',maximum)
