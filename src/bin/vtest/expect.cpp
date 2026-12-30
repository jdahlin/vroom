/*
 * Expectation files.  A test's NAME.expect holds what its program must do:
 *
 *   vtest-expect exit=N
 *   <the bytes the program writes to standard output>
 *
 * No file: exit status 0 and no output (a self-checking program).  The file
 * is made by `vtest suite --bless` and read as a diff in review; the tests do
 * not run another compiler to find out what to expect.
 */
#include "suite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

static const char *const header_text = "vtest-expect exit=";

void expectation_read(const char *path, Expectation *e, bool plain_ok)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    e->exit_code = 0;
    e->output = text_dup("");
    e->length = 0;
    e->file = false;
    if (!text)
        return;
    e->file = true;
    if (plain_ok && strncmp(text, header_text, strlen(header_text))) {
        free(e->output);
        e->output = text;
        e->length = length;
        return;
    }
    if (strncmp(text, header_text, strlen(header_text))) {
        fprintf(stderr, "vtest: %s: not an expectation file (no '%s' line)\n",
                path, header_text);
        exit(2);
    }
    char *line_end = static_cast<char *>(memchr(text, '\n', length));
    if (!line_end) {
        fprintf(stderr, "vtest: %s: the header line has no end\n", path);
        exit(2);
    }
    *line_end = 0;
    e->exit_code = atoi(text + strlen(header_text));
    auto body = static_cast<size_t>(line_end + 1 - text);
    free(e->output);
    e->length = length - body;
    e->output = static_cast<char *>(malloc(e->length + 1));
    memcpy(e->output, text + body, e->length);
    e->output[e->length] = 0;
    free(text);
}

char *expectation_own_path(char *path)
{
    const char *own = expect_os;
    if (!own)
        own = expect_arch;
    char *dot = strrchr(path, '.');
    if (!own || !dot)
        return path;
    auto stem = static_cast<size_t>(dot - path);
    for (const char *tag : {expect_arch, expect_os}) {
        if (!tag)
            continue;
        size_t n = strlen(tag);
        if (stem > n + 1 && path[stem - n - 1] == '.' &&
            !strncmp(path + stem - n, tag, n))
            stem -= n + 1;
    }
    return text_format("%.*s.%s%s", static_cast<int>(stem), path, own, dot);
}

/* exit 0 and no output is the default: no file */
bool expectation_write(const char *path, int exit_code, const char *out,
                       size_t length)
{
    /* an empty success needs no file, except as arm64's, macOS's or Windows's override of an x86-64 expectation */
    if (exit_code == 0 && length == 0 && !expect_arch && !expect_os)
        return unlink(path) == 0 || access(path, F_OK) != 0;
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    fprintf(f, "%s%d\n", header_text, exit_code);
    bool ok = fwrite(out, 1, length, f) == length;
    return fclose(f) == 0 && ok;
}

} // namespace vtest_suite
