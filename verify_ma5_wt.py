"""MA5 WT sample output and state against original x86 oscillators."""

import ctypes as C
from pathlib import Path
from random import Random
from struct import pack_into
import verify_family as f

f.load("dll/f2702720d017/M5_EmuHw.dll")
u = f.cpu
lib = C.CDLL(str(Path("native/tone_test.dll").resolve()))
rng = Random(2357)
for fmt, rva in [(4, 0x1B324), (3, 0x1B5CC), (2, 0x1B820), (0, 0x1BA7C)]:
    for case in range(128):
        buf = rng.randbytes(64)
        wave = (C.c_int16 * 128)()
        assert lib.ma2_decode(fmt, buf, len(buf), wave, 128) >= 32
        x = bytearray(0x8100)
        v = C.create_string_buffer(200)
        tail = C.create_string_buffer(8)
        u.mem_write(f.W, buf)
        pack_into("<I", x, 8, f.W)
        pack_into("<I", x, 12, f.W)
        pack_into("<I", x, 0x14, 127)
        end = rng.randrange(1, 31)
        loop = end if case % 2 else rng.randrange(end)
        for off, dst, value in [
            (28, 0x8038, loop),
            (32, 0x803C, end),
            (104, 0x8074, 1 + case % 5),
            (116, 0x8088, rng.randrange(end << 16)),
            (132, 0x8094, rng.randrange(1 << 29)),
            (148, 0x80A4, rng.randrange(1 << 31)),
            (152, 0x80A8, rng.randrange(1 << 31)),
            (164, 0x80B0, rng.randrange(32769)),
            (168, 0x80B4, rng.randrange(1, 4 << 16)),
        ] + [
            (136 + i * 4, 0x8098 + i * 4, rng.randrange(1 << 29, 1 << 30))
            for i in range(3)
        ]:
            pack_into("<I", v, off, value)
            pack_into("<I", x, dst, value)
        v[162] = x[0x80AE] = rng.randrange(2)
        u.mem_write(f.S, bytes(x))
        for k in range(32):
            f.run(rva, 0, 0, 0, f.S)
            expected = C.c_int32(u.reg_read(f.UC_X86_REG_EAX)).value
            actual = lib.ma5_wt_sample(v, tail, wave)
            assert actual == expected, (fmt, case, k, actual, expected)
            assert bytes(tail) == u.mem_read(f.S + 0x8078, 8), (
                fmt,
                case,
                k,
                bytes(tail),
                u.mem_read(f.S + 0x8078, 8),
            )
            for off, dst in [(104, 0x8074), (116, 0x8088), (152, 0x80A8)]:
                assert v[off : off + 4] == u.mem_read(f.S + dst, 4), (fmt, case, k, off)
    print(fmt, "4096 samples and state transitions match")
