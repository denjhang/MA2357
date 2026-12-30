#ifndef MA_CLI_PATH_H
#define MA_CLI_PATH_H

#include "ma_output.h"

#if defined(_WIN32) && defined(UNICODE)
#include <wchar.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

typedef wchar_t ma_path_char;
#define MA_ENTRY wmain
#define ma_input(path) _wfopen(path, L"rb")
#define ma_path_error _wperror
#define ma_path_remove _wremove
#define ma_option_cmp(path, opt) wcscmp(path, L##opt)

/* Preserve exclusive creation on older MSVCRT versions without 'x'. */
static inline FILE *ma_cli_output(const wchar_t *path, int binary) {
  int fd = _wopen(path, _O_WRONLY | _O_CREAT | _O_EXCL |
                  (binary ? _O_BINARY : _O_TEXT), _S_IREAD | _S_IWRITE);
  if (fd < 0)
    return NULL;
  FILE *out = _fdopen(fd, binary ? "wb" : "w");
  if (!out) {
    int saved = errno;
    _close(fd);
    errno = saved;
  }
  return out;
}
#else
typedef char ma_path_char;
#define MA_ENTRY main
#define ma_input(path) fopen(path, "rb")
#define ma_path_error perror
#define ma_path_remove remove
#define ma_option_cmp strcmp
#define ma_cli_output ma_open_output
#endif
#endif
