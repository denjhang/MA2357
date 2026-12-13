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
            mobile(1,packed[:-3])
            assert run(cmd+[src,p/f"bad{model}.wav"],capture_output=True).returncode!=0
            src.write_bytes(chunk(b"MMMD",chunk(b"MTR"+bytes([1]),track)+bytes(2)))
    print("HPS and Mobile Standard render, trace and input checks passed")
if __name__=="__main__":
    main()
