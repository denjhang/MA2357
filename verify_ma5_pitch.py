"""Check standard tuning, including quantization and 32-bit overflow."""

import ctypes as C
from struct import pack, unpack
from pathlib import Path
from random import Random
from unicorn.x86_const import UC_X86_REG_ESI
import verify_family as f

f.load("dll/9bd7a8e24f9f/M5_EmuSmw5.dll")
lib = C.CDLL(str(Path("native/tone_test.dll").resolve()))
rng = Random(2357)
n = 0
for note in range(128):
    for hz in [4000, 8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000] + [
        rng.randrange(4000, 48001) for _ in range(64)
    ]:
        f.cpu.reg_write(UC_X86_REG_ESI, 0)
        expected = f.run(0xC4A70, note, 0x80, hz)
        actual = lib.ma5_wt_pitch_code(hz, note)
        assert actual == expected, (note, hz, actual, expected)
        n += 1
print(n, "standard MA5 WT pitch codes match x86")

mapping = f.cpu.mem_read(0x101B1910, 256)
for program, tuning in enumerate(mapping):
    assert lib.ma5_tuning(program) == tuning, program
for tuning in range(8):
    program = mapping.index(tuning)
    codes = unpack("<128H", f.cpu.mem_read(0x101AF910 + 256 * tuning, 256))
    for note, code in enumerate(codes):
        assert lib.ma5_fm_tuned(note, tuning) == ((code >> 10) << 16 | (code & 1023)), (tuning, note)
        for hz in (8000, 11000, 22050, 44100, rng.randrange(4000, 48001)):
            f.cpu.reg_write(UC_X86_REG_ESI, program)
            expected = f.run(0xC4A70, note, 0, hz)
            assert lib.ma5_wt_tuned(hz, note, tuning) == expected, (tuning, note, hz)
print("256 program selectors, 1024 FM and 5120 WT tuning cases match x86")
for i, code in enumerate(unpack("<128H", f.cpu.mem_read(0x101AF910, 256))):
    assert lib.ma5_fm_note(i) == ((code >> 10) << 16 | (code & 1023)), i
f.cpu.mem_write(0x103820F8, pack("<I", f.S))
f.cpu.mem_write(f.S + 0x437, bytes([127]))
for v in range(128):
    assert lib.ma5_level(v, 127) == f.run(0xC4DE0, 0, 0, 0, v)
print("128 standard FM notes and 128 unity-volume velocities match")

# FIFO 0x232 writes captured with a filtered FM patch and varied note/flags.
for note, offset in [(0, 0), (35, 0), (36, 0), (37, 42), (74, 1596),
                     (100, 2688), (117, 3402), (118, 8191), (127, 8191)]:
    for flags in [0, 1, 2, 3, 4, 8, 16, 64, 127]:
        assert lib.ma5_filter_tracking(note, flags) == (offset if flags & 1 else 0)
print("MA5 FM filter tracking boundary tests passed")
