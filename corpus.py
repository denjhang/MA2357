import tempfile,subprocess,sys,pathlib,csv,wave
root=pathlib.Path(sys.argv[1])
opts=['--ma3'] if '--ma3' in sys.argv else []
with open('native/corpus3.csv' if opts else 'native/corpus.csv','w',newline='',encoding='utf-8-sig') as f:
 w=csv.writer(f);w.writerow(['source','render','info','fm_compare'])
 for path in sorted(root.glob('*.mmf')):
  with tempfile.TemporaryDirectory() as d:
   wav=pathlib.Path(d)/'out.wav'
   proc=subprocess.run(['native/ma2render.exe',*opts,str(path),str(wav),str(wav.with_suffix('.txt'))],capture_output=True,text=True,timeout=90)
   info=(proc.stdout+proc.stderr).strip()
   if not proc.returncode:
    with wave.open(str(wav)) as r:
     assert r.getnframes()>0 and r.getframerate()==(48000 if opts else 44100) and r.getnchannels()==2
   verdict='not run'
   if not proc.returncode:
    ref=subprocess.run([sys.executable,'score_oracle.py',*opts,str(path),d+'/'],capture_output=True,timeout=120)
    if ref.returncode: verdict='reference failed'
    else:
     cmp=subprocess.run([sys.executable,'compare_score.py',d+'/score_commands.txt',d+'/out.txt',*opts],capture_output=True,text=True)
     verdict='mismatch' if cmp.returncode else cmp.stdout.strip()
   w.writerow([path.name,proc.returncode,info,verdict]);f.flush()
   print(path.name,proc.returncode,flush=True)
