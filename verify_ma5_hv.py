"""Compare the MA5 HV signal path with local M5_EmuHw using local wave slots."""
import ctypes as C
import csv
import os
import subprocess
import tempfile
import wave
from itertools import groupby
from ma5_fifo import commands, port2_commands
from pathlib import Path
from random import Random
from struct import pack, unpack, iter_unpack, pack_into
import sys

from unicorn import x86_const as reg
import verify_family as f

U, I = C.c_uint32, C.c_int32


class Osc(C.Structure):
    _fields_ = [('wave', C.POINTER(C.c_int16)), ('step', U), ('phase', U), ('gain', I)]


class Voice(C.Structure):
    _fields_ = [('osc', Osc * 8), ('history', I * 4), ('excitation', I),
                ('gain', U * 2), ('level', U), ('noisy', C.c_uint8),
                ('reset', C.c_uint8), ('pending', C.c_uint8), ('stage', U),
                ('age', U), ('duration', U), ('decay', U), ('channel', U * 2),
                ('latched', U * 2), ('noise_state', U)]


class Patch(C.Structure):
    _fields_ = [('data', C.c_uint8 * 48), ('pending', C.c_uint8), ('noisy', C.c_uint8),
                ('shift', C.c_uint8), ('bypass', C.c_uint8), ('frequency', C.c_uint16),
                ('pitch', U), ('rate', U), ('decay', U * 2)]


class Port(C.Structure):
    _fields_ = [('voice', Voice), ('patch', Patch), ('release', U * 10),
                ('regs', C.c_uint8 * 36), ('channel', C.c_uint8),
                ('mute', C.c_uint8), ('center', C.c_uint8)]


def verify_mixer(renderer, directory, events, first, controls):
    """Check both the post-filter hardware signal and complete host WAV."""
    with (directory / 'mix.csv').open() as f:
        rows = [tuple(map(int, row)) for row in csv.reader(f)]
    assert all((l, r, flags & 8, enabled) == (248, 248, 8, 1)
               for n, l, r, flags, enabled in rows)
    frames = sum(row[0] for row in rows)
    post = (directory / 'post.s16').read_bytes()
    assert len(post) == frames * 4 and frames > 1920
    mix = memoryview((directory / 'mix.s16').read_bytes()).cast('h')
    dry = memoryview((directory / 'dry.s32').read_bytes()).cast('i')
    aux = memoryview((directory / 'aux.s32').read_bytes()).cast('i')
    assert len(mix) == len(dry) == len(aux) == 2*frames
    for i, (a, b, c, d) in enumerate(zip(dry, aux, mix, memoryview(post).cast('h'))):
        assert max(-32767, min(32767, a+b)) == c and c*32767 >> 15 == d, i
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / 'commands.bin'
        with path.open('wb') as f:
            f.write(pack('<6I', first, *controls, frames//48))
            for tick, batch in sorted(events.items()):
                for _, address, data in batch:
                    if address != 483:
                        for i, value in enumerate(data):
                            f.write(pack('<3I', tick, address+i, value))
        dest = Path(tmp) / 'render.wav'
        env = dict(os.environ, MA5_HV_COMMANDS=str(path))
        trace = Path(tmp) / 'model.s32'
        env['MA5_BUS_TRACE'] = str(trace)
        subprocess.run([renderer, '--ma5-mix=x86', directory / 'input.mmf', dest],
                       env=env, check=True)
        with trace.open('rb') as fp:
            buses = memoryview(fp.read(16 * frames)).cast('Q')
            assert buses[::2].tobytes() == (directory / 'fm.s32').read_bytes()
            assert buses[1::2].tobytes() == dry.tobytes()
        with wave.open(str(dest), 'rb') as w:
            assert (w.getframerate(), w.getnchannels(), w.getsampwidth()) == (48000, 2, 2)
            actual = w.readframes(frames)
    assert len(actual) == len(post)
    if actual != post:
        raise AssertionError(('post-filter difference at frame',
                              next(i//4 for i, (a, b) in enumerate(zip(actual, post)) if a != b)))
    with wave.open(str(directory / 'ma5u_test.wav'), 'rb') as w:
        assert w.getnframes() == frames
        host = w.readframes(frames)
    assert host == actual, 'Host WAV differs. Re-capture with split ring locks.'
    print(f'{frames} C mixer frames match hardware and host WAV')


def replay_ports(directory, lib, waves):
    """Isolated, constant-channel HV probes with no split FIFO commands."""
    ref = (directory / 'aux.s32').read_bytes()
    result = bytearray(len(ref))
    with (directory / 'writes.csv').open() as f:
        rows = [tuple(map(int, row)) for row in csv.reader(f)]
    delta = 2**32 // ((0x3998 >> 2) * 0x43d0000 // 1000000)
    starts = iter(t - t*(delta-16384)//delta for t, a, _ in commands(rows) if a == 474)
    updates = [(cb, a, v) for cb, a, v, _ in port2_commands(rows)
               if v and (a == 483 or 500 <= a <= 536)]
    events = {}
    first = None
    for _, group in groupby(updates, key=lambda x: x[0]):
        batch = list(group)
        if batch[0][1] == 483:
            tick = next(starts) + 2
            if first is None:
                first = tick - 1
        else:
            tick += 20
        events[tick] = batch
    assert first is not None and len(ref) % 384 == 0
    meta = (directory / 'hv_blocks.bin').read_bytes()
    controls = {row[7:11] for row in iter_unpack('<16I36s128I', meta)}
    buses = list(dict.fromkeys(row[2] for row in iter_unpack('<16I36s128I', meta)))
    assert len(controls) == 1
    assert len(buses) == 2
    level, lp, rp, pitch = controls.pop()
    h = Port()
    lib.ma5_hv_port_init(C.byref(h))
    bus = buses[0]
    for ms in range(first, len(ref)//384):
        for _, a, data in events.get(ms, ()):
            if a == 483:
                continue
            bus = buses[1]
            for i, value in enumerate(data):
                assert lib.ma5_hv_write(C.byref(h), a+i, value)
        l, r = (I * 48)(), (I * 48)()
        assert lib.ma5_hv_block(C.byref(h), waves, bus, level, lp, rp, pitch, l, r, 48)
        pack_into('<96i', result, ms*384, *(v for pair in zip(l, r) for v in pair))
    if ref != result:
        i = next(i // 8 for i, (a, b) in enumerate(zip(result, ref)) if a != b)
        raise AssertionError(('HV port mismatch', i, result[i*8:i*8+8], ref[i*8:i*8+8]))
    print(f'{len(events)} HV port callbacks reproduce {len(ref)//8} auxiliary frames')
    if os.getenv('MA5_MIX_RENDERER'):
        verify_mixer(os.environ['MA5_MIX_RENDERER'], directory, events, first,
                     (level, lp, rp, pitch))


def replay_blocks(directory, lib, waves):
    """Drive a continuous C voice using register and channel inputs only."""
    ref = (directory / 'aux.s32').read_bytes()
    result = bytearray(len(ref))
    v, p = Voice(), Patch()
    release = (U * 10)()
    lib.ma5_hv_init48(C.byref(p), release)
    count = end = 0
    blocks = (directory / 'hv_blocks.bin').read_bytes()
    for row in iter_unpack('<16I36s128I', blocks):
        frame, n, bus, rate, size = row[:5]
        assert frame >= end and 0 < n <= 64 and rate == p.rate
        assert tuple(p.decay) == row[5:7]
        assert size == len(release) and tuple(release) == row[17:17+size]
        level, left, right, p.pitch, p.pending, mute, center, v.reset = row[7:15]
        lib.ma5_hv_decode(C.byref(p), row[16])
        lib.ma5_hv_channel(C.byref(v), level, left, right, mute, center)
        l, r = (I * n)(), (I * n)()
        assert lib.ma5_hv_render(C.byref(v), C.byref(p), waves, bus, release, size, l, r, n)
        end = min(frame + n, len(ref)//8)
        for j in range(end - frame):
            pack_into('<ii', result, (frame+j)*8, l[j], r[j])
        count += 1
    assert any(ref) and count
    if ref != result:
        i = next(i // 8 for i, (a, b) in enumerate(zip(result, ref)) if a != b)
        raise AssertionError(('HV block mismatch', i, result[i*8:i*8+8], ref[i*8:i*8+8]))
    print(f'{count} HV control blocks reproduce {len(ref)//8} auxiliary frames')


def replay(directory, lib, waves, addresses):
    """Drive the kernel from the sample boundary, checking phase continuity."""
    ref = (directory / 'aux.s32').read_bytes()
    result = bytearray(len(ref))
    v = Voice()
    patch = Patch(rate=48000)
    previous = None
    changes = 0
    last = -1
    count = 0
    for row in iter_unpack('<75I', (directory / 'hv.bin').read_bytes()):
        block, index, left, right, base = row[:5]
        frame = block + index
        assert last < frame < len(ref) // 8, (last, frame)
        v.gain[:] = left, right
        v.level = row[66]
        restart = all(row[19 + i*4] == 0 for i in range(8))
        key = row[5:17] + (row[53] >> 16 & 255,)
        refresh = not index and lib.ma5_hv_refresh(C.byref(v), key[-1])
        if restart or previous is None or (refresh and key != previous):
            patch.data[:] = pack('<12I', *row[5:17])
            patch.noisy = key[-1]
            assert lib.ma5_hv_setup(C.byref(v), C.byref(patch), waves)
            previous = key
            changes += 1
        v.excitation = row[74]
        assert v.noisy == row[53] >> 24
        v.stage, v.age = row[62:64]
        for i, o in enumerate(v.osc):
            j = 17 + 4*i
            addr, step, phase, gain = row[j:j+4]
            assert (step, I(gain).value) == (o.step, o.gain), (frame, i, step, gain)
            if o.gain:
                # Only immutable cycles can be recovered from the local image.
                image = addr - 0x2b00000 + 0x10000000
                assert image in addresses and image >= 0x10000000, (frame, base, addr)
                assert C.addressof(o.wave.contents) == C.addressof(waves[addresses.index(image)].contents)
            if last + 1 == frame and not restart:
                assert o.phase == phase, (frame, i, o.phase, phase)
            else:
                o.phase = phase
        l, r = I(), I()
        lib.ma5_hv_mix(C.byref(v), C.byref(l), C.byref(r))
        pack_into('<ii', result, frame*8, l.value, r.value)
        count += 1
        last = frame
    assert count and any(ref)
    if result != ref:
        raise AssertionError(('first differing frame', next(
            i // 8 for i, (a, b) in enumerate(zip(result, ref)) if a != b)))
    print(f'{changes} patch loads, {count} active HV states reproduce {len(ref)//8} auxiliary frames')


def check_scripts(lib):
    # Digest of the 20 ms delay sums and complete SMW5 events at RVA 6ddde.
    import hashlib
    scripts = [
        'X0B1あ', 'X0B1い', 'X0B1う', 'X0B1え', 'X0B1お',
        'X0B1か', 'X0B1き', 'X0B1く', 'X0B1け', 'X0B1こ',
        'X0B1が', 'X0B1ぎ', 'X0B1ぐ', 'X0B1げ', 'X0B1ご',
        'X0B1さ', 'X0B1し', 'X0B1す', 'X0B1せ', 'X0B1そ',
        'X0B1ざ', 'X0B1じ', 'X0B1ず', 'X0B1ぜ', 'X0B1ぞ',
        'X0B1た', 'X0B1ち', 'X0B1つ', 'X0B1て', 'X0B1と',
        'X0B1だ', 'X0B1ぢ', 'X0B1づ', 'X0B1で', 'X0B1ど',
        'X0B1な', 'X0B1に', 'X0B1ぬ', 'X0B1ね', 'X0B1の',
        'X0B1は', 'X0B1ひ', 'X0B1ふ', 'X0B1へ', 'X0B1ほ',
        'X0B1ば', 'X0B1び', 'X0B1ぶ', 'X0B1べ', 'X0B1ぼ',
        'X0B1ぱ', 'X0B1ぴ', 'X0B1ぷ', 'X0B1ぺ', 'X0B1ぽ',
        'X0B1ま', 'X0B1み', 'X0B1む', 'X0B1め', 'X0B1も',
        'X0B1や', 'X0B1ゆ', 'X0B1よ', 'X0B1ら', 'X0B1り',
        'X0B1る', 'X0B1れ', 'X0B1ろ', 'X0B1わ', 'X0B1ゐ',
        'X0B1ゑ', 'X0B1を', 'X0B1ん', 'X0B1きゃ', 'X0B1きゅ',
        'X0B1きょ', 'X0B1しゃ', 'X0B1しゅ', 'X0B1しょ', 'X0B1ちゃ',
        'X0B1ちゅ', 'X0B1ちょ', 'X0B1にゃ', 'X0B1ひゃ', 'X0B1みゃ',
        'X0B1りゃ', 'X0B1ぎゃ', 'X0B1じゃ', 'X0B1びゃ', 'X0B1ぴゃ',
        'X0B1ふぁ', 'X0B1ふぃ', 'X0B1ふぇ', 'X0B1ふぉ', 'X0B1うぇ',
        'X0B1とぅ', 'X0B1すぃ', 'X0B1じぃ', 'X0B1てぃ', 'X0B1でぃ',
        'X0B1ら', 'X0B1さ', 'X0B1あ', 'X0B1と', 'X0B1は',
        'X0B1ほ', 'X0B1ぐ', 'X0B1か', 'X0B1あ', 'X0B1あ',
        'X0B1あ', 'X0B1あ', 'X0B1あ', 'X0B1あ', 'X0S52B1あ',
        'X0S52B1い', 'X0S52B1か', 'X0S52B1し', 'X0S52B1た', 'X0S52B1と',
        'X0S52B1ぱ', 'X0S52B1ほ', 'X0S52B1ん', 'X0S52B1きゃ', 'X0S52B1にゃ',
        'X0S52B1ふぁ', 'X0B1あ', 'X0C1あ', 'X0D1あ', 'X0E1あ',
        'X0F1あ', 'X0G1あ', 'X0A1あ', 'X0B2あ', 'X0あ',
        'X1あ', 'X0V1あ', 'X0V5あ', 'X0B1あい', 'X0B1いい',
        'X0B1とと', 'X0B1ほほ', 'X0B1と', 'X1B1と', 'X0S52B1と',
        'X0B1あ', 'X0B1い', 'X0B1う', 'X0B1え', 'X0B1お',
        'X0B1か', 'X0B1とー', 'X0B1とあ', 'X0B1と と', 'X0B1きゃ',
        'X0B1ん', 'X0B1っ', 'X0B1ぱ', 'X0V2あ', 'X0V3あ',
        'X0V4あ', 'X0B1あいうえお', 'X0B1とあい', 'X0B1かきく', 'X0B1にほん',
        'X0B1ありがとう', 'X0B1あーい', 'X0S52B1ほー', 'X0B1あ.い', 'X0B1とB2い',
        'X0B1んあ', 'X0B1をあ', 'X0B1うあ', 'X0B1こんにちは', 'X0B1さようなら',
        'X0B1がっこう', 'X0B1と－－', 'X2B1と－－－', 'X3B1う－－－', 'X1B1ぼぅ－－',
        'X0B1でぃ－－', 'X0B1ほーー', 'X0B1と-----', 'X0B1と－－－－－－－－－－－－－－－－－－－', 'X0B1と－－－－－－－－－－－－－－－－－－－－－－－－－－－－－－－－－－－－',
    ]
    controls = [
        'X12あいうえおかきく',
        'X0あいうえおかきく',
        'X0ああああああああ',
        'X0V4ああああああああ',
        'X12S53ぉぅ',
        'X12S52とぉ',
        'X12S55ぅ',
        'X14とぅ^ぅ',
        'X0あ^あ',
        'X0あ^3あ',
        'X0あ_あ',
        'X0S53あS52い',
        'X0S52あS53い',
        'X0S53ぉぅS52とぉS55ぅ',
        'X0S55いうえお',
        'X0S57あいうえお',
        'X0S48あいうえお',
        'X0あぁぃぅぇぉ',
        'X0あ^いう',
        'X0あ^^いう',
        'X0あ^2いう',
        'X0あ^3いう',
        'X0あ^4いう',
        'X0あ^5いう',
        'X0あ_いう',
        'X0あ_2いう',
        'X0あ^い_う',
        'X0あ^い^う',
        'X0あ^い.う',
        'X0あ^い う',
        'X0あ,い',
        'X0L0あ',
        'X0L1あ',
        'X0W1あ',
        'X0W2あ',
        'X0W3あ',
        'X0W4あ',
        'X0W5あ',
        'X0あW3い',
        'X0あW5^い',
        'X0S58と',
        'X0S56ほ',
        'X0S57ほ',
        'X0S58ほ',
        'X0S48ほ',
        'X0S25あ',
        'X0S40あ',
        'X0S53せ^ぇる',
        'X0ふぅ',
        'X0わぁん',
    ]
    holds = [
        'X0あ^－',
        'X0あ－^－',
        'X0あ－^－－',
        'X0あ^－^－',
        'X0あ^－－^－',
        'X0あ_－',
        'X0あ－_－',
        'X0あ^－_－',
        'X0あ～',
        'X0あ^～',
        'X0あ～～^～',
        'X0あ<～',
        'X0あ<～～^～',
        'X0あ>～',
        'X0あW5－',
        'X0あW5<～',
        'X0あS52－',
        'X0あS52～',
        'X0S58き～～^～S50～^～',
        'X0あ^－い',
        'X0あ^－^－い',
        'X0あ^－－－',
        'X0あ－^－－－',
        'X0あ－－^－－',
        'X0あ^～^～^～',
        'X0あ－<－',
        'X0あ<－',
        'X0あ>－',
        'X0あ<あ',
        'X0あ>あ',
        'X0^あ－',
        'X0あ^－い',
        'X0あ_－－',
        'X0あ－^－－－い',
        'X0あ<～い',
        'X0あ<～～',
        'X0あ<～>～',
        'X0あ^^～_～',
        'X0あ～－～',
        'X0あW2～W5～',
        'X0あS55^～',
        'X0あS55_～',
        'X0あS55<～',
        'X0あ～^～^～^～^～^～^～^～^～^～',
        'X0あW2～い',
        'X0い－^－',
        'X0W1あW2^～W4^～い',
    ]
    limits = [
        'X0S56あ^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-',
        'X0S56あ^-^-^-^-^-^-^-^-^-^-^-',
        'X0S56あ^-^-^-^-^-^-^-^-^-^-^-^-',
        'X0S56あ^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-',
        'X0S56あ^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-',
        'X0S56あ^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-^-',
        'X0あ^9い^3う',
        'X0あ^9い^3う_え',
        'X0あ_9い_3う',
        'X0あ^12い',
        'X0あ^10い',
        'X0あ^11い',
        'X0あ^9い^9う',
        'X0あ^9い^2う^え^お_あ',
    ]
    fn = lib.ma5_hv_script
    fn.argtypes = [C.c_char_p, C.c_size_t, C.c_void_p, C.c_size_t, C.POINTER(C.c_uint)]
    fn.restype = C.c_size_t
    for inputs, expected in (
        (scripts, '230727e8ab63a30a821f72cc4aa3bcb9d65fb785f066678525c137e19e9ec9b5'),
        (limits, 'c62e59f8ff4137fb06de31dc563b14e8ddfd94e2251ab946826f7800654115b0'),
        (holds, '442a4997a35c31179de0d570a4d17bc7277df329b42821c924e214533b4ab605'),
        (controls, '00b7d1b860c6b5662a4f8a618c80063cef16b2227d8cacc15572fc579ff8a934'),
    ):
        digest = hashlib.sha256()
        for script in inputs:
            raw = b'HV#J' + script.encode('cp932')
            ticks = C.c_uint()
            size = fn(raw, len(raw), None, 0, C.byref(ticks))
            if not size:
                raise AssertionError(script)
            out = C.create_string_buffer(size)
            if fn(raw, len(raw), out, size-1, None):
                raise AssertionError('accepted a short event buffer')
            if fn(raw, len(raw), out, size, None) != size:
                raise AssertionError(script)
            digest.update(pack('<I', ticks.value) + out.raw)
        if digest.hexdigest() != expected:
            raise AssertionError('speech timing or phoneme stream differs from SMW5')
    for invalid in (b'HV#JX0', b'HV#JX0S', b'HV#JX0B1' + bytes([130]), b'HV#EX0a'):
        if fn(invalid, len(invalid), None, 0, None):
            raise AssertionError(invalid)
    print(len(scripts) + len(controls) + len(holds) + len(limits), 'Japanese script event streams match')

    # Optional original-score check. Only the digest and event count are public.
    trace = os.environ.get('MA5_HV_SCRIPT_TRACE')
    score = os.environ.get('MA5_HV_SCRIPT_SCORE')
    if trace or score:
        if not trace or not score:
            raise ValueError('supply both MA5_HV_SCRIPT_TRACE and MA5_HV_SCRIPT_SCORE')
        data = Path(score).read_bytes()
        if hashlib.sha256(data).hexdigest() != '25fd153ac7ee4dedba5519de5233260e26691a5231db47ec48a6a9fa1b3813f9':
            raise ValueError('expected original 25fd153a')
        # Each Msc script was also triggered in isolation in the original engine.
        digest = hashlib.sha256()
        for index in (*range(13), 14):
            pos = data.index(b'Msc' + bytes([index])) + 4
            raw = data[pos+4:pos+4+int.from_bytes(data[pos:pos+4], 'big')]
            out = C.create_string_buffer(4096)
            size = fn(raw, len(raw), out, len(out), None)
            if not size:
                raise AssertionError(('unsupported script', index))
            digest.update(out.raw[:size])
        if digest.hexdigest() != '2921cf02bbe4114f1727e689415e1a6353e6b5fa9bce1070e9769b5a4d1088d5':
            raise AssertionError('isolated script events differ')
        print('All 14 isolated script streams match')
        expected = []
        for index, duration, repeats in ((10, 34, 8), (5, 54, 3)):
            pos = data.index(b'Msc' + bytes([index])) + 4
            raw = data[pos+4:pos+4+int.from_bytes(data[pos:pos+4], 'big')]
            out = C.create_string_buffer(4096)
            ticks = C.c_uint()
            size = fn(raw, len(raw), out, len(out), C.byref(ticks))
            if not size or ticks.value != duration:
                raise AssertionError(('script timing', index))
            expected.extend([out.raw[:size]] * repeats)
        stream = bytearray()
        count = 0
        for line in Path(trace).read_text().splitlines():
            fields = line.split()
            if len(fields) < 4 or fields[1] != '1006ddde':
                continue
            if int(fields[0]) >= 1200000:
                break
            if len(fields) == 5:
                stream.extend(bytes.fromhex(fields[4]))
            elif stream:
                if count >= len(expected) or stream != expected[count]:
                    raise AssertionError(('script event mismatch', count))
                count += 1
                stream.clear()
        if count != len(expected) or stream:
            raise AssertionError('incomplete speech trace')
        print('Eight X10 and three X5 triggers match')


def check_frequencies(lib, cpu):
    lib.ma5_hv_frequencies.restype = None
    lib.ma5_hv_bend.argtypes = [C.c_int32, C.c_int16]
    cents = (C.c_int32 * 9)()
    frame = (C.c_uint8 * 36)()
    cpu.mem_write(f.SP, pack('<II', f.STOP, f.W + 4))
    for value in range(16384):
        cpu.reg_write(reg.UC_X86_REG_ESP, f.SP)
        cpu.reg_write(reg.UC_X86_REG_ECX, value)
        cpu.reg_write(reg.UC_X86_REG_EDI, f.W)
        cpu.emu_start(0x100af020, f.STOP, count=200)
        if cpu.reg_read(reg.UC_X86_REG_EIP) != f.STOP:
            raise AssertionError('incomplete pitch conversion')
        octave, number = unpack('<II', cpu.mem_read(f.W, 8))
        cents[8] = value
        cents[value % 8] = value
        lib.ma5_hv_frequencies(frame, cents)
        high = (octave << 3) | (number >> 7)
        if frame[33:35] != [64 | high, number & 127]:
            raise AssertionError((value, octave, number, frame[33:35]))
        index = 9 + 3 * (value % 8)
        if value <= 10199 and frame[index:index+2] != [high, number & 127]:
            raise AssertionError(('formant', value))
    rng = Random(583)
    for _ in range(1024):
        bend = rng.randrange(-32768, 32768)
        depth = rng.randrange(-32768, 32768)
        cpu.mem_write(0x101c87ac, pack('<h', depth))
        cpu.reg_write(reg.UC_X86_REG_EBP, bend)
        cpu.emu_start(0x100b05a1, 0x100b05f7, count=60)
        result = C.c_int32(cpu.reg_read(reg.UC_X86_REG_EAX)).value
        if cpu.reg_read(reg.UC_X86_REG_EIP) != 0x100b05f7 or lib.ma5_hv_bend(bend, depth) != result:
            raise AssertionError(('bend', bend, depth, result))
    print('16384 SMW5 pitch conversions and 1024 bend checks passed')
    trace = os.environ.get('MA5_HV_PITCH_TRACE')
    if not trace:
        return
    pitches = []
    row = None
    count = complete = noise = 0
    for line in Path(trace).read_text().splitlines():
        tick, pc, *data = line.split()
        if pc == '100b0192':
            if row is not None or len(data[0]) != 264:
                raise AssertionError(('invalid formant record', tick))
            row = Formants.from_buffer_copy(bytes.fromhex(data[0]) + bytes(4))
        elif pc == '100b0435' or pc == '100b0695':
            pitches.append(int(data[0]))
        elif pc == '100b05a1':
            base, bend, depth, shift, offset = map(int, data)
            adjusted = base + lib.ma5_hv_bend(bend, depth) + shift + offset
        elif pc == '100b060e' and adjusted != int(data[0]):
            raise AssertionError(('bend sum', tick))
        elif pc == '100c946e':
            raw = bytes.fromhex(data[0])
            if len(raw) == 1 and not pitches:
                continue
            noisy = len(pitches) == 8 and len(raw) >= 28 and raw[27 if len(raw) == 28 else 35] == 4
            if len(raw) not in (28, 36, 37) or (len(pitches) != 9 and not noisy):
                raise AssertionError(('incomplete frame', tick, pitches))
            start = 8 if len(raw) == 28 else 0
            if row is not None:
                row.fundamental = 0 if noisy else pitches[8]
                if not lib.ma5_hv_frame(frame, C.byref(row)):
                    raise AssertionError(('invalid contour', tick))
                complete += 1
                row = None
            else:
                # Legacy pitch-only traces omit source rows and level controls.
                frame[start:] = raw[:36-start]
                cents[:] = pitches + ([0] if noisy else [])
                lib.ma5_hv_frequencies(frame, cents)
                if noisy:
                    frame[33:35] = [64, 0]
            if bytes(frame[start:]) != raw[:36-start]:
                raise AssertionError(('register frame', tick, bytes(frame[start:]).hex(), raw.hex()))
            noise += noisy
            pitches.clear()
            count += 1
    if not count or pitches or row is not None or complete not in (0, count):
        raise AssertionError('empty or truncated pitch capture')
    print(count, 'speech frames match,', complete, 'from source rows,', noise, 'noise')


class Formants(C.Structure):
    _fields_ = [('row', C.c_uint8 * 26), ('adjacent', C.c_uint8 * 26),
                ('waves', C.c_uint8 * 8), ('tune', C.c_int16 * 8),
                ('gain', C.c_int16 * 8), ('pitch_mod', C.c_int16 * 8),
                ('level_mod', C.c_int8 * 8), ('blend', C.c_uint8),
                ('attenuation', C.c_uint8), ('bypass', C.c_uint8),
                ('level0', C.c_int16), ('level1', C.c_int16),
                ('elapsed', C.c_uint32), ('span', C.c_uint32),
                ('fundamental', C.c_int32)]


def check_formants(lib, cpu):
    rng = Random(584)
    w = cpu.mem_write
    if C.sizeof(Formants) != 136 or Formants.fundamental.offset != 132:
        raise AssertionError('unexpected formant ABI')
    output = (C.c_uint8 * 36)()
    for case in range(1024):
        v = Formants()
        v.row[:] = [rng.randrange(128) for _ in range(26)]
        v.adjacent[:] = [rng.randrange(128) for _ in range(26)]
        if case & 1:
            v.row[:2] = (127, 127)
        v.waves[:] = [rng.randrange(32) for _ in range(8)]
        v.gain[:] = [rng.randint(-60, 60) for _ in range(8)]
        v.tune[:] = [rng.randint(-5000, 5000) for _ in range(8)]
        v.pitch_mod[:] = [rng.randint(-400, 400) for _ in range(8)]
        v.level_mod[:] = [rng.randint(-30, 30) for _ in range(8)]
        v.gain[case % 8] = -32768
        v.row[2 + 3*((case+1) % 8)] = 127
        v.blend = (0, 4, 8)[case % 3]
        v.attenuation = rng.randrange(128)
        v.bypass = (case >> 2) & 1
        v.level0, v.level1 = rng.randint(-150, 100), rng.randint(-150, 100)
        v.span = rng.randrange(128)
        v.elapsed = rng.randint(0, v.span)
        v.fundamental = rng.randrange(16384)
        if not lib.ma5_hv_frame(output, C.byref(v)):
            raise AssertionError('formant frame rejected')
        w(f.W, bytes(v.row) + bytes(v.adjacent))
        w(0x101c8814, pack('<I', f.W))
        w(0x101c881c, bytes(v.tune) + bytes(v.gain) + bytes(v.waves))
        w(0x101c88cd, bytes([1])*16)
        w(0x101c88e0, pack('<16I', *[f.W+100+i for i in range(8)],
                            *[f.W+120+2*i for i in range(8)]))
        w(f.W+100, bytes(v.level_mod))
        w(f.W+120, bytes(v.pitch_mod))
        w(0x101c7cd0, pack('<4I', 0, 0, 0, 0))
        w(0x101c870c, pack('<I', 5 if v.blend == 8 else 8))
        w(0x101c8849, bytes([v.bypass]))
        w(0x101c87a1, bytes([0]))
        w(0x101c7cea, pack('<BBIhxxIh', v.attenuation, 2, 0, v.level0,
                           v.span, v.level1))
        w(f.SP, bytes(80))
        w(f.SP+0x1c, pack('<II', v.elapsed, f.W+26 if v.blend else 0))
        w(f.S, bytes([255])*36)
        for key, value in [('ESP', f.SP), ('EDI', 0), ('ESI', f.S), ('EBX', 2)]:
            cpu.reg_write(getattr(reg, 'UC_X86_REG_'+key), value)
        w(f.SP+0x3c, pack('<I', f.S))
        # Noise bypasses the voiced fundamental calculation entirely.
        stop = 0x100b06d1 if case & 1 else 0x100b04e8
        size = 36 if case & 1 else 33
        cpu.emu_start(0x100b011f, stop, count=5000)
        expected = bytes(cpu.mem_read(f.S, size))
        if cpu.reg_read(reg.UC_X86_REG_EIP) != stop or bytes(output[:size]) != expected:
            raise AssertionError((case, expected.hex(), bytes(output[:size]).hex()))
    print('1024 eight-formant register frames match SMW5')


def check_schedule(lib, cpu):
    cursor_type = C.c_uint32 * 4
    selection_type = C.c_uint32 * 3
    rng = Random(585)
    w = cpu.mem_write
    def pair(value):
        return bytes((value >> 7, value & 127))

    for i in range(1024):
        duration = rng.choice([1, 4, 5, 6, 7, 8, 128, 129, 256, rng.randrange(1, 400)])
        tick = rng.randrange(duration)
        count = rng.randrange(1, 512)
        stride = rng.randint(1, 4)
        row = rng.randrange(count+stride)
        record = bytes(2) + pair(count) + bytes(6)
        other = pair(i % 2) + pair(10) + pair(i % 10) + bytes(4)
        cursor = cursor_type(tick, row, stride, duration)
        result = selection_type()
        if not lib.ma5_hv_schedule(cursor, record, other, result):
            raise AssertionError('valid schedule rejected')
        w(f.SP, bytes(96))
        w(0x101c7ccc, pack('<4I', tick, tick, row, stride))
        w(0x101c870c, pack('<4I', duration, 2, 10, 256))
        w(0x101c8804, pack('<I', f.S))
        w(0x101c880a, pack('<H', count))
        w(0x101c8814, pack('<I', f.W))
        w(f.S, pack('<I', f.W))
        w(f.W+256, other)
        for key, value in [('ESP', f.SP), ('EAX', tick), ('ECX', 0), ('EDI', 0)]:
            cpu.reg_write(getattr(reg, 'UC_X86_REG_'+key), value)
        cpu.emu_start(0x100affb2, 0x100b00b6, count=256)
        index = cpu.reg_read(reg.UC_X86_REG_EDI)
        adjacent, = unpack('<I', cpu.mem_read(f.SP - 8 + 0x20, 4))
        predicted = f.W + 256 + 10 + 26*result[1] if result[2] else 0
        if (cpu.reg_read(reg.UC_X86_REG_EIP) != 0x100b00b6 or index != result[0]
                or predicted != adjacent or cursor[1] != index + stride):
            raise AssertionError((i, duration, tick, count, row, stride, index, list(result), adjacent))
    print('1024 SMW5 row and transition selections match')

    # Exercise scheduling and register generation together on bounded records.
    frame = (C.c_uint8 * 36)()
    reference = (C.c_uint8 * 36)()
    controls = Formants()
    controls.fundamental = 4900
    for length in (1, 4, 5, 6, 8, 14):
        cursor = cursor_type(0, 0, 1, length)
        record = pair(1) + pair(8) + bytes(6) + rng.randbytes(8*26)
        other = pair(0) + pair(6) + pair(3) + bytes(4) + rng.randbytes(6*26)
        for step in range(length):
            before = cursor_type(*cursor)
            selection = selection_type()
            if not lib.ma5_hv_schedule(before, record, other, selection):
                raise AssertionError('single step rejected')
            start = 10 + 26*selection[0]
            controls.row[:] = record[start:start+26]
            controls.blend = selection[2]
            controls.adjacent[:] = other[88:114]
            if not lib.ma5_hv_frame(reference, C.byref(controls)):
                raise AssertionError('reference frame rejected')
            saved = list(cursor)
            if lib.ma5_hv_next_frame(cursor, C.byref(controls), record, start+25,
                                     other, len(other), frame) or list(cursor) != saved:
                raise AssertionError('truncated row consumed')
            if selection[2] and lib.ma5_hv_next_frame(cursor, C.byref(controls), record,
                                                      len(record), other, 113, frame):
                raise AssertionError('truncated adjacent row accepted')
            controls.row[:] = controls.adjacent[:] = bytes(26)
            if not lib.ma5_hv_next_frame(cursor, C.byref(controls), record, len(record),
                                         other, len(other), frame):
                raise AssertionError('complete frame rejected')
            if list(cursor) != list(before) or bytes(frame) != bytes(reference):
                raise AssertionError(('scheduled frame', length, step))
        if lib.ma5_hv_next_frame(cursor, C.byref(controls), record, len(record),
                                 other, len(other), frame):
            raise AssertionError('expired schedule accepted')

    path = os.environ.get('MA5_HV_PITCH_TRACE')
    if not path or not Path(path).with_name('rows.txt').exists():
        return
    events = iter(line.split() for line in Path(path).read_text().splitlines()
                  if ' 100b0192 ' in line)
    cursor = None
    linked_offset = None
    checked = 0
    for line in Path(path).with_name('rows.txt').read_text().splitlines():
        fields = line.split()
        time, _, tick, source, stride, length, entries, current, following = map(int, fields[:9])
        header, next_header = map(bytes.fromhex, fields[9:11])
        index, adjacent, base = map(int, fields[11:])
        stamp, _, data = next(events)
        if int(stamp) != time:
            raise AssertionError('row and pitch timestamps differ')
        if not base:
            cursor = None
            linked_offset = None
            continue
        if not tick:
            cursor = cursor_type()
            if not lib.ma5_hv_begin(cursor, header, length, stride, current == linked_offset):
                raise AssertionError(('initial row', time))
        if cursor is None:
            raise AssertionError('missing initial speech frame')
        if list(cursor) != [tick, source, stride, length]:
            raise AssertionError(('cursor', time, list(cursor), fields))
        other = next_header if entries == 2 and current and following else None
        result = selection_type()
        if not lib.ma5_hv_schedule(cursor, header, other, result):
            raise AssertionError(('row selection', time))
        offset = following + 10 + 26*result[1] if result[2] else 0
        if (index, adjacent, bytes.fromhex(data)[116]) != (result[0], offset, result[2]):
            raise AssertionError(('row index or blend', time, list(result)))
        linked_offset = following if other else None
        checked += 1
    if not checked or next(events, None) is not None:
        raise AssertionError('incomplete row trace')
    print(checked, 'consecutive row positions and blend weights match')


def speech_bank(cpu, address):
    data = bytes(cpu.mem_read(address, 24))
    size = 8 + sum((v & 127) << shift for v, shift in zip(data[4:8], (21, 14, 7, 0)))
    if data[:4] != b'HVTD' or size not in (37148, 37798):
        raise ValueError('unexpected Japanese speech bank')
    return bytes(cpu.mem_read(address, size))


def check_lookup(lib, cpu):
    lib.ma5_hv_lookup.argtypes = [C.c_char_p, C.c_size_t, C.c_char_p, C.c_size_t,
                                  C.POINTER(C.c_uint32)]
    w = cpu.mem_write
    offsets = (C.c_uint32 * 2)()
    tests = 0
    for address in (0x10110470, 0x10119590):
        bank = speech_bank(cpu, address)
        w(0x101c8804, pack('<I', f.S))
        w(f.S, pack('<I8xI2xH4xI', address, len(bank), 22, 2220))
        names = [bank[i:i+10].split(b'\0')[0] for i in range(134, 2220, 14)]
        for name in names:
            for token in (name, name + b'a', name + b'N\\'):
                w(0x101c871c, bytes([len(token)]) + token)
                w(0x101c8714, bytes(8))
                w(f.SP, pack('<I', f.STOP))
                cpu.reg_write(reg.UC_X86_REG_ESP, f.SP)
                cpu.emu_start(0x100af910, 0x100af9df, count=5000)
                if cpu.reg_read(reg.UC_X86_REG_EIP) != 0x100af9df:
                    raise AssertionError('lookup did not finish')
                expected = unpack('<II', cpu.mem_read(0x101c8714, 8))
                count = lib.ma5_hv_lookup(bank, len(bank), token, len(token), offsets)
                if not count or tuple(offsets) != expected:
                    raise AssertionError((hex(address), token, expected, list(offsets)))
                tests += 1
        for size in (0, 23, 24, 2219, len(bank)-1):
            if lib.ma5_hv_lookup(bank, size, b'a', 1, offsets):
                raise AssertionError('truncated bank accepted')
        for pos in (25, 144):
            invalid = bytearray(bank)
            invalid[pos:pos+4] = bytes([127])*4
            if lib.ma5_hv_lookup(bytes(invalid), len(bank), names[0], len(names[0]), offsets):
                raise AssertionError('out-of-bounds bank reference accepted')
    print(tests, 'SMW5 phoneme lookups match across both Japanese banks')


def script_frames(lib, path):
    # Private isolated probes trigger one numbered Msc script at a time.
    import re
    data = Path(path).read_bytes()
    chunks = []
    for match in re.finditer(rb'Msc[\x00-\x7f]', data):
        pos = match.end()
        raw = data[pos+4:pos+4+int.from_bytes(data[pos:pos+4], 'big')]
        if raw.startswith(b'HV#J'):
            chunks.append(raw)
    if not chunks:
        raise ValueError('no Japanese script probes')
    for raw in chunks:
        out = C.create_string_buffer(4096)
        size = lib.ma5_hv_script(raw, len(raw), out, len(out), None)
        if not size:
            raise ValueError('unsupported script probe')
        stream = out.raw[:size]
        phase = 0
        pos = 0
        while pos < size:
            if stream[pos] >= 128:
                pos += 1
            command = stream[pos+1]
            if command in (0xb0, 0xff):
                pos += 4 if command == 0xb0 else 3
                continue
            if command != 0x90:
                raise ValueError('unexpected phoneme event')
            pitch, velocity = stream[pos+2:pos+4]
            duration = stream[pos+4]
            if duration >= 128:
                pos += 1
                duration = (duration & 127)*128 + stream[pos+4]
            token = stream[pos+8:pos+8+stream[pos+7]]
            for tick in range(duration):
                curves = stream[pos+8+len(token):pos+6+stream[pos+5]]
                yield token, tick, duration, pitch, velocity, phase, curves
                phase += 1
            pos += 6 + stream[pos+5]


def check_voice_controls(lib, cpu):
    # HVD modulation selectors are independent of the speech banks.
    level = unpack('<384b', cpu.mem_read(0x10123308, 384))
    tuning = unpack('<384h', cpu.mem_read(0x10123488, 768))
    body = bytearray(46)
    voice = Formants()
    for selector in range(256):
        body[38:46] = bytes([selector])*8
        group = (selector >> 6)*4
        for phase in range(24):
            if not lib.ma5_hv_profile(C.byref(voice), bytes(body), phase):
                raise AssertionError('valid modulation selector rejected')
            pm = tuning[(group + (selector & 3))*24 + phase] if selector & 4 else 0
            am = level[(group + ((selector >> 3) & 3))*24 + phase] if selector & 32 else 0
            if list(voice.pitch_mod) != [pm]*8 or list(voice.level_mod) != [am]*8:
                raise AssertionError(('modulation', selector, phase, pm, am))
    for wave in (15, 23, 31, 32):
        body[27] = wave
        if lib.ma5_hv_profile(C.byref(voice), bytes(body), 0):
            raise AssertionError('reserved waveform accepted')
    print('6144 modulation selector and phase combinations match')


def check_bank_frames(lib, cpu):
    path = os.environ.get('MA5_HV_PITCH_TRACE')
    if not path or not Path(path).with_name('phones.txt').exists():
        return
    path = Path(path)
    probe = os.environ.get('MA5_HV_PROBES')
    compiled = script_frames(lib, probe) if probe else None
    if compiled:
        data = Path(probe).read_bytes()
        pos = data.index(b'HVD' + bytes([0])) + 8
        body = data[pos+2:pos+48]
        variation = (C.c_int16 * 128).from_buffer_copy(cpu.mem_read(0x10122fe0, 256))
    banks = {addr: speech_bank(cpu, addr) for addr in (0x10110470, 0x10119590)}
    rows = iter(path.with_name('rows.txt').read_text().splitlines())
    names = iter(path.with_name('phones.txt').read_text().splitlines())
    selected = (C.c_uint32 * 2)()
    frame = (C.c_uint8 * 36)()
    cursor = None
    controls = None
    link = None
    count = 0
    for line in path.read_text().splitlines():
        stamp, pc, *data = line.split()
        if pc == '100b0192':
            if controls is not None:
                raise AssertionError('overlapping speech rows')
            time, address, token = next(names).split()
            fields = next(rows).split()
            if stamp != time or time != fields[0]:
                raise AssertionError('unaligned speech trace')
            if compiled is not None:
                if len(body) != 46 or body[0] not in (0, 1):
                    raise ValueError('expected Japanese HVD voice')
                if int(address, 16) != (0x10110470, 0x10119590)[body[0]]:
                    raise AssertionError('unexpected bank selection')
            bank = banks[int(address, 16)]
            if compiled is not None:
                phones, tick, duration, pitch, velocity, phase, curves = next(compiled)
                if (phones, tick, duration) != (bytes.fromhex(token), int(fields[2]), int(fields[5])):
                    raise AssertionError(('compiled timing or token', time, phones, tick, duration))
            else:
                phones, tick, duration = bytes.fromhex(token), int(fields[2]), int(fields[5])
            found = lib.ma5_hv_lookup(bank, len(bank), phones, len(phones), selected)
            current, following = selected
            if not found or current != int(fields[7]) or (found == 2 and following != int(fields[8])):
                raise AssertionError(('phoneme offset', time, phones))
            if compiled is None and not tick:
                cursor = (C.c_uint32 * 4)()
                if not lib.ma5_hv_begin(cursor, bank[current:current+10],
                                        duration, int(fields[4]), link == (address, current)):
                    raise AssertionError(('start', time))
            link = (address, following)
            # Ignore both captured source rows and the recorded blend weight.
            if compiled is not None:
                if phase == 0:
                    speech = (C.c_uint32 * 7)()
                controls = True
                if not lib.ma5_hv_speak(speech, bank, len(bank), body, variation,
                                        phones, len(phones), curves, len(curves),
                                        tick, duration, pitch, velocity, frame):
                    raise AssertionError(('speech frame rejected', stamp))
            else:
                controls = Formants.from_buffer_copy(bytes.fromhex(data[0]) + bytes(4))
                controls.row[:] = controls.adjacent[:] = bytes(26)
                controls.blend = 0
        elif pc == '100b0695' and compiled is None:
            controls.fundamental = int(data[0])
        elif pc == '100c946e' and len(data[0]) > 2:
            raw = bytes.fromhex(data[0])
            if controls is None or (compiled is None and cursor is None) or len(raw) not in (28, 36, 37):
                raise AssertionError(('missing speech input', stamp))
            other = bank[following:] if following else None
            if compiled is None and not lib.ma5_hv_next_frame(cursor, C.byref(controls), bank[current:],
                                         len(bank)-current, other, len(other or b''), frame):
                raise AssertionError(('frame rejected', stamp))
            if bytes(frame[8 if len(raw) == 28 else 0:]) != raw[:36]:
                raise AssertionError(('bank frame mismatch', stamp, phones, bytes(frame).hex(),raw.hex()))
            count += 1
            controls = None
    if not count or controls is not None or next(rows, None) or next(names, None):
        raise AssertionError('bank frame trace incomplete')
    print(count, 'register updates match from local banks and',
          'compiled script probes' if compiled is not None else 'captured phoneme names')


def check_commands(lib):
    f.load('dll/9bd7a8e24f9f/M5_EmuSmw5.dll')
    cpu = f.cpu
    check_lookup(lib, cpu)
    check_voice_controls(lib, cpu)
    check_bank_frames(lib, cpu)
    check_schedule(lib, cpu)
    check_formants(lib, cpu)
    check_frequencies(lib, cpu)
    cpu.mem_write(0x103820f8, pack('<I', f.S))
    rng = Random(579)
    out = C.create_string_buffer(39)
    for n in range(512):
        length = (1, 28, 36, 37)[n % 4]
        channel = (n // 4) % 17
        if channel == 16:
            channel = 127
        indicators = (n // 68) % 4
        raw = bytes(rng.randrange(128) for _ in range(length))
        cpu.mem_write(f.S + 0x53c, bytes((indicators, channel)))
        cpu.mem_write(f.W, b'\0\0' + raw)
        for key, value in (('ESP', f.SP), ('EAX', length), ('ESI', f.W), ('EDI', f.W + 2)):
            cpu.reg_write(getattr(reg, 'UC_X86_REG_' + key), value)
        cpu.emu_start(0x100c946e, 0x100c9556, count=256)
        if cpu.reg_read(reg.UC_X86_REG_EIP) != 0x100c9556:
            raise AssertionError('SMW5 did not reach port dispatch')
        expected = bytes(cpu.mem_read(f.W, length + 2))
        size = lib.ma5_hv_command(out, raw, length, indicators, channel)
        if out.raw[:size] != expected:
            raise AssertionError((n, raw.hex(), out.raw[:size].hex(), expected.hex()))
    print('512 SMW5 speech packet checks passed')


def main(path):
    lib = C.CDLL(str(Path(path).resolve()))
    for name in ('channel', 'gain', 'excitation', 'mix', 'decode', 'init48', 'port_init'):
        getattr(lib, 'ma5_hv_' + name).restype = None
    check_scripts(lib)
    check_commands(lib)
    f.load('dll/f2702720d017/M5_EmuHw.dll')
    cpu = f.cpu
    write = cpu.mem_write
    s, sp, slot, out = f.S, f.SP, f.S + 0x1804, f.W + 0x5000
    v = Voice()
    rng = Random(572)
    waves = (C.POINTER(C.c_int16) * 32)()
    addresses = list(unpack('<32I', cpu.mem_read(0x10038500, 128)))
    for i, addr in enumerate(addresses):
        if not addr:
            addr = addresses[i] = s + (i - 15) * 256
            write(addr, rng.randbytes(2048))
        waves[i] = (C.c_int16 * 1024).from_buffer_copy(cpu.mem_read(addr, 2048))
    p = Patch()
    for directory in sys.argv[2:]:
        if (Path(directory) / 'hv_blocks.bin').exists():
            replay_blocks(Path(directory), lib, waves)
            replay_ports(Path(directory), lib, waves)
        replay(Path(directory), lib, waves, addresses)

    def check_setup():
        assert lib.ma5_hv_setup(C.byref(v), C.byref(p), waves)
        assert (v.duration, v.decay) == (read(slot + 0xec), read(slot + 0xc8))
        assert (v.pending, v.noisy) == tuple(cpu.mem_read(slot + k, 1)[0] for k in (0xbd, 0xc3))
        assert list(v.latched) == [read(slot + 0xf8), read(slot + 0xfc)]
        for i, o in enumerate(v.osc):
            addr, step, phase, gain = unpack('<IIIi', cpu.mem_read(slot + 48 + i*16, 16))
            assert C.addressof(o.wave.contents) == C.addressof(waves[addresses.index(addr)].contents)
            assert (step, phase, gain) == (o.step, o.phase, o.gain), (i, step, phase, gain)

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
        lib.ma5_hv_channel(C.byref(v), level, left, right, mute, center)
        p.data[:] = rng.randbytes(48)
        for i in range(8):
            p.data[2*i+1] = rng.randrange(2)
            p.data[16+4*i] = (n + i) % 128
            p.data[17+4*i] &= 7
        p.pending, p.noisy, p.bypass = rng.randrange(2), (n >> 3) & 1, bypass
        p.frequency, p.shift = rng.randrange(65536), rng.randrange(12)
        p.pitch, p.rate = rng.randrange(131073), rng.choice([44100, 48000, 24000])
        p.decay[:] = [rng.randrange(2**30 + 1) for _ in range(2)]
        write(slot, bytes(p.data))
        write(slot + 0xbc, pack('<BxBxHB', p.pending, p.shift, p.frequency, p.noisy))
        write(slot + 0xd8, pack('<I', p.pitch))
        write(s + 0x1928, pack('<I', p.rate))
        write(s + 0x1934, pack('<I', out + 256))
        write(out + 256, pack('<I', p.decay[1]))
        write(out + 432, pack('<I', p.decay[0]))
        run(0x63d0, f.STOP)
        check_setup()
        run(0x6ddc, 0x6e28)
        lib.ma5_hv_gain(C.byref(v), bus, bypass)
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
        run(0x7240, f.STOP)
        assert lib.ma5_hv_envelope(C.byref(v), release, 8) == setup
        if setup:
            check_setup()
        assert (v.stage, v.age, v.level) == tuple(read(slot + k) for k in (0xe4, 0xe8, 0xf4)), n
        assert v.reset == cpu.mem_read(slot + 0xb6, 1)[0]
        assert all(o.phase == read(slot + 56 + 16*i) for i, o in enumerate(v.osc)), n
        next_noise = rng.randrange(2)
        write(slot + 0xc2, bytes([next_noise]))
        write(sp, pack('<4I', f.STOP, out, out+4, 0))
        refresh = lib.ma5_hv_refresh(C.byref(v), next_noise)
        run(0x6b48, 0x6b83)
        assert refresh == (next_noise == v.noisy == 1)
        assert (v.stage, v.age) == (read(slot + 0xe4), read(slot + 0xe8))
    print('4096 HV gain, excitation, stereo, phase and envelope checks passed')


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Run with assertions enabled')
    main(sys.argv[1])
