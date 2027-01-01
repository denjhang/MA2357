"""Build locally, or package a resource-free XMPlay release from Git HEAD."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
import build_early
import build_late

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
import package

DLL = 'in_ma2357.dll'
FOLDER = 'MA2357'
WORKERS = ('ma123.exe', 'ma57.exe')
BUNDLE = (*WORKERS, *build_late.ASSETS)
DEFAULT = ROOT / 'tmp' / 'xmp_build'
PUBLIC_FILES = (DLL, *(f'{FOLDER}/{name}' for name in WORKERS))


def toolchain():
    base = Path(os.environ['ProgramFiles(x86)'])
    installer = base / 'Microsoft Visual Studio/Installer/vswhere.exe'
    vs = subprocess.check_output([installer, '-latest', '-products', '*', '-requires',
                                  'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                                  '-property', 'installationPath', '-utf8']).decode('utf8').strip()
    vc = max((Path(vs) / 'VC/Tools/MSVC').glob('*/bin/Hostx64/x86/cl.exe')).parents[3]
    kit = base / 'Windows Kits/10'
    sdk = max(p for p in (kit / 'Include').glob('10.*') if (p / 'um/windows.h').exists())
    include = [vc / 'include', *(sdk / part for part in ('ucrt', 'um', 'shared'))]
    libs = [vc / 'lib/x86', *(kit / 'Lib' / sdk.name / part / 'x86' for part in ('ucrt', 'um'))]
    env = dict(os.environ, INCLUDE=';'.join(map(str, include)), LIB=';'.join(map(str, libs)))
    return vc / 'bin/Hostx64/x86/cl.exe', env


def frontend(dest, *, public=False):
    compiler, env = toolchain()
    with tempfile.TemporaryDirectory(prefix='smaf_in_') as tmp:
        flags = ['/LD', 'ole32.lib', 'gdi32.lib']
        # Optional local skin. Never import external artwork for a public build.
        if not public and os.environ.get('MA2357_MDPLAYER'):
            from PIL import Image
            resources = Path(os.environ['MA2357_MDPLAYER']) / 'Resources'
            with (Path(tmp) / 'sprites.h').open('w', encoding='ascii') as out:
                for symbol, asset, w, h in (
                        ('keys', 'rKBD_01', 32, 8), ('meter', 'rVol_01', 32, 8),
                        ('blue', 'rFont_03', 128, 16), ('red', 'rFont_04', 128, 16),
                        ('title_font', 'rMIDILCD_Font_01', 128, 48), ('kb_icon', 'ccKBD', 16, 16),
                        ('note_font', 'rFont_02', 128, 32),
                        ('fader', 'rFader', 32, 16),
                        ('plane', 'planeYMF278B', 320, 136)):
                    with Image.open(resources / (asset + '.png')) as image:
                        if image.width < w or image.height < h:
                            raise ValueError(asset)
                        rgb = image.convert('RGB')
                        out.write(f'static const unsigned {symbol}[{w*h}] = {{\n')
                        for y in range(h):
                            out.write(''.join('0x%02x%02x%02x,' % rgb.getpixel((x,y)) for x in range(w)) + '\n')
                        out.write('};\n')
            flags.extend(['/DMDPLAYER_SKIN', '/I.'])
        for src, extra, name in (('in_ma2357.c', flags, DLL),
                                 ('test_host.c', ['gdi32.lib'], 'test_host.exe')):
            if public and name != DLL:
                continue
            subprocess.run([compiler, '/nologo', '/utf-8', '/O2', '/MT', '/std:c11',
                            '/W4', '/WX', HERE / src, *extra, 'user32.lib', '/link',
                            '/Brepro', '/out:' + name], env=env, cwd=tmp, check=True)
            shutil.copyfile(Path(tmp) / name, dest / name)


def public_build(dest):
    """Use a separate empty directory so no local instrument bank can survive."""
    dest.mkdir(parents=True, exist_ok=True)
    if any(dest.iterdir()):
        raise FileExistsError(f'Choose an empty public output directory: {dest}')
    if not (ROOT / 'native/libma2357.a').is_file():
        package.build_native(ROOT)
    frontend(dest, public=True)
    build_early.build(dest / FOLDER / 'ma123.exe', public=True)
    build_late.build(dest / FOLDER / 'ma57.exe', public=True)
    files = {f.relative_to(dest).as_posix() for f in dest.rglob('*') if f.is_file()}
    if files != set(PUBLIC_FILES):
        raise ValueError('Unexpected public plug-in files')


def check_public(plugins):
    for name in PUBLIC_FILES:
        image = (plugins / name).read_bytes()
        pe = int.from_bytes(image[60:64], 'little')
        machine = b'\x4c\x01' if name == DLL else b'\x64\x86'
        if image[:2] != b'MZ' or image[pe:pe+6] != b'PE\0\0' + machine:
            raise ValueError(f'Wrong architecture for {name}')
    workers = plugins / FOLDER
    # Only the non-embedded build has an external SSC path and checks its contents.
    early = workers / 'ma123.exe'
    if 'ssc.bin\0'.encode('utf-16le') not in early.read_bytes():
        raise ValueError('Expected the MA1 worker with an external bank')
    with tempfile.TemporaryDirectory() as blank:
        (Path(blank) / 'ssc.bin').write_bytes(bytes(1664))
        result = subprocess.run([early, '--live', '1', '50'], cwd=blank, input=b'',
                                capture_output=True, timeout=15)
        if result.returncode != 2 or result.stdout:
            raise ValueError('MA1 must reject an invalid external bank')
    for model in ('5', '7'):
        result = subprocess.run([workers / 'ma57.exe', model], cwd=workers, input=b'',
                                capture_output=True, timeout=15)
        if result.returncode != 2 or result.stdout:
            raise ValueError(f'MA{model} must reject missing resources without emitting PCM')


def release(version, out):
    if not re.fullmatch(r'v\d+\.\d+\.\d+', version):
        raise ValueError('Expected a version such as v0.4.0')
    out.mkdir(parents=True, exist_ok=True)
    archive = out / f'MA2357-{version}-windows-xmplay.zip'
    with tempfile.TemporaryDirectory() as work, tempfile.TemporaryDirectory(dir=out) as stage:
        tree = Path(work) / 'source'
        rev, sources = package.extract_sources(tree)
        if not all('native/winamp/' + name in sources for name in package.WINAMP_SOURCES):
            raise ValueError('Commit the Winamp sources before packaging HEAD')
        package.build_native(tree)
        plugins = Path(work) / 'Plugins'
        package.checked_run(tree, sys.executable, '-B', 'native/winamp/build.py',
                            '--public', '--out', plugins)
        # Never zip the build directory or installation recursively.
        files = {f'Plugins/{name}': (plugins / name).read_bytes() for name in PUBLIC_FILES}
        files['REVISION'] = (rev + '\n').encode('ascii')
        if 'LICENSE' in sources:
            files['LICENSE'] = (tree / 'LICENSE').read_bytes()
        notice = (f'# MA2357 {version} · XMPlay 公开版\n\n'
                  '退出 XMPlay，将 Plugins 目录合并到播放器目录，保留其子目录结构。'
                  '请先备份已有版本。插件适用于 64 位 Windows 上的 32 位 XMPlay。\n\n'
                  '公开包不附带 SSC、外置音色库或 ROM。请将自备资源放在 Plugins/MA2357/。'
                  'MA1 可选用 ssc.bin。MA5 需要 def.vm5、user.vm5、ws15.bin 和 hv.bin。'
                  'MA7 预览需要 rom7.bin。缺少对应资源时，MA5 或 MA7 解码器会拒绝播放。'
                  'MA2 和 MA3 无需上述文件。\n\n')
        files['README.md'] = notice.encode('utf-8') + (tree / 'native/winamp/README.md').read_bytes()
        files['SHA256SUMS.txt'] = ''.join(
            f'{hashlib.sha256(data).hexdigest()}  {name}\n'
            for name, data in sorted(files.items())).encode('ascii')
        candidate = Path(stage) / archive.name
        with zipfile.ZipFile(candidate, 'x') as z:
            for name, data in sorted(files.items()):
                z.writestr(zipfile.ZipInfo(name), data, compress_type=zipfile.ZIP_DEFLATED)
        check = Path(work) / 'unpacked'
        with zipfile.ZipFile(candidate) as z:
            if z.namelist() != sorted(files) or z.testzip() is not None:
                raise ValueError('Invalid XMPlay release contents')
            z.extractall(check)
        for name, expected in files.items():
            if (check / name).read_bytes() != expected:
                raise ValueError(f'XMPlay archive verification failed for {name}')
        check_public(check / 'Plugins')
        candidate.replace(archive)
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    archive.with_suffix('.zip.sha256').write_text(f'{digest}  {archive.name}\n', encoding='ascii')
    print(archive, rev, digest)


def install(dest, app):
    if not (app / 'xmplay.exe').is_file():
        raise ValueError('Specify the directory containing xmplay.exe')
    plug = app / 'Plugins'
    pairs = [(dest / FOLDER / f, plug / FOLDER / f) for f in BUNDLE]
    pairs.append((dest / DLL, plug / DLL))
    for src, target in pairs:
        if not src.is_file():
            raise FileNotFoundError(src)
        if target.exists() and target.read_bytes() != src.read_bytes():
            raise FileExistsError(f'Different file preserved at {target}')
    created = []
    try:
        for src, target in pairs:
            target.parent.mkdir(exist_ok=True, parents=True)
            if not target.exists():
                with target.open('xb') as out:
                    created.append(target)
                    out.write(src.read_bytes())
            if src.read_bytes() != target.read_bytes():
                raise ValueError(target)
            print(hashlib.sha256(target.read_bytes()).hexdigest(), target)
    except Exception:
        for f in reversed(created):
            f.unlink()
        raise


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out', type=Path)
    mode = p.add_mutually_exclusive_group()
    mode.add_argument('--public', action='store_true', help='Build only the resource-free binaries')
    mode.add_argument('--release', metavar='VERSION', help='Package committed sources, e.g. v0.4.0')
    p.add_argument('--step', choices=['all', 'frontend', 'install'], default='all')
    p.add_argument('--xmplay', type=Path, help='Install into this local XMPlay directory')
    args = p.parse_args()
    if args.release is not None or args.public:
        if args.xmplay or args.step != 'all':
            p.error('Public builds do not install or use --step')
        if args.release is not None:
            release(args.release, (args.out or ROOT / 'dist').resolve())
        else:
            public_build((args.out or ROOT / 'tmp/xmp_public').resolve())
        sys.exit(0)
    dest = (args.out or DEFAULT).resolve()
    dest.mkdir(parents=True, exist_ok=True)
    if args.step != 'install':
        frontend(dest)
    if args.step == 'all':
        build_early.build(dest / FOLDER / 'ma123.exe')
        build_late.build(dest / FOLDER / 'ma57.exe')
    if args.xmplay:
        install(dest, args.xmplay.resolve())
    elif args.step == 'install':
        p.error('Specify --xmplay')
