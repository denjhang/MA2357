#ifndef MA_CLI_UTF8_H
#define MA_CLI_UTF8_H

#include "ma_cli_path.h"
#include <errno.h>

/* Keep the CLI paths wide. _wperror can silently drop a whole diagnostic
   when the path cannot be represented in the current ANSI code page. */
#if defined(_WIN32) && defined(UNICODE)
#include <stdlib.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

static inline void ma_cli_put_wide(const wchar_t *text) {
  int fd = _fileno(stderr);
  HANDLE h = fd >= 0 ? (HANDLE)_get_osfhandle(fd) : INVALID_HANDLE_VALUE;
  DWORD mode, written;
  if (GetConsoleMode(h, &mode)) {
    DWORD length = (DWORD)wcslen(text);
    if (WriteConsoleW(h, text, length, &written, NULL) && written == length)
      return;
  }
  /* Redirected stderr must be UTF-8 even under the default C locale. */
  char local[256];
  int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
  char *p = size > (int)sizeof local ? malloc((size_t)size) : local;
  if (p && size > 0 && WideCharToMultiByte(CP_UTF8, 0, text, -1, p, size, NULL, NULL))
    fputs(p, stderr);
  else
    fputs("[unavailable]", stderr);
  if (p != local)
    free(p);
}
#endif

static inline void ma_cli_path_error(const ma_path_char *path) {
  int saved = errno;
#if defined(_WIN32) && defined(UNICODE)
  const wchar_t *reason;
  switch (saved) {
    case EEXIST: reason = L"\u6587\u4ef6\u5df2\u5b58\u5728 (File exists)"; break;
    case ENOENT: reason = L"\u627e\u4e0d\u5230\u6587\u4ef6\u6216\u76ee\u5f55 (No such file or directory)"; break;
    case EACCES: reason = L"\u62d2\u7edd\u8bbf\u95ee (Permission denied)"; break;
    case ENOSPC: reason = L"\u78c1\u76d8\u7a7a\u95f4\u4e0d\u8db3 (No space left on device)"; break;
    case EINVAL: reason = L"\u53c2\u6570\u65e0\u6548 (Invalid argument)"; break;
    default: reason = L"\u6587\u4ef6\u64cd\u4f5c\u5931\u8d25 (File error)"; break;
  }
  if (path && *path) {
    ma_cli_put_wide(path);
    fputs(": ", stderr);
  }
  ma_cli_put_wide(reason);
  fprintf(stderr, " [errno=%d]\n", saved);
#else
  perror(path);
#endif
  errno = saved;
}

#undef ma_path_error
#define ma_path_error ma_cli_path_error
#endif
