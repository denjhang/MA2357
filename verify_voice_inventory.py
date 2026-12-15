"""Recheck VOICES.md against tables.inc and optional local reference trees."""

import argparse
import hashlib
import math
import re
import struct
from collections import Counter
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def array(text, name):
    body = text.split(name + "[] = {", 1)[1].split("}", 1)[0]
    return [int(n, 0) for n in re.findall(r"-?0x[0-9a-fA-F]+|-?\d+", body)]


def melody_rows():
    doc = Path(__file__).with_name("VOICES.md").read_text(encoding="utf8")
    table = doc.split("### 旋律程序表", 1)[1].split("## 内置音色与波形 ROM", 1)[0]
    rows = [line.strip("| ").split(" | ") for line in table.splitlines()
            if re.match(r"^\| [0-9]+ \|", line)]
    require(len(rows) == 128 and all(len(row) == 6 and row[0] == str(i)
                                     for i, row in enumerate(rows)), "documented PCs")
    return rows


def check_sample_regions(rom, root):
    starts = (0x301C, 0x2A4E, 0x31F2, 0x38D6, 0x3B42, 0x4CAE, 0x41C0,
              0xD4B4, 0xDC74, 0xCBF2, 0xDF52, 0xE240, 0xD17E, 0xE686,
              0xE81A, 0xE9E4, 0xEB92, 0xEF8C, 0xF790, 0xFB84, 0xFD76,
              0xF55C, 0x560E, 0x637E, 0x74AA, 0x8646, 0x95B6, 0xA814, 0xBBCA)
    segments = [rom[a:min(b for b in starts + (len(rom),) if b > a)] for a in starts]
    for name, revisions, count in (
        ("ma2syn.dll", ["c263ad87b1f9"], 7),
        ("ma3smwemu.dll", ["fe23024433ab"], 7),
        ("M5_EmuHw.dll", ["665c88dffb84", "953a01844c11", "f2702720d017"], 7),
        ("M7_EmuHw.dll", ["9943a62862e2", "d1aec3bbc9bb"], 29),
    ):
        for revision in revisions:
            path = root / revision / name
            if not path.exists():
                print("Skipped missing", path)
                continue
            data = path.read_bytes()
            hits = [i for i, segment in enumerate(segments) if segment in data]
            require(hits == list(range(count)), f"{path}: segments {hits}")
            require(data.find(rom) == (0x20F0E0 if count == 29 else -1), str(path))
            print(revision, name, count, "matching sample regions")


def check_tables(dm, dll_root):
    text = (Path(__file__).parent / "native/tables.inc").read_text(encoding="utf8")
    melody = bytes(array(text, "t_melody"))
    presets = [melody[i:i+81] for i in range(0, len(melody), 81)]
    for pc, row in enumerate(melody_rows()):
        require(row[3] == str(presets[pc][4]), f"MA2 ALG PC {pc}")
    types = array(text, "t_perctype")
    wt = bytes(array(text, "t_percwt"))
    require(len(set(presets)) == len(presets) == 128, "melody records")
    require(Counter(p[4] for p in presets) == {0: 110, 1: 18}, "melody algorithms")
    require(Counter(types) == {0: 40, 1: 21, 255: 67}, "drum types")
    require([k for k, t in enumerate(types) if t != 255] == list(range(24, 85)), "key range")
    drums = array(text, "t_percussion")
    require(Counter(drums[k*81+4] for k, t in enumerate(types) if t == 0)
            == {0: 34, 1: 6}, "drum algorithms")
    print("Melody 128 (110 ALG0, 18 ALG1), drums 40 FM, 21 WT, 67 empty")
    rom = array(text, "t_rom")
    require(len(rom) == 32768, "wave ROM size")
    require([i for i in range(32) if not any(rom[i*1024:(i+1)*1024])]
            == [15, 23, 31], "wave RAM locations")
    print("MULT", array(text, "t_mul"), "FB", array(text, "t_fb"))
    for name, rate in (("t_speed", 44100), ("t_speed3", 48000)):
        print(name, "Hz", [round(v * rate / 2**32, 4) for v in array(text, name)])
    for name, unity, scale, base in (("t_pm", 2**20, 1200, 2), ("t_am", 2**15, 20, 10)):
        table = array(text, name)
        require(len(table) == 16384, name)
        for depth in range(4):
            row = table[4096*depth:4096*(depth+1)]
            print(name, depth, [round(scale * math.log(v / unity, base), 3)
                                for v in (min(row), max(row))])
    if dll_root:
        import pefile
        for filename, bases in (
            ("c263ad87b1f9/ma2syn.dll", (0xAA528, 0xACDA8, 0x4BFB0, 0x4BEB0,
                                         0xA2FE8, 0xA31C0, 0xA3790, 0xA3E74,
                                         0xA40E0, 0xA4760, 0xA50C0)),
            ("fe23024433ab/ma3smwemu.dll", (0x9F550, 0xA1DD0, 0x41250, 0x41150,
                                            0x98288, 0x98460, 0x98A30, 0x99114,
                                            0x99380, 0x99A00, 0x9A360)),
        ):
            raw = (dll_root / filename).read_bytes()
            require(hashlib.sha256(raw).hexdigest().startswith(filename[:12]), filename)
            image = pefile.PE(data=raw, fast_load=True).get_memory_mapped_image()
            blocks = [melody, bytes(array(text, "t_percussion")), wt,
                      bytes(types + array(text, "t_percnote"))]
            blocks += [bytes(array(text, f"t_drum{i}")) for i in range(7)]
            for address, block in zip(bases, blocks):
                require(image[address:address+len(block)] == block, f"{filename} {address:x}")
            print(filename, "11 mapped blocks match")
    keys = {i for i, kind in enumerate(types) if kind == 1}
    if dm:
        for folder in ("libymf825_ma3", "libymf825_ma5"):
            rom64 = (dm / folder / "voice/rom_wave_source.bin").read_bytes()
            require(hashlib.sha256(rom64).hexdigest() ==
                    "9de9d99125ad7d37234301bdb953b886475ce4586cf45f2c97be2a347aac6904",
                    f"{folder} ROM revision")
        if dll_root:
            check_sample_regions(rom64, dll_root)
        source = dm / "libymf825_ma3/src/wave_drum.cpp"
        other = source.read_text(encoding="utf8")
        raw = other.split("PRESET_RAW[", 1)[1].split("};", 1)[0]
        records = [bytes(int(n, 16) for n in re.findall(r"0x([\da-fA-F]+)", row))
                   for row in re.findall(r"\{([^{}]+)\}", raw)]
        require(len(records) == len(keys) and {r[0] for r in records} == keys, "drum keys")
        pan_diff = {}
        for r in records:
            k = r[0]
            w = wt[k*40:(k+1)*40]
            require(len(r) == 17 and r[16] == w[32], f"wave ID at {k}")
            require(struct.unpack_from(">HH", r, 12) == struct.unpack_from("<II", w, 24),
                    f"loop/end at {k}")
            require(r[3] & 1 == w[2], f"pan enable at {k}")
            if r[3] >> 3 != w[0]:
                pan_diff[k] = (r[3] >> 3, w[0])
            env = (r[5] >> 4, r[6] >> 4, r[6] & 15, r[7] >> 4, r[7] & 15, r[8] >> 2)
            require(env == tuple(w[9:15]), f"envelope at {k}")
            hz = int.from_bytes(r[1:3], "big")
            require(hz * 65536 // 48000 == int.from_bytes(w[36:40], "little"), f"rate at {k}")
        print("PAN differences, key -> (DMPlayer, MA2357)", pan_diff)
        require(pan_diff == {49: (21, 11)}, "review changed PAN differences")
    for i in range(7):
        data = bytes(array(text, f"t_drum{i}"))
        mapped = sorted(k for k in keys if wt[k*40+32] == 128+i)
        print("ROM", i, "bytes", len(data), "keys", mapped)
        if dm:
            ref = bytes(array(other, f"ROM_ADPCM_{i}"))
            offset = (0x301C, 0x2A4E, 0x31F2, 0x38D6, 0x3B42, 0x4CAE, 0x41C0)[i]
            require(rom64[offset:offset+len(ref)] == ref, f"ROM offset {offset:x}")
            require(data.startswith(ref) and len(data)-len(ref) == (64 if i == 6 else 0),
                    f"DMPlayer ROM {i}")
    if dm:
        print("21 drum mappings, loop/end, envelope, rates and seven ROM prefixes match")


def check_editor(path):
    import pefile
    pe = pefile.PE(str(path))
    labels = {}
    for resource in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if resource.id != 6:
            continue
        for block in resource.directory.entries:
            if block.id not in (83, 84, 85):
                continue
            for lang in block.directory.entries:
                addr = lang.data.struct.OffsetToData
                for i in range(16):
                    length = pe.get_word_at_rva(addr) * 2
                    addr += 2
                    rid = (block.id - 1) * 16 + i
                    if 1321 <= rid <= 1350 and length:
                        labels[rid] = pe.get_data(addr, length).decode("utf-16le")
                    addr += length
    require(set(labels) == set(range(1321, 1351)) - {1323}, "MA7 editor string IDs")
    doc = Path(__file__).with_name("VOICES.md").read_text(encoding="utf8")
    for rid, label in labels.items():
        require(f"| {rid} | {label} |" in doc, f"editor label {rid}")
    print("29 MA7 editor labels match (resource IDs only, not wave ID assignments)")


def check_banks(root):
    hv = []
    for mode in ("16", "32"):
        keys = set()
        melodies = {}
        algorithms = Counter()
        for suffix in (mode, mode + "U"):
            a = (root / f"DefMA3_{suffix}.vm3").read_bytes()
            b = (root / f"DefMA5_{suffix}.vm5").read_bytes()
            require(a[:4] == b"FMM3" and b[:4] == b"VOM5", suffix)
            end = int.from_bytes(b[4:8], "big") + 8
            require(end == len(a) and a[4:8] == b[4:8] and end <= len(b), suffix)
            counts, alg = Counter(), Counter()
            i = 8
            while i < end:
                length = int.from_bytes(b[i+17:i+19], "big")
                j = i + 19 + length
                require(length in (21, 36) and j <= end, f"{suffix} offset {i}")
                require(a[i+3:i+8] == b[i+19:i+24] and a[i+24:j] == b[i+24:j],
                        f"VM3/VM5 voice mismatch at {suffix} offset {i}")
                msb, lsb, pc, note, kind = b[i+19:i+24]
                if msb == 124:
                    name = b[i+2:i+17].strip(b"\0 ").decode("ascii")
                    melodies[lsb, pc] = (name, b[i+24:j])
                if msb == 125:
                    wt_keys = (31, 33, 35, 36, 38, 40, 41, 42, 43, 44, 45,
                               46, 47, 48, 49, 50, 51, 52, 55, 57, 59)
                    require(kind == int(pc != 1 and note in wt_keys), "drum routing")
                require(msb in (124, 125) and (kind, length) in ((0, 36), (1, 21)), suffix)
                keys.add((msb, lsb, pc) if msb == 124 else (msb, pc, note))
                counts[msb, kind] += 1
                if kind == 0:
                    alg[b[i+26] & 7] += 1
                else:
                    require(128 <= b[j-1] <= 134, "WT sample ID")
                i = j
            expected = (1152, 464, 168) if suffix.endswith("U") else (256, 195, 42)
            require((counts[124, 0], counts[125, 0], counts[125, 1]) == expected
                    and not counts[124, 1], "bank counts")
            algorithms.update(alg)
            tag, size = struct.unpack_from(">4sI", b, end)
            require(end + 8 + size == len(b), "trailing chunk length")
            print(suffix, dict(counts), "ALG", dict(sorted(alg.items())), tag, size)
            if suffix.endswith("U"):
                require(tag == b"HVM5" and size == 1280 * 65, "HVM5")
                block = b[end+8:]
                hv.append(block)
                records = [block[i:i+65] for i in range(0, size, 65)]
                require(all(tuple(r[:2]) == divmod(i, 128) for i, r in enumerate(records)),
                        "HV group/index")
                require(len({r[2:] for r in records}) == 1, "HV slot contents differ")
            else:
                require(tag == b"WVM5" and size == 20, "WVM5")
        require(len(keys) == 2277, "factory addresses")
        distinct = len({params for _, params in melodies.values()})
        require(distinct == (256 if mode == "16" else 146), "unique FM parameters")
        changed = 0
        for pc, row in enumerate(melody_rows()):
            name, base = melodies[0, pc]
            other, alt = melodies[10, pc]
            require(name == other == row[2], f"program name {mode}/{pc}")
            require(all(melodies[l, pc] == (name, base) for l in range(1, 10)),
                    f"LSB 1-9 {mode}/{pc}")
            changed += base != alt
            pair = f"{base[2] & 7} / {alt[2] & 7}"
            if mode == "32" and base != alt:
                pair += " ★"
            require(row[4 if mode == "16" else 5] == pair, f"ALG {mode}/{pc}")
        require(changed == (128 if mode == "16" else 18), "LSB 10 changes")
        print(mode, distinct, "distinct melodies,", changed, "LSB 10 changes")
        expected = [326, 0, 30, 285, 105, 1178, 31, 112] if mode == "16" else [1843, 224] + [0]*6
        require([algorithms[i] for i in range(8)] == expected, "bank algorithms")
    require(hv[0] == hv[1], "HVM5 variants differ")
    print("Both pairs have 2277 addresses. Both HVM5 blocks have 1280 identical templates.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ma2play", type=Path, help="local DMPlayer ma2play directory")
    parser.add_argument("--banks", type=Path, help="directory with eight DefMA3/DefMA5 files")
    parser.add_argument("--dll-root", type=Path, help="optional local DLL archive, requires pefile")
    parser.add_argument("--editor", type=Path, help="local MA7VoiceEdit.DLL, requires pefile")
    args = parser.parse_args()
    check_tables(args.ma2play, args.dll_root)
    if args.banks:
        check_banks(args.banks)
    if args.editor:
        check_editor(args.editor)
