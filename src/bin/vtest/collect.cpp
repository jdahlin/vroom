/*
 * What every suite's collection shares: adding a case, dropping one with its
 * reason, the directives a test's comments carry, the flags the C suites use.
 */
#include "collect.h"
#include <array>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

void case_drop(Collected *c, const char *name, const char *why)
{
    Dropped &d = c->dropped.add();
    d.name = text_dup(name);
    d.why = why;
}

void compile_add(Case *c, const char *const *argv, int argc)
{
    Compile &k = c->sources.add();
    k.argv = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 1, sizeof(char *)));
    for (int i = 0; i < argc; i++)
        k.argv[k.argc++] = text_dup(argv[i]);
}

Case &case_add(Collected *c, const char *suite, const char *name,
               const char *path, const Options &)
{
    Case &k = c->cases.add();
    k.id = text_format("%s__%s", suite, name);
    for (char *p = k.id; *p; p++)
        if (*p == '/')
            *p = '_';
    k.name = text_format("%s/%s", suite, name);
    k.path = text_dup(path);
    char *dir = text_dup(path);
    char *slash = strrchr(dir, '/');
    if (slash)
        *slash = 0;
    k.cwd = dir;
    const char *dot = strrchr(path, '.');
    size_t stem = strlen(path);
    if (dot)
        stem = static_cast<size_t>(dot - path);
    k.expect_path = text_format("%.*s.expect", static_cast<int>(stem), path);
    expectation_read(k.expect_path, &k.expect);
    return k;
}

/* the text of the first comment slash-star DIRECTIVE: ... star-slash, or null (malloc'ed, trimmed) */
char *directive_text(const char *source, const char *directive)
{
    char *needle = text_format("%s:", directive);
    const char *at = source;
    char *found = nullptr;
    while ((at = strstr(at, needle))) {
        /* only inside a comment that opens before it on the same line or the lines above */
        const char *open = at;
        while (open > source && !(open[0] == '/' && open[1] == '*') &&
               at - open < 200)
            open--;
        if (open[0] == '/' && open[1] == '*') {
            const char *start = at + strlen(needle);
            const char *end = strstr(start, "*/");
            if (end) {
                auto n = static_cast<size_t>(end - start);
                found = static_cast<char *>(malloc(n + 1));
                memcpy(found, start, n);
                found[n] = 0;
                break;
            }
        }
        at += strlen(needle);
    }
    free(needle);
    if (!found)
        return nullptr;
    char *begin = found;
    while (*begin == ' ' || *begin == '\t' || *begin == '\n')
        begin++;
    size_t n = strlen(begin);
    while (n && (begin[n - 1] == ' ' || begin[n - 1] == '\t' ||
                 begin[n - 1] == '\n'))
        begin[--n] = 0;
    char *r = text_dup(begin);
    free(found);
    return r;
}

void words_add(char **list_flags, int *count, const char *text)
{
    char *copy = text_dup(text);
    for (char *rest = copy, *w = nullptr; (w = strsep(&rest, " \t\n"));)
        if (*w)
            list_flags[(*count)++] = text_dup(w);
    free(copy);
}

/* the sorted names in DIR ending in SUFFIX */
int directory_names(const char *dir, const char *suffix, char ***names)
{
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    Array<char *> list;
    size_t sl = strlen(suffix);
    while (dirent *e = readdir(d)) {
        size_t n = strlen(e->d_name);
        if (n > sl && !strcmp(e->d_name + n - sl, suffix))
            list.add() = text_dup(e->d_name);
    }
    closedir(d);
    qsort(list.v, static_cast<size_t>(list.n), sizeof(char *),
          [](const void *a, const void *b) {
              return strcmp(*static_cast<char *const *>(a),
                            *static_cast<char *const *>(b));
          });
    *names = list.v;
    return list.n;
}

/* the flags the C suites share for one native x86-64 Linux test: freestanding headers, the test
   runtime's libc declarations, no clang resource directory */
void c_native_flags(const Host &h, const Options &o, Array<char *> *flags,
                    bool hosted)
{
    flags->add() = text_dup("--target=x86_64-linux-gnu");
    if (!hosted) { /* the test runtime's libc declarations; a hosted test reads the system's */
        flags->add() = text_dup("-nostdinc");
        flags->add() = text_dup("-I");
        flags->add() = text_format("%s/src/test/rt/include", h.source_root);
    }
    flags->add() = text_dup("-isystem");
    flags->add() = text_format("%s/freestanding", h.headers);
    flags->add() = text_dup("-fno-PIE");
    flags->add() = text_dup(o.level);
    /* clang's leniency for old code: the tests were written for gcc -w */
    static constexpr std::array<const char *, 9> lenient = {
        "-w",
        "-Wno-error=implicit-function-declaration",
        "-Wno-error=implicit-int",
        "-Wno-error=int-conversion",
        "-Wno-error=incompatible-pointer-types",
        "-Wno-error=return-type",
        "-Wno-error=incompatible-function-pointer-types",
        "-fno-strict-aliasing",
        "-ffp-contract=off"};
    for (const char *f : lenient)
        flags->add() = text_dup(f);
}

/* every case also compiles the test runtime's assert.c (__rt_assert) into its image */
void runtime_source_add(const Host &h, Case *c)
{
    char *assert_c = text_format("%s/src/test/rt/assert.c", h.source_root);
    char *headers = text_format("%s/freestanding", h.headers);
    char *runtime_headers =
        text_format("%s/src/test/rt/include", h.source_root);
    const std::array<const char *, 8> argv = {"--target=x86_64-linux-gnu",
                                              "-nostdinc",
                                              "-I",
                                              runtime_headers,
                                              "-isystem",
                                              headers,
                                              "-O2",
                                              assert_c};
    compile_add(c, argv.data(), static_cast<int>(argv.size()));
    free(runtime_headers);
    free(headers);
    free(assert_c);
}

} // namespace vtest_suite
