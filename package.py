"""Build and validate the Windows package from the committed source tree."""
import hashlib, io, os, re, subprocess as sp, sys, tempfile, zipfile
from pathlib import Path

PRODUCTS = {
    "native/libma2357.a", "native/ma1render.exe", "native/ma2render.exe",
    "native/ma57render.exe", "native/test.exe", "native/state_dump.exe",
    "native/ma123.exe", "native/ma1track.exe",
}
WINAMP_SOURCES = {
    "README.md", "build.py", "build_early.py", "build_late.py",
    "in_ma2357.c", "test_host.c", "mix.h", "stream.h",
    "voices.h", "capture.h", "keyboard.h", "enhance.h", "transport.h",
}

def extract_sources(tree):
    root=Path(__file__).resolve().parent
    rev=sp.check_output(["git","rev-parse","HEAD"],cwd=root,text=True).strip()
    raw=sp.check_output(["git","archive","--format=zip",rev],cwd=root)
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        sources={p.filename for p in z.infolist() if not p.is_dir()}
        for name in sources:
            p=Path(name)
            if p.parent==Path("native/winamp") and p.name in WINAMP_SOURCES:
                continue
            if (p.parent not in (Path("."),Path("native"))
                or p.name.lower()=="ma1_local_bank.h"
                or (p.suffix.lower() not in {".c",".h",".inc",".patch",".md",".py",".ps1",".csv",".txt"}
                    and name not in {".gitignore",".gitattributes","LICENSE"})):
                raise ValueError("Unexpected source file "+name)
        z.extractall(tree)
    return rev,sources

def build_native(folder):
    checked_run(folder,"powershell","-NoProfile","-ExecutionPolicy","Bypass","-File","native/build.ps1")

def checked_run(folder, *command):
    # Running against a working copy's private helper scripts can hide missing files.
    env = {k:v for k,v in os.environ.items()
           if k not in {"PYTHONPATH", "PYTHONHOME", "SMAF_ROOT"}}
    env.update(PYTHONDONTWRITEBYTECODE="1", PYTHONNOUSERSITE="1")
    sp.run(command, cwd=folder, check=True, env=env)

def smoke(folder):
    checked_run(folder, sys.executable, "-B", "smoke_ma123.py")
    # A local-bank build must never be substituted for a public executable.
    with tempfile.TemporaryDirectory() as td:
        bad=Path(td)/"invalid.bank"
        bad.write_bytes(bytes(1664))
        for target,flags in (("ma123",["--ma1"]),("ma1track",[])):
            result=sp.run([Path(folder)/"native"/(target+".exe"), *flags, "--ssc",
                           bad,"--check",bad],capture_output=True,timeout=15)
            assert result.returncode==1 and (b"bank_error" in result.stdout or
                                             b"Expected SSC-MA1" in result.stderr)
    checked_run(folder, sys.executable, "-B", "smoke.py")

def main():
    if not __debug__ or len(sys.argv)!=2 or not re.fullmatch(r"v\d+\.\d+\.\d+",sys.argv[1]):
        raise SystemExit("Usage: python package.py vMAJOR.MINOR.PATCH (assertions required)")
    version=sys.argv[1]
    out=Path("dist")
    out.mkdir(exist_ok=True)
    archive=out/f"MA2357-{version}-windows-x64.zip"
    with tempfile.TemporaryDirectory(dir=out) as staging, tempfile.TemporaryDirectory() as d:
        candidate=Path(staging)/archive.name
        tree=Path(d)
        rev,sources=extract_sources(tree)
        build_native(d)
        for target in ("ma123","ma1track"):
            checked_run(d,sys.executable,"-B",f"native/build_{target}.py","--public",
                        "--output",f"native/{target}.exe")
        smoke(d)
        (tree/"REVISION").write_text(rev+"\n",encoding="ascii")
        members=sources | PRODUCTS | {"REVISION"}
        with zipfile.ZipFile(candidate,"x",compression=zipfile.ZIP_DEFLATED) as z:
            for name in sorted(members):
                z.write(tree/name,name)
        with tempfile.TemporaryDirectory() as check, zipfile.ZipFile(candidate) as z:
            assert z.testzip() is None and set(z.namelist())==members
            z.extractall(check)
            smoke(check)
        candidate.replace(archive)
    digest=hashlib.sha256(archive.read_bytes()).hexdigest()
    (out/"SHA256SUMS.txt").write_text(f"{digest}  {archive.name}\n",encoding="ascii")
    print(rev,digest)
if __name__=="__main__":
    main()
