"""Run the original hardware write exports with a caller-owned FIFO."""
import ctypes as C
import pefile
from pathlib import Path
from random import Random
from struct import pack,pack_into
import verify_family as f
lib=C.CDLL(str(Path('native/ports_test.dll').resolve()))
rng=Random(2357)
def setup(path):
    global cpu
    f.load(path)
    cpu=f.cpu
    pe=pefile.PE(path)
    for g in pe.DIRECTORY_ENTRY_IMPORT:
        for imp in g.imports:
            if imp.name in [b'EnterCriticalSection',b'LeaveCriticalSection']:
                cpu.mem_write(imp.address,pack('<I',0x1a0000))
    cpu.mem_write(0x1a0000,b'\xc2\x04\x00')
def write(p,v):cpu.mem_write(p,pack('<I',v))
def call(addr,*args):
    cpu.mem_write(f.SP,pack('<'+'I'*(len(args)+1),f.STOP,*args))
    cpu.reg_write(f.UC_X86_REG_ESP,f.SP)
    cpu.emu_start(0x10000000+addr,f.STOP,count=50000)
    assert cpu.reg_read(f.UC_X86_REG_EIP)==f.STOP
def check(c,offset,p,n):
    a=c.raw[offset:offset+n]
    b=cpu.mem_read(p,n)
    assert a==b,(hex(p),a[:16].hex(),b[:16].hex())
def m7():
    setup('dll/9943a62862e2/M7_EmuHw.dll')
    c=C.create_string_buffer(11000)
    write(0x10221ee0,f.S)
    cpu.mem_write(0x101fe040,b'\0')
    for j in range(4):
        mask=(128<<j)-1
        write(f.S+0xc8+j*0x8f0,mask)
        pack_into('<I',c,12+2*1036+j*2064+8,mask)
    for i in range(8192):
        port=rng.choice([0,1,4,5,6,7,8,9,11,12,13,14])
        v=rng.randrange(256)
        if i%23==0:
            status,pending,code=rng.randrange(256),rng.randrange(65536),rng.randrange(8)
            c[0]=status;c[2]=code
            pack_into('<H',c,8,pending)
            cpu.mem_write(0x102214f4,bytes([status]))
            cpu.mem_write(0x102214f0,pack('<H',pending))
            cpu.mem_write(0x102378a9,bytes([code]))
            for j in range(4):
                mode=rng.randrange(256)
                c[3+j]=mode
                cpu.mem_write(0x102374a0+j*20,bytes([mode]))
        call(0x50d4,port,v)
        assert lib.ma7_write(c,port,v)==1
        for offset,p,n in [(0,0x102214f4,1),(1,0x10221508,1),(8,0x102214f0,2),(10,0x10221504,2)]:
            check(c,offset,p,n)
        for j in range(2):
            check(c,12+j*1036,0x102219bc+j*0x458,8)
            check(c,20+j*1036,0x102215b8+j*0x458,129 if j else 1025)
        for j in range(4):
            check(c,2084+j*2064,f.S+j*0x8f0+0xc0,16+(128<<j))
    print('MA7 8192 writes OK')
def m5():
    setup('dll/f2702720d017/M5_EmuHw.dll')
    base=0x10101780
    c=C.create_string_buffer(1100)
    write(base+0xb8,1)
    write(base+0xd0,1)
    write(base+0x6494,f.S)
    write(f.S+4,f.W)
    write(f.S+8,129)
    pack_into('<II',c,1044,129,1)
    for i in range(2048):
        status,pending=rng.randrange(256),rng.randrange(65536)
        cpu.mem_write(base+0xc6,bytes([status]))
        cpu.mem_write(base+0xc8,pack('<H',pending))
        c[1]=status
        pack_into('<H',c,4,pending)
        sel=rng.choice([0,1,64,65,128,129,192,193])
        v=rng.randrange(256)
        call(0x2580,sel)
        lib.ma5_select(c,sel)
        call(0x26a4,v)
        assert lib.ma5_write(c,v)==1
        for offset,p,n in [(0,base+0xc4,1),(1,base+0xc6,1),(2,base+0xcc,1),(3,base+0x6160,1),(4,base+0xc8,2),(8,f.S+12,8),(16,f.W,129)]:
            check(c,offset,p,n)
    print('MA5 2048 select/data pairs OK')
if __name__=='__main__':
    m5()
    m7()
