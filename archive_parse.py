"""Run parse-only coverage once per distinct MMMD hash."""
import csv
import ctypes as C
import hashlib
from pathlib import Path
import sys

if len(sys.argv) != 5:
    sys.exit("usage: python archive_parse.py ARCHIVE_ROOT INVENTORY.csv LIBRARY OUTPUT.csv")
root = (Path(sys.argv[1]) / "retro_tones").resolve()
lib = C.CDLL(str(Path(sys.argv[3]).resolve()))
probe = lib.smaf_parse_check
probe.argtypes = [C.c_char_p, C.c_size_t, C.POINTER(C.c_uint32)]
probe.restype = C.c_int
seen = {}
with Path(sys.argv[2]).open(encoding="utf-8-sig", newline="") as src, \
        Path(sys.argv[4]).open("x", encoding="utf-8-sig", newline="") as dst:
    w = csv.writer(dst)
    w.writerow("path sha256 cnti tracks status events duration_ms skipped".split())
    for row in csv.DictReader(src):
        if row["signature"] != "MMMD":
            continue
        key = row["sha256"]
        if key not in seen:
            path = (root / row["path"]).resolve()
            if not path.is_relative_to(root):
                raise ValueError(path)
            data = path.read_bytes()
            if hashlib.sha256(data).hexdigest() != key:
                raise ValueError("archive changed: " + str(path))
            info = (C.c_uint32 * 3)()
            ok = probe(data, len(data), info)
            seen[key] = ("parsed", *info) if ok else ("rejected", "", "", "")
            if len(seen) % 5000 == 0:
                dst.flush()
                print(len(seen), flush=True)
        w.writerow([row["path"], key, row["cnti_or_melo"], row["tracks"], *seen[key]])
print(len(seen), "distinct MMMD inputs")
