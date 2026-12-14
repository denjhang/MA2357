"""Compare normalized MA5 WT registers through 48 kHz controller stages."""

import ctypes as C
from pathlib import Path
from random import Random
from struct import pack, pack_into, unpack
import verify_family as f

f.load("dll/f2702720d017/M5_EmuHw.dll")
u = f.cpu
lib = C.CDLL(str(Path("native/tone_test.dll").resolve()))
u.mem_map(0x200000, 0x20000)
u.mem_write(f.S + 0x1019D8, pack("<4I", 48000, 0x100D9C80, 0x100D9D80, 0x100FA8AC))


def call(addr, *args):
    u.mem_write(f.SP, pack("<I", f.STOP) + pack("<%dI" % len(args), *args))
    u.reg_write(f.UC_X86_REG_ECX, f.S)
    u.reg_write(f.UC_X86_REG_ESP, f.SP)
    u.emu_start(0x10000000 + addr, f.STOP, count=2000)
    assert u.reg_read(f.UC_X86_REG_EIP) == f.STOP


rng = Random(2357)
slot = f.S + 4
for j in range(1024):
    v = C.create_string_buffer(200)
    x = bytearray(0x8100)
    block = j % 6
    num = rng.randrange(1024)
    ratio = rng.randrange(32768, 131072)
    phase = rng.getrandbits(32)
    for off, dst, val in [
        (44, 0x8060, block),
        (46, 0x8062, num),
        (16, 0x8044, ratio),
        (52, 0x8068, phase),
        (104, 0x8074, 3),
    ]:
        pack_into("<H" if off == 46 else "<I", v, off, val)
        pack_into("<H" if off == 46 else "<I", x, dst, val)
    for off, dst, lim in [
        (67, 0x8024, 4),
        (73, 0x8028, 16),
        (74, 0x8029, 16),
        (75, 0x802A, 16),
        (76, 0x802B, 16),
        (77, 0x802C, 16),
        (78, 0x802D, 64),
        (80, 0x802E, 4),
        (81, 0x802F, 2),
        (82, 0x8030, 4),
        (83, 0x8031, 2),
        (37, 0x804E, 5),
    ]:
        v[off] = x[dst] = rng.randrange(lim)
    v[4] = 25
    v[72] = j % 2
    v[79] = j % 4
    u.mem_write(slot, bytes(x))
    call(0x1C308, 0, 0, block, num)
    for addr in (0x1C880, 0x1CB30, 0x1CB60, 0x1CBA4, 0x1CC84):
        call(addr, slot)
    call(0x1CCDC, slot, 32)
    lib.ma5_wt_tick(v, 32)
    for off, dst in [
        (112, 0x8084),
        (120, 0x808C),
        (128, 0x8090),
        (132, 0x8094),
        (136, 0x8098),
        (140, 0x809C),
        (144, 0x80A0),
        (148, 0x80A4),
        (52, 0x8068),
        (164, 0x80B0),
        (168, 0x80B4),
    ]:
        a = unpack("<I", v[off : off + 4])[0]
        b = unpack("<I", u.mem_read(slot + dst, 4))[0]
        assert a == b, (j, off, a, b)
print("1024 MA5 WT controller cases, 11264 register values match x86")
