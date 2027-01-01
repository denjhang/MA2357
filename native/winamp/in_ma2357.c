/* Winamp 2 Unicode input ABI, hosted by XMPlay 4 (Win32).
   Layout reference: https://github.com/vgmrips/vgmplay-legacy/tree/master/in_vgm/Winamp */
#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <process.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include <strsafe.h>
#include <objbase.h>
#include "voices.h"
#include "transport.h"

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

_Static_assert(sizeof(void *) == 4 && offsetof(Input, out) == 148, "Win32 input ABI");
_Static_assert(offsetof(Output, open) == 36, "Win32 output ABI");

enum { BLOCK = 576, MAX_INPUT = 16 << 20, MAX_PCM = 48000 * 4 * 3600 + 44 };
typedef struct {
    HANDLE job, process, source;
    Transfer *pcm;
    UINT percent;
    BOOL enhance;
    ULONGLONG deadline;
    DWORD available;
    int model, rate, channels, offset, ms;
    DWORD frames;
} Audio;

static Input module;
static HINSTANCE self;
static WCHAR home[MAX_PATH], ini[MAX_PATH];
static SRWLOCK metadata_lock = SRWLOCK_INIT;
static WCHAR active_name[32768];
static int active_duration = -1;
static Audio track;
/* The original WAV and keyboard timeline stay live during an audition.
   Only the feed thread owns the two optional replacement WAVs. */
typedef struct { DWORD bits[4]; BOOL logical; } Mask;
static BOOL mask_empty(const Mask *m) {
    return !(m->bits[0]|m->bits[1]|m->bits[2]|m->bits[3]);
}
static Mask requested;
static volatile LONG request_id, applied_id, failed_id;
static void request_mask_locked(Mask mask) {
    if (!memcmp(&requested,&mask,sizeof mask) && failed_id != request_id) return;
    requested = mask;
    InterlockedIncrement(&request_id);
}
static HANDLE thread, cancel;
static volatile LONG pause_flag, pending_seek, position;
static volatile LONG keyboard_enabled, display_ms;
static void keyboard_start(BOOL playing, BOOL recall);
static void keyboard_stop(void);
static void keyboard_opening(BOOL opening);
static void keyboard_quit(void);
static int elapsed(void);
static int length(void);
static const WCHAR *const labels[] = {L"自动识别  Auto", L"MA-1", L"MA-2", L"MA-3",
    NULL, L"MA-5", NULL, L"MA-7  预览 / Preview"};

static LONG value(volatile LONG *v) { return InterlockedCompareExchange(v, 0, 0); }
static int settings(void) {
    UINT id = GetPrivateProfileIntW(L"SMAF", L"Model", 0, ini);
    return id < ARRAYSIZE(labels) && labels[id] ? (int)id : 0;
}
static UINT pcm_percent(void) {
    UINT value = GetPrivateProfileIntW(L"SMAF", L"PCMPercent", 50, ini);
    return value <= 100 ? value : 50;
}
static BOOL ma5_enhance(void) {
    return GetPrivateProfileIntW(L"SMAF",L"MA5Enhance",1,ini) != 0;
}

/* Optional diagnostics for host integration tests. Never log song names or samples. */
static void log_event(const char *event, const Audio *a) {
    WCHAR path[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"MA2357_WINAMP_LOG", path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    HANDLE f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    char line[144];
    int used = sprintf_s(line, sizeof line, "%s model=%d rate=%d channels=%d frames=%lu\r\n",
                         event, a->model, a->rate, a->channels, a->frames);
    if (used > 0) WriteFile(f, line, (DWORD)used, &n, NULL);
    CloseHandle(f);
}

static void init(void) {
    WCHAR path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    WCHAR *base = wcsrchr(path, L'\\');
    if (!base) return;
    *base = 0;
    if (FAILED(StringCchPrintfW(home, MAX_PATH, L"%s\\MA2357", path)) ||
        FAILED(StringCchPrintfW(ini, MAX_PATH, L"%s\\in_ma2357.ini", path))) {
        home[0] = 0;
        return;
    }
    InterlockedExchange(&keyboard_enabled, GetPrivateProfileIntW(L"SMAF", L"Keyboard", 1, ini) != 0);
    log_event("init", &track);
}

static BOOL keyboard_set(int enabled) {
    AcquireSRWLockExclusive(&metadata_lock);
    InterlockedExchange(&keyboard_enabled, enabled);
    if (!enabled) request_mask_locked((Mask){0});
    ReleaseSRWLockExclusive(&metadata_lock);
    return WritePrivateProfileStringW(L"SMAF", L"Keyboard", enabled ? L"1" : L"0", ini);
}
static void about(HWND owner) {
    MessageBoxW(owner, L"MA2357 · SMAF / MMF   1.2\r\n"
                L"MA-1  /  MA-2  /  MA-3  /  MA-5  /  MA-7 (预览)\r\n\r\n"
                L"在配置菜单中切换音源或调节混合曲的 PCM 音量，重新打开曲目后生效。\r\n"
                L"键盘监视器可随时开关。MA-7 部分事件尚未实现。", L"MA2357", MB_OK | MB_ICONINFORMATION);
}
static void show_keyboard(HWND owner) {
    if (!value(&keyboard_enabled) && !keyboard_set(1))
        MessageBoxW(owner,L"本次已打开。无法写入插件配置。",L"MA2357",MB_ICONWARNING);
    keyboard_start(FALSE,TRUE);
}
static void configure(HWND owner) {
    /* XMPlay routes both list activation and the Config button here.
       The list keeps keyboard focus only in the first case. */
    WCHAR cls[64];
    HWND focus = GetFocus();
    if (focus && GetClassNameW(focus,cls,ARRAYSIZE(cls)) && !_wcsicmp(cls,L"SysListView32")) {
        show_keyboard(owner);
        return;
    }
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    POINT pt;
    GetCursorPos(&pt);
    int current = settings();
    AppendMenuW(menu,MF_STRING,301,L"显示 / 找回 SMAF Keyboard");
    AppendMenuW(menu, MF_STRING | (value(&keyboard_enabled) ? MF_CHECKED : 0),
                300, L"播放时显示键盘监视器  SMAF Keyboard");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    for (int i = 0; i < (int)ARRAYSIZE(labels); ++i)
        if (labels[i]) AppendMenuW(menu, MF_STRING | (i == current ? MF_CHECKED : 0),
                                   (UINT_PTR)i + 1, labels[i]);
    HMENU levels = CreatePopupMenu();
    if (levels) {
        UINT percent = pcm_percent();
        WCHAR label[64];
        static const UINT choices[] = {0, 25, 35, 50, 65, 75, 85, 100};
        for (unsigned i = 0; i < ARRAYSIZE(choices); ++i) {
            StringCchPrintfW(label, ARRAYSIZE(label), L"%u%%%s", choices[i],
                             choices[i] == 50 ? L"  默认" : L"");
            AppendMenuW(levels, MF_STRING | (choices[i] == percent ? MF_CHECKED : 0),
                        100u + choices[i], label);
        }
        StringCchPrintfW(label, ARRAYSIZE(label), L"MA2/3 混合曲 PCM 音量  %u%%", percent);
        AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
        if (!AppendMenuW(menu, MF_POPUP, (UINT_PTR)levels, label)) DestroyMenu(levels);
    }
    BOOL enhance = ma5_enhance();
    AppendMenuW(menu, MF_STRING | (enhance ? MF_CHECKED : 0), 302,
                L"MA5 自动增益与高质量重采样（重新打开曲目生效）");
    int id = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y,
                                 0, owner ? owner : module.window, NULL);
    DestroyMenu(menu);
    if (id == 302) {
        if (!WritePrivateProfileStringW(L"SMAF",L"MA5Enhance",enhance ? L"0" : L"1",ini))
            MessageBoxW(owner,L"无法保存 MA5 音质设置。",L"MA2357",MB_ICONWARNING);
        return;
    }
    if (id == 301) {
        show_keyboard(owner);
        return;
    }
    if (id == 300) {
        if (!keyboard_set(!value(&keyboard_enabled)))
            MessageBoxW(owner, L"本次已切换。无法写入插件配置。", L"MA2357", MB_ICONWARNING);
        keyboard_start(FALSE,value(&keyboard_enabled) != 0);
        return;
    }
    if ((id > 0 && id <= (int)ARRAYSIZE(labels)) || (id >= 100 && id <= 200)) {
        WCHAR num[8];
        StringCchPrintfW(num, ARRAYSIZE(num), L"%d", id >= 100 ? id - 100 : id - 1);
        if (!WritePrivateProfileStringW(L"SMAF", id >= 100 ? L"PCMPercent" : L"Model", num, ini))
            MessageBoxW(owner, L"无法保存音源设置。请检查插件目录写入权限。", L"MA2357", MB_ICONWARNING);
    }
}

static DWORD be32(const BYTE *p) {
    return ((DWORD)p[0] << 24) | ((DWORD)p[1] << 16) | ((DWORD)p[2] << 8) | p[3];
}
static BOOL read_at(HANDLE f, DWORD offset, void *data, DWORD count) {
    DWORD n;
    LARGE_INTEGER pos;
    pos.QuadPart = offset;
    return SetFilePointerEx(f, pos, NULL, FILE_BEGIN) && ReadFile(f, data, count, &n, NULL) && n == count;
}
static int detect(HANDLE in) {
    LARGE_INTEGER size;
    BYTE b[10];
    if (!GetFileSizeEx(in, &size) || size.QuadPart < 18 || size.QuadPart > MAX_INPUT ||
        !read_at(in, 0, b, 8) || memcmp(b, "MMMD", 4)) return 0;
    DWORD bytes = size.LowPart;
    int content = -1, cls = 0, plain = 0, numbered = 0, mobile = 0, pro = 0;
    for (DWORD pos = 8, i = 0; pos + 10 <= bytes && i < 4096; ++i) {
        if (!read_at(in, pos, b, 10)) return 0;
        DWORD len = be32(b + 4);
        if (len > bytes - pos - 8) break;
        if (!memcmp(b, "CNTI", 4) && len >= 2) {
            cls = b[8]; content = b[9];
        } else if (!memcmp(b, "MTR", 3) && len >= 2) {
            if (b[8] == 3 || b[3] == 7) return 7;
            if (b[3] == 6) pro = 1;
            else if (b[3] == 5 || b[8] == 2 || b[8] == 1) mobile = 1;
            else if (!b[3] && !b[8] && !b[9]) plain = 1;
            else numbered = 1;
        } else if (!memcmp(b, "ATR", 3)) numbered = 1;
        pos += 8 + len;
    }
    if (content < 0) return 0;
    if (content == 0xf0) return 2;
    if (pro || (content >= 0x30 && (content & 15) >= 4)) return 5;
    if (mobile || cls) return 3;
    if (plain && !numbered) return 1;
    return 2;
}

/* Only an input handle, an anonymous section and NUL are inherited. */
static int run_decoder(HANDLE input, int model, ULONGLONG deadline, Audio *a, const Mask *mask) {
    WCHAR exe[MAX_PATH], cmd[96];
    const WCHAR *helper = model <= 3 ? L"ma123.exe" : L"ma57.exe";
    if (FAILED(StringCchPrintfW(exe, MAX_PATH, L"%s\\%s", home, helper))) return -1;
    if (model <= 3) StringCchPrintfW(cmd, ARRAYSIZE(cmd), L"ma123.exe --live %d %u", model, a->percent);
    else StringCchPrintfW(cmd, ARRAYSIZE(cmd), L"ma57.exe %d%s", model,
                          model == 5 && a->enhance ? L" --wide" : L"");
    LARGE_INTEGER zero = {0};
    if (!SetFilePointerEx(input,zero,NULL,FILE_BEGIN)) return -1;
    a->pcm = ram_create();
    if (!a->pcm) return -1;
    STARTUPINFOEXW si = {0};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.StartupInfo.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION p = {0};
    HANDLE job = CreateJobObjectW(NULL, NULL);
    HANDLE pass[3] = {0};
    HANDLE process = GetCurrentProcess();
    DWORD code = (DWORD)-1;
    SIZE_T sz = 0;
    BOOL ready = FALSE;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                               JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.ProcessMemoryLimit = 384u * 1024 * 1024;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits))
        goto done;
    if (!DuplicateHandle(process, input, process, &pass[0], 0, TRUE, DUPLICATE_SAME_ACCESS) ||
        !DuplicateHandle(process, a->pcm->section, process, &pass[1], 0, TRUE, DUPLICATE_SAME_ACCESS)) goto done;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    pass[2] = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, NULL);
    if (pass[2] == INVALID_HANDLE_VALUE) goto done;
    if (mask) {
        WCHAR args[48];
        StringCchPrintfW(args,ARRAYSIZE(args),L" %lu %lu %lu %lu",
                         mask->bits[0],mask->bits[1],mask->bits[2],
                         mask->bits[3] | (mask->logical ? KB_MIDI_MASK : 0));
        StringCchCatW(cmd,ARRAYSIZE(cmd),args);
    }
    WCHAR arg[24];
    StringCchPrintfW(arg,ARRAYSIZE(arg),L" --ram %lu",HandleToULong(pass[1]));
    if (FAILED(StringCchCatW(cmd,ARRAYSIZE(cmd),arg))) goto done;
    si.StartupInfo.hStdInput = pass[0];
    si.StartupInfo.hStdOutput = pass[2];
    si.StartupInfo.hStdError = pass[2];
    InitializeProcThreadAttributeList(NULL, 1, 0, &sz);
    si.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, sz);
    if (!si.lpAttributeList || !(ready = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &sz)) ||
        !UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   pass, sizeof pass, NULL, NULL)) goto done;
    if (!CreateProcessW(exe, cmd, NULL, NULL, TRUE,
        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED,
        NULL, home, &si.StartupInfo, &p)) goto done;
    if (!AssignProcessToJobObject(job, p.hProcess) || ResumeThread(p.hThread) == (DWORD)-1) {
        TerminateProcess(p.hProcess, 1);
        goto done;
    }
    a->process = p.hProcess;
    a->job = job;
    a->deadline = deadline;
    p.hProcess = job = NULL;
    code = 0;
done:
    if (ready) DeleteProcThreadAttributeList(si.lpAttributeList);
    if (si.lpAttributeList) HeapFree(GetProcessHeap(), 0, si.lpAttributeList);
    for (int i = 0; i < 3; ++i)
        if (pass[i] && pass[i] != INVALID_HANDLE_VALUE) CloseHandle(pass[i]);
    if (job) CloseHandle(job);
    if (p.hThread) CloseHandle(p.hThread);
    if (p.hProcess) CloseHandle(p.hProcess);
    return (int)code;
}

static void reap(Audio *a) {
    if (a->job) CloseHandle(a->job); /* kill-on-close on cancellation */
    if (a->process) CloseHandle(a->process);
    a->job = a->process = NULL;
}

static void release_audio(Audio *a) {
    reap(a);
    if (a->source) CloseHandle(a->source);
    a->source = NULL;
    ram_free(a->pcm);
    a->pcm = NULL;
}

/* Only the worker updates stream lengths. MA5 can revise its tail at EOF. */
static int update_audio(Audio *a, DWORD wait) {
    if (!a->process) return 1;
    DWORD state = WaitForSingleObject(a->process, wait);
    BOOL finished = state == WAIT_OBJECT_0;
    if (!finished && (state != WAIT_TIMEOUT || GetTickCount64() >= a->deadline)) return -1;
    if (finished) {
        DWORD rc;
        if (!GetExitCodeProcess(a->process, &rc) || (rc != 0 && !(a->model <= 3 && rc == 3)))
            return -1;
    }
    LARGE_INTEGER size;
    size.QuadPart = ram_length(a->pcm,RAM_AUDIO);
    if (a->enhance) {
        if (size.QuadPart <= 16) return finished ? -1 : 0;
        if (size.QuadPart > 2LL*MAX_PCM) return -1;
        a->available = (size.LowPart-16)/8;
        if (!a->frames || finished) {
            DWORD h[4];
            if (!ram_read(a->pcm,RAM_AUDIO,0,h,sizeof h) || memcmp(h,"MA5W",4) ||
                !h[1] || h[1] > 48000u*3600) return -1;
            a->frames = h[1];
            a->ms = (int)((a->frames+24)/48);
            if (finished) {
                if (size.LowPart != 16+8*h[1] || !h[2] || h[2] > (2u<<24)) return -1;
                if (!a->pcm->header->bins) return -1;
                if (a == &track) {
                    AcquireSRWLockExclusive(&metadata_lock);
                    active_duration = a->ms;
                    ReleaseSRWLockExclusive(&metadata_lock);
                }
            }
        }
        if (finished) reap(a);
        return finished ? 1 : 0;
    }
    if (size.QuadPart > MAX_PCM) return -1;
    if (size.QuadPart <= 44) return finished ? -1 : 0;
    DWORD stride = 2 * a->channels;
    DWORD bytes = size.LowPart - 44;
    a->available = bytes / stride;
    if (!a->frames || finished) {
        BYTE h[44];
        DWORD rate, data;
        if (!ram_read(a->pcm,RAM_AUDIO, 0, h, 44)) return -1;
        CopyMemory(&rate, h+24, 4);
        CopyMemory(&data, h+40, 4);
        if (memcmp(h, "RIFF", 4) || memcmp(h+8, "WAVEfmt ", 8) || memcmp(h+36, "data", 4)
            || h[20] != 1 || h[22] != a->channels || rate != (DWORD)a->rate || h[34] != 16
            || h[32] != stride || data > MAX_PCM - 44 || data % stride) return -1;
        if (!data) return finished ? -1 : 0;
        if (finished && (bytes != data || (a->model != 5 && a->frames && a->frames != data / stride)))
            return -1;
        a->frames = data / stride;
        a->ms = (int)(((uint64_t)a->frames * 1000 + a->rate / 2) / a->rate);
        if (a == &track) {
            AcquireSRWLockExclusive(&metadata_lock);
            active_duration = a->ms;
            ReleaseSRWLockExclusive(&metadata_lock);
        }
    }
    if (finished) reap(a);
    return finished ? 1 : 0;
}

static BOOL render(const WCHAR *name, Audio *a) {
    if (!home[0] || !name || !*name) return FALSE;
    HANDLE in = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (in == INVALID_HANDLE_VALUE) return FALSE;
    int model = detect(in);
    if (!model) { CloseHandle(in); return FALSE; }
    int forced = settings();
    int plans[][5] = {{0}, {1,2,3,5}, {2,3,5}, {3,5,2}, {0}, {5,3,2}, {0}, {7}};
    int one[] = {forced,0};
    const int *plan = forced ? one : plans[model];
    ULONGLONG deadline = GetTickCount64() + 60000;
    while (*plan && GetTickCount64() < deadline) {
        int m = *plan++;
        *a = (Audio){.model=m, .channels=m == 1 ? 1 : 2, .rate=m == 2 ? 44100 : 48000, .offset=44};
        a->percent = pcm_percent();
        a->enhance = m == 5 && ma5_enhance();
        int rc = run_decoder(in,m,deadline,a,NULL);
        DWORD checked = 0;
        BOOL audible = FALSE;
        while (rc == 0) {
            rc = update_audio(a, 3);
            if (rc < 0) break;
            /* Preserve model fallback for rejected or fully silent early scores. */
            if (!audible && m <= 3) {
                BYTE data[8192];
                DWORD ready = a->available * a->channels * 2;
                while (checked < ready && !audible) {
                    DWORD n = ready - checked;
                    if (n > sizeof data) n = sizeof data;
                    if (!ram_read(a->pcm,RAM_AUDIO, 44 + checked, data, n)) { rc = -1; break; }
                    checked += n;
                    for (DWORD i = 0; i < n; ++i)
                        if (data[i]) { audible = TRUE; break; }
                }
                if (rc < 0) break;
            }
            if (rc == 1 || (a->frames && (audible || m >= 5) && a->available >= (DWORD)a->rate / 10)) {
                a->source = in;
                return TRUE;
            }
        }
        release_audio(a);
    }
    CloseHandle(in);
    return FALSE;
}

static void file_info(const WCHAR *file, WCHAR *title, int *milliseconds) {
    AcquireSRWLockShared(&metadata_lock);
    if (!file || !*file) file = active_name;
    if (milliseconds) *milliseconds = !_wcsicmp(file, active_name) ? active_duration : -1;
    if (title) {
        const WCHAR *base = file;
        for (const WCHAR *s = file; *s; ++s) if (*s == L'\\' || *s == L'/') base = s + 1;
        StringCchCopyW(title, 260, *base ? base : L"SMAF");
        WCHAR *ext = wcsrchr(title, L'.');
        if (ext && ext != title) *ext = 0;
    }
    ReleaseSRWLockShared(&metadata_lock);
}

static int info_box(const WCHAR *file, HWND owner) {
    WCHAR name[260], text[600];
    int ms;
    file_info(file, name, &ms);
    if (ms > 0 && track.model) {
        StringCchPrintfW(text, ARRAYSIZE(text), L"%s\r\n%s  ·  %d Hz  ·  16 bit  ·  %d ch\r\n"
                         L"%d:%02d.%03d", name, labels[track.model], track.rate, track.channels,
                         ms / 60000, (ms / 1000) % 60, ms % 1000);
    } else {
        StringCchPrintfW(text, ARRAYSIZE(text), L"%s\r\nSMAF  ·  %s", name, labels[settings()]);
    }
    MessageBoxW(owner, text, L"MA2357", MB_OK | MB_ICONINFORMATION);
    return 1;
}

static int claims(const WCHAR *file) {
    /* Local extensions are registered below. Do not claim URLs or unrelated files. */
    (void)file;
    return 0;
}
/* Sample the host clock on the output thread, including backpressure and drain.
   The window never calls a host function or touches the WAV reader. */
static void keyboard_clock(ULONGLONG *next) {
    ULONGLONG now = GetTickCount64();
    if (now < *next || value(&pause_flag)) return;
    *next = now + 10;
    InterlockedExchange(&display_ms, elapsed());
}
typedef struct {
    LONG seen;
    BOOL silent;
    Audio current, next;
} Audition;

static BOOL begin_audition(Audio *a, const Mask *mask) {
    HANDLE input = ReOpenFile(track.source,GENERIC_READ,
                              FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0);
    if (input == INVALID_HANDLE_VALUE) return FALSE;
    *a = (Audio){.model=track.model,.channels=track.channels,.rate=track.rate,
                 .offset=44,.percent=track.percent,.enhance=track.enhance};
    BOOL ok = !run_decoder(input,a->model,GetTickCount64()+60000,a,mask);
    CloseHandle(input);
    return ok;
}
/* Keep playing the previous mix until a full block at the same location
   is available. A superseded request never waits for its worker to finish. */
static void poll_audition(Audition *a, DWORD cursor) {
    if (value(&request_id) != a->seen) {
        AcquireSRWLockShared(&metadata_lock);
        Mask mask = requested;
        a->seen = value(&request_id);
        ReleaseSRWLockShared(&metadata_lock);
        release_audio(&a->next);
        BOOL all = mask.logical ? (mask.bits[0] == MAXDWORD && mask.bits[1] == (1u << (KB_PARTS-32))-1) :
                   mask.bits[0] == MAXDWORD && mask.bits[1] == MAXDWORD &&
                   mask.bits[2] == MAXDWORD && mask.bits[3] == (1u << (KB_MAX-96))-1;
        if (all || mask_empty(&mask)) {
            a->silent = all;
            release_audio(&a->current);
            InterlockedExchange(&applied_id,a->seen);
            return;
        }
        if (!begin_audition(&a->next,&mask)) goto fail;
    }
    if (a->next.pcm) {
        int state = update_audio(&a->next,0);
        if (state < 0 || (state && !track.process && a->next.frames != track.frames)) goto fail;
        if (a->next.available >= min(track.frames,cursor+BLOCK) && value(&request_id) == a->seen) {
            release_audio(&a->current);
            a->current = a->next;
            a->silent = FALSE;
            ZeroMemory(&a->next,sizeof a->next);
            InterlockedExchange(&applied_id,a->seen);
            log_event("mask",&track);
        }
    }
    if (a->current.process && update_audio(&a->current,0) < 0) goto fail;
    return;
fail:
    a->silent = FALSE;
    release_audio(&a->next);
    release_audio(&a->current);
    InterlockedExchange(&failed_id,a->seen);
    log_event("mask_error",&track);
}

/* Gain nodes are 100 ms apart. Start after three measured bins, then
   widen the preview up to ten seconds. A time-based curve makes seeks,
   fast sinks and replay independent of CPU speed and output buffer size. */
static unsigned preview_bins(unsigned node) {
    return node ? min(4*node-1,node+100) : 1;
}
static unsigned ready_bins(const Audio *a) {
    return (unsigned)InterlockedCompareExchange(&a->pcm->header->bins,0,0);
}
static DWORD gain_node(const Audio *a, unsigned node, unsigned ready) {
    const DWORD *g = a->pcm->header->gains;
    DWORD sum = 0;
    for (unsigned i=0; i<3; ++i) {
        unsigned n = preview_bins(node>i ? node-i : 0);
        /* Every node used for an interval includes that interval's peak. */
        n = min(ready,max(node+1,n));
        sum += g[n-1];
    }
    return sum/3;
}
static DWORD interpolate_gain(DWORD from, DWORD to, DWORD phase) {
    return (DWORD)(((int64_t)from*(4800-phase)+(int64_t)to*phase)/4800);
}
static LONG visible_gain(const Audio *a, int ms) {
    if (!a->enhance) return -1;
    unsigned ready = ready_bins(a);
    if (!ready) return 0;
    unsigned node = (unsigned)ms/100;
    return (LONG)interpolate_gain(gain_node(a,node,ready),gain_node(a,node+1,ready),
                                  (unsigned)ms%100*48);
}
static BOOL read_mix(Audio *a, DWORD cursor, DWORD count, short *buf) {
    if (!a->enhance) {
        DWORD stride = 2*a->channels;
        return ram_read(a->pcm,RAM_AUDIO,a->offset+cursor*stride,buf,count*stride);
    }
    int32_t wide[2*BLOCK];
    unsigned ready = ready_bins(&track);
    if (!ready || !ram_read(a->pcm,RAM_AUDIO,16+cursor*8,wide,count*8)) return FALSE;
    for (DWORD i=0; i<count;) {
        DWORD node=(cursor+i)/4800, phase=(cursor+i)%4800;
        DWORD from=gain_node(&track,node,ready), to=gain_node(&track,node+1,ready);
        for (; i<count && phase<4800; ++i,++phase) {
            DWORD gain = interpolate_gain(from,to,phase);
            for (DWORD j=2*i; j<2*i+2; ++j) {
                int64_t x = ((int64_t)wide[j]*gain + (1<<23)) >> 24;
                buf[j] = (short)max(-32767,min(32767,x));
            }
        }
    }
    return TRUE;
}
static unsigned __stdcall feed(void *unused) {
    (void)unused;
    Output *out = module.out;
    short buf[BLOCK * 2 * 2];
    DWORD cursor = 0;
    const DWORD stride = 2 * track.channels;
    const int rate = track.rate;
    const int ch = track.channels;
    BOOL drained = FALSE;
    Audition audition = {0};
    ULONGLONG next = 0;
    while (WaitForSingleObject(cancel, 0) == WAIT_TIMEOUT) {
        LONG target = InterlockedExchange(&pending_seek, -1);
        if (target >= 0) {
            cursor = target >= track.ms ? track.frames : (DWORD)((uint64_t)target * rate / 1000);
            drained = FALSE;
            InterlockedExchange(&position, target);
            if (out->flush) out->flush(target);
            InterlockedExchange(&display_ms, target);
            next = 0;
        }
        keyboard_clock(&next);
        if (track.process) {
            BOOL need = (track.enhance && ready_bins(&track)<preview_bins((cursor+BLOCK-1)/4800+1)) ||
                        cursor >= track.available ||
                        track.available - cursor < BLOCK || cursor >= track.frames;
            if (update_audio(&track, need ? 4 : 0) < 0) {
                log_event("decoder_error", &track);
                reap(&track);
                break;
            }
            if (cursor > track.frames) cursor = track.frames;
            if (need && track.process) continue;
        }
        poll_audition(&audition,cursor);
        if (value(&pause_flag)) { WaitForSingleObject(cancel, 10); continue; }
        if (cursor == track.frames) {
            if (!drained) {
                /* Signal the final short block to Winamp output drivers. */
                out->write(NULL, 0);
                drained = TRUE;
            }
            if (out->playing && out->playing()) { WaitForSingleObject(cancel, 8); continue; }
            break;
        }
        int dsp = module.dsp_active && module.dsp_process && module.dsp_active();
        DWORD count = track.frames - cursor;
        if (count > BLOCK) count = BLOCK;
        int room = out->capacity();
        if (room < (int)stride) {
            WaitForSingleObject(cancel, 5);
            continue;
        }
        Audio *mix = &audition.current;
        if (mix->pcm && mix->available < cursor+count) {
            if (mix->process) { WaitForSingleObject(cancel,3); continue; }
            release_audio(mix);
            InterlockedExchange(&failed_id,audition.seen);
        }
        if (audition.silent) ZeroMemory(buf,count*stride);
        else if (!read_mix(mix->pcm ? mix : &track,cursor,count,buf)) break;
        /* The spectrum callbacks always consume 576 frames, including on the last call. */
        if (count < BLOCK) ZeroMemory(buf + count * ch, (BLOCK - count) * stride);
        int time = (int)((uint64_t)cursor * 1000 / rate);
        if (module.sa_pcm) module.sa_pcm(buf, ch, 16, time);
        if (module.vsa_pcm) module.vsa_pcm(buf, ch, 16, time);
        int sent = dsp ? module.dsp_process(buf, (int)count, 16, ch, rate) : (int)count;
        if (sent < 0 || sent > (int)count * 2) break;
        /* Keep processed audio across short writes. A retry must not advance DSP state. */
        int done = 0;
        while (done < sent && value(&pending_seek) < 0) {
            if (WaitForSingleObject(cancel, 0) != WAIT_TIMEOUT) goto finished;
            keyboard_clock(&next);
            int available = value(&pause_flag) ? 0 : out->capacity() / (int)stride;
            int n = sent - done;
            if (n > available) n = available;
            if (n <= 0 || out->write((char *)(buf + done * ch), n * (int)stride)) {
                WaitForSingleObject(cancel, 5);
                continue;
            }
            done += n;
            DWORD played = cursor + (DWORD)(((uint64_t)count * done) / sent);
            InterlockedExchange(&position, (LONG)((uint64_t)played * 1000 / rate));
        }
        if (done < sent) continue;
        cursor += count;
        InterlockedExchange(&position, (LONG)((uint64_t)cursor * 1000 / rate));
    }
finished:
    release_audio(&audition.next);
    release_audio(&audition.current);
    if (WaitForSingleObject(cancel, 0) == WAIT_TIMEOUT) {
        log_event(cursor == track.frames ? "eof" : "read_error", &track);
        PostMessageW(module.window, WM_USER + 2, 0, 0);
        /* XMPlay can acknowledge the final write almost a second before
           the device drains. Keep the clock alive until Stop joins us.
           No further writes, DSP calls or EOF notifications. */
        if (cursor == track.frames && out->output_time && out->written_time)
            while (WaitForSingleObject(cancel, 10) == WAIT_TIMEOUT)
                keyboard_clock(&next);
    }
    return 0;
}

static void stop(void) {
    if (!track.pcm) return;
    keyboard_stop();
    if (thread) {
        SetEvent(cancel);
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
        thread = NULL;
    }
    if (cancel) { CloseHandle(cancel); cancel = NULL; }
    module.out->close();
    if (module.vis_quit) module.vis_quit();
    release_audio(&track);
    log_event("stop", &track);
    AcquireSRWLockExclusive(&metadata_lock);
    active_name[0] = 0;
    active_duration = -1;
    ZeroMemory(&track, sizeof track);
    ReleaseSRWLockExclusive(&metadata_lock);
    InterlockedExchange(&pause_flag, 0);
    InterlockedExchange(&position, 0);
    InterlockedExchange(&display_ms, 0);
}
static int play(const WCHAR *file) {
    stop();
    keyboard_opening(TRUE);
    Output *o = module.out;
    Audio a = {0};
    if (!o || !o->open || !o->write || !o->close || !o->capacity || !render(file, &a)) {
        keyboard_opening(FALSE);
        log_event("reject", &a);
        return 1;
    }
    int lag = o->open(a.rate, a.channels, 16, -1, -1);
    if (lag < 0) {
        keyboard_opening(FALSE);
        release_audio(&a);
        log_event("open_error", &a);
        return 1;
    }
    AcquireSRWLockExclusive(&metadata_lock);
    track = a;
    requested = (Mask){0};
    request_id = applied_id = 0;
    failed_id = -1;
    StringCchCopyW(active_name, ARRAYSIZE(active_name), file);
    active_duration = a.ms;
    ReleaseSRWLockExclusive(&metadata_lock);
    if (module.set_info) module.set_info(a.rate * 16 * a.channels / 1000, (a.rate + 500) / 1000, a.channels, 1);
    if (module.vis_init) module.vis_init(lag, a.rate);
    if (module.vsa_info) module.vsa_info(a.rate, a.channels);
    if (o->volume) o->volume(-666);
    InterlockedExchange(&pending_seek, -1);
    cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
    log_event("play", &a);
    if (cancel) thread = (HANDLE)_beginthreadex(NULL, 0, feed, NULL, 0, NULL);
    if (!thread) { stop(); return 1; }
    keyboard_start(TRUE,FALSE);
    return 0;
}
static int length(void) {
    AcquireSRWLockShared(&metadata_lock);
    int ms = active_duration;
    ReleaseSRWLockShared(&metadata_lock);
    return ms > 0 ? ms : 0;
}
static int elapsed(void) {
    int ms = (int)value(&position);
    Output *o = module.out;
    if (track.pcm && o->output_time && o->written_time)
        ms += o->output_time() - o->written_time();
    int total = length();
    return ms < 0 ? 0 : ms > total ? total : ms;
}
static void seek(int ms) {
    int total = length();
    InterlockedExchange(&pending_seek, ms < 0 ? 0 : ms > total ? total : ms);
}
static void pause_output(void) {
    InterlockedExchange(&pause_flag, 1);
    if (module.out && module.out->pause) module.out->pause(1);
}
static void resume_output(void) {
    if (module.out && module.out->pause) module.out->pause(0);
    InterlockedExchange(&pause_flag, 0);
}
static int paused(void) { return (int)value(&pause_flag); }
static void volume(int v) { if (module.out && module.out->volume) module.out->volume(v); }
static void pan(int v) { if (module.out && module.out->pan) module.out->pan(v); }
static void eq(int on, char *bands, int preamp) { (void)on; (void)bands; (void)preamp; }

#include "keyboard.h"

static void quit(void) {
    stop();
    keyboard_quit();
}
static Input module = {
    .version = 0x0f000100, .description = "MA2357 SMAF Decoder 1.2 (MA1/2/3/5/7)",
    .extensions = "MMF;SPF;M3F\0SMAF music (MA1/2/3/5/7)\0",
    .seekable = 1, .uses_output = 1,
    .config = configure, .about = about, .init = init, .quit = quit,
    .file_info = file_info, .info_box = info_box, .claims = claims, .play = play,
    .pause = pause_output, .resume = resume_output, .paused = paused, .stop = stop,
    .length = length, .time = elapsed, .seek = seek, .volume = volume, .pan = pan,
    .eq = eq
};
__declspec(dllexport) Input *__cdecl winampGetInModule2(void) { return &module; }

BOOL WINAPI DllMain(HINSTANCE dll, DWORD why, LPVOID reserved) {
    (void)reserved;
    if (why == DLL_PROCESS_ATTACH) self = dll;
    return TRUE;
}
