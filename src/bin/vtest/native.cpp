#include "native.h"
#include "check.h"
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

/* link in a child (vlink keeps process-wide state); its diagnostics go to the file */
bool link_program(const Host &h, const char *directory, const char *image,
                  const char *log, char **objects, int object_count,
                  char **extra, int extra_count, bool pie, bool static_link)
{
    pid_t child = fork();
    if (child < 0)
        return false;
    if (child == 0) {
        Array<char *> a;
        a.add() = text_dup("vlink");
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
        /* the linker as a program of its own: this process may have threads, and a fork of them cannot run vlink's pool */
        if (chdir(directory) != 0)
            _exit(1);
        int log_fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        dup2(log_fd, 2);
        std::array<char, 4096> self = {};
        ssize_t n = readlink("/proc/self/exe", self.data(), self.size() - 1);
        if (n > 0) {
            char *slash = strrchr(self.data(), '/');
            if (slash) {
                *slash = 0;
                a.v[0] = text_format("%s/vlink", self.data());
            }
        }
        /* VTEST_LINKER=ld.lld: the same line by another linker, as the checked-in outputs were taken */
        if (const char *other = getenv("VTEST_LINKER")) {
            char *found = tool_path(other);
            if (found)
                a.v[0] = found;
        }
        execv(a.v[0], a.v);
        _exit(127);
    }
    int ws = 0;
    waitpid(child, &ws, 0);
    return WIFEXITED(ws) && WEXITSTATUS(ws) == 0;
}

} // namespace

void native_run(const char *image, const char *out, NativeResult *r)
{
    pid_t child = fork();
    if (child == 0) {
        int fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int in = open("/dev/null", O_RDONLY);
        dup2(in, 0);
        dup2(fd, 1);
        dup2(fd, 2);
        alarm(20);
        if (const char *qemu = getenv("VTEST_QEMU_BIN")) {
            /* an arm64 image on another CPU (VTEST_QEMU): qemu-user against the cross sysroot, as `vtest run` */
            const char *sysroot = getenv("VTEST_QEMU_SYSROOT");
            if (!sysroot)
                sysroot = "/usr/aarch64-linux-gnu";
            execlp(qemu, qemu, "-cpu", "max", "-L", sysroot, image,
                   static_cast<char *>(nullptr));
            _exit(127);
        }
        execl(image, image, static_cast<char *>(nullptr));
        _exit(127);
    }
    int ws = 0;
    waitpid(child, &ws, 0);
    r->exit_code = 128 + WTERMSIG(ws);
    if (WIFEXITED(ws))
        r->exit_code = WEXITSTATUS(ws);
    size_t n = 0;
    r->output = file_text(out, &n);
    if (!r->output)
        r->output = text_dup("");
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
