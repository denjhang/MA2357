from oracle import cpu,call,base,pack,unpack,S,u,Path,pe,SP,STOP
from unicorn.x86_const import *
import sys
ma3='--ma3' in sys.argv
if ma3:
    sys.argv.remove('--ma3')
    import verify_family as family
    family.load('dll/fe23024433ab/ma3smwemu.dll')
    cpu=family.cpu
    import pefile
    pe=pefile.PE('dll/fe23024433ab/ma3smwemu.dll')
data=Path(sys.argv[1] if len(sys.argv)>1 else 'samples/deflemask.mmf').read_bytes()
cpu.mem_write(S,data)
cpu.reg_write(UC_X86_REG_FPCW,0x37f)
def run(addr,*args):
    try:
        cpu.mem_write(SP,pack('<'+'I'*(1+len(args)),STOP,*args))
        cpu.reg_write(UC_X86_REG_ESP,SP)
        cpu.emu_start(base+addr,STOP,count=100000000)
        assert cpu.reg_read(UC_X86_REG_EIP)==STOP
    except Exception as e:
        print(e,hex(cpu.reg_read(UC_X86_REG_EIP)),cpu.mem_read(cpu.reg_read(UC_X86_REG_ESP),32).hex())
        raise
    a=cpu.reg_read(UC_X86_REG_EAX)
    print(hex(addr),hex(a))
    return a
cpu.mem_map(0,4096)
cpu.mem_map(0x300000,0x800000)
heap=0x300000
def alloc(c,a,size,d):
    global heap
    esp=c.reg_read(UC_X86_REG_ESP)
    ret,n=unpack('<II',c.mem_read(esp,8))
    c.reg_write(UC_X86_REG_EAX,heap)
    heap+=(n+15)&~15
    assert heap<0xb00000
    c.reg_write(UC_X86_REG_ESP,esp+4)
    c.reg_write(UC_X86_REG_EIP,ret)
allocator=0x10035c9b if ma3 else 0x1003daab
cpu.hook_add(u.UC_HOOK_CODE,alloc,begin=allocator,end=allocator)
obj=0x100abfb4 if ma3 else 0x100b6f84
cpu.reg_write(UC_X86_REG_ECX,obj)
run(0x21700 if ma3 else 0x294b0)
print(cpu.mem_read(obj+0x67f54,12).hex())
stubs={'GetProcessHeap':(0,1),'HeapFree':(3,1),'HeapAlloc':(3,0),'CreateThread':(6,1),'SetThreadPriority':(2,1),'waveOutOpen':(6,0),
       'waveOutPrepareHeader':(3,0),'waveOutWrite':(3,0),'waveOutUnprepareHeader':(3,0),
       'EnterCriticalSection':(1,0),'LeaveCriticalSection':(1,0),
       'InitializeCriticalSection':(1,0),'Sleep':(1,0),'GetTickCount':(0,0),
       'PostThreadMessageA':(4,1),'timeGetTime':(0,0)}
for group in pe.DIRECTORY_ENTRY_IMPORT:
 for item in group.imports:
    name=(item.name or b'').decode()
    if name in stubs:
        argc,res=stubs[name]
        addr=0x200000-16*(1+list(stubs).index(name))
        cpu.mem_write(addr,b'\xb8'+pack('<I',res)+b'\xc2'+pack('<H',argc*4))
        cpu.mem_write(item.address,pack('<I',addr))
def allocate(c,a,size,d):
    global heap
    n=unpack('<I',c.mem_read(c.reg_read(UC_X86_REG_ESP)+12,4))[0]
    c.reg_write(UC_X86_REG_EAX,heap)
    heap+=(n+15)&~15
    assert heap<0xb00000
    c.reg_write(UC_X86_REG_EIP,a+5)
loc=0x200000-16*(1+list(stubs).index('HeapAlloc'))
cpu.hook_add(u.UC_HOOK_CODE,allocate,begin=loc,end=loc)
events=[]
def capture(c,a,size,d):
    esp=c.reg_read(UC_X86_REG_ESP)
    ret,*args=unpack('<7I',c.mem_read(esp,28))
    events.append(args)

event_pc=0x10017350 if ma3 else 0x1001f800
cpu.hook_add(u.UC_HOOK_CODE,capture,begin=event_pc,end=event_pc)
run(0x4d30)
run(0x4d50,1)
run(0x4d70,1,S,len(data),0,0,0)
run(0x4db0,1,1,0,0)
run(0x4e10,1,1,0,0)
run(0x4e70,1,1,0,0)


def word(addr):
    return unpack('<I',cpu.mem_read(addr,4))[0]
commands=[]
now=0
def trace(c,pc,size,data):
    op,n=data
    raw=unpack('<'+'I'*n,c.mem_read(c.reg_read(UC_X86_REG_ESP)+4,n*4))
    args=list(raw)
    args[0]&=255
    if op==6:args[1]=bytes(c.mem_read(args[1],81)).hex()
    elif op==5:args[1]&=255;args[2]&=65535
    elif op==7:pass
    elif n==2:args[1]&=255
    commands.append((now,op,*args))
    if verify:
        ch=P(mirror+428*args[0])
        if op==6:assert lib.ma2_voice(ch,bytes.fromhex(args[1]),81)==0
        elif op in (0,1,9):lib.ma2_key(ch,255 if op==9 else op)
        elif op==5:lib.ma2_pitch(ch,args[1],args[2],word(c.reg_read(UC_X86_REG_ECX)+args[0]*428+16))
        elif op==7:lib.ma2_pitch(ch,C.c_ubyte.from_address(ch.value+11).value,C.c_uint16.from_address(ch.value+12).value,args[1])
        else:{2:lib.ma2_volume,3:lib.ma2_pan,4:lib.ma2_vibrato,8:lib.ma2_sustain}[op](ch,args[1])
for pc,op,n in [(0x2e360,6,2),(0x2e790,2,2),(0x2eec0,3,2),(0x2ff90,4,2),
                (0x2ffc0,8,2),(0x2e720,5,3),(0x2e760,7,2),(0x2ff00,1,1),
                (0x2ff30,0,1),(0x2ff60,9,1)]:
    if ma3:pc-=0x7df0
    cpu.hook_add(u.UC_HOOK_CODE,trace,(op,n),begin=base+pc,end=base+pc)
queue=[]
verify=len(sys.argv)>3
frames=0
if verify:
    import wave
    from verify_native import lib,P,C
    slots=cpu.mem_read(obj+7,1)[0]
    assert slots in (16,32)
    mirror=lib.test_reset()
    for j in range(32):
        C.c_uint8.from_address(mirror+428*j+24).value=cpu.mem_read(word(obj+0x67f54)+428*j+24,1)[0]
        if j<slots: lib.ma2_pan(P(mirror+428*j),64)
    states=open(sys.argv[4],"rb") if len(sys.argv)>4 else None
    wav=wave.open(sys.argv[3],'rb')
    blocks=iter([int(line.split()[1]) for line in Path(sys.argv[3]).with_suffix('.txt').read_text().splitlines() if line.startswith('0 ')])
    hdr=0x220000
    cpu.mem_map(hdr,0x10000)
    print('buffers',cpu.mem_read(obj-4+0x67f88,24).hex(),flush=True)
    def advance(limit):
        global frames
        while frames<limit:
            n=next(blocks)
            assert frames+n<=limit and n<=512,(frames,n,limit)
            cpu.mem_write(hdr,pack('<II',hdr+256,4*n))
            cpu.reg_write(UC_X86_REG_ECX,obj-4)
            cpu.mem_write(SP,pack('<II',STOP,hdr))
            cpu.reg_write(UC_X86_REG_ESP,SP)
            cpu.emu_start(base+(0x5470 if ma3 else 0x5490),STOP)
            raw=bytes(cpu.mem_read(hdr+256,4*n))
            expected=wav.readframes(n)
            ll,rr=(C.c_int32*n)(),(C.c_int32*n)()
            (lib.ma3_mix if ma3 else lib.ma2_mix)(P(mirror),ll,rr,n)
            ref=cpu.mem_read(word(obj+0x67f54),slots*428)
            got=C.string_at(mirror,slots*428)
            if states:
                actual=states.read(slots*428)
                if len(actual)!=len(got):
                    raise AssertionError(("short snapshot",frames,len(actual)))
                if actual!=got:
                    idx=next(i for i,b in enumerate(actual) if b!=got[i])
                    raise AssertionError(("C sequencer state",frames,"slot",idx//428,
                                          "offset",idx%428,"actual",actual[idx],"expected",got[idx]))
            if ma3:
                for j in range(slots):
                    for offset in [52,136,220,304,424]:
                        p=j*428+offset
                        ref[p:p+4]=got[p:p+4]
            if ref!=got:
                print('fields',frames,[(i//428,hex(i%428),ref[i],got[i]) for i in range(len(ref)) if ref[i]!=got[i]][:20])
                raise AssertionError
            if raw!=expected:
                k=next(k for k in range(4*n) if raw[k]!=expected[k])
                print('first difference',frames+k//4,raw[k:k+16].hex(),expected[k:k+16].hex(),'gain',word(obj+0x5d8),flush=True)
                for j in range(8):
                    w=word(obj+0x67f58)+j*172
                    if word(w+8):print('wt',j,word(w+28),word(w+32),word(w+116)/65536,word(w+168))
                print('pcm',cpu.mem_read(word(obj+0x67f5c)+0x284,80).hex())
                raise AssertionError
            frames+=n
            if frames%200000<n: print('verified',frames,flush=True)

def run_tick(addr,*args):
    cpu.mem_write(SP,pack('<'+'I'*(1+len(args)),STOP,*args))
    cpu.reg_write(UC_X86_REG_ESP,SP)
    cpu.emu_start(addr,STOP,count=3000000)
    assert cpu.reg_read(UC_X86_REG_EIP)==STOP
ring=0x100a7bb0 if ma3 else 0x100b2b80
for i in range(200000):
    pos,end=word(ring+0x2014),word(ring+0x2018)
    if pos==end:break
    now,msg=unpack('<II',cpu.mem_read(ring+pos*8,8))
    cpu.mem_write(ring+0x2014,pack('<I',(pos+1)%1024))
    if verify:advance(now*48 if ma3 else (now*441+5)//10)
    queue.append((now,msg))
    run_tick(0x10004350,msg)
    if i%128==0 or (pos+1)%1024==end:run_tick(0x10003140)
else:raise RuntimeError('queue iteration limit')
if verify:
    if states:assert not states.read(1)
    assert frames==wav.getnframes()
    print('original MMF -> waveOut MATCH',frames,flush=True)
from collections import Counter
print('queue',len(queue),'events',len(events),'commands',len(commands),now,'master',word(obj+0x5d8),cpu.mem_read(obj,20).hex())
print(Counter(x[2] for x in events),Counter(x[1] for x in commands))
for name,rows in [('score_events',events),('score_commands',commands),('score_queue',queue)]:
    with open((sys.argv[2] if len(sys.argv)>2 else '')+name+'.txt','w') as f:
        for line in rows:print(*line,file=f)
