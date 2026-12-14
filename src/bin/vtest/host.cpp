/*
 * The host probe and small text helpers.  Asked once, at collection: what CPU
 * and OS this is, which tools exist, where the C runtime files are.  A case
 * that needs what the host lacks is not collected (suite.cpp: --why lists it).
 */
#include "suite.h"
#include <array>
#include <glob.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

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
    FILE *f = fopen(path, "rb");
    if (!f)
        return nullptr;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *r = static_cast<char *>(malloc(static_cast<size_t>(n) + 1));
    size_t got = fread(r, 1, static_cast<size_t>(n), f);
    fclose(f);
    r[got] = 0;
    if (length)
        *length = got;
    return r;
}

bool file_exists(const char *path)
{
    struct stat st = {};
    return stat(path, &st) == 0;
}

bool tool_exists(const char *name)
{
    const char *path = getenv("PATH");
    if (!path)
        return false;
    char *copy = text_dup(path);
    bool found = false;
    for (char *rest = copy, *dir = nullptr;
         !found && (dir = strsep(&rest, ":"));) {
        if (!*dir)
            dir = const_cast<char *>(".");
        char *candidate = text_format("%s/%s", dir, name);
        found = access(candidate, X_OK) == 0;
        free(candidate);
    }
    free(copy);
    return found;
}

/* the first file NAME in the directories (a glob each), or null */
template <size_t N>
static char *find_file(const char *name,
                       const std::array<const char *, N> &patterns)
{
    for (const char *directory : patterns) {
        char *pattern = text_format("%s/%s", directory, name);
        glob_t g;
        char *found = nullptr;
        if (glob(pattern, 0, nullptr, &g) == 0) {
            found = text_dup(
                g.gl_pathv[g.gl_pathc -
                           1]); /* (the newest gcc directory sorts last) */
        }
        globfree(&g);
        free(pattern);
        if (found)
            return found;
    }
    return nullptr;
}

char *tool_path(const char *name)
{
    /* LLVM's tools: the newest /usr/lib/llvm-N/bin, else the PATH's */
    const std::array<const char *, 1> directories = {"/usr/lib/llvm-*/bin"};
    char *found = find_file(name, directories);
    if (found)
        return found;
    if (tool_exists(name))
        return text_dup(name);
    return nullptr;
}

/* a command's standard output (popen), null when it cannot run */
char *command_output(const char *command)
{
    FILE *f = popen(command, "r");
    if (!f)
        return nullptr;
    char *text = text_dup("");
    std::array<char, 4096> buffer = {};
    size_t used = 0;
    for (size_t n = 0; (n = fread(buffer.data(), 1, buffer.size(), f)) > 0;) {
        text = static_cast<char *>(realloc(text, used + n + 1));
        memcpy(text + used, buffer.data(), n);
        used += n;
        text[used] = 0;
    }
    pclose(f);
    return text;
}

void host_probe(Host *h, const char *argv0)
{
    struct utsname u = {};
    uname(&u);
    h->cpu = text_dup(u.machine);
    h->os = "other";
    if (!strcmp(u.sysname, "Linux"))
        h->os = "linux";
    if (!strcmp(u.sysname, "Darwin"))
        h->os = "darwin";
#ifdef VCC_INCDIR
    h->headers = VCC_INCDIR;
#else
    h->headers = nullptr;
#endif
    /* the checkout: from the tool's place (build/linux/src/vtest) or $VTEST_ROOT */
    h->source_root = getenv("VTEST_ROOT");
    if (!h->source_root) {
        char *copy = text_dup(argv0);
        if (h->headers)
            copy = text_dup(h->headers);
        /* VCC_INCDIR is ROOT/src/headers */
        char *cut = strstr(copy, "/src/headers");
        if (cut)
            *cut = 0;
        h->source_root = copy;
    }
    static constexpr std::array<const char *, 5> lib_dirs = {
        "/usr/lib/x86_64-linux-gnu", "/lib/x86_64-linux-gnu", "/usr/lib64",
        "/lib64", "/usr/lib"};
    static constexpr std::array<const char *, 3> gcc_dirs = {
        "/usr/lib/gcc/x86_64-linux-gnu/*", "/usr/lib/gcc/x86_64-redhat-linux/*",
        "/usr/lib/gcc/x86_64-pc-linux-gnu/*"};
    h->crt1 = find_file("crt1.o", lib_dirs);
    h->scrt1 = find_file("Scrt1.o", lib_dirs);
    h->crti = find_file("crti.o", lib_dirs);
    h->crtn = find_file("crtn.o", lib_dirs);
    h->libc_nonshared = find_file("libc_nonshared.a", lib_dirs);
    h->libm = find_file("libm.so.6", lib_dirs);
    h->libc = find_file("libc.so.6", lib_dirs);
    h->libgcc_s = find_file("libgcc_s.so.1", lib_dirs);
    h->libstdcxx = find_file("libstdc++.so.6", lib_dirs);
    h->libatomic = find_file("libatomic.so.1", lib_dirs);
    h->crtbegin = find_file("crtbegin.o", gcc_dirs);
    h->crtend = find_file("crtend.o", gcc_dirs);
    h->crtbegin_s = find_file("crtbeginS.o", gcc_dirs);
    h->crtend_s = find_file("crtendS.o", gcc_dirs);
    h->libgcc = find_file("libgcc.a", gcc_dirs);
    static constexpr std::array<const char *, 3> intrin_dirs = {
        "/usr/lib/llvm-*/lib/clang/*/include", "/usr/lib/clang/*/include",
        "/usr/lib/gcc/x86_64-linux-gnu/*/include"};
    h->intrinsics_include = nullptr;
    if (const char *given = getenv("VTEST_INTRINSICS_INCLUDE"))
        h->intrinsics_include = text_dup(given);
    else if (char *found = find_file("immintrin.h", intrin_dirs)) {
        *strrchr(found, '/') = 0;
        h->intrinsics_include = found;
    }
}

bool host_has_runtime(const Host &h)
{
    return !strcmp(h.cpu, "x86_64") && !strcmp(h.os, "linux") && h.crt1 &&
           h.crti && h.crtn && h.crtbegin && h.crtend && h.libc_nonshared &&
           h.libgcc && h.libgcc_s && h.libm && h.libc;
}

} // namespace vtest_suite
