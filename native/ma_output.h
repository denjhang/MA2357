#ifndef MA_OUTPUT_H
#define MA_OUTPUT_H

#include <stdio.h>
#if defined(_WIN32) && !defined(_UCRT)
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#endif

/* Legacy MSVCRT rejects C11's "x" mode. Keep creation exclusive even
   when two renderers try to write the same destination concurrently. */
static inline FILE *ma_open_output(const char *path, int binary) {
#if defined(_WIN32) && !defined(_UCRT)
  int fd = _open(path, _O_WRONLY | _O_CREAT | _O_EXCL |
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
#else
  return fopen(path, binary ? "wbx" : "wx");
#endif
}

#endif
