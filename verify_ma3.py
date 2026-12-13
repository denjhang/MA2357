"""Reuse the MA-2 vector generator with MA-3 x86 entry points and ROM addresses."""
import verify_native as t
import verify_family as family
from struct import pack,unpack_from

def run():
    family.load('dll/fe23024433ab/ma3smwemu.dll')
    t.cpu=family.cpu
    t.lib.ma2_mix=t.lib.ma3_mix
    address={0x2e280:0x264a0,0x30070:0x28280,0x33b70:0x2bd60,0x2ab0:0x2ab0,0x33830:0x2ba20}
    def mapped(addr,*args):
        off=addr-0x10000000
        if 0x2e360<=off<=0x30010: off-=0x7df0
        elif 0x31d60<=off<=0x337f0:off-=0x7e10
        else:off=address[off]
        stack=pack('<'+'I'*(1+len(args)),0x1d0000,*args)
        t.cpu.mem_write(0x1c0000,stack)
        t.cpu.reg_write(family.UC_X86_REG_ESP,0x1c0000)
        t.cpu.emu_start(0x10000000+off,0x1d0000,count=3000000)
        assert t.cpu.reg_read(family.UC_X86_REG_EIP)==0x1d0000
    t.call=mapped
    equal=t.equal
    def normalized(tag,a,b):
        if len(a)==428*32:
            a=bytearray(a)
            for j in range(32):
                for k in [52,136,220,304,424]:
                    p=428*j+k
                    if a[p:p+4]!=b[p:p+4]:
                        x,y=[unpack_from('<I',s,p)[0] for s in (a,b)]
                        assert x and y,(tag,j,k,x,y)
                        a[p:p+4]=b[p:p+4]
        equal(tag,a,b)
    t.equal=normalized
    t.fm()
    t.wt([(0x1011e594,0x10077a78),(0x1011e598,0x10078188),(0x1011e59c,0x10077d88)])
    t.pcm()
    t.adpcm()
if __name__=='__main__':run()
