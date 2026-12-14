"""Replay MA5 CC15 and bend packets through the original sequence decoder."""
from struct import pack, unpack
import verify_family as f

f.load('dll/9bd7a8e24f9f/M5_EmuSmw5.dll')

def decode(status, a, b):
    f.cpu.mem_write(0x1038c874, pack('<II', 3, 0))
    f.cpu.mem_write(0x1038d07c, pack('<I', f.S))
    f.cpu.mem_write(f.S, bytes([status, a, b]))
    f.cpu.mem_write(f.W, bytes(24))
    f.run(0xd8ee0, 0, 0, 0, f.W)
    return unpack('<4I', f.cpu.mem_read(f.W + 8, 16))

print(decode(0xb1, 15, 12), decode(0xe1, 123, 63))
for ch in range(16):
    for value in range(128):
        assert decode(0xd0 + ch, value, 0) == (30, 0, 0, 0)
        assert unpack('<I', f.cpu.mem_read(0x1038c878, 4))[0] == 2
    for value in range(25):
        assert decode(0xb0 + ch, 15, value) == (18, ch, value, 0)
    for high in range(128):
        for low in (0, 123, 127):
            assert decode(0xe0 + ch, low, high) == (17, ch, high * 128, 0)
print('8592 x86 control and pitch events passed')

# Optional end-to-end test against the local KG920 recording. Mutations
# deliberately leave a stale CRC. The renderer reports this without aborting.
from pathlib import Path
from tempfile import TemporaryDirectory
from hashlib import sha256
import subprocess

source = next(Path('archive_test/57').glob('e6583214*.mmf'), None)
if source:
    data = source.read_bytes()
    assert sha256(data).hexdigest() == source.stem
    packet = bytes.fromhex('b10f0c00e17b3f')
    assert data.count(packet) == 1
    with TemporaryDirectory() as tmp:
        def render(tag, sensitivity=12, low=123, high=63):
            path = Path(tmp) / (tag + '.mmf')
            wav = path.with_suffix('.wav')
            path.write_bytes(data.replace(packet, bytes([177,15,sensitivity,0,225,low,high])))
            result = subprocess.check_output(['native/ma57render.exe', path, wav])
            assert b'frames=2289984 ' in result and b'skipped=0 ' in result
            return sha256(wav.read_bytes()).digest()

        original = render('original')
        assert original == render('lsb', low=0)
        assert original != render('center', high=64)
        assert original != render('range', sensitivity=2)
        print('KG920 pitch sensitivity and low-byte invariance passed')
