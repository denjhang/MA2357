/* Silent Winamp 2 input host. Pass a DLL, a non-silent MMF and optionally a bad file.
   The sink inspects each frame in place. No audio device, PCM file or decoder SDK. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

/* Independent layout for the Unicode input and output plug-in interfaces.
   https://github.com/vgmrips/vgmplay-legacy/tree/master/in_vgm/Winamp */
typedef void (*Action)(void);
typedef int (*Query)(void);
typedef void (*Set)(int);
typedef void (*Visual)(void *, int, int, int);
typedef struct {
    int version;
    char *description;
    intptr_t id;
    HWND window;
    HINSTANCE instance;
    void (*config)(HWND), (*about)(HWND);
    Action init, quit;
    int (*open)(int, int, int, int, int);
    Action close;
    int (*write)(char *, int);
    Query capacity, playing;
    int (*pause)(int);
    Set volume, pan, flush;
    Query output_time, written_time;
} Output;

typedef struct {
    int version;
    char *description;
    HWND window;
    HINSTANCE instance;
    char *extensions;
    int seekable, uses_output;
    void (*config)(HWND), (*about)(HWND);
    Action init, quit;
    void (*file_info)(const wchar_t *, wchar_t *, int *);
    int (*info_box)(const wchar_t *, HWND);
    int (*claims)(const wchar_t *), (*play)(const wchar_t *);
    Action pause, resume;
    Query paused;
    Action stop;
    Query length, time;
    Set seek, volume, pan;
    void (*vis_init)(int, int);
    Action vis_quit;
    Visual sa_pcm;
    Query sa_mode;
    int (*sa_add)(void *, int, int);
    Visual vsa_pcm;
    int (*vsa_mode)(int *, int *);
    int (*vsa_add)(void *, int);
    void (*vsa_info)(int, int);
    Query dsp_active;
    int (*dsp_process)(short *, int, int, int, int);
    void (*eq)(int, char *, int);
    void (*set_info)(int, int, int, int);
    Output *out;
} Input;
_Static_assert(offsetof(Input, out) == 37 * sizeof(void *), "input ABI");
_Static_assert(offsetof(Output, open) == 9 * sizeof(void *), "output ABI");

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); \
    ExitProcess(1); \
} } while (0)

static volatile LONG active, paused, writes, frames, audible, eof_count;
static volatile LONG cursor, rate, channels, seek_ms, blocked;
static volatile LONG stress, refused, drain_polls, dsp_frames, tail_blocks;
static volatile LONG probe;
static DWORD checksum;
static int gain_probe, peak;
static LARGE_INTEGER first_write;
/* These two are touched only by the decoder thread in callback order. */
static int visual_calls, visual_end;
enum { SINK_LIMIT = 1024, VIS_FRAMES = 576 };
static LONG get(volatile LONG *value) { return InterlockedCompareExchange(value, 0, 0); }
static void noop(void) {}
static void ignore(int x) { (void)x; }
static void ignore_pair(int x, int y) { (void)x; (void)y; }
static int zero(void) { return 0; }
static int mode(int *a, int *b) { *a = *b = 0; return 0; }
static int sa(void *data, int t, int c) { (void)data; (void)t; (void)c; return 0; }
static int vsa(void *data, int t) { return sa(data, t, 0); }
static void visual(void *data, int c, int bits, int t) {
    (void)t;
    if (!get(&stress)) return;
    CHECK(data && c == get(&channels) && bits == 16);
    /* Winamp sees a fixed 576-frame block. DSP will supply the actual length. */
    const short *pcm = (const short *)data;
    int end = VIS_FRAMES * c;
    while (end && !pcm[end - 1]) --end;
    if (end > visual_end) visual_end = end;
    ++visual_calls;
}
static void info(int a, int b, int c, int d) { ignore_pair(a, b); ignore_pair(c, d); }
static int dsp_active(void) { return get(&stress) != 0; }
static int dsp(short *p, int n, int b, int c, int hz) {
    CHECK(p && n > 0 && n <= VIS_FRAMES && b == 16);
    CHECK(c == get(&channels) && hz == get(&rate));
    CHECK(visual_calls == 2 && visual_end <= n * c);
    visual_calls = visual_end = 0;
    if (n < VIS_FRAMES) InterlockedIncrement(&tail_blocks);
    InterlockedExchangeAdd(&dsp_frames, n);
    return n;
}

static int open_sink(int hz, int ch, int bits, int size, int prebuffer) {
    ignore_pair(size, prebuffer);
    CHECK(hz > 0 && (ch == 1 || ch == 2) && bits == 16);
    InterlockedExchange(&rate, hz);
    InterlockedExchange(&channels, ch);
    InterlockedExchange(&cursor, 0);
    CHECK(!InterlockedExchange(&active, 1));
    return 0;
}
static void close_sink(void) { CHECK(InterlockedExchange(&active, 0)); }
static int capacity(void) {
    if (get(&paused) || get(&blocked)) return 0;
    return get(&stress) ? SINK_LIMIT : 65536;
}
static int playing(void) {
    return get(&stress) && InterlockedIncrement(&drain_polls) <= 3;
}
static int write_sink(char *buf, int bytes) {
    if (!bytes) return 0;
    LONG stride = 2 * get(&channels);
    CHECK(get(&active) && buf && bytes > 0 && stride > 0 && bytes % stride == 0);
    if (get(&stress)) {
        CHECK(bytes <= SINK_LIMIT);
        if (!InterlockedExchange(&refused, 1)) return 1;
        InterlockedExchange(&drain_polls, 0);
    }
    if (!get(&writes)) QueryPerformanceCounter(&first_write);
    if (gain_probe) {
        const short *samples = (const short *)buf;
        for (int i=0; i<bytes/2; ++i) {
            int magnitude = abs(samples[i]);
            if (magnitude > peak) peak = magnitude;
            checksum = checksum*33u + (WORD)samples[i];
        }
    } else if (get(&probe)) {
        for (int i = 0; i < bytes; ++i) checksum = checksum*33u + (BYTE)buf[i];
        if (!InterlockedDecrement(&probe)) InterlockedExchange(&blocked,1);
    }
    if (!get(&audible)) {
        for (int i = 0; i < bytes; ++i) {
            if (buf[i]) { InterlockedExchange(&audible, 1); break; }
        }
    }
    InterlockedExchangeAdd(&cursor, bytes / stride);
    InterlockedExchangeAdd(&frames, bytes / stride);
    InterlockedIncrement(&writes);
    return 0;
}
static int pause_sink(int pause) { return (int)InterlockedExchange(&paused, pause); }
static void flush_sink(int ms) {
    InterlockedExchange(&cursor, (LONG)((int64_t)ms * get(&rate) / 1000));
    InterlockedExchange(&seek_ms, ms);
}
static int sink_time(void) {
    int hz = get(&rate);
    return hz ? (int)((int64_t)get(&cursor) * 1000 / hz) : 0;
}
static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_USER + 2) {
        InterlockedIncrement(&eof_count);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static void pump(void) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
}
static void wait_for(volatile LONG *field, LONG minimum) {
    ULONGLONG until = GetTickCount64() + 60000;
    while (get(field) < minimum) {
        pump();
        CHECK(GetTickCount64() < until);
        Sleep(2);
    }
    pump();
}
static void reset(int hold) {
    CHECK(!get(&active));
    blocked = hold;
    stress = refused = drain_polls = dsp_frames = tail_blocks = 0;
    visual_calls = visual_end = 0;
    paused = writes = frames = audible = eof_count = cursor = 0;
    seek_ms = -1;
}

/* Exercise the real top-level window in this process. No screenshots on disk. */
static HWND keyboard_window(void) {
    HWND h = NULL;
    while ((h = FindWindowExW(NULL,h,L"MA2357.VoiceMonitor",NULL))) {
        DWORD pid;
        GetWindowThreadProcessId(h,&pid);
        if (pid == GetCurrentProcessId() && IsWindowVisible(h)) return h;
    }
    return NULL;
}
static DWORD fingerprint(HWND h) {
    RECT r;
    CHECK(GetClientRect(h,&r) && r.right > 0 && r.bottom > 0);
    HDC dc = CreateCompatibleDC(NULL);
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = r.right;
    bi.bmiHeader.biHeight = -r.bottom;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *pixels = NULL;
    HBITMAP bmp = CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,NULL,0);
    CHECK(dc && bmp && pixels);
    HGDIOBJ old = SelectObject(dc,bmp);
    CHECK(PrintWindow(h,dc,PW_CLIENTONLY|2));
    GdiFlush();
    DWORD result = 0;
    for (int i = 0; i < r.right*r.bottom; ++i)
        result = result*33u + (((DWORD *)pixels)[i]&0xffffff);
    SelectObject(dc,old);
    DeleteObject(bmp);
    DeleteDC(dc);
    CHECK(result);
    return result;
}
static void monitor_test(Input *in, const wchar_t *file) {
    reset(1);
    CHECK(!in->play(file));
    in->pause();
    HWND h = NULL;
    for (int i = 0; i < 500 && !(h = keyboard_window()); ++i) Sleep(10);
    CHECK(h && (GetWindowLongW(h,GWL_STYLE)&WS_THICKFRAME));
    CHECK((GetWindowLongW(h,GWL_EXSTYLE)&(WS_EX_TOOLWINDOW|WS_EX_APPWINDOW)) == WS_EX_APPWINDOW);
    Sleep(100);
    SendMessageW(h,WM_VSCROLL,SB_TOP,0);
    DWORD first = fingerprint(h);
    Sleep(100);
    CHECK(first == fingerprint(h) && !get(&writes));
    int target = in->length()/2;
    in->seek(target);
    wait_for(&seek_ms,target);
    SCROLLINFO si = {0};
    si.cbSize = sizeof si;
    si.fMask = SIF_ALL;
    for (int i = 0; i < 500; ++i) {
        Sleep(20);
        CHECK(GetScrollInfo(h,SB_VERT,&si));
        if (si.nPage && fingerprint(h) != first) break;
    }
    CHECK(si.nPage && si.nPage <= 16 && fingerprint(h) != first);
    SendMessageW(h,WM_VSCROLL,SB_BOTTOM,0);
    CHECK(GetScrollInfo(h,SB_VERT,&si) && si.nPos == si.nMax+1-(int)si.nPage);
    SendMessageW(h,WM_VSCROLL,SB_TOP,0);
    CHECK(GetScrollInfo(h,SB_VERT,&si) && !si.nPos);
    RECT box;
    CHECK(GetClientRect(h,&box));
    int scale = box.right/416;
    if (si.nMax >= (int)si.nPage) {
        SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(408*scale,32+22*scale));
        SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(408*scale,32+142*scale));
        SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(408*scale,32+142*scale));
        CHECK(GetScrollInfo(h,SB_VERT,&si) && si.nPos == si.nMax+1-(int)si.nPage);
        SendMessageW(h,WM_VSCROLL,SB_TOP,0);
    }
    /* Expand the first FM row, then close it. Non-FM rows do not expand. */
    LPARAM hit = MAKELPARAM(24*scale,32+20*scale);
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,hit);
    RECT expanded;
    CHECK(GetClientRect(h,&expanded));
    if (expanded.bottom > box.bottom) {
        CHECK(expanded.bottom == box.bottom+(get(&channels) == 1 ? 32 : 48)*scale);
        SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,hit);
        CHECK(GetClientRect(h,&expanded) && expanded.bottom == box.bottom);
    }
    InterlockedExchange(&seek_ms,-1);
    in->seek(0);
    wait_for(&seek_ms,0);
    Sleep(120);
    CHECK(in->paused() && !get(&writes) && fingerprint(h) == first);
    printf("PASS keyboard frozen, seek=%d and back, rows=%d visible=%u\n",
           target,si.nMax+1,si.nPage);
    in->resume();
    InterlockedExchange(&blocked,0);
    wait_for(&writes,1);
    in->stop();
    Sleep(120);
    CHECK(keyboard_window() == h);
    reset(1);
    CHECK(!in->play(file));
    Sleep(100);
    CHECK(keyboard_window() == h);
    in->stop();
    for (int i = 0; i < 200 && keyboard_window(); ++i) Sleep(10);
    CHECK(!keyboard_window());
    puts("PASS taskbar style, same visible window across stop/play, idle hide");
    in->quit();
    CHECK(!IsWindow(h));
}

/* Repeat the same 80 blocks through the real output callback. */
static DWORD probe_mix(Input *in, int start) {
    InterlockedExchange(&seek_ms,-1);
    in->seek(start);
    wait_for(&seek_ms,start);
    Sleep(350);
    checksum = 0;
    InterlockedExchange(&probe,80);
    InterlockedExchange(&blocked,0);
    wait_for(&blocked,1);
    return checksum;
}
static void mask_test(Input *in, const wchar_t *file, int start) {
    reset(1);
    CHECK(!in->play(file) && start >= 0 && in->length()-1200 >= start);
    HWND h = NULL;
    for (int i = 0; i < 500 && !(h = keyboard_window()); ++i) Sleep(10);
    CHECK(h);
    RECT r;
    CHECK(GetClientRect(h,&r));
    int scale = r.right/416;
    LPARAM row = MAKELPARAM(80*scale,32+20*scale), header = MAKELPARAM(5*scale,32+12*scale);
    DWORD normal = probe_mix(in,start);
    CHECK(normal);
    SendMessageW(h,WM_VSCROLL,SB_TOP,0);
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,row);
    DWORD muted = probe_mix(in,start);
    CHECK(muted && muted != normal);
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,header);
    DWORD solo = probe_mix(in,start);
    CHECK(solo && solo != normal && solo != muted);
    SendMessageW(h,WM_RBUTTONDOWN,MK_RBUTTON,row);
    CHECK(probe_mix(in,start) == normal);
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,header);
    CHECK(!probe_mix(in,start));
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,header);
    CHECK(probe_mix(in,start) == normal);
    printf("PASS PCM normal=%08lx mute=%08lx solo=%08lx reset, all silent, double inversion\n",
           normal,muted,solo);
    in->stop();
    in->quit();
}

int wmain(int argc, wchar_t **argv) {
    if (argc < 3 || argc > 4) {
        fputs("Usage: test_host <in_*.dll> <audible.mmf> [invalid.mmf | --bench | --gain | --cancel | --keyboard | --mask[=ms]]\n", stderr);
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(GetFileAttributesW(argv[2]) != INVALID_FILE_ATTRIBUTES);
    HMODULE dll = LoadLibraryW(argv[1]);
    if (!dll) fprintf(stderr, "LoadLibrary error %lu\n", GetLastError());
    CHECK(dll);
    union { FARPROC raw; Input *(*get_module)(void); } entry;
    entry.raw = GetProcAddress(dll, "winampGetInModule2");
    CHECK(entry.raw);
    Input *in = entry.get_module();
    CHECK(in && (in->version == 0x0f000100 || in->version == 0x0f000101));
    CHECK(in->description && in->extensions && (in->uses_output & 1));
    CHECK(in->init && in->quit && in->file_info && in->play && in->stop);
    CHECK(in->pause && in->resume && in->paused && in->length && in->time && in->seek);
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = window_proc;
    cls.lpszClassName = L"SilentWinampTestHost";
    cls.hInstance = GetModuleHandleW(NULL);
    CHECK(RegisterClassW(&cls));
    HWND hwnd = CreateWindowExW(0, cls.lpszClassName, L"", 0, 0, 0, 0, 0,
                                HWND_MESSAGE, NULL, cls.hInstance, NULL);
    CHECK(hwnd);
    Output out = {0x10, "Silent sink", 1, hwnd, cls.hInstance, NULL, NULL, noop, noop,
                  open_sink, close_sink, write_sink, capacity, playing, pause_sink,
                  ignore, ignore, flush_sink, sink_time, sink_time};
    in->window = hwnd;
    in->instance = dll;
    in->vis_init = ignore_pair;
    in->vis_quit = noop;
    in->sa_pcm = in->vsa_pcm = visual;
    in->sa_mode = zero;
    in->dsp_active = dsp_active;
    in->sa_add = sa;
    in->vsa_mode = mode;
    in->vsa_add = vsa;
    in->vsa_info = ignore_pair;
    in->dsp_process = dsp;
    in->set_info = info;
    in->out = &out;
    in->init();
    if (argc == 4 && !wcscmp(argv[3],L"--gain")) {
        DWORD previous = 0;
        LONG length = 0;
        LARGE_INTEGER start, freq;
        QueryPerformanceFrequency(&freq);
        gain_probe = 1;
        for (int pass=0; pass<2; ++pass) {
            reset(0);
            checksum = 0;
            peak = 0;
            QueryPerformanceCounter(&start);
            CHECK(!in->play(argv[2]));
            wait_for(&eof_count,1);
            CHECK(abs(sink_time()-in->length()) <= 2);
            in->stop();
            pump();
            CHECK(get(&audible) && peak <= 29000 && get(&rate)==48000 && get(&channels)==2);
            if (pass) CHECK(previous==checksum && length==get(&frames));
            previous = checksum;
            length = get(&frames);
            printf("gain pass=%d first_ms=%.2f frames=%ld peak=%d pcm=%08lx\n",pass+1,
                   1000.0*(first_write.QuadPart-start.QuadPart)/freq.QuadPart,length,peak,checksum);
        }
        in->quit();
        CHECK(FreeLibrary(dll) && DestroyWindow(hwnd));
        return 0;
    }
    int mask = argc == 4 && (!wcscmp(argv[3],L"--mask") || !wcsncmp(argv[3],L"--mask=",7));
    if (argc == 4 && (!wcscmp(argv[3], L"--keyboard") || mask)) {
        if (mask) mask_test(in,argv[2],argv[3][6] ? _wtoi(argv[3]+7) : 0);
        else monitor_test(in,argv[2]);
        CHECK(FreeLibrary(dll) && DestroyWindow(hwnd));
        return 0;
    }
    if (argc == 4 && (!wcscmp(argv[3], L"--bench") || !wcscmp(argv[3], L"--cancel"))) {
        int early = !wcscmp(argv[3], L"--cancel");
        LARGE_INTEGER start, freq, end;
        QueryPerformanceFrequency(&freq);
        reset(0);
        QueryPerformanceCounter(&start);
        CHECK(in->play(argv[2]) == 0);
        wait_for(&writes, 1);
        if (!early) wait_for(&eof_count, 1);
        int length = in->length();
        in->stop();
        QueryPerformanceCounter(&end);
        pump();
        CHECK(!get(&active) && get(&writes));
        if (!early) CHECK(get(&eof_count) == 1 && get(&audible) && abs(sink_time() - length) <= 2);
        printf("first_ms=%.3f wall_ms=%.3f frames=%ld rate=%ld channels=%ld nonzero=%ld\n",
               1000.0 * (first_write.QuadPart - start.QuadPart) / freq.QuadPart,
               1000.0 * (end.QuadPart - start.QuadPart) / freq.QuadPart,
               get(&frames), get(&rate), get(&channels), get(&audible));
        in->quit();
        CHECK(FreeLibrary(dll) && DestroyWindow(hwnd));
        return 0;
    }
    wchar_t title[2048] = {0};
    int ms = -1;
    in->file_info(argv[2], title, &ms);
    CHECK(title[0] && wmemchr(title, 0, 2048));
    printf("ABI=%08x extensions=%s title_chars=%zu metadata_ms=%d claims=%d\n",
           in->version, in->extensions, wcslen(title), ms, in->claims ? in->claims(argv[2]) : 0);

    /* Hold the sink so even short clips cannot finish before Pause/Seek. */
    reset(1);
    CHECK(in->play(argv[2]) == 0);
    wait_for(&active, 1);
    int length = in->length();
    CHECK(length > 0 && in->seekable);
    CHECK(ms <= 0 || abs(ms - length) <= 2);
    in->pause();
    CHECK(in->paused() && get(&paused));
    Sleep(30);
    CHECK(!get(&writes));
    in->resume();
    CHECK(!in->paused() && !get(&paused));
    int target = length / 2;
    in->seek(target);
    InterlockedExchange(&blocked, 0);
    wait_for(&seek_ms, target > 0 ? 1 : 0);
    CHECK(labs(get(&seek_ms) - target) <= 2);
    wait_for(&writes, 1);
    CHECK(in->time() >= target - 2);
    in->stop();
    CHECK(!get(&active));
    pump();
    printf("PASS pause, resume, seek=%ld ms and stop\n", get(&seek_ms));

    /* Force short writes, one retry and a delayed drain. Each frame enters DSP once. */
    reset(0);
    InterlockedExchange(&stress, 1);
    CHECK(in->play(argv[2]) == 0);
    wait_for(&eof_count, 1);
    length = in->length(); /* MA5 can extend the tail after the initial header. */
    in->stop();
    pump();
    CHECK(get(&eof_count) == 1 && !get(&active) && get(&audible));
    CHECK(get(&refused) && get(&drain_polls) >= 4);
    CHECK(get(&dsp_frames) == get(&frames) && !visual_calls);
    CHECK(get(&frames) % VIS_FRAMES == 0 || get(&tail_blocks) > 0);
    CHECK(abs(sink_time() - length) <= 2);
    printf("PASS EOF writes=%ld frames=%ld rate=%ld channels=%ld ms=%d nonzero=1\n",
           get(&writes), get(&frames), get(&rate), get(&channels), sink_time());
    printf("PASS retry=1 dsp_frames=%ld drain_polls=%ld padded_blocks=%ld\n",
           get(&dsp_frames), get(&drain_polls), get(&tail_blocks));
    reset(0);
    const wchar_t *bad = argc == 4 ? argv[3] : L"?:\\invalid_winamp_test.mmf";
    if (in->play(bad) == 0) {
        wait_for(&eof_count, 1);
        in->stop();
    }
    CHECK(!get(&active) && !get(&writes));
    in->quit();
    CHECK(FreeLibrary(dll));
    CHECK(DestroyWindow(hwnd));
    puts("PASS invalid input and unload");
    return 0;
}
