/*
 * dispatch.c: which kind of request goes where.  vccd_request_handle() is the single entry every request passes,
 * both from a connection (worker.c) and from a recipe's tool call (recipe.c).
 *
 * The order of the tests in vccd_request_dispatch is the specification: the tool name first (sh, var/ar, nm,
 * objcopy, vld/ld), then vcc's own queries (--version, -dumpmachine, -print-file-name, --explain,
 * --fix, --vccd-diagnostics), toolchain probes answered from capabilities.c, -E, host programs, and last the compiles, which vcc takes itself and, when a
 * backend is configured, falls back to it for a TU vcc fails on.  Each branch names its kind in
 * *kind (the log and the counters use it) and returns the exit status to send back; a branch that
 * needs the client's umask relies on vccd_request_handle() setting driver_client_umask from VCC_UMASK first.  Without
 * --backend-sock nothing is forwarded: a request vcc cannot do fails, with vcc's diagnostics.  A
 * compile that succeeded gets the fixdep step (vccd_compile_fixdep_after) in vccd_request_handle().
 */
#include "common/attributes.h"
#include "vccd-internal.h"
#include "common/span.h"

namespace vccd
{

static int request_dispatch(const struct vccd::Request *r, const char **kind);

/* driver_mingw_link_run's linker: ld_main with the request's cwd and stderr */
static int mingw_link(int argc, char **argv, void *ctx)
{
    return vccd::linker_run_in_process(
        static_cast<const struct vccd::Request *>(ctx), argc, argv);
}

VPRIV int request_handle(const struct vccd::Request *r, const char **kind)
{
    int status;

    driver::client_umask =
        -1; /* the shim sends VCC_UMASK; outputs then get 0666 & ~umask */
    for (char **e = r->envp; *e; e++)
        if (!strncmp(*e, "VCC_UMASK=", 10))
            driver::client_umask =
                static_cast<int>(strtoul(*e + 10, nullptr, 8) & 0777);
    status = vccd::request_dispatch(r, kind);

    if (!strcmp(*kind, "cc-own") || !strcmp(*kind, "cc") ||
        !strcmp(*kind, "cc-fallbk") || !strcmp(*kind, "cc-link") ||
        !strcmp(*kind, "cc-host"))
        status = vccd::compile_fixdep_after(r, status);
    return status;
}

VPRIV int recipe_run(const struct vccd::Request *r);

static int request_dispatch(const struct vccd::Request *r, const char **kind)
{
    int probe;

    if (!strcmp(r->tool, "sh")) {
        /* vsh: a recipe, run here if rsh knows all of it */
        int st = vccd::recipe_run(r);

        if (st == SHELL_DECLINE) {
            *kind = "sh-decl";
        } else {
            *kind = "sh";
        }
        atomic_fetch_add(st == SHELL_DECLINE ? &vccd::recipe_declined_count
                                             : &vccd::recipe_count,
                         1);
        if (st == SHELL_DECLINE) {
            return VCCD_STATUS_DECLINE;
        } else {
            return st;
        }
    }
    if (!strcmp(r->tool, "vcc")) {
        const char *dg = vccd::request_environment_get(r, "VCC_DELEGATE");

        if (dg && *dg)
            return vccd::compile_delegate(r, dg, kind);
    }
    if (!strcmp(r->tool, "var") || !strcmp(r->tool, "ar") ||
        !strcmp(r->tool, "llvm-ar")) {
        /* the archiver: thin archives written here (ar.c), never llvm-ar */
        *kind = "ar";
        atomic_fetch_add(&vccd::archive_count, 1);
        return utils::run(r->cwd, r->argc, r->argv, r->fds[1], r->fds[2]);
    }
    if (!strcmp(r->tool, "vcc-nm") || !strcmp(r->tool, "vcc-objcopy")) {
        /* ld/objcopy.cpp in this thread: the build's nm and objcopy, not llvm's */
        if (r->tool[4] == 'n') {
            *kind = "nm";
        } else {
            *kind = "objcopy";
        }
        atomic_fetch_add(&vccd::objcopy_count, 1);
        return vccd::objcopy_run(r, r->tool[4] == 'n');
    }
    if (!strcmp(r->tool, "vld") || !strcmp(r->tool, "ld")) {
        if (vccd::probe_ld_is_query(r)) {
            *kind = "ld-probe";
            atomic_fetch_add(&vccd::probe_count, 1);
            return vccd::probe_ld_answer(r);
        }
        if (r->argc == 2 &&
            (!strcmp(r->argv[1], "-v") || !strcmp(r->argv[1], "--version"))) {
            *kind = "ld-version";
            atomic_fetch_add(&vccd::probe_count, 1);
            if (vccd::fd_write_full(
                    r->fds[1], vccd::capabilities_ld_version_text,
                    strlen(vccd::capabilities_ld_version_text))) {
                return 0;
            } else {
                return 1;
            }
        }
        for (int i = 1; i < r->argc; i++)
            if (vccd::capabilities_ld_option_is_rejected(
                    r->argv[i], i + 1 < r->argc ? r->argv[i + 1] : nullptr)) {
                *kind = "ld-reject";
                atomic_fetch_add(&vccd::probe_count, 1);
                vccd::request_message_write(
                    r, "%s: error: unsupported option '%s'\n",
                    strcmp(r->argv[i], "-z") ? r->argv[i] : r->argv[i + 1]);
                return 1;
            }
        if (vccd::linker_backend) { /* --ld PROG */
            atomic_fetch_add(&vccd::spawn_count, 1);
            *kind = "ld-spawn";
            return vccd::program_spawn(r, vccd::linker_backend);
        }
        /* links: vld (ld/ld.cpp) in this thread */
        *kind = "ld";
        atomic_fetch_add(&vccd::link_count, 1);
        return vccd::linker_run(r);
    }
    if (r->argc == 2 && !strcmp(r->argv[1], "--version")) {
        *kind = "cc-version";
        atomic_fetch_add(&vccd::probe_count, 1);
        if (vccd::fd_write_full(r->fds[1], vccd::capabilities_cc_version_text,
                                strlen(vccd::capabilities_cc_version_text))) {
            return 0;
        } else {
            return 1;
        }
    }
    if (r->argc == 3 && !strcmp(r->argv[2], "-dumpmachine") &&
        !strncmp(r->argv[1], "--target=", 9) && !strchr(r->argv[1], ' ')) {
        /* the target triple normalized as clang: arch-os-env gets the vendor "unknown" */
        const char *t = r->argv[1] + 9, *d1 = strchr(t, '-'),
                   *d2 = d1 ? strchr(d1 + 1, '-') : nullptr;
        char line[512];
        int n;

        *kind = "cc-print";
        atomic_fetch_add(&vccd::probe_count, 1);
        if (d2 && !strchr(d2 + 1, '-') && !strncmp(d1 + 1, "linux", 5))
            n = snprintf(line, sizeof line, "%.*s-unknown%s\n",
                         static_cast<int>(d1 - t), t, d1);
        else
            n = snprintf(line, sizeof line, "%s\n", t);
        if (n >= 0 && n < static_cast<int>(sizeof line) &&
            vccd::fd_write_full(r->fds[1], line, static_cast<size_t>(n))) {
            return 0;
        } else {
            return 1;
        }
    }
    if (r->argc == 2 && !strncmp(r->argv[1], "-print-file-name=", 17)) {
        const char *name = r->argv[1] + 17;
        char line[4096];
        int n;

        *kind = "cc-print";
        atomic_fetch_add(&vccd::probe_count, 1);
        const char *selected_2;
        if (strcmp(name, "include")) {
            selected_2 = name;
        } else {
            selected_2 = vccd::capabilities_resource_include;
        }
        n = snprintf(line, sizeof(line), "%s\n", selected_2);
        if (n >= 0 && n < static_cast<int>(sizeof(line)) &&
            vccd::fd_write_full(r->fds[1], line, static_cast<size_t>(n))) {
            return 0;
        } else {
            return 1;
        }
    }
    for (int i = 1; i < r->argc; i++)
        if (!strcmp(r->argv[i], "--explain") ||
            !strncmp(r->argv[i], "--explain=", 10) ||
            !strcmp(r->argv[i], "--fix")) {
            /* vcc's own: the client's output and diagnostics, no clang to fall back to */
            driver::Environment e = {.cwd = r->cwd,
                                     .outfd = r->fds[1],
                                     .errfd = r->fds[2],
                                     .envp = r->envp,
                                     .infd = r->fds[0]};

            if (r->argv[i][2] == 'e') {
                *kind = "cc-explain";
            } else {
                *kind = "cc-fix";
            }
            atomic_fetch_add(&vccd::compile_count, 1);
            return driver::job_run(r->argc, r->argv, &e);
        }
    if (r->argc == 2 && !strncmp(r->argv[1], "--vccd-diagnostics", 18) &&
        (!r->argv[1][18] || r->argv[1][18] == '=')) {
        *kind = "cc-diags";
        atomic_fetch_add(&vccd::probe_count, 1);
        char *what_2;
        if (r->argv[1][18]) {
            what_2 = r->argv[1] + 19;
        } else {
            what_2 = nullptr;
        }
        return vccd::diagnostics_query(what_2, r->fds[1], r->fds[2]);
    }
    probe = vccd::probe_kind_classify(r);
    if (probe) {
        static const char *const names[] = {"", "cc-probe", "as-probe",
                                            "src-probe", "link-probe"};

        *kind = names[probe];
        atomic_fetch_add(&vccd::probe_count, 1);
        return vccd::probe_cc_answer(r, probe);
    }
    bool banner = vccd::request_is_version_banner(
        r); /* `cc [--target=T] -v` alone: the banner configure scripts read */
    if (banner || vccd::request_is_preprocess(r)) {
        driver::Environment e = {.cwd = r->cwd,
                                 .outfd = r->fds[1],
                                 .errfd = r->fds[2],
                                 .envp = r->envp,
                                 .infd = r->fds[0]};

        if (banner) {
            *kind = "cc-version";
        } else {
            *kind = "cc-E";
        }
        atomic_fetch_add(banner ? &vccd::probe_count : &vccd::preprocess_count,
                         1);
        return driver::job_run(r->argc, r->argv, &e);
    }
    if (vccd::backend_socket && vccd::request_is_host_link(r)) {
        /* vcc compiles, the backend links the object with the command's options */
        const char *in = vccd::request_input_find(r), *out = nullptr,
                   *td = getenv("TMPDIR");
        char tmp[4096],
            **av = static_cast<char **>(
                malloc(static_cast<size_t>(r->argc + 4) * sizeof(char *))),
            **lv;
        bool deps = false, mt = false;
        int n = 0, ln = 0, fd, st;
        int selected_3;
        if (vccd::log_requests) {
            selected_3 = 2;
        } else {
            selected_3 = -1;
        }
        driver::Environment e = {.cwd = r->cwd,
                                 .outfd = r->fds[1],
                                 .errfd = selected_3,
                                 .envp = r->envp,
                                 .infd = r->fds[0]};

        const char *selected_4;
        if (td && *td) {
            selected_4 = td;
        } else {
            selected_4 = "/tmp";
        }
        snprintf(tmp, sizeof(tmp), "%s/vccd-%s-XXXXXX.o", selected_4, "host");
        if (!av || (fd = mkstemps(tmp, 2)) < 0) {
            free(av);
            goto plain;
        }
        close(fd);
        lv = static_cast<char **>(
            malloc(static_cast<size_t>(r->argc + 1) * sizeof(char *)));
        for (int i = 0; i < r->argc; i++) {
            const char *a = r->argv[i];

            if (!strcmp(a, "-o") && i + 1 < r->argc)
                out = r->argv[i + 1];
            deps |= !strncmp(a, "-Wp,-MMD,", 9) || !strncmp(a, "-Wp,-MD,", 8) ||
                    !strcmp(a, "-MD") || !strcmp(a, "-MMD");
            mt |= !strcmp(a, "-MT") || !strcmp(a, "-MQ");
        }
        /* the compile: -c into the temporary; the dependency target stays the program, as clang's */
        for (int i = 0; i < r->argc; i++) {
            if (!strcmp(r->argv[i], "-o") && i + 1 < r->argc) {
                av[n++] = r->argv[i++];
                av[n++] = tmp;
                continue;
            }
            av[n++] = r->argv[i];
        }
        av[n++] = "-c";
        if (deps && !mt)
            av[n++] = "-MT", av[n++] = VUNCONST(char *, out);
        av[n] = nullptr;
        if (lv && driver::job_run(n, av, &e) == 0) {
            /* the link: the object for the source, no dependency options */
            for (int i = 0; i < r->argc; i++) {
                const char *a = r->argv[i];

                if (!strncmp(a, "-Wp,-M", 6) || !strcmp(a, "-MD") ||
                    !strcmp(a, "-MMD") || !strcmp(a, "-MP"))
                    continue;
                if ((!strcmp(a, "-MF") || !strcmp(a, "-MT") ||
                     !strcmp(a, "-MQ")) &&
                    i + 1 < r->argc) {
                    i++;
                    continue;
                }
                if (a == in) {
                    lv[ln++] = tmp;
                } else {
                    lv[ln++] = r->argv[i];
                }
            }
            lv[ln] = nullptr;
            atomic_fetch_add(&vccd::compile_count, 1);
            atomic_fetch_add(&vccd::forward_count, 1);
            *kind = "cc-link";
            st = vccd::backend_forward_argv(r, ln, lv);
            unlink(tmp);
            free(av);
            free(lv);
            return st;
        }
        unlink(tmp);
        free(av);
        free(lv);
        atomic_fetch_add(&vccd::fallback_count, 1);
        if (vccd::log_requests)
            fprintf(stderr, "vccd fallback to clang: %s\n", in);
        *kind = "cc-fallbk";
        atomic_fetch_add(&vccd::forward_count, 1);
        return vccd::backend_forward(r, vccd::backend_socket);
    }
plain:
    if (driver::mingw_link_wanted(r->argc, r->argv)) {
        /* Windows x64: vcc compiles, vlink (ld_main, this process) links with libvccrt.a */
        driver::Environment e = {.cwd = r->cwd,
                                 .outfd = r->fds[1],
                                 .errfd = r->fds[2],
                                 .envp = r->envp,
                                 .infd = r->fds[0]};
        int status = driver::mingw_link_run(
            r->argc, r->argv, &e, vccd::mingw_link,
            const_cast<void *>(static_cast<const void *>(r)));

        *kind = "cc-link";
        atomic_fetch_add(status ? &vccd::failure_count : &vccd::link_count, 1);
        return status;
    }
    if (vccd::request_is_compile(r) && !vccd::backend_socket) {
        /* no fallback: what vcc cannot compile fails, with vcc's diagnostics */
        int status = vccd::compile_in_process(r, nullptr, 0, true);

        *kind = "cc-own";
        atomic_fetch_add(status ? &vccd::failure_count : &vccd::compile_count,
                         1);
        return status;
    }
    if (vccd::request_is_compile(r)) {
        bool in_stdin = !strcmp(vccd::request_input_find(r), "-");
        char *src = nullptr;
        size_t len = 0;
        int st;

        if (in_stdin) {
            /* read here: a fallback to clang needs the same bytes */
            if (vccd::fd_read_all(r->fds[0], &src, &len)) {
                free(src);
                vccd::request_message_write(r, "%s: error: %s\n",
                                            "cannot read stdin");
                return 1;
            }
        }
        if ((st = vccd::compile_in_process(r, src, len, false)) == 0) {
            free(src);
            *kind = "cc-own";
            atomic_fetch_add(&vccd::compile_count, 1);
            return 0;
        }
        atomic_fetch_add(&vccd::fallback_count, 1);
        if (vccd::log_requests)
            fprintf(stderr, "vccd fallback to clang: %s\n",
                    vccd::request_input_find(r));
        *kind = "cc-fallbk";
        if (in_stdin) {
            atomic_fetch_add(&vccd::forward_count, 1);
            st = vccd::probe_stdin_compile(r, src, len);
            free(src);
            return st;
        }
    } else if (!vccd::backend_socket) {
        /* the rest: host programs (no Linux target), compiled for macOS by vcc, linked by vld */
        int status = vccd::host_program_compile(r);

        *kind = "cc-host";
        atomic_fetch_add(status ? &vccd::failure_count : &vccd::host_count, 1);
        return status;
    } else {
        *kind = "cc";
        if (vccd::log_requests) {
            /* the whole command line: what is still forwarded, and why, is read from here */
            flockfile(stderr);
            fputs("vccd forward:", stderr);
            for (auto entry : common::vspan(r->argv, r->argc))
                fprintf(stderr, " %s", entry);
            fputc('\n', stderr);
            funlockfile(stderr);
        }
    }
    atomic_fetch_add(&vccd::forward_count, 1);
    return vccd::backend_forward(r, vccd::backend_socket);
}

} // namespace vccd
