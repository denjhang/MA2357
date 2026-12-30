"""Check Mobile velocity quantization and immediate and scheduled note-offs."""
import csv
from hashlib import sha256
from pathlib import Path
import subprocess as sp
import sys
import tempfile


def chunk(tag, data):
    return tag + len(data).to_bytes(4, "big") + data


def drum_setup(program=None):
    # Custom drum 60 from the smoke test kit, bank 125, program 2.
    voice = bytes.fromhex("43 79 06 7f 01 7d 00 02 3c 01 23 3a 18 38 00 00 70 70 00 00 00 00 00 00 20 0b 60 1c 01 f7")
    if program is not None:
        # Bank 124 uses the same WT payload as a melodic program.
        voice = voice[:5] + bytes([124, 0, program, 0]) + voice[9:]
    return chunk(b"Mtsu", bytes.fromhex("f0 06 43 79 06 7f 7f f7")
                  + bytes([240, len(voice)]) + voice)


def song(velocity, gate, retrigger, wt, overlap=False):
    # A new note between the two releases makes the scheduled release audible.
    note_on = 153 if wt else 144
    setup = seq = b""
    if wt:
        setup = drum_setup()
        seq = bytes.fromhex("00 f0 07 43 79 06 7f 00 60 f7 00 b9 00 7d 00 b9 20 00 00 c9 02")
    seq += bytes([0, note_on, 60, 100, 90])
    if overlap:
        seq += bytes([4, note_on, 60, 100, 78])
    seq += bytes([8 if overlap else 12, note_on, 60, velocity, gate])
    if retrigger:
        seq += bytes([8, note_on, 60, 100, 60])
    seq += bytes([100, 255, 47, 0])
    track = bytes([2, 0, 2, 2]) + bytes(16) + setup + chunk(b"Mtsq", seq)
    info = chunk(b"CNTI", bytes([0, 0x32, 1, 0, 0]))
    return chunk(b"MMMD", info + chunk(b"MTR"+bytes([5]), track) + bytes(2))


def verify(renderer, model, velocity, gate, retrigger, wt, overlap=False):
    flags = ["--ma3"] if model == 3 else []
    with tempfile.TemporaryDirectory() as folder:
        d = Path(folder)
        src, wav, state = d/"s.mmf", d/"out.wav", d/"state.bin"
        src.write_bytes(song(velocity, gate, retrigger, wt, overlap))
        sp.run([renderer, *flags, src, wav, wav.with_suffix(".txt"), state],
               check=True, capture_output=True)
        ref = sp.check_output([sys.executable, "score_oracle.py", *flags, src, d/"ref", wav, state])
        queue = [(int(ms), int(msg)) for ms,msg in
                 (line.split() for line in (d/"refscore_queue.txt").read_text().splitlines())
                 if int(msg) & 240 in (128,144)]
        expected = [(0,0x713c90)]
        if overlap:
            expected.extend([(16,0x713c90), (328,0x3c80)])
        if gate:
            expected.extend([(48,0x103c90 if velocity == 2 else 0x3c90), (48+4*gate,0x3c80)])
        if retrigger:
            expected.extend([(80,0x713c90), (320,0x3c80)])
        expected.append((360,0x3c80))
        if wt:
            expected = [(ms, msg+9) for ms,msg in expected]
        assert queue == sorted(expected), queue
        frames = int(ref.split(b"waveOut MATCH ")[1].split()[0])
        return [model, "WT" if wt else "FM", velocity, gate, int(retrigger), int(overlap), frames,
                sha256(src.read_bytes()).hexdigest(), sha256(wav.read_bytes()).hexdigest()]


if __name__ == "__main__":
    from audit_functions import IMAGES
    if not __debug__:
        raise SystemExit("Assertions required")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["model", "engine", "velocity", "gate", "retrigger", "overlap", "frames", "input_sha256", "wav_sha256"])
    for model in (2, 3):
        path, digest = IMAGES[f"MA{model}"]
        assert sha256(Path(path).read_bytes()).hexdigest() == digest
        for v, g, r in [(0, 30, False), (1, 30, False), (2, 30, False),
                        (0, 0, False), (0, 30, True)]:
            for wt in (False, True):
                writer.writerow(verify(sys.argv[1], model, v, g, r, wt))
        for wt in (False, True):
            writer.writerow(verify(sys.argv[1], model, 0, 30, False, wt, True))
