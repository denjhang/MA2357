"""Exercise the renderer on a generated one-note score, without DLLs or external music."""
from pathlib import Path
from hashlib import sha256
from tempfile import TemporaryDirectory
from subprocess import run
import os, sys, wave

def chunk(tag, data):
    return tag + len(data).to_bytes(4, "big") + data

def hps_octave(renderer, folder):
    """Unmarked HPS starts at zero. VMA byte 1 controls the octave."""
    seq = bytes.fromhex("00 00 31 00 00 00 30 00 00 00 3a 40 19 00 32 02 "
                        "00 36 04 05 ff 00 00 00 00 00")
    for model, hashes in (
        (2, ("4d9bbf6cc04ea204461567c9f9ab3fbcdd790cf2d54385b63f653001a0ad97b2",
             "d533ce5618a60206b921c7a6dec8cbf9cc4f7b6e6ca6997457f7cf551cc7d244",
             "5e20a41c831350d276a20cb9d1b88e8989d211a48c7eb19315c8ba862a939bbd",
             "52a549b82cb4dd4f38ae10f7e99fc56cafde8e055d9d153ca106b72e8fdf1efe")),
        (3, ("d6e340c6028016dbef8ff3ef402274408c74cc5a319b7f6a76a441666ea76e57",
             "9a6429a13b7b235d09553e12358778bc377422992f8bab5189a224401d1104c6",
             "757589e1c4583d0ad385bb7dddad884e0426f0c8bea618e04bfae3558a43fd5f",
             "72dcfef7a2c9d085ccc03a43c1753b6c5ab873f1a726c2b136034998e5363587")),
    ):
        for octave, cls in ((0, 0), (1, 0), (2, 0), (3, 0), (255, 0), (1, 1)):
            tone = (bytes.fromhex("ff f0 12 43 03 00 00 00 60") + bytes([octave]) +
                    bytes.fromhex("21 53 f2 14 00 12 64 e3 00 00 f7"))
            track = (bytes([0, 0, 2, 2, 0, 0]) + chunk(b"Mtsu", tone) + chunk(b"Mtsq", seq))
            info = chunk(b"CNTI", bytes([cls, 0, 128, 0, 0]))
            src = folder / f"hps-{model}-{octave}-{cls}.mmf"
            src.write_bytes(chunk(b"MMMD", info + chunk(b"MTR\1", track) + bytes(2)))
            dst = src.with_suffix(".wav")
            flags = ["--ma3"] if model == 3 else []
            r = run([renderer, *flags, src, dst], capture_output=True)
            if cls and model == 2:
                assert r.returncode == 1 and not dst.exists()
            else:
                r.check_returncode()
                assert sha256(dst.read_bytes()).hexdigest() == hashes[octave & 3], src

def hps_cue(renderer, folder):
    """Check both waveOut digests and controller order before the first voice."""
    tone = bytes.fromhex("ff f0 12 43 03 00 00 00 60 01 14 52 f4 3a a0 14 62 f7 00 a0 f7")
    patch = "00 00 31 00 00 00 30 00 "
    controls = "00 00 3a 14 00 00 37 78 00 00 24 00 00 0b "
    restore = "00 00 3a 40 00 00 37 64 00 00 21 00 00 0e"
    note = "00 36 0c"
    ordered = [(4, 2), (2, 192), (3, 20), (2, 192)]
    for name, tracks, slot, expected, ma2, ma3 in (
        ("order", [(controls, note)], 0, ordered,
         "3b1e556a56aed70f559b8da1fc440079ceae99d59f90f84c91bd52163e825d7f",
         "b82b3dec0561aa730ce40a5c978c10eeaae4bf4f112f30d057a4b540968edd33"),
        ("reset", [(controls + restore, note)], 0, [],
         "8384b425facd2f1a3b592f9417bff1e6101f892a7f27a33b4a2e2f4f38ff1156",
         "12ff28805ece88d52a1d76545e6802f510fbd69d6e9c317d971f3a5923742732"),
        ("mixed", [("00 00 24 00 00 33 00 00 00 3b 38 00 00 0b", note)], 0, [(2, 192)],
         "279f80a4685d9e33ebd2cc642818d355ac4c83ce559bd9885814d77dd9e753d5",
         "0d7140f10426384829ac6b255824927997a1fb27a8751049b04af7270cadd43c"),
        ("tie", [("00 00 3a 14", "00 00 37 78 " + note), ("", note)], 4, [(3, 20), (2, 192)],
         "aa5e650e32e5febf1917defce5287817b8ba7ad671a50b39c711bf9e52bc5f2e",
         "5583821f87a65fad617f6f1e08477f8f48f52f73944c97bc80ef2d967cc875aa"),
    ):
        body = chunk(b"CNTI", bytes([0, 0, 128, 0, 0]))
        for i, (before, after) in enumerate(tracks, 1):
            pre = bytes.fromhex(patch + before) + bytes.fromhex("0a ff 00")
            seq = pre + bytes.fromhex(after) + bytes.fromhex("10 ff 00 00 00 00 00")
            cue = (b"st:" + len(pre).to_bytes(4, "big") + b",sp:"
                   + (len(seq) - 4).to_bytes(4, "big") + b",")
            track = bytes([0, 0, 2, 2, 170, 170]) + chunk(b"MspI", cue)
            if i == 1:
                track += chunk(b"Mtsu", tone)
            body += chunk(b"MTR" + bytes([i]), track + chunk(b"Mtsq", seq))
        src = folder / f"hps-cue-{name}.mmf"
        src.write_bytes(chunk(b"MMMD", body + bytes(2)))
        for model, flags, digest in ((2, [], ma2), (3, ["--ma3"], ma3)):
            dst, log = src.with_suffix(f".{model}.wav"), src.with_suffix(f".{model}.txt")
            run([renderer, *flags, src, dst, log], capture_output=True, check=True)
            assert sha256(dst.read_bytes()).hexdigest() == digest, (name, flags)
            events = []
            for line in log.read_text().splitlines():
                op, j, *values = line.split()
                if int(j) != slot:
                    continue
                if op == "6":
                    break
                if op in ("2", "3", "4"):
                    events.append((int(op), int(values[0])))
            assert events == expected, (name, flags, events)

def mobile_controls(renderer, folder):
    """Generated Mobile scores checked against the original MA2/3 mixers and FM traces."""
    def check(name, seq, expected, extra=b"", setup=b"", model=3, skipped=0):
        track = bytes([2, 0, 2, 2]) + bytes(16) + setup + chunk(b"Mtsq", seq) + extra
        cnti = chunk(b"CNTI", bytes([0, 0x32, 1, 0, 0]))
        src = folder / (name + ".mmf")
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", cnti + chunk(b"MTR\5", track) + bytes(2)))
        log = src.with_suffix(".txt")
        flags = ["--ma3"] if model == 3 else []
        result = run([renderer, *flags, src, dst, log], capture_output=True)
        if expected is None:
            assert result.returncode != 0 and not dst.exists()
            return
        result.check_returncode()
        assert f"skipped={skipped} ".encode() in result.stdout, (name, result.stdout)
        if expected:
            assert sha256(dst.read_bytes()).hexdigest() == expected, name
        return log.read_text().splitlines()

    # A gate that crosses the end marker does not extend the playback window.
    for ticks in (0, 5, 6):
        check(f"window{ticks}", bytes.fromhex("00 90 40 64 30") + bytes([ticks, 255, 47, 0]),
              None if ticks <= 5 else "")

    prefix = bytes.fromhex("00 b0 40 7f 00 b0 0b 34 00 b0 0a 20 00 b0 01 60 "
                           "00 e0 00 50 00 b0 07 41 00 b0 07 42 01 ff 00")
    seq = prefix + bytes.fromhex("00 90 3c 64 30 40 ff 00 00 ff 2f 00")
    cue = b"st:" + len(prefix).to_bytes(4, "big") + b",sp:" + (len(seq)-4).to_bytes(4, "big") + b","
    for model, digest in (
        (2, "3480ebd76e6442d92bd5e1147d507f0aa8b5d55a4ae6f49b3b236e35b1338473"),
        (3, "7e88318add0010ca341dbbd09a2717b744bfdcdf8f161904d471c08aa7186a3d"),
    ):
        log = check(f"cue-controllers-{model}", seq, digest, setup=chunk(b"MspI", cue), model=model)
        assert log[16:112:16] == ["4 0 4", "2 0 192", "3 0 32", "2 0 192", "8 0 1", "7 0 67456"]

    # MA2 sends sustain and bend to idle FM slots on channel zero.
    for channel, pedal, bend, expected in (
        (0, 0, 64, "459d82d98e853f7f180d65c8c8436ae1e42859f4529c799eb585176255810994"),
        (0, 127, 80, "a639ab357d65438a724f59dabb3f9f343910d9c401df5fd6d24066c3f4f25ff1"),
        (1, 127, 80, "459d82d98e853f7f180d65c8c8436ae1e42859f4529c799eb585176255810994"),
    ):
        seq = (bytes([0, 176 + channel, 64, pedal, 0, 224 + channel, 0, bend])
               + bytes.fromhex("05 90 40 64 14 1e ff 2f 00"))
        log = check(f"ma2-idle-{channel}-{pedal}", seq, expected, model=2)
        start = next(i for i, line in enumerate(log) if line.startswith("0 "))
        controls = [line for line in log[:start] if line.startswith(("7 ", "8 "))]
        assert controls == ([] if channel else
                            [f"8 {j} {int(bool(pedal))}" for j in range(16)] +
                            [f"7 {j} {67456 if bend == 80 else 65536}" for j in range(16)])

    # CC121 during a held, bent note. The next note inherits the wheel position.
    check("reset", bytes.fromhex(
        "00 b0 07 40 00 b0 0a 20 00 b0 0b 22 00 b0 01 30 00 b0 40 7f "
        "00 b0 65 00 00 b0 64 00 00 b0 06 08 00 e0 00 55 00 90 3c 64 30 "
        "04 b0 79 00 00 90 40 64 10 02 e0 00 55 40 ff 2f 00"),
        "0f462fa8d882661445673654bf880d0527a9034b0704e3a26f034c41a59e937e")
    audio = chunk(b"Mwa\2", bytes.fromhex("20 1f 40 77") + bytes([128])*620)
    for mode, (ma2, ma3) in enumerate((
        ("c09cdeb8a8e5b9cee222e331e23727ba9f32b2cc75998f4d7789c705c2188718",
         "a7a9df265cc8306350ff1ddefc851cd94cbb07634e9e06bc7f4d001db80a4931"),
        ("d367d3ac382c981d417203c3bdce271a3bd72e2123a8e91314ae21f363a106ba",
         "535a2fb993da380e35273830e8e9574bdea09f641c8d18f40d79a195320c0984"),
        ("213e2bae2d7798199062aca51e66f2b9a95764809c93620ed9534f5f9cb98310",
         "46c7c362fc9bf8f25485be60c037bd280cb0eb5123d78d61a1e197b035f882b4"),
    )):
        seq = (bytes.fromhex("00 f0 07 43 79 06 7f 00 2d f7 00 f0 09 43 79 06 7f 0b 02")
               + bytes([mode, 16, 247]) +
               bytes.fromhex("00 bf 00 7d 00 bf 20 00 00 cf 00 00 bf 0a 20 01 9f 01 7f 20 28 ff 2f 00"))
        for model, expected in ((2, ma2), (3, ma3)):
            check(f"clip-pan{model}-{mode}", seq, expected, chunk(b"Mtsp", audio), model=model)

    # Either key starts both Mwa streams until an explicit unlink.
    clips = b"".join(chunk(b"Mwa"+bytes([i]), bytes.fromhex("20 1f 40 77") +
                           bytes([127+i])*620) for i in (1, 2))
    for model, paired, single in (
        (2, "042ce8e79995a834e804c086bc0cf26355a86f8f5f28326f798867b4f893c52a",
         "fa07526afd212077177f9147bf79f3c065208b7590134a23283f97b74a9e2ffd"),
        (3, "bea6b6edf0a850570b67ab6bd0996685e2bd94f08a21ee54d96c5edd6162d52c",
         "6c679d69d16495d09ab725a3e370c12e154d714b6cff8e386684e4619625ccc7"),
    ):
        for note, clear in ((0, False), (1, False), (0, True)):
            seq = bytes.fromhex(
                "00 f0 07 43 79 06 7f 00 2d f7 00 f0 09 43 79 06 7f 0b 01 00 00 f7 "
                "00 f0 09 43 79 06 7f 0b 02 00 7f f7 00 f0 09 43 79 06 7f 08 00 01 02 f7")
            if clear:
                seq += bytes.fromhex("00 f0 09 43 79 06 7f 08 01 01 02 f7")
            seq += bytes.fromhex("00 bf 00 7d 00 bf 20 00 00 cf 00 01 9f")
            seq += bytes([note, 127, 32, 40, 255, 47, 0])
            check(f"pair{model}-{note}-{clear}", seq, single if clear else paired,
                  chunk(b"Mtsp", clips), model=model)

    def packed(data):
        result = bytearray()
        for i in range(0, len(data), 7):
            group = data[i:i+7]
            result.append(sum((v >> 7) << (6-j) for j, v in enumerate(group)))
            result.extend(v & 127 for v in group)
        return bytes(result)

    # Both original Mobile players support three uploaded FM periods and
    # distinguish releases under sustain from immediately stopping a voice.
    for model, period_hash, cc123, cc120, ignored, simultaneous, later in (
        (2, "467d7bf6f3cd3f9932fc7e6be8546fd80d2fc8ba11c9bb6e0c9a49a86e2976c8",
         "a48fd7be8fd6098dd1065afd266fb8001db9f691c6bac19fc8b0ba9437040155",
         "9ebce59d0bf0eb171831a77aae038be893ca58563278fa407df63524454f376d",
         "96633c41e848f8b8f4acdb9a560f4fd1b42825e64843ccab26425d962a0f2641",
         "281b9c3dc5bb5da4dc45b116efc584cc85d0854a3aae4b4eb99a96158cc56ff0",
         "30028818be4a4bec7dc9818efa61683a6a57572321bc9fadedbfd6c48e6e1f13"),
        (3, "93fe0d39986b2df7e2799279131b5adb103601ab1a59f37d3c35b98636922e47",
         "5b597936e2df1ae131628469cb00c724ef86beafa0e7f04649bd89780e36b291",
         "696696f6e1eda1668427af0695c701a0872192e0b7c6a0610a0905d068b0885a",
         "24df6f8c4245a0d83feb615a05b745900c09297795d18dbb95a1655ca0fbff5b",
         "767610734d3a63b503ecffa2494cd7f3012dd2cb99c15e9d5c6ac8336fc7a9f2",
         "991f54aa4c5cc63b5eeb09cbd62645fd0e00147a083fab188decd0b1cb02eae0"),
    ):
        for wave_id in (15, 23, 31):
            period = bytes((i * 37 + 16) & 255 for i in range(2048))
            record = bytes.fromhex("43 79 06 7f 0c") + bytes([wave_id]) + packed(period) + b"\xf7"
            patch = bytes([60, 121, 1, 1, 240, 240, 0, 0, 16, wave_id << 3,
                           1, 240, 240, 252, 0, 16, 0])
            voice = bytes.fromhex("43 79 06 7f 01 7c 01 01 00 00") + packed(patch) + b"\xf7"
            setup = (bytes.fromhex("f0 06 43 79 06 7f 7f f7 f0 92 2c") + record +
                     bytes([240, len(voice)]) + voice)
            seq = bytes.fromhex("00 b1 00 7c 00 b1 20 01 00 c1 01 00 91 3c 64 20 30 ff 2f 00")
            check(f"period{model}-{wave_id}", seq, period_hash, setup=chunk(b"Mtsu", setup), model=model)
        for cc, digest in ((123, cc123), (120, cc120)):
            for value in (0, 1):
                seq = (bytes.fromhex("00 b1 40 7f 00 91 43 64 30 00 91 3c 64 30 00 91 40 64 30 "
                                     "00 90 40 64 30 08 b1") + bytes([cc, value]) +
                       bytes.fromhex("08 b1 40 00 30 ff 2f 00"))
                check(f"cc{model}-{cc}-{value}", seq, ignored if value else digest, model=model)
        for dt in (0, 1, 20, 60):
            prefix = bytes.fromhex("00 90 3c 64 30") + bytes([dt, 255, 0])
            seq = prefix + bytes.fromhex("00 91 44 64 18 30 ff 00 00 ff 2f 00")
            cue = b"st:" + len(prefix).to_bytes(4, "big") + b",sp:" + (len(seq)-4).to_bytes(4, "big") + b","
            check(f"cue{model}-{dt}", seq, later if dt else simultaneous,
                  setup=chunk(b"MspI", cue), model=model)

    # A detached gate still releases the same pitch after a voice steal.
    # CC123 instead makes its slots available together in physical order.
    steal = (bytes.fromhex("00 91 3c 64 08") +
             b"".join(bytes([0, 145, 64+i, 100, 20]) for i in range(15)) +
             bytes.fromhex("02 91 3c 64 18 30 ff 2f 00"))
    reuse = (bytes.fromhex("00 91 3c 64 60 00 92 40 64 60 00 91 43 64 60 00 92 48 64 60 "
                           "04 b2 7b 00 00 b1 7b 00 01 91 3e 64 30") +
             bytes.fromhex("00 91 3c 64 30") * 12 +
             bytes.fromhex("00 91 28 64 30 00 91 29 64 30 00 91 2a 64 30 30 ff 2f 00"))
    groups = ((42, 44, 46), (71, 72), (73, 74), (78, 79), (80, 81), (62, 63), (28, 29), (86, 87))
    drums = b"".join(bytes([0, 153, a, 100, 8, 4, 153, b, 100, 8, 12, 255, 0])
                     for group in groups for a in group for b in group) + bytes.fromhex("00 ff 2f 00")
    for model, off, pool, exclusive, fine in (
        (2, "988ad62548b1de9fb0d5f15d1c7a07b935724dacfbc87670648c945a0b364a0a",
         "0a54d5741c8e227fd394dd350ec8fc798fdf2c6fd3dcba3eaad282591a5bfc9a",
         "7dff4777cb2322b037d1723053be29f08e247e03012c54f82732d2a84778d534",
         "dec7371aaaf39b56e779886415ab56c09f227d9f80320273559f8cd635cc6f01"),
        (3, "9716f506c9594f43fab725c96cb7b1825ca70a5f5442cb6464a1824f4cf71fb4",
         "d342b9138aaa0f8d350234367574bdc0be64bef03e159565242bcba250552d6b",
         "316a21d5adf3613978cde5cd4d7e0696b368a13e0e612fbac9c384e873d4d039",
         "6aff76bfffd1042ff60d6bb4bffaed1828242e0dacb640399170a835d770d023"),
    ):
        check(f"stolen{model}", steal, off, model=model)
        log = check(f"reuse{model}", reuse, pool, model=model)
        assert [int(line.split()[1]) for line in log if line.startswith("1 ") and
                line.endswith(" 1")][-4:] == [0, 1, 2, 3]
        # The extended-key controls also probe the original's silent keys.
        check(f"drum-pairs{model}", drums, exclusive, model=model, skipped=8)
        for value in (0, 50, 99, 127):
            seq = (bytes.fromhex("00 b1 65 00 00 b1 64 00 00 b1 06 0c 00 b1 26") +
                   bytes([value]) + bytes.fromhex("00 e1 00 60 00 91 44 64 28 10 b1 26") +
                   bytes([127-value]) + bytes.fromhex("00 e1 00 30 20 ff 2f 00"))
            check(f"fine{model}-{value}", seq, fine, model=model)

    # Hold two instances of the same key in different slots, then steal
    # the older slot. The key-off must target the newer instance.
    overlap = (b"".join(bytes([0, 145, 60+i%15, 100, 16+i]) for i in range(16)) +
               bytes.fromhex("02 91 50 60 28 02 91 4f 60 28 30 ff 2f 00"))
    cancel = bytes.fromhex("00 91 3c 64 18 08 b1 7b 00 01 91 3c 64 28 30 ff 2f 00")
    # Drum key 63 has a different sounding pitch. Steal its FM slot
    # and check that its original deadline still cuts the next note.
    drum_steal = (bytes([0, 153, 63, 100, 22]) +
                  b"".join(bytes([int(i == 0), 145, 50+i, 100, 50]) for i in range(15)) +
                  bytes.fromhex("02 91 50 64 28 40 ff 2f 00"))
    # The later bass drums make changes in hi-hat slot reuse audible.
    hats = bytes.fromhex("00 99 24 60 10 00 99 2e 60 10 08 99 2a 60 10 0c 99 2c 60 0c "
                         "04 99 24 60 0c 10 99 24 60 0c 10 99 24 60 0c 10 99 24 60 0c "
                         "10 99 24 60 0c 30 ff 2f 00")
    for name, seq, ma2, ma3 in (
        ("drum-steal", drum_steal, "08b186482e68bf58b0b9befe5ac67aa9f97d42a613e3a67eae1f563f75883976",
         "41dae496affe3fad60474b6c4901e6ca6ca295d378599b85e3ca2cf21c6a63b6"),
        ("overlap", overlap, "88a4af2d141597d5d442812d30278b4f3d893585affde299ed5d49eb74a097e2",
         "998c9b32a67aff90dfbf95b1ceeb94daa6a11ce4f5f0be2c9d6e9cc936b3b1f6"),
        ("cancel", cancel, "d173b8cbd0fb1fe595d5a25b1caa4e10d54bac62ba9f6fbc1b065eab67273611",
         "830c1e45518110176ed5a713bc5fedde2f1f88670832d4c0525ba66e9223a084"),
        ("hats", hats, "1e9f9464db1bc9d756726e03417a940920ed979ad35e79587d79dbda2bb4ce41",
         "a46ab7159cbc3d1de1ccffb52f9fc9b42cf9c7ca8d91e714bfffbf4a8d1f8e3c"),
    ):
        for model, expected in ((2, ma2), (3, ma3)):
            check(f"{name}-{model}", seq, expected, model=model)

    # For each Mwa encoding, play just outside and on both rate limits.
    # The FM anchor makes an ignored stream distinguishable from rejection.
    for fmt, first, skipped, ma2, ma3 in (
        (1, 0, 0, "de1c2dad823276afbea0eced0ddeb01bc96478e8fc8fa9242234fd34aa6f1579",
         "f8e294ca55759a719d41f59120c7cdff3ccd8ba787b12cb2d2f01ee6f459ec58"),
        (17, 0, 0, "28af3d1d65da770c2e70a87efc3a78e4bdf3da744dfa4ebf17462635f6b26eb8",
         "591eb40ece33b12106d73c42a4517feafd453eacf58e2efbd11dc54c23507f54"),
        (32, 0, 0, "537cc62c59dc12e05c3ef7f4d5cee9fb30e8feecb8c0ebdaed8416e89fc9ae44",
         "d0d5a4729465db590d93013c26abc5f1fcfa7e5528bf072803cb6781587aac82"),
        (160, 0, 0, None,
         "d0d5a4729465db590d93013c26abc5f1fcfa7e5528bf072803cb6781587aac82"),
        (17, 11, 2, "b46ecb27d36d44c10b86758d215a2d788f57afa6bafb90d36ed44039b14d99e4",
         "d9bbb194e9bf3831cc1ad54c858d568afbd3817b9981cbcbf774e1ef871db67f"),
        (17, 24, 0, "11783e3394c1bc904b945099fc2a80094fc7f9f08b13aad1058b7d2f45c0df1e",
         "2dbe14e26caec0607d4dafb485f4aa2caf1d483171033b03a8dc9e97b61701cc"),
    ):
        high = 24000 if fmt & 32 else 12000
        seq = bytes.fromhex("00 b9 00 7d 00 c9 00 00 91 40 60 06")
        clips = b""
        for key, rate in enumerate((3999, 4000, high, high+1), first):
            seq += bytes([8, 153, key, 100, 6])
            data = bytes([fmt]) + rate.to_bytes(2, "big") + bytes([45])*640
            clips += chunk(b"Mwa" + bytes([key+1]), data)
        for model, expected in ((2, ma2), (3, ma3)):
            if expected:
                check(f"rate-{model}-{fmt}-{first}", seq + bytes.fromhex("0a ff 2f 00"),
                      expected, chunk(b"Mtsp", clips), model=model, skipped=skipped)

    # The stream budget is shared with WT. A gate stops all instances
    # of that sample on the same channel, including a retrigger.
    audio = chunk(b"Mtsp", b"".join(
        chunk(b"Mwa" + bytes([i]), bytes.fromhex("20 1f 40") + bytes([0x17+i])*640)
        for i in (1, 2, 3)))
    controls = bytes.fromhex("00 b8 00 7d 00 c8 00 00 b9 00 7d 00 c9 00")
    # A third stream steals the older, longer note. Repeat either key
    # or play a new one to distinguish allocation from release order.
    for key, ma2, ma3 in (
        (0, "49db2955974b6b25ee88398f71a9a43752a565c197a684f331350b889da83495",
         "707acde6febdd9902a399f309bba43b206d2a4b13d33c480285b71db3964f71d"),
        (1, "0a2f6e4d205cfc31e1b6ca2ab9bcc6c1bc37fa827259da7047d7d9b129c86dea",
         "69a1fb4f9fea4a6605c8ba14d060ae72a67b6d125b4a9dc119fbed2dd1355360"),
        (2, "63faad4a93a5b0efa20f00305d702aaba137d7166aa13b58f4a46fd658af56af",
         "60491c5293a50fadd67ce5aaeebfd36c5e4990cc37271070eea6506b0a5ba9ea"),
    ):
        seq = (bytes.fromhex("00 b9 00 7d 00 c9 00 00 99 00 64 20 04 99 01 64 0c") +
               bytes([4, 153, key, 100, 15, 40, 255, 47, 0]))
        for model, expected in ((2, ma2), (3, ma3)):
            check(f"stream-steal-{model}-{key}", seq, expected, audio, model=model)
    for count, delay, channel, note, ma2, ma3 in (
        (0, 0, 9, 0, "fa4842a470e5715d43b333c708d527f6024be680627eb2b9ce9046c4853641fc",
         "b9d7688312d7a14878a0a9547da1c38737686780b00570d1cec11823f51708ab"),
        (1, 0, 9, 0, "e36ab0bdb13fe8898ab66962ba3e5cf7bb581d72d110866bfb2dfc150cc7652f",
         "1fe2c45e86a8eab830223848dc95ada13e0aaadb22df26f1d33644d3073fcfeb"),
        (1, 4, 9, 1, "53c59cd7f84caccc883959ba6dad71a535016e9dede379789ba19b5e032be38a",
         "e54bbb07bf9c67c6312b7b6d52a0b2ebf17b64694ece113b12ffdf7680b8614e"),
        (2, 0, 9, 0, "187cfd3aa8b093e2f6eb0534a57d710886f439c7f7f8459ef09373351522f18d",
         "10299f3f53431249abdcb4597f823c0198650f092bd7b02ef6408f10835f08f1"),
        (2, 0, 8, 0, "7e8db8dcb82bb3a5b109566c3b8a5d905cb004d0cd470eecc0ba948cf7b1006a",
         "538c89d6e1dca75e21f4a32259cd937894f7720d4f1bf2bcd821e49774809f07"),
        (2, 4, 9, 1, "2d743f2425e2e0c3ff6240f3ab979aa34e20b2b8954a89a45a9a976693a6db67",
         "b2ff7950e3e84d7d7ba736ad204bdbeb1e17a71fb1d66861cc19c325e646f5e7"),
    ):
        setup = chunk(b"Mtsu", bytes.fromhex("f0 06 43 79 06 7f 7f f7 f0 07 43 79 06 7f 07") +
                      bytes([count, 247]))
        anchor = b"" if count else bytes.fromhex("00 90 3c 64 12")
        seq = controls + anchor + bytes([0, 153, 0, 100, 12, delay, 144+channel, note, 100, 16, 24, 255, 47, 0])
        for model, expected in ((2, ma2), (3, ma3)):
            check(f"stream-{model}-{count}-{channel}-{note}", seq, expected, audio, setup, model)
    for ctrl, ma2, ma3 in (
        ("00 b9 07 40", "e36ab0bdb13fe8898ab66962ba3e5cf7bb581d72d110866bfb2dfc150cc7652f",
         "1fe2c45e86a8eab830223848dc95ada13e0aaadb22df26f1d33644d3073fcfeb"),
        ("00 b9 0b 30", "e36ab0bdb13fe8898ab66962ba3e5cf7bb581d72d110866bfb2dfc150cc7652f",
         "1fe2c45e86a8eab830223848dc95ada13e0aaadb22df26f1d33644d3073fcfeb"),
        ("00 b9 0a 10", "0e6c566c358a0cb609e92bca5fc593a022218f358d898734e0c98e8dcc7fed0c",
         "bca5995c9722f81cacf06952391095acd8ceb57493c40dd6235cd37dfde1b0ca"),
        ("00 f0 07 43 79 06 7f 00 60 f7", "a5350ef585c5733ad2c1ebdb382982b3e78edfbc45b522e4805b89fbdd379221",
         "fb8a1815659552f1b9418c6cb073d26ac1c27e447784cc39055580416a0a9e37"),
    ):
        seq = controls + bytes.fromhex(ctrl) + bytes([0, 153, 0, 100, 12, 24, 255, 47, 0])
        for model, expected in ((2, ma2), (3, ma3)):
            check(f"stream-{model}-{bytes.fromhex(ctrl).hex()}", seq, expected, audio, model=model)

    def wt_kit(keys):
        setup = bytes.fromhex("f0 06 43 79 06 7f 7f f7")
        patch = bytes.fromhex("3a 98 38 00 00 f0 f0 00 00 00 00 00 20 0b 9c 81")
        for key in keys:
            voice = (bytes.fromhex("43 79 06 7f 01 7d 00 02") + bytes([key, 1])
                     + packed(patch) + b"\xf7")
            setup += bytes([240, len(voice)]) + voice
        return chunk(b"Mtsu", setup)

    kit_controls = bytes.fromhex("00 f0 07 43 79 06 7f 00 60 f7 00 b9 00 7d 00 b9 20 00 00 c9 02")
    # Fill all eight WT slots. The ninth drum steals the oldest slot,
    # but looks up key 60 for the logical note to release.
    for root, delay, expected in (
        (60, 0, "cd7023f42d1e3eff2a77d3bef50cf369080cdb0b99bdae9c36f5f07d7e12a717"),
        (60, 1, "d9188756bf43ceea972635006c12e5db8cbef8ce926f1e9cb5d61d4b755a2e01"),
        (59, 0, "ab789fb6c42db860c95a44eeefd3422f5d579d27c904f8a1ce6ddbe725fd5711"),
    ):
        keys = (36, 51, 55, 49, 52, 69, 68, root, 80)
        seq = kit_controls
        for i, key in enumerate(keys):
            seq += bytes([delay if i else 0, 153, key, 80 + i*4, 16 + i*3])
        seq += bytes([45, 153, root, 110, 32, 112, 255, 47, 0])
        check(f"wt-steal-{root}-{delay}", seq, expected, setup=wt_kit(keys), model=3)

    # Stream keys do not fall back to custom WT drums when Mwa is absent.
    for model, reserved, drum in (
        (2, "99f0313c6306fe5abfd66fb8a3c8d8004dcbcee6ad5c8dfc4dee7c71f7a09e50",
         "70cdd6e686636d9db4753046bba69c8943b7c53578961f89c65c0c98ba0554b8"),
        (3, "ee11b767acd2086d4271a1281a0820e044a5a12f23b5d672cf6a9f3ca544247b",
         "ab789fb6c42db860c95a44eeefd3422f5d579d27c904f8a1ce6ddbe725fd5711"),
    ):
        for key in (0, 12, 13):
            keys = (36, 51, 55, 49, 52, 69, 68, key)
            seq = kit_controls + b"".join(bytes([0, 153, k, 80 + i*4, 16 + i*3])
                                          for i, k in enumerate(keys))
            seq += bytes([45, 153, key, 110, 32, 112, 255, 47, 0])
            check(f"wt-stream-{model}-{key}", seq, reserved if key < 13 else drum,
                  setup=wt_kit(keys + (80,)), model=model, skipped=2 if key < 13 else 0)

    # Custom WT kits retain the factory percussion exclusion groups.
    for model, paired, independent in (
        (2, "46a4f0e6ecfa47d895e2c5899944822d20aa356ed5eaea6733f9954f32aec3e8",
         "23953acd32b8954e2d4eed6a147047019602c7013c1f98d604127485588c0cde"),
        (3, "9e957b926343996215da44a6cfb9de19e8b7f34fcaa2849f1471ed9c5cfe7946",
         "fd169d3f6673d173960d20fc5a6a4353ba0c6df2611fe8353b0a39b3d35577e7"),
    ):
        for low in (71, 73, 78, 80, 68):
            for first, second in ((low, low + 1), (low + 1, low)):
                seq = kit_controls + bytes([0, 153, first, 100, 112, 12, 153, second, 110,
                                            32, 112, 255, 47, 0])
                check(f"wt-pair-{model}-{first}-{second}", seq, independent if low == 68 else paired,
                      setup=wt_kit((first, second)), model=model)

    # Loop through the last interpolation interval of each factory drum.
    # Aligned ends lead into the next sample. Unaligned ends read padding.
    for drum, end, ma2, ma3 in (
        (128, 940, "787951e369845a60786f6baa056fccfc42bdb141c3f82b033911ca9489d4013e",
         "b5d2c09f94a0bd894acecabf6d746aa308ed75121e7e9fdaa2601187ea1d35f2"),
        (129, 2972, "437c5eb593419cec37459400bb8d9631f6f5c12db16bb0ea19fea4c0b08da4f5",
         "ca1b797bd12a591824e3c16240ef172ec94ddfa35845cdc5cb3426f1a68dbed5"),
        (130, 3528, "b0caf39decd865f0dd0fadeb9895524382bacc42b1a514cca2a324fa564df613",
         "567424ea7f73251e0cdb929a3f8757d73ec4a89507b3ae53446e12700701db74"),
        (131, 1240, "fec11f8a6d236b522939f4ab94d6b1bc73e9ac0a7ee98bc589ea19101e58241c",
         "a47fdde4be492ad0e55efeaac603c85961efe8b287fb039d34cbd7a8692157b5"),
        (132, 3324, "ffa69fe22b52bb0a3e3a3a415bb2347b3f30fc994831e2427c611a83767d099f",
         "14125ae4e32934e3ccbddfc4f92e2e1a3fe3258b387c3ed6cc3c46594a1ef650"),
        (133, 4800, "3ed1dc5e305534052b917578a40e9af9408c366a5fec3570158fe4870cef4695",
         "c744e28d3cf35ccfdf9d7ba0fc86c2ffb79bc9d75d6f15ef4d77e0670f5bfb33"),
        (134, 5724, "e890976acfa2a48d815147aebe823aa09ced8633675b304d49c7be0feefe1829",
         "77694ca6b4ba4df2115fd4610a54b81b50598a6409da44b3117e7158d25f95b0"),
    ):
        patch = (bytes.fromhex("3a 98 38 00 00 f0 f0 00 00 00 00")
                 + (end - 100).to_bytes(2, "big") + end.to_bytes(2, "big") + bytes([drum]))
        voice = bytes.fromhex("43 79 06 7f 01 7c 01 01 00 01") + packed(patch) + b"\xf7"
        setup = bytes.fromhex("f0 06 43 79 06 7f 7f f7") + bytes([240, len(voice)]) + voice
        seq = bytes.fromhex("00 f0 07 43 79 06 7f 00 60 f7 00 b1 00 7c 00 b1 20 01 "
                            "00 c1 01 00 91 3c 64 78 7f ff 2f 00")
        for model, expected in ((2, ma2), (3, ma3)):
            check(f"drum-{model}-{drum}", seq, expected, setup=chunk(b"Mtsu", setup), model=model)

    # Keep sample metadata fixed while changing the voice, setup order and endpoint.
    raw = bytes((i * 37 + 16) & 255 for i in range(48))
    sample = bytes.fromhex("43 79 06 7f 03 04 03") + packed(raw) + b"\xf7"
    for fmt, end, loop, before, bend, ma3, ma2 in (
        (0, 36, 36, True, False, "dba57f8e5b782f98fb1ece4ed2689387b8a490567e0f17efd1c270d295ce2c98",
         "3382936a4078c8c45972e2c06208bd1613f1ebd1179b5c4348a210389de61c9d"),
        (0, 35, 35, True, False, "28162cfb034811fdb795514ae7a35e4c328b851cc92359cc88678ae2e61afe87",
         "663de892883a415b1775b8c7c6c522c6b2b3de9b65c49ab7f8fa0b90d843e9ca"),
        (0, 32, 32, True, False, "353b6adaa107b8e2229d34a62552499d8ac0978fbd0b916f8dda4ae0da3fd5dd",
         "8f7c4791fe6000988573b4b149243a6a2ef057f632381aa0c1074501944cf30d"),
        (2, 36, 36, False, False, "cf7708483db7649f9e5ac97626d3f157054bce04375d3da6461dbe83b0a666d6",
         "d6425fef52ff572643cb4a8134ed1b4d6740ea509f97eab8197291d0e7f94b79"),
        (3, 36, 36, False, False, "160a8104c30f11037cb0c4954ec95c98e0b0e57f4a436e007d28297956a0e0cd",
         "4fd1b927e3022b66f1ebe8c026b497c6f17d8904daceecc01f3e3708caba454a"),
        (1, 36, 36, True, True, "fd690acf8efbf384aeaa0337ce81152cd6d5788404d3367bde4a68fef5b16782",
         "aa708b571445f4918136b4e9e971a90f62a19acf59fae1a7dba29c8093703c78"),
        (3, 36, 9, False, True, "53eaa721690a722e3ee00ff5cd9136ea3efd04b1ebb5b63a9b7606f85748f0dc",
         "f4948b6daba12cfcc43699be8df6d460ecc3303e4999f96441b05f3e74e533f0"),
        (0, 35, 9, True, True, "eccb3455d0e8c598fc5d858ef3b8d4041f40e4e814e8b6e59bb2c998080e6414",
         "9667bf05edfecaac4be4307dd93aefd8a3ef670cb2ef64cb1ab12cce540e7d54"),
    ):
        patch = bytes([0x21, 0xfc, 0x38, fmt, 0, 0xf0, 0xf0, 0, 0, 0, 0, 0, loop, 0, end, 4])
        voice = bytes.fromhex("43 79 06 7f 01 7c 01 01 00 01") + packed(patch) + b"\xf7"
        records = (sample, voice) if before else (voice, sample)
        setup = bytes.fromhex("f0 06 43 79 06 7f 7f f7") + b"".join(
            bytes([240, len(x)]) + x for x in records)
        seq = bytes.fromhex("00 f0 07 43 79 06 7f 00 60 f7 00 b1 00 7c 00 b1 20 01 "
                            "00 c1 01 00 91 3c 64 20")
        seq += bytes.fromhex("08 e1 00 60 28 ff 2f 00" if bend else "30 ff 2f 00")
        for model, expected in ((2, ma2), (3, ma3)):
            check(f"wt{model}-{fmt}-{end}-{loop}", seq, expected,
                  setup=chunk(b"Mtsu", setup), model=model)

def ma5_stream_lanes(renderer, folder):
    """Original PCM for three simultaneous or staggered mono triggers."""
    from binascii import crc_hqx

    clips = [chunk(b"Mwa" + bytes([i+1]), bytes.fromhex("20 1f 40") +
                   bytes([128+i])*1200) for i in range(3)]

    def check(mode, seq, expected, label, count=3):
        setup = b"" if mode is None else chunk(
            b"Mtsu", bytes.fromhex("f0 07 43 79 07 7f 07") + bytes([mode, 247]))
        track = bytes([2, 0, 2, 2]) + bytes(16) + setup + chunk(b"Mtsq", seq) + chunk(b"Mtsp", b"".join(clips[:count]))
        cue = chunk(b"OPDA", chunk(b"Pro\x05", bytes(11) + bytes([100])))
        header = chunk(b"CNTI", bytes([0, 0x34, 1, 0, 0]))
        score = chunk(b"MMMD", header + cue + chunk(b"MTR\6", track) + bytes(2))
        src = folder / f"lanes-{label}.mmf"
        src.write_bytes(score[:-2] + (crc_hqx(score[:-2], 65535) ^ 65535).to_bytes(2, "big"))
        dst = src.with_suffix(".wav")
        run([renderer, "--ma5-mix=x86", src, dst], check=True, capture_output=True)
        with wave.open(str(dst)) as wav:
            assert wav.getnframes() == 19200
            assert sha256(wav.readframes(19200)).hexdigest() == expected, label

    two = "2763bb62d335fcb501ada1e784b46b76fe993bc908bd38c591ebaae0eca6effb"
    for mode, gap, expected in (
        (0, 5, sha256(bytes(19200*4)).hexdigest()),
        (1, 5, "0996eb10bdb378071b5625da3680e5c993986d33f81555a4ff0bc37b8af2691c"),
        (2, 0, "5ce52a51ff8755dc10cca2fa9c6882a5d8d7984b2cd875f8147bda7bd39a9eed"),
        (2, 5, two), (3, 5, two), (None, 5, two),
    ):
        seq = bytes.fromhex("00 f0 07 43 79 07 7f 00 64 f7 00 ff 00")
        channels = (9, 11, 12)
        for ch in channels:
            seq += bytes([0, 176+ch, 0, 125, 0, 176+ch, 32, 0, 0, 192+ch, 0])
        for i, ch in enumerate(channels):
            seq += bytes([gap if i else 0, 144+ch, i, 100, 60-10*i])
        seq += bytes([100-2*gap, 255, 47, 0])
        check(mode, seq, expected, f"{mode}-{gap}")

    # M5_EmuSmw5 0xd8850 schedules by channel and clip. A prefilled
    # first lane forces the last trigger to steal it, reversing the
    # order of the two live copies relative to the physical lanes.
    for mode, prefill, ch, key, gate, expected in (
        (1, False, 11, 0, 40, "e83f148f42a3942cf9bb96f805834ea04dfb4d8c84fbdf983b94edd90d422b65"),
        (1, False, 9, 0, 10, "d9fc6ee216a2767da00fb28e4e15a161130fb66962b217fe25e78dfc9e113eea"),
        (1, False, 9, 0, 40, "6902d92f5ed4167f9d1f59eac53140fcac2ba411194f0f84d4f47a9b58906ffb"),
        (1, False, 9, 1, 40, "d1e15f6bf1c475f8fd202f9880ddc076828a11af44e619f5a33168dd11c2d43e"),
        (2, False, 11, 0, 40, "bc685f2d58b1f6f9b1f0822c2cb6a10ed7b3981f3d1c73d9626d55bee64ad2b8"),
        (2, False, 9, 0, 10, "ec14eb2b20dec5bf0d5d046271ce0abccbba3c952dc149cabc7cba02b3d4d4cd"),
        (2, False, 9, 0, 40, "bc685f2d58b1f6f9b1f0822c2cb6a10ed7b3981f3d1c73d9626d55bee64ad2b8"),
        (2, False, 9, 1, 40, "03b32a2e9caf40142c5afebe9a730991a4a27cf418bda1f95484f02735d19bd5"),
        (2, True, 9, 0, 10, "529a031ba6ddc44e09a5fb9d0dfba5aeac631f56071afc03e68bebeff77f9dec"),
        (2, True, 9, 0, 40, "638497a618429c0226e51e9cbb0f687b025735333d4d088adad7c0b1d79e2d0e"),
    ):
        seq = bytes.fromhex("00 f0 07 43 79 07 7f 00 64 f7 00 ff 00")
        for c in (9, 11):
            seq += bytes([0, 176+c, 0, 125, 0, 176+c, 32, 0, 0, 192+c, 0])
        if prefill:
            seq += bytes([0, 153, 1, 90, 70])
        seq += bytes([5 if prefill else 0, 153, 0, 100, 30, 10, 144+ch, key, 80, gate,
                      85 if prefill else 90, 255, 47, 0])
        check(mode, seq, expected, f"gate-{mode}-{prefill}-{ch}-{key}-{gate}", 2)

    # Reusing one mono lane at a double key-off leaves the other
    # lane audible until the next millisecond. Vary the second gate
    # by one tick and reverse the order of the first two samples.
    for key, first, gate, expected in (
        (0, 0, 30, "180cf2188011e108cf4b2760748914e34ad455b80c2450a720eef21d7f091740"),
        (1, 0, 30, "3126c3ce1929374e47aca8472449fca0690f6b61d7f8aa0cc70b73773fbe18e7"),
        (2, 0, 29, "94fc3123e95867a96d0390e40825864e7043c5f1b412d5963f0361198e23621f"),
        (2, 0, 30, "ba73db97762923b521f5d6f0d53f1a6c97c206710fe93ce362c231bdab53e5df"),
        (2, 0, 31, "c9b3667e78ed4f4f52cf2e025990296c16c9fac651961931d20b08bd224512e0"),
        (2, 1, 30, "5b1c221108f33632c8a66fbd7264f3efb830768a7033fbbe02a0269fb6d78de9"),
    ):
        seq = bytes.fromhex("00 f0 07 43 79 07 7f 00 64 f7 00 ff 00")
        for c in (9, 11):
            seq += bytes([0, 176+c, 0, 125, 0, 176+c, 32, 0, 0, 192+c, 0])
        seq += bytes([0, 153, first, 100, 30, 0, 153, 1-first, 90, gate,
                      30, 153, key, 80, 35, 70, 255, 47, 0])
        check(2, seq, expected, f"double-{key}-{first}-{gate}")


def ma5_timer_tracks(renderer, folder):
    """Cross the first timer carry for each measured MTR timebase."""
    from binascii import crc_hqx

    def delta(ticks):
        if ticks < 128:
            return bytes([ticks])
        return bytes([128 | (ticks >> 7), ticks & 127])

    # The two duration codes share the 0x9000 hardware clock. The note
    # lengths still follow the individual track's gate units.
    for code, unit, expected in (
        (16, 10, "83601a2c056df2b012ce39855abbd3605550fdb5c97733a7c60f0fe195420765"),
        (17, 20, "b1c7e95be529af98cfa41a7d360f5c63f5065bf7d028beb015b7b84a7c61221b"),
    ):
        seq = bytes.fromhex("00 f0 07 43 79 07 7f 00 64 f7 00 ff 00 00 c0 00 00 90 3c 64 0a")
        for gap in (8200, 8200, 200):
            seq += delta(gap // unit) + bytes([144, 64, 100, 5])
        seq += delta(400 // unit) + bytes.fromhex("ff 2f 00")
        setup = chunk(b"Mtsu", bytes.fromhex("f0 07 43 79 07 7f 07 00 f7"))
        cue = chunk(b"OPDA", chunk(b"Pro\x05", bytes(8) + (17000 // unit).to_bytes(4, "big")))
        track = bytes([2, 0, code, code, 0]) + bytes([64])*15 + setup + chunk(b"Mtsq", seq)
        header = chunk(b"CNTI", bytes([0, 0x34, 1, 0, 0]))
        score = chunk(b"MMMD", header + cue + chunk(b"MTR\6", track) + bytes(2))
        src = folder / f"timer-{code}.mmf"
        src.write_bytes(score[:-2] + (crc_hqx(score[:-2], 65535) ^ 65535).to_bytes(2, "big"))
        dst = src.with_suffix(".wav")
        run([renderer, "--ma5-mix=x86", src, dst], check=True, capture_output=True)
        with wave.open(str(dst)) as wav:
            assert wav.getnframes() == 815952
            assert sha256(wav.readframes(wav.getnframes())).hexdigest() == expected

    for code, ticks, elapsed in ((2, 2049, 8195), (3, 1639, 8195),
                                 (3, 3276, 16380), (3, 3277, 16384)):
        seq = bytes([0, 0x91, 60, 100, 20, 128 | (ticks >> 7), ticks & 127,
                     0xff, 47, 0])
        track = bytes([2, 0, code, code]) + bytes(16) + chunk(b"Mtsq", seq)
        src = folder / f"timer-{code}-{ticks}.mmf"
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", chunk(b"MTR\0", track) + bytes(2)))
        run([renderer, "--ma5-mix=x86", src, dst], check=True, capture_output=True)
        with wave.open(str(dst)) as wav:
            assert wav.getnframes() == elapsed * 48, (code, ticks, wav.getnframes())


def cue_start(renderer, folder):
    """A pre-cue key must not leak into the first block or allocate a slot."""
    def render(prefix, program):
        seq = (bytes([0, 0xc1, program]) + prefix
               + bytes.fromhex("10 91 40 64 20 30 ff 2f 00"))
        track = bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq)
        cue = chunk(b"OPDA", chunk(b"Pro\x05", bytes(7) + b"\x10" + bytes(3) + b"\x40"))
        src = folder / f"cue{len(prefix)}-{program}.mmf"
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", cue + chunk(b"MTR\0", track) + bytes(2)))
        run([renderer, "--ma5-mix=x86", src, dst], check=True)
        with wave.open(str(dst)) as wav:
            assert wav.getnframes() == 48 * 4 * 48
            return wav.readframes(wav.getnframes())
    clean = render(b"", 25)
    assert any(clean) and clean != render(b"", 0)
    assert clean == render(bytes.fromhex("00 91 28 64 34"), 25)

def extended_wt(renderer, folder):
    """Seventeen held drum keys must reach the second WT page on type 38."""
    def render(content):
        keys = (31, 33, 35, 36, 38, 40, 41, 43, 45, 47, 48, 49, 50, 51, 52, 55, 57)
        seq = b"".join(bytes([0, 0x99, key, 80, 64]) for key in keys)
        track = bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq + b"\x50\xff\x2f\0")
        header = chunk(b"CNTI", bytes([0, content, 1, 0, 0]))
        src = folder / f"wt{content}.mmf"
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", header + chunk(b"MTR\0", track) + bytes(2)))
        result = run([renderer, "--ma5-mix=x86", src, dst], check=True,
                     capture_output=True, text=True)
        info = dict(item.split("=") for item in result.stdout.split() if "=" in item)
        assert int(info["wt"]) == len(keys)
        before = dst.read_bytes()
        again = run([renderer, "--ma5-mix=x86", src, dst], capture_output=True)
        assert again.returncode != 0 and dst.read_bytes() == before
        return int(info["steals"])
    assert render(0x37) == 1 and render(0x38) == 0

def idle_master(renderer, folder):
    """The channel must finish its gain ramp before its first note."""
    def render(initial):
        master = bytes.fromhex("f0 07 43 79 07 7f 00")
        seq = (bytes([0]) + master + bytes([initial, 247, 8]) + master
               + bytes.fromhex("6e f7 10 91 3c 64 20 30 ff 2f 00"))
        track = bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq)
        src = folder / f"idle{initial}.mmf"
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", chunk(b"MTR\0", track) + bytes(2)))
        run([renderer, "--ma5-mix=x86", src, dst], check=True)
        with wave.open(str(dst)) as wav:
            return wav.readframes(wav.getnframes())
    steady = render(110)
    assert any(steady) and render(0) == steady, "Idle MA5 master ramp mismatch"

def cue_stream_tail(renderer, folder):
    """An explicit stop mutes synthesis one ms before the stream latch."""
    for fmt, early, latched in (
        (32, "8947c9435fc40d683571677d8c04daf15ee823fdd072fce589acbf12208335bf",
         "c58e5be53ad2d42e39115084f71b3946f9d1fd79cc334406e488a47e759fa761"),
        (160, "66db87b0f49f46a19fe4192f5b432fc81c4e60baea5a2244864c7810c60a04ed",
         "76f49d80b967806519727ac38b2b6a48225ce39685c0cb6bf931c87521efd009"),
    ):
        for gate in (24, 25, 40):
            seq = (bytes.fromhex("00 b9 00 7d 00 b9 20 00 00 c9 00 00 99 01 64") +
                   bytes([gate, 45, 255, 47, 0]))
            audio = chunk(b"Mwa\2", bytes([fmt, 31, 64, 119]) + bytes([128])*2047)
            track = (bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq) +
                     chunk(b"Mtsp", audio))
            cue = chunk(b"OPDA", chunk(b"Pro\5", bytes(11) + bytes([25])))
            cnti = chunk(b"CNTI", bytes.fromhex("00 34 01 00 00"))
            src = folder / f"stream-tail-{fmt}-{gate}.mmf"
            src.write_bytes(chunk(b"MMMD", cnti + cue + chunk(b"MTR\6", track) + bytes(2)))
            dst = src.with_suffix(".wav")
            run([renderer, "--ma5-mix=x86", src, dst], check=True)
            with wave.open(str(dst)) as wav:
                assert wav.getnframes() == (4800 if gate < 25 else 4848)
                pcm = wav.readframes(wav.getnframes())
                assert sha256(pcm).hexdigest() == (early if gate < 25 else latched)

def natural_stream_tail(renderer, folder):
    """Check gate deadlines before, at and after the natural end marker."""
    cases = (
        (160, 44, 8640, "21ef706586efd400ae84ca3b31433e28502676962f3013792c4b8811766ff562"),
        (160, 45, 8688, "94c03ba7df3368ed3efad8bb69da2d0b0e2201b7d040f40b2f8e3083cebc14d0"),
        (160, 46, 12768, "61f5ebb71f5798becf2e8a067238f935cb6daa666a38d5ae36868757cc13874d"),
        (32, 44, 8640, "293b13b4457ca9044ad159ce84acba96b78298de9c065b2c3ea88c733f265329"),
        (32, 45, 8688, "1e969a88e3c4b5e243c8b02a302d0cf5cb19a5018147e1f1ff08077ce29a5ef7"),
        (32, 46, 25440, "6c56b40ec118bf23bf00a3e585a72348b3631841535f1c69f4e6505937ccafdc"),
    )
    latched = {fmt: digest for fmt, gate, _, digest in cases if gate == 45}
    for fmt, gate, frames, digest in cases:
        seq = (bytes.fromhex("00 b9 00 7d 00 b9 20 00 00 c9 00 00 99 01 64") +
               bytes([gate, 45, 255, 47, 0]))
        audio = chunk(b"Mwa\2", bytes([fmt, 31, 64, 119]) + bytes([128])*2047)
        track = bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq) + chunk(b"Mtsp", audio)
        cnti = chunk(b"CNTI", bytes.fromhex("00 34 01 00 00"))
        # A stop outside the song is ignored. Exactly at EOF the hardware
        # mutes a still-playing lane after one more 48-frame block.
        for stop in (180, 45):
            size, expected = frames, digest
            if stop == 45 and gate == 46:
                size, expected = 8688, latched[fmt]
            cue = chunk(b"OPDA", chunk(b"Pro\5", bytes(11) + bytes([stop])))
            src = folder / f"natural-tail-{fmt}-{gate}-{stop}.mmf"
            src.write_bytes(chunk(b"MMMD", cnti + cue + chunk(b"MTR\6", track) + bytes(2)))
            dst = src.with_suffix(".wav")
            run([renderer, "--ma5-mix=x86", src, dst], check=True)
            with wave.open(str(dst)) as wav:
                assert wav.getnframes() == size
                assert sha256(wav.readframes(size)).hexdigest() == expected


def hv_stream_clock(renderer, folder):
    # Move the stream 0, 4, 8, 12 and 16 ms after HV selection. Keep
    # the same clip, note velocity, gate and absolute stream start times.
    seq = bytearray.fromhex("00 f0 07 43 79 07 7f 00 69 f7 00 b9 00 7d "
                            "00 b9 20 00 00 c9 00 00 ff 00")
    for offset in (0, 1, 2, 3, 4, 0):
        seq.extend((0x81, 22-offset, 0xdf, 0, offset, 0x99, 1, 100, 120))
    seq.extend(bytes.fromhex("85 6e ff 2f 00"))
    audio = chunk(b"Mwa\2", bytes.fromhex("20 1f 40 77") + bytes([128])*1409)
    script = chunk(b"Msc\0", b"HV#JX0B1" + "と－－－－－－".encode("cp932"))
    track = (bytes([2, 0, 2, 2]) + bytes(15) + b"\x80" +
             chunk(b"Mtsq", seq) + chunk(b"Mtsp", audio))
    for channel in (15, 14):
        hv = chunk(b"Mhvs", b"CH\0\1" + bytes([channel])) + chunk(b"Mhsc", script)
        src = folder / f"clock{channel}.mmf"
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", chunk(b"MTR\6", track + chunk(b"Mthv", hv)) + bytes(2)))
        run([renderer, "--ma5-mix=x86", src, dst], check=True)
        with wave.open(str(dst)) as wav:
            frames = memoryview(wav.readframes(wav.getnframes())).cast("I")
        ends = [max(i for i in range(580*48) if frames[t*48+i]) + 1
                for t in range(600, 3601, 600)]
        expected = [17376, 17184, 17952, 17760, 17568, 17376] if channel == 15 else [18144]*6
        assert ends == expected, (channel, ends)

def hv_fractional_stream_clock(renderer, folder):
    """A short stream starts after the 575th speech tick."""
    seq = bytes.fromhex("00 f0 07 43 79 07 7f 00 69 f7 00 b9 00 7d "
                        "00 b9 20 00 00 c9 00 00 ff 00 81 16 df 00 "
                        "96 3c 99 01 64 78 85 6e ff 2f 00")
    audio = chunk(b"Mwa\2", bytes.fromhex("20 1f 40 77") + bytes([128])*1409)
    script = chunk(b"Msc\0", b"HV#JX0B1L1S25\x82\xc6" + b"-"*19)
    hv = chunk(b"Mhvs", b"CH\0\1\x0f") + chunk(b"Mhsc", script)
    track = (bytes([2, 0, 2, 2]) + bytes(15) + b"\x80" + chunk(b"Mtsq", seq)
             + chunk(b"Mtsp", audio) + chunk(b"Mthv", hv))
    src = folder / "fractional.mmf"
    src.write_bytes(chunk(b"MMMD", chunk(b"MTR\6", track) + bytes(2)))
    dst = src.with_suffix(".wav")
    run([renderer, "--ma5-mix=x86", src, dst], check=True)
    with wave.open(str(dst)) as wav:
        frames = memoryview(wav.readframes(wav.getnframes())).cast("I")
    active = [i for i, sample in enumerate(frames) if sample]
    assert active == list(range(580992, 598224))
    # Start both voices together. The longer payload has not cleared
    # the quantized read cursor when the speech service first checks it.
    seq = seq.replace(bytes.fromhex("96 3c 99 01 64 78 85 6e"),
                      bytes.fromhex("00 99 01 64 97 38 9a 00"))
    for size, end in ((45984, 580944), (46000, 581184)):
        audio = chunk(b"Mwa\2", bytes.fromhex("20 1f 40 77") + bytes([128])*(size-1))
        track = (bytes([2, 0, 2, 2]) + bytes(15) + b"\x80" + chunk(b"Mtsq", seq)
                 + chunk(b"Mtsp", audio) + chunk(b"Mthv", hv))
        src = folder / f"continuous{size}.mmf"
        src.write_bytes(chunk(b"MMMD", chunk(b"MTR\6", track) + bytes(2)))
        dst = src.with_suffix(".wav")
        run([renderer, "--ma5-mix=x86", src, dst], check=True)
        with wave.open(str(dst)) as wav:
            frames = memoryview(wav.readframes(wav.getnframes())).cast("I")
        assert not any(frames[:28848]) and all(frames[28848:end])
        assert len(frames) > end and not any(frames[end:])


def hv_payload_boundary(renderer, folder, rate):
    """Sweep six mono payload sizes across the 200 ms boundary."""
    seq = bytearray.fromhex("00 f0 07 43 79 07 7f 00 69 f7 00 b9 00 7d "
                            "00 b9 20 00 00 c9 00 00 ff 00")
    audio = bytearray()
    for i in range(6):
        seq.extend((0x81, 22, 0xdf, 0, 0, 0x99, i+1, 100, 120))
        data = b"\x20" + rate.to_bytes(2, "big") + b"\x77" + bytes([128]) * (rate//10-2+i)
        audio.extend(chunk(b"Mwa" + bytes([i+2]), data))
    seq.extend(bytes.fromhex("85 6e ff 2f 00"))
    track = (bytes([2, 0, 2, 2]) + bytes(15) + b"\x80" +
             chunk(b"Mtsq", seq) + chunk(b"Mtsp", audio))
    for speed in (50, 57):
        text = f"HV#JX0B1S{speed}とと".encode("cp932")
        hv = chunk(b"Mhvs", b"CH\0\1\x0f") + chunk(b"Mhsc", chunk(b"Msc\0", text))
        src = folder / f"payload{rate}-{speed}.mmf"
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", chunk(b"MTR\6", track + chunk(b"Mthv", hv)) + bytes(2)))
        run([renderer, "--ma5-mix=x86", src, dst], check=True)
        with wave.open(str(dst)) as wav:
            frames = memoryview(wav.readframes(wav.getnframes())).cast("I")
        ends = [max(i for i in range(480*48) if frames[t*48+i]) + 1
                for t in range(600, 3601, 600)]
        late = 10656 if rate == 8000 else 9888
        if speed == 50:
            assert ends == [9696]*2 + [late]*4, ends
        else:
            assert min(ends) >= late, ends


def al_plain_fm(renderer, folder):
    """The AL channel also retunes overlapping ordinary FM notes in place."""
    results = []
    for name, setup in (("al", "00 f0 07 43 79 07 7f 0d 00 f7"),
                        ("mono", "00 b0 7e 01"), ("poly", "")):
        seq = bytes.fromhex(setup + " 00 90 5f 58 1d 11 90 5d 58 1d 40 ff 2f 00")
        track = bytes([2, 0, 2, 2]) + bytes(16) + chunk(b"Mtsq", seq)
        src = folder / f"{name}.mmf"
        dst = src.with_suffix(".wav")
        src.write_bytes(chunk(b"MMMD", chunk(b"MTR\6", track) + bytes(2)))
        run([renderer, "--ma5-mix=x86", src, dst], check=True)
        results.append(dst.read_bytes()[44:])
    assert any(results[0]) and results[0] == results[1] != results[2]


def stream_key_score(note, fmt=32, rate=8000, size=None, duplicate=None, extra=None):
    # A short FM note keeps otherwise silent boundary cases renderable.
    seq = (bytes.fromhex("00 f0 07 43 79 06 7f 00 2d f7 00 90 3c 40 05 "
                         "00 bf 00 7d 00 bf 20 00 00 cf 00 06 9f")
           + bytes([note,127,32,40,255,47,0]))
    clip = note+1 if note < 13 else max(1, note-78)
    payload = bytes([119])*size if size is not None else bytes([119])+bytes([128])*620
    audio = chunk(b"Mwa"+bytes([clip]), bytes([fmt])+rate.to_bytes(2, "big")+payload)
    if duplicate is not None:
        first, second, reverse = duplicate
        audio = b"".join(chunk(b"Mwa"+bytes([clip]), bytes([32, 31, 64])+
                               bytes([119 if i == reverse else 165])*length)
                         for i, length in enumerate((first, second)))
    if extra is not None:
        tag, declared, actual, before = extra
        header = bytes.fromhex(tag)+declared.to_bytes(4, "big")
        data = (header+bytes(max(0, actual-8)))[:actual]
        audio = data+audio if before else audio+data
    track = bytes([2,0,2,2])+bytes(16)+chunk(b"Mtsq",seq)+chunk(b"Mtsp",audio)
    info = chunk(b"CNTI",bytes([0,0x32,1,0,0]))
    return chunk(b"MMMD",info+chunk(b"MTR\5",track)+bytes(2))


def atr_cue_score(case, rate, mixed, *, tick=2, stop_offset=12, terminated=True):
    def record(tag, value):
        return tag+value.to_bytes(4, "big")+b","

    start = record(b"st:", 3)
    stop = record(b"sp:", stop_offset)
    items = (start, stop, stop+start, start+stop, record(b"st:", 0)+start,
             record(b"st:", 6), record(b"st:", 9), record(b"sp:", 9),
             record(b"st!", 3), record(b"xx:", 3)+start, None, record(b"st:", 0),
             record(b"st:", 0xffffffff), record(b"sp:", 0xffffffff), start[:7],
             record(b"sp:", 19), start+record(b"sp:", 9))
    cue = chunk(b"AspI", items[case]) if items[case] else b""
    seq = bytes([0,255,0,10,255,0,12,1,10,20,2,12,20,255,0])
    if terminated:
        seq += bytes(4)
    audio = chunk(b"Awa"+bytes([1]), bytes([119])*640)+chunk(b"Awa"+bytes([2]), bytes([165])*640)
    track = bytes([0,0,rate,0,tick,tick])+cue+chunk(b"Atsq", seq)+audio
    mtr = b""
    if mixed:
        melody = bytes.fromhex("00 00 31 00 00 00 30 00 00 00 3a 40 00 00 32 02 "
                               "00 36 50 55 ff 00 00 00 00 00")
        tone = bytes.fromhex("ff f0 12 43 03 00 00 00 60 01 14 52 f4 3a a0 14 62 f7 00 a0 f7")
        mtr = chunk(b"MTR"+bytes([1]), bytes([0,0,2,2,0,0])+chunk(b"Mtsu", tone)+chunk(b"Mtsq", melody))
    return chunk(b"MMMD", chunk(b"CNTI", bytes([0,0,128,0,0]))+mtr+chunk(b"ATR"+bytes(1), track)+bytes(2))


def atr_directory_score(case, rate, mixed, *, truncated=False, order=False):
    seq = bytes.fromhex("00 00 31 00 00 00 30 00 00 00 3a 40 19 00 32 02 "
                        "00 36 04 05 ff 00 00 00 00 00")
    tone = bytes.fromhex("ff f0 12 43 03 00 00 00 60 01 14 52 f4 3a a0 14 62 f7 00 a0 f7")
    mtr = chunk(b"MTR"+bytes([1]), bytes([0, 0, 2, 2, 0, 0])+
                chunk(b"Mtsu", tone)+chunk(b"Mtsq", seq)) if mixed else b""
    end = bytes(3) if truncated else bytes([255, 0])+bytes(4)
    q, r = (chunk(b"Atsq", bytes([0, slot, 20, 30])+end) for slot in (1, 2))

    def wave_data(slot, value, length=640):
        return chunk(b"Awa"+bytes([slot]), bytes([value])*length)

    a, b, c = wave_data(1, 119), wave_data(1, 165), wave_data(2, 165)
    if order:
        def atr(number, samples):
            header = bytes([0, 0, rate, 0, 2, 2])
            return chunk(b"ATR"+bytes([number]), header+q+samples)

        first, second, other = atr(0, a), atr(0, b), atr(1, b)
        tracks = (mtr+other, other+mtr, mtr+first+second, mtr+second+first,
                  first+mtr+second, mtr+first+other, mtr+other+first, first+mtr,
                  mtr+atr(255, b))
        return chunk(b"MMMD", chunk(b"CNTI", bytes([0, 0, 128, 0, 0]))+tracks[case]+bytes(2))

    parts = (q+a, q+a+b, q+b+a, q+r+a+c, r+q+a+c, q+a+bytes(7), q+a+bytes(8),
             a+q, q+a+wave_data(63, 0, 8), q+a+wave_data(0, 0, 8), q+a, q+a)
    flags = {10: 1, 11: 15}.get(case, 0)
    track = bytes([0, 0, rate, flags, 2, 2])+parts[case]
    return chunk(b"MMMD", chunk(b"CNTI", bytes([0, 0, 128, 0, 0]))+
                 mtr+chunk(b"ATR"+bytes(1), track)+bytes(2))


def atr_volume_score(rate, level):
    seq=bytes([0,0,55,level,10,255,0,12,1,10,20,255,0])+bytes(4)
    cue=chunk(b"AspI",b"st:"+bytes([0,0,0,7])+b",")
    audio=chunk(b"Awa"+bytes([1]),bytes([119])*640)
    track=bytes([0,0,rate,0,2,2])+cue+chunk(b"Atsq",seq)+audio
    return chunk(b"MMMD", chunk(b"CNTI",bytes([0,0,128,0,0]))+chunk(b"ATR"+bytes(1),track)+bytes(2))


def hps_setup_end(renderer, folder):
    """SCH-W300 uses 7f as the last byte of its 43 03 tone records."""
    for model, digest in ((2, "98719467dbbdbee52aeab8f837bb99fc66597d79f030fb6efe97641a0ff465b5"),
                          (3, "86f5fcf5275963adb058a271603f563c7541eccec77d47c948d35db6535168ff")):
        flags = ["--ma3"] if model == 3 else []
        for end in (127, 247):
            score = bytearray(hps_directory_score(0, 2))
            score[score.index(b"Mtsu")+8+20] = end
            src = folder / f"hps-end-{model}-{end}.mmf"
            src.write_bytes(score)
            wav = src.with_suffix(".wav")
            run([renderer, *flags, src, wav], capture_output=True, check=True)
            assert sha256(wav.read_bytes()).hexdigest() == digest


def hps_empty_slots(renderer, folder):
    """MTR0 placeholders cannot shadow MTR1 or ATR0 regardless of ordering."""
    cue = b"st:" + bytes(4) + b",sp:" + bytes.fromhex("ff ff ff fc") + b","
    empty = chunk(b"MTR\0", bytes([0, 0, 2, 2, 170, 170]) +
                  chunk(b"MspI", cue) + chunk(b"Mtsq", b""))
    for mixed in (0, 1):
        base = atr_directory_score(0, 16, mixed)
        tracks = base[21:-2]
        for model in (2, 3):
            cmd = [renderer] + (["--ma3"] if model == 3 else [])
            for case, parts in enumerate((tracks, empty+tracks, tracks+empty*2)):
                name = f"empty-slot-{mixed}-{model}-{case}"
                src, out = folder/(name+".mmf"), folder/(name+".wav")
                src.write_bytes(chunk(b"MMMD", base[8:21]+parts+bytes(2)))
                run(cmd+[src, out], check=True, capture_output=True)
                if case == 0:
                    expected = out.read_bytes()
                else:
                    assert out.read_bytes() == expected, name


def hps_marker_score(case, gate, number, legacy18=None):
    seq = (bytes.fromhex("00 00 31 00 00 00 30 00 00 00 3a 40 19 00 32 02 00 36")
           + bytes([gate]) + bytes.fromhex("05 ff 00 0a 37 04 10 ff 00 00 00 00 00"))
    if legacy18 == "quiet":
        tone = bytes.fromhex("ff f0 12 43 02 00 00 00 60 01 14 52 f4 3a a0 14 62 f7 00 a0 f7")
    elif legacy18 == "audible":
        tone = bytes.fromhex("ff f0 12 43 02 00 00 00 01 20 13 c0 40 20 13 c0 00 00 00 00 f7")
    elif number:
        tone = bytes.fromhex("ff f0 12 43 03 00 00 00 60 01 14 52 f4 3a a0 14 62 f7 00 a0 f7")
    else:
        tone = bytes.fromhex("ff f0 13 43 02 00 00 00 01 20 13 c0 40 20 13 c0 00 00 00 00 00 f7")

    def record(tag, offset):
        return tag + offset.to_bytes(4, "big") + b","

    start, stop = record(b"st:", 0), record(b"sp:", 22)
    items = (start, start+stop, stop+start, start+record(b"sp:", 28),
             start+record(b"sp:", 23), start+record(b"sp:", 19)+stop,
             record(b"st:", 16)+start+stop, b"PA:"+bytes(8)+b","+start+stop)
    track = (bytes([0, 0, 2, 2, 0, 0]) + chunk(b"MspI", items[case])
             + chunk(b"Mtsu", tone) + chunk(b"Mtsq", seq))
    return chunk(b"MMMD", chunk(b"CNTI", bytes([0, 0, 128, 0, 0])) +
                 chunk(b"MTR"+bytes([number]), track)+bytes(2))


def hps_directory_score(case, tick):
    seq = bytes.fromhex("00 00 31 00 00 00 30 00 00 00 3a 40 19 00 32 02 "
                        "00 36 04 05 ff 00 00 00 00 00")
    tone = bytes.fromhex("ff f0 12 43 03 00 00 00 60 01 14 52 f4 3a a0 14 62 f7 00 a0 f7")
    a = chunk(b"Mtsq", seq)
    b = chunk(b"Mtsq", seq.replace(bytes([54, 4]), bytes([55, 4])))
    setup = chunk(b"Mtsu", tone)
    parts = (setup+a, setup+a+b, setup+b+a, setup+a+bytes(7), setup+a+bytes(8),
             a+setup, setup+setup+a)
    track = bytes([0, 0, tick, tick, 0, 0])+parts[case]
    return chunk(b"MMMD", chunk(b"CNTI", bytes([0, 0, 128, 0, 0]))+
                 chunk(b"MTR"+bytes([1]), track)+bytes(2))


def mobile_directory_score(case, tick):
    seq = bytes.fromhex("00 f0 07 43 79 06 7f 00 2d f7 00 90 3c 40 05 "
                        "00 bf 00 7d 00 bf 20 00 00 cf 00 06 9f 00 7f 20 28 ff 2f 00")
    score = chunk(b"Mtsq", seq)
    octave = chunk(b"Mtsq", seq.replace(bytes([60, 64]), bytes([72, 64])))

    def samples(slot, value):
        payload = bytes([32, 31, 64])+bytes([value])*320
        return chunk(b"Mtsp", chunk(b"Mwa"+bytes([slot]), payload))

    a, missing, b = samples(1, 119), samples(2, 165), samples(1, 165)
    parts = (octave+score+a, score+octave+a, score+a+missing, score+missing+a,
             score+a+b, score+b+a, score+a+bytes(7), score+a+bytes(8),
             score+missing, score+chunk(b"Xext", bytes(9))+a, a+score, score+a)
    track = bytes([2, 0, tick, tick])+bytes(16)+parts[case]
    return chunk(b"MMMD", chunk(b"CNTI", bytes([0, 0x32, 1, 0, 0]))+
                 chunk(b"MTR"+bytes([5]), track)+bytes(2))


def paired_stream_score(a, b, first, second, gate1, gate2, mode, *, triple=False):
    seq = bytes.fromhex("00 f0 07 43 79 06 7f 00 2d f7")
    for key, pan in ((a, 0), (b, 127)):
        seq += bytes.fromhex("00 f0 09 43 79 06 7f 0b") + bytes([key, 0, pan, 247])
    pair = bytes.fromhex("f0 09 43 79 06 7f 08")
    seq += bytes(1) + pair + bytes([0, a, b, 247])
    seq += bytes.fromhex("00 bf 00 7d 00 bf 20 00 00 cf 00 01 9f") + bytes([first, 127, gate1])
    if mode:
        seq += bytes([6]) + pair + bytes([1, a, b, 247])
        if mode == 2:
            seq += bytes(1) + pair + bytes([0, b, 3, 247])
    if second >= 0:
        seq += bytes([0 if mode else 6, 159, second, 113, gate2])
    if triple:
        seq += bytes([5, 159, first, 105, 41])
    seq += bytes([65, 255, 47, 0])
    slots = (a, b, 3) if mode == 2 else (a, b)
    audio = b"".join(chunk(b"Mwa"+bytes([slot]), bytes.fromhex("20 1f 40 77")+bytes([127+i])*1023)
                     for i, slot in enumerate(slots))
    track = bytes([2, 0, 2, 2])+bytes(16)+chunk(b"Mtsq", seq)+chunk(b"Mtsp", audio)
    return chunk(b"MMMD", chunk(b"CNTI", bytes([0, 0x32, 1, 0, 0]))+chunk(b"MTR"+bytes([5]), track)+bytes(2))


MOBILE_GROUPS = {
    "mobile_zero": 24,
    "mobile_overlap": 32,
    "mobile_steal": 16,
    "mobile_mono": 8,
    "mobile_melodic": 28,
    "mobile_bank": 28,
    "mobile_patch": 16,
    "mobile_page": 12,
    "mobile_stream_keys": 48,
    "mobile_pair": 60,
    "mobile_triple": 72,
    "mobile_length": 120,
    "mobile_duplicate": 16,
    "mobile_headers": 24,
    "mobile_directory": 34,
    "hps_directory": 14,
    "hps_marker": 64,
    "hps_legacy18": 64,
    "atr_directory": 96,
    "atr_order": 36,
    "atr_cue": 64,
    "atr_boundary": 28,
    "atr_volume": 20,
}


def mobile_releases(renderer, folder, groups=None, *, trace=False):
    """Replay synthetic HPS and Mobile scores against original waveOut digests."""
    import csv
    from verify_mobile_zero import song
    from verify_mobile_overlap import bank_case, case, melodic_case, mono_case, page_case, patch_case, steal_case
    rows = []
    for name in MOBILE_GROUPS if groups is None else groups:
        count = MOBILE_GROUPS[name]
        with (Path(__file__).parent / "native" / (name + ".csv")).open() as data:
            group = list(csv.DictReader(data))
        assert len(group) == count
        rows.extend(group)
    assert len({(r["model"], r["input_sha256"]) for r in rows}) == len(rows)
    for i, row in enumerate(rows):
        src = folder / f"release-{i}.mmf"
        wav = src.with_suffix(".wav")
        if "before_volume" in row:
            score = atr_volume_score(int(row["atr_rate"]), int(row["before_volume"]))
        elif "stop_offset" in row:
            offset, mixed, terminated = (int(row[k]) for k in ("stop_offset", "mixed", "terminated"))
            score = atr_cue_score(1, 17, mixed, stop_offset=offset, terminated=terminated)
            if terminated and offset < 15:
                # The same non-event offset is invalid without a terminator.
                invalid = folder / "bad-atr-stop.mmf"
                invalid.write_bytes(atr_cue_score(1, 17, mixed, stop_offset=offset, terminated=False))
                flags = ["--ma3"] if row["model"] == "3" else []
                rejected = run([renderer, *flags, invalid, wav], capture_output=True)
                assert rejected.returncode == 1 and not wav.exists(), row
        elif "cue_case" in row:
            params = tuple(int(row[k]) for k in ("cue_case", "rate_code", "mixed"))
            score = atr_cue_score(*params)
            if not params[2] and params[0] in (0, 5, 6):
                # Mode 0 mismatches the HPS time base. Modes 5 and 6 start later.
                invalid = folder / "bad-atr-start.mmf"
                invalid.write_bytes(atr_cue_score(params[0], params[1], True, tick=3 if params[0] == 0 else 2))
                flags = ["--ma3"] if row["model"] == "3" else []
                rejected = run([renderer, *flags, invalid, wav], capture_output=True)
                assert rejected.returncode == 1 and not wav.exists(), row
        elif "atr_order" in row:
            score = atr_directory_score(int(row["atr_order"]), int(row["rate_code"]), True, order=True)
        elif "atr_case" in row:
            params = tuple(int(row[k]) for k in ("atr_case", "rate_code", "mixed"))
            score = atr_directory_score(*params)
            invalid = folder / "truncated-atr.mmf"
            invalid.write_bytes(atr_directory_score(*params, truncated=True))
            flags = ["--ma3"] if row["model"] == "3" else []
            rejected = run([renderer, *flags, invalid, wav], capture_output=True)
            assert rejected.returncode == 1 and not wav.exists(), row
        elif "hps_marker" in row:
            score = hps_marker_score(int(row["hps_marker"]), int(row["gate"]), int(row["number"]),
                                     row.get("legacy18"))
        elif "hps_case" in row:
            score = hps_directory_score(int(row["hps_case"]), int(row["tick"]))
        elif "mtr_case" in row:
            score = mobile_directory_score(int(row["mtr_case"]), int(row["tick"]))
        elif "declared" in row:
            extra = row["tag"], int(row["declared"]), int(row["actual"]), int(row["before"])
            score = stream_key_score(0, size=320, extra=extra)
        elif "first_size" in row:
            lengths = tuple(int(row[k]) for k in ("first_size", "second_size", "reverse"))
            score = stream_key_score(0, duplicate=lengths)
        elif "size" in row and "fmt" in row:
            score = stream_key_score(0, int(row["fmt"]), int(row["rate"]), int(row["size"]))
        elif "gate1" in row:
            fields = ("a", "b", "first", "second", "gate1", "gate2", "mode")
            score = paired_stream_score(*(int(row[k]) for k in fields), triple=row.get("triple") == "1")
        elif "stream_key" in row:
            score = stream_key_score(int(row["stream_key"]))
        elif "drum" in row and "key" not in row:
            score, _ = page_case(*(int(row[k]) for k in ("drum", "program", "lsb")))
        elif "drum" in row:
            score, _ = patch_case(*(int(row[k]) for k in ("drum", "program", "lsb", "key")))
        elif "msb" in row:
            score, _ = bank_case(*(int(row[k]) for k in ("channel", "msb", "lsb")))
        elif "program" in row:
            score, _ = melodic_case(int(row["program"]), int(row["key"]))
        elif "connected" in row:
            score, _ = mono_case(int(row["connected"]), int(row["count"]))
        elif "limit" in row:
            score, _ = steal_case(*(int(row[k]) for k in ("wt", "match", "limit")))
        elif "first_wt" in row:
            score, _ = case(*(int(row[k]) for k in ("first_wt", "zero", "early", "third")))
        else:
            score = song(int(row["velocity"]), int(row["gate"]), int(row["retrigger"]),
                         row["engine"] == "WT", int(row["overlap"]))
        assert sha256(score).hexdigest() == row["input_sha256"]
        src.write_bytes(score)
        flags = ["--ma3"] if row["model"] == "3" else []
        outputs = [wav, src.with_suffix(".txt")] if trace else [wav]
        result = run([renderer, *flags, src, *outputs], capture_output=True)
        # Both renderers write the silent diagnostic. Only the MA3 WAV
        # entry reports failure for a timed score without triggers.
        no_trigger = int(row.get("no_trigger", 0))
        expected = no_trigger if row["model"] == "3" else 0
        assert result.returncode == expected, (row, result.stderr)
        if "legacy18" in row:
            assert b"patches=1 " in result.stdout and b"custom=0 " not in result.stdout
            assert (b"peak=0 " in result.stdout) == (row["legacy18"] == "quiet")
        if no_trigger:
            assert b"notes=0" in result.stdout and b"peak=0" in result.stdout
        with wave.open(str(wav)) as f:
            assert f.getnframes() == int(row["frames"]), row
        assert sha256(wav.read_bytes()).hexdigest() == row["wav_sha256"], row
    return rows


def main():
    # The stream timing tests measure the isolated stream, without speech.
    for name in ("MA5_HV_BANKS", "MA5_HV_COMMANDS", "MA5_BUS_TRACE",
                 "MA5_X86_WS15", "MA5_VM5", "MA5_VM5_USER"):
        os.environ.pop(name, None)
    root = Path(sys.argv[1] if len(sys.argv)>1 else "native").resolve()
    exe = ".exe" if os.name=="nt" else ""
    run([root/("test"+exe)],check=True)
    with TemporaryDirectory() as d:
        p = Path(d)
        hps_octave(root / ("ma2render" + exe), p)
        hps_cue(root / ("ma2render" + exe), p)
        hps_empty_slots(root / ("ma2render" + exe), p)
        hps_setup_end(root / ("ma2render" + exe), p)
        mobile_releases(root / ("ma2render" + exe), p)
        mobile_controls(root / ("ma2render" + exe), p)
        ma57 = root / ("ma57render" + exe)
        if ma57.exists():
            extended_wt(ma57, p)
            ma5_timer_tracks(ma57, p)
            ma5_stream_lanes(ma57, p)
            cue_start(ma57, p)
            idle_master(ma57, p)
            cue_stream_tail(ma57, p)
            natural_stream_tail(ma57, p)
            hv_stream_clock(ma57, p)
            hv_fractional_stream_clock(ma57, p)
            for rate in (8000, 16000):
                hv_payload_boundary(ma57, p, rate)
            al_plain_fm(ma57, p)
        src = p/"tone.mmf"
        # A nonzero delay plus three zeros leaves an incomplete event.
        # Both original loaders reject that ending with -20.
        bad = p/"incomplete-hps.mmf"
        tone = bytes.fromhex("ff f0 12 43 03 00 00 00 60 01 14 52 f4 3a a0 14 62 f7 00 a0 f7")
        prefix = bytes.fromhex("00 00 30 00 00 21 40 60")
        broken = (bytes([0, 0, 2, 2, 0, 0]) + chunk(b"Mtsu", tone) +
                  chunk(b"Mtsq", prefix + bytes(3)))
        bad.write_bytes(chunk(b"MMMD", chunk(b"CNTI", bytes([0, 0, 128, 0, 0])) +
                              chunk(b"MTR\x01", broken) + bytes(2)))
        seq = prefix + bytes.fromhex("ff 00 00 00 00 00")
        def one_note(info=True, setup=True):
            track = bytes([0,0,2,2,0,0]) + chunk(b"Mtsu",tone)*setup + chunk(b"Mtsq",seq)
            cnti = chunk(b"CNTI", bytes([0, 0, 128, 0, 0]))*info
            return chunk(b"MMMD", cnti + chunk(b"MTR\x01",track) + bytes(2))
        valid_hps = one_note()
        incomplete = (one_note(False,False), one_note(False), one_note(setup=False))
        for model, rate in [(2,44100),(3,48000)]:
            out = p/str(model)
            wav, log, state = [out.with_suffix(s) for s in (".wav",".txt",".bin")]
            cmd = [root/("ma2render"+exe)]+(["--ma3"] if model==3 else [])
            assert run(cmd+[bad, p/f"incomplete-{model}.wav"], capture_output=True).returncode != 0
            for missing in incomplete:
                src.write_bytes(missing)
                assert run(cmd+[src,wav],capture_output=True).returncode==1 and not wav.exists()
            src.write_bytes(valid_hps)
            run(cmd+[src,wav,log,state],check=True)
            with wave.open(str(wav)) as w:
                assert (w.getframerate(),w.getnchannels(),w.getsampwidth())==(rate,2,2)
                assert w.getnframes()==(384*rate+500)//1000
                assert any(w.readframes(w.getnframes()))
            blocks = [int(x.split()[1]) for x in log.read_text().splitlines() if x.startswith("0 ")]
            assert sum(blocks)==w.getnframes() and state.stat().st_size==6848*len(blocks)
            assert b",0," in run([root/("state_dump"+exe),state,"0"],capture_output=True,check=True).stdout
            before = wav.read_bytes()
            assert run(cmd+[src,wav],capture_output=True).returncode!=0
            assert wav.read_bytes() == before
            def tree(lo, hi):
                if hi-lo == 1:
                    return "0"+format(lo,"08b")
                mid=(lo+hi)//2
                return "1"+tree(lo,mid)+tree(mid,hi)
            seq=bytes.fromhex("00 c0 00 00 90 3c 64 40 60 ff 2f 00")
            bits=tree(0,256)+"".join(format(b,"08b") for b in seq)
            bits+="0"*(-len(bits)%8)
            packed=len(seq).to_bytes(4,"big")+int(bits,2).to_bytes(len(bits)//8,"big")
            def mobile(fmt,data,content=0x32,number=5):
                track=bytes([fmt,0,2,2])+bytes(16)+chunk(b"Mtsq",data)
                cnti = b"" if content is None else chunk(b"CNTI", bytes([0, content, 1, 0, 0]))
                src.write_bytes(chunk(b"MMMD",cnti+chunk(b"MTR"+bytes([number]),track)+bytes(2)))
            for content, number in ((None, 5), (None, 1), (0x31, 5), (0x32, 1),
                                    (0x32, 6), (0x34, 5), (0x34, 6), (0x39, 5)):
                mobile(2, seq, content, number)
                dest = p/f"rejected-{model}-{content}-{number}.wav"
                result = run(cmd + [src, dest], capture_output=True)
                assert result.returncode == 1 and not dest.exists(), (model, content, number)
            results=[]
            for fmt,data in [(2,seq),(1,packed)]:
                mobile(fmt,data)
                files=[p/f"mobile{model}-{fmt}.{ext}" for ext in ("wav","txt","bin")]
                run(cmd+[src,*files],check=True)
                results.append([x.read_bytes() for x in files])
            assert results[0]==results[1] and any(results[0][0][44:])
            # The special Mobile program pitch maps are shared by MA2 and MA3.
            pitches = bytearray()
            for pc in (115,116,117,118,119,122,123,124,125,126,127):
                keys = b"".join(bytes([4,145,k,100,3]) for k in range(128))
                mobile(2, bytes([0,193,pc])+keys+bytes([12,255,47,0]))
                dest = p/f"pitch-{model}-{pc}.wav"
                trace = dest.with_suffix(".txt")
                run(cmd+[src,dest,trace],check=True,capture_output=True)
                for line in trace.read_text().splitlines():
                    if line.startswith("5 "):
                        block, number = map(int, line.split()[2:4])
                        pitches.extend(((block << 16) | number).to_bytes(4, "little"))
            assert len(pitches) == 11*128*4
            assert sha256(pitches).hexdigest() == "522006b15d06a23a1d7e50d63fb38eb8e9c6dd8c964c2fee54e54a161d270e14"
            # Early mono mode on channel 5. The second note finishes first.
            def overlaps(name, seq, wide):
                data = bytes([2,0,2,2])+bytes(16)+chunk(b"Mtsq",bytes.fromhex(seq))
                cnti = chunk(b"CNTI", bytes([0,0x33 if wide else 0x32,1,0,0]))
                src.write_bytes(chunk(b"MMMD",cnti+chunk(b"MTR"+bytes([5]),data)+bytes(2)))
                files=[p/f"{name}{model}.{ext}" for ext in ("wav","txt","bin")]
                run(cmd+[src,*files],check=True,capture_output=True)
                elapsed=0
                release=[]
                cuts=set()
                for line in files[1].read_text().splitlines():
                    fields=list(map(int,line.split()[:2]))
                    if fields[0]==0:
                        elapsed+=fields[1]
                        cuts.add(elapsed)
                    if fields[0]==1 and line.endswith(" 0"):
                        release.append((fields[1],elapsed))
                assert files[2].stat().st_size==len(cuts)*428*(32 if wide else 16)
                return release, cuts
            mono, cuts=overlaps("mono","00 b5 7e 01 00 95 3c 64 20 08 95 40 64 10 30 ff 2f 00",True)
            early,late=[(t*4*rate+500)//1000 for t in (24,32)]
            assert mono==[(0,late)] and early in cuts
            poly,_=overlaps("poly","00 95 3c 64 18 08 b5 7e 01 00 95 3c 64 18 30 ff 2f 00",False)
            assert poly==[(1,early),(0,late)]
            mobile(1,packed[:-3])
            assert run(cmd+[src,p/f"bad{model}.wav"],capture_output=True).returncode!=0
    print("HPS and Mobile Standard render, trace and input checks passed")
if __name__=="__main__":
    main()
