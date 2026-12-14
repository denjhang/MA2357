"""Stratified MA5 preview checks on the local archive57 cache."""

import csv, random, subprocess, tempfile, concurrent.futures, re
from pathlib import Path

root = Path("archive_test")
scores = {
    r["sha256"]: r
    for r in csv.DictReader(open(root / "score57.csv"))
    if r["format"] == "2" and r["rc"] == "0" and r["crc"] == "1"
}
groups = {}
seen = set()
for r in csv.DictReader(open(root / "catalog.csv", encoding="utf-8-sig")):
    k = r["sha256"]
    if k not in scores or k in seen:
        continue
    seen.add(k)
    s = scores[k]
    if not 5000 <= int(s["ms"]) <= 60000:
        continue
    dev = "/".join(r["path"].replace(chr(92), "/").split("/")[:2])
    groups.setdefault((dev, s["stream"]), []).append(k)
rng = random.Random(2357)
cases = {}
for (dev, stream), keys in sorted(groups.items()):
    for key in keys:
        if (
            key[:8]
            in "b5af6d88 9d04ea95 8d66c6ec de5ccbd7 e6583214 73d3150f 55ab9ea2".split()
        ):
            cases[key] = dev
for stream in ("0", "1"):
    pool = [(dev, keys) for (dev, s), keys in sorted(groups.items()) if s == stream]
    rng.shuffle(pool)
    for dev, keys in pool[:48]:
        cases[rng.choice(keys)] = dev


def run(k):
    with tempfile.TemporaryDirectory() as folder:
        wav = Path(folder) / "out.wav"
        p = subprocess.run(
            ["native/ma57render.exe", root / "57" / (k + ".mmf"), wav],
            capture_output=True,
            timeout=240,
        )
        fields = dict(re.findall(r"(\w+)=(\d+)", p.stdout.decode()))
        ok = p.returncode == 0 and wav.stat().st_size == 44 + 192 * int(scores[k]["ms"])
        return dict(sha=k, device=cases[k], ok=int(ok), **fields)


with open(
    root / "ma5_sample.csv", "w", newline="", encoding="utf-8"
) as fp, concurrent.futures.ThreadPoolExecutor(4) as pool:
    w = csv.DictWriter(
        fp,
        "sha device ok crc frames fm wt fallback skipped steals unhandled filter_patches stream_blocks peak clipped streams inactive_streams".split(),
    )
    w.writeheader()
    for r in pool.map(run, cases):
        w.writerow(r)
        fp.flush()
with open(root / "ma5_sample.csv", encoding="utf-8") as fp:
    results = list(csv.DictReader(fp))
print(len(cases), len(set(cases.values())))
print(
    {
        k: sum(int(r[k] or 0) > 0 for r in results)
        for k in ("ok", "clipped", "skipped", "fallback", "unhandled", "filter_patches")
    }
)
assert results and all(r["ok"] == "1" for r in results)
