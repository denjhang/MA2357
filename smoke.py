"""Exercise the renderer on a generated one-note score, without DLLs or external music."""
from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import run
import os, sys, wave

def chunk(tag, data):
    return tag + len(data).to_bytes(4, "big") + data

def main():
    root = Path(sys.argv[1] if len(sys.argv)>1 else "native").resolve()
    exe = ".exe" if os.name=="nt" else ""
    run([root/("test"+exe)],check=True)
    with TemporaryDirectory() as d:
        p = Path(d)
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
    print("HPS render, trace and overwrite checks passed")
if __name__=="__main__":
    main()
