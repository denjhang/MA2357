"""Check standard tuning, including quantization and 32-bit overflow."""

import ctypes as C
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
