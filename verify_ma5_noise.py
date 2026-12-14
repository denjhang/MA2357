import ctypes as C
from pathlib import Path
from struct import pack, unpack_from, pack_into
import verify_family as f
from random import Random

f.load("dll/f2702720d017/M5_EmuHw.dll")
u = f.cpu
lib = C.CDLL(str(Path("native/tone_test.dll").resolve()))
tables = C.create_string_buffer(40960 * 4)
lib.ma5_filter_init(tables)
for d in range(8):
    addr = unpack_from("<I", u.mem_read(0x10100094 + 4 * d, 4))[0]
    assert tables.raw[32768 + d * 16384 : 32768 + (d + 1) * 16384] == u.mem_read(
        addr, 16384
    ), d
assert tables.raw[:32768] == u.mem_read(0x100A86A0, 32768)
rng = Random(2357)
for j in range(128):
    v = C.create_string_buffer(200)
    x = bytearray(0x8100)
    stage = rng.randrange(1, 6)
    level = rng.randrange(1 << 31)
    gain = rng.randrange(32769)
    seed = C.c_uint32(rng.getrandbits(32))
    u.mem_write(f.W, bytes(seed))
    pack_into("<I", x, 0x80C0, f.W)
    for off, dst, val in [
        (104, 0x8074, stage),
        (152, 0x80A8, level),
        (164, 0x80B0, gain),
        (132, 0x8094, rng.randrange(1 << 29)),
        (148, 0x80A4, rng.randrange(1 << 31)),
    ] + [
        (136 + i * 4, 0x8098 + i * 4, rng.randrange(1 << 28, 1 << 30)) for i in range(3)
    ]:
        pack_into("<I", v, off, val)
        pack_into("<I", x, dst, val)
    x[0x80AE] = rng.randrange(2)
    v[162] = x[0x80AE]
    u.mem_write(f.S, bytes(x))
    for k in range(32):
        f.run(0x1B1B0, 0, 0, 0, f.S)
        expected = C.c_int32(u.reg_read(f.UC_X86_REG_EAX)).value
        actual = lib.ma5_noise_sample(v, C.byref(seed))
        assert expected == actual, (j, k, stage, expected, actual)
        assert bytes(seed) == u.mem_read(f.W, 4)
        assert v[104:108] == u.mem_read(f.S + 0x8074, 4)
        assert v[152:156] == u.mem_read(f.S + 0x80A8, 4)
print("40960 filter entries and 4096 WT noise samples match")

# SetVoice input is the normalized register record. Check the initialization
# and sample path together, including restart, release and random modulation.
for j in range(128):
    raw = bytearray(rng.randrange(128) for _ in range(27))
    raw[1] &= 31
    record = bytearray(72)
    record[3] = raw[1]
    for i in range(5):
        pack_into("<I", record, 4 + 4 * i, raw[2 + i * 2] * 128 + raw[3 + i * 2])
    record[24:28] = raw[12:16]
    record[28:31] = bytes([raw[16] >> 4, (raw[16] >> 3) & 1, raw[16] & 7])
    pack_into("<I", record, 64, (raw[25] & 63) * 128 + raw[26])
    record[68] = raw[25] >> 6
    state = bytearray(128)
    for off, val in [
        (20, 0x10087CA0),
        (24, 0x100C8AAC),
        (40, 0x100A86A0),
        (108, 930247),
        (112, f.W + 256),
    ]:
        pack_into("<I", state, off, val)
    state[8] = 2
    u.mem_write(f.S, bytes(state))
    u.mem_write(f.W, bytes(record))
    u.mem_write(f.W + 256, bytes(4))
    f.run(0x177DC, 0, f.S, 0, f.W)
    c = C.create_string_buffer(104)
    seed = C.c_uint32(0)
    lib.ma5_filter_voice(c, tables, bytes(raw), C.byref(seed))
    for k in range(64):
        if k == 48:
            c[96] = 5
            u.mem_write(f.S + 8, pack("<I", 1))
        x = rng.randrange(-32768, 32768)
        ref = f.run(0x17974, 0, f.S, 0, x & 0xFFFFFFFF)
        actual = lib.ma5_lpf_step(c, x)
        assert ref == actual, (j, k, ref, actual)
        assert c[24:40] == u.mem_read(f.S, 8) + u.mem_read(f.S + 12, 8), (j, k)
print("8192 LPF output and state checks passed")
