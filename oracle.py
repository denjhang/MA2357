from pathlib import Path
from struct import pack, unpack
from random import Random
import hashlib, pefile, unicorn as u
from unicorn.x86_const import UC_X86_REG_ESP,UC_X86_REG_EIP
from ma2 import get,put,render,modulate
dll=Path('dll/c263ad87b1f9/ma2syn.dll').read_bytes()
assert hashlib.sha256(dll).hexdigest()=='c263ad87b1f97126f1744a16c4fab78570d4c3f0b8088c7278b3461a535dea38'
pe=pefile.PE(data=dll)
image=pe.get_memory_mapped_image()
cpu=u.Uc(u.UC_ARCH_X86,u.UC_MODE_32)
base=0x10000000
cpu.mem_map(base,(pe.OPTIONAL_HEADER.SizeOfImage+4095)&~4095)
cpu.mem_write(base,image)
cpu.mem_map(0x100000,0x100000)
S,W,L,R,SP,STOP=[i<<16 for i in (16,17,18,19,28,29)]
def call(addr,*args):
    cpu.mem_write(SP,pack('<'+'I'*(1+len(args)),STOP,*args))
    cpu.reg_write(UC_X86_REG_ESP,SP)
    cpu.emu_start(addr,STOP,count=3000000)
    assert cpu.reg_read(UC_X86_REG_EIP)==STOP
def check(addr,state,t):
    actual=cpu.mem_read(S,len(state))
    if actual!=state:
        i=next(i for i,v in enumerate(actual) if v!=state[i])&~3
        raise AssertionError((hex(addr),t,hex(i),get(actual,i),get(state,i)))
