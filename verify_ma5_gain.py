import ctypes as C
from pathlib import Path
from struct import pack,unpack
from random import Random
import verify_family as f
from unicorn.x86_const import UC_X86_REG_ECX,UC_X86_REG_ESP,UC_X86_REG_EIP
f.load('dll/f2702720d017/M5_EmuHw.dll')
cpu=f.cpu
lib=C.CDLL(str(Path('native/tone_test.dll').resolve()))
indices=(C.c_uint*2)()
for pan in range(128):
    lib.ma5_pan_indices(indices,pan)
    expected=tuple(unpack('<I',cpu.mem_read(base+4*(pan//4),4))[0]>>16
                   for base in (0x10033480,0x10033500))
    assert tuple(indices)==expected,(pan,tuple(indices),expected)
def call(addr,*args):
    cpu.mem_write(f.SP,pack('<I',f.STOP)+pack('<%dI'%len(args),*args))
    cpu.reg_write(UC_X86_REG_ECX,f.S)
    cpu.reg_write(UC_X86_REG_ESP,f.SP)
    cpu.emu_start(0x10000000+addr,f.STOP,count=5000)
    assert cpu.reg_read(UC_X86_REG_EIP)==f.STOP
def target(table,k):
    i=unpack('<I',cpu.mem_read(0x10000000+table+4*k,4))[0]>>16
    return unpack('<H',cpu.mem_read(0x10033580+i*2,2))[0]
for i in range(1025):
    assert lib.ma5_gain_scale(i) == unpack('<H',cpu.mem_read(0x10033580+2*i,2))[0]
for i in range(32):
    assert lib.ma5_gain_index(i*4) == unpack('<I',cpu.mem_read(0x10033400+4*i,4))[0] >> 16
print('1025 ramp gains and 32 target indices match x86')
rng=Random(2357)
cpu.mem_write(f.S+0x1804,bytes([1]))
out=(C.c_uint32*2)()
for j in range(4096):
    vol,vel,pan,index=j%32,(j//32)%32,rng.randrange(32),rng.randrange(32)
    fixed,bypass=(j//1024)&1,j//2048
    args=target(0x33400,vol),target(0x33480,pan),target(0x33500,pan)
    lib.ma5_gain(out,vol*4,vel*4,pan*4,fixed,index,bypass)
    cpu.mem_write(f.S+0x180d,bytes([index,fixed,bypass]))
    cpu.mem_write(f.S+0x8024,bytes([index,0,fixed,bypass]))
    for level,mix,dst in [(0x15fdc,0x174e8,0x19b0),(0x1c2cc,0x1cd94,0x8070)]:
        call(level,0,vel)
        call(mix,0,*args)
        expected=unpack('<II',cpu.mem_read(f.S+dst,8))
        assert tuple(out)==expected,(j,hex(dst),expected,tuple(out))
print('8192 MA5 FM and WT stereo gain pairs match x86')
for j in range(4096):
    vel,pan,index=j%32,(j//32)%32,rng.randrange(32)
    fixed,bypass=(j//1024)&1,j//2048
    cpu.mem_write(f.S+0x444,bytes([index,0,0,fixed,bypass]))
    call(0x1a690,0,vel)
    call(0x1af8c,0,target(0x33480,pan),target(0x33500,pan))
    expected=unpack('<II',cpu.mem_read(f.S+0x490,8))
    lib.ma5_gain(out,127,vel*4,pan*4,fixed,index,bypass)
    assert tuple(out)==expected,(j,expected,tuple(out))
print('4096 MA5 stream stereo gain pairs match x86')

f.load('dll/9bd7a8e24f9f/M5_EmuSmw5.dll')
cpu=f.cpu
for a in range(128):
    for b in range(128):
        call(0xc9330,a,b)
        assert lib.ma5_level(a,b)==cpu.reg_read(f.UC_X86_REG_EAX),(a,b)
print('16384 MA5 volume combinations match x86')
