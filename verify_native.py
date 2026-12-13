"""Compare native C calls against x86 directly. Run from project root."""
import ctypes as C
from pathlib import Path
from random import Random
from struct import pack,unpack,pack_into
from oracle import cpu,S,W,L,R,call,image
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EAX
lib=C.CDLL(str(Path('native/ma2_test.dll').resolve()))
lib.test_reset.restype=lib.test_pcm.restype=C.c_void_p
P=C.c_void_p
rng=Random(2357)
def invoke(fn,*args):
    cpu.reg_write(UC_X86_REG_ECX,S)
    call(0x10000000+fn,*args)

def equal(tag,a,b):
    if a!=b:
        i=next(i for i in range(len(a)) if a[i]!=b[i])
        raise AssertionError((tag,i,hex(i),a[i:i+8].hex(),b[i:i+8].hex()))
def mix(fn,n,tag):
    for p in (L,R):
        cpu.mem_write(p,bytes(n*4))
    invoke(fn,L,R,n)
    buffers=[(C.c_int32*n)() for _ in range(2)]
    lib.ma2_mix(P(m),*buffers,n)
    for p,b in zip((L,R),buffers):
        equal((tag,'L' if p==L else 'R'),cpu.mem_read(p,4*n),bytes(b))
    return any(buffers[0]) or any(buffers[1])

def fm():
    global m
    for trial in range(8):
        m=lib.test_reset()
        cpu.mem_write(S,bytes(428*32))
        invoke(0x2e280)
        equal('init',cpu.mem_read(S,428*32),C.string_at(m,428*32))
        for idx in (15,23,31):
            raw=rng.randbytes(2048)
            cpu.mem_write(W,raw)
            call(0x10030010,idx,W)
            assert lib.ma2_upload(P(m),idx,raw,2048)==0
        for j in range(32):
            c=P(m+428*j)
            v=bytearray([j,trial%2,trial%4,j%4,(j+trial)%8])
            for k in range(4):
                v.extend(rng.randrange(x) for x in (16,2,2,2,2,16,16,16,16,64,4,4,2,4,2,16,8,32,8))
                if trial%2:v[-12]=15
                v[-2]=(j+8*k)%32
            cpu.mem_write(W,bytes(v))
            invoke(0x2e360,j,W)
            assert lib.ma2_voice(c,bytes(v),len(v))==0
            octv,num,ratio=rng.randrange(8),rng.randrange(1024),rng.randrange(32768,99000)
            invoke(0x2e720,j,octv,num)
            invoke(0x2e760,j,ratio)
            lib.ma2_pitch(c,octv,num,ratio)
            for fn,cb,value in [(0x2e790,lib.ma2_volume,rng.randrange(193)),(0x2eec0,lib.ma2_pan,4*j+trial%4),
                             (0x2ff90,lib.ma2_vibrato,j%5),(0x2ffc0,lib.ma2_sustain,j%2)]:
                invoke(fn,j,value)
                cb(c,value)
            invoke(0x2ff00,j)
            lib.ma2_key(c,1)
        equal('voice',cpu.mem_read(S,428*32),C.string_at(m,428*32))
        active=False
        for i,n in enumerate([1,7,64,127,31,5,64,8]):
            for mode in {4:[0],5:[1,0],7:[255]}.get(i,[]):
                for j in range(32):
                    invoke({0:0x2ff30,1:0x2ff00,255:0x2ff60}[mode],j)
                    lib.ma2_key(P(m+j*428),mode)
            active|=mix(0x30070,n,(trial,i))
            equal(('FM',trial,i),cpu.mem_read(S,428*32),C.string_at(m,428*32))
        assert active
    print('FM: 256 voices, 8 algorithms, full state and stereo OK',flush=True)

def wt(tables=None):
    global m
    for ptr,val in tables or [(0x1012c54c,0x100827c8),(0x1012c550,0x10082de8),(0x1012c554,0x100829e8)]:
        cpu.mem_write(ptr,pack('<I',val))
    for trial in range(8):
        m=lib.test_reset()
        base=m+428*32
        cpu.mem_write(S,bytes(0x1200))
        clips=[]
        for j in range(8):
            # Original constructor also allocates wave memory via the CRT.
            # Set its documented initial fields and bind an explicit sample.
            init=bytearray(172)
            init[42]=init[43]=6
            for offset,value in ((16,65536),(56,0x5a9e),(60,0x5a9e),(156,1)):
                pack_into('<I',init,offset,value)
            cpu.mem_write(S+172*j,bytes(init))
            raw=rng.randbytes(256)
            clips.append(C.create_string_buffer(raw))
            ptr=W+4096+j*256
            cpu.mem_write(ptr,raw)
            cpu.mem_write(S+0x560+j*12,pack('<III',ptr,0,127))
            v=bytearray(40)
            for k,x in enumerate((32,2,2,4,2,2,2,2,2,16,16,16,16,16,64,4,4,2,4,2)):
                v[k]=rng.randrange(x)
            v[12]=15
            v[32]=j
            pack_into('<III',v,20,1234,rng.randrange(128),127)
            pack_into('<I',v,36,rng.randrange(1000,70000))
            cpu.mem_write(W,bytes(v))
            invoke(0x31d60,j,W)
            assert lib.ma2_wt_voice(P(m),j,bytes(v),40,clips[-1],128)==0
            c=P(base+172*j)
            a,b=rng.randrange(20000,85000),rng.randrange(30000,90000)
            invoke(0x31eb0,j,a)
            invoke(0x31f60,j,b)
            lib.ma2_wt_pitch(c,a,b)
            for fn,cb,value in [(0x31fa0,lib.ma2_wt_volume,j),(0x326c0,lib.ma2_wt_pan,j*16+trial),
                            (0x337b0,lib.ma2_wt_vibrato,j%4),(0x337f0,lib.ma2_wt_sustain,j%2)]:
                invoke(fn,j,value)
                cb(c,value)
            invoke(0x336f0,j)
            lib.ma2_wt_key(c,1)
        for i,n in enumerate([0,1,7,64,130,17,64,4]):
            for mode in {5:[0],6:[1,0],7:[255]}.get(i,[]):
                for j in range(8):
                    invoke({0:0x33730,1:0x336f0,255:0x33770}[mode],j)
                    lib.ma2_wt_key(P(base+172*j),mode)
            if n:mix(0x33b70,n,('WT',trial,i))
            for j in range(8):
                state=cpu.mem_read(S+j*172,172)
                state[8:12]=pack('<I',1)
                equal(('WT',trial,i,j),state,C.string_at(base+j*172,172))
    print('WT: 64 voices, full state except pointer and stereo OK',flush=True)

def pcm():
    global m
    m=lib.test_reset()
    cpu.mem_write(S,bytes(0x300))
    keep=[]
    for j in range(2):
        raw=rng.randbytes(200)
        keep.append(C.create_string_buffer(raw))
        ptr=W+j*256
        cpu.mem_write(ptr,raw)
        step=3456+3187*j
        cpu.mem_write(S+0x28c+40*j,pack('<7I',ptr,100,step,0,0,24567,12345))
        assert lib.ma2_pcm_start(P(lib.test_pcm(j)),keep[-1],100,step,24567,12345)==0
    assert mix(0x2ab0,170,'PCM')
    print('PCM: both streams and end-of-sample OK',flush=True)

def adpcm():
    for j,(start,n) in enumerate([(0xa2fe8,470),(0xa31c0,1486),(0xa3790,1764),(0xa3e74,620),(0xa40e0,1662),(0xa4760,2400),(0xa50c0,2862)]):
        out=(C.c_int16*(n*2))()
        assert lib.ma2_drum(j+128,out,2*n)==2*n
        call(0x10033830,255)
        for i,x in enumerate(image[start:start+n]):
            for k,val in enumerate((x&15,x>>4)):
                call(0x10033830,val)
                assert C.c_int16(cpu.reg_read(UC_X86_REG_EAX)).value==out[i*2+k],(j,i,k)
    print('7 ADPCM drum streams OK',flush=True)
def voices():
    cpu.mem_write(S,bytes(0x70000))
    cpu.mem_write(0x10121cec,pack('<III',0x2000,0,0x4000))
    def compare(payload,kind,index):
        wt=kind=='wt'
        dst=C.create_string_buffer(40 if wt else 81)
        if kind=='vma':
            assert lib.ma2_unpack_vma(dst,payload,len(payload))==0
            v=bytes([60,0,2,5])+payload
            cpu.mem_write(W,v)
            call(0x10009370,1,0,W,len(v))
            payload=bytes(cpu.mem_read(0x1011f580,16 if len(v)==16 else 30))
        elif wt:
            assert lib.ma2_unpack_wt(dst,payload,14,1234)==0
        else:
            assert lib.ma2_unpack_fm(dst,payload,len(payload))==0
        cpu.mem_write(S+0x63c,bytes(16))
        cpu.mem_write(W,payload)
        addr=S+(0x6574c if wt else 0x6064c)
        cpu.mem_write(addr,bytes(len(dst)))
        invoke(0x28420 if wt else 0x282b0,0,0,1234,W,len(payload))
        equal((kind,index),cpu.mem_read(addr,len(dst)),dst.raw)
    for i in range(256):
        compare(rng.randbytes(14),'wt',i)
        compare(rng.randbytes(30),'fm',i)
        compare(bytes([i])+rng.randbytes(21),'vma',i)
    p=Path('samples/deflemask.mmf').read_bytes()
    start=p.index(b'Mtsu')
    data=p[start+8:start+8+int.from_bytes(p[start+4:start+8],'big')]
    count=0
    while data:
        n=data[2]
        compare(data[8:2+n],'vma',count)
        count+=1
        data=data[3+n:]
    print('Packed FM, WT, VMA: 768 vectors plus',count,'file voices OK')

if __name__=='__main__':
    fm()
    wt()
    pcm()
    adpcm()
    voices()
