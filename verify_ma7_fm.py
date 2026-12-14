"""Compare all 16 ARM64 FM kernels with deterministic synthetic waveforms."""
import ctypes as C
from pathlib import Path
from random import Random
from struct import pack_into,unpack_from
from ma7_oracle import a,b,m,r,u,call,put,words

rng=Random(7517)
lib=C.CDLL(str(Path("native/fm7_test.dll").resolve()))
algs=[[0x1503a4,0x150074,0x153568,0x151240,0x151c14,0x153e70,0x15171c,0x150d6c],
      [0x150a1c,0x1506dc,0x15485c,0x15262c,0x153038,0x1551b0,0x152b30,0x152140]]
stages=[0,0x14ff98,0x14ffac,0x14ffdc,0x150018,0x150038]
base=0x620000
samples=[C.create_string_buffer(rng.randbytes(2048)) for j in range(4)]
for j,w in enumerate(samples):u.mem_write(base+j*2048,w.raw[:2048])
coeff=(C.c_int32*8192)(*[rng.randrange(3000) for _ in range(8192)])
lfo=(C.c_int32*4096)(*[rng.randrange(-256,256) for _ in range(4096)])
u.mem_write(0x630000,bytes(coeff))
u.mem_write(0x640000,bytes(lfo))
lpstages=[0x15a350,0x15a368,0x15a1d8,0x15a248,0x15a2b8,0x15a2fc]
import sys
hardware=[]
if '--x86' in sys.argv:
    from ma7_x86 import Hardware
    hardware=[Hardware(key,samples,coeff,lfo) for key in ['9943a62862e2','d1aec3bbc9bb']]
def check(alg,wide,seed):
    filt=noise=None
    slot=bytearray(0x300)
    c=C.create_string_buffer(248)
    for j in range(4):
        o=24+104*j
        phase,step=rng.getrandbits(32),rng.getrandbits(32)
        level=rng.randrange(1<<31)
        attack=rng.randrange(1<<30)
        rates=[rng.randrange(1<<29,1<<30) for _ in range(3)]
        threshold=rng.randrange(1<<31)
        gain=rng.randrange(32769)
        stage=rng.randrange(6)
        mask=rng.randrange(8)
        hold=rng.randrange(2)
        pack_into('<QQ',slot,o+32,stages[stage],base+2048*j)
        pack_into('<I',slot,o+52,phase)
        pack_into('<6I',slot,o+68,attack,*rates,level,threshold)
        pack_into('<II',slot,o+96,gain,step)
        slot[o+18]=mask
        slot[o+95]=hold
        pack_into('<Q9I3B',c,48*j,C.addressof(samples[j]),phase,step,level,attack,*rates,threshold,gain,stage,mask,hold)
    fb=[rng.randrange(1,9) if seed>>j&1 else 0 for j in range(2)]
    hist=[rng.randrange(-30000,30000) for _ in range(4)]
    gain=[rng.randrange(32769) for _ in range(4)]
    pack_into('<4i6I',c,192,*hist,*fb,*gain)
    pack_into('<II4i',slot,0x208,*fb,*hist)
    pack_into('<I',slot,0x238,gain[0])
    pack_into('<Q3I',slot,0x268,0x610000,*gain[1:])
    if wide:
        ref=bytearray(208)
        filt=C.create_string_buffer(112)
        noise=C.c_uint32(rng.getrandbits(32))
        put(0x598ad0,[C.c_int32(noise.value).value])
        pack_into('<Q',slot,0x240,0x650000)
        pack_into('<QQQ',filt,0,C.addressof(coeff),C.addressof(lfo),C.addressof(noise))
        pack_into('<Q',c,232,C.addressof(filt))
        pack_into('<Q',ref,40,0x640000)
        pack_into('<Q',ref,72,0x630000)
        stage=seed%6
        pack_into('<Q',ref,8,lpstages[stage])
        filt[96]=stage
        for j,off in reversed(list(enumerate([0,4,16,20,52,96,100,104,108,112,116,120,124,128,132,176,180,184]))):
            value=rng.randrange(1<<28)
            if j<2:value=rng.randrange(-8000000,8000000)
            if j==9:value=rng.randrange(10000)
            pack_into('<i',ref,off,value)
            pack_into('<i',filt,24+4*j,value)
        for j,off in enumerate([80,164,82,168,172]):
            ref[off]=filt[97+j]=rng.randrange(8 if j==4 else 2)
        u.mem_write(0x650000,bytes(ref))
    u.mem_write(a,bytes(slot))
    for hw in hardware: hw.setup(c,filt,noise)
    for n in [1,7,64]:
        arr=C.c_int32*n
        amp=arr(*[rng.randrange(32769) for _ in range(n)])
        put(0x610000,amp)
        out=[arr() for _ in range(3)]
        call(algs[wide][alg],a,b,m,r,n)
        assert lib.ma7_fm_run(c,alg,wide,amp,*out,n)
        for hw in hardware: hw.compare(alg,wide,seed,amp,out,c,filt,noise)
        if wide:
            ref=u.mem_read(0x650000,208)
            for j,off in reversed(list(enumerate([0,4,16,20,52,96,100,104,108,112,116,120,124,128,132,176,180,184]))):
                assert ref[off:off+4]==filt[24+4*j:28+4*j],(alg,seed,n,j,unpack_from('<i',ref,off),unpack_from('<i',filt,24+4*j))
            assert lpstages[filt.raw[96]]==unpack_from('<Q',ref,8)[0]
            assert bytes(noise)==u.mem_read(0x598ad0,4)
        for addr,v in zip([b,m,r],out):
            diff=[(j,x,v[j]) for j,x in enumerate(words(addr,n)) if x!=v[j]]
            assert not diff,(alg,wide,seed,n,fb,diff[:4])
        assert words(a+0x210,4)==unpack_from('<4i',c,192),(alg,wide,seed,n,fb,words(a+0x210,4),unpack_from('<4i',c,192))
        for j in range(4):
            ref=u.mem_read(a+24+104*j,104)
            state=(unpack_from('<I',ref,52)[0],unpack_from('<I',ref,84)[0],stages.index(unpack_from('<Q',ref,32)[0]))
            assert state==tuple(unpack_from('<I4xI24xB',c,48*j+8)),(j,state)
for wide in range(2):
    for alg in range(8):
        for seed in range(64):check(alg,wide,seed)
        print('MA7 FM',alg,wide,'OK')
