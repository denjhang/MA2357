"""Build the optional local libma5u reference host in a fresh private directory."""

import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import wave


def replace_once(text, anchor, replacement):
    if text.count(anchor) != 1:
        raise ValueError("Unrecognized libma5u version at " + anchor)
    return text.replace(anchor, replacement)


def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def export_wave15(snapshot, dest):
    """Extract only the verified uninitialized WS15 window of this x86 build."""
    if digest(snapshot) != "be38049856d073d96537c8410c066d2c0f3e060a81a684e539a9554c31822ba6":
        raise ValueError("Unrecognized MA5 snapshot")
    address = 0x02E13FD8
    with snapshot.open("rb") as fp:
        while True:
            va, size = struct.unpack("<II", fp.read(8))
            if not va and not size:
                raise ValueError("WS15 region missing")
            if va <= address and address + 2048 <= va + size:
                fp.seek(address - va, 1)
                raw = fp.read(2048)
                break
            fp.seek(size, 1)
    if hashlib.sha256(raw).hexdigest() != (
        "46787077acbd404e6079358fa016a60d92dbcfbe1922979e2809287d15c85cad"
    ):
        raise ValueError("WS15 state mismatch")
    with dest.open("xb") as fp:
        fp.write(raw)


def build(src, dest, library, buses=False, bus_frames=0, load_only=False, dispatch=False,
          aux=False, hv_state=False, mixer=False, hv_pitch=False):
    buses = buses or aux
    dest.mkdir(parents=True, exist_ok=False)
    for name, prefix in [
        ("M5_EmuHw.dll", "f2702720d017"),
        ("M5_EmuSmw5.dll", "9bd7a8e24f9f"),
        ("m5_snapshot.bin", "be38049856d0"),
    ]:
        path = src / name
        h = digest(path)
        if not h.startswith(prefix):
            raise ValueError("Unexpected reference " + name)
        print(name, h)
        shutil.copyfile(path, dest / name)
    shutil.copyfile(library, dest / "libunicorn.dll")
    shutil.copyfile(library, dest / "unicorn.dll")
    print("libunicorn.dll", digest(library))
    s = (src / "ma5_uni.c").read_text(encoding="utf-8-sig")
    # Lock and Unlock must describe the same ring segments. The initial
    # 7680-byte request begins at 15360 in a 19200-byte ring. Returning
    # a contiguous first region made Unlock copy stale data for block 2.
    s = replace_once(s, "uint32_t ring = g_ctx ? g_ctx->ring_va : 0;",
                     """uint32_t ring = g_ctx ? g_ctx->ring_va : 0;
        if (bytes > RING_BYTES) abort();
        uint32_t wrap = off + bytes > RING_BYTES ? off + bytes - RING_BYTES : 0;
        bytes -= wrap;""")
    s = replace_once(s, "uint32_t z2 = 0;", "uint32_t z2 = wrap;")
    pump = "void ma5u_pump_seq(ma5u_ctx_t *c) {"
    s = replace_once(
        s,
        pump,
        pump + """
    static unsigned batches;
    if (++batches % 100 == 0 && uc_ctl_flush_tb(c->uc) != UC_ERR_OK) abort();
""",
    )
    anchor = "if (reg==0x24"
    s = replace_once(
        s,
        anchor,
        r"""
        static FILE *writes;
        if (!writes) writes=fopen("writes.csv","w");
        if (!writes || fprintf(writes,"%u,%u,%u\n",g_dbg_mmfcb,reg,val)<0) abort();
        """ + anchor,
    )
    if buses:
        entry = "if (a == 0x100a7bc0u)"
        s = replace_once(
            s,
            entry,
            r"""
    static uint32_t captured[2];
#ifdef MA5_HV_PITCH
    if(a==0x100affb2 || a==0x100b0192){
        static FILE *r;
        uint32_t state[4],length,base,sp,other,offset[2],voice,bank,selected;
        uint8_t entries,header[10]={0},next[10]={0};
        if(!r) r=fopen("rows.txt","w");
        if(!r || uc_mem_read(uc,0x101c7ccc,state,sizeof state) ||
           uc_mem_read(uc,0x101c870c,&length,4) ||
           uc_mem_read(uc,0x101c8710,&entries,1) ||
           uc_mem_read(uc,0x101c8714,offset,sizeof offset) ||
           uc_mem_read(uc,0x101c8804,&voice,4) ||
           uc_mem_read(uc,voice,&bank,4) ||
           uc_mem_read(uc,0x101c8814,&base,4)) abort();
        if(base && uc_mem_read(uc,base-10,header,10)) abort();
        if(entries==2 && offset[1] && uc_mem_read(uc,bank+offset[1],next,10)) abort();
        if(a==0x100affb2){
            static FILE *phones;
            uint8_t text[256];
            if(!phones) phones=fopen("phones.txt","w");
            if(!phones || uc_mem_read(uc,0x101c871c,text,sizeof text)) abort();
            fprintf(phones,"%u %x ",captured[1],bank);
            for(unsigned i=1;i<=text[0];i++) fprintf(phones,"%02x",text[i]);
            fputc('\n',phones);
            fprintf(r,"%u %u %u %u %u %u %u %u %u ",captured[1],state[0],state[1],
                    state[2],state[3],length,entries,offset[0],offset[1]);
            for(unsigned i=0;i<10;i++) fprintf(r,"%02x",header[i]);
            fputc(' ',r);
            for(unsigned i=0;i<10;i++) fprintf(r,"%02x",next[i]);
        } else {
            if(uc_reg_read(uc,UC_X86_REG_ESP,&sp) ||
               uc_reg_read(uc,UC_X86_REG_EDI,&selected) ||
               uc_mem_read(uc,sp+0x20,&other,4)) abort();
            fprintf(r," %u %u %u\n",selected,other?other-bank:0,base?base-bank:0);
        }
    }
    if(a==0x100b0192 || a==0x100b0435 || a==0x100b0695 || a==0x100c946e ||
       a==0x100b05a1 || a==0x100b060e){
        static FILE *f;
        uint32_t x;
        if(!f) f=fopen("pitch.txt","w");
        if(!f || uc_reg_read(uc,a==0x100c946e?UC_X86_REG_EAX:UC_X86_REG_ECX,&x))
            abort();
        fprintf(f,"%u %x ",captured[1],(unsigned)a);
        if(a==0x100b0192){
            uint8_t row[132]={0}, index, points, flags[16];
            uint32_t sp, frame, base, other, tick, length, step, pos, ptr[16];
#define HV_READ(addr, dest, size) do { if(uc_mem_read(uc,(addr),(dest),(size))) abort(); } while(0)
            if(uc_reg_read(uc,UC_X86_REG_ESP,&sp) ||
               uc_reg_read(uc,UC_X86_REG_EDI,&frame)) abort();
            HV_READ(sp+0x20,&other,4);
            HV_READ(sp+0x1c,&tick,4);
            HV_READ(0x101c8814,&base,4);
            HV_READ(0x101c7cd0,&step,4);
            HV_READ(0x101c870c,&length,4);
            HV_READ(0x101c7cdc,&pos,4);
            if(base) HV_READ(base+26*frame,row,26);
            if(other){
                HV_READ(other,row+26,26);
                row[116]=(length==5 || step==length-2)?8:4;
            }
            HV_READ(0x101c883c,row+52,8);
            HV_READ(0x101c881c,row+60,32);
            HV_READ(0x101c88cd,flags,16);
            HV_READ(0x101c88e0,ptr,64);
            for(unsigned i=0;i<8;i++){
                if(flags[i]==1) HV_READ(ptr[i]+pos,row+108+i,1);
                if(flags[8+i]==1) HV_READ(ptr[8+i]+2*pos,row+92+2*i,2);
            }
            HV_READ(0x101c7cea,row+117,1);
            HV_READ(0x101c8849,row+118,1);
            HV_READ(0x101c7ceb,&points,1);
            HV_READ(0x101c87a1,&index,1);
            if(!base) row[117]=127;
            if(!points) row[118]=1;
            if(points && !row[118]){
                uint32_t start,end,addr=0x101c7cec+8*index;
                HV_READ(addr,&start,4);
                HV_READ(addr+4,row+120,2);
                if(index+1<points){
                    HV_READ(addr+8,&end,4);
                    HV_READ(addr+12,row+122,2);
                    if(end>start){
                        uint32_t elapsed=tick-start,span=end-start;
                        memcpy(row+124,&elapsed,4);
                        memcpy(row+128,&span,4);
                    }
                }
            }
            for(unsigned i=0;i<sizeof row;i++) fprintf(f,"%02x",row[i]);
#undef HV_READ
        } else if(a==0x100c946e){
            unsigned char b[40];
            if(x>sizeof b || uc_mem_read(uc,0x10382306,b,x)) abort();
            for(unsigned i=0;i<x;i++) fprintf(f,"%02x",b[i]);
        } else if(a==0x100b05a1 || a==0x100b060e){
            int32_t base,bend,offset;
            int16_t range,shift;
            if(uc_reg_read(uc,UC_X86_REG_EBX,&base) ||
               uc_reg_read(uc,UC_X86_REG_EBP,&bend) ||
               uc_mem_read(uc,0x101c87ac,&range,2) ||
               uc_mem_read(uc,0x101c881a,&shift,2) ||
               uc_mem_read(uc,0x101c87a8,&offset,4)) abort();
            fprintf(f,"%d %d %d %d %d",base,bend,range,shift,offset);
        } else fprintf(f,"%d",(int32_t)x);
        fprintf(f,"\n");
    }
#endif
#ifdef MA5_MIXER
    if(a==0x2b01e36u || a==0x2b01e4eu){
        static FILE *out[2], *meta;
        unsigned post=a==0x2b01e4eu;
        uint32_t sp,base,ptr[2],n,fx;
        int16_t samples[2][1024];
        if(!out[post]) out[post]=fopen(post?"post.s16":"mix.s16","wb");
        if(!out[post] || uc_reg_read(uc,UC_X86_REG_ESP,&sp) ||
           uc_reg_read(uc,UC_X86_REG_EBX,&base) ||
           uc_mem_read(uc,sp+4,ptr,8) || uc_mem_read(uc,sp+0x24,&n,4) ||
           n>1024 || uc_mem_read(uc,ptr[0],samples[0],2*n) ||
           uc_mem_read(uc,ptr[1],samples[1],2*n)) abort();
        if(!post){
            uint8_t g[2],bypass;
            uint32_t enabled;
            if(!meta) meta=fopen("mix.csv","w");
            if(!meta || uc_mem_read(uc,base+0x6187,g,2) ||
               uc_mem_read(uc,base+0x6197,&bypass,1) ||
               uc_mem_read(uc,base+0x134,&fx,4) || uc_mem_read(uc,fx,&enabled,4) ||
               fprintf(meta,"%u,%u,%u,%u,%u\n",n,g[0],g[1],bypass,enabled)<0) abort();
        }
        for(unsigned i=0;i<n;i++){
            int16_t pair[2]={samples[0][i],samples[1][i]};
            if(fwrite(pair,4,1,out[post])!=1) abort();
        }
        return;
    }
#endif
#ifdef MA5_HV_STATE
    static uint8_t regs[36];
    if(a==0x2b03bc4u){
        uint32_t base,sp;
        if(uc_reg_read(uc,UC_X86_REG_EDI,&base) ||
           uc_reg_read(uc,UC_X86_REG_ESP,&sp) ||
           uc_mem_read(uc,base+0x6454,regs,35) ||
           uc_mem_read(uc,sp+0x54,regs+35,1)) abort();
        return;
    }
    if(a==0x2b06ddcu){
        static FILE *blocks;
        uint32_t sp,ctx,slot,ctrl[6],h[16]={0},release[128]={0};
        if(!blocks) blocks=fopen("hv_blocks.bin","wb");
        if(!blocks || uc_reg_read(uc,UC_X86_REG_ESP,&sp) ||
           uc_reg_read(uc,UC_X86_REG_ECX,&ctx) ||
           uc_mem_read(uc,sp+4,&slot,4) || uc_mem_read(uc,sp+16,h+1,4) ||
           uc_mem_read(uc,ctx+0x1920,ctrl,sizeof ctrl) || ctrl[4]>128 ||
           uc_mem_read(uc,ctrl[3],release,ctrl[4]*4) ||
           uc_mem_read(uc,ctrl[5]+176,h+5,4) || uc_mem_read(uc,ctrl[5],h+6,4) ||
           uc_mem_read(uc,slot+0xcc,h+7,16) ||
           uc_mem_read(uc,slot+0xbc,h+11,1) || uc_mem_read(uc,slot+0xb4,h+12,1) ||
           uc_mem_read(uc,slot+0xbb,h+13,1) || uc_mem_read(uc,slot+0xb6,h+14,1)) abort();
        h[0]=captured[1]; h[2]=ctrl[0]; h[3]=ctrl[2]; h[4]=ctrl[4];
        if(fwrite(h,sizeof h,1,blocks)!=1 || fwrite(regs,sizeof regs,1,blocks)!=1 ||
           fwrite(release,sizeof release,1,blocks)!=1) abort();
        return;
    }
    if(a==0x2b06ee8u){
        static FILE *trace;
        uint32_t sp,z[4],h[5],v[70];
        if(!trace) trace=fopen("hv.bin","wb");
        if(!trace || uc_reg_read(uc,UC_X86_REG_ESP,&sp) ||
           uc_reg_read(uc,UC_X86_REG_EBP,&h[4]) ||
           uc_reg_read(uc,UC_X86_REG_EBX,&h[1]) ||
           uc_mem_read(uc,h[4],v,sizeof v) || uc_mem_read(uc,sp,z,sizeof z)) abort();
        if(v[61]){
            h[0]=captured[1]; h[2]=z[3]; h[3]=z[0];
            if(fwrite(h,sizeof h,1,trace)!=1 || fwrite(v,sizeof v,1,trace)!=1) abort();
        }
        return;
    }
#endif
#ifdef MA5_DISPATCH
    if (a==0x2b01ff7u) {
        static FILE *events;
        uint32_t sp, pair[2];
        if (!events) events=fopen("dispatch.csv","w");
        if (!events || uc_reg_read(uc,UC_X86_REG_ESP,&sp) ||
            uc_mem_read(uc,sp,pair,sizeof pair) ||
            fprintf(events,"%u,%u,%u,%u\n",captured[1],g_dbg_mmfcb,pair[0],pair[1])<0)
            abort();
        return;
    }
#endif
    if (a==0x2b1c4e8u || a==0x2b01cd1u) {
        static FILE *logs[2];
        unsigned j=a==0x2b01cd1u;
        uint32_t sp, base, ptr[2], n, block[2][1024];
        uc_reg_read(uc,UC_X86_REG_ESP,&sp);
        if(j){
            uc_reg_read(uc,UC_X86_REG_EBX,&base);
            if(uc_mem_read(uc,base+0x64b8,ptr,8) || uc_mem_read(uc,sp+0x24,&n,4)) abort();
        }else{
            if(uc_mem_read(uc,sp+4,ptr,8) || uc_mem_read(uc,sp+12,&n,4)) abort();
        }
        if (n>1024) abort();
        if (!logs[j]) logs[j]=fopen(j?"dry.s32":"fm.s32","wb");
        if(!logs[j] || uc_mem_read(uc,ptr[0],block[0],4*n) || uc_mem_read(uc,ptr[1],block[1],4*n)) abort();

        const uint32_t target=MA5_BUS_FRAMES;
        if(target && n>target-captured[j]) n=target-captured[j];
        for(unsigned i=0;i<n;i++){
            uint32_t pair[2]={block[0][i],block[1][i]};
            if(fwrite(pair,8,1,logs[j])!=1) abort();
        }
#ifdef MA5_AUX
        static FILE *aux;
        if(j && n){
            if(!aux) aux=fopen("aux.s32","wb");
            if(!aux || uc_mem_read(uc,base+0x64c0,ptr,8) ||
               uc_mem_read(uc,ptr[0],block[0],4*n) ||
               uc_mem_read(uc,ptr[1],block[1],4*n)) abort();
            for(unsigned i=0;i<n;i++){
                uint32_t pair[2]={block[0][i],block[1][i]};
                if(fwrite(pair,8,1,aux)!=1) abort();
            }
        }
#endif
        captured[j]+=n;
        if(target && captured[0]==target && captured[1]==target){
#ifdef MA5_AUX
            if(!aux || fclose(aux)) abort();
#endif
            if(fclose(logs[0]) || fclose(logs[1])) abort();
            exit(0);
        }
        return;
    }
    """ + entry,
        )
        anchor = "uc_hook_add(c->uc, &c->intr_hook,"
        s = replace_once(
            s,
            anchor,
            """
    { uc_hook taps[15];
#ifdef MA5_HV_PITCH
      static const uint32_t pitch_pc[]={0x100affb2,0x100b0192,0x100b0435,0x100b0695,0x100c946e,
                                        0x100b05a1,0x100b060e};
      for(unsigned i=0;i<7;i++)
          if(uc_hook_add(c->uc,&taps[8+i],UC_HOOK_CODE,hook_code,c,
                         pitch_pc[i],pitch_pc[i])) abort();
#endif
#ifdef MA5_MIXER
      if(uc_hook_add(c->uc,&taps[6],UC_HOOK_CODE,hook_code,c,0x2b01e36,0x2b01e36) ||
         uc_hook_add(c->uc,&taps[7],UC_HOOK_CODE,hook_code,c,0x2b01e4e,0x2b01e4e)) abort();
#endif
#ifdef MA5_HV_STATE
      if(uc_hook_add(c->uc,&taps[4],UC_HOOK_CODE,hook_code,c,0x2b03bc4,0x2b03bc4) ||
         uc_hook_add(c->uc,&taps[5],UC_HOOK_CODE,hook_code,c,0x2b06ddc,0x2b06ddc)) abort();
      if(uc_hook_add(c->uc,&taps[3],UC_HOOK_CODE,hook_code,c,0x2b06ee8,0x2b06ee8)) abort();
#endif
#ifdef MA5_DISPATCH
      if(uc_hook_add(c->uc,&taps[2],UC_HOOK_CODE,hook_code,c,0x2b01ff7,0x2b01ff7)) abort();
#endif
      if(uc_hook_add(c->uc,&taps[0],UC_HOOK_CODE,hook_code,c,0x2b1c4e8,0x2b1c4e8) ||
         uc_hook_add(c->uc,&taps[1],UC_HOOK_CODE,hook_code,c,0x2b01cd1,0x2b01cd1)) abort(); }
    """ + anchor,
        )
    if buses:
        s = f"#define MA5_BUS_FRAMES {bus_frames}u\n" + s
    if dispatch:
        s = "#define MA5_DISPATCH 1\n" + s
    if mixer:
        s = "#define MA5_MIXER\n" + s
    if hv_pitch:
        s = "#define MA5_HV_PITCH\n" + s
    if hv_state:
        s = "#define MA5_HV_STATE\n" + s
    if aux:
        s = "#define MA5_AUX 1\n" + s
    (dest / "capture.c").write_text(s, encoding="utf8")
    stubs = (src / "win32_stubs.c").read_text(encoding="utf-8-sig")
    stubs = replace_once(stubs, "uint8_t code[14] = {", "uint8_t code[] = {")
    # SMW5 b7813 polls QPC inside the audio callback. The next host tick
    # cannot arrive until it returns. Advance only the private QPC clock.
    stubs = replace_once(
        stubs,
        "uint64_t z = (uint64_t)st->tick_ms * 10000ull;",
        """static uint64_t last;
        uint64_t z = (uint64_t)st->tick_ms * 10000ull;
        if (z <= last) z = last + 1000;
        last = z;""",
    )
    (dest / "stubs.c").write_text(stubs, encoding="utf8")
    runner = (src / "test_render_u.c").read_text(encoding="utf-8-sig")
    runner = replace_once(runner, "(int)(secs * 48.0)", "(int)(secs * 50.0 + 0.5)")
    if load_only:
        runner = replace_once(runner, "if (ma5u_open_standby_start(c) != 0)",
                              "return 0;\n    if (ma5u_open_standby_start(c) != 0)")
    (dest / "runner.c").write_text(runner, encoding="utf8")
    subprocess.run(
        [
            "gcc",
            "-O2",
            "-I" + str(src),
            "capture.c",
            "runner.c",
            src / "pe_loader.c",
            "stubs.c",
            src / "seh.c",
            "libunicorn.dll",
            "-o",
            "capture.exe",
        ],
        cwd=dest,
        check=True,
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("unicorn", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("song", type=Path)
    p.add_argument("seconds", type=int, nargs="?", metavar="SECONDS")
    lengths = p.add_mutually_exclusive_group()
    lengths.add_argument(
        "--match",
        type=Path,
        help="Capture only whole 20 ms blocks within this WAV (prefix comparison)",
    )
    lengths.add_argument(
        "--cover",
        type=Path,
        help="Capture enough 20 ms blocks to cover this reference-mode WAV",
    )
    p.add_argument("--dispatch", action="store_true",
                   help="Also log register dispatch with dry frame and MMF callback indices")
    p.add_argument("--buses", action="store_true")
    p.add_argument("--aux", action="store_true",
                   help="Also capture the stereo auxiliary pair at the output mixer")
    lengths.add_argument("--bus-frames", type=int,
                         help="Stop at exactly N internal bus frames, without a host WAV")
    p.add_argument("--hv-pitch", action="store_true",
                   help="Capture private speech tuning inputs and packed register frames")
    p.add_argument("--hv-state", action="store_true",
                   help="Capture private active HV sample states and auxiliary stereo")
    p.add_argument("--mixer", action="store_true",
                   help="Capture mixer gains and stereo samples before and after output filtering")
    args = p.parse_args()
    if args.mixer and args.bus_frames is not None:
        p.error("--mixer requires host output, use seconds, --match or --cover")
    args.aux |= args.hv_state or args.mixer
    target = args.match or args.cover
    if sum(x is not None for x in (args.seconds, target, args.bus_frames)) != 1:
        p.error("Specify seconds, --match WAV, --cover WAV or --bus-frames N")
    if args.bus_frames is not None:
        blocks = (args.bus_frames + 959) // 960
    elif target:
        with wave.open(str(target), "rb") as w:
            if w.getframerate() != 48000:
                p.error("Expected a 48 kHz WAV")
            frames = w.getnframes()
            blocks = (frames + (959 if args.cover else 0)) // 960
            print("Reference frames minus WAV frames", blocks * 960 - frames)
    else:
        blocks = args.seconds * 50
    if not 1 <= blocks <= 180000:
        p.error("Duration must be 0.02 to 3600 seconds")
    dest = args.output.resolve()
    build(args.source.resolve(), dest, args.unicorn.resolve(),
          args.buses or args.dispatch or bool(args.bus_frames), args.bus_frames or 0,
          dispatch=args.dispatch, aux=args.aux, hv_state=args.hv_state, mixer=args.mixer,
          hv_pitch=args.hv_pitch)
    shutil.copyfile(args.song, dest / "input.mmf")
    with (dest / "capture.log").open("wb") as log:
        subprocess.run(
            [dest / "capture.exe", "input.mmf", str(blocks / 50)],
            cwd=dest,
            stdout=log,
            stderr=log,
            check=True,
            timeout=120 + 60 * (blocks / 50),
        )
    if args.bus_frames:
        (dest / "ma5u_test.wav").unlink(missing_ok=True)
        names = ("fm.s32", "dry.s32", "aux.s32") if args.aux else ("fm.s32", "dry.s32")
        for name in names:
            if (dest / name).stat().st_size != args.bus_frames * 8:
                raise ValueError("Incomplete reference bus capture")
        print("Captured", args.bus_frames, "internal frames")
        return
    with wave.open(str(dest / "ma5u_test.wav"), "rb") as w:
        n = blocks * 960
        if (w.getframerate(), w.getsampwidth(), w.getnchannels(), w.getnframes()) != (
            48000,
            2,
            2,
            n,
        ) or len(w.readframes(n)) != 4 * n:
            raise ValueError("Incomplete reference capture")
    print("Captured", n, "frames")


if __name__ == "__main__":
    main()
