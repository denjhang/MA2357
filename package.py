"""Build and validate the Windows package from the committed source tree."""
import hashlib, io, subprocess as sp, sys, tempfile, zipfile
from pathlib import Path

def main():
    rev=sp.check_output(["git","rev-parse","HEAD"],text=True).strip()
    version=sys.argv[1]
    out=Path("dist")
    out.mkdir(exist_ok=True)
    archive=out/f"MA2357-{version}-windows-x64.zip"
    with tempfile.TemporaryDirectory() as d:
        tree=Path(d)
        with zipfile.ZipFile(io.BytesIO(sp.check_output(["git","archive","--format=zip",rev]))) as z:
            z.extractall(tree)
        sp.run(["powershell","-NoProfile","-ExecutionPolicy","Bypass","-File","native/build.ps1"],cwd=d,check=True)
        sp.run([sys.executable,"smoke.py"],cwd=d,check=True)
        (tree/"REVISION").write_text(rev+"\n",encoding="ascii")
        with zipfile.ZipFile(archive,"w",compression=zipfile.ZIP_DEFLATED) as z:
            for p in sorted(tree.rglob("*")):
                if p.is_file() and p.suffix!=".o":
                    z.write(p,p.relative_to(tree))
    with tempfile.TemporaryDirectory() as d, zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
        z.extractall(d)
        sp.run([sys.executable,"smoke.py"],cwd=d,check=True)
    digest=hashlib.sha256(archive.read_bytes()).hexdigest()
    (out/"SHA256SUMS.txt").write_text(f"{digest}  {archive.name}\n",encoding="ascii")
    print(rev,digest)
if __name__=="__main__":
    main()
