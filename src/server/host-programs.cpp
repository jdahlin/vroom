/* Build native host programs with the compiler and linker in this process. */
#include "port/fd.h"
#include "port/path.h"
#include <array>
#include <limits.h>
#include "common/attributes.h"
#include "vccd-internal.h"
#include "common/span.h"

namespace vccd
{

/* options that take the next argv entry */
static bool host_option_takes_value(const char *a)
{
    static constexpr const char *const w[] = {
        "-o",      "-include",  "-isystem", "-iquote", "-idirafter", "-x",
        "-MF",     "-MT",       "-MQ",      "-I",      "-D",         "-U",
        "-L",      "-l",        "-imacros", "-mllvm",  "--param",    "-arch",
        "-target", "-isysroot", nullptr};
    for (const char *const *p = w; *p; p++)
        if (!strcmp(a, *p))
            return true;
    return false;
}

static bool host_is_source(const char *a)
{
    size_t n = strlen(a);
    return n > 2 && a[n - 2] == '.' &&
           (a[n - 1] == 'c' || a[n - 1] == 'S' || a[n - 1] == 's');
}

#if defined(__linux__) && defined(__GLIBC__)
#if defined(__x86_64__)
#define HOST_LIBRARY_DIR "/usr/lib/x86_64-linux-gnu"
#define HOST_INTERPRETER "/lib64/ld-linux-x86-64.so.2"
#elif defined(__aarch64__)
#define HOST_LIBRARY_DIR "/usr/lib/aarch64-linux-gnu"
#define HOST_INTERPRETER "/lib/ld-linux-aarch64.so.1"
#endif
#endif

#ifdef HOST_INTERPRETER
static int host_linux_startup(const struct vccd::Request *r, char **lav, int nl,
                              bool pie)
{
    /* glibc supplies _start and the init/fini fragments. Resolve user -L
     * directories before the distribution's multiarch or lib64 directory. */
    for (int i = 1; i < r->argc; i++) {
        const char *a = r->argv[i];
        if (!strncmp(a, "-L", 2)) {
            lav[nl++] = VUNCONST(char *, a);
            if (!a[2] && i + 1 < r->argc)
                lav[nl++] = r->argv[++i];
        } else if (vccd::host_option_takes_value(a))
            i++;
    }
    lav[nl++] = VUNCONST(char *, "-L" HOST_LIBRARY_DIR);
    lav[nl++] = VUNCONST(char *, "-L/usr/lib64");
    lav[nl++] = VUNCONST(char *, "-L/usr/lib");
    lav[nl++] = VUNCONST(char *, "--dynamic-linker");
    lav[nl++] = VUNCONST(char *, HOST_INTERPRETER);
    if (pie)
        lav[nl++] = VUNCONST(char *, "-pie");
    lav[nl++] = VUNCONST(char *, (pie ? "-l:Scrt1.o" : "-l:crt1.o"));
    lav[nl++] = VUNCONST(char *, "-l:crti.o");
    return nl;
}
#endif

static int host_link(const struct vccd::Request *r, int argc, char **argv)
{
#if defined(HOST_INTERPRETER) && defined(__aarch64__)
    /* vlink currently reads shared libraries only for x86-64 ELF. */
    struct vccd::Request link = *r;
    link.argc = argc;
    link.argv = argv;
    return vccd::program_spawn(&link, "/usr/bin/ld");
#else
    return vccd::linker_run_in_process(r, argc, argv);
#endif
}

VPRIV int host_program_compile(const struct vccd::Request *r)
{
    bool compile_only = false;
    const char *out = "a.out";
    int nsrc = 0;
#ifdef HOST_INTERPRETER
    bool pie = false;
#endif

#if !defined(__APPLE__) && !defined(HOST_INTERPRETER)
    vccd::request_message_write(
        r, "%s: error: %s\n", "host programs are not supported on this system");
    return 1;
#endif
    for (int i = 1; i < r->argc; i++) {
        const char *a = r->argv[i];
        if (!strncmp(a, "--target=", 9) || !strcmp(a, "-target")) {
            /* a target job vcc does not take (vccd_request_is_compile, vccd_request_is_preprocess): no fallback */
            const char *selected;
            if (a[1] == '-') {
                selected = a + 9;
            } else {
                selected = "?";
            }
            vccd::request_message_write(
                r, "%s: error: unsupported job for target '%s'\n", selected);
            return 1;
        }
#ifdef HOST_INTERPRETER
        if (!strcmp(a, "-pie") || !strcmp(a, "-no-pie"))
            pie = !strcmp(a, "-pie");
#endif
        if (!strcmp(a, "-c") || !strcmp(a, "-S") || !strcmp(a, "-E") ||
            !strcmp(a, "-fsyntax-only") || !strcmp(a, "-M") ||
            !strcmp(a, "-MM"))
            compile_only = true;
        else if (!strcmp(a, "-o") && i + 1 < r->argc)
            out = r->argv[i + 1];
        else if (!strncmp(a, "-o", 2) && a[2])
            out = a + 2;
        else if (!strcmp(a, "-") || (a[0] != '-' && vccd::host_is_source(a)))
            nsrc++;
        if (a[0] == '-' && vccd::host_option_takes_value(a))
            i++;
    }
    if (compile_only) {
        driver::Environment e = {.cwd = r->cwd,
                                 .outfd = r->fds[1],
                                 .errfd = r->fds[2],
                                 .envp = r->envp,
                                 .infd = r->fds[0]};
        int status = vccd::cxx_prefix_compile(r->argc, r->argv, &e);
        if (status >= 0)
            return status;
        return driver::job_run(r->argc, r->argv, &e);
    }

    /* compile + link: the compile options, then per source "-c SRC -o TMP" */
    char **cav = static_cast<char **>(
        malloc((static_cast<size_t>(r->argc) + 8) * sizeof(char *)));
    char **lav = static_cast<char **>(
        malloc((static_cast<size_t>(r->argc) + 20) * sizeof(char *)));
    using TempPath = char[sizeof("/tmp/vcc-host-XXXXXX")];
    auto *tmp = static_cast<TempPath *>(
        calloc(static_cast<size_t>(nsrc), sizeof(TempPath)));
    int status = 0, nc = 1, nl = 3, ntmp = 0, source_slot = 0;

    if (!cav || !lav || (nsrc && !tmp)) {
        free(cav);
        free(lav);
        free(tmp);
        return 1;
    }
    cav[0] = static_cast<char *>(r->argv[0]);
    lav[0] = "vld";
    lav[1] = "-o";
    lav[2] = VUNCONST(char *, out);
#ifdef HOST_INTERPRETER
    nl = vccd::host_linux_startup(r, lav, nl, pie);
#endif
    for (int i = 1; i < r->argc; i++) {
        const char *a = r->argv[i];
        if (!strcmp(a, "-o") && i + 1 < r->argc) {
            i++;
            continue;
        }
        if (!strncmp(a, "-o", 2) && a[2])
            continue;
        if (!strncmp(a, "-l", 2) || !strncmp(a, "-L", 2)) {
#ifdef HOST_INTERPRETER
            if (a[1] == 'L') {
                if (!a[2] && i + 1 < r->argc)
                    i++;
                continue;
            }
#endif
            lav[nl++] = VUNCONST(char *, a);
            if (!a[2] && i + 1 < r->argc)
                lav[nl++] = static_cast<char *>(r->argv[++i]);
            continue;
        }
        if (!strncmp(a, "-fuse-ld=", 9) || !strcmp(a, "-pie") ||
            !strcmp(a, "-no-pie"))
            continue;
        /* CMake's default Darwin executable link line (ld64 defaults vld
           needs no help to match): harmless to vld's own output */
        if (!strcmp(a, "-Wl,-search_paths_first") ||
            !strcmp(a, "-Wl,-headerpad_max_install_names"))
            continue;
        if (!strncmp(a, "-Wl,", 4)
#ifdef HOST_INTERPRETER
            || !strcmp(a, "-static") || !strcmp(a, "-shared") ||
            !strcmp(a, "-nostdlib") || !strcmp(a, "-nostartfiles") ||
            !strcmp(a, "-nodefaultlibs") || !strcmp(a, "-Xlinker") ||
            !strncmp(a, "--sysroot", 9)
#endif
        ) {
            vccd::request_message_write(
                r, "%s: error: host link option '%s' is not supported\n", a);
            status = 1;
            goto done;
        }
        if (a[0] == '-' && a[1]) {
            cav[nc++] = VUNCONST(char *, a);
            if (vccd::host_option_takes_value(a) && i + 1 < r->argc)
                cav[nc++] = static_cast<char *>(r->argv[++i]);
            continue;
        }
        if (!strcmp(a, "-") || vccd::host_is_source(a)) {
            lav[nl++] = tmp[source_slot++];
            continue;
        }
        lav[nl++] = VUNCONST(char *, a); /* an object */
    }
    for (int i = 1; i < r->argc && !status; i++) {
        const char *a = r->argv[i];
        if (a[0] == '-' && a[1]) {
            if (vccd::host_option_takes_value(a))
                i++;
            continue;
        }
        if (strcmp(a, "-") && !vccd::host_is_source(a))
            continue;
        strcpy(tmp[ntmp], "/tmp/vcc-host-XXXXXX");
        int fd = mkstemp(tmp[ntmp]);
        if (fd < 0) {
            vccd::request_message_write(
                r, "%s: error: cannot create temporary object: %s\n",
                strerror(errno));
            status = 1;
            break;
        }
        port::file_close(fd);
        int k = nc;
        cav[k++] = "-c";
        cav[k++] = VUNCONST(char *, a);
        cav[k++] = "-o";
        cav[k++] = tmp[ntmp];
        cav[k] = nullptr;
        ntmp++;
        driver::Environment e = {.cwd = r->cwd,
                                 .outfd = r->fds[1],
                                 .errfd = r->fds[2],
                                 .envp = r->envp,
                                 .infd = r->fds[0]};
        status = driver::job_run(k, cav, &e);
    }
#ifdef HOST_INTERPRETER
    /* PT_GNU_EH_FRAME: libvcc's unwinder finds the program's frames through it */
    static std::array<char, 16> eh_frame_hdr{"--eh-frame-hdr"};
    lav[nl++] = eh_frame_hdr.data();
    /* libvcc.a beside this program: libgcc's 128-bit division, __dso_handle */
    static thread_local std::array<char, PATH_MAX> libvcc;
    if (port::executable_path(libvcc.data(), libvcc.size())) {
        char *slash = port::path_last_separator(libvcc.data());

        if (slash &&
            static_cast<size_t>(slash - libvcc.data()) + 9 < libvcc.size()) {
            strcpy(slash, "/libvcc.a");
            if (!port::path_access(libvcc.data(), port::ACCESS_READ))
                lav[nl++] = libvcc.data();
        }
    }
    lav[nl++] = VUNCONST(char *, "-lc");
    lav[nl++] = VUNCONST(char *, "-l:crtn.o");
#endif
    lav[nl] = nullptr;
    if (!status)
        status = vccd::host_link(r, nl, lav);
done:
    for (auto &path : common::vspan(tmp, ntmp))
        port::path_remove(path);
    free(cav);
    free(lav);
    free(tmp);
    return status;
}

} // namespace vccd
