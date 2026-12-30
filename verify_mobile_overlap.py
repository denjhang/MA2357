"""Compare mixed FM/WT note order with the Mobile x86 playback queue."""
import csv
from hashlib import sha256
from itertools import product
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from verify_mobile_zero import chunk, drum_setup


def case(first_wt, zero, early, third):
    seq = bytes.fromhex("00 f0 07 43 79 06 7f 00 60 f7")
    queue = []
    gates = [16, 75] if early else [90, 30]
    if third:
        gates.append(52)
    for i, gate in enumerate(gates):
        wt = first_wt if i % 2 == 0 else not first_wt
        # Select drum kit 2 or melodic program 0 on the same channel.
        seq += bytes([4 if i else 0, 176, 0, 125 if wt else 0, 0, 176, 32, 0,
                      0, 192, 2 if wt else 0, 0, 144, 60, 100, gate])
        queue.extend([(16*i, 0x713c90), (16*i+4*gate, 0x3c80)])
    if zero:
        seq += bytes([4, 144, 60, 0, 10])
        now = 16*len(gates)
        queue.extend([(now, 0x3c90), (now+40, 0x3c80)])
    seq += bytes([100, 255, 47, 0])
    track = bytes([2, 0, 2, 2]) + bytes(16) + drum_setup() + chunk(b"Mtsq", seq)
    info = chunk(b"CNTI", bytes([0, 50, 1, 0, 0]))
    return chunk(b"MMMD", info + chunk(b"MTR"+bytes([5]), track) + bytes(2)), sorted(queue)


def steal_case(wt, match, limit):
    seq = bytes.fromhex("00 f0 07 43 79 06 7f 00 60 f7")
    queue = []
    now = 0
    # Fill one engine, start a note on the other, then force a steal.
    for wave, count, note in [(wt, limit, 60), (not wt, 1, 60 if match else 59), (wt, 1, 60)]:
        seq += bytes([0, 176, 0, 125 if wave else 0, 0, 176, 32, 0, 0, 192, 2 if wave else 0])
        for j in range(count):
            key = note if wave or not j else 60+j
            seq += bytes([1, 144, key, 100, 75])
            now += 4
            queue.extend([(now, 0x710090 + key*256), (now+300, 0x80 + key*256)])
    seq += bytes([100, 255, 47, 0])
    track = bytes([2, 0, 2, 2]) + bytes(16) + drum_setup() + chunk(b"Mtsq", seq)
    info = chunk(b"CNTI", bytes([0, 50, 1, 0, 0]))
    return chunk(b"MMMD", info + chunk(b"MTR"+bytes([5]), track) + bytes(2)), sorted(queue)


def mono_case(connected, count):
    # Leave one or two slots free. A legato change must not consume a slot.
    seq = bytes.fromhex("00 b5 7e 01")
    queue = []
    for i in range(count):
        key = 45+i
        seq += bytes([1, 144, key, 100, 75])
        queue.extend([(4*i+4, 0x710090+key*256), (4*i+304, 0x80+key*256)])
    seq += bytes([1, 149, 60, 100, 64])
    now = 4*count+4
    queue.extend([(now, 0x713c95), (now+256, 0x3c85)])
    if connected:
        seq += bytes([1, 149, 63, 100, 30])
        now += 4
        queue.extend([(now, 0x713f95), (now+120, 0x3f85)])
    seq += bytes([1, 144, 72, 100, 40, 100, 255, 47, 0])
    queue.extend([(now+4, 0x714890), (now+164, 0x4880)])
    track = bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq)
    info = chunk(b"CNTI", bytes([0, 50, 1, 0, 0]))
    return chunk(b"MMMD", info + chunk(b"MTR"+bytes([5]), track) + bytes(2)), sorted(queue)


def page_case(drum, program, lsb):
    # Encode matching declarations and requests, including invalid pages.
    data, expected = patch_case(drum, program, lsb, 60)
    old = drum_setup() if drum else drum_setup(2)
    offset = old.index(bytes.fromhex("43 79 06 7f 01")) + 6
    setup = old[:offset] + bytes([lsb, program]) + old[offset+2:]
    return data.replace(old, setup), expected


def patch_case(drum, program, lsb, key):
    # Each score defines just one custom slot. Change one selector at a
    # time to exercise both the selected voice and the factory fallback.
    seq = bytes([0, 176, 0, 124+drum, 0, 176, 32, lsb,
                 0, 192, program, 0, 144, key, 100, 24, 52, 255, 47, 0])
    setup = drum_setup() if drum else drum_setup(2)
    track = bytes([2, 0, 2, 2]) + bytes(16) + setup + chunk(b"Mtsq", seq)
    info = chunk(b"CNTI", bytes([0, 50, 1, 0, 0]))
    data = chunk(b"MMMD", info + chunk(b"MTR"+bytes([5]), track) + bytes(2))
    return data, [(0, 0x710090 + key*256), (96, 0x80 + key*256)]


def bank_case(channel, msb, lsb):
    key = 48
    seq = bytes([0, 176+channel, 0, msb, 0, 176+channel, 32, lsb,
                 0, 192+channel, 0, 0, 144+channel, key, 100, 24, 52, 255, 47, 0])
    track = bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq)
    info = chunk(b"CNTI", bytes([0, 50, 1, 0, 0]))
    data = chunk(b"MMMD", info + chunk(b"MTR"+bytes([5]), track) + bytes(2))
    return data, [(0, 0x710090 + channel + key*256), (96, 0x80 + channel + key*256)]


def melodic_case(program, key):
    seq = bytes([0, 176, 0, 124, 0, 176, 32, 0, 0, 192, program,
                 0, 144, key, 100, 24, 52, 255, 47, 0])
    track = bytes([2, 0, 2, 2]) + bytes(16) + drum_setup(program) + chunk(b"Mtsq", seq)
    info = chunk(b"CNTI", bytes([0, 50, 1, 0, 0]))
    data = chunk(b"MMMD", info + chunk(b"MTR"+bytes([5]), track) + bytes(2))
    return data, [(0, 0x710090 + key*256), (96, 0x80 + key*256)]


def verify(renderer, model, *params, generate=case):
    flags = ["--ma3"] if model == 3 else []
    with TemporaryDirectory() as folder:
        d = Path(folder)
        src, wav, state = d/"s.mmf", d/"a.wav", d/"s.bin"
        data, expected = generate(*params)
        src.write_bytes(data)
        subprocess.run([renderer, *flags, src, wav, wav.with_suffix(".txt"), state],
                       check=True, capture_output=True)
        ref = subprocess.check_output([sys.executable, "score_oracle.py", *flags,
                                       src, d/"ref", wav, state])
        queue = [(int(ms), int(msg)) for ms, msg in
                 (line.split() for line in (d/"refscore_queue.txt").read_text().splitlines())
                 if int(msg) & 240 in (128, 144)]
        assert queue == expected, (model, params, queue, expected)
        frames = int(ref.split(b"waveOut MATCH ")[1].split()[0])
        return [model, *params, frames, sha256(data).hexdigest(), sha256(wav.read_bytes()).hexdigest()]


if __name__ == "__main__":
    from audit_functions import IMAGES
    if not __debug__:
        raise SystemExit("Assertions required")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("renderer")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--steal", action="store_true")
    group.add_argument("--mono", action="store_true")
    group.add_argument("--melodic", action="store_true")
    group.add_argument("--bank", action="store_true")
    group.add_argument("--patch", action="store_true")
    group.add_argument("--page", action="store_true")
    args = parser.parse_args()
    if args.page:
        fields, generate = ["drum", "program", "lsb"], page_case
        cases = [(0,2,9), (0,2,10), (0,2,127), (1,9,0), (1,10,0), (1,2,1)]
    elif args.patch:
        fields, generate = ["drum", "program", "lsb", "key"], patch_case
        cases = [(drum, pc, lsb, key) for drum in (0, 1)
                 for pc, lsb, key in ((2,0,60), (3,0,60), (2,1,60), (2,0,61))]
    elif args.bank:
        fields, generate = ["channel", "msb", "lsb"], bank_case
        cases = [(ch, a, b) for ch in (9, 0) for a,b in
                 ((124,0), (0,0), (0,1), (125,0), (126,1), (124,127), (125,127))]
    elif args.melodic:
        fields, generate = ["program", "key"], melodic_case
        cases = [(pc, 48) for pc in (0, *range(115, 128))]
    elif args.mono:
        fields, generate = ["connected", "count"], mono_case
        cases = list(product((0, 1), (14, 15)))
    elif args.steal:
        fields, generate = ["wt", "match", "limit"], steal_case
        cases = [(wt, match, (8 if wt else 16) + extra)
                 for wt, match, extra in product(range(2), repeat=3)]
    else:
        fields, generate = ["first_wt", "zero", "early", "third"], case
        cases = list(product(range(2), repeat=4))
    writer.writerow(["model", *fields, "frames", "input_sha256", "wav_sha256"])
    for model in (2, 3):
        path, digest = IMAGES[f"MA{model}"]
        assert sha256(Path(path).read_bytes()).hexdigest() == digest
        for params in cases:
            writer.writerow(verify(args.renderer, model, *params, generate=generate))
