from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM
from unicorn.arm64_const import *
import struct, hashlib
so=Path('references/smaf_20260516/libsmaf/ma7-android-arm64/libM7_EmuSmw7.so').read_bytes()
assert hashlib.sha256(so).hexdigest()=='afbb4c5fdb2be4b9996f257e31101cdb63be581c10be30c0e3ec36d1fc90e678'
u=Uc(UC_ARCH_ARM64,UC_MODE_ARM)
u.mem_map(0x100000,0x600000)
# PT_LOAD segments and internal ELF64 relocations of the pinned build.
u.mem_write(0x100000,so[:4532424])
u.mem_write(0x100000+4600792,so[4535256:4535256+124984])
for offset in range(0x1f558,0x27a18,24):
    dst,info,val=struct.unpack_from('<QQq',so,offset)
    if info>>32:
        sym=struct.unpack_from('<Q',so,0x41d8+24*(info>>32)+8)[0]
        if not sym:continue
        val+=sym
    if info&0xffffffff in (1027,1025,1026,257):
        u.mem_write(0x100000+dst,struct.pack('<Q',val+0x100000))
a,b,m,r=0x600000,0x601000,0x602000,0x603000
def call(fn,*args):
    for i,v in enumerate(args):u.reg_write(UC_ARM64_REG_X0+i,v)
    u.reg_write(UC_ARM64_REG_SP,0x6f0000)
    u.reg_write(UC_ARM64_REG_LR,0x6ff000)
    u.emu_start(fn,0x6ff000,count=500000)
    assert u.reg_read(UC_ARM64_REG_PC)==0x6ff000
    return u.reg_read(UC_ARM64_REG_X0)
def words(addr,n):return struct.unpack('<%di'%n,u.mem_read(addr,n*4))
def put(addr,x):u.mem_write(addr,struct.pack('<%di'%len(x),*x))
