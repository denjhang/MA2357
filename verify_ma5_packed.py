"""Compare VOM5 packed event payloads and controller behavior with x86."""

import ctypes as C
from pathlib import Path
from random import Random
from struct import pack, unpack
import verify_family as f

f.load("dll/9bd7a8e24f9f/M5_EmuSmw5.dll")
lib = C.CDLL(str(Path("native/tone_test.dll").resolve()))
rng = Random(2357)
u = f.cpu
for j in range(1024):
    n = 1 + j % 257
    src = rng.randbytes(n)
    cap = rng.randrange(1, n + 2)
    u.mem_write(f.S, src)
    u.mem_write(f.SP, pack("<5I", f.STOP, f.S, n, f.W, cap))
    u.reg_write(f.UC_X86_REG_ESP, f.SP)
    u.emu_start(0x100CFD20, f.STOP, count=50000)
    assert u.reg_read(f.UC_X86_REG_EIP) == f.STOP
    out = C.create_string_buffer(src)
    count = lib.ma5_unpack7(out, cap, out, n)
    assert count == u.reg_read(f.UC_X86_REG_EAX)
    assert out[:count] == u.mem_read(f.W, count)
for ch in range(16):
    for ctrl, val, cmd in [(38, 0, 30), (38, 127, 30), (126, 1, 15), (126, 0, 30)]:
        u.mem_write(0x1038D0DA, bytes(2))
        u.mem_write(0x1038C874, pack("<II", 3, 0))
        u.mem_write(0x1038D07C, pack("<I", f.S))
        u.mem_write(f.S, bytes([176 + ch, ctrl, val]))
        f.run(0xD8EE0, 0, 0, 0, f.W)
        assert unpack("<I", u.mem_read(f.W + 8, 4))[0] == cmd
print("1024 packed payloads and 64 control events match x86")
