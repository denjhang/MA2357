"""Observe the FM register-to-voice handoff in the ARM64 reference."""
import ctypes as C
from pathlib import Path
from random import Random
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X2, UC_ARM64_REG_PC
from ma7_oracle import put,call,u

lib=C.CDLL(str(Path("native/fm7_test.dll").resolve()))
rng=Random(757)
put(0x567868,[0x600000,0])
entry=0x155d14
def capture(cpu,pc,size,data):
    global ref
    ref=cpu.mem_read(cpu.reg_read(UC_ARM64_REG_X2),140)
    cpu.reg_write(UC_ARM64_REG_PC,0x6ff000)
u.hook_add(UC_HOOK_CODE,capture,None,entry,entry)
out=C.create_string_buffer(140)
for i in range(4096):
    ch=rng.randrange(64)
    ext=rng.randrange(2)
    p=rng.randbytes(58)
    size=(22 if p[1]&7<2 else 42)+16*(i%2)
    u.mem_write(0x597ca2,bytes([ext<<7]))
    u.mem_write(0x5833c0,p[:size]+bytes(58-size))
    u.mem_write(0x6ef000,bytes(4096))
    ref=None
    call(0x1465a8,ch,3,0,0)
    assert lib.ma7_patch(out,p,size,ch,ext)
    diff=[(j,x,out.raw[j]) for j,x in enumerate(ref) if x!=out.raw[j]]
    assert not diff,(i,ch,ext,p.hex(),diff)
print('MA7 4096 FM patch handoffs OK')
