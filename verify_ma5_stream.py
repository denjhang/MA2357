"""Probe the MA5 note dispatcher, stubbing only the note-off queue insertion."""

from struct import pack, unpack
import verify_family as f
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDX,
    UC_X86_REG_ESP,
    UC_X86_REG_EIP,
)

f.load("dll/9bd7a8e24f9f/M5_EmuSmw5.dll")
u = f.cpu
u.mem_write(0x100D6770, b"\xc3")
for assigned in (False, True):
    u.mem_write(0x1038D4CC, bytes([0 if assigned else 255]) * 96)
    for drum in (0, 128):
        for key in range(128):
            u.mem_write(0x1038D0AC, pack("<I", f.W))
            u.mem_write(f.W, bytes(32))
            u.mem_write(f.S, bytes(32))
            u.mem_write(f.SP, pack("<4I", f.STOP, f.S, 100, drum))
            for reg, val in [
                (UC_X86_REG_EAX, 48),
                (UC_X86_REG_ECX, key),
                (UC_X86_REG_EDX, 9),
                (UC_X86_REG_ESP, f.SP),
            ]:
                u.reg_write(reg, val)
            u.emu_start(0x100D88E0, f.STOP, count=1000)
            assert u.reg_read(UC_X86_REG_EIP) == f.STOP
            cmd, ch, index, vel = unpack("<4I", u.mem_read(f.S + 8, 16))
            if drum and (key < 13 or key >= 92):
                slot = key if key < 13 else key - 79
                if assigned and slot < 32:
                    assert (cmd, ch, index) == (19, 9, slot)
                else:
                    assert cmd == 30
            else:
                assert (cmd, ch, index) == (0, 9, key)
print("512 MA5 x86 note/stream dispatch cases passed")

for slot in range(32):
    for mode in range(3):
        for pan in range(128):
            msg = bytes([240, 9, 67, 121, 7, 127, 11, slot + 1, mode, pan, 247])
            u.mem_write(0x1038C874, pack("<II", len(msg), 0))
            u.mem_write(0x1038D07C, pack("<I", f.S))
            u.mem_write(f.S, msg)
            f.run(0xD8EE0, 0, 0, 0, f.W)
            assert unpack("<4I", u.mem_read(f.W + 8, 16)) == (
                22,
                slot,
                (pan, 255, 128)[mode],
                0,
            )
print("12288 MA5 stream pan decode cases passed")
