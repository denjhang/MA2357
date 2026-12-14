"""Aggregate a running or completed MA5 audit by device, including shared tracks."""

import csv, sys
from collections import defaultdict
from pathlib import Path

root = Path("archive_test")
source = Path(sys.argv[1])


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as fp:
        yield from csv.DictReader(fp)


results = {r["sha"]: r for r in read(source) if r.get("ok")}
all_keys = {r["sha256"] for r in read(root / "score57.csv") if r["format"] != "3"}
devices = defaultdict(set)
for r in read(root / "catalog.csv"):
    if r["sha256"] in all_keys:
        devices[r["device"]].add(r["sha256"])
issues = "clipped skipped fallback unhandled filter_patches steals".split()


def stats(keys):
    rows = [results[k] for k in keys if k in results]
    return [
        len(keys),
        len(rows),
        sum(r["ok"] == "1" for r in rows),
        sum(r["ok"] != "1" for r in rows),
        *[sum(int(r.get(f) or 0) > 0 for r in rows) for f in issues],
    ]


out = source.with_name(source.stem + "_devices.csv")
with out.open("w", newline="", encoding="utf-8-sig") as fp:
    w = csv.writer(fp)
    w.writerow(["device", "candidates", "tested", "rendered", "failed", *issues])
    w.writerow(["ALL UNIQUE", *stats(all_keys)])
    for device, keys in sorted(devices.items()):
        w.writerow([device, *stats(keys)])
print(
    "Unique",
    stats(all_keys),
    "devices",
    sum(bool(keys & results.keys()) for keys in devices.values()),
)
