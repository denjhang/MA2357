"""Compare Mobile channel controls and logical releases with original x86."""
import ctypes as C
import _ctypes
from pathlib import Path
from random import Random
from struct import pack, unpack
import subprocess
import tempfile

import verify_family as f
from audit_functions import IMAGES

BRIDGE = r"""
#define main renderer_main
#include "hps.c"
#undef main
static player p;
int hps_tone_probe(int kind, const u8 *input, const u8 *packed, u8 *actual, u8 *expected) {
    unsigned len = kind == 3 && (input[3] & 7) >= 2 ? 28 : 18;
    u8 data[29] = {0};
    data[0] = (u8)len;
    data[1] = 67;
    data[2] = (u8)kind;
    memcpy(data + 3, input, len - 3);
    data[len] = 247;
    span message = {data, len + 1};
    p.voices = 0;
    memset(&p.bank[0], 0, sizeof p.bank[0]);
    if (!exclusive(&p, &message, 1) || !p.voices)
        return 255;
    actual[0] = p.bank[0].bank;
    actual[1] = p.bank[0].pc;
    memcpy(actual + 2, p.bank[0].voice, 81);
    return ma2_unpack_fm(expected, packed, len == 18 ? 16 : 30);
}
static pending_gate gates[3];
double frequency_probe(unsigned root, unsigned cents, unsigned key) {
    return mobile_frequency(root, cents, key);
}
u32 pitch_probe(int wt, int pc, int note) {
    return wt ? mobile_wt_pitch(pc,note) : mobile_program_pitch(pc,note);
}
static u8 pages[256*128];
static const u8 *probe_reader(void *ctx, unsigned page, unsigned key) {
    u8 *entry = (u8 *)ctx + 128*page + key;
    return *entry == 255 ? NULL : entry;
}
int resolve_probe(int bank, int pc, int note, int a, int b, int selected, int fallback) {
    pages[b] = fallback;
    pages[a] = selected;
    const u8 *entry = mobile_resolve(bank, pc, note, probe_reader, pages);
    return entry ? (int)(entry - pages) : -1;
}
void hps_cue_probe(const u8 *bytes, unsigned size, unsigned *out) {
    hps_cues((span){bytes, size}, out);
}
int atr_var_probe(const u8 *bytes, unsigned size) {
    span input = {bytes, size};
    return atr_var(&input);
}
int hps_timing_probe(const u8 *bytes, unsigned size, unsigned start, unsigned stop, unsigned *out) {
    player *test = calloc(1, sizeof *test);
    if (!test) return -1;
    test->start = UINT32_MAX;
    int ok = sequence(test, (span){bytes, size}, 1, 1, HPS_SINGLE, start, stop);
    out[0] = test->start;
    out[1] = test->end;
    dispose(test);
    return ok && out[0] != UINT32_MAX ? 0 : 2;
}
int atr_timing_probe(const u8 *bytes, unsigned size, unsigned start, unsigned stop, unsigned *out) {
    player *test = calloc(1, sizeof *test);
    if (!test) return -1;
    test->start = UINT32_MAX;
    int ok = sequence(test, (span){bytes, size}, 1, 1, ATR_AUDIO, start, stop);
    if (ok && test->start != UINT32_MAX) {
        out[0] = test->start;
        out[1] = test->count ? test->events[test->count-1].frame : 0;
    } else ok = 0;
    dispose(test);
    return ok ? 0 : 2;
}
void atr_cue_probe(const u8 *data, unsigned size, unsigned *out) {
    atr_cue cue = atr_cue_read((span){data, size});
    out[0] = cue.start;
    out[1] = cue.stop;
}
int atr_bounds_probe(unsigned start, unsigned stop, unsigned size) {
    u32 a, b;
    return atr_cue_bounds((atr_cue){start, stop}, size, &a, &b) ? 0 : 2;
}
int audio_parts_probe(const u8 *data, unsigned size, unsigned *out) {
    audio_parts parts = {0};
    int status = audio_parts_read((span){data, size}, &parts);
    if (status) return status;
    out[0] = parts.cue.p ? (unsigned)(parts.cue.p-data) : 0;
    out[1] = (unsigned)parts.cue.n;
    out[2] = (unsigned)(parts.score.p-data);
    out[3] = (unsigned)parts.score.n;
    out[4] = parts.tick;
    for (unsigned i=1; i<63; ++i) {
        span wave = parts.wave[i];
        if (wave.p) {
            out[5+3*(i-1)] = parts.rate;
            out[6+3*(i-1)] = (unsigned)(wave.p-data);
            out[7+3*(i-1)] = (unsigned)wave.n;
        }
    }
    return 0;
}
int time_unit_probe(unsigned code) {
    return score_unit((u8)code);
}
int track_parts_probe(const u8 *data, unsigned size, int mobile, unsigned *result) {
    score_parts parts = {0};
    int status = score_parts_read((span){data, size}, mobile, &parts);
    if (!status) {
        for (unsigned i=0; i<M_PARTS; ++i) {
            span item = parts.part[i];
            result[i*2] = item.p ? (unsigned)(item.p-data) : 0;
            result[i*2+1] = (unsigned)item.n;
        }
        result[8] = parts.tick;
    }
    return status;
}
unsigned sample_header_probe(const u8 *data, unsigned size, unsigned *kind) {
    span input = {data, size}, body;
    const u8 *id;
    if (!sample_chunk(&input, &id, &body)) return UINT32_MAX;
    *kind = !memcmp(id, "Mwa", 3) ? (unsigned)id[3] * 256 + 13 : 0xffff;
    return (unsigned)body.n;
}
unsigned read_word_probe(const u8 *data, unsigned start, unsigned *end) {
    span input = {data+start, 4};
    const u8 *word;
    if (!take(&input, 4, &word)) return 0;
    *end = (unsigned)(input.p-data);
    return be(word);
}
int clip_probe(int model, const u8 *body, unsigned bytes, unsigned slot) {
    player *test = calloc(1, sizeof *test);
    if (!test) return -1;
    test->rate = model == 2 ? MA2_RATE : MA3_RATE;
    int valid = mobile_track(test, (span){body, bytes});
    int loaded = test->clips[slot+1].pcm != NULL;
    dispose(test);
    return valid ? loaded : -1;
}
int wt_edge_probe(int model, int n, int end, int follow) {
    u8 msg[48]={240,0,67,121,6,127,3,0,0,0};
    u8 data[8]={17,34,51,68,85,102,119,0};
    int16_t expected[17]={0};
    player *q=calloc(1,sizeof *q);
    if (!q || n<1 || n>7 || end<1 || end>2*n+1) { free(q); return 0; }
    q->rate=model==2 ? MA2_RATE : MA3_RATE;
    msg[1]=(u8)(9+n);
    memcpy(msg+10,data,n);
    msg[10+n]=247;
    const u8 next[]={240,7,67,121,6,127,7,1,247};
    if (follow) memcpy(msg+11+n,next,sizeof next);
    int ok=mobile_setup(q,(span){msg,11u+n+(follow?sizeof next:0)});
    q->voices=1;
    q->bank[0].kind=1;
    q->bank[0].voice[28]=(u8)end;
    memset(data+n,0,sizeof data-n);
    int bytes=(end+1)/2;
    if (!ma2_decode(0,data,bytes,expected,17)) ok=0;
    if (end%8==0) expected[end]=0x43f0;
    if (ok) ok=mobile_patch_samples(q) && q->bank[0].wave &&
        !memcmp(q->bank[0].wave,expected,(end+1)*sizeof(int16_t));
    dispose(q);
    return ok;
}
int live_pan_probe(int model, int mode, int other, int pan) {
    static int16_t clip[4];
    memset(&p,0,sizeof p);
    memset(gates,0,sizeof gates);
    p.gates=gates;
    p.master=127;
    p.rate=model==2 ? MA2_RATE : MA3_RATE;
    p.stream_count=2;
    p.ch[9].pan=64;
    for (int i=0;i<2;++i) {
        p.clips[i+1].pcm=clip;
        p.clips[i+1].n=4;
        p.clips[i+1].rate=8000;
        p.clip_pan[i]=mode;
        event e={.ch=9,.gate=32,.order=i};
        mobile_stream(&p,&e,i,127);
        p.clip_pan[i]=mode==255 ? 0 : 255;
    }
    if (p.triggers!=2) return 0;
    ma2_pcm expected[2];
    memcpy(expected,p.engine.pcm,sizeof expected);
    event cc={.ch=other ? 8 : 9,.cmd=58,.value=pan};
    mobile_event(&p,&cc);
    for (int j=0;j<2;++j) {
        if (!other && mode==255) ma2_pcm_gain(&expected[j],0,pan);
        if (p.engine.pcm[j].left!=expected[j].left ||
            p.engine.pcm[j].right!=expected[j].right) return 0;
    }
    return 1;
}
int stream_gain_probe(int model, int master, int velocity, int pan_mode, int pan, int expected) {
    static int16_t clip[4];
    memset(&p,0,sizeof p);
    memset(gates,0,sizeof gates);
    p.gates=gates;
    p.master=45;
    p.rate=model==2 ? MA2_RATE : MA3_RATE;
    p.stream_count=2;
    p.ch[15].pan=64;
    for (int i=0;i<2;++i) {
        p.clips[i+1].pcm=clip;
        p.clips[i+1].n=4;
        p.clips[i+1].rate=8000;
        p.clip_pan[i]=(u8)pan_mode;
        event e={.ch=15,.gate=32,.order=i};
        mobile_stream(&p,&e,i,(u8)velocity);
        p.clip_pan[i]=pan_mode==255 ? 0 : 255;
    }
    event cc={.ch=15,.cmd=58,.value=pan};
    mobile_event(&p,&cc);
    event volume={.cmd=61,.value=master};
    mobile_event(&p,&volume);
    ma2_pcm target={0};
    ma2_pcm_gain(&target,(u8)expected,pan_mode==255 ? pan : pan_mode==128 ? 0 : pan_mode);
    if (pan_mode==128) target.right=target.left;
    if (target.left>32767) target.left=32767;
    if (target.right>32767) target.right=32767;
    for (int j=0;j<2;++j)
        if (p.stream_attenuation[j]!=expected ||
            p.engine.pcm[j].left!=target.left || p.engine.pcm[j].right!=target.right)
            return 0;
    return p.triggers==2;
}

int stream_single_gate_probe(int model,int key,int pair,int zero,int other) {
    static int16_t clip[4];
    memset(&p,0,sizeof p);
    memset(gates,0,sizeof gates);
    p.gates=gates;
    p.master=45;
    p.rate=model==2 ? MA2_RATE : MA3_RATE;
    p.stream_count=1;
    p.ch[15].bank=125;
    for (int i=0;i<32;++i) {
        p.clips[i+1].pcm=clip;
        p.clips[i+1].n=4;
        p.clips[i+1].rate=8000;
    }
    p.clip_pair[key]=pair+1;
    p.clip_pair[pair]=key+1;
    event hit={.ch=15,.cmd=NOTE,.gate=24,.value=(key<13 ? key : key+79)+((zero ? 1 : 100)<<8)};
    mobile_event(&p,&hit);
    if (p.triggers!=(unsigned)!zero || gates[0].kind!=GATE_STREAM ||
        gates[0].stream_mask!=((UINT32_C(1)<<key)|(UINT32_C(1)<<pair))) return 0;
    p.clip_pair[key]=p.clip_pair[pair]=0;
    p.clock=8;
    event next={.ch=other ? 9 : 15,.order=1,.gate=32};
    mobile_stream(&p,&next,pair,100);
    if (!p.stop[0]) return 0;
    p.clock=24;
    release_mobile_streams(&p,15,gates[0].stream_mask);
    return (!!p.stop[0])==other;
}

int stream_probe(int model, int ch, int note, int drum, int present, int partner, unsigned *stop) {
    static int16_t clips[32][4];
    int key = mobile_stream_key(drum, note);
    if (key == MOBILE_NOTE)
        return key;
    memset(&p, 0, sizeof p);
    memset(gates, 0, sizeof gates);
    p.gates = gates;
    p.clock = 17;
    p.stream_count = 2;
    p.master = 127;
    p.rate = model == 2 ? MA2_RATE : MA3_RATE;
    p.ch[ch].bank = 125;
    if (present) {
        for (unsigned j=0; j<32; ++j) {
            p.clips[j+1].pcm = clips[j];
            p.clips[j+1].n = 4;
            p.clips[j+1].rate = 8000;
        }
    }
    unsigned mask = key < 0 ? 0 : UINT32_C(1) << key;
    if (partner >= 0) {
        p.clip_pair[key] = partner+1;
        p.clip_pair[partner] = key+1;
        mask |= UINT32_C(1) << partner;
    }
    event e = {.ch=ch, .cmd=NOTE, .value=note+(100<<8), .gate=23};
    mobile_event(&p, &e);
    if (!p.triggers)
        return MOBILE_IGNORE;
    if (p.triggers != 1u+(partner >= 0) || p.owner[0] != ch || p.stream_slot[0] != key ||
        gates[0].stream_mask != mask ||
        (partner >= 0 && (p.stream_slot[1] != partner || p.owner[1] != ch ||
                          p.stop[1] != p.stop[0] || p.engine.pcm[1].data != clips[partner])) ||
        gates[0].kind != GATE_STREAM)
        return -3;
    *stop = p.stop[0];
    for (int j=0; j<32; ++j)
        if (p.engine.pcm[0].data == clips[j])
            return j;
    return -3;
}
void order_probe(unsigned *times, unsigned *order, unsigned n) {
    pending_gate items[16] = {0};
    if (n > 16) return;
    for (unsigned i=0; i<n; ++i) {
        items[i].index = i;
        items[i].time = times[i];
    }
    qsort(items, n, sizeof *items, compare_time);
    for (unsigned i=0; i<n; ++i) order[i] = items[i].index;
}
int page_probe(int ch, int msb, int lsb, int pc) {
    return mobile_page(ch, msb, lsb, pc);
}
int bank_probe(int ch, int msb, int lsb) {
    return mobile_bank(ch, msb, lsb);
}
int fm_hat_probe(int model, int first, int second) {
    memset(&p,0,sizeof p);
    memset(gates,0,sizeof gates);
    p.gates = gates;
    p.rate = model == 2 ? MA2_RATE : MA3_RATE;
    p.end = 100;
    p.master = 127;
    p.fm_count = 3;
    p.bend[9] = 65536;
    p.ch[9].bank = 125;
    p.ch[9].volume = p.ch[9].expression = 127;
    p.ch[9].pan = 64;
    for (int i=0; i<2; ++i) {
        int key = i ? second : first;
        patch *t = &p.bank[p.voices++];
        t->bank = 125;
        t->note = t->base = key;
        memcpy(t->voice,ma2_preset(0),81);
        event e = {.ch=9,.cmd=NOTE,.value=key+(100<<8),.gate=20};
        mobile_event(&p,&e);
    }
    if (p.custom != 2 || !p.fm_head[9][second]) return -1;
    return p.fm_active;
}
int onset_probe(int model, int ch, int note, int pc, int velocity, int msb, u8 *out) {
    unsigned kind = 0, base = note;
    const u8 *voice = mobile_bank(ch,msb,0) >= 128 ? ma2_percussion(note,&kind,&base) : ma2_preset(pc);
    if (!voice) return -1;
    memset(&p,0,sizeof p);
    memset(gates,0,sizeof gates);
    p.gates = gates;
    p.rate = model == 2 ? MA2_RATE : MA3_RATE;
    p.end = 100;
    p.master = 127;
    p.fm_count = p.wt_count = 3;
    p.bend[ch] = 65536;
    p.ch[ch].bank = msb;
    p.ch[ch].pc = pc;
    p.ch[ch].volume = p.ch[ch].expression = 127;
    p.ch[ch].pan = 64;
    event e = {.ch=ch,.cmd=NOTE,.value=note+(velocity<<8),.gate=20};
    mobile_event(&p,&e);
    if (!p.notes) return -1;
    memcpy(out,voice,kind ? 40 : 81);
    out[81] = base;
    out[82] = p.vel[gates[0].slot];
    out[83] = gates[0].slot;
    out[84] = kind ? p.wt_head[ch][note] : p.fm_head[ch][note];
    out[85] = kind ? p.wt_active : p.fm_active;
    if (kind) {
        u32 end = p.lengths[voice[32]-128]-1;
        memcpy(out+86,&end,4);
        memcpy(out+90,p.engine.wt,172);
    } else {
        memcpy(out+90,p.engine.fm,428);
    }
    return (int)kind;
}
int slot_probe(int wt, int count, int active, const u8 *slots) {
    p.fm_count = 16;
    int lo = wt ? p.fm_count : 0;
    if (wt) {
        p.wt_count = count;
        p.wt_active = active;
    } else {
        p.fm_count = count;
        p.fm_active = active;
    }
    for (int i = 0; i < count; ++i) {
        memcpy(&p.stamp[lo+i], slots+16*i, 4);
        p.slots[lo+i].off = slots[16*i+4];
    }
    int steal;
    int best = select_mobile_slot(&p, wt, &steal);
    return (best-lo) + 32*wt + 128*steal;
}
void control(int model, int ch, int cc, int value, const u8 *params, u8 *out) {
    p.rate = model == 2 ? MA2_RATE : MA3_RATE;
    p.fm_count = p.wt_count = 3;
    p.master = params[0];
    p.ch[ch].volume = params[1];
    p.ch[ch].expression = params[2];
    p.sensitivity[ch] = 2;
    p.rpn_hi[ch] = params[6];
    p.rpn_lo[ch] = params[7];
    for (int j=0;j<6;j++) {
        p.slots[j].ch = (ch + (j%3==1)) & 15;
        p.vel[j] = params[3+j%3];
    }
    memset(p.engine.fm,0,3*sizeof(ma2_fm));
    memset(p.engine.wt,0,3*sizeof(ma2_wt));
    event e = {.ch=ch,.cmd=cc,.value=value};
    mobile_event(&p,&e);
    memcpy(out,p.engine.fm,3*sizeof(ma2_fm));
    memcpy(out+3*sizeof(ma2_fm),p.engine.wt,3*sizeof(ma2_wt));
    const u8 fields[] = {p.ch[ch].mod,p.ch[ch].volume,p.ch[ch].pan,
                         p.ch[ch].expression,p.hold[ch],p.sensitivity[ch],
                         p.pending_msb[ch],p.pending_lsb[ch],p.ch[ch].pc};
    memcpy(out+1800,fields,sizeof fields);
}
int release_probe(int ch,int note,int wave,int skip,u8 *out) {
    p.gates = gates;
    p.fm_count = p.wt_count = 3;
    p.fm_active = p.wt_active = 3;
    p.serial = 0;
    memset(p.engine.fm,0,3*sizeof(ma2_fm));
    memset(p.engine.wt,0,3*sizeof(ma2_wt));
    u32 *head = wave ? &p.wt_head[ch][note] : &p.fm_head[ch][note];
    *head = 0;
    for (int i=2; i>=0; --i) {
        gates[i].slot = i+3*wave;
        p.slots[gates[i].slot].off = 1;
        if (i>=skip) {
            gates[i].previous = *head;
            *head = i+1;
        }
    }
    if (wave) wt_release_note(&p,ch,note);
    else fm_release_note(&p,ch,note);
    memcpy(out,p.engine.fm,3*sizeof(ma2_fm));
    memcpy(out+3*sizeof(ma2_fm),p.engine.wt,3*sizeof(ma2_wt));
    return *head;
}
"""

FM, WT, LIST = 0x180000, 0x182000, 0x183000


def call(rva, *args):
    cpu = f.cpu
    cpu.mem_write(f.SP, pack("<I", f.STOP)+pack("<%dI" % len(args), *args))
    cpu.reg_write(f.UC_X86_REG_ESP, f.SP)
    cpu.reg_write(f.UC_X86_REG_ECX, f.S)
    cpu.reg_write(f.UC_X86_REG_EDX, 0)
    cpu.emu_start(0x10000000+rva, f.STOP, count=20000)
    assert cpu.reg_read(f.UC_X86_REG_EIP) == f.STOP
    return cpu.reg_read(f.UC_X86_REG_EAX)


def clear():
    f.cpu.mem_write(FM, bytes(1284))
    f.cpu.mem_write(WT, bytes(516))


def compare(out, tag):
    got = f.cpu.mem_read(FM,1284)+f.cpu.mem_read(WT,516)
    if got != out.raw[:1800]:
        i = next(i for i,b in enumerate(got) if b != out.raw[i])
        raise AssertionError((tag,i,got[i:i+8].hex(),out.raw[i:i+8].hex()))


def hps_tones(model, lib, kind):
    """Compare bank, program and the 81 decoded fields of the original FM packet."""
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    entry, arena, slots, ram = (
        (0x152d0, 0x101253f0, 0x10125bd0, 0x100b0eb8) if model == 2 else
        (0x0cd80, 0x10117360, 0x10117b40, 0x100a5ee8))
    if kind == 3:
        entry = 0x15530 if model == 2 else 0x0cfe0
    rng = Random(213 + kind)
    count = 0
    for pos in range(12 if kind == 2 else 25):
        for value in range((8 if kind == 2 else 16) if pos == 0 else 256):
            data = bytearray(rng.randbytes(15 if kind == 2 else 25))
            data[0] &= 7 if kind == 2 else 15
            data[pos] = value
            if pos >= 15 and (data[3] & 7) < 2:
                data[3] |= 2
            size = 30 if kind == 3 and (data[3] & 7) >= 2 else 16
            slot = count % 16
            cpu.mem_write(f.W, bytes(data))
            cpu.mem_write(arena, pack("<II", 32, 0x4000 + (count & 1)))
            cpu.mem_write(ram+0x4000, bytes([0xa5])*32)
            assert call(entry, slot, f.W) & 255 == 0
            addr = 0x4000 + 2*(count & 1)
            assert cpu.mem_read(arena, 8) == pack("<II", 32-size-(count & 1), addr+size)
            packed = bytes(cpu.mem_read(ram+addr, size))
            actual, expected = C.create_string_buffer(83), C.create_string_buffer(81)
            assert lib.hps_tone_probe(kind, bytes(data), packed, actual, expected) == 0
            assert actual.raw == bytes(cpu.mem_read(slots+2*slot, 2))+expected.raw, (
                model, pos, value, data.hex(), actual.raw.hex(), expected.raw.hex())
            count += 1
    print(model, kind, count, "HPS FM patches OK", flush=True)


def hps_cues(model, lib):
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    reader = 0x135d0 if model == 2 else 0x0b090
    count = 0
    for tag in (b"st", b"sp", b"xx", *(bytes([80, c]) for c in b"ABCDEIJKRS")):
        for a in (0, 1, 0x80000000, 0xffffffff):
            record = tag+b"!"+pack(">I", a)
            if tag.startswith(b"P"):
                record += pack(">I", a ^ 0x12345678)
            record += b","
            payload = b"st:"+pack(">I", 17)+b"," + record + b"sp:"+pack(">I", 42)+b";"
            for size in range(len(payload)+1):
                # The original does not subtract the paired record length.
                # Do not compare reads into memory outside a truncated chunk.
                if tag.startswith(b"P") and 20 < size < 28:
                    continue
                cpu.mem_write(f.W, payload[:size]+bytes(64))
                cpu.mem_write(f.W+128, bytes(8)+pack("<II", f.W if size else 0, size)+bytes(160))
                call(reader, f.W+128)
                out = (C.c_uint*32)()
                lib.hps_cue_probe(payload, size, out)
                assert cpu.mem_read(f.W+176,128) == bytes(out), (model, tag, a, size)
                count += 1
    print(model, count, "HPS cue tables OK", flush=True)


def atr_timing(model, lib):
    """Compare ATR timing in score ticks, before conversion to milliseconds."""
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    timing, reader = (0x13c10, 0x13df0) if model == 2 else (0x0b6d0, 0x0b8b0)
    reads = 0
    for first in range(256):
        for second in (0, 1, 127, 128, 255):
            data = bytes([first, second, 0, 0])
            cpu.mem_write(f.W, data)
            for size in (0, 1, 2, 3, 4):
                expected = call(reader, f.W, size)
                assert (lib.atr_var_probe(data, size) & 0xffffffff) == expected
                reads += 1

    def compare(data, start, stop):
        cpu.mem_write(f.W, data)
        cpu.mem_write(f.W+256, pack("<4I", start, stop, 0xffffffff, 0xffffffff))
        status = call(timing, f.W, len(data), f.W+256, 2) & 255
        out = (C.c_uint*2)()
        actual = lib.atr_timing_probe(data, len(data), start, stop, out)
        assert actual == status, (model, data, start, stop, status, actual)
        if status == 0:
            assert cpu.mem_read(f.W+264,8) == pack("<II", *out), (model, data, start, stop)

    count = 0
    for body in (bytes.fromhex("00 ff 00 0a ff 00 0c 01 0a 14 02 0c 14 ff 00"),
                 bytes.fromhex("80 03 01 81 02 03 00 31 40 07 ff f0 02 43 f7 05 ff 00"),
                 bytes.fromhex("0a 00 24 7f 02 01 81 ff ff 00")):
        for tail in (b"", bytes(4), bytes(5)):
            data = body+tail
            for start in range(len(data)):
                for stop in range(start+1, len(data)+1):
                    compare(data, start, stop)
                    count += 1
    for data in (b"\x80", b"\x00\x01", bytes.fromhex("01 ff f0 01 01"),
                 bytes.fromhex("01 ff f0 02 f7"), bytes.fromhex("01 01 80")):
        compare(data, 0, len(data))
        count += 1
    hps_count = 0
    for body in ("00 01 30 05 42 06 04 ff 00", "80 03 01 81 02 03 00 31 40 07 ff f0 02 43 f7 05 ff 00",
                 "01 00 24 03 ff 00 05 01 81 ff", "01 ff f0 01 01", "01 01 80", "01 00 00 00"):
        for tail in (b"", bytes(4), bytes(5)):
            data = bytes.fromhex(body) + tail
            cpu.mem_write(f.W, data)
            for start in range(len(data)):
                for stop in (*range(start+1, len(data)+1), 0xffffffff):
                    cpu.mem_write(f.W+256, pack("<4I", start, stop, 0xffffffff, 0xffffffff))
                    status = call(timing, f.W, len(data), f.W+256, 1) & 255
                    out = (C.c_uint*2)()
                    actual = lib.hps_timing_probe(data, len(data), start, stop, out)
                    expected = bytes(cpu.mem_read(f.W+264, 8))
                    assert actual == status and (status or expected == bytes(out)), (
                        model, data, start, stop, status, actual, expected, list(out))
                    hps_count += 1
    print(model, hps_count, "HPS timing checks OK", flush=True)
    print(model, reads, "ATR variable reads and", count, "timing checks OK", flush=True)


def atr_cues(model, lib):
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    reader, bounds = (0x13b10, 0x13810) if model == 2 else (0x0b5d0, 0x0b2d0)
    values = (0, 1, 7, 8, 19, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff)
    count = 0
    for a in values:
        for b in values:
            for tag in (b"st:", b"sp!", b"xx:"):
                payload = tag+pack(">I", a)+b","+b"sp:"+pack(">I", b)+b";st:"+pack(">I", b)+b","
                for size in (0, 7, 8, 15, 16, 23, 24):
                    cpu.mem_write(f.W, payload)
                    cpu.mem_write(f.W+64, bytes(8)+pack("<II", f.W if size else 0, size)+bytes(32))
                    call(reader, f.W+64)
                    out = (C.c_uint*2)()
                    lib.atr_cue_probe(payload, size, out)
                    assert cpu.mem_read(f.W+96,16) == pack("<II", *out)+bytes([255])*8
                    count += 1
            for length in values:
                raw = pack("<II", a, b)
                cpu.mem_write(f.W, raw)
                status = call(bounds, f.W, length) & 255
                assert lib.atr_bounds_probe(a, b, length) == status, (model, a, b, length)
                assert cpu.mem_read(f.W,8) == raw
    print(model, count, "ATR cue reads and", len(values)**3, "range checks OK", flush=True)


def audio_parts(model, lib):
    """Check ATR directory status, offsets, time unit and all 62 sample slots."""
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    entry, table = (0x13840, 0x10125c50) if model == 2 else (0x0b300, 0x10117bc0)

    def compare(data):
        cpu.mem_write(f.W, data)
        cpu.mem_write(f.W+512, pack("<II", f.W, len(data))+bytes(40))
        cpu.mem_write(table, bytes(62*16))
        status = call(entry, f.W+512, 1) & 255
        result = (C.c_uint*(5+62*3))()
        assert lib.audio_parts_probe(data, len(data), result) == status, (model, data, status)
        if status:
            return
        actual = list(unpack("<4I", cpu.mem_read(f.W+520, 16)))
        for i in (0, 2):
            if actual[i]:
                actual[i] -= f.W
        actual.append(cpu.mem_read(f.W+540, 1)[0])
        words = unpack("<248I", cpu.mem_read(table, 62*16))
        for i in range(0, 248, 4):
            rate, ptr, size = words[i:i+3]
            actual.extend((rate, ptr-f.W if ptr else 0, size))
        assert actual == list(result), (model, data)

    def chunk(tag, size):
        return tag+pack(">I", size)+bytes(size)

    head = bytes([0, 0, 17, 0, 2, 2])
    score = chunk(b"Atsq", 7)
    wave = chunk(b"Awa"+bytes([1]), 5)
    count = 0
    for value in range(256):
        for header in (bytes([0,0,value,0,2,2]), bytes([0,0,17,value,2,2]),
                       bytes([0,0,17,0,value,value]), bytes([0,0,17,0,2,value])):
            compare(header+score+wave)
            count += 1
        item = chunk(b"Awa"+bytes([value]), 9)
        for payload in (score+item, score+item+wave, score+wave+item):
            compare(head+payload)
            count += 1
    for tag in (b"AspI", b"Atsq", b"Atsu", b"Mtsq", b"MwaX", b"Xext", b"CNTI"):
        item = chunk(tag, 4)
        for payload in (item, item+wave, score+wave+item, score+wave+item[:-1],
                        score+wave+item[:8], item+score+wave+chunk(tag, 3)):
            compare(head+payload)
            count += 1
    print(model, count, "ATR directories OK", flush=True)


def track_parts(model, lib):
    """Compare HPS and Mobile track directory offsets, lengths and time base."""
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    entry, unit = (0x13320, 0x13550) if model == 2 else (0x0ade0, 0x0b010)
    for value in range(256):
        assert call(unit, value) == lib.time_unit_probe(value), (model, value)

    def chunk(tag, size):
        return tag+pack(">I", size)+bytes(size)

    def compare(data, mode=4):
        cpu.mem_write(f.W, data)
        cpu.mem_write(f.W+512, pack("<II", f.W, len(data))+bytes(40))
        status = call(entry, f.W+512, mode) & 255
        result = (C.c_uint*9)()
        assert lib.track_parts_probe(data, len(data), mode == 4, result) == status, (model, data, status)
        if not status:
            actual = list(unpack("<9I", cpu.mem_read(f.W+520, 32)+cpu.mem_read(f.W+556, 4)))
            for i in range(0, 8, 2):
                if actual[i]:
                    actual[i] -= f.W
            assert actual == list(result), (model, data, actual, list(result))

    score = chunk(b"Mtsq", 5)
    count = 0
    for fmt in (0, 1, 2, 3):
        for tick in range(256):
            compare(bytes([fmt, 0, tick, tick])+bytes(16)+score)
            count += 1
    for fmt in (1, 2):
        for tick in (2, 3, 16, 17, 18, 19):
            head = bytes([fmt, 0, tick, tick])+bytes(16)
            compare(bytes([fmt, 1, tick, tick])+bytes(16)+score)
            compare(bytes([fmt, 0, tick, tick ^ 1])+bytes(16)+score)
            count += 2
            for tag in (b"MspI", b"Mtsu", b"Mtsq", b"Mtsp", b"Xext", b"MwaX", b"CNTI", b"ATRX"):
                item = chunk(tag, 3)
                for payload in (item, item+score, score+item, item+score+chunk(tag, 9),
                                score+item[:-1], score+item[:8], score+item[:7]):
                    compare(head+payload)
                    count += 1
    for mode in (1, 2):
        for tick in range(256):
            compare(bytes([0, 0, tick, tick, 0, 0])+score, mode)
            count += 1
        head = bytes([0, 0, 2, 2, 0, 0])
        for tag in (b"MspI", b"Mtsu", b"Mtsq", b"Mtsp", b"Xext", b"MwaX", b"MMMD"):
            item = chunk(tag, 3)
            for payload in (item, item+score, score+item, item+score+chunk(tag, 9),
                            score+item[:-1], score+item[:8], score+item[:7]):
                compare(head+payload, mode)
                count += 1
        for fmt, subtype, gate in ((1,0,2), (2,0,2), (0,1,2), (0,0,3)):
            compare(bytes([fmt, subtype, 2, gate, 0, 0])+score, mode)
            count += 1
    print(model, "256 time codes and", count, "HPS/Mobile track directories OK", flush=True)


def sample_headers(model, lib):
    """Compare the Mtsp context of the original chunk reader."""
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    entry = 0x12d10 if model == 2 else 0x0a7a0
    lib.sample_header_probe.restype = C.c_uint
    tags = [b"MMMD", b"CNTI", b"OPDA", b"MSTR", b"MspI", b"Mtsu", b"Mtsq",
            b"Mtsp", b"AspI", b"Atsu", b"Atsq", b"Xext", b"MwbX", b"mwaX"]
    tags.extend(prefix+bytes([slot]) for prefix in (b"MTR", b"ATR", b"GTR", b"Dch", b"Awa", b"Mwa")
                for slot in (0, 1, 32, 255))
    count = 0
    for tag in tags:
        for available in (0, 7, 8, 9, 10, 24):
            for declared in (0, 1, 2, 16, 17):
                data = tag+pack(">I", declared)+bytes(16)
                cpu.mem_write(f.W, data)
                cpu.mem_write(f.W+32, bytes(2))
                length = call(entry, 4, f.W, available, f.W+32)
                kind = C.c_uint()
                result = lib.sample_header_probe(data, available, C.byref(kind))
                assert length == result, (model, tag, available, declared, length, result)
                if result != 0xffffffff:
                    assert cpu.mem_read(f.W+32, 2) == pack("<H", kind.value)
                count += 1
    print(model, count, "Mtsp chunk headers OK", flush=True)


def stream_loader(model, lib):
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    entry, src, slots = ((0x15860, 0x10126860, 0x10125bf0) if model == 2 else
                         (0x0d310, 0x101187d0, 0x10117b60))
    reader = 0x05b90 if model == 2 else 0x0a9a0
    lib.read_word_probe.restype = C.c_uint
    for pos in range(4):
        for value in range(256):
            data = bytearray(b"abc"[:pos]+b"\x80\xff\x00\x01")
            data[pos*2] = value
            cpu.mem_write(f.W, bytes(data))
            cpu.mem_write(f.W+16, pack("<I", f.W+pos))
            end = C.c_uint()
            result = lib.read_word_probe(bytes(data), pos, C.byref(end))
            assert call(reader, f.W+16) == result
            assert cpu.mem_read(f.W+16, 4) == pack("<I", f.W+end.value)
    print(model, "1024 big-endian words and cursor advances OK", flush=True)
    seq = bytes.fromhex("00 90 3c 40 05 28 ff 2f 00")
    track = bytes([2,0,2,2])+bytes(16)+b"Mtsq"+pack(">I", len(seq))+seq

    def compare(fmt, rate, size, slot, extra=None):
        sample = pack(">BH", fmt, rate)+bytes([119])*size
        clip = b"Mwa"+bytes([slot+1])+pack(">I", len(sample))+sample
        if extra is not None:
            payload = pack(">BH", fmt, rate)+bytes([165])*extra
            clip += b"Mwa"+bytes([slot+1])+pack(">I", len(payload))+payload
        body = track+b"Mtsp"+pack(">I", len(clip))+clip
        loaded = lib.clip_probe(model, body, len(body), slot)
        assert loaded in (0, 1)
        cpu.mem_write(slots, bytes([255])*96)
        cpu.mem_write(f.W, clip)
        cpu.mem_write(src, pack("<II", f.W, len(clip)))
        call(entry)
        expected = bytearray([255])*96
        if loaded:
            expected[slot*3] = 0
        assert cpu.mem_read(slots, 96) == expected, (model, fmt, rate, size, slot)

    count = 0
    for fmt in range(256):
        compare(fmt, 8000, 320, 0)
        count += 1
    for fmt in (32, 1, 17, 160, 129, 145):
        adpcm = (fmt & 127) == 32
        high = 24000 if adpcm else 12000
        for rate in (3999, 4000, 8051, high, high+1):
            for delta in (-1, 0, 1):
                size = rate // (100 if adpcm else 50) + delta
                for slot in (0, 13, 31):
                    compare(fmt, rate, size, slot)
                    count += 1
    for first in (80, 320):
        for second in (80, 320):
            for slot in (0, 13, 31):
                compare(32, 8000, first, slot, second)
                count += 1
    print(model, count, "Mwa loader boundary cases OK", flush=True)


def stream_retrigger_reference(model):
    """Check original queue mutation independently of C stream playback."""
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    find, dispatch, base = ((0x18dd0, 0x18b50, 0x10125a70) if model == 2 else
                            (0x10880, 0x10600, 0x101179e0))
    head = base-24

    def seed(items):
        cpu.mem_write(head, pack("<I", f.W+512 if items else 0))
        for i, (time, slot, channel) in enumerate(items):
            ptr = f.W+512+20*i
            link = ptr+20 if i+1 < len(items) else 0
            cpu.mem_write(ptr, pack("<5I", time, slot, channel, 20, link))

    def check(expected):
        ptr, = unpack("<I", cpu.mem_read(head, 4))
        for address, time, slot, channel in expected:
            assert ptr == address
            t, k, ch, cmd, ptr = unpack("<5I", cpu.mem_read(ptr, 20))
            assert (t, k, ch, cmd) == (time, slot, channel, 20)
        assert ptr == 0

    items = [(0, 31, 15), (18, 30, 15), (19, 31, 14), (40, 31, 15),
             (40, 31, 15), (0x80000000, 31, 15), (0xffffffff, 31, 15)]
    count = 0
    for n in range(len(items)+1):
        for ch, slot in ((15,31), (14,31), (15,30), (0,0)):
            for deadline in (0, 17, 18, 19, 39, 40, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff):
                seed(items[:n])
                expected = [(f.W+512+20*i, *item) for i, item in enumerate(items[:n])]
                hit = next((row for row in expected if row[2:] == (slot, ch) and row[1] > deadline), None)
                if hit:
                    expected.remove(hit)
                assert call(find, ch+256, slot+512, deadline) == (hit[0] if hit else 0)
                check(expected)
                count += 1

    for paired in (False, True):
        for flags in range(4 if paired else 2):
            for old in (39, 40, 41):
                slots = (0, 31) if paired else (0,)
                seed([(old, k, 15) for k in slots])
                cpu.mem_write(base+0x180, bytes([0,255,255])*32)
                cpu.mem_write(base+0x180, bytes([flags & 1, 31 if paired else 255]))
                cpu.mem_write(base+0x180+93, bytes([flags >> 1]))
                cpu.mem_write(head+4, pack("<I", f.W+128))
                cpu.mem_write(base-32, pack("<II", 0, f.W+224))
                cpu.mem_write(f.W, pack("<I", 17)+bytes(252))
                cpu.mem_write(f.W+144, pack("<I", f.W+160))
                call(dispatch, 15, 0, 98, 23, f.W, 7)
                expected = [(f.W+512+20*i, 17 if old > 40 and flags & (1 << i) else old, k, 15)
                            for i, k in enumerate(slots)]
                expected.extend((f.W+128+32*i, 40, k, 15) for i, k in enumerate(slots))
                check(sorted(expected, key=lambda row: row[1]))
    print(model, count, "original queue searches and 18 retrigger cases OK", flush=True)


def wt_edges(model,lib):
    for n in range(1,8):
        for end in range(1,2*n+2):
            for follow in (0,1):
                assert lib.wt_edge_probe(model,n,end,follow), (model,n,end,follow)


def live_pan(model, lib):
    for mode in (0,64,127,128,255):
        for other in (0,1):
            for pan in (0,1,63,64,65,126,127):
                assert lib.live_pan_probe(model,mode,other,pan), (model,mode,other,pan)


def stream_updates(model,lib):
    f.load(IMAGES["MA%d"%model][0])
    cpu=f.cpu
    cpu.mem_write(f.S+0x11,bytes([1]))
    for master in range(128):
        cpu.mem_write(f.S+5,bytes([master|128]))
        for velocity in range(1,128):
            expected=call(0x235d0 if model==2 else 0x1b820,127,127,velocity)&255
            mode=(0,64,127,128,255)[(velocity+master)%5]
            pan=(velocity*37+master)&127
            assert lib.stream_gain_probe(model,master,velocity,mode,pan,expected), (model,master,velocity,mode,pan,expected)
    for key in range(32):
        for pair in range(32):
            if key==pair:continue
            for zero in (0,1):
                for other in (0,1):
                    assert lib.stream_single_gate_probe(model,key,pair,zero,other),(model,key,pair,zero,other)
    print(model,"16256 live stream gain and 3968 single-slot gate checks OK",flush=True)


def stream_dispatch(model, lib):
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    entry, stream_entry, base = ((0x18a20, 0x18b50, 0x10125a70) if model == 2 else
                                 (0x104d0, 0x10600, 0x101179e0))
    for drum in (0, 1):
        for present in (0, 1):
            for note in range(128):
                ch = note & 15
                stop = C.c_uint()
                slot = lib.stream_probe(model, ch, note, drum, present, -1, C.byref(stop))
                assert -2 <= slot < 32
                cmd = 0 if slot == -1 else 30 if slot == -2 else 19
                index = note if slot == -1 else slot
                dispatches = [(entry, note)]
                if drum and (note < 13 or 92 <= note <= 110):
                    dispatches.append((stream_entry, note if note < 13 else note-79))
                for addr, key in dispatches:
                    cpu.mem_write(base+22*ch, bytes([1+drum])+bytes(14)+b"\x01")
                    cpu.mem_write(base+0x180, (b"\0\xff\xff" if present else b"\xff"*3)*32)
                    cpu.mem_write(base-24, pack("<II", 0, f.W+128))
                    cpu.mem_write(f.W, pack("<I", 17)+bytes(160))
                    call(addr, ch, key, 98, 23, f.W, 7)
                    expected = (17,30,0,0,0,7) if cmd == 30 else (17,cmd,ch,index,98,7)
                    assert unpack("<6I", cpu.mem_read(f.W,24)) == expected, (model,note,addr)
                    if cmd == 30:
                        assert cpu.mem_read(base-24,8) == pack("<II",0,f.W+128)
                    else:
                        assert cpu.mem_read(base-24,8) == pack("<II",f.W+128,0)
                        node = (stop.value,index,ch,20,0) if cmd == 19 else (40,index,ch,3,0)
                        assert unpack("<5I", cpu.mem_read(f.W+128,20)) == node
    for key in range(32):
        ch, partner = key % 16, 31-key
        note = key if key < 13 else key+79
        stop = C.c_uint()
        assert lib.stream_probe(model, ch, note, 1, 1, partner, C.byref(stop)) == key
        cpu.mem_write(base+22*ch, bytes([2])+bytes(14)+b"\x01")
        cpu.mem_write(base+0x180, b"\0\xff\xff"*32)
        cpu.mem_write(base+0x181+3*key, bytes([partner]))
        cpu.mem_write(base-32, pack("<4I", 0, f.W+224, 0, f.W+128))
        cpu.mem_write(f.W, pack("<I", 17)+bytes(252))
        cpu.mem_write(f.W+144, pack("<I", f.W+160))
        call(stream_entry, ch, key, 98, 23, f.W, 7)
        assert cpu.mem_read(base-32,16) == pack("<4I", f.W+224, 0, f.W+128, 0)
        for off, cmd, slot, gate, link in ((0,19,key,128,f.W+160),(224,21,partner,160,0)):
            assert unpack("<6I", cpu.mem_read(f.W+off,24)) == (17,cmd,ch,slot,98,7)
            assert unpack("<5I", cpu.mem_read(f.W+gate,20)) == (stop.value,slot,ch,20,link)
    insert = 0x16f70 if model == 2 else 0xea20
    times = (17, 0xffffffff, 0, 17, 1, 0x80000000, 0, 0x7fffffff, 17, 0xffffffff)
    cpu.mem_write(base-24, bytes(4))
    for i, deadline in enumerate(times):
        node = f.W+20*i
        cpu.mem_write(node, pack("<5I", deadline, i, 0, 20, 0))
        call(insert, node)
        order = (C.c_uint*16)()
        lib.order_probe((C.c_uint*len(times))(*times), order, i+1)
        ptr, = unpack("<I", cpu.mem_read(base-24,4))
        for index in order[:i+1]:
            assert ptr == f.W+20*index
            ptr, = unpack("<I", cpu.mem_read(ptr+16,4))
        assert ptr == 0
    print(model, "512 routes, 64 single, 32 paired commands and 10 gate insertions OK", flush=True)


def page_changes(model, lib):
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    rva, base = ((0x17f30, 0x10125a70) if model == 2 else
                 (0x0f9e0, 0x101179e0))
    count = 0
    for ch in range(16):
        addr = base + 22*ch
        for msb in (0, 123, 124, 125, 126, 127):
            for lsb in (0, 1, 9, 10, 127):
                for pc in (0, 1, 9, 10, 127):
                    page = lib.page_probe(ch, msb, lsb, pc)
                    state = bytearray([0xa5]*22)
                    state[4:7] = bytes([msb,lsb,pc])
                    for dest in (0, f.W):
                        cpu.mem_write(addr, bytes(state))
                        cpu.mem_write(f.W, b"x"*28)
                        call(rva, ch, dest, 0x12345678)
                        expected = state.copy()
                        expected[0] = 1 + (page >= 128)
                        expected[3] = page
                        assert cpu.mem_read(addr, 22) == expected, (model,ch,msb,lsb,pc)
                        command = pack("<5I",6,ch,page,pc,0x12345678) if dest else b"x"*20
                        assert cpu.mem_read(f.W, 28) == b"xxxx"+command+b"xxxx"
                        count += 1
    print(model, count, "MMF page and program commands OK", flush=True)


def patch_lookups(model, lib):
    # The temporary patch table must not leak into the release tests.
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    delta = 0 if model == 2 else 0x7db0
    for bank in range(256):
        ch = bank & 15
        for pc, note in ((0,127), (127,0), (47,48), (81,81)):
            cpu.mem_write(f.S+0x418+ch*28,bytes([pc,0,0,bank]))
            key = note if bank >= 128 else pc
            a, b = bank*128+key, (bank & 128)*128+key
            for selected, fallback in ((1,0), (255,0), (1,255), (255,255)):
                cpu.mem_write(f.S+0x64d+12*b,bytes([fallback]))
                cpu.mem_write(f.S+0x64d+12*a,bytes([selected]))
                got = call(0x21c10-delta,ch,note)
                index = lib.resolve_probe(bank,pc,note,a,b,selected,fallback)
                assert got == (0 if index < 0 else f.S+0x64c+12*index), (bank,pc,note)
    print(model, "4096 selected, fallback and empty patch lookups OK", flush=True)


def check(model, lib):
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    delta = 0 if model == 2 else 0x7db0
    cpu.mem_write(f.S+6,bytes([16,3,3]))
    cpu.mem_write(f.S+0x11,bytes([1]))
    cpu.mem_write(f.S+0x67f54,pack("<II",FM,WT))
    out = C.create_string_buffer(1809)
    for msb in range(128):
        for lsb in range(128):
            ch = (lsb + msb) & 15
            cpu.mem_write(f.S+28*ch+0x419,bytes([lsb,msb]))
            assert call(0x22e10-delta,ch) & 255 == lib.bank_probe(ch,msb,lsb)
    for ch in range(16):
        reg = f.S+28*ch
        for msb,lsb in ((0,0),(0,1),(124,0),(124,127),(125,0),(125,127),(126,1)):
            cpu.mem_write(reg+0x41b,b"X")
            call(0x22e80-delta,ch,msb)
            call(0x22eb0-delta,ch,lsb)
            assert cpu.mem_read(reg+0x41b,1) == b"X"
            call(0x231e0-delta,ch,37)
            assert cpu.mem_read(reg+0x41b,1)[0] == lib.bank_probe(ch,msb,lsb)
    rng = Random(187)
    for i in range(512):
        ch = i % 16
        val = i & 127
        reg = f.S+28*ch
        params = bytes([rng.randrange(128) for _ in range(6)]+[(i>>7)&1,(i>>8)&1])
        cpu.mem_write(f.S+4, params[:1])
        for j in range(3):
            for off in (0x19,0x219):
                cpu.mem_write(f.S+off+16*j,bytes([(ch+(j==1))&15,params[3+j]]))
        for field,(rva,cc,off) in enumerate(((0x22bf0,51,0x426),(0x22d00,55,0x41e),
                                            (0x22ee0,58,0x420),(0x23000,59,0x41f),
                                            (0x23110,60,0x42a),(0x22cc0,72,0x424),
                                            (0x22e80,49,0x41a),(0x22eb0,62,0x419),
                                            (0x231e0,48,0x418))):
            clear()
            cpu.mem_write(reg+0x41e,params[1:3])
            cpu.mem_write(reg+0x424,bytes([2,0,0,0])+params[6:])
            lib.control(model,ch,cc,val,params,out)
            call(rva-delta,ch,val)
            assert cpu.mem_read(reg+off,1) == out.raw[1800+field:1801+field], (model,i,cc)
            compare(out,(model,i,cc))
            if cc in (55,59):
                for wave,entry in enumerate((0x234e0,0x23550)):
                    args = (val,params[2]) if cc == 55 else (params[1],val)
                    expected = call(entry-delta,*args,params[3]) & 255
                    assert out.raw[1325 if wave else 418] == expected
    print(model, "4608 channel controls and 2048 gain calculations OK",flush=True)
    releases(model,delta,lib,out)
    rng = Random(190)
    for wt, limit in enumerate((32, 8)):
        for count in range(1, limit+1):
            for i in range(64):
                active = (0, count-1, count, count+1)[i % 4]
                slots = bytearray(16*count)
                for j in range(count):
                    stamp = (0, 0xffffffff, rng.randrange(4), rng.getrandbits(32))[i//4 % 4]
                    busy = (0, 1, j % 2, rng.randrange(2))[i//16]
                    slots[16*j:16*j+5] = pack("<IB",stamp,busy)
                cpu.mem_write(f.S+7+wt,bytes([count]))
                cpu.mem_write(f.S+10+wt,bytes([active]))
                cpu.mem_write(f.S+0x14+512*wt,bytes(slots))
                expected = call(0x21ae0-delta,wt) & 255
                assert lib.slot_probe(wt,count,active,bytes(slots)) == expected, (model,wt,count,i)
    print(model,"2560 slot selections OK",flush=True)


def releases(model,delta,lib,out):
    cpu = f.cpu
    cpu.mem_write(0x1003dad4 if model == 2 else 0x10035cc4, bytes([0xc3]))
    for wave in (0,1):
        for note in range(128):
            ch = note % 16
            reg = f.S+28*ch
            for skip in range(4):
                for entry in (0x21990,0x21cc0,0x21e10):
                    clear()
                    cpu.mem_write(f.S,bytes(4))
                    cpu.mem_write(f.S+10,bytes([3,3]))
                    cpu.mem_write(reg+0x414,pack("<I",LIST)+bytes(5)+bytes([3]))
                    for j in range(3):
                        pitch = note if j>=skip else note ^ 1
                        slot = j+32*wave
                        cpu.mem_write(LIST+16*j,pack("<II3B",LIST+16*(j+1) if j<2 else 0,0,pitch,slot,1))
                        cpu.mem_write(f.S+0x18+slot*16,bytes([1,ch,100,pitch]))
                    found = call(0x218f0-delta,ch,note)
                    assert found == (LIST+16*skip if skip<3 else 0)
                    call(entry-delta,ch,note,0)
                    head = lib.release_probe(ch,note,wave,skip,out)
                    compare(out,(model,wave,entry,note,skip))
                    ptr, = unpack("<I",cpu.mem_read(reg+0x414,4))
                    remain = []
                    while ptr:
                        assert len(remain)<3
                        remain.append(ptr)
                        ptr, = unpack("<I",cpu.mem_read(ptr,4))
                    assert remain == [LIST+16*j for j in range(3) if j!=skip]
                    remaining_head = next(((p-LIST)//16+1 for p in remain if cpu.mem_read(p+8,1)[0] == note),0)
                    assert head == remaining_head
    print(model,"3072 logical note releases OK",flush=True)


def frequencies(model, lib):
    from math import ldexp
    from unicorn.x86_const import UC_X86_REG_FP0, UC_X86_REG_FPCW, UC_X86_REG_FPSW
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    cpu.reg_write(UC_X86_REG_FPCW, 0x27f)
    lib.frequency_probe.restype = C.c_double
    entry = 0x23660 if model == 2 else 0x1b8b0
    cases = [(69,100), (66,50), (45,50), (61,50), (69,50),
             (69,20), (69,5), (69,10), (60,100), (69,0), (69,51)]
    for root, cents in cases:
        for key in range(128):
            cpu.reg_write(UC_X86_REG_FPSW, 0)
            call(entry, root, cents, key)
            assert cpu.reg_read(f.UC_X86_REG_ESP) == f.SP + 16
            top = (cpu.reg_read(UC_X86_REG_FPSW) >> 11) & 7
            mantissa, exponent = cpu.reg_read(UC_X86_REG_FP0 + top)
            hz = ldexp(mantissa, exponent - 16383 - 63)
            expected = lib.frequency_probe(root, cents, key)
            assert hz == expected, (model, root, cents, key, hz, expected)
    print(model, len(cases)*128, "x87 frequencies match", flush=True)


def onsets(model, lib):
    from unicorn.x86_const import UC_X86_REG_FPCW
    f.load(IMAGES["MA%d" % model][0])
    cpu = f.cpu
    cpu.reg_write(UC_X86_REG_FPCW,0x27f)
    delta = 0 if model == 2 else 0x7db0
    alloc = 0x1003daab if model == 2 else 0x10035c9b
    cpu.mem_write(alloc,b"\xb8"+pack("<I",LIST)+b"\xc3")
    cpu.mem_write(f.S+0x67f54,pack("<II",FM,WT))
    out = C.create_string_buffer(518)
    voice = LIST+256
    for kind in (0,1):
        for pc in range(128):
            for note in range(128):
                value = call((0x27c20 if kind else 0x27910)-delta,pc,note,0)
                expected = lib.pitch_probe(kind,pc,note) & 0xffffffff
                assert value == expected, (model,kind,pc,note,value,expected)
    counts = [0,0]
    for ch,msb in ((0,0),(9,0),(9,124),(0,125)):
        bank = lib.bank_probe(ch,msb,0)
        for i in range(512):
            note = i % 128
            pc = (note + (i//128)*31) % 128 if bank == 0 else 0
            kind = lib.onset_probe(model,ch,note,pc,(2,64,100,127)[i//128],msb,out)
            if kind < 0:
                continue
            counts[kind] += 1
            raw = out.raw
            clear()
            cpu.mem_write(f.S,bytes(0x64c))
            cpu.mem_write(f.S+4,bytes([127,0,16,3,3]))
            cpu.mem_write(f.S+17,bytes([1]))
            reg = f.S+0x414+28*ch
            cpu.mem_write(reg+4,bytes([pc,0,0,bank,0,0,127,127,64]))
            patch = f.S+0x64c+(128*bank+(note if bank else pc))*12
            cpu.mem_write(patch,pack("<BBxxII",raw[81],kind,voice,voice))
            cpu.mem_write(voice,raw[:81])
            if kind:
                cpu.mem_write(WT+0x560+raw[32]*12,pack("<II",1,0)+raw[86:90])
            slot = raw[83] + 29*kind
            # Check allocation and the previous-node link separately, then
            # observe the same fields when the full note-on calls insertion.
            cpu.mem_write(reg,pack("<I",LIST+32))
            assert call(0x21930-delta,ch,note,slot) == LIST
            assert cpu.mem_read(reg,4) == pack("<I",LIST)
            assert cpu.mem_read(LIST,4) == pack("<I",LIST+32)
            assert cpu.mem_read(LIST+8,3) == bytes([note,slot,raw[84]])
            cpu.mem_write(reg,bytes(4))
            cpu.mem_write(LIST,bytes(12))
            call(0x21e10-delta,ch,note,raw[82])
            assert cpu.mem_read(reg,4) == pack("<I",LIST)
            assert cpu.mem_read(LIST,11) == pack("<IIBBB",0,patch,note,slot,1)
            assert cpu.mem_read(f.S+10+kind,1)[0] == raw[85]
            assert cpu.mem_read(f.S+0x18+16*slot,4) == bytes([1,ch,raw[82],raw[81]])
            got = cpu.mem_read(WT if kind else FM,172 if kind else 428)
            expected = raw[90:90+len(got)]
            if model == 3 and not kind:
                for k in (52,136,220,304,424):
                    x, = unpack("<I",got[k:k+4])
                    y, = unpack("<I",expected[k:k+4])
                    if x != y:
                        assert x >= 0x10000000 and y-x == delta, (model,pc,note,k,x,y)
                        got[k:k+4] = expected[k:k+4]
            diff = [(i,x,y) for i,(x,y) in enumerate(zip(got,expected)) if x!=y]
            assert not diff, (model,ch,note,pc,kind,diff[:12])
    assert counts == [1344,168], counts
    print(model,"32768 pitch checks and onsets FM/WT",counts,flush=True)


def main():
    if not __debug__:
        raise SystemExit("Assertions required")
    with tempfile.TemporaryDirectory() as folder:
        src = Path(folder)/"controls.c"
        src.write_text(BRIDGE,encoding="ascii")
        dll = src.with_suffix(".dll")
        subprocess.run(["gcc","-std=c11","-O2","-Wall","-Wextra","-Werror","-pedantic",
                        "-shared","-Inative",src,"native/ma2.c","native/ma_adpcm.c",
                        "native/ma_ports.c","-lm","-o",dll],check=True)
        lib=C.CDLL(str(dll))
        try:
            for model in (2,3):
                for first in (42,44,46,45):
                    for second in (42,44,46):
                        expected = 2 if first in (45,second) else 1
                        assert lib.fm_hat_probe(model,first,second) == expected, (model,first,second)
                hps_tones(model,lib,2)
                hps_tones(model,lib,3)
                hps_cues(model,lib)
                atr_timing(model,lib)
                atr_cues(model,lib)
                audio_parts(model,lib)
                track_parts(model,lib)
                sample_headers(model,lib)
                stream_loader(model,lib)
                stream_retrigger_reference(model)
                wt_edges(model,lib)
                live_pan(model,lib)
                stream_updates(model,lib)
                stream_dispatch(model,lib)
                page_changes(model,lib)
                patch_lookups(model,lib)
                check(model,lib)
                frequencies(model,lib)
                onsets(model,lib)
        finally:
            _ctypes.FreeLibrary(lib._handle)


if __name__ == "__main__":
    main()
