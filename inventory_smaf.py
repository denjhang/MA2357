"""Inventory the extracted phone archive by signature, without changing source files."""
import csv, os, sys, hashlib
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor

def inspect_file(path):
    rel = path.relative_to(root).as_posix()
    ext = path.suffix.lower()
    device = '/'.join(rel.split('/')[:3 if rel.startswith('Carriers/') else 2])
    try:
        data = path.read_bytes()
    except OSError as error:
        return [rel,device,ext,'unreadable','','','','',str(error.errno),'','','','','','']
    sig = data[:4]
    magic = sig.decode('ascii') if sig.isascii() and sig.isalnum() else sig.hex()
    cnti = tracks = tags = markers = ''
    issue = ''
    producer = title = version = ''
    rates=[]
    if sig == b'MMMD':
        i = 8
        end = int.from_bytes(data[4:8],'big')+8
        if end != len(data): issue='size'
        ts = []
        while i+8 <= min(end,len(data)):
            tag = data[i:i+4]
            n = int.from_bytes(data[i+4:i+8],'big')
            i += 8
            if i+n > min(end,len(data)):
                issue='chunk'
                break
            if tag == b'CNTI' and n>=2: cnti=data[i+1:i+2].hex()
            if tag[:3] in (b'MTR',b'ATR',b'GTR',b'MMM'):
                ts.append(tag[:3].decode()+data[i:i+min(n,1)].hex())
            i += n
        tracks = '+'.join(ts)
        tags = ','.join(x.decode() for x in (b'Mtsp',b'Mtsu',b'MspI',b'Awa',b'Mtsq',b'Mwa') if x in data)
    if sig == b'melo':
        if int.from_bytes(data[4:8],'big')+8 != len(data): issue='size'
        off=10+int.from_bytes(data[8:10],'big')
        cnti=data[10:13].hex()
        pos=13
        meta=[]
        while pos+6<=min(off,len(data)):
            key=data[pos:pos+4]
            n=int.from_bytes(data[pos+4:pos+6],'big')
            if pos+6+n>off:issue='meta';break
            value = data[pos+6:pos+6+n]
            if key==b'supt': producer=value.decode('ascii','replace').rstrip(chr(0))
            if key==b'titl': title=value.decode('cp932','replace').rstrip(chr(0))
            if key==b'vers': version=value.decode('ascii','replace').rstrip(chr(0))
            meta.append(key.decode() if key.isascii() and key.isalnum() else key.hex())
            pos+=6+n
        tags=','.join(meta)
        ts=[]
        while off+8<=len(data):
            key=data[off:off+4]
            n=int.from_bytes(data[off+4:off+8],'big')
            if off+8+n>len(data):issue='chunk';break
            # A bounded byte-pattern candidate, not a full MFi event parse.
            if key==b'trac':
                body=data[off+8:off+8+n]
                start=0
                while True:
                    j=body.find(bytes.fromhex('1101f0070001'),start)
                    if j<0:break
                    start=j+6
                    size=int.from_bytes(body[j-2:j],'big')
                    if j>=4 and body[j-4:j-2]==bytes.fromhex('ffff') and 8<size<=n-j:
                        rates.append(str(int.from_bytes(body[j+6:j+8],'big')))
                        start=j+size
            ts.append(key.decode() if key.isascii() and key.isalnum() else key.hex())
            off+=8+n
        tracks='+'.join(ts)
        if off!=len(data):issue='tail'
    if sig==b'ma3a':
        pos=8
        ts=[]
        while pos+8<=len(data):
            k=data[pos:pos+4]
            size=int.from_bytes(data[pos+4:pos+8],'big')
            if pos+8+size>len(data):issue='chunk';break
            ts.append(k.decode('ascii','replace'))
            pos+=8+size
        tracks='+'.join(ts)
        if pos!=len(data):issue='tail'
    if sig in (b'MMMD',b'melo'):
        markers=','.join(h for h in ('4379067f','4379077f','4379087f','fff0134302','fff0124303','fff01c4303') if bytes.fromhex(h) in data)
    return [rel,device,ext,magic,cnti,tracks,tags,markers,issue,len(data),hashlib.sha256(data).hexdigest(),version,producer,title,','.join(rates)]

if __name__=='__main__':
    if len(sys.argv)!=3:raise SystemExit("usage: python inventory_smaf.py ARCHIVE_ROOT OUTPUT.csv")
    root=Path(sys.argv[1]).resolve()/'retro_tones'
    if not root.is_dir():raise SystemExit('Expected the archive root containing retro_tones')
    paths=[Path(base)/name for base,dirs,names in os.walk(root) for name in names]
    paths.sort(key=lambda p:(p.suffix.lower() not in ('.mld','.mfm','.m3h','.vma','.vm5'),p.suffix.lower()!='.mmf',str(p)))
    print(len(paths),flush=True)
    with Path(sys.argv[2]).open('x',encoding='utf-8-sig',newline='') as f,ThreadPoolExecutor(6) as pool:
        w=csv.writer(f)
        w.writerow('path device ext signature cnti_or_melo tracks tags raw_markers issue bytes sha256 mfi_version supt title candidate_rates'.split())
        for i in range(0,len(paths),1000):
            w.writerows(pool.map(inspect_file,paths[i:i+1000]))
            f.flush()
            if i%10000==0:print(i,flush=True)
