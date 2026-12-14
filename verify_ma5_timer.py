"""Measure delayed command timing against the MA5 hardware timer."""

from pathlib import Path
import ctypes as C
from struct import pack, unpack
import verify_family as f

f.load("dll/f2702720d017/M5_EmuHw.dll")
u = f.cpu
lib = C.CDLL(str(Path("native/tone_test.dll").resolve()))
lib.ma5_fifo_ms.argtypes = [C.c_uint64]
lib.ma5_fifo_ms.restype = C.c_uint64


def call(addr, *args):
    u.mem_write(f.SP, pack("<I", f.STOP) + pack("<%dI" % len(args), *args))
    u.reg_write(f.UC_X86_REG_ECX, f.S)
    u.reg_write(f.UC_X86_REG_ESP, f.SP)
    u.emu_start(0x10000000 + addr, f.STOP, count=3000)
    assert u.reg_read(f.UC_X86_REG_EIP) == f.STOP


call(0x5DA4, 0x3998 >> 2)
call(0x5E08, 1, 1, 0, 0)
call(0x5E60)
for elapsed in range(1, 60001):
    call(0x5D08, elapsed, 0, 0)
    phase = unpack("<Q", u.mem_read(f.S + 0x38, 8))[0]
    score = (phase >> 16) * 4
    assert lib.ma5_fifo_ms(score) <= elapsed < lib.ma5_fifo_ms(score + 4), (
        elapsed,
        phase,
        score,
    )
print("60000 one-ms timer updates match MA5 FIFO deadlines")
