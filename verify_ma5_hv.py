"""Compare the MA5 HV signal path with local M5_EmuHw using synthetic cycles."""
import ctypes as C
from pathlib import Path
from random import Random
from struct import pack, unpack
import sys

from unicorn import x86_const as reg
import verify_family as f

U, I = C.c_uint32, C.c_int32


class Osc(C.Structure):
    _fields_ = [('wave', C.POINTER(C.c_int16)), ('step', U), ('phase', U), ('gain', U)]


class Voice(C.Structure):
    _fields_ = [('osc', Osc * 8), ('history', I * 4), ('excitation', I),
                ('gain', U * 2), ('level', U), ('noisy', C.c_uint8),
                ('reset', C.c_uint8), ('pending', C.c_uint8), ('stage', U),
                ('age', U), ('duration', U), ('decay', U)]


def main(path):
    lib = C.CDLL(str(Path(path).resolve()))
    for name in ('gain', 'excitation', 'mix'):
        getattr(lib, 'ma5_hv_' + name).restype = None
    f.load('dll/f2702720d017/M5_EmuHw.dll')
    cpu = f.cpu
    write = cpu.mem_write
    s, sp, slot, out = f.S, f.SP, f.S + 0x17e8, f.W + 0x5000
    v = Voice()
    rng = Random(572)
    for i, osc in enumerate(v.osc):
        data = rng.randbytes(2048)
        write(f.W + i * 2048, data)
        osc.wave = (C.c_int16 * 1024).from_buffer_copy(data)

    def run(start, end):
        stop = f.STOP if end == f.STOP else 0x10000000 + end
        cpu.reg_write(reg.UC_X86_REG_ESP, sp)
        cpu.reg_write(reg.UC_X86_REG_ECX, s)
        cpu.reg_write(reg.UC_X86_REG_EBP, slot)
        cpu.emu_start(0x10000000 + start, stop, count=2000)
        assert cpu.reg_read(reg.UC_X86_REG_EIP) == stop

    def read(addr):
        return unpack('<I', cpu.mem_read(addr, 4))[0]

    for n in range(4096):
        bus, level, left, right = [rng.randrange(32769) for _ in range(4)]
        mute, center, bypass = n & 1, n >> 1 & 1, n >> 2 & 1
        write(s + 0x18b8, bytes([mute]))
        write(s + 0x18bf, bytes([center]))
        write(slot + 0xc4, bytes([bypass]))
        write(s + 0x1920, pack('<I', bus))
        write(sp, pack('<5I', f.STOP, 0, level, left, right))
        run(0x6ccc, f.STOP)
        write(sp + 4, pack('<I', slot))
        run(0x6ddc, 0x6e28)
        lib.ma5_hv_gain(C.byref(v), bus, level, left, right, mute, center, bypass)
        assert list(v.gain) == [read(sp - 28), cpu.reg_read(reg.UC_X86_REG_ESI)], n

        sample = rng.randrange(-32768, 32768)
        cpu.reg_write(reg.UC_X86_REG_EAX, sample & 65535)
        run(0x6e83, 0x6ed1)
        lib.ma5_hv_excitation(C.byref(v), sample)
        assert tuple(v.history) + (v.excitation,) == unpack('<5i', cpu.mem_read(slot + 0x104, 20)), n

        v.noisy = n >> 3 & 1
        v.level = rng.choice([0, 1, 32768, rng.randrange(32769)])
        write(slot + 0xc3, bytes([v.noisy]))
        write(slot + 0xf4, pack('<I', v.level))
        for i, osc in enumerate(v.osc):
            osc.step, osc.phase = rng.getrandbits(32), rng.getrandbits(32)
            osc.gain = rng.choice([0, 32768, rng.randrange(32769)])
            write(slot + 48 + 16*i, pack('<4I', f.W + i*2048, osc.step, osc.phase, osc.gain))
        l, r = I(rng.getrandbits(32)), I(rng.getrandbits(32))
        write(out, pack('<ii', l.value, r.value))
        write(sp, pack('<I8xI', v.gain[1], v.gain[0]))
        write(sp + 48, pack('<II', out, out + 4))
        cpu.reg_write(reg.UC_X86_REG_EBX, 0)
        run(0x6ee8, 0x7224)
        lib.ma5_hv_mix(C.byref(v), C.byref(l), C.byref(r))
        expected = unpack('<ii', cpu.mem_read(out, 8))
        assert (l.value, r.value) == expected, (n, l.value, r.value, expected)
        assert all(o.phase == read(slot + 56 + 16*i) for i, o in enumerate(v.osc)), n

        release = (U * 8)(*[rng.randrange(32769) for _ in range(8)])
        write(out + 16, bytes(release))
        write(s + 0x192c, pack('<II', out + 16, 8))
        v.stage, v.age = rng.randrange(6), rng.randrange(10)
        v.duration, v.decay = rng.randrange(10), rng.randrange(2**30 + 1)
        v.reset, v.pending = int(n % 17 == 0), rng.randrange(2)
        write(slot + 0xb6, bytes([v.reset]))
        write(slot + 0xbd, bytes([v.pending]))
        write(slot + 0xc8, pack('<I', v.decay))
        write(slot + 0xe4, pack('<3I', v.stage, v.age, v.duration))
        write(sp, pack('<II', f.STOP, slot))
        setup = v.stage in (2, 3) and not v.reset
        run(0x7240, 0x7363 if setup else f.STOP)
        if setup:
            # Skip only the table-dependent setup call, keep phase resets.
            cpu.emu_start(0x10007369, f.STOP, count=100)
            assert cpu.reg_read(reg.UC_X86_REG_EIP) == f.STOP
        assert lib.ma5_hv_envelope(C.byref(v), release, 8) == setup
        assert (v.stage, v.age, v.level) == tuple(read(slot + k) for k in (0xe4, 0xe8, 0xf4)), n
        assert v.reset == cpu.mem_read(slot + 0xb6, 1)[0]
        assert all(o.phase == read(slot + 56 + 16*i) for i, o in enumerate(v.osc)), n
    print('4096 HV gain, excitation, stereo, phase and envelope checks passed')


if __name__ == '__main__':
    main(sys.argv[1])
