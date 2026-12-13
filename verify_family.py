"""Compare each independent ADPCM state transition to the corresponding x86 routine."""
import ctypes as C
from pathlib import Path
from hashlib import sha256
from random import Random
from struct import pack,unpack
import pefile
import unicorn as u
from unicorn.x86_const import UC_X86_REG_EAX,UC_X86_REG_ECX,UC_X86_REG_EDX,UC_X86_REG_ESP,UC_X86_REG_EIP

lib=C.CDLL(str(Path('native/ma2_test.dll').resolve()))
S,W,SP,STOP=0x100000,0x110000,0x1c0000,0x1d0000
def load(path):
    global cpu
    blob=Path(path).read_bytes()
    assert sha256(blob).hexdigest().startswith(Path(path).parent.name)
    pe=pefile.PE(data=blob,fast_load=True)
    cpu=u.Uc(u.UC_ARCH_X86,u.UC_MODE_32)
    cpu.mem_map(0x10000000,(pe.OPTIONAL_HEADER.SizeOfImage+4095)&~4095)
    cpu.mem_write(0x10000000,pe.get_memory_mapped_image())
    cpu.mem_map(S,0x100000)
def run(addr,ax,cx,dx,code=0):
    cpu.mem_write(SP,pack('<II',STOP,code))
    for reg,val in zip((UC_X86_REG_EAX,UC_X86_REG_ECX,UC_X86_REG_EDX,UC_X86_REG_ESP),(ax,cx,dx,SP)):
        cpu.reg_write(reg,val)
    cpu.emu_start(0x10000000+addr,STOP,count=1000000)
    assert cpu.reg_read(UC_X86_REG_EIP)==STOP
    return C.c_int16(cpu.reg_read(UC_X86_REG_EAX)).value

def steps(model,path):
    load(path)
    rng=Random(2357)
    for i in range(4096):
        if i%32==0:
            amp=rng.choice([-32768,0,32767,rng.randrange(-32768,32768)])
            step=rng.choice([127,24576,rng.randrange(127,24577)])
            state=(C.c_int32*2)(amp,step)
            cpu.mem_write(S+(0 if model==7 else 0x2d4),pack('<iI',amp,step))
        code=rng.randrange(16)
        if model==7:
            v=run(0x3468c,code,S,S+4)
            observed=unpack('<iI',cpu.mem_read(S,8))
        else:
            v=run(0x1090,0,S,0,code)
            observed=unpack('<iH',cpu.mem_read(S+0x2d4,6))
        got=lib.test_step(state,code)
        assert v==got and observed==tuple(state),(model,i,code,v,got,observed,tuple(state))
    print('MA',model,'4096 ADPCM states OK')
def lanes():
    load('dll/f2702720d017/M5_EmuHw.dll')
    rng=Random(2357)
    data=rng.randbytes(12000)
    cpu.mem_write(W,data)
    for mode,addr in enumerate((0x18fb8,0x19e5c,0x19cd4,0x1bce4)):
        size=12+(32768 if mode==3 else 512)
        state=C.create_string_buffer(size)
        state[4]=127
        pos=S+(0x21c if mode==2 else 0x10)
        cpu.mem_write(S+12,pack('<I',W))
        cpu.mem_write(pos,state.raw)
        out=C.c_int16()
        index=0
        for i in range(1024):
            index+=rng.randrange(1,40 if mode==3 else 4)
            target=index if i%7 else max(0,index-17)
            if mode==3:
                v=run(addr,S,0,target)
                rc=lib.ma5_read_stream(state,data,len(data),target,C.byref(out))
            else:
                src=rng.randrange(len(data))
                v=run(addr,S,target,src)
                rc=lib.ma5_read_lane(state,data,len(data),mode,target,src,C.byref(out))
            assert not rc and v==out.value and state.raw==cpu.mem_read(pos,size),(mode,i,target,v,out.value)
        print('MA 5',hex(addr),'1024 cache states OK')
if __name__=='__main__':
    steps(2,'dll/c263ad87b1f9/ma2syn.dll')
    steps(3,'dll/fe23024433ab/ma3smwemu.dll')
    lanes()
    steps(7,'dll/9943a62862e2/M7_EmuHw.dll')
