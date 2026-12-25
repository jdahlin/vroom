#include "native.h"

#include "check.h"
#include <host/posix.h>
#include "port/fd.h"
#include "port/path.h"
#include "port/process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool link_run(Array<char *> &a, const char *directory, const char *log);

/* link in a child (vlink keeps process-wide state); its diagnostics go to the file */
bool link_program(const Host &h, const char *directory, const char *image,
                  const char *log, char **objects, int object_count,
                  char **extra, int extra_count, bool pie, bool static_link)
{
    Array<char *> a;
    a.add() = text_dup("vlink");
    if (!strcmp(
            h.os,
            "windows")) { /* link.exe's command line; the libraries are on LIB */
        a.add() = text_dup("/nologo");
        a.add() = text_format("/OUT:%s", image);
        a.add() = text_dup("/SUBSYSTEM:CONSOLE");
        for (int i = 0; i < object_count; i++)
            a.add() = objects[i];
        for (int i = 0; i < extra_count; i++)
            a.add() = extra[i];
        for (const char *lib : {"msvcrt.lib", "vcruntime.lib", "ucrt.lib",
                                "kernel32.lib", "legacy_stdio_definitions.lib"})
            a.add() = text_dup(lib);
        a.add() = nullptr;
        return link_run(a, directory, log);
    }
    if (!strcmp(
            h.os,
            "darwin")) { /* a Mach-O program: vlink picks the format from the objects; libSystem, no crt files */
        a.add() = text_dup("-o");
        a.add() = text_dup(image);
        for (int i = 0; i < object_count; i++)
            a.add() = objects[i];
        for (int i = 0; i < extra_count; i++)
            a.add() = extra[i];
        a.add() = text_dup("-lc");
        a.add() = nullptr;
        return link_run(a, directory, log);
    }
    char *start = h.crt1, *begin = h.crtbegin, *end = h.crtend;
    a.add() = text_dup("-no-pie");
    if (pie) {
        a[1] = text_dup("-pie");
        start = h.scrt1;
        begin = h.crtbegin_s;
        end = h.crtend_s;
    }
    a.add() = text_dup("-o");
    a.add() = text_dup(image);
    a.add() = text_dup("--eh-frame-hdr");
    if (static_link) { /* no loader: crtbeginT.o and the archives */
        a[1] = text_dup("-static");
        begin = h.crtbegin_t;
    } else {
        a.add() = text_dup("--dynamic-linker");
        a.add() = text_dup(h.dynamic_linker);
    }
    a.add() = start;
    a.add() = h.crti;
    a.add() = begin;
    for (int i = 0; i < object_count; i++)
        a.add() = objects[i];
    for (int i = 0; i < extra_count; i++)
        a.add() = extra[i];
    if (static_link) {
        a.add() = text_dup("--start-group");
        a.add() = h.libgcc;
        a.add() = h.libgcc_eh;
        a.add() = h.libc_a;
        a.add() = text_dup("--end-group");
    } else {
        a.add() = h.libgcc;
        a.add() = h.libgcc_s;
        a.add() = h.libm;
        a.add() = h.libc;
        a.add() = h.libc_nonshared;
    }
    a.add() = end;
    a.add() = h.crtn;
    a.add() = nullptr;
    return link_run(a, directory, log);
}

} // namespace

namespace
{

/* the linker as a program of its own */
bool link_run(Array<char *> &a, const char *directory, const char *log)
{
    /* this process has threads, and vlink keeps process-wide state */
    int log_fd = port::file_create(log);
    std::array<char, 4096> self = {};
    if (port::process_executable(self.data(), self.size()) > 0) {
        char *slash = port::path_last_separator(self.data());
        if (slash) {
            *slash = 0;
#ifdef _WIN32
            a.v[0] = text_format("%s/vlink.exe", self.data());
#else
            a.v[0] = text_format("%s/vlink", self.data());
#endif
        }
    }
    /* VTEST_LINKER=ld.lld: the same line by another linker, as the checked-in outputs were taken */
    if (const char *other = getenv("VTEST_LINKER")) {
        char *found = tool_path(other);
        if (found)
            a.v[0] = found;
    }
    int status = port::process_run_in(a.v[0], a.v, directory, log_fd);
    port::file_close(log_fd);
    return status == 0;
}

} // namespace

void native_run(const char *image, const char *out, NativeResult *r)
{
    int fd = port::file_create(out);
    int in = port::file_open_read(port::NULL_DEVICE);
    std::array<char *, 8> argv = {};
    const char *program = image;
    size_t k = 0;
    if (const char *qemu = getenv("VTEST_QEMU_BIN")) {
        /* an arm64 image on another CPU (VTEST_QEMU): qemu-user against the cross sysroot, as `vtest run` */
        const char *sysroot = getenv("VTEST_QEMU_SYSROOT");
        if (!sysroot)
            sysroot = "/usr/aarch64-linux-gnu";
        program = qemu;
        argv[k++] = const_cast<char *>(qemu);
        argv[k++] = const_cast<char *>("-cpu");
        argv[k++] = const_cast<char *>("max");
        argv[k++] = const_cast<char *>("-L");
        argv[k++] = const_cast<char *>(sysroot);
    }
    bool blocking = false; /* (image-run sets its own alarm) */
#ifdef __APPLE__
    /* a Mach-O image through `vtest image-run`: vtest's own signature is checked once, a new image's at every first
       launch (30 ms and more); the loader declines what it cannot run and execs it */
    std::array<char, 4096> self = {};
    if (!getenv("VTEST_EXEC") && !getenv("VTEST_QEMU_BIN") &&
        port::process_executable(self.data(), self.size()) > 0) {
        program = self.data();
        argv[k++] = self.data();
        argv[k++] = const_cast<char *>("--internal");
        argv[k++] = const_cast<char *>("image-run");
        blocking = true;
    }
#endif
    argv[k++] = const_cast<char *>(image);
    port::ChildProcess child;
    port::ChildExit how;
    r->exit_code = 127;
    if (port::process_start(program, argv.data(), &child, nullptr, in, fd,
                            fd)) {
        int wait_milliseconds = 20000;
        if (blocking)
            wait_milliseconds = -1;
        if (!port::process_wait(&child, wait_milliseconds,
                                &how)) { /* (the 20 s alarm) */
            port::process_kill(&child);
            how.code = 0;
            how.signal = 14;
            r->timed_out = true;
        }
        r->exit_code = how.code;
        r->signal = how.signal;
        if (how.signal)
            r->exit_code = 128 + how.signal;
    }
    port::file_close(in);
    port::file_close(fd);
    size_t n = 0;
    r->output = file_text(out, &n);
    if (!r->output)
        r->output = text_dup("");
}

char *native_link_shared(const Host &h, const char *directory,
                         const char *image, char **objects, int object_count)
{
    Array<char *> a;
    char *log = text_format("%s.link", image);
    a.add() = text_dup("vlink");
    a.add() = text_dup("-shared");
    a.add() = text_dup("-o");
    a.add() = text_dup(image);
    for (int i = 0; i < object_count; i++)
        a.add() = objects[i];
    a.add() = h.libc;
    a.add() = text_dup(h.dynamic_linker); /* __tls_get_addr is the loader's */
    a.add() = nullptr;
    if (link_run(a, directory, log))
        return nullptr;
    size_t n = 0;
    char *text = file_text(log, &n);
    return text_format("link failed: %.400s", text_or_empty(text));
}

NativeResult native_link_and_run(const Host &h, const char *directory,
                                 const char *name, char **objects,
                                 int object_count, char **extra,
                                 int extra_count, bool pie, bool static_link)
{
    NativeResult r;
    char *image = text_format("%s/%s.exe", directory, name);
    char *log = text_format("%s/%s.link", directory, name);
    char *out = text_format("%s/%s.out", directory, name);
    if (!link_program(h, directory, image, log, objects, object_count, extra,
                      extra_count, pie, static_link)) {
        size_t n = 0;
        char *text = file_text(log, &n);
        r.why = text_format("link failed: %.400s", text_or_empty(text));
        return r;
    }
    native_run(image, out, &r);
    return r;
}

} // namespace vtest_suite
