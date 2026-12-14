import ctypes as C
from pathlib import Path
from struct import unpack
import verify_family as f
from ma7_oracle import u
lib=C.CDLL(str(Path('native/tone_test.dll').resolve()))
w=C.create_string_buffer(65536)
ids=[i for i in range(32) if i not in (15,23,31)]
def check(model,name,read):
    lib.ma57_init_waves(w,model)
    bad=[i for i in ids if read(i)!=w.raw[i*2048:(i+1)*2048]]
    print(model,name,'mismatch',bad)
    return len(bad)
a=unpack('<32Q',u.mem_read(0x576ea0,256))
errors=check(7,'android',lambda i:u.mem_read(a[i],2048))
for key in ('9943a62862e2','d1aec3bbc9bb'):
    f.load('dll/'+key+'/M7_EmuHw.dll')
    errors+=check(7,key,lambda i:f.cpu.mem_read(0x100476c0+ids.index(i)*2048,2048))
f.load('dll/f2702720d017/M5_EmuHw.dll')
b=unpack('<32I',f.cpu.mem_read(0x10058000,128))
errors+=check(5,'windows',lambda i:f.cpu.mem_read(b[i],2048))
raise SystemExit(bool(errors))
