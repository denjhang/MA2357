"""x86 slot adapter for both MA7 hardware builds. The caller supplies common inputs."""
from struct import pack,pack_into,unpack_from
import verify_family as f

entries=[0x1a78c,0x1b15c,0x1bb28,0x1dc48,0x1eed0,0x2013c,0x220cc,0x2337c,
         0x24624,0x25044,0x25a24,0x27a4c,0x28d34,0x29fec,0x2c028,0x2d324]
stages=[0,2,3,4,5,1]
fields=[0,4,12,16,36,68,72,76,80,84,88,92,96,100,104,148,152,156]
buffers=[0x180000,0x181000,0x182000]
noise_addr=0x10238620

class Hardware:
    def __init__(self,key,samples,coeff,lfo):
        f.load('dll/'+key+'/M7_EmuHw.dll')
        self.cpu=f.cpu
        self.key=key
        self.delta=0 if key=='9943a62862e2' else -228
        for j,w in enumerate(samples):
            self.cpu.mem_write(0x130000+j*2048,w.raw[:2048])
        self.cpu.mem_write(0x140000,bytes(coeff))
        self.cpu.mem_write(0x150000,bytes(lfo))
        # Windows splits K into mantissa and exponent. With exponent 4
        # its (mantissa << 4) >> exponent equals the supplied ARM coefficient.
        self.cpu.mem_write(0x160000,pack('<i',4)*8192)

    def setup(self,c,filt,noise):
        s=bytearray(0x240)
        for j in range(4):
            x=48*j
            o=92*j
            s[o+0x2a]=c.raw[x+45]
            s[o+0x6b]=c.raw[x+46]
            pack_into('<II',s,o+52,stages[c.raw[x+44]],0x130000+2048*j)
            s[o+64:o+68]=c[x+8:x+12]
            s[o+80:o+96]=c[x+20:x+36]
            s[o+96:o+100]=c[x+16:x+20]
            s[o+100:o+104]=c[x+36:x+40]
            s[o+108:o+112]=c[x+40:x+44]
            s[o+112:o+116]=c[x+12:x+16]
        s[468:476]=c[208:216]
        s[476:492]=c[192:208]
        s[516:520]=c[216:220]
        s[548:560]=c[220:232]
        pack_into('<I',s,544,0x120000)
        if filt:
            pack_into('<I',s,524,0x170000)
            obj=bytearray(176)
            for off,val in [(28,0x150000),(40,0x140000),(44,0x160000)]:
                pack_into('<I',obj,off,val)
            obj[8]=stages[filt.raw[96]]
            for j,off in enumerate(fields):
                obj[off:off+4]=filt[24+j*4:28+j*4]
            for j,off in enumerate([48,136,50,140,144]):
                obj[off]=filt.raw[97+j]
            self.cpu.mem_write(0x170000,bytes(obj))
            self.cpu.mem_write(noise_addr,bytes(noise))
        self.cpu.mem_write(f.S,bytes(s))

    def compare(self,alg,filtered,seed,amp,out,c,filt,noise):
        cpu=self.cpu
        n=len(amp)
        fn=0x10000000+entries[alg+8*filtered]+self.delta
        cpu.mem_write(0x120000,bytes(amp))
        cpu.mem_write(f.SP,pack('<6I',f.STOP,f.S,*buffers,n))
        cpu.reg_write(f.UC_X86_REG_ESP,f.SP)
        cpu.emu_start(fn,f.STOP,count=500000)
        test=(self.key,alg,filtered,seed,n)
        assert cpu.reg_read(f.UC_X86_REG_EIP)==f.STOP,test
        for addr,v in zip(buffers,out):
            ref=unpack_from('<%di'%n,cpu.mem_read(addr,4*n))
            diff=[(j,x,v[j]) for j,x in enumerate(ref) if x!=v[j]]
            assert not diff,(test,hex(addr),diff[:4])
        s=cpu.mem_read(f.S,0x240)
        assert s[476:492]==c[192:208],(test,'feedback',s[476:492].hex(),c[192:208].hex())
        for j in range(4):
            o=j*92
            x=j*48
            assert s[o+64:o+68]==c[x+8:x+12],(test,j,'phase')
            assert s[o+96:o+100]==c[x+16:x+20],(test,j,'level')
            assert s[o+52]==stages[c.raw[x+44]],(test,j,'stage')
        if filtered:
            obj=cpu.mem_read(0x170000,176)
            assert obj[8]==stages[filt.raw[96]],(test,'filter stage')
            for j,off in enumerate(fields):
                assert obj[off:off+4]==filt[24+j*4:28+j*4],(test,'filter',off)
            assert cpu.mem_read(noise_addr,4)==bytes(noise),(test,'noise')
