/* Private anonymous section. Only the x64 writer maps the entire reservation.
   Publish complete records after committing their pages, in byte order. */
#ifndef MA2357_TRANSPORT_H
#define MA2357_TRANSPORT_H
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { RAM_AUDIO, RAM_KEYS, RAM_PATCH, RAM_COUNT, RAM_PAGE=65536,
       RAM_HEAD=4*RAM_PAGE, RAM_SECONDS=3600, RAM_BINS=RAM_SECONDS*10+1,
       RAM_SIZE=1984*1024*1024 };
static const DWORD ram_base[] = { RAM_HEAD, 1320u<<20, 1856u<<20, RAM_SIZE };
typedef struct {
    volatile LONG bytes[RAM_COUNT];
    volatile LONG bins;
    DWORD initial_gain, gains[RAM_BINS];
} RamHeader;
_Static_assert(sizeof(RamHeader)<=RAM_HEAD,"section header");

#ifdef RAM_WRITER
static RamHeader *ram;
static DWORD ram_pos[RAM_COUNT], ram_commit[RAM_COUNT];
static int ram_open(uintptr_t handle) {
    ram = MapViewOfFile((HANDLE)handle,FILE_MAP_WRITE,0,0,0);
    return ram != NULL;
}
int ram_append(unsigned stream, const void *data, unsigned n) {
    DWORD start=ram_pos[stream], base=ram_base[stream];
    if (n > ram_base[stream+1]-base-start) return 0;
    DWORD end=start+n;
    if (end>ram_commit[stream]) {
        DWORD prev=ram_commit[stream], next=(end+RAM_PAGE-1)&~(RAM_PAGE-1u);
        if (!VirtualAlloc((BYTE *)ram+base+prev,next-prev,MEM_COMMIT,PAGE_READWRITE))
            return 0;
        ram_commit[stream]=next;
    }
    memcpy((BYTE *)ram+base+start,data,n);
    ram_pos[stream]=end;
    if (end>(DWORD)ram->bytes[stream]) InterlockedExchange(&ram->bytes[stream],(LONG)end);
    return 1;
}
static size_t ram_write(const void *data,size_t size,size_t count,FILE *out) {
    if (!ram || out!=stdout) return fwrite(data,size,count,out);
    if (!size || count>UINT32_MAX/size) return 0;
    return ram_append(RAM_AUDIO,data,(unsigned)(size*count)) ? count : 0;
}
#else
typedef struct {
    HANDLE section;
    RamHeader *header;
    struct { BYTE *view; DWORD base, size; } windows[RAM_COUNT];
} Transfer;

static void ram_free(Transfer *t) {
    if (!t) return;
    for (int i=0;i<RAM_COUNT;++i)
        if (t->windows[i].view) UnmapViewOfFile(t->windows[i].view);
    if (t->header) UnmapViewOfFile(t->header);
    if (t->section) CloseHandle(t->section);
    HeapFree(GetProcessHeap(),0,t);
}
static Transfer *ram_create(void) {
    Transfer *t=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof *t);
    if (!t) return NULL;
    t->section=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE|SEC_RESERVE,0,RAM_SIZE,NULL);
    if (t->section) t->header=MapViewOfFile(t->section,FILE_MAP_WRITE,0,0,RAM_HEAD);
    if (t->header && VirtualAlloc(t->header,RAM_HEAD,MEM_COMMIT,PAGE_READWRITE)) return t;
    ram_free(t);
    return NULL;
}
static DWORD ram_length(Transfer *t,int stream) {
    return (DWORD)InterlockedCompareExchange(&t->header->bytes[stream],0,0);
}
static BOOL ram_read(Transfer *t,int stream,DWORD offset,void *dst,DWORD n) {
    if (!t || n>RAM_PAGE) return FALSE;
    DWORD ready=ram_length(t,stream);
    if (offset>ready || n>ready-offset) return FALSE;
    DWORD start=t->windows[stream].base;
    if (!t->windows[stream].view || offset<start || offset+n>start+t->windows[stream].size) {
        if (t->windows[stream].view) UnmapViewOfFile(t->windows[stream].view);
        start=offset&~(RAM_PAGE-1u);
        DWORD length=min(16u*RAM_PAGE,ram_base[stream+1]-ram_base[stream]-start);
        t->windows[stream].base=start;
        t->windows[stream].size=length;
        t->windows[stream].view=MapViewOfFile(t->section,FILE_MAP_READ,0,ram_base[stream]+start,length);
        if (!t->windows[stream].view) return FALSE;
    }
    memcpy(dst,t->windows[stream].view+(offset-start),n);
    return TRUE;
}
#endif
#endif
