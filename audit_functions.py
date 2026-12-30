"""Replay x86 audio tests and record only directly exercised entry points."""
import argparse
from collections import Counter
import ctypes
import csv
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import tempfile
from unittest.mock import patch

import capstone
import pefile
import unicorn

# Separate namespaces are essential: all four DLLs have the same image base.
IMAGES = {
    "SSC1": ("references/smaf_20260516/libsmaf/tools/yamaha_converter/yamaha_official/"
             "SSC-MA1-e/SscMA1_121.exe", "d4040587804877f718754fb3e5e865791e281899545a65aa85ae297ae2f741f2"),
    "MA2": ("dll/c263ad87b1f9/ma2syn.dll", "c263ad87b1f97126f1744a16c4fab78570d4c3f0b8088c7278b3461a535dea38"),
    "MA3": ("dll/fe23024433ab/ma3smwemu.dll", "fe23024433abc95e0d94c9df6ec95f093447d30ec47150f3042259b261c779a5"),
    "M5HW": ("dll/f2702720d017/M5_EmuHw.dll", "f2702720d01730b3555d042cd22edd5ff58066b59da8f11241236170f26c4732"),
    "M5SEQ": ("dll/9bd7a8e24f9f/M5_EmuSmw5.dll", "9bd7a8e24f9fb6430b66e3a11d9f55b98549caf0ffeb42a005da851b316eac7b"),
}
# Each row maps an original entry to the C path checked by its suite.
# Several calls may be verified jointly by a subsequent state or PCM check.
ROUTING_FLAGS = (0x11b8, 0x16178, 0x16188, 0x1c448, 0x1c458,
                 0x1a874, 0x1a884, 0x6b28, 0x6b38, 0x75c4, 0x75d4)
MOBILE_CONTROLS = {
    0x23660: "mobile_frequency",
    0x21930: "mobile_event/note insertion", 0x27910: "mobile_program_pitch",
    0x27c20: "mobile_wt_pitch", 0x21ae0: "select_mobile_slot",
    0x22bf0: "mobile_event/modulation", 0x22d00: "mobile_event/volume",
    0x22ee0: "mobile_event/pan", 0x23000: "mobile_event/expression",
    0x23110: "mobile_event/hold", 0x22cc0: "mobile_event/sensitivity",
    0x21c10: "mobile_resolve", 0x22e10: "mobile_bank",
    0x22e80: "mobile_event/bank_msb", 0x22eb0: "mobile_event/bank_lsb",
    0x231e0: "mobile_event/program", 0x234e0: "FM attenuation",
    0x23550: "WT attenuation", 0x218f0: "release lookup",
    0x21990: "release removal", 0x21cc0: "note off",
    0x21e10: "mobile_event/note on and zero velocity release",
}

SOURCES = {
    "verify_mobile_controls": {"MA2": {**MOBILE_CONTROLS, 0x17f30: "mobile_page",
                                       0x18a20: "mobile_stream_key",
                                       0x05b90: "take/be four-byte cursor",
                                       0x15530: "exclusive/ma2_unpack_vma",
                                       0x152d0: "exclusive/unpack_legacy",
                                       0x135d0: "hps_cues",
                                       0x13c10: "sequence/HPS and ATR timing",
                                       0x13df0: "atr_var",
                                       0x13b10: "atr_cue_read",
                                       0x13810: "atr_cue_bounds",
                                       0x13840: "audio_parts_read/ATR directory",
                                       0x13320: "score_parts_read/HPS and Mobile",
                                       0x13550: "score_unit",
                                       0x12d10: "sample_chunk/Mtsp context",
                                       0x15860: "mobile_track/Mwa slot acceptance",
                                       0x18dd0: "original stream deadline removal",
                                       0x18b50: "mobile_stream/single and paired",
                                       0x16f70: "compare_time/gate insertion order"},
                               "MA3": {**{a-0x7db0: name for a,name in MOBILE_CONTROLS.items()},
                                       0x0f9e0: "mobile_page",
                                       0x104d0: "mobile_stream_key",
                                       0x0a9a0: "take/be four-byte cursor",
                                       0x0cfe0: "exclusive/ma2_unpack_vma",
                                       0x0cd80: "exclusive/unpack_legacy",
                                       0x0b090: "hps_cues",
                                       0x0b6d0: "sequence/HPS and ATR timing",
                                       0x0b8b0: "atr_var",
                                       0x0b5d0: "atr_cue_read",
                                       0x0b2d0: "atr_cue_bounds",
                                       0x0b300: "audio_parts_read/ATR directory",
                                       0x0ade0: "score_parts_read/HPS and Mobile",
                                       0x0b010: "score_unit",
                                       0x0a7a0: "sample_chunk/Mtsp context",
                                       0x0d310: "mobile_track/Mwa slot acceptance",
                                       0x10880: "original stream deadline removal",
                                       0x10600: "mobile_stream/single and paired",
                                       0x0ea20: "compare_time/gate insertion order"}},
    "verify_readers": {
        "M5HW": {0x16198: "ma5_slot_count/FM"},
        "MA2": {0x13fe0: "read_tree", 0x14180: "read_bit", 0x141e0: "read_tree/leaf",
                0x2c320: "tick/wave and levels", 0x4130: "mobile_setup/seven-bit unpack",
                0x4080: "mobile_setup/sample payload", 0x5a30: "mobile_setup/upload",
                0x1fa80: "ma2_unpack_fm/bank registration",
                0x3830: "ma2_unpack_fm/bank dispatch", 0x3890: "ma2_unpack_fm/FM packet",
                0x3980: "ma2_unpack_fm/pack round trip", 0x292a0: "ma2_unpack_fm/unpack round trip",
                0x3a10: "ma2_unpack_fm/message", 0x28e40: "ma2_unpack_fm/event",
                0x288f0: "ma2_unpack_fm/SysEx", 0x146e0: "byte", 0x14790: "byte/valid seven-bit",
                0x14850: "mobile_vlq", 0x14930: "take/final byte"},
        "MA3": {0xba90: "read_tree", 0xbc30: "read_bit", 0xbc90: "read_tree/leaf",
                0x24560: "tick/wave and levels", 0xc190: "byte", 0xc240: "byte/valid seven-bit",
                0xc300: "mobile_vlq", 0xc3e0: "take/final byte"},
        "M5SEQ": {0xd8780: "get", 0xd87b0: "vlq/MA5 sequence"},
    },
    "verify_family": {"M5HW": {
        0x18fb8: "ma5_read_lane/mono", 0x19e5c: "ma5_read_lane/left",
        0x19cd4: "ma5_read_lane/right", 0x1bce4: "ma5_read_stream"}},
    "verify_operators": {
        "MA2": {0x299a0: "envelope", 0x2a4d0: "oscillator/plain", 0x2a660: "oscillator/modulated"},
        "MA3": {0x21bf0: "envelope", 0x22720: "oscillator/plain", 0x228b0: "oscillator/modulated"},
        "M5HW": {0xbf50: "sample/MA5 plain", 0x11998: "sample/MA5 modulated"},
    },
    "verify_ma1_mmf": {"SSC1": {0x29b0: "ma1_ssc_lookup"}},
    "verify_ma23_stream": {
        "MA2": {0x16980: "mobile_sequence/pan command", 0x17700: "mobile_sequence", 0x18000: "mobile_sequence", 0x23220: "mobile_event FM/WT bend",
                0x27f20: "bend_ratio"},
        "MA3": {0xe430: "mobile_sequence/pan command", 0xf1b0: "mobile_sequence", 0xfab0: "mobile_sequence", 0x1b470: "mobile_event FM/WT bend",
                0x20170: "bend_ratio"},
    },
    "verify_ma5_stream": {"M5SEQ": {0xd8850: "stream key-off node", 0xd88e0: "note dispatch", 0xd8ee0: "stream pan"}},
    "verify_ma5_noise": {
        "M5HW": {0x1b1b0: "ma5_noise_sample", 0x177dc: "ma5_filter_voice",
                 0x17948: "ma5_filter_voice/resonance",
                 0x3fec: "ma5_filter_voice/port decode",
                 0x161b8: "ma5_filter_voice/FM record", 0x1c468: "ma5_filter_voice/WT record",
                 0x17974: "ma5_lpf_step", 0x17bac: "ma5_lpf_step/envelope",
                 0x17ce4: "ma5_lpf_step/coefficient", 0x17b88: "random_cutoff",
                 0x1d060: "random_cutoff/seed", 0x4834: "channel gain/pan dispatch and filter latch",
                 0x4354: "ma5_pitch_register",
                 0x429c: "ma5_gain_index/dispatch", 0x42d0: "ma5_pan_indices/dispatch",
                 0x11e8: "ma5_gain_index", 0x122c: "ma5_pan_indices"},
        "M5SEQ": {0xc7b30: "ma5_filter_control/resonance", 0xc7c20: "ma5_filter_control/cutoff"},
    },
    "verify_ma5_mix": {"M5HW": {0x4b04: "ma5_bus_gain",
        0x16160: "ma5_bus_gain/FM pair", 0x1a85c: "ma5_bus_gain/stream pair",
        0x1c430: "ma5_bus_gain/WT pair", 0x6b0c: "ma5_bus_gain/aux 1",
        0x75a8: "ma5_bus_gain/aux 2"} | dict.fromkeys(ROUTING_FLAGS, "routing flags")},
    "verify_ma5_timer": {"M5HW": {
        0x5dc0: "fifo_deadline/period", 0x5e5c: "ma5_fifo_threshold/read",
        0x17bc: "ring occupancy", 0x5df0: "ma5_fifo_threshold", 0x54e4: "ma5_fifo_refill",
        0x5da4: "timer register", 0x5e08: "timer reset and enable",
        0x5e60: "timer period latch", 0x5d08: "ma5_fifo_ms/ma5_fifo_ms5/ma5_fifo_ms10"}},
    "verify_ma5_fm": {"M5HW": dict.fromkeys(
        (0x7834, 0x8a34, 0x9c28, 0xc0d0, 0xde00, 0xf860, 0x11b2c, 0x1387c), "ma5_fm_run")},
    "verify_ma5_wt": {"M5HW": dict.fromkeys(
        (0x1b324, 0x1b5cc, 0x1b820, 0x1ba7c), "ma5_wt_sample")},
    "verify_ma5_wt_control": {"M5HW": {0x1c13c: "ma5_wt_voice/loop and end"} | dict.fromkeys(
        (0x1c308, 0x1c880, 0x1cb30, 0x1cb60, 0x1cba4, 0x1cc84, 0x1ccdc), "ma5_wt_tick")},
    "verify_ma5_gain": {
        "M5HW": {0x36b8: "ma5_gain/FM page", 0x3804: "ma5_gain/WT page",
                 0x16028: "ma5_fm_note/pitch fields", 0x1284: "ma5_gain_head/ma5_gain_next"} | dict.fromkeys((0x15fdc, 0x174e8, 0x1c2cc, 0x1cd94, 0x1a690, 0x1af8c), "ma5_gain"),
        "M5SEQ": {0xc9330: "ma5_level"},
    },
    "verify_ma5_pitch": {"M5SEQ": {0xc4a70: "ma5_wt_pitch_code/ma5_wt_tuned", 0xc4de0: "ma5_level"}},
}


FILTER_TABLE = {0xc7b30: 0x1cc548, 0xc7c20: 0x1cc54c}
FM_INDIRECT = (0x29650, 0x29ad0, 0x29e00, 0x2a800, 0x2ac10, 0x2b020, 0x2b720, 0x2bb30)


def synth(model):
    # Addresses follow verify_native.py and the two offsets in verify_ma3.py.
    ma3 = model == 3
    mix = f"ma{model}_mix"
    entries = {
        0x24ad0 if ma3 else 0x2c890: "tune/key scaling",
        0x25dc0 if ma3 else 0x2db80: "tune/detune and multiplier",
        0x26220 if ma3 else 0x2e000: "tick/FM modulation",
        0x289e0 if ma3 else 0x307f0: "wt_tick/key scaling",
        0x264a0 if ma3 else 0x2e280: "ma2_init",
        0x28280 if ma3 else 0x30070: mix + "/FM",
        0x2bd60 if ma3 else 0x33b70: mix + "/WT",
        0x1090: "ma_adpcm_step",
        0x1180: "pcm_add/interpolate",
        0x14a0: "PCM stop flags",
        0x2ab0: mix + "/PCM",
        0x2ba20 if ma3 else 0x33830: "ma2_drum",
    }
    entries[0x241f0 if ma3 else 0x2bfa0] = f"ma{model}_tick"
    entries.update({
        0x285c0 if ma3 else 0x303b0: f"ma{model}_wt_tick",
        0x28310 if ma3 else 0x30100: "ma2_wt_add",
        0x29c20 if ma3 else 0x31a30: "WT rates",
        0x29d10 if ma3 else 0x31b20: "WT modulated",
        0x24980 if ma3 else 0x2c740: "FM gate",
        0x24a00 if ma3 else 0x2c7c0: "FM vibrato",
        0x25ce0 if ma3 else 0x2daa0: "FM rates",
    })
    for i, addr in enumerate(FM_INDIRECT):
        entries[addr - (0x7db0 if ma3 else 0)] = f"ma2_fm_add/algorithm {i}"
    fm = {0x2e360: "voice", 0x2e720: "pitch", 0x2e760: "pitch", 0x2e790: "volume",
          0x2eec0: "pan", 0x2ff00: "key", 0x2ff30: "key", 0x2ff60: "key",
          0x2ff90: "vibrato", 0x2ffc0: "sustain", 0x30010: "upload"}
    wt = {0x31d60: "voice", 0x31eb0: "pitch", 0x31f60: "pitch", 0x31fa0: "volume",
          0x326c0: "pan", 0x336f0: "key", 0x33730: "key", 0x33770: "key",
          0x337b0: "vibrato", 0x337f0: "sustain"}
    entries.update({a - (0x7df0 if ma3 else 0): "ma2_" + op for a, op in fm.items()})
    entries.update({a - (0x7e10 if ma3 else 0): "ma2_wt_" + op for a, op in wt.items()})
    if not ma3:
        entries.update({0x29330: "ma2_unpack_fm/operator", 0x9370: "ma2_unpack_vma", 0x282b0: "ma2_unpack_fm", 0x28420: "ma2_unpack_wt"})
    return entries


SOURCES["verify_native"] = {"MA2": synth(2)}
SOURCES["verify_ma3"] = {"MA3": synth(3)}


def worker(suite, dest, trace=None):
    """Each suite runs in its own process because some tests rebind the CPU."""
    targets = {}
    for key, entries in SOURCES[suite].items():
        file, digest = IMAGES[key]
        data = Path(file).read_bytes()
        if sha256(data).hexdigest() != digest:
            raise ValueError(file)
        pe = pefile.PE(data=data, fast_load=True)
        image = pe.get_memory_mapped_image()
        for rva, name in entries.items():
            va = pe.OPTIONAL_HEADER.ImageBase + rva
            if key == "M5SEQ" and rva in FILTER_TABLE:
                ptr = FILTER_TABLE[rva]
                if int.from_bytes(image[ptr:ptr+4], "little") != va:
                    raise ValueError((key, rva, "filter dispatch table mismatch"))
            if va in targets:
                raise ValueError(f"ambiguous entry {va:x}")
            targets[va] = key, rva, name, image[rva:rva+16]

    # A trace contains addresses and hashes only. Keep the alternate
    # entry used in the output-loop test separate from function starts.
    edges = set()
    blocks = {}
    hooked = set()
    previous = None

    def block(cpu, address, size, module):
        nonlocal previous
        pos = (module, address, size)
        if pos not in blocks:
            blocks[pos] = sha256(cpu.mem_read(address, size)).hexdigest()
        if previous is not None:
            edges.add((*previous, address))
        previous = pos

    counts = Counter()
    original = unicorn.Uc.emu_start

    def observe(cpu, begin, *args, **kwargs):
        nonlocal previous
        if trace:
            previous = None
            if cpu not in hooked:
                module = targets[begin][0] if begin in targets else "M5HW"
                cpu.hook_add(unicorn.UC_HOOK_BLOCK, block, module)
                hooked.add(cpu)
        # The output loop is exercised from inside the function. The suite
        # checks samples and the stop PC, but this is not an entry point.
        if suite == "verify_ma5_mix" and begin == 0x10001cd1 and args[0] == 0x10001e36:
            return original(cpu, begin, *args, **kwargs)
        key, rva, name, prefix = targets[begin]
        if not counts[begin] and cpu.mem_read(begin, len(prefix)) != prefix:
            raise ValueError((key, hex(rva), "unexpected entry bytes"))
        result = original(cpu, begin, *args, **kwargs)
        counts[begin] += 1
        return result

    # Existing test scripts normally resolve these three DLLs in native/.
    # Use only this run's build, leaving other concurrent renderers alone.
    local = {Path("native", n).resolve() for n in ("ma2_test.dll", "tone_test.dll", "fm7_test.dll")}
    load = ctypes.CDLL

    def current_build(path, *args, **kwargs):
        if isinstance(path, (str, Path)) and Path(path).resolve() in local:
            path = str(dest.with_name("test.dll"))
        return load(path, *args, **kwargs)

    with patch.object(unicorn.Uc, "emu_start", observe), patch.object(ctypes, "CDLL", current_build):
        if suite == "verify_family":
            from verify_family import lanes
            lanes()
        elif suite == "verify_ma1_mmf":
            from verify_ma1_mmf import check_ssc, check_ssc_lookup
            path = Path(IMAGES["SSC1"][0])
            check_ssc_lookup(path, check_ssc(path), ctypes.CDLL(str(dest.with_name("test.dll").resolve())))
        else:
            runpy.run_path(suite + ".py", run_name="__main__")
    decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    result = []
    for va, (key, rva, name, prefix) in targets.items():
        if not counts[va] or not next(decoder.disasm(prefix, va, count=1), None):
            raise ValueError((key, hex(rva), "unverified entry"))
        scope = "reference" if suite == "verify_ma5_stream" else "comparison"
        if suite == "verify_mobile_controls" and (key, rva) in (("MA2", 0x18dd0), ("MA3", 0x10880)):
            scope = "reference"
        if suite == "verify_ma5_mix" and rva in ROUTING_FLAGS:
            scope = "reference"
        if key in ("MA2", "MA3") and rva == 0x14a0:
            scope = "reference"
        if suite == "verify_ma5_timer" and rva in (0x5da4, 0x5e08, 0x5e60, 0x17bc):
            scope = "reference"
        result.append([key, rva, scope, name, suite + ".py", counts[va]])
    if trace:
        trace.write_text(json.dumps(dict(blocks=[[*k, v] for k, v in sorted(blocks.items())],
                                         edges=sorted(edges))), encoding="utf-8")
    dest.write_text(json.dumps(result), encoding="utf-8")


def inventory():
    entries = {}
    for key, (file, _) in IMAGES.items():
        if key == "SSC1":
            continue
        root = Path("ghidra", "ghidra_output_" + Path(file).stem.lower())
        text = (root / "_summary.txt").read_text(encoding="utf-8", errors="replace")
        if text.splitlines()[0] != "Program: " + Path(file).name:
            raise ValueError(root)
        rows = re.findall(r"^  0x([0-9A-Fa-f]+)\s+\d+ bytes  (.+)$", text, re.M)
        for addr, name in rows:
            entry = (key, int(addr, 16) - 0x10000000)
            if entry in entries:
                raise ValueError(entry)
            entries[entry] = name
        if len(rows) != int(re.search(r"Filtered functions: (\d+)", text)[1]):
            raise ValueError(root)
    return entries


def report(output, pending, trace=None):
    if trace:
        trace.mkdir(exist_ok=True)
    index = inventory()
    rows = {}
    with tempfile.TemporaryDirectory() as td:
        sources = ("ma1", "ma2", "ma_adpcm", "test_bridge", "ma7_fm", "ma57_tone", "ma5_fifo", "ma_ports")
        subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", "-O2", "-shared",
                        *(f"native/{src}.c" for src in sources), "-lm",
                        "-o", Path(td) / "test.dll"], check=True)
        for suite in SOURCES:
            dest = Path(td) / suite
            subprocess.run([sys.executable, __file__, "--worker", suite, "--output", dest,
                            *(["--trace", trace / (suite + ".json")] if trace else [])], check=True)
            for key, rva, scope, name, test, count in json.loads(dest.read_text(encoding="utf-8")):
                entry = key, rva
                # The local Ghidra export misses the eight FM algorithms and
                # four WT oscillators reached by indirect calls on MA5.
                unlisted = suite in ("verify_ma1_mmf", "verify_ma5_fm", "verify_ma5_wt")
                if key == "M5SEQ":
                    unlisted = rva in FILTER_TABLE
                if key in ("MA2", "MA3"):
                    unlisted = rva + (0x7db0 if key == "MA3" else 0) in FM_INDIRECT
                if entry in rows or (entry not in index and not unlisted):
                    raise ValueError((entry, "duplicate or absent from Ghidra index"))
                rows[entry] = [scope, name, test, count]
    for key in IMAGES:
        covered = Counter(row[0] for (module, _), row in rows.items() if module == key)
        matched = sum(entry[0] == key and entry in index for entry in rows)
        print(key, "indexed", sum(mod == key for mod, _ in index), "matched", matched, dict(covered))
    for path, keys in ((output, rows.keys()), (pending, index.keys() - rows.keys())):
        if path is None:
            continue
        with path.open("w", encoding="utf-8", newline="") as out:
            writer = csv.writer(out, lineterminator="\n")
            writer.writerow(["module", "sha256", "rva", "symbol", "scope", "target", "test", "calls"])
            for entry in sorted(keys):
                key, rva = entry
                writer.writerow([key, IMAGES[key][1], f"0x{rva:05x}", index.get(entry, ""),
                                 *rows.get(entry, ["unrated", "", "", 0])])


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Assertions must be enabled")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", choices=SOURCES, help=argparse.SUPPRESS)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--pending", type=Path, help="optional local list of entries outside this suite")
    parser.add_argument("--trace", type=Path, help="optional local x86 block and edge directory")
    args = parser.parse_args()
    if args.worker:
        worker(args.worker, args.output, args.trace)
    else:
        report(args.output, args.pending, args.trace)
