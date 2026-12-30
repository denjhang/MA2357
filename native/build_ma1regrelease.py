"""Build the optional C11 MA1 register-release renderer with GCC."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
EXE = HERE/"ma1regrelease.exe"
SOURCES = ("ma1_ssc_voice.c ma1_ssc_interval.c ma1_ssc_event.c ma1_ssc_schedule.c "
           "ma1_ssc_input.c ma1_ssc_compile.c ma1.c ma1_reg521.c ma1regrelease.c").split()
INPUTS = SOURCES + ("ma1_ssc_setup.c verify_ma1_ssc340.c ma1_ssc_time.h ma_cli_path.h "
                    "ma_output.h ma1_ssc_setup.h").split()
INPUTS += [n[:-1]+"h" for n in SOURCES[:7]]


def snapshot():
    return {n:(HERE/n).read_bytes() for n in INPUTS}


def source_sha(files):
    h = sha256()
    for name in INPUTS:
        h.update(name.encode("ascii")+b"\0")
        h.update(sha256(files[name]).digest())
    return h.hexdigest()


def build(dest=EXE):
    dest = Path(dest).absolute()
    flags = ["-std=c11","-O3","-Wall","-Wextra","-Werror","-pedantic"]
    if os.name=="nt":
        flags += ["-municode","-Wl,--no-insert-timestamp"]
    files = snapshot()
    with tempfile.TemporaryDirectory(prefix="build_ma1reg524_") as tmp:
        d = Path(tmp)
        for name,raw in files.items():
            (d/name).write_bytes(raw)
        subprocess.run(["gcc",*flags,*SOURCES,"-lm","-o",EXE.name],cwd=d,check=True)
        result = (d/EXE.name).read_bytes()
    if not result or files!=snapshot():
        raise RuntimeError("Build inputs changed or the output is empty")
    if not dest.exists():
        with dest.open("xb") as f:
            f.write(result)
        if os.name!="nt":
            dest.chmod(0o755)
    if dest.is_symlink() or not dest.is_file() or dest.read_bytes()!=result:
        raise FileExistsError(f"Preserved different file {dest}")
    return sha256(result).hexdigest()


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",type=Path,default=EXE)
    args = parser.parse_args()
    print(args.output,build(args.output))
