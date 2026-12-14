"""Compare MA5 register dispatch, patch decoding and byte framing against x86."""
import ctypes as C
from pathlib import Path
from random import Random
from struct import pack, unpack
import verify_family as f

lib = C.CDLL(str(Path('native/voice_test.dll').resolve()))
f.load('dll/f2702720d017/M5_EmuHw.dll')
cpu = f.cpu
rng = Random(5317)
bus = C.create_string_buffer(26000)
out = C.create_string_buffer(78)
s = f.S
w = f.W
def call(addr, *args):
    cpu.mem_write(f.SP, pack('<'+'I'*(1+len(args)), f.STOP, *args))
    cpu.reg_write(f.UC_X86_REG_ECX, s)
    cpu.reg_write(f.UC_X86_REG_ESP, f.SP)
    cpu.emu_start(0x10000000+addr, f.STOP, count=30000)
    assert cpu.reg_read(f.UC_X86_REG_EIP)==f.STOP
    return cpu.reg_read(f.UC_X86_REG_EAX)

def patch():
    valid = [0]*4
    for i in range(4096):
        kind = i%3+1
        a = rng.randrange(0x5fe0)
        data = rng.randbytes(30)
        if i%2:
            data = data[:7]+pack('>HHH',rng.randrange(0x6000),rng.randrange(4000),rng.randrange(4000))+data[13:]
        cpu.mem_write(s+0x160+a,data)
        bus[24+a:54+a] = data
        cpu.mem_write(w, bytes(78))
        ok = call([0,0x2d3c,0x3284,0x3498][kind],a,w)
        assert lib.ma5_patch(bus,kind,a,out)==ok,(kind,a,ok)
        if not ok: continue
        valid[kind]+=1
        ref = cpu.mem_read(w,78)
        if kind!=1:
            ref[20:24]=pack('<I',unpack('<I',ref[20:24])[0]-s-0x160)
        assert out.raw==ref,(kind,out.raw.hex(),ref.hex())
    print('MA5 patch cases 4096, accepted', valid[1:])

def transfer():
    lib.ma5_bus_reset(bus)
    for offset in [0x14c,0x158]:cpu.mem_write(s+offset,pack('<I',3))
    n=0
    for i in range(512):
        addr=rng.choice([0x3fff,0x5fff,rng.randrange(0x4000,0x6000),rng.randrange(0x200000)])
        count=rng.randrange(150)
        head=[addr&127,addr>>7&127,addr>>14]
        size=[count|128] if count<128 else [count&127,count>>7]
        for port,packet in [(2,head+size+list(rng.randbytes(count))),(3,head+[0]),(3,[0x80|rng.randrange(96),0])]:
            for v in packet:
                call(0x2a48 if port==2 else 0x2bf8,v)
                assert lib.ma5_bus_write(bus,port,v)
                assert bus[:20]==cpu.mem_read(s+0x14c,20)
                assert bus[0x624d:0x624e]==cpu.mem_read(s+0xc6,1)
                assert bus[0x624e:0x624f]==cpu.mem_read(s+0x6161,1)
                n+=1
        assert bus[24:0x6018]==cpu.mem_read(s+0x160,0x6000)
    print('MA5 port bytes',n)

def routes():
    seen=[]
    def hook(uc,pc,size,user):
        seen.append((user,uc.mem_read(uc.reg_read(f.UC_X86_REG_ESP)+4,1)[0]))
        uc.emu_stop()
    for kind,addr in enumerate([0x15fdc,0x1c2cc,0x1a690,0x74dc],1):
        pc=0x10000000+addr
        cpu.hook_add(f.u.UC_HOOK_CODE,hook,kind,pc,pc)
    event=C.create_string_buffer(6)
    for mode in range(0,16,2):
        cpu.mem_write(s+0x6198,bytes([mode]))
        for start in [0,0x60,0x110,0x170]:
            for j in range(16):
                a=start+j*6+2
                seen.clear()
                cpu.mem_write(f.SP,pack('<III',f.STOP,a,123))
                cpu.reg_write(f.UC_X86_REG_ECX,s)
                cpu.reg_write(f.UC_X86_REG_ESP,f.SP)
                cpu.emu_start(0x10004834,f.STOP,count=2000)
                assert lib.ma5_route(a,mode,event)
                assert seen==([tuple(event[:2])] if event[0]!=b'\0' else []),(mode,a,seen,event.raw)
    print('MA5 512 channel routes OK')

patch()
transfer()
routes()
