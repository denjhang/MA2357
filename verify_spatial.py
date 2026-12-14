from ma7_oracle import a,b,m,r,put,words,call
from pathlib import Path
import ctypes as C
from random import Random
lib=C.CDLL(str(Path('native/spatial_test.dll').resolve()))
rng=Random(735)
motion=(C.c_int32*129)()
state=(C.c_int32*38)()
for i in range(8192):
    if i%64==0:
        put(m,[-123]*129)
        call(0x24f550,m)
        lib.ma7_motion_init(motion)
        assert words(m,129)==tuple(motion)
        state[0]=0
        put(b,state)
    x=[rng.randint(-2000000,2000000) for _ in range(38)]
    x[0]=1<<i if i<17 else rng.randrange(1<<17)
    x[6]=rng.randrange(3)
    x[7:9]=[rng.randint(-180,180) for _ in range(2)]
    x[10]=rng.choice([0,1,20,21,655340,rng.randrange(10000000)])
    event=(C.c_int32*38)(*x)
    put(a,x)
    call(0x24f768,a,b,m)
    lib.ma7_motion_set(motion,state,event)
    for addr,data in [(a,event),(b,state),(m,motion)]:
        diff=[(j,v,data[j]) for j,v in enumerate(words(addr,len(data))) if data[j]!=v]
        assert not diff,(i,hex(addr),diff,x)
print('MA7 ARM64 8192 control transitions OK')
for i in range(8192):
    state[0]=rng.choice([0,2,4,8,2048,4096,8192,16384,65536])
    state[24]=rng.randrange(3)
    motion[4]=rng.randrange(3)
    motion[1]=rng.choice([0,65536,rng.randrange(200000)])
    for j in range(56,59):motion[j]=rng.randint(-524288,524287)
    result=(C.c_int32*9)(0,0,rng.choice([1024,500]),0,0,0,*[rng.randint(-32767,32767) for _ in range(3)])
    put(b,state)
    put(m,motion)
    put(r,result)
    ref=call(0x26f358,b,m,r)
    rc=lib.ma7_doppler(motion,state,result)
    assert ref==rc and words(r,9)==tuple(result),(i,ref,rc,words(r,9),tuple(result),motion[1],motion[56:59],state[0],state[24])
print('MA7 ARM64 8192 Doppler updates OK')
for i in range(512):
    call(0x24f550,m)
    call(0x250948,m)
    lib.ma7_motion_init(motion)
    motion[0]=1
    state=(C.c_int32*38)()
    result=(C.c_int32*12)()
    put(b,state)
    put(r,result)
    for seq in range(3):
        x=[11,0,0,0,0,0,1,*[rng.randint(-1000000,1000000) for _ in range(3)],rng.randrange(141),*[rng.randint(-500000,500000) for _ in range(3)]]+[0]*24
        event=(C.c_int32*38)(*x)
        put(a,x)
        call(0x24f768,a,b,m)
        lib.ma7_motion_set(motion,state,event)
        for tick in range(12):
            ref=call(0x25095c,b,m,r)
            rc=lib.ma7_motion_tick(motion,state,result)
            assert ref==rc,(i,seq,tick,ref,rc)
            for addr,data in [(b,state),(m,motion),(r,result)]:
                diff=[(j,v,data[j]) for j,v in enumerate(words(addr,len(data))) if data[j]!=v]
                assert not diff,(i,seq,tick,hex(addr),diff,x[:14],motion[5:14])
print('MA7 ARM64 18432 position and velocity ticks OK')
