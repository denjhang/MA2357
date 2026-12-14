"""Exercise the original MA5 output block before post-processing."""

import ctypes as C
from pathlib import Path
from random import Random
from struct import pack, unpack
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_ESP, UC_X86_REG_EIP
import verify_family as f

f.load("dll/f2702720d017/M5_EmuHw.dll")
u = f.cpu
mix = C.CDLL(str(Path("native/tone_test.dll").resolve())).ma5_mix_output
mix.restype = C.c_int16
rng = Random(2357)
n = 32
src = [f.W + i * 256 for i in range(4)]
dst = [f.W + 1024, f.W + 1280]
u.mem_write(f.S + 0x64B8, pack("<4I", *src))
for bypass in (0, 1):
    u.mem_write(f.S + 0x6197, bytes([8 * bypass]))
    for reg in range(256):
        regs = (reg, 255 - reg)
        u.mem_write(f.S + 0x6187, bytes(regs))
        inputs = []
        for i, addr in enumerate(src):
            v = [-32769, -32768, -32767, 32767, 32768, 32769] if i < 2 else [0] * 6
            v += [rng.randrange(-65536, 65536) for _ in range(n - len(v))]
            inputs.append(v)
            u.mem_write(addr, pack("<32i", *v))
        u.reg_write(UC_X86_REG_EBX, f.S)
        u.reg_write(UC_X86_REG_ESP, f.SP)
        u.mem_write(f.SP + 0x1C, pack("<3I", dst[1], dst[0], n))
        u.emu_start(0x10001CD1, 0x10001E36, count=10000)
        assert u.reg_read(UC_X86_REG_EIP) == 0x10001E36
        for ch, addr in enumerate(dst):
            expected = unpack("<32h", u.mem_read(addr, 2 * n))
            actual = tuple(
                mix(a, b, regs[ch], bypass) for a, b in zip(inputs[ch], inputs[ch + 2])
            )
            assert actual == expected, (regs, ch, bypass, actual, expected)
print("32768 MA5 output samples match x86 across all gains and both aux modes")

# Drive the real register dispatcher, including the WT object's far fields.
u.mem_map(0x200000, 0x200000)
base = 0x210000
bus_gain = C.CDLL(str(Path("native/tone_test.dll").resolve())).ma5_bus_gain
for port, ptr, offset in [
    (0x29, 0x120, 0x5250),
    (0x2A, 0x124, 0x1019CC),
    (0x2B, 0x128, 0x9C8),
]:
    u.mem_write(f.S + ptr, pack("<I", base))
    for code in range(256):
        u.mem_write(f.S + 0xC4, bytes([port]))
        f.run(0x4B04, 0, f.S, 0, code)
        shift, gain = unpack("<II", u.mem_read(base + offset, 8))
        assert (shift, gain) == (code & 3, bus_gain(code)), (
            port,
            code,
            shift,
            gain,
            bus_gain(code),
        )
print("768 FM, WT and stream gain register writes match x86")
