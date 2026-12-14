"""Build the optional local libma5u reference host in a fresh private directory."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import wave


def replace_once(text, anchor, replacement):
    if text.count(anchor) != 1:
        raise ValueError("Unrecognized libma5u version at " + anchor)
    return text.replace(anchor, replacement)


def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def build(src, dest, library):
    dest.mkdir(parents=True, exist_ok=False)
    for name, prefix in [
        ("M5_EmuHw.dll", "f2702720d017"),
        ("M5_EmuSmw5.dll", "9bd7a8e24f9f"),
        ("m5_snapshot.bin", "be38049856d0"),
    ]:
        path = src / name
        h = digest(path)
        if not h.startswith(prefix):
            raise ValueError("Unexpected reference " + name)
        print(name, h)
        shutil.copyfile(path, dest / name)
    shutil.copyfile(library, dest / "libunicorn.dll")
    shutil.copyfile(library, dest / "unicorn.dll")
    print("libunicorn.dll", digest(library))
    s = (src / "ma5_uni.c").read_text(encoding="utf-8-sig")
    pump = "void ma5u_pump_seq(ma5u_ctx_t *c) {"
    s = replace_once(
        s,
        pump,
        pump + """
    static unsigned batches;
    if (++batches % 100 == 0 && uc_ctl_flush_tb(c->uc) != UC_ERR_OK) abort();
""",
    )
    anchor = "if (reg==0x24"
    s = replace_once(
        s,
        anchor,
        r"""
        static FILE *writes;
        if (!writes) writes=fopen("writes.csv","w");
        if (!writes || fprintf(writes,"%u,%u,%u\n",g_dbg_mmfcb,reg,val)<0) abort();
        """ + anchor,
    )
    (dest / "capture.c").write_text(s, encoding="utf8")
    stubs = (src / "win32_stubs.c").read_text(encoding="utf-8-sig")
    stubs = replace_once(stubs, "uint8_t code[14] = {", "uint8_t code[] = {")
    (dest / "stubs.c").write_text(stubs, encoding="utf8")
    runner = (src / "test_render_u.c").read_text(encoding="utf-8-sig")
    runner = replace_once(runner, "(int)(secs * 48.0)", "(int)(secs * 50.0 + 0.5)")
    (dest / "runner.c").write_text(runner, encoding="utf8")
    subprocess.run(
        [
            "gcc",
            "-O2",
            "-I" + str(src),
            "capture.c",
            "runner.c",
            src / "pe_loader.c",
            "stubs.c",
            src / "seh.c",
            "libunicorn.dll",
            "-o",
            "capture.exe",
        ],
        cwd=dest,
        check=True,
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("unicorn", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("song", type=Path)
    p.add_argument("seconds", type=int, nargs="?", metavar="SECONDS")
    p.add_argument(
        "--match",
        type=Path,
        help="Capture whole 20 ms blocks within this reference-mode WAV duration",
    )
    args = p.parse_args()
    if (args.seconds is None) == (args.match is None):
        p.error("Specify seconds or --match WAV")
    if args.match:
        with wave.open(str(args.match), "rb") as w:
            if w.getframerate() != 48000:
                p.error("Expected a 48 kHz WAV")
            blocks, tail = divmod(w.getnframes(), 960)
            print("Frames outside whole capture blocks", tail)
    else:
        blocks = args.seconds * 50
    if not 1 <= blocks <= 180000:
        p.error("Duration must be 0.02 to 3600 seconds")
    dest = args.output.resolve()
    build(args.source.resolve(), dest, args.unicorn.resolve())
    shutil.copyfile(args.song, dest / "input.mmf")
    with (dest / "capture.log").open("wb") as log:
        subprocess.run(
            [dest / "capture.exe", "input.mmf", str(blocks / 50)],
            cwd=dest,
            stdout=log,
            stderr=log,
            check=True,
            timeout=120 + 60 * (blocks / 50),
        )
    with wave.open(str(dest / "ma5u_test.wav"), "rb") as w:
        n = blocks * 960
        if (w.getframerate(), w.getsampwidth(), w.getnchannels(), w.getnframes()) != (
            48000,
            2,
            2,
            n,
        ) or len(w.readframes(n)) != 4 * n:
            raise ValueError("Incomplete reference capture")
    print("Captured", n, "frames")


if __name__ == "__main__":
    main()
