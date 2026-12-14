"""Exercise MA5 x86 FM slots with the same synthetic operator model."""
import ctypes as C
from pathlib import Path
from random import Random
from struct import pack,pack_into,unpack_from
import verify_family as f
f.load('dll/f2702720d017/M5_EmuHw.dll')
cpu=f.cpu
a=f.S
left,right=0x120000,0x121000
rng=Random(5721)
lib=C.CDLL(str(Path("native/fm7_test.dll").resolve()))
algs=[0x7834,0x8a34,0x9c28,0xc0d0,0xde00,0xf860,0x11b2c,0x1387c]
stages=[0,2,3,4,5,1,6]
base=0x130000
samples=[C.create_string_buffer(rng.randbytes(2048)) for j in range(4)]
for j,w in enumerate(samples):cpu.mem_write(base+j*2048,w.raw[:2048])
coeff=(C.c_int32*8192)(*[rng.randrange(5200,7900) for _ in range(8192)])
lfo=(C.c_int32*4096)(*[rng.randrange(-256,256) for _ in range(4096)])
cpu.mem_write(0x140000,bytes(coeff))
cpu.mem_write(0x150000,bytes(lfo))
def check(alg,filtered,seed):
    slot=bytearray(464)
    c=C.create_string_buffer(248)
    filt=C.create_string_buffer(104*4)
    noise=C.c_uint32(rng.getrandbits(32))
    cpu.mem_write(0x160000,bytes(noise))
    for j in range(4):
        o=92*j
        phase,step=rng.getrandbits(32),rng.getrandbits(32)
        level=rng.randrange(1<<31)
        attack=rng.randrange(1<<30)
        rates=[rng.randrange(1<<29,1<<30) for _ in range(3)]
        threshold=rng.randrange(1<<31)
        gain=rng.randrange(32769)
        stage=rng.randrange(7)
        hold=rng.randrange(2)
        pack_into('<II',slot,o+44,stages[stage],base+2048*j)
        pack_into('<I',slot,o+56,phase)
        pack_into('<6I',slot,o+72,attack,*rates,threshold,level)
        pack_into('<III',slot,o+100,gain,step,0x170000+256*j)
        slot[o+98]=hold
        pack_into('<Q9I3B',c,48*j,C.addressof(samples[j]),phase,step,level,attack,*rates,threshold,gain,stage,0,hold)
        if filtered:
            l=bytearray(128)
            pack_into('<3Q',filt,104*j,C.addressof(coeff),C.addressof(lfo),C.addressof(noise))
            for off,val in [(28,0x150000),(40,0x140000),(112,0x160000)]:pack_into('<I',l,off,val)
            mode=rng.randrange(6)
            l[8]=stages[mode]
            filt[104*j+96]=mode
            for k,off in enumerate([0,4,12,16,36,48,52,56,60,88,64,68,72,76,80,100,104,108]):
                value=rng.randrange(1<<28)
                if k<2:value=rng.randrange(-500000,500000)
                if k==9:value=rng.randrange(10000)
                pack_into('<i',l,off,value)
                pack_into('<i',filt,104*j+24+4*k,value)
            for k,off in [(97,44),(100,92),(101,96)]:
                l[off]=filt[104*j+k]=rng.randrange(8 if k==101 else 2)
            cpu.mem_write(0x170000+256*j,bytes(l))
    slot[462]=filtered
    fb=[rng.randrange(1,9) if seed>>j&1 else 0 for j in range(2)]
    hist=[rng.randrange(-30000,30000) for _ in range(4)]
    gain=[rng.randrange(32769) for _ in range(4)]
    pack_into('<4i6I',c,192,*hist,*fb,*gain)
    pack_into('<II4i',slot,0x188,*fb,*hist)
    pack_into('<II',slot,0x1a8,*gain[1:3])
    cpu.mem_write(a,bytes(slot))
    for n in [1,7,64]:
        arr=C.c_int32*n
        shift=seed%3
        out=[arr(*[rng.randrange(-3000,3000) for _ in range(n)]) for _ in range(2)]
        cpu.mem_write(left,bytes(out[0]))
        cpu.mem_write(right,bytes(out[1]))
        cpu.mem_write(f.SP,pack('<7I',f.STOP,a,left,right,n,gain[0],shift))
        cpu.reg_write(f.UC_X86_REG_ESP,f.SP)
        cpu.emu_start(0x10000000+algs[alg],f.STOP,count=500000)
        assert cpu.reg_read(f.UC_X86_REG_EIP)==f.STOP
        assert lib.ma5_fm_run(c,alg,filt if filtered else None,*out,n,shift)
        for addr,v in zip([left,right],out):
            diff=[(j,x,v[j]) for j,x in enumerate(unpack_from('<%di'%n,cpu.mem_read(addr,4*n))) if x!=v[j]]
            assert not diff,(alg,filtered,seed,n,fb,diff[:4])
        ref=cpu.mem_read(a,464)
        assert ref[400:416]==c[192:208],(alg,filtered,seed,n,fb,unpack_from('<4i',ref,400),unpack_from('<4i',c,192))
        for j in range(4):
            state=(unpack_from('<I',ref,92*j+56)[0],unpack_from('<I',ref,92*j+92)[0],stages.index(ref[92*j+44]))
            assert state==tuple(unpack_from('<I4xI24xB',c,48*j+8)),(j,state)
            if filtered:
                l=cpu.mem_read(0x170000+256*j,128)
                for k,off in enumerate([0,4,12,16,36,48,52,56,60,88,64,68,72,76,80,100,104,108]):
                    idx=104*j+24+4*k
                    assert l[off:off+4]==filt[idx:idx+4],(alg,seed,n,j,off,unpack_from('<i',l,off),unpack_from('<i',filt,idx))
                assert l[8]==stages[filt.raw[104*j+96]]
                assert cpu.mem_read(0x160000,4)==bytes(noise)
for filtered in range(2):
    for alg in range(8):
        for seed in range(64):check(alg,filtered,seed)
        print('MA5 FM',alg,filtered,'OK')
