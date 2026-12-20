/* vtest's small text helpers (suite.h): text_dup, text_format, file_text.  A file of their own: the runner-only
   vtest (test-list-main.cpp) links them without the suites. */
#include "suite.h"
#include "port/fd.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

char *text_dup(const char *s)
{
    size_t n = strlen(s);
    char *r = static_cast<char *>(malloc(n + 1));
    memcpy(r, s, n + 1);
    return r;
}

char *text_format(const char *format, ...)
{
    va_list ap, again;
    va_start(ap, format);
    va_copy(again, ap);
    int n = vsnprintf(nullptr, 0, format, ap);
    va_end(ap);
    char *r = static_cast<char *>(malloc(static_cast<size_t>(n) + 1));
    vsnprintf(r, static_cast<size_t>(n) + 1, format, again);
    va_end(again);
    return r;
}

char *file_text(const char *path, size_t *length)
{
    /* (open, size, one read: fseek on a stream reads a block and discards it) */
    int fd = port::file_open_read(path);
    if (fd < 0)
        return nullptr;
    port::FileStat st = {};
    size_t capacity = 4096;
    if (!port::file_stat(fd, &st) && st.st_size > 0)
        capacity = static_cast<size_t>(st.st_size) + 1;
    char *r = static_cast<char *>(malloc(capacity + 1));
    size_t got = 0;
    for (;;) {
        if (got ==
            capacity) { /* (a file that grew, or a size that was not known) */
            capacity *= 2;
            r = static_cast<char *>(realloc(r, capacity + 1));
        }
        intptr_t n = port::file_read_bytes(fd, r + got, capacity - got);
        if (n <= 0)
            break;
        got += static_cast<size_t>(n);
    }
    port::file_close(fd);
    r[got] = 0;
    if (length)
        *length = got;
    return r;
}

} // namespace vtest_suite
