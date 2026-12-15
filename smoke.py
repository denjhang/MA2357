"""Exercise the renderer on a generated one-note score, without DLLs or external music."""
from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import run
import os, sys, wave

def chunk(tag, data):
    return tag + len(data).to_bytes(4, "big") + data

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


def main():
    root = Path(sys.argv[1] if len(sys.argv)>1 else "native").resolve()
    exe = ".exe" if os.name=="nt" else ""
    run([root/("test"+exe)],check=True)
    with TemporaryDirectory() as d:
        p = Path(d)
        ma57 = root / ("ma57render" + exe)
        if ma57.exists():
            extended_wt(ma57, p)
            cue_start(ma57, p)
            idle_master(ma57, p)
            hv_stream_clock(ma57, p)
            hv_fractional_stream_clock(ma57, p)
            for rate in (8000, 16000):
                hv_payload_boundary(ma57, p, rate)
            al_plain_fm(ma57, p)
        src = p/"tone.mmf"
        seq = bytes.fromhex("00 00 30 00 00 21 40 60 00 00 00")
        track = bytes([0,0,2,2,0,0])+chunk(b"Mtsq",seq)
        src.write_bytes(chunk(b"MMMD",chunk(b"MTR\x01",track)+bytes(2)))
        for model, rate in [(2,44100),(3,48000)]:
            out = p/str(model)
            wav, log, state = [out.with_suffix(s) for s in (".wav",".txt",".bin")]
            cmd = [root/("ma2render"+exe)]+(["--ma3"] if model==3 else [])
            run(cmd+[src,wav,log,state],check=True)
            with wave.open(str(wav)) as w:
                assert (w.getframerate(),w.getnchannels(),w.getsampwidth())==(rate,2,2)
                assert w.getnframes()==(384*rate+500)//1000
                assert any(w.readframes(w.getnframes()))
            blocks = [int(x.split()[1]) for x in log.read_text().splitlines() if x.startswith("0 ")]
            assert sum(blocks)==w.getnframes() and state.stat().st_size==6848*len(blocks)
            assert b",0," in run([root/("state_dump"+exe),state,"0"],capture_output=True,check=True).stdout
            assert run(cmd+[src,wav],capture_output=True).returncode!=0
            def tree(lo, hi):
                if hi-lo == 1:
                    return "0"+format(lo,"08b")
                mid=(lo+hi)//2
                return "1"+tree(lo,mid)+tree(mid,hi)
            seq=bytes.fromhex("00 c0 00 00 90 3c 64 40 60 ff 2f 00")
            bits=tree(0,256)+"".join(format(b,"08b") for b in seq)
            bits+="0"*(-len(bits)%8)
            packed=len(seq).to_bytes(4,"big")+int(bits,2).to_bytes(len(bits)//8,"big")
            def mobile(fmt,data):
                track=bytes([fmt,0,2,2])+bytes(16)+chunk(b"Mtsq",data)
                src.write_bytes(chunk(b"MMMD",chunk(b"MTR"+bytes([1]),track)+bytes(2)))
            results=[]
            for fmt,data in [(2,seq),(1,packed)]:
                mobile(fmt,data)
                files=[p/f"mobile{model}-{fmt}.{ext}" for ext in ("wav","txt","bin")]
                run(cmd+[src,*files],check=True)
                results.append([x.read_bytes() for x in files])
            assert results[0]==results[1] and any(results[0][0][44:])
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
            src.write_bytes(chunk(b"MMMD",chunk(b"MTR"+bytes([1]),track)+bytes(2)))
    print("HPS and Mobile Standard render, trace and input checks passed")
if __name__=="__main__":
    main()
