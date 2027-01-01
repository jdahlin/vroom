/*
 * Native programs for check suites: objects linked against the host's glibc by vlink (in process, in a
 * forked child) and run, with the exit status and standard output captured.  The link line is the one of
 * `vtest build` (crt files, libgcc, libgcc_s, libc, libc_nonshared).
 */
#ifndef VCC_BIN_VTEST_NATIVE_H
#define VCC_BIN_VTEST_NATIVE_H

#include "suite.h"

namespace vtest_suite
{

struct NativeResult {
    int exit_code = -1;     /* -1: did not run; 128 + n: killed by signal n */
    int signal = 0;         /* the signal that ended it (SIGILL ...), else 0 */
    bool timed_out = false; /* killed at the time limit */
    char *output =
        nullptr;         /* standard output then error, malloc'ed, NUL-ended */
    char *why = nullptr; /* the link or start-up failure, else null */
};

/* --qemu: runs arm64 images on another CPU, against the sysroot; null: none */
extern const char *native_qemu, *native_sysroot;
/* --linker: links with vlink's command line in its place; null: vlink */
extern const char *native_linker;
/* run an image (inherits the environment): exit code and the captured output file */
void native_run(const char *image, const char *out, NativeResult *r);

/* extra: more linker inputs (objects, -z now ...); pie: -pie, else -no-pie; static_link: -static against libc.a */
NativeResult native_link_and_run(const Host &h, const char *directory,
                                 const char *name, char **objects,
                                 int object_count, char **extra,
                                 int extra_count, bool pie,
                                 bool static_link = false);

/* a shared object of the objects against the host's libc (which brings the loader's __tls_get_addr); null when it
   linked, else the linker's log */
char *native_link_shared(const Host &h, const char *directory,
                         const char *image, char **objects, int object_count);

} // namespace vtest_suite

#endif
