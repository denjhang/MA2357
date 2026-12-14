"""Aggregate a running or completed MA5 audit by device, including shared tracks."""

import argparse
import csv
from collections import defaultdict
from pathlib import Path

root = Path("archive_test")
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("source", type=Path)
parser.add_argument("--loads", nargs="+", type=Path,
                    help="Optional x86 load audit CSV files, including partial results")
args = parser.parse_args()
source = args.source


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as fp:
        yield from csv.DictReader(fp)


all_keys = {r["sha256"] for r in read(root / "score57.csv") if r["format"] != "3"}
results = {}
for row in read(source):
    key = row["sha"]
    if key in results or key not in all_keys:
        raise ValueError(f"Duplicate or unexpected render {key}")
    if row["ok"] not in ("0", "1") or not row["status"].isdigit():
        raise ValueError(f"Incomplete render {key}")
    results[key] = row
loads = {}
for path in args.loads or []:
    for row in read(path):
        key = row["sha"]
        if key in loads or key not in all_keys:
            raise ValueError(f"Duplicate or unexpected load {key}")
        try:
            loads[key] = int(row["load"])
        except ValueError:
            if row["load"] not in ("timeout", "host-error"):
                raise
            loads[key] = None
devices = defaultdict(set)
for r in read(root / "catalog.csv"):
    if r["sha256"] in all_keys:
        devices[r["device"]].add(r["sha256"])
issues = "clipped skipped fallback unhandled filter_patches steals".split()


def stats(keys):
    rows = [results[k] for k in keys if k in results]
    codes = [loads[k] for k in keys if k in loads]
    return [
        len(keys),
        len(rows),
        sum(r["status"] == "0" for r in rows),
        sum(r["status"] != "0" for r in rows),
        sum(r["status"] == "0" and r["peak"] == "0" for r in rows),
        sum(r["ok"] == "1" for r in rows),
        *[sum(int(r.get(f) or 0) > 0 for r in rows) for f in issues],
        len(codes),
        sum(c is not None and c > 0 for c in codes),
        sum(c is not None and c <= 0 for c in codes),
        sum(c is None for c in codes),
    ]


out = source.with_name(source.stem + "_devices.csv")
with out.open("w", newline="", encoding="utf-8-sig") as fp:
    w = csv.writer(fp)
    w.writerow(["device", "candidates", "tested", "rendered", "failed",
                "silent", "audible", *issues, "load_probes", "accepted",
                "rejected", "host_errors"])
    w.writerow(["ALL UNIQUE", *stats(all_keys)])
    for device, keys in sorted(devices.items()):
        w.writerow([device, *stats(keys)])
print(
    "Unique",
    stats(all_keys),
    "devices",
    sum(bool(keys & results.keys()) for keys in devices.values()),
)
