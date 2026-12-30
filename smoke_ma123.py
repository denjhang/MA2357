"""Standalone release checks for the unified MA123 CLI. No external bank or music."""
from binascii import crc_hqx
from hashlib import sha256
from pathlib import Path
from struct import pack
import argparse
import subprocess
import tempfile
import wave

if not __debug__:
    raise RuntimeError("Run without -O so every comparison is enforced")


def chunk(tag, data):
    return tag + pack(">I", len(data)) + data


def document(kind, tag, body):
    contents = chunk(b"CNTI", bytes([0, kind, 0, 0, 0])) + chunk(tag, body)
    b = chunk(b"MMMD", contents + bytes(2))[:-2]
    return b + pack(">H", crc_hqx(b, 0xffff) ^ 0xffff)


def fixtures():
    # A single legacy MA1 tone with two sustaining operators. These are
    # synthetic parameters, independent of any external preset bank.
    hdr = bytes([0, 0, 2, 2, 0, 0])
    ops = pack(">4H", 0x2803, 0xc3f0, 0x2803, 0xc000)
    patch = bytes.fromhex("ff f0 13 43 02 00 00 00 01") + ops + bytes(4) + b"\xf7"
    note = bytes([0, 0x29, 25, 25, 0, 0, 0])
    ma1 = document(0, b"MTR\0", hdr + chunk(b"Mtsu", patch) + chunk(b"Mtsq", note))
    # The one-note HPS octave probe from smoke.py with VMA octave 1.
    patch = bytes.fromhex("ff f0 12 43 03 00 00 00 60 01 21 53 f2 14 00 12 64 e3 00 00 f7")
    note = bytes.fromhex("00 00 31 00 00 00 30 00 00 00 3a 40 19 00 32 02 "
                         "00 36 04 05 ff 00 00 00 00 00")
    hps = document(0, b"MTR\1", hdr + chunk(b"Mtsu", patch) + chunk(b"Mtsq", note))
    # A single Phrase pulse, gate 3, total duration four 20 ms ticks.
    phrase = document(0xf0, b"MMMG", b"\x01\x14" + chunk(b"SEQU", b"\0\x11\x03\x04\xff\0"))
    return [(1, "ma1", ma1), (2, "music", hps), (3, "music", hps),
            (2, "phrase", phrase), (3, "phrase", phrase)]


# Stable Windows x64 regression digests. The MA1 digest checks the local
# model, not a recording from an MA1 chip.
EXPECTED = {
    (1, "ma1"): (4800, "da17ee011bb0d2305d42c24cbab2b50a3c5fab0e2d48a421c7326f1535b74f09"),
    (2, "music"): (5292, "d533ce5618a60206b921c7a6dec8cbf9cc4f7b6e6ca6997457f7cf551cc7d244"),
    (3, "music"): (5760, "9a6429a13b7b235d09553e12358778bc377422992f8bab5189a224401d1104c6"),
    (2, "phrase"): (3528, "101f8bb1fc755c0949f8afd3ce1c4362c2f46e8f6807fcca56e2a2bc93ba68f1"),
    (3, "phrase"): (3840, "8bb4134d1e9a4fb9097e1cc21cc94f05fe89e6b13f8fdb897d4eb76cedb3d201"),
}


def check(exe, folder, model, route, blob):
    frames, expected = EXPECTED[model, route]
    rate = 44100 if model == 2 else 48000
    channels = 1 if model == 1 else 2
    src = folder / f"test {route} {model}.mmf"
    dst = src.with_suffix(".wav")
    src.write_bytes(blob)

    def run(*args, data=b"", code=0):
        proc = subprocess.run([exe, f"--ma{model}", *args], cwd=folder, input=data,
                              capture_output=True, timeout=20)
        assert proc.returncode == code, (model, route, args, proc.returncode, proc.stderr[:240])
        return proc

    probe = run("--check", src)
    pipe = run("--pcm", "-", data=blob)
    assert probe.stdout == pipe.stderr and not probe.stderr and not dst.exists()
    fields = dict(item.split("=", 1) for item in probe.stdout.decode("ascii").split())
    for k, v in dict(status="audio", model=model, route=route, unchecked=0, rendered=1,
                     rate=rate, channels=channels, frames=frames, notes=1,
                     skipped=0, ssc_fallback=0).items():
        assert fields[k] == str(v), (model, route, k, fields[k], v)
    assert int(fields["peak"]) > 0 and len(pipe.stdout) == frames * channels * 2
    run(src, dst)
    wav = dst.read_bytes()
    assert sha256(wav).hexdigest() == expected, (model, route, "WAV digest")
    with wave.open(str(dst), "rb") as audio:
        assert audio.getparams()[:4] == (channels, 2, rate, frames)
        assert audio.readframes(frames) == pipe.stdout and not audio.readframes(1)
    # Use different existing bytes so a silent overwrite cannot pass.
    marker = b"existing output"
    dst.write_bytes(marker)
    run(src, dst, code=1)
    assert dst.read_bytes() == marker
    run(src, src, code=1)
    assert src.read_bytes() == blob
    if route == "phrase":
        corrupt = blob[:-1] + bytes([blob[-1] ^ 1])
        bad = run("--pcm", "-", data=corrupt, code=1)
        assert not bad.stdout and b"status=reject " in bad.stderr
    print(f"MA{model} {route} OK ({frames} frames)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=Path(__file__).resolve().parent / "native/ma123.exe")
    exe = parser.parse_args().exe.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="ma123_smoke_") as temp:
        for case in fixtures():
            check(exe, Path(temp), *case)
    print("Unified MA123 smoke checks passed")


if __name__ == "__main__":
    main()
