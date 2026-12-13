"""MA2SYN integer model. State is a little-endian bytearray, offsets in bytes."""
from struct import pack_into, unpack_from
MASK = 0xffffffff

def get(s,i):
    return unpack_from('<I',s,i)[0]

def put(s,i,v):
    pack_into('<I',s,i,v & MASK)

def signed(v):
    return ((v+0x80000000)&MASK)-0x80000000

def q15(a,b):
    return signed(a*b)>>15

def modulate(s,n,tables,fm):
    rate,am,pm=tables
    phase,index=(0x194,s[8]) if fm else (0x34,s[0x43]&3)
    old=get(s,phase)
    put(s,phase,old+rate[index]*n)
    def scale(src,dst,enable,depth,table,shift):
        v=get(s,src)
        if s[enable]:
            v=v*table[(s[depth]&3)*4096+(old>>20)]>>shift
        put(s,dst,v)
    if fm:
        for k in range(4 if s[4]==4 else 2):
            b=k*0x54
            scale(b+0x38,b+0x6c,b+0x64,b+0x65,pm,20)
            scale(b+0x48,b+0x68,b+0x29,b+0x27,am,15)
    else:
        scale(0x70,0xa8,0xa0,0xa1,pm,20)
        scale(0x80,0xa4,0x53,0x52,am,15)

def render(s,wave,left,right):
    """Mix one wavetable voice into signed 32-bit accumulators."""
    loop,end=get(s,28),get(s,32)
    if not 0<end<=65535 or end>=len(wave):
        raise ValueError('expected inclusive end index in 1..65535 and padded wave')
    for i in range(len(left)):
        stage=get(s,104)
        if not stage:
            break
        level=get(s,152)
        if stage in (2,3,6):
            if stage in (2,6):
                put(s,116,0)
            level=(level+get(s,132))&MASK
            stage=1 if stage==6 else (4 if level>=1<<31 else 3)
            level=min(level,1<<31)
        elif stage in (1,4,5):
            coeff=136 if stage==4 else (144 if stage==1 and not s[162] else 140)
            level=(level*get(s,coeff)>>30)&MASK
            if not level:
                stage=0
            elif stage==4 and level<=get(s,148):
                stage=5
        put(s,104,stage)
        put(s,152,level)
        pos=get(s,116)
        j=pos>>16
        if j>end:
            j=0
        k=j+1 if j<end else (loop if loop<end else j)
        value=wave[j]+(((wave[k]-wave[j])*(pos&65535))>>16)
        sample=max(-32767,min(32767,q15(value,q15(level>>16,get(s,164)))))
        for buf,gain in ((left,56),(right,60)):
            buf[i]=signed(buf[i]+q15(sample,get(s,gain)))
        pos=(pos+get(s,168))&MASK
        limit=end<<16
        if pos>=limit:
            pos=((pos-limit+(loop<<16))&MASK)%limit if loop<end else limit
        put(s,116,pos)

def envelope(s,b):
    """100299a0. b is the operator start, not the channel start."""
    stage=get(s,b+0x14)
    level=get(s,b+0x44)
    if stage in (2,3,6):
        if stage!=3:
            put(s,b+0x20,0)
        level=(level+get(s,b+0x30))&MASK
        stage=1 if stage==6 else (4 if level>=1<<31 else 3)
        level=min(level,1<<31)
    elif stage in (1,4,5):
        coeff=0x34 if stage==4 else (0x3c if stage==1 and not s[b+0x4a] else 0x38)
        level=(level*get(s,b+coeff)>>30)&MASK
        if not level:
            stage=0
        elif stage==4 and level<=get(s,b+0x40):
            stage=5
    put(s,b+0x14,stage)
    put(s,b+0x44,level)

def operator_sample(s,b,wave,mod):
    if not get(s,b+0x14):
        return 0
    envelope(s,b)
    phase=get(s,b+0x20)
    index=(((phase>>20)+(signed(mod<<14)>>15))>>2)&1023
    gain=q15(get(s,b+0x44)>>16,get(s,b+0x4c))
    put(s,b+0x20,phase+get(s,b+0x50))
    if not get(s,b+0x4c):
        return 0
    return max(-32767,min(32767,q15(wave[index],gain)))

def fm2(s,waves,algorithm,left,right,trace=None):
    if algorithm not in (0,1):
        raise ValueError(algorithm)
    shift=get(s,0x174)
    prev,older=signed(get(s,0x17c)),signed(get(s,0x180))
    for i in range(len(left)):
        feedback=signed(prev+older)>>(shift&31) if shift else 0
        a=operator_sample(s,0x1c,waves[0],feedback)
        b=operator_sample(s,0x70,waves[1],0 if algorithm else a)
        older,prev=prev,a
        if trace:
            trace(s,a,older,b)
        mix=a+b if algorithm else b
        for buf,offset in ((left,0x198),(right,0x19c)):
            buf[i]=signed(buf[i]+q15(mix,get(s,offset)))
    put(s,0x17c,prev)
    put(s,0x180,older)

# Each tuple lists the upstream operators for B, C, D, then the carriers.
ROUTES = {
    2: ('', '', '', 'ABCD'),
    3: ('', 'B', 'AC', 'D'),
    4: ('A', 'B', 'C', 'D'),
    5: ('A', '', 'C', 'BD'),
    6: ('', 'B', 'C', 'AD'),
    7: ('', 'B', '', 'ACD'),
}

def fm4(s,waves,algorithm,left,right,trace=None):
    """MA2SYN four-operator callback. Channel fields are unsigned x86 words."""
    routes=ROUTES[algorithm]
    shifts=[get(s,0x174),get(s,0x178)]
    histories=[0x17c]
    if algorithm==2 or (algorithm==5 and any(shifts)):
        histories.append(0x184)
    for i in range(len(left)):
        outputs={}
        for j,name in enumerate('ABCD'):
            mod=sum(outputs[x] for x in routes[j-1]) if j else 0
            feedback=j//2
            if not j%2 and feedback<len(histories):
                h=histories[feedback]
                shift=shifts[feedback]
                if shift:
                    mod=signed(get(s,h)+get(s,h+4))>>(shift&31)
                put(s,h+4,get(s,h))
            outputs[name]=operator_sample(s,28+j*84,waves[j],mod)
            if not j%2 and feedback<len(histories):
                put(s,h,outputs[name])
        mix=sum(outputs[x] for x in routes[3])
        for buf,offset in ((left,0x198),(right,0x19c)):
            buf[i]=signed(buf[i]+q15(mix,get(s,offset)))
        if trace:
            trace(s,outputs)
