/*
 * The host probe and small text helpers.  Asked once, at collection: what CPU
 * and OS this is, which tools exist, where the C runtime files are.  A case
 * that needs what the host lacks is not collected (suite.cpp: --why lists it).
 */
#include "collect.h"
#include "suite.h"
#include <array>
#include "port/fd.h"
#include "port/glob.h"
#include "port/process.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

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
        std::array<char, 4096> found{};
        bool matched = port::glob_last(
            pattern, found.data(),
            found.size()); /* (the newest gcc directory sorts last) */

        free(pattern);
        if (matched)
            return text_dup(found.data());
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

const char *expect_arch = nullptr;

/* the newest version directory under DIR, or null */
static char *newest_version(const char *dir)
{
    char **names = nullptr;
    int n = directory_names(dir, "", &names);
    if (!n)
        return nullptr;
    return text_format("%s/%s", dir, names[n - 1]);
}

/* INCLUDE and LIB, as MSVC's own tools read them, for an msvc-wine install at ROOT */
static bool msvc_environment_set(const char *root)
{
    char *tools = newest_version(text_format("%s/vc/tools/msvc", root));
    char *headers = newest_version(text_format("%s/kits/10/include", root));
    char *libraries = newest_version(text_format("%s/kits/10/lib", root));
    if (!tools || !headers || !libraries)
        return false;
    setenv("INCLUDE",
           text_format("%s/include;%s/shared;%s/ucrt;%s/um;%s/winrt", tools,
                       headers, headers, headers, headers),
           1);
    setenv("LIB",
           text_format("%s/lib/x64;%s/ucrt/x64;%s/um/x64", tools, libraries,
                       libraries),
           1);
    return true;
}

void host_probe(Host *h, const char *argv0, const char *msvc_root)
{
    port::HostMachine machine;
    port::host_machine(&machine);
    h->cpu = text_dup(machine.cpu.data());
    h->os = text_dup(machine.os.data());
#ifdef VCC_INCDIR
    h->headers = VCC_INCDIR;
#else
    h->headers = nullptr;
#endif
    /* the checkout: from the tool's place (build/linux/src/vtest) or $VTEST_ROOT */
    h->source_root = getenv("VTEST_ROOT");
    if (!h->source_root) {
        /* this vtest's own place wins over the path compiled into it: a build moved to another checkout (an archive
           unpacked elsewhere) must read that checkout's tests, not the one it was built in */
        char *self = realpath("/proc/self/exe", nullptr);
        char *build = nullptr;
        for (char *p = self; p && (p = strstr(p, "/build/")) != nullptr; p++)
            build =
                p; /* (the last one: the checkout may itself sit below a directory called build) */
        if (build) {
            *build = 0;
            char *probe = text_format("%s/src/headers", self);
            if (access(probe, 0) == 0) {
                h->source_root = self;
                h->headers = probe;
            }
        }
    }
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
    /* VTEST_QEMU=1 on another CPU: the arm64 target, its images run by qemu-aarch64 against the cross sysroot */
    const char *want_qemu = getenv("VTEST_QEMU");
    if (want_qemu && *want_qemu && strcmp(want_qemu, "0") &&
        strcmp(h->cpu, "aarch64") && !strcmp(h->os, "linux")) {
        h->qemu = tool_path("qemu-aarch64");
        if (h->qemu) {
            h->cpu = "aarch64";
            h->sysroot = text_dup("/usr/aarch64-linux-gnu");
            if (const char *given = getenv("VTEST_QEMU_SYSROOT"))
                h->sysroot = text_dup(given);
            setenv("VTEST_QEMU_BIN", h->qemu,
                   1); /* (the run process reads them) */
            setenv("VTEST_QEMU_SYSROOT", h->sysroot, 1);
        }
    }
    /* the Windows target (COFF objects, vlink's link.exe mode against the MSVC libraries), every program built here,
     * natively, with the I/O; Wine only runs the images */
    if (msvc_root && !strcmp(h->cpu, "x86_64") && !strcmp(h->os, "linux")) {
        const char *wine = tool_path("wine64");
        if (!wine)
            wine = tool_path("wine");
        if (wine && msvc_environment_set(msvc_root)) {
            h->os = "windows";
            h->wine = wine;
        } else {
            if (wine)
                fprintf(stderr,
                        "vtest: --msvc-root %s: no MSVC toolset and Windows "
                        "kit there\n",
                        msvc_root);
            else
                fprintf(stderr, "vtest: --msvc-root: no Wine on PATH\n");
            exit(2);
        }
    }
    /* the arm64 sysroot is a cross toolchain's (include/, lib/) or a whole root (usr/include, usr/lib), as
       copied from the machine that runs the images: then its headers and libraries, none of this host's */
    const bool root_layout =
        h->sysroot &&
        access(text_format("%s/usr/include", h->sysroot), F_OK) == 0;
    h->arch_include = text_dup("/usr/include/aarch64-linux-gnu");
    h->system_include = text_dup("/usr/include");
    if (root_layout) {
        h->arch_include =
            text_format("%s/usr/include/aarch64-linux-gnu", h->sysroot);
        h->system_include = text_format("%s/usr/include", h->sysroot);
    } else if (h->sysroot) {
        h->arch_include = text_format("%s/include", h->sysroot);
    }
    if (!strcmp(h->os, "darwin")) {
        /* macOS: arm64 images of the Mach-O linker, libSystem through -lc, the SDK's headers; no crt files */
        h->cpu = "aarch64";
        expect_arch = "aarch64";
        h->triple = "arm64-apple-macos";
        h->native_triple = h->triple;
        h->dynamic_linker = nullptr;
        h->intrinsics_include = nullptr;
        return;
    }
    const bool arm64 = !strcmp(h->cpu, "aarch64");
    if (arm64)
        expect_arch = "aarch64";
    h->triple = "x86_64-linux-gnu";
    h->dynamic_linker = "/lib64/ld-linux-x86-64.so.2";
    if (arm64) {
        h->triple = "aarch64-linux-gnu";
        h->dynamic_linker = "/lib/ld-linux-aarch64.so.1";
    }
    h->native_triple = h->triple;
    if (!strcmp(
            h->os,
            "windows")) { /* COFF objects, linked by vlink's PE mode against the MSVC libraries (LIB) */
        h->native_triple = "x86_64-pc-windows-msvc";
        h->dynamic_linker = nullptr;
    }
    static constexpr std::array<const char *, 5> x86_lib_dirs = {
        "/usr/lib/x86_64-linux-gnu", "/lib/x86_64-linux-gnu", "/usr/lib64",
        "/lib64", "/usr/lib"};
    static constexpr std::array<const char *, 5> a64_lib_dirs = {
        "/usr/aarch64-linux-gnu/lib", "/usr/lib/aarch64-linux-gnu",
        "/lib/aarch64-linux-gnu", "/usr/lib64", "/usr/lib"};
    static constexpr std::array<const char *, 3> x86_gcc_dirs = {
        "/usr/lib/gcc/x86_64-linux-gnu/*", "/usr/lib/gcc/x86_64-redhat-linux/*",
        "/usr/lib/gcc/x86_64-pc-linux-gnu/*"};
    static constexpr std::array<const char *, 3> a64_gcc_dirs = {
        "/usr/lib/gcc-cross/aarch64-linux-gnu/*",
        "/usr/lib/gcc/aarch64-linux-gnu/*",
        "/usr/lib/gcc/aarch64-redhat-linux/*"};
    /* (a native arm64 host has no cross sysroot: the same search, the system's directories first) */
    std::array<const char *, 5> lib_dirs = x86_lib_dirs;
    std::array<const char *, 3> gcc_dirs = x86_gcc_dirs;
    if (arm64) {
        lib_dirs = a64_lib_dirs;
        gcc_dirs = a64_gcc_dirs;
        if (!h->qemu) {
            lib_dirs = {"/usr/lib/aarch64-linux-gnu", "/lib/aarch64-linux-gnu",
                        "/usr/lib64", "/lib64", "/usr/lib"};
            gcc_dirs = {"/usr/lib/gcc/aarch64-linux-gnu/*",
                        "/usr/lib/gcc/aarch64-redhat-linux/*",
                        "/usr/lib/gcc-cross/aarch64-linux-gnu/*"};
        }
    }
    if (root_layout) {
        for (const char *&dir : lib_dirs)
            dir = text_format("%s%s", h->sysroot, dir);
        for (const char *&dir : gcc_dirs)
            dir = text_format("%s%s", h->sysroot, dir);
    }
    h->crt1 = find_file("crt1.o", lib_dirs);
    h->scrt1 = find_file("Scrt1.o", lib_dirs);
    h->crti = find_file("crti.o", lib_dirs);
    h->crtn = find_file("crtn.o", lib_dirs);
    h->libc_nonshared = find_file("libc_nonshared.a", lib_dirs);
    h->libm = find_file("libm.so.6", lib_dirs);
    h->libc = find_file("libc.so.6", lib_dirs);
    h->libc_a = find_file("libc.a", lib_dirs);
    h->libgcc_s = find_file("libgcc_s.so.1", lib_dirs);
    h->libstdcxx = find_file("libstdc++.so.6", lib_dirs);
    h->libatomic = find_file("libatomic.so.1", lib_dirs);
    h->crtbegin = find_file("crtbegin.o", gcc_dirs);
    h->crtbegin_t = find_file("crtbeginT.o", gcc_dirs);
    h->libgcc_eh = find_file("libgcc_eh.a", gcc_dirs);
    h->crtend = find_file("crtend.o", gcc_dirs);
    h->crtbegin_s = find_file("crtbeginS.o", gcc_dirs);
    h->crtend_s = find_file("crtendS.o", gcc_dirs);
    h->libgcc = find_file("libgcc.a", gcc_dirs);
    static constexpr std::array<const char *, 3> intrin_dirs = {
        "/usr/lib/llvm-*/lib/clang/*/include", "/usr/lib/clang/*/include",
        "/usr/lib/gcc/x86_64-linux-gnu/*/include"};
    h->intrinsics_include = nullptr;
    if (arm64) /* (vcc's own arm_neon.h and friends: no system intrinsics directory) */
        return;
    if (const char *given = getenv("VTEST_INTRINSICS_INCLUDE"))
        h->intrinsics_include = text_dup(given);
    else if (char *found = find_file("immintrin.h", intrin_dirs)) {
        *strrchr(found, '/') = 0;
        h->intrinsics_include = found;
    }
}

bool host_has_native_runtime(const Host &h)
{
    if (!strcmp(h.os, "darwin"))
        return true; /* libSystem is the linker's own business */
    return (!strcmp(h.cpu, "x86_64") || !strcmp(h.cpu, "aarch64")) &&
           !strcmp(h.os, "linux") && h.crt1 && h.crti && h.crtn && h.crtbegin &&
           h.crtend && h.libc_nonshared && h.libgcc && h.libgcc_s && h.libm &&
           h.libc;
}

bool host_runs_native_c(const Host &h)
{
    if (!strcmp(
            h.os,
            "windows")) /* (the C runtime is the system's: UCRT through LIB) */
        return !strcmp(h.cpu, "x86_64");
    return host_has_native_runtime(h);
}

bool host_has_runtime(const Host &h)
{
    return !strcmp(h.cpu, "x86_64") && host_has_native_runtime(h);
}

} // namespace vtest_suite
