import csv,subprocess,sys,random,re
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
rows=list(csv.DictReader(open('archive_test/score57.csv',encoding='utf8')))
app={r['sha256'] for r in csv.DictReader(open('archive_test/catalog.csv',encoding='utf-8-sig')) if '(MA-7 Android app)' in r['path']}
rng=random.Random(2357)
cases=[r for r in rows if r['sha256'] in app]
for k in ('2','3'):
    cases+=rng.sample([r for r in rows if r['rc']=='0' and r['format']==k and r['sha256'] not in app and int(r['ms'])<=60000],int(sys.argv[1]))
def run(row):
    key=row['sha256']
    wav=Path('archive_test')/(key+'.bench.wav')
    if wav.exists():raise FileExistsError(wav)
    try:
        p=subprocess.run(['native/ma57render.exe','archive_test/57/'+key+'.mmf',str(wav),'archive_test/rom7.bin'],capture_output=True,timeout=90)
        return [key,row['format'],int(key in app),p.returncode]+[v for v in re.findall(r'=(\d+)',p.stdout.decode())]
    finally:
        if wav.exists():wav.unlink()
with ThreadPoolExecutor(4) as pool,open('archive_test/bench57.csv','w',newline='') as fp:
 w=csv.writer(fp)
 w.writerow('sha format app rc crc frames fm wt fallback skipped steals unhandled filter_patches stream_blocks peak clipped streams inactive_streams'.split())
 for x in pool.map(run,cases):
    w.writerow(x)
    fp.flush()
print('tested',len(cases))
