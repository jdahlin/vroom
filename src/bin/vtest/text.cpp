/* vtest's small text helpers (suite.h): text_dup, text_format, file_text,
   stream_text.  A file of their own: the runner-only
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
    va_list ap{}, again{};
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
    common::Buffer text = {};
    for (;; capacity = 4096) { /* (again for a file that grew) */
        common::buffer_reserve(&text, capacity);
        intptr_t n =
            port::file_read_bytes(fd, text.p + text.n, text.cap - text.n - 1);
        if (n <= 0)
            break;
        text.n += static_cast<size_t>(n);
    }
    port::file_close(fd);
    text.p[text.n] = 0;
    if (length)
        *length = text.n;
    return text.p;
}

char *stream_text(FILE *f, size_t *length)
{
    common::Buffer text = {};
    for (;;) {
        common::buffer_reserve(&text, 4096);
        size_t n = fread(text.p + text.n, 1, text.cap - text.n - 1, f);
        if (!n)
            break;
        text.n += n;
    }
    text.p[text.n] = 0;
    if (length)
        *length = text.n;
    return text.p;
}

/* the word in single quotes for a shell */
char *shell_quote(const char *w)
{
    common::vector<char> out;
    out.push_back('\'');
    for (; *w; w++) {
        if (*w == '\'') {
            for (const char *e = "'\\''"; *e; e++)
                out.push_back(*e);
        } else
            out.push_back(*w);
    }
    out.push_back('\'');
    out.push_back(0);
    return text_dup(out.data());
}

} // namespace vtest_suite
