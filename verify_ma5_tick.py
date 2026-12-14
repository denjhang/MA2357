"""Compare MA5 FM tone initialization, bend, vibrato, release and stereo PCM with x86."""

import csv, ctypes as C
from random import Random
from pathlib import Path
from struct import pack, unpack_from
from collections import Counter
import verify_family as f
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_EIP

f.load("dll/f2702720d017/M5_EmuHw.dll")
cpu = f.cpu
lib = C.CDLL(str(Path("native/tone_test.dll").resolve()))


def call(addr, *args):
    cpu.mem_write(f.SP, pack("<I", f.STOP) + pack("<%dI" % len(args), *args))
    cpu.reg_write(UC_X86_REG_ECX, f.S)
    cpu.reg_write(UC_X86_REG_ESP, f.SP)
    cpu.emu_start(0x10000000 + addr, f.STOP, count=50000)
    assert cpu.reg_read(UC_X86_REG_EIP) == f.STOP


cpu.mem_write(f.S + 0x1800, pack("<II", f.W, 2))
cpu.mem_write(f.S + 0x525C, pack("<4I", 48000, 0x100589A0, 0x10058AA0, 0x10087BDC))
cpu.hook_add(
    f.u.UC_HOOK_MEM_INVALID,
    lambda u, t, a, s, v, d: print(hex(u.reg_read(UC_X86_REG_EIP)), hex(a)),
)
waves = C.create_string_buffer(65536)
lib.ma57_init_waves(waves, 5)


def check(p, note, ratio, pitch=None, index=1):
    slot = f.S + 0x1808 + index * 0x1D0
    c = C.create_string_buffer(1024)
    assert lib.ma57_load_fm(c, p, len(p), 7)
    key = lib.ma2_note(note)
    lib.ma2_pitch(c, key >> 16, key & 65535, ratio)
    lib.ma2_key(c, 1)
    gains = pack("<II", 18432, 24576)
    c[408:416] = gains
    left, right = 0x120000, 0x121000
    out = [(C.c_int32 * 32)() for _ in range(2)]
    if pitch is None:
        lib.ma57_mix_fm(c, waves, 5, *out, 32)
    else:
        lib.ma5_fm_tick(c, 32, pitch if index == 0 else None)
    x = C.create_string_buffer(81)
    assert lib.ma2_unpack_fm(x, p, len(p)) == 0
    h = x.raw
    raw = h[:2] + bytes([(p[1] >> 4) & 1]) + h[2:5]
    for i in range(c.raw[4]):
        o = h[5 + 19 * i : 24 + 19 * i]
        raw += o[:2] + o[3:]
    cpu.mem_write(slot, bytes(464))
    cpu.mem_write(f.W + 0x14, pack("<I", ratio))
    cpu.mem_write(f.W + 0x12, bytes(1))
    cpu.mem_write(f.W + 0x5000, raw)
    call(0x15AE0, index, f.W + 0x5000)
    cpu.mem_write(slot, pack("<I", 11))
    cpu.mem_write(slot + 11, pack("<BBxH", 1, key >> 16, key & 65535))
    for k in range(4):
        cpu.mem_write(slot + 100 + 8 + 92 * k, pack("<I", 0x170000 + k * 256))
    if pitch is not None:
        for i in range(4):
            hi, lo = pitch[2*i:2*i+2]
            # The first enable byte precedes its aligned BLOCK/FNUM record.
            addr = f.S + 0x5228 + i * 8
            cpu.mem_write(addr - (i == 0), bytes([hi >> 6]))
            cpu.mem_write(addr + (i != 0), bytes([(hi >> 3) & 7]))
            cpu.mem_write(addr + 4, pack("<I", ((hi & 7) << 7) | lo))
    call(0x163D8, index, 32)
    ref = cpu.mem_read(slot, 464)
    if pitch is not None:
        assert ref[463] == (index == 0)
        counts["pitch_cases"] += 1
    for block in range(16 if pitch is None else 0):
        if block == 3:
            cpu.mem_write(f.W + 0x12, bytes([6]))
            lib.ma2_vibrato(c, 4)
        if block == 6:
            cpu.mem_write(f.W + 0x14, pack("<I", 68100))
            lib.ma2_pitch(c, key >> 16, key & 65535, 68100)
        if block == 12:
            cpu.mem_write(slot, pack("<I", 4))
            cpu.mem_write(slot + 11, bytes(1))
            lib.ma2_key(c, 0)
        if block:
            call(0x163D8, index, 32)
            out = [(C.c_int32 * 32)() for _ in range(2)]
            lib.ma57_mix_fm(c, waves, 5, *out, 32)
        ref = cpu.mem_read(slot, 464)
        cpu.mem_write(slot + 424, gains)
        entry = unpack_from("<I", ref, 452)[0]
        for addr in (left, right):
            cpu.mem_write(addr, bytes(128))
        cpu.mem_write(f.SP, pack("<7I", f.STOP, slot, left, right, 32, 32768, 0))
        cpu.reg_write(UC_X86_REG_ESP, f.SP)
        cpu.emu_start(entry, f.STOP, count=500000)
        assert cpu.reg_read(UC_X86_REG_EIP) == f.STOP
        counts["frames"] += 32
        for j in range(c.raw[4]):
            for xoff, coff in [(56, 8), (92, 16)]:
                a = unpack_from("<I", cpu.mem_read(slot + 92 * j + xoff, 4))[0]
                b = unpack_from("<I", c.raw, 432 + 48 * j + coff)[0]
                if a != b:
                    errors["state"] += 1
        for addr, buf in zip((left, right), out):
            if cpu.mem_read(addr, 128) != bytes(buf):
                errors["pcm"] += 1
                if errors["pcm"] == 1:
                    print(
                        block,
                        p.hex(),
                        note,
                        hex(entry),
                        list(buf)[:8],
                        unpack_from("<8i", cpu.mem_read(addr, 32)),
                    )
    for i in range(c.raw[4]):
        for offset in [28, 36, 40, 44, 48, 52, 56, 60, 64, 76, 80]:
            a = unpack_from("<I", ref, 24 + 92 * i + offset)[0]
            b = unpack_from("<I", c.raw, 28 + 84 * i + offset)[0]
            if a != b:
                errors[offset] += 1
                if errors[offset] == 1:
                    print(offset, note, i, a, b)
        counts["ops"] += 1


def patches(x):
    start = x.find(b"Mtsu")
    if start < 0:
        return
    i = start + 8
    end = i + int.from_bytes(x[start + 4 : i], "big")
    while i < end and x[i] == 240:
        i += 1
        n = 0
        while x[i] > 127:
            n = n * 128 + x[i] - 128
            i += 1
        n = n * 128 + x[i]
        i += 1
        v = x[i : i + n]
        i += n
        if n in (28, 42) and v[:5] == bytes.fromhex("4379077f01") and v[9] == 0:
            yield v[11:-1]


errors = Counter()
counts = Counter()
# On slot zero each operator can use its own BLOCK/FNUM. Slot one must
# ignore the same registers. Exercise both with identical register values.
rng = Random(48)
for mask in range(16):
    for k in range(32):
        pitch = bytearray()
        for op in range(4):
            enable = (mask >> op) & 1
            pitch.extend((rng.randrange(64) | (enable << 6), rng.randrange(128)))
        patch = bytes([k % 4, 5]) + bytes(rng.randrange(256) for _ in range(28))
        for index in (0, 1):
            check(patch, 44 + k, (65536, 64830)[k % 2], bytes(pitch), index)
assert counts["pitch_cases"] == 1024 and not errors, errors
print(counts, "AL pitch and control-slot checks passed", flush=True)
for row in csv.DictReader(open("archive_test/ma5_sample.csv", encoding="utf8")):
    x = Path("archive_test/57/" + row["sha"] + ".mmf").read_bytes()
    for p in patches(x):
        counts["patches"] += 1
        for note, ratio in [(44, 65536), (71, 64830), (83, 65536)]:
            check(p, note, ratio)
print(counts, errors)
assert counts["frames"] and not errors
