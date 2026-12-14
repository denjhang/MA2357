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

# The original controller writes a port packet to the transport callback.
# Replace that callback only. The packet is left in the scratch buffer.
f.load("dll/9bd7a8e24f9f/M5_EmuSmw5.dll")
u = f.cpu
u.mem_write(0x103820F8, pack("<I", f.S))
u.mem_write(0x100AB060, b"\xc3")
u.mem_write(f.S + 0x2D2E, b"\x80")
for value in range(128):
    for base in (0, 1, 15, 31):
        sustain = rng.randrange(8192)
        u.mem_write(f.S + 0x2D34, pack("<II", base, sustain))
        raw = bytearray(27)
        raw[1] = base
        raw[8] = sustain >> 7
        raw[9] = sustain & 127
        lib.ma5_filter_control(c, bytes(raw), value, value)
        for entry in (0x100C7B30, 0x100C7C20):
            u.mem_write(f.SP, pack("<6I", f.STOP, 0, 0xFFFFFFFF, 0, value, 0))
            u.reg_write(f.UC_X86_REG_ESP, f.SP)
            u.emu_start(entry, f.STOP, count=1000)
            assert u.reg_read(f.UC_X86_REG_EIP) == f.STOP
            packet = u.mem_read(f.S + 4, 4)
            if entry == 0x100C7B30:
                assert packet[:2] == b"\x1a\x84"
                q = 8064 - (packet[2] & 31) * 32
                expected = 2 * (((q & 255) + 256) * 16 >> ((q >> 8) ^ 31))
                assert unpack_from("<I", c, 60)[0] == expected
            else:
                assert packet[:2] == b"\x21\x84"
                expected = ((packet[2] & 63) * 128 + (packet[3] & 127)) << 17
                assert unpack_from("<I", c, 76)[0] == expected
print("1024 MA5 filter controller port writes match")



# The complete AL upload delivers a one-shot clear bit to both engines.
# A later partial register write can replace that record before key-on.
def check_filter_latch():
    f.load("dll/f2702720d017/M5_EmuHw.dll")
    u = f.cpu
    fm, wt = f.W, 0x300000
    u.mem_map(wt, 0x102000)
    u.mem_write(f.S + 0x120, pack("<II", fm, wt))

    def write(address, value):
        u.mem_write(f.SP, pack("<III", f.STOP, address, value))
        u.reg_write(f.UC_X86_REG_ECX, f.S)
        u.reg_write(f.UC_X86_REG_ESP, f.SP)
        u.emu_start(0x10004834, f.STOP, count=3000)
        assert u.reg_read(f.UC_X86_REG_EIP) == f.STOP

    for restart in (0, 1):
        for clear in (0, 1):
            for extra in (None, 538, 545, 562):
                for i in range(27):
                    value = {0: 16 | clear << 6, 25: restart << 6, 26: 128}.get(i, 0)
                    write(537 + i, value)
                if extra:
                    if extra != 538:
                        write(extra, 0)
                    write(extra + (extra != 538), 128)
                expected = clear if extra is None else 0
                for record in (fm + 0x5208, wt + 0x101984):
                    assert u.mem_read(record + 2, 1)[0] == expected
                    state = f.S + 0x9000
                    u.mem_write(state, bytes(128))
                    u.mem_write(state, pack("<ii", 123, -456))
                    u.mem_write(state + 20, pack("<II", 0x10087CA0, 0x100C8AAC))
                    f.run(0x177DC, 0, state, 0, record)
                    assert u.mem_read(state, 8) == (bytes(8) if expected else pack("<ii", 123, -456))
    print("32 MA5 FM/WT filter latch and delay checks passed")


check_filter_latch()
