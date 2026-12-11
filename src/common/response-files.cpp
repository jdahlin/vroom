/*
 * response-files.cpp: @FILE response files as GNU ld, lld and llvm-ar read
 * them (common/response-files.h): FILE's words replace the argument.
 */

#include <stddef.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "port/fd.h"
#include "common/attributes.h"
#include "common/fail.h"
#include "common/response-files.h"

namespace common
{

/* Response files as GNU ld and lld read them: @FILE is replaced by FILE's
 * words (blanks separate them; '...', "..." and \ quote), recursively; an
 * @FILE that cannot be read stays as it is.  kbuild links a module of
 * several objects with `ld -r -o m.o @m.mod`.  The new vector and its words
 * live in one malloc'ed block list, *keep, freed by vresponse_files_free. */

static void *response_alloc(common::ResponseMemory **keep, size_t n)
{
    auto *m = static_cast<common::ResponseMemory *>(
        malloc(sizeof(common::ResponseMemory) + n));
    if (!m)
        common::out_of_memory();
    m->next = *keep;
    *keep = m;
    return m + 1;
}

bool response_files_expand(int *pargc, char ***pargv, int dirfd,
                           common::ResponseMemory **keep)
{
    bool any = false;
    for (int i = 1; i < *pargc; i++)
        any |= (*pargv)[i][0] == '@';
    if (!any)
        return false;
    /* n == i throughout: out[n] is written only after argv[i] is read, and
	 * after the first expansion out and argv are the same vector */
    int argc = *pargc, n = 0, nexp = 0;
    char **argv = *pargv,
         **out = static_cast<char **>(common::response_alloc(
             keep, (static_cast<size_t>(argc + 1)) * sizeof(char *)));
    for (int i = 0; i < argc; i++) {
        const char *a = argv[i];
        char *text = nullptr;
        size_t len = 0;
        if (i > 0 && a[0] == '@' && nexp < 64) {
            int fd = port::file_open_at(dirfd, a + 1,
                                        port::OPEN_READ | port::OPEN_CLOEXEC);
            port::FileStat st;
            if (fd >= 0 && !port::file_stat(fd, &st) && st.st_size >= 0) {
                len = static_cast<size_t>(st.st_size);
                text =
                    static_cast<char *>(common::response_alloc(keep, len + 1));
                size_t got = 0;
                while (got < len) {
                    ptrdiff_t r =
                        port::file_read_bytes(fd, text + got, len - got);
                    if (r <= 0)
                        break;
                    got += static_cast<size_t>(r);
                }
                len = got;
                text[len] = 0;
            }
            if (fd >= 0)
                port::file_close(fd);
        }
        if (!text) {
            out[n++] = VUNCONST(char *, a);
            continue;
        }
        /* split in place: a word never grows when its quotes are removed */
        char *p = text, *end = text + len;
        int nw = 0;
        char **words = static_cast<char **>(
            common::response_alloc(keep, (len / 2 + 2) * sizeof *words));
        while (p < end) {
            while (p < end && isspace(static_cast<unsigned char>(*p)))
                p++;
            if (p >= end)
                break;
            char *w = p, *d = p, q = 0;
            while (p < end && (q || !isspace(static_cast<unsigned char>(*p)))) {
                char c = *p++;
                if (c == '\\' && p < end)
                    *d++ = *p++;
                else if (q && c == q)
                    q = 0;
                else if (!q && (c == '\'' || c == '"'))
                    q = c;
                else
                    *d++ = c;
            }
            if (p < end)
                p++;
            *d = 0;
            words[nw++] = w;
        }
        /* the words replace @FILE; an @ among them is expanded on the next pass */
        int rest = argc - i - 1;
        char **nargv = static_cast<char **>(common::response_alloc(
            keep, (static_cast<size_t>(n + nw + rest + 1)) * sizeof *nargv));
        memcpy(nargv, out, static_cast<size_t>(n) * sizeof *nargv);
        memcpy(nargv + n, words, static_cast<size_t>(nw) * sizeof *nargv);
        memcpy(nargv + n + nw, argv + i + 1,
               static_cast<size_t>(rest) * sizeof *nargv);
        nargv[n + nw + rest] = nullptr;
        argv = out = nargv, argc = n + nw + rest;
        i = n - 1; /* rescan from the first word */
        nexp++;    /* (a file that names itself stops here) */
    }
    out[n] = nullptr;
    *pargc = n;
    *pargv = out;
    return true;
}

void response_files_free(common::ResponseMemory *keep)
{
    while (keep) {
        common::ResponseMemory *nx = keep->next;

        free(keep);
        keep = nx;
    }
}

} // namespace common
