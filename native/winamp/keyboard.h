/* The window and the framebuffer are private to one UI thread.
   Only the feed thread samples the host clock. */
#include <stdarg.h>
#include <math.h>
#ifdef MDPLAYER_SKIN
#include <sprites.h>
#endif

enum { KW = 416, KROWS = 16, KH = 8*(KROWS+9), KTOP = 16,
       CAPTION_H = 32, BUTTON_W = 44, STOP_GRACE_MS = 600 };
#define KB_STYLE (WS_POPUP|WS_THICKFRAME|WS_VSCROLL|WS_SYSMENU|WS_MINIMIZEBOX|WS_MAXIMIZEBOX)
static HANDLE kb_thread, kb_exit, kb_wake;
static PVOID volatile kb_window;
static unsigned kb_serial;
static BOOL kb_playing, kb_loading, kb_standby;
static volatile LONG kb_recall;
static ULONGLONG kb_hide_after, kb_started;
static const WCHAR kb_class[] = L"MA2357.VoiceMonitor";

static struct {
    unsigned pixels[KH][KW];
    int height, all, top, count, rows, pin, user_size, dirty, locate;
    int ids[KB_MAX], model, ms, total, paused, ready;
    LONG gain;
    unsigned serial;
    KeyFrame data;
    KeyPatch patch;
    int selected, have_patch, dragging, grab, thumb;
    int hover, pressed, capacity;
    BOOL logical;
    int follow;
    int fm_slot[KB_PARTS];
    unsigned colors[KB_CHANNELS];
    uint8_t velocity[KB_CHANNELS][128];
    int picking; /* one-based channel, zero when closed */
    Mask mask;
    int mask_state;
#ifndef MDPLAYER_SKIN
    unsigned font[128][8][4];
#endif
} panel;

static void blit_k(int x, int y, const unsigned *src, int stride, int w, int h) {
    for (int j = 0; j < h; ++j)
        memcpy(&panel.pixels[y+j][x],src+stride*j,(size_t)w*sizeof(unsigned));
}
#ifndef MDPLAYER_SKIN
/* Standalone builds use the system font when no MDPlayer art is supplied. */
static void system_font_k(void) {
    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = CreateFontW(-8,4,0,0,FW_NORMAL,0,0,0,ANSI_CHARSET,0,0,
                            NONANTIALIASED_QUALITY,FIXED_PITCH,L"Terminal");
    HBITMAP bmp = CreateBitmap(4,8,1,1,NULL);
    if (dc && bmp && font) {
        HGDIOBJ old = SelectObject(dc,bmp), prev = SelectObject(dc,font);
        SetTextColor(dc,RGB(255,255,255));
        SetBkColor(dc,0);
        for (WCHAR c = 32; c < 127; ++c) {
            PatBlt(dc,0,0,4,8,BLACKNESS);
            TextOutW(dc,0,0,&c,1);
            for (int j = 0; j < 8; ++j)
                for (int i = 0; i < 4; ++i)
                    panel.font[c][j][i] = GetPixel(dc,i,j);
        }
        SelectObject(dc,prev);
        SelectObject(dc,old);
    }
    if (bmp) DeleteObject(bmp);
    if (font) DeleteObject(font);
    if (dc) DeleteDC(dc);
}
#endif

enum { BLUE, RED, NOTE };

#ifdef MDPLAYER_SKIN
/* Both 8px sheets use the same slanted A. Keep the original palettes
   and one-pixel drop shadow, with an upright, symmetric capital. */
static const unsigned char upright_a[] = {0x08,0x14,0x22,0x41,0x7f,0x41,0x41,0};
#endif

/* The title bar and its hit targets stay the same size when the keyboard
   is stretched, maximized or reduced to only a few rows. */
enum { CAP_MIN = 1, CAP_MAX, CAP_CLOSE };
static int caption_button(HWND hwnd, int x, int y) {
    RECT r;
    GetClientRect(hwnd,&r);
    if (y < 0 || y >= CAPTION_H || x < r.right-3*BUTTON_W || x >= r.right) return 0;
    return CAP_CLOSE-(r.right-1-x)/BUTTON_W;
}
static void paint_caption(HWND hwnd, HDC dc, int width) {
    enum { TW = 208, TH = CAPTION_H/2, BW = BUTTON_W/2 };
    unsigned title[TH][TW] = {0};
    static const char name[] = "SMAF Keyboard";
    for (int y = 0; y < TH; y++) {
#ifdef MDPLAYER_SKIN
        memcpy(title[y]+2,kb_icon+y*16,16*sizeof(unsigned));
#endif
        for (int x = 0; x < TW; x++) {
            if (y == TH-1) title[y][x] = 0x3b2dee;
            else if (x >= TW-3*BW) {
                int b = CAP_CLOSE-(TW-1-x)/BW;
                if (b == panel.hover)
                    title[y][x] = panel.pressed == b ? 0x402581 : b == CAP_CLOSE ? 0x991b32 : 0x15156f;
                if ((TW-x)%BW == 0 && y >= 3 && y < 13) title[y][x] = 0x3b2dee;
            }
        }
    }
    BOOL zoomed = IsZoomed(hwnd);
    for (int y = 0; y < 8; y++) {
        for (int j = 0; name[j]; j++) {
#ifdef MDPLAYER_SKIN
            int k = name[j]-32;
            for (int i = 0; i < 8; ++i) {
                if (name[j] == 'A' ? !(upright_a[y] & (1u<<i)) :
                    title_font[(k/16*8+y)*128+k%16*8+i] == title_font[0]) continue;
                title[y+4][22+8*j+i] = 0xe0ffff;
                title[y+5][23+8*j+i] = 0x3b2dee;
            }
#else
            for (int i = 0; i < 8; ++i)
                title[y+4][22+8*j+i] = panel.font[(int)name[j]][y][i/2];
#endif
        }
        int x = TW-3*BW+7;
        for (int i = 0; i < 8; i++) {
            if (y == 6) title[y+4][x+i] = 0xe0ffff;
            if (zoomed) {
                if (i <= 5 && y >= 2 && (i == 0 || i == 5 || y == 2 || y == 7))
                    title[y+4][x+BW+i] = 0xe0ffff;
                if ((y == 0 && i >= 2) || (i == 7 && y < 6)) title[y+4][x+BW+i] = 0xe0ffff;
            } else if (!i || i == 7 || y < 2 || y == 7) title[y+4][x+BW+i] = 0xe0ffff;
            if (i == y || i == 7-y || i == y+1 || i == 6-y)
                title[y+4][x+2*BW+i] = panel.hover == CAP_CLOSE ? 0xffffff : 0xff6677;
        }
    }
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = TW;
    bi.bmiHeader.biHeight = -TH;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    int left = 2*(TW-3*BW-1), right = 3*BUTTON_W;
    StretchDIBits(dc,0,0,left,CAPTION_H,0,0,left/2,TH,title,&bi,DIB_RGB_COLORS,SRCCOPY);
    StretchDIBits(dc,left,0,width-left-right,CAPTION_H,20,0,1,TH,title,&bi,DIB_RGB_COLORS,SRCCOPY);
    StretchDIBits(dc,width-right,0,right,CAPTION_H,TW-3*BW,0,3*BW,TH,title,&bi,DIB_RGB_COLORS,SRCCOPY);
}

static void label_k(int x, int y, int style, const char *format, ...) {
    char buf[128];
    va_list args;
    va_start(args,format);
    vsprintf_s(buf,sizeof buf,format,args);
    va_end(args);
    int w = style == NOTE ? 8 : 4;
    for (const char *p = buf; *p && x+w <= KW; ++p, x+=w) {
        unsigned code = (unsigned char)*p;
        if (code < 32 || code > 95) continue;
#ifdef MDPLAYER_SKIN
        const unsigned *sheet = style == NOTE ? note_font : style == RED ? red : blue;
        int pos = ((int)code-32)*w;
        blit_k(x,y,sheet+(pos/128)*1024+pos%128,128,w,8);
        if (style == NOTE && code == 'A') {
            for (int j = 0; j < 8; j++)
                for (int i = 0; i < 8; i++)
                    panel.pixels[y+j][x+i] = (upright_a[j] & (1u<<i)) ? 0xffe0ff :
                        (i && j && (upright_a[j-1] & (1u<<(i-1)))) ? 0xf5293b : 0;
        }
#else
        for (int j = 0; j < 8; ++j)
            for (int i = 0; i < w; ++i)
                panel.pixels[y+j][x+i] = panel.font[code][j][i*4/w] & (style ? 0xffaaaa : 0xc0daff);
#endif
    }
}

/* MDPlayer DrawBuff.KeyBoard layout. C0..B7, remap the edge octave
   for outliers and mark it with an arrow. The note label stays absolute. */
/* Alternate hues. At full opacity each fill contrasts at least 3:1
   with both the black and the #e6e6e6 white key faces. */
static const unsigned palette[KB_CHANNELS] = {
    0xf5293b,0x0078fa,0x00983a,0xd56200,0xb038ff,0x008fae,0xf30a98,0x6a8f00,
    0x534cff,0xb17800,0x009481,0xf53d1e,0x853cff,0x0088dc,0xdf00df,0x1f9800,
    0xd90056,0x006dcc,0x009668,0xdf5900,0x9a4ed5,0x008c99,0xd83188,0x808a00,
    0x3451d3,0xb57600,0x008c59,0xdf2210,0xb00ee7,0x2d81f2,0xef4061,0x489500
};
static void channel_color(int ch, int choice) {
    WCHAR name[8], value_text[8];
    StringCchPrintfW(name,ARRAYSIZE(name),L"CH%02d",ch+1);
    if (choice < 0) {
        UINT saved = GetPrivateProfileIntW(L"ChannelColors",name,0,ini);
        choice = saved && saved <= KB_CHANNELS ? (int)saved-1 : ch;
    } else {
        StringCchPrintfW(value_text,ARRAYSIZE(value_text),L"%d",choice+1);
        WritePrivateProfileStringW(L"ChannelColors",name,choice == ch ? NULL : value_text,ini);
    }
    panel.colors[ch] = palette[choice];
}
static unsigned key_blend(unsigned bg, unsigned rgb, unsigned velocity) {
    /* Alpha 96..256, with a fixed opacity when the score has no velocity. */
    unsigned a = velocity && velocity <= 127 ? 96+(velocity-1)*160/126 : 192;
    unsigned result = 0;
    for (int shift=0; shift<24; shift+=8) {
        unsigned base = (bg >> shift) & 255, ink = (rgb >> shift) & 255;
        result |= ((base*(256-a)+ink*a+128)>>8) << shift;
    }
    return result;
}
static void key_k(int y, int note, BOOL overlay, unsigned ch, unsigned velocity) {
    unsigned rgb = ch < KB_CHANNELS ? panel.colors[ch] : palette[0];
    static const int dx[] = {0,2,4,6,8,12,14,16,18,20,22,24};
    static const int shape[] = {0,1,2,1,3,0,1,2,1,2,1,3};
    int key = note-12;
    if (note >= 0 && note < 12) { key = note; label_k(28,y,RED,"<"); }
    if (note >= 108) { key = 84+note%12; label_k(28,y,RED,">"); }
    for (int n = overlay ? 96 : 0; n <= 96; ++n) {
        int k = n == 96 ? key : n;
        if (k < 0) break;
        int x = 32+28*(k/12)+dx[k%12], kind = shape[k%12];
#ifdef MDPLAYER_SKIN
        if (n != 96) blit_k(x,y,keys+4*kind,32,kind == 1 ? 3 : 4,8);
        else for (int j=0; j<8; ++j)
            for (int i=0; i<(kind == 1 ? 3 : 4); ++i) {
                unsigned ink = keys[j*32+16+4*kind+i];
                if (ink != 0xf5293b && ink != 0xf55a75) continue;
                unsigned color = ink == 0xf5293b ? rgb : rgb+(((0xffffff-rgb)&0xfcfcfc)>>2);
                unsigned *pixel = &panel.pixels[y+j][x+i];
                *pixel = key_blend(*pixel,color,velocity);
            }
#else
        for (int j = 0; j < 8; j++)
            for (int i = 0; i < 3; ++i)
                if (j >= 5 ? kind != 1 : i >= (kind != 0) && i < 3-(kind != 3))
                    panel.pixels[y+j][x+i] = n == 96 ? key_blend(panel.pixels[y+j][x+i],rgb,velocity)
                                                        : kind == 1 ? 0 : 0xffffff;
#endif
    }
}
static void level_k(int y, unsigned peak, BOOL mono) {
    int bars = 0;
    for (unsigned t = 1; t <= peak && bars < 20; t = (t*17+9)/10) ++bars;
    for (int i = 0; i < 20; ++i) {
        int tile = i >= bars ? 1 : i >= 18 ? 2 : 0;
#ifdef MDPLAYER_SKIN
        blit_k(256+i*2,y,meter+2*(tile+(mono ? 0 : 4)),32,2,mono ? 8 : 4);
#else
        for (int j = 0; j < (mono ? 7 : 3); ++j)
            panel.pixels[y+j][256+i*2] = tile == 1 ? 0x151537 : tile == 2 ? 0xff4040 : 0xd5ecff;
#endif
    }
}

static BOOL sounding(const KeyVoice *v) { return v->left || v->right; }
static BOOL expanded_k(void) { return panel.selected >= 0 || panel.follow >= 0; }
static void registers_k(int y) {
    int id = panel.selected;
    if (id < 0) {
        label_k(0,y,RED,"CH %02d  NO ACTIVE FM SLOT",panel.follow+1);
        return;
    }
    const KeyVoice *v = panel.data.voice+id;
    const KeyPatch *p = &panel.patch;
    label_k(0,y,RED,"FM%02d  REG",id+1);
    if (!panel.have_patch) {
        label_k(48,y,BLUE,"NO PATCH LOADED");
        return;
    }
    label_k(48,y,BLUE,"%s  CH %02u  BNK %03u  PGM %03u",sounding(v) ? "LIVE" : "LAST",
            v->ch+1,v->bank,v->program);
    if (panel.model == 1) {
        label_k(200,y,BLUE,"YMU757 TIMBRE WORDS");
        label_k(0,y+8,RED,"OP  AR  DR  RR  SL  TL  ML  WS  FL  VIB EGT SUS     WORD 1  WORD 2");
        for (int j = 0; j < 2; ++j) {
            unsigned a = p->words[j*2], b = p->words[j*2+1];
            label_k(0,y+16+8*j,BLUE,"%02d  %02u  %02u  %02u  %02u  %02u  %02u  %02u  %02u  %u   %u   %u       %04X    %04X",
                    j+1,((a&3)<<2)|(b>>14),(a>>2)&15,(a>>6)&15,(b>>10)&15,(b>>4)&63,
                    a>>13,(b>>3)&1,b&7,(a>>12)&1,(a>>11)&1,(a>>10)&1,a,b);
        }
        return;
    }
    label_k(186,y,BLUE,"ALG %u   BLK %u   FNUM %04X   KEY %02X   LFO %u",
            v->algorithm,v->block,v->fnum,v->key,p->lfo);
    label_k(0,y+8,RED,"OP  AR  DR  SR  RR  SL  TL  KSR KSL MUL DT  WS  FB  AM  VB  SUS  %s",
            p->extended ? "MA7 EXTENDED RATES" : "DECODED FM CONTROL");
    for (int j = 0; j < p->count; ++j) {
        const uint8_t *o = p->op[j];
        label_k(0,y+16+j*8,BLUE,"%02d  %02u  %02u  %02u  %02u  %02u  %02u  %u   %u   %02u  %u   %02u  %u   %u   %u   %u",
                j+1,o[5],o[3],o[4],o[2],o[6],o[7],o[8],o[9],o[0],o[1],o[17],o[18],o[13],o[12],o[14]);
    }
}

/* DrawBuff.drawFaderSlitP / drawFaderP, with the track extended to the
   visible row count. The scrollbar follows the same pixel scaling as rows. */
static void scrollbar_k(void) {
    int h = 8*panel.rows, range = panel.count-panel.rows;
    panel.thumb = KTOP + (range > 0 ? MulDiv(panel.top,h-13,range) : 0);
#ifdef MDPLAYER_SKIN
    if (range <= 0) return;
    for (int j = 0; j < h; j+=8) {
        int tile = !j ? 16 : j == h-8 ? 24 : 16+8*32;
        blit_k(404,KTOP+j,fader+tile,32,8,8);
    }
    blit_k(404,panel.thumb,fader+(panel.dragging ? 8 : 0),32,8,13);
#else
    if (range <= 0) return;
    for (int j = KTOP; j < KTOP+h; ++j)
        for (int i = 404; i < 412; ++i)
            panel.pixels[j][i] = j >= panel.thumb && j < panel.thumb+13 ? 0xa0a0a0 : 0x303030;
#endif
}

static void voice_k(int row, int id) {
    static const char *const names[] = {"C ","C#","D ","D#","E ","F ","F#","G ","G#","A ","A#","B "};
    const KeyVoice *v = panel.data.voice+id;
    int wt = (int)kb_width(panel.model), pcm = (int)kb_pcm(panel.model);
    BOOL live = sounding(v), al = live && (v->flags & KB_AL);
    BOOL muted = !panel.mask.logical && ((panel.mask.bits[id/32] >> (id%32)) & 1);
    int color = muted || al ? RED : BLUE;
    int y = KTOP+row*8;
#ifdef MDPLAYER_SKIN
    if (id < pcm) blit_k(0,y,plane+320*(row+1)*8,320,320,8);
#endif
    if (id == 100) label_k(0,y,color,"HV  01");
    else if (id >= pcm) label_k(0,y,color,"%s %02d",panel.data.atr ? "ATR" : "PCM",id-pcm+1);
    else if (id >= wt || id != row || al || muted)
        label_k(0,y,color,"%s  %02d",id < wt ? "FM" : "WT",id < wt ? id+1 : id-wt+1);
#ifndef MDPLAYER_SKIN
    else label_k(0,y,BLUE,"FM  %02d",id+1);
#endif
    if (id < pcm) {
        if (id < wt) label_k(24,y,id == panel.selected ? RED : BLUE,id == panel.selected ? "-" : "+");
        int n = live && v->note < 128 ? v->note : -1;
        key_k(y,n,FALSE,v->ch,v->velocity);
        if (n >= 12) label_k(296,y,NOTE,"%s%d",names[n%12],n/12-1);
        else if (n >= 0) label_k(296,y,RED,"%s-1",names[n%12]);
        else label_k(296,y,BLUE,live ? "---" : "   ");
    } else {
        label_k(32,y,BLUE,id == 100 ? "HUMANOID VOICE" :
                panel.data.atr ? "ATR / ADPCM" : "STREAM PCM");
        if (live && v->program != KB_NONE) label_k(100,y,RED,"CLIP %03u",v->program);
        if (live) label_k(164,y,BLUE,"L %05u   R %05u",v->left,v->right);
    }
    BOOL mono = panel.model == 1;
    if (muted) label_k(12,y,RED,"M");
    level_k(y,v->left,mono);
    if (!mono) level_k(y+4,v->right,FALSE);
    if (live && v->ch != KB_NONE) label_k(324,y,BLUE,"%02u",v->ch+1);
    else label_k(324,y,BLUE,"--");
    if (live && id < pcm) label_k(336,y,BLUE,"%03u %03u",v->bank,v->program);
    else label_k(336,y,BLUE,"--- ---");
    if (live && v->ops) label_k(368,y,BLUE,"%u",v->ops);
    else label_k(368,y,BLUE,"-");
    if (live && v->algorithm < 8) label_k(380,y,BLUE,"%u",v->algorithm);
    else label_k(380,y,BLUE,"-");
    label_k(392,y,al ? RED : BLUE,al ? "ON" : "--");
}
/* Zero-based General MIDI program references. A score-defined patch can
   have an entirely different sound, even when its program number matches. */
static const char *const gm_names[] = {
    "GRAND PIANO","BRIGHT PIANO","ELEC GRAND","HONKY TONK","E.PIANO 1","E.PIANO 2","HARPSICHORD","CLAVINET",
    "CELESTA","GLOCKENSPIEL","MUSIC BOX","VIBRAPHONE","MARIMBA","XYLOPHONE","TUBULAR BELLS","DULCIMER",
    "DRAWBAR ORGAN","PERC ORGAN","ROCK ORGAN","CHURCH ORGAN","REED ORGAN","ACCORDION","HARMONICA","BANDONEON",
    "NYLON GUITAR","STEEL GUITAR","JAZZ GUITAR","CLEAN GUITAR","MUTED GUITAR","OVERDRIVE GT","DISTORTION GT","GT HARMONICS",
    "ACOUSTIC BASS","FINGER BASS","PICK BASS","FRETLESS BASS","SLAP BASS 1","SLAP BASS 2","SYNTH BASS 1","SYNTH BASS 2",
    "VIOLIN","VIOLA","CELLO","CONTRABASS","TREMOLO STR","PIZZICATO STR","HARP","TIMPANI",
    "STRINGS 1","STRINGS 2","SYNTH STR 1","SYNTH STR 2","CHOIR AAHS","VOICE OOHS","SYNTH VOICE","ORCH HIT",
    "TRUMPET","TROMBONE","TUBA","MUTED TRUMPET","FRENCH HORN","BRASS SECTION","SYNTH BRASS 1","SYNTH BRASS 2",
    "SOPRANO SAX","ALTO SAX","TENOR SAX","BARITONE SAX","OBOE","ENGLISH HORN","BASSOON","CLARINET",
    "PICCOLO","FLUTE","RECORDER","PAN FLUTE","BLOWN BOTTLE","SHAKUHACHI","WHISTLE","OCARINA",
    "SQUARE LEAD","SAW LEAD","CALLIOPE","CHIFF LEAD","CHARANG","VOICE LEAD","FIFTHS","BASS AND LEAD",
    "NEW AGE PAD","WARM PAD","POLYSYNTH","CHOIR PAD","BOWED PAD","METALLIC PAD","HALO PAD","SWEEP PAD",
    "RAIN","SOUNDTRACK","CRYSTAL","ATMOSPHERE","BRIGHTNESS","GOBLINS","ECHOES","SCI-FI",
    "SITAR","BANJO","SHAMISEN","KOTO","KALIMBA","BAG PIPE","FIDDLE","SHANAI",
    "TINKLE BELL","AGOGO","STEEL DRUMS","WOODBLOCK","TAIKO DRUM","MELODIC TOM","SYNTH DRUM","REVERSE CYM",
    "FRET NOISE","BREATH NOISE","SEASHORE","BIRD TWEET","TELEPHONE","HELICOPTER","APPLAUSE","GUNSHOT"
};
_Static_assert(ARRAYSIZE(gm_names)==128,"GM reference table");

static const char *part_name(const KeyPart *p) {
    if (panel.model == 1) return "MA1 TONE";
    if (p->flags & KB_DRUM) return "DRUM KIT";
    if (p->flags & KB_DEFAULT) return "PRESET 000";
    if (panel.data.mode == KB_HPS || panel.data.mode == KB_PHRASE) {
        if (p->flags & KB_USER) return "USER TONE";
    }
    return p->program < ARRAYSIZE(gm_names) ? gm_names[p->program] : "--";
}
static int channel_rows(void) {
    const KeyFrame *d = &panel.data;
    int channels = d->mode == KB_ATR ? 0 : panel.model == 1 || d->mode == KB_PHRASE ? 4 : 16;
    for (int i=0; i<KB_PARTS; ++i) panel.fm_slot[i] = -1;
    ZeroMemory(panel.velocity,sizeof panel.velocity);
    for (int i=(int)kb_pcm(panel.model)-1; i>=0; --i) {
        const KeyVoice *v = d->voice+i;
        if (!sounding(v) || v->ch >= KB_CHANNELS) continue;
        if (i < d->fm) panel.fm_slot[v->ch] = i;
        if (v->note < 128 && v->velocity > panel.velocity[v->ch][v->note])
            panel.velocity[v->ch][v->note] = v->velocity;
    }
    for (int i=channels; i<KB_CHANNELS; ++i)
        if (d->activity[i].count || (d->part[i].flags & KB_BOUND)) channels = i < 16 ? 16 : 32;
    int space = 0;
    for (int i=0; i<KB_PARTS; ++i) {
        BOOL active = d->activity[i].count != 0;
        if (!active && i>=channels && !(d->atr && i>=KB_AUX && i<KB_AUX+d->streams)) continue;
        ++space;
        if (panel.all || active) panel.ids[panel.count++] = i;
    }
    return space;
}
static void channel_k(int row, int id) {
    const KeyActivity *r = &panel.data.activity[id];
    int y = KTOP+row*8;
    BOOL muted = panel.mask.logical && ((panel.mask.bits[id/32] >> (id%32)) & 1);
    int color = muted ? RED : BLUE;
    if (id < KB_CHANNELS) {
        label_k(0,y,color,"%02d",id+1);
        for (int j=1; j<7; ++j)
            for (int x=20; x<24; ++x) panel.pixels[y+j][x] = panel.colors[id];
        key_k(y,-1,FALSE,id,0);
        for (int n=0; n<128; ++n)
            if ((r->notes[n/32] >> (n%32)) & 1u) key_k(y,n,TRUE,id,panel.velocity[id][n]);
    } else {
        label_k(0,y,color,id == KB_SPEECH ? "HV" : id == KB_UNASSIGNED ? "--" :
                panel.data.atr ? "AT" : "PC");
        label_k(32,y,BLUE,id == KB_SPEECH ? "HUMANOID VOICE" : id == KB_UNASSIGNED ? "UNASSIGNED" :
                panel.data.atr ? "ATR / ADPCM %02d" : "STREAM PCM %02d",id-KB_AUX+1);
    }
    if (muted) label_k(8,y,RED,"M");
    if (r->count) label_k(12,y,BLUE,"%2u",r->count);
    if (panel.fm_slot[id] >= 0 || panel.follow == id)
        label_k(24,y,panel.follow == id ? RED : BLUE,panel.follow == id ? "-" : "+");
    level_k(y,r->left,panel.model == 1);
    if (panel.model != 1) level_k(y+4,r->right,FALSE);
    const KeyPart *p = id < KB_CHANNELS ? panel.data.part+id : NULL;
    unsigned src = r->sources ? r->sources : p ? p->source : 0;
    const char *type = src == SRC_FM ? "FM" : src == SRC_WT ? "WT" : src == SRC_AL ? "AL" :
                       src == SRC_HV ? "HV" : src == SRC_PCM ? (panel.data.atr ? "ATR" : "PCM") :
                       src ? "MIX" : "--";
    label_k(296,y,r->count ? RED : BLUE,"%s",type);
    if (src == SRC_PCM && r->clip != KB_NONE)
        label_k(312,y,BLUE,"--- --- CLIP %03d",r->clip);
    else if (src == SRC_HV) label_k(312,y,BLUE,"--- --- HUMANOID");
    else if (p && (p->flags & KB_BOUND)) {
        label_k(312,y,BLUE,"%03u %03u",p->bank,p->program);
        if (p->flags & KB_USER) label_k(344,y,RED,"*");
        label_k(348,y,r->count ? RED : BLUE,"%s",part_name(p));
    } else label_k(312,y,BLUE,"--- --- --");
}

static void group_k(int x, const char *name, int start, int count, int reserve) {
    int used = 0;
    for (int j = reserve; j < count; ++j) used += sounding(&panel.data.voice[start+j]);
    if (count > reserve) label_k(x,0,BLUE,"%s%02d/%02d",name,used,count-reserve);
    else label_k(x,0,BLUE,"%s--",name);
}
static void compose_k(void) {
    static const char *const modes[] = {"DP","HPS","PHRASE","MOBILE","PRO","ATR","PREVIEW"};
    KeyFrame *d = &panel.data;
    int wt = (int)kb_width(panel.model), pcm = (int)kb_pcm(panel.model);
    panel.count = 0;
    int space = d->fm+d->wt+d->streams+d->hv;
    if (panel.logical) space = channel_rows();
    else for (int i = 0; i < KB_MAX; ++i) {
        if (sounding(&d->voice[i]) || (panel.all && (i < d->fm ||
            (i >= wt && i < wt+d->wt) || (i >= pcm && i < pcm+d->streams) ||
            (i == 100 && d->hv)))) panel.ids[panel.count++] = i;
    }
    panel.rows = min(KROWS,max(1,space));
    int extra = !expanded_k() ? 0 : panel.model == 1 ? 32 : 48;
    panel.capacity = max(panel.capacity,panel.rows);
    panel.height = KTOP+panel.capacity*8+8+extra;
    /* Start where there is sound even on WT-only songs. Never follow
       later slot changes or override the user's scroll position. */
    if (panel.locate && panel.all)
        for (int i = 0; i < panel.count; ++i)
            if (panel.logical ? d->activity[panel.ids[i]].count != 0 : sounding(&d->voice[panel.ids[i]])) {
                panel.top = (i/KROWS)*KROWS;
                panel.locate = 0;
                break;
            }
    panel.top = max(0,min(panel.top,panel.count-panel.rows));
    ZeroMemory(panel.pixels,sizeof panel.pixels);
    label_k(0,0,BLUE,"MA-%d %s",panel.model,panel.ready ? modes[d->mode] : "WAIT");
    group_k(56,"FM",0,d->fm,d->al);
    group_k(96,"WT",wt,d->wt,d->al);
    group_k(136,d->atr ? "ATR" : "PCM",pcm,d->streams,0);
    group_k(180,"HV",100,d->hv,0);
    if (d->al) label_k(220,0,RED,"AL%d/1",sounding(d->voice)||sounding(d->voice+wt));
    else label_k(220,0,BLUE,"AL--");
    int t = panel.ms, end = panel.total;
    label_k(244,0,panel.paused ? RED : BLUE,"%s %02d:%02d.%02d/%02d:%02d",
            !panel.gain ? "SCAN " : panel.paused ? "PAUSE" : "PLAY ",
            t/60000,t/1000%60,t/10%100,end/60000,end/1000%60);
    label_k(332,0,RED,panel.all ? "[ALL]" : "[LIVE]");
    label_k(360,0,panel.pin ? RED : BLUE,"[PIN]");
    if (panel.mask_state) label_k(384,0,RED,panel.mask_state < 0 ? "ERROR" : panel.mask_state == 1 ? "WAIT" :
                                  panel.mask.logical ? "CH MASK" : "SL MASK");
#ifdef MDPLAYER_SKIN
    blit_k(0,8,plane,320,320,8);
#else
    label_k(0,8,BLUE,"CH");
    label_k(256,8,BLUE,"VOL");
    label_k(296,8,BLUE,"NOTE");
#endif
    label_k(32,8,panel.logical ? RED : BLUE,"[MIDI]");
    label_k(64,8,panel.logical ? BLUE : RED,"[SLOT]");
    if (panel.logical) {
        label_k(0,8,BLUE,"CH  #");
        label_k(100,8,BLUE,"* USER PATCH");
        label_k(156,8,BLUE,"CLICK COLOR TO EDIT");
        label_k(296,8,RED,"SRC BNK PGM  GM REF");
        if (panel.picking) {
            ZeroMemory(panel.pixels[8],8*sizeof panel.pixels[0]);
            label_k(0,8,RED,"CH %02d",panel.picking);
            for (int i=0; i<KB_CHANNELS; ++i)
                for (int j=1; j<7; ++j)
                    for (int k=0; k<7; ++k) panel.pixels[8+j][32+8*i+k] = palette[i];
            label_k(296,8,BLUE,"[DEFAULT]  [CANCEL]");
        }
    } else label_k(324,8,RED,"CH BNK PGM OP A  AL");
    for (int i = 0; i < panel.rows && i+panel.top < panel.count; ++i) {
        int id = panel.ids[panel.top+i];
        if (panel.logical) channel_k(i,id);
        else voice_k(i,id);
    }
    if (!panel.count) label_k(0,KTOP,RED,panel.ready ? "NO ACTIVE VOICES" : "VOICE DATA UNAVAILABLE");
    int y = panel.height-8;
    label_k(0,y,BLUE,"%s   %s   LEFT: MUTE   CH: INVERT",
            panel.model == 2 ? "44100 HZ" : "48000 HZ",panel.model == 1 ? "MONO" : "STEREO");
    label_k(196,y,RED,expanded_k() ? "[- FM REG]" : "[+ FM REG]");
    label_k(248,y,BLUE,"RIGHT: RESET");
    if (panel.model == 5) {
        if (panel.gain > 0) label_k(300,y,RED,"%+.1fDB",20*log10(panel.gain/16777216.0));
        else label_k(300,y,BLUE,panel.gain ? "ORIGINAL" : "AUTO GAIN");
    }
    if (panel.model == 7) label_k(304,y,RED,"PREVIEW");
    label_k(344,y,BLUE,"ROWS %02d-%02d/%02d",panel.count ? panel.top+1 : 0,
            min(panel.count,panel.top+panel.rows),panel.count);
    if (extra) registers_k(y-extra);
    scrollbar_k();
}

static void present_k(HWND hwnd, int old_height) {
    BOOL showing = !IsWindowVisible(hwnd);
    if (showing || (!IsZoomed(hwnd) && !panel.user_size && old_height != panel.height)) {
        RECT old;
        GetWindowRect(hwnd,&old);
        MONITORINFO mi = {0};
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi);
        int scale = mi.rcWork.right-mi.rcWork.left >= 2*KW+48 ? 2 : 1;
        int w = panel.user_size ? old.right-old.left : KW*scale;
        int h = panel.user_size ? max(panel.height+CAPTION_H,old.bottom-old.top) : panel.height*scale+CAPTION_H;
        SetWindowPos(hwnd,NULL,max(mi.rcWork.left,min(old.left,mi.rcWork.right-w)),
                     max(mi.rcWork.top,min(old.top,mi.rcWork.bottom-h)),w,h,
                     SWP_NOZORDER|SWP_NOACTIVATE|(showing ? SWP_SHOWWINDOW : 0));
    }
    InvalidateRect(hwnd,NULL,FALSE);
}

static void standby_k(HWND hwnd) {
    if (!panel.serial && IsWindowVisible(hwnd)) return;
    int old_height = panel.height;
    panel.height = 32;
    panel.serial = 0;
    panel.selected = panel.follow = -1;
    panel.count = panel.rows = panel.capacity = panel.ready = 0;
    ZeroMemory(&panel.data,sizeof panel.data);
    ZeroMemory(panel.pixels,sizeof panel.pixels);
    label_k(4,4,RED,"STOP");
    label_k(4,18,BLUE,"OPEN A SMAF TRACK IN THE PLAYER");
    present_k(hwnd,old_height);
}
static void refresh_k(HWND hwnd) {
    KeyFrame data = {0};
    AcquireSRWLockShared(&metadata_lock);
    BOOL enabled = value(&keyboard_enabled);
    if (!kb_playing || !enabled || IsIconic(hwnd)) {
        BOOL standby = enabled && !kb_playing && kb_standby;
        BOOL hide = !enabled || (!kb_playing && !standby && !kb_loading && GetTickCount64() >= kb_hide_after);
        BOOL reshow = enabled && kb_playing && IsIconic(hwnd) && !IsWindowVisible(hwnd);
        ReleaseSRWLockShared(&metadata_lock);
        if (hide && IsWindowVisible(hwnd)) ShowWindow(hwnd,SW_HIDE);
        if (reshow) ShowWindow(hwnd,SW_SHOWMINNOACTIVE);
        if (standby && !IsIconic(hwnd)) standby_k(hwnd);
        return;
    }
    int model = track.model, ms = (int)value(&display_ms);
    int total = active_duration, pause = (int)value(&pause_flag);
    unsigned serial = kb_serial, size = kb_size(model);
    unsigned index = (unsigned)min(ms,max(0,total-1))/KB_MS;
    BOOL valid = track.pcm && ram_read(track.pcm,RAM_KEYS,index*size,&data,size) &&
        data.version == 4 && data.frame == index*(track.rate/50) &&
        data.mode <= KB_PREVIEW && data.fm <= kb_width(model) &&
        data.wt <= 32 && data.streams <= 4 && data.hv <= 1 && data.al <= 1;
    if (panel.serial != serial) {
        panel.picking = 0;
        /* Keep the last complete image through Stop -> Play and preroll.
           No file from the old song is kept open for this. */
        if (!valid && track.pcm && GetTickCount64()-kb_started < STOP_GRACE_MS) {
            ReleaseSRWLockShared(&metadata_lock);
            return;
        }
        if (!IsWindowVisible(hwnd)) panel.capacity = 0;
        if (!panel.serial || panel.logical || panel.selected >= data.fm) panel.selected = panel.follow = -1;
        ZeroMemory(&panel.data,sizeof panel.data);
        panel.serial = serial;
        panel.mask = (Mask){0};
        panel.top = 0;
        panel.locate = 1;
        panel.dirty = 1;
    }
    LONG id = value(&request_id);
    int state = value(&failed_id) == id ? -1 : value(&applied_id) != id ? 1 : mask_empty(&requested) ? 0 : 2;
    if (state != panel.mask_state) {
        panel.mask_state = state;
        panel.dirty = 1;
        if (state < 0) panel.mask = (Mask){0};
    }
    panel.have_patch = 0;
    if (panel.follow >= 0) {
        panel.selected = -1;
        if (valid) for (int j=0; j<data.fm; ++j) {
            if (sounding(data.voice+j) && data.voice[j].ch == panel.follow) {
                panel.selected = j;
                break;
            }
        }
    }
    if (valid && track.pcm && panel.selected >= 0) {
        uint32_t num = data.voice[panel.selected].patch;
        panel.have_patch = num && num <= 1000000 &&
            ram_read(track.pcm,RAM_PATCH,(num-1)*sizeof(KeyPatch),&panel.patch,sizeof(KeyPatch)) &&
            (panel.patch.count == 2 || panel.patch.count == 4);
    }
    LONG gain = visible_gain(&track,ms);
    ReleaseSRWLockShared(&metadata_lock);
    if (!valid) {
        /* A forward seek can outrun the worker. Keep the panel geometry,
           but never leave the previous notes or register values lit. */
        data = panel.data;
        ZeroMemory(data.voice,sizeof data.voice);
        ZeroMemory(data.part,sizeof data.part);
        ZeroMemory(data.activity,sizeof data.activity);
    }
    if (!gain) {
        /* No samples have reached the output while the song is being measured. */
        ZeroMemory(data.voice,sizeof data.voice);
        ZeroMemory(data.activity,sizeof data.activity);
    }
    if (panel.ms == ms && panel.total == total && panel.paused == pause && panel.gain == gain &&
        panel.ready == valid && !panel.dirty && IsWindowVisible(hwnd)) return;
    panel.dirty = 0;
    panel.ready = valid;
    panel.gain = gain;
    panel.model = model;
    panel.ms = ms;
    panel.total = total;
    panel.paused = pause;
    panel.data = data;
    int old_height = panel.height;
    compose_k();
    SCROLLINFO si = {0};
    si.cbSize = sizeof si;
    si.fMask = SIF_RANGE|SIF_PAGE|SIF_POS|SIF_DISABLENOSCROLL;
    si.nMax = max(0,panel.count-1);
    si.nPage = valid ? (UINT)panel.rows : 0;
    si.nPos = panel.top;
    SetScrollInfo(hwnd,SB_VERT,&si,FALSE);
    present_k(hwnd,old_height);
}

static void scroll_k(HWND hwnd, int pos) {
    panel.locate = 0;
    panel.top = pos;
    panel.dirty = 1;
    refresh_k(hwnd);
}
static void view_k(HWND hwnd, BOOL logical) {
    if (panel.logical == logical) return;
    panel.logical = logical;
    panel.picking = 0;
    panel.selected = panel.follow = -1;
    panel.top = 0;
    panel.locate = panel.dirty = 1;
    WritePrivateProfileStringW(L"SMAF",L"LogicalChannels",logical ? L"1" : L"0",ini);
    refresh_k(hwnd);
}
/* Like the MDPlayer CH header, invert the whole chip, including slots
   hidden by the viewport or LIVE. The slot IDs stay fixed across pages. */
static void mask_k(HWND hwnd, int slot) {
    AcquireSRWLockExclusive(&metadata_lock);
    if (kb_playing && value(&keyboard_enabled) && panel.serial == kb_serial) {
        /* Switching the display alone must not interrupt an audition. */
        if (slot == -2 || panel.mask.logical != panel.logical) panel.mask = (Mask){0};
        if (slot == -1) {
            int limit = panel.logical ? KB_PARTS : KB_MAX;
            for (int i = 0; i < limit; ++i) panel.mask.bits[i/32] ^= 1u << (i%32);
        } else if (slot >= 0) panel.mask.bits[slot/32] ^= 1u << (slot%32);
        panel.mask.logical = panel.logical && !mask_empty(&panel.mask);
        request_mask_locked(panel.mask);
    }
    ReleaseSRWLockExclusive(&metadata_lock);
    panel.dirty = 1;
    refresh_k(hwnd);
}
static LRESULT CALLBACK keyboard_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCCALCSIZE: case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        return TRUE;
    case WM_SYSKEYDOWN:
        if (wp == VK_F4 && (lp & (1L << 29))) {
            SendMessageW(hwnd,WM_CLOSE,0,0);
            return 0;
        }
        break;
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTCAPTION) {
            ShowWindow(hwnd,IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        POINT p = {(short)LOWORD(lp),(short)HIWORD(lp)};
        ScreenToClient(hwnd,&p);
        RECT r;
        GetClientRect(hwnd,&r);
        if (!r.right || r.bottom <= CAPTION_H) return HTCLIENT;
        if (caption_button(hwnd,p.x,p.y)) return HTCLIENT;
        BOOL left = p.x < 4, right = p.x >= r.right-4;
        if (!IsZoomed(hwnd)) {
            if (p.y < 3) return left ? HTTOPLEFT : HTTOP;
            if (p.y >= r.bottom-4) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
            if (left || right) return left ? HTLEFT : HTRIGHT;
        }
        return p.y < CAPTION_H ? HTCAPTION : HTCLIENT;
    }
    case WM_TIMER:
        refresh_k(hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = KW;
        mm->ptMinTrackSize.y = CAPTION_H+max(32,panel.height);
        MONITORINFO mi = {0};
        mi.cbSize = sizeof mi;
        if (GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi)) {
            mm->ptMaxPosition.x = mi.rcWork.left-mi.rcMonitor.left;
            mm->ptMaxPosition.y = mi.rcWork.top-mi.rcMonitor.top;
            mm->ptMaxSize.x = mi.rcWork.right-mi.rcWork.left;
            mm->ptMaxSize.y = mi.rcWork.bottom-mi.rcWork.top;
        }
        return 0;
    }
    case WM_SIZING:
        panel.user_size = 1;
        return TRUE;
    case WM_SIZE:
        panel.dirty = 1;
        InvalidateRect(hwnd,NULL,FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd,&ps);
        RECT r;
        GetClientRect(hwnd,&r);
        BITMAPINFO bmi = {0};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = KW;
        bmi.bmiHeader.biHeight = -panel.height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        SetStretchBltMode(dc,COLORONCOLOR);
        if (r.right >= KW) paint_caption(hwnd,dc,r.right);
        if (panel.height && r.bottom > CAPTION_H)
            StretchDIBits(dc,0,CAPTION_H,r.right,r.bottom-CAPTION_H,0,0,KW,panel.height,
                      panel.pixels,&bmi,DIB_RGB_COLORS,SRCCOPY);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_VSCROLL: {
        int pos = panel.top;
        switch (LOWORD(wp)) {
        case SB_LINEUP: --pos; break;
        case SB_LINEDOWN: ++pos; break;
        case SB_PAGEUP: pos -= panel.rows; break;
        case SB_PAGEDOWN: pos += panel.rows; break;
        case SB_TOP: pos = 0; break;
        case SB_BOTTOM: pos = panel.count; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: pos = HIWORD(wp); break;
        default: return 0;
        }
        scroll_k(hwnd,pos);
        return 0;
    }
    case WM_MOUSEWHEEL:
        scroll_k(hwnd,panel.top - 3*GET_WHEEL_DELTA_WPARAM(wp)/WHEEL_DELTA);
        return 0;
    case WM_KEYDOWN:
        switch (wp) {
        case VK_TAB: view_k(hwnd,!panel.logical); return 0;
        case VK_HOME: case VK_END: scroll_k(hwnd,wp == VK_HOME ? 0 : panel.count); return 0;
        case VK_DOWN: case VK_UP: scroll_k(hwnd,panel.top+(wp == VK_DOWN ? 1 : -1)); return 0;
        case VK_NEXT: case VK_PRIOR:
            scroll_k(hwnd,panel.top+(wp == VK_NEXT ? panel.rows : -panel.rows)); return 0;
        }
        break;
    case WM_MOUSELEAVE:
        panel.hover = 0;
        InvalidateRect(hwnd,NULL,FALSE);
        return 0;
    case WM_MOUSEMOVE:
        if (panel.dragging) {
            RECT r;
            GetClientRect(hwnd,&r);
            if (r.bottom > CAPTION_H && panel.rows > 1) {
                int dy = ((short)HIWORD(lp)-CAPTION_H)*panel.height/(r.bottom-CAPTION_H)-KTOP-panel.grab;
                scroll_k(hwnd,MulDiv(dy,max(0,panel.count-panel.rows),panel.rows*8-13));
            }
            return 0;
        } else {
            int b = caption_button(hwnd,(short)LOWORD(lp),(short)HIWORD(lp));
            if (panel.hover != b) {
                panel.hover = b;
                TRACKMOUSEEVENT tme = {sizeof tme,TME_LEAVE,hwnd,0};
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd,NULL,FALSE);
            }
        }
        break;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED: case WM_CANCELMODE:
        if (panel.pressed) {
            int b = panel.pressed;
            panel.pressed = panel.hover = 0;
            if (GetCapture() == hwnd) ReleaseCapture();
            InvalidateRect(hwnd,NULL,FALSE);
            if (msg == WM_LBUTTONUP && caption_button(hwnd,(short)LOWORD(lp),(short)HIWORD(lp)) == b) {
                if (b == CAP_CLOSE) SendMessageW(hwnd,WM_CLOSE,0,0);
                else ShowWindow(hwnd,b == CAP_MIN ? SW_MINIMIZE : IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
        }
        if (panel.dragging) {
            panel.dragging = 0;
            panel.dirty = 1;
            if (GetCapture() == hwnd) ReleaseCapture();
        }
        break;
    case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        panel.picking = 0;
        mask_k(hwnd,-2);
        return 0;
    case WM_LBUTTONDBLCLK: case WM_LBUTTONDOWN: {
        RECT r;
        GetClientRect(hwnd,&r);
        if (!r.right || r.bottom <= CAPTION_H) break;
        int b = caption_button(hwnd,(short)LOWORD(lp),(short)HIWORD(lp));
        if (b) {
            panel.pressed = panel.hover = b;
            SetCapture(hwnd);
            InvalidateRect(hwnd,NULL,FALSE);
            return 0;
        }
        if (HIWORD(lp) < CAPTION_H || !panel.serial) break;
        int x = LOWORD(lp)*KW/r.right;
        int y = (HIWORD(lp)-CAPTION_H)*panel.height/(r.bottom-CAPTION_H);
        int end = KTOP+panel.rows*8;
        if (panel.picking) {
            int ch = panel.picking-1;
            panel.picking = 0;
            if (y >= 8 && y < KTOP) {
                if (x >= 32 && x < 288) channel_color(ch,(x-32)/8);
                if (x >= 296 && x < 332) channel_color(ch,ch);
            }
            panel.dirty = 1;
            refresh_k(hwnd);
            return 0;
        }
        if (y >= 8 && y < KTOP && x >= 28 && x < 92) {
            view_k(hwnd,x < 60);
            return 0;
        }
        if (y >= 8 && y < KTOP && x < 12) {
            mask_k(hwnd,-1);
            return 0;
        }
        if (y >= KTOP && y < end && x >= 400 && panel.count > panel.rows) {
            if (y < panel.thumb) panel.top -= panel.rows;
            else if (y >= panel.thumb+13) panel.top += panel.rows;
            else {
                panel.dragging = 1;
                panel.grab = y-panel.thumb;
                SetCapture(hwnd);
            }
        } else if (y >= KTOP && y < end && x < 400) {
            int i = panel.top+(y-KTOP)/8;
            if (i >= panel.count) break;
            int id = panel.ids[i];
            if (panel.logical && id < KB_CHANNELS && x >= 20 && x < 24) {
                panel.picking = id+1;
                panel.dirty = 1;
                refresh_k(hwnd);
                return 0;
            }
            if (x < 23 || x >= 32 || (!panel.logical && id >= (int)kb_width(panel.model))) {
                mask_k(hwnd,id);
                return 0;
            }
            if (panel.logical) {
                if (panel.follow == id) panel.follow = panel.selected = -1;
                else if (panel.fm_slot[id] >= 0) panel.follow = id;
                else return 0;
            } else panel.selected = panel.selected == id ? -1 : id;
        } else if (y >= end && (y < panel.height-8 || (x >= 192 && x < 240))) {
            if (expanded_k()) panel.selected = panel.follow = -1;
            else if (panel.logical) {
                for (int i=0; i<KB_CHANNELS; ++i)
                    if (panel.fm_slot[i] >= 0) { panel.follow = i; break; }
            }
            else if (panel.data.fm) {
                panel.selected = 0;
                for (int i = 0; i < panel.data.fm; i++)
                    if (panel.data.voice[i].patch) { panel.selected = i; break; }
                for (int i = 0; i < panel.data.fm; i++)
                    if (sounding(panel.data.voice+i)) { panel.selected = i; break; }
            }
        } else if (y >= 8 || x >= 400) break;
        else if (x >= 358 && x < 382) {
            panel.pin = !panel.pin;
            SetWindowPos(hwnd,panel.pin ? HWND_TOPMOST : HWND_NOTOPMOST,0,0,0,0,
                         SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        } else if (x >= 330 && x < 358) {
            panel.all = !panel.all;
            panel.top = 0;
        } else if (x >= 56 && x < 220) {
            if (panel.logical) view_k(hwnd,FALSE);
            int start = x < 96 ? 0 : x < 136 ? (int)kb_width(panel.model) :
                        x < 180 ? (int)kb_pcm(panel.model) : 100;
            for (int i = 0; i < panel.count; ++i)
                if (panel.ids[i] >= start) { panel.top = i; break; }
        }
        scroll_k(hwnd,panel.top);
        return 0;
    }
    case WM_CLOSE:
        keyboard_set(0);
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd,1);
        InterlockedExchangePointer(&kb_window,NULL);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static unsigned __stdcall keyboard_main(void *param) {
    (void)param;
    WNDCLASSW cls = {0};
    cls.hInstance = self;
    cls.lpszClassName = kb_class;
    cls.hCursor = LoadCursorW(NULL,IDC_ARROW);
    cls.lpfnWndProc = keyboard_proc;
    cls.style = CS_DBLCLKS;
#ifdef MDPLAYER_SKIN
    BYTE mask[32] = {0};
    cls.hIcon = CreateIcon(self,16,16,1,32,mask,(const BYTE *)kb_icon);
#endif
    if (!RegisterClassW(&cls)) {
        if (cls.hIcon) DestroyIcon(cls.hIcon);
        return 1;
    }
#ifndef MDPLAYER_SKIN
    system_font_k();
#endif
    HANDLE events[] = {kb_exit,kb_wake};
    for (;;) {
        DWORD action = MsgWaitForMultipleObjects(2,events,FALSE,INFINITE,QS_ALLINPUT);
        if (action == WAIT_OBJECT_0+1) {
            BOOL recall = InterlockedExchange(&kb_recall,0) != 0;
            HWND hwnd = (HWND)InterlockedCompareExchangePointer(&kb_window,NULL,NULL);
            if (!value(&keyboard_enabled)) {
                if (hwnd) DestroyWindow(hwnd);
                continue;
            }
            if (!hwnd) {
                panel.user_size = panel.pin = panel.dragging = panel.hover = panel.pressed = 0;
                panel.all = 1;
                panel.logical = GetPrivateProfileIntW(L"SMAF", L"LogicalChannels", 1, ini) != 0;
                for (int i=0; i<KB_CHANNELS; ++i) channel_color(i,-1);
                panel.follow = panel.selected = -1;
                panel.serial = 0;
                hwnd = CreateWindowExW(WS_EX_APPWINDOW,kb_class,L"SMAF Keyboard",
                         KB_STYLE,80,100,1,1,NULL,NULL,self,NULL);
                if (!hwnd) continue;
                InterlockedExchangePointer(&kb_window,hwnd);
                SetTimer(hwnd,1,KB_MS,NULL);
            }
            if (recall && IsIconic(hwnd)) ShowWindow(hwnd,SW_RESTORE);
            refresh_k(hwnd);
            if (recall && IsWindowVisible(hwnd)) {
                RECT rc;
                GetWindowRect(hwnd,&rc);
                rc.bottom = rc.top+CAPTION_H;
                if (!MonitorFromRect(&rc,MONITOR_DEFAULTTONULL)) {
                    RECT work;
                    if (SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0))
                        SetWindowPos(hwnd,NULL,work.left+32,work.top+32,0,0,SWP_NOSIZE|SWP_NOZORDER);
                }
                SetForegroundWindow(hwnd);
            }
        } else if (action == WAIT_OBJECT_0+2) {
            MSG m;
            while (PeekMessageW(&m,NULL,0,0,PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        } else break;
    }
    HWND hwnd = (HWND)InterlockedCompareExchangePointer(&kb_window,NULL,NULL);
    if (hwnd) DestroyWindow(hwnd);
    UnregisterClassW(kb_class,self);
    if (cls.hIcon) DestroyIcon(cls.hIcon);
    return 0;
}

static void keyboard_start(BOOL playing, BOOL recall) {
    AcquireSRWLockExclusive(&metadata_lock);
    if (playing) {
        kb_standby = FALSE;
        ++kb_serial;
        kb_loading = FALSE;
        kb_playing = TRUE;
        kb_started = GetTickCount64();
    }
    if (recall) {
        kb_standby = !kb_playing;
        InterlockedExchange(&kb_recall,1);
    }
    if ((kb_playing || recall) && value(&keyboard_enabled)) {
        if (!kb_thread) {
            kb_exit = CreateEventW(NULL,TRUE,FALSE,NULL);
            kb_wake = CreateEventW(NULL,FALSE,FALSE,NULL);
            if (kb_exit && kb_wake)
                kb_thread = (HANDLE)_beginthreadex(NULL,0,keyboard_main,NULL,0,NULL);
            if (!kb_thread) {
                if (kb_exit) CloseHandle(kb_exit);
                if (kb_wake) CloseHandle(kb_wake);
                kb_exit = kb_wake = NULL;
            }
        }
    }
    if (kb_thread) SetEvent(kb_wake);
    ReleaseSRWLockExclusive(&metadata_lock);
}
static void keyboard_opening(BOOL opening) {
    AcquireSRWLockExclusive(&metadata_lock);
    kb_loading = opening;
    ReleaseSRWLockExclusive(&metadata_lock);
}
static void keyboard_stop(void) {
    AcquireSRWLockExclusive(&metadata_lock);
    /* Hosts stop before starting the next file. Detach now for handle
       safety and defer only the automatic hide, never a user close. */
    kb_playing = FALSE;
    kb_loading = FALSE;
    kb_hide_after = GetTickCount64()+STOP_GRACE_MS;
    ReleaseSRWLockExclusive(&metadata_lock);
}
static void keyboard_quit(void) {
    if (!kb_thread) return;
    HWND hwnd = (HWND)InterlockedCompareExchangePointer(&kb_window,NULL,NULL);
    if (hwnd) PostMessageW(hwnd,WM_CANCELMODE,0,0);
    SetEvent(kb_exit);
    WaitForSingleObject(kb_thread,INFINITE);
    CloseHandle(kb_thread);
    CloseHandle(kb_wake);
    CloseHandle(kb_exit);
    kb_thread = kb_exit = kb_wake = NULL;
}
