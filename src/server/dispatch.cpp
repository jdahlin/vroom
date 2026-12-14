/*
 * dispatch.c: which kind of request goes where.  vccd_request_handle() is the single entry every request passes,
 * both from a connection (worker.c) and from a recipe's tool call (recipe.c).
 *
 * The order of the tests in vccd_request_dispatch is the specification: the tool name first (sh, var/ar, nm,
 * objcopy, vld/ld), then vcc's own queries (--version, -dumpmachine, -print-file-name, --explain,
 * --fix, --vccd-diagnostics), toolchain probes answered from capabilities.c, -E, host programs, and last the compiles, which vcc takes
 * itself.  Each branch names its kind in
 * *kind (the log and the counters use it) and returns the exit status to send back; a branch that
 * needs the client's umask relies on vccd_request_handle() setting driver_client_umask from VCC_UMASK first.  Nothing is
 * forwarded: a request vcc cannot do fails, with vcc's diagnostics.  A
 * compile that succeeded gets the fixdep step (vccd_compile_fixdep_after) in vccd_request_handle().
 */
#include <array>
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
        if (st == SHELL_DECLINE)
            vccd::recipe_declined_count++;
        else
            vccd::recipe_count++;
        if (st == SHELL_DECLINE) {
            return VCCD_STATUS_DECLINE;
        }
        return st;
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
        std::atomic_fetch_add(&vccd::archive_count, 1);
        return utils::run(r->cwd, r->argc, r->argv, r->fds[1], r->fds[2]);
    }
    if (!strcmp(r->tool, "vcc-nm") || !strcmp(r->tool, "vcc-objcopy")) {
        /* ld/objcopy.cpp in this thread: the build's nm and objcopy, not llvm's */
        if (r->tool[4] == 'n') {
            *kind = "nm";
        } else {
            *kind = "objcopy";
        }
        std::atomic_fetch_add(&vccd::objcopy_count, 1);
        return vccd::objcopy_run(r, r->tool[4] == 'n');
    }
    if (!strcmp(r->tool, "vld") || !strcmp(r->tool, "ld")) {
        if (vccd::probe_ld_is_query(r)) {
            *kind = "ld-probe";
            std::atomic_fetch_add(&vccd::probe_count, 1);
            return vccd::probe_ld_answer(r);
        }
        if (r->argc == 2 &&
            (!strcmp(r->argv[1], "-v") || !strcmp(r->argv[1], "--version"))) {
            *kind = "ld-version";
            std::atomic_fetch_add(&vccd::probe_count, 1);
            if (vccd::fd_write_full(
                    r->fds[1], vccd::capabilities_ld_version_text,
                    strlen(vccd::capabilities_ld_version_text))) {
                return 0;
            }
            return 1;
        }
        for (int i = 1; i < r->argc; i++)
            if (vccd::capabilities_ld_option_is_rejected(
                    r->argv[i], i + 1 < r->argc ? r->argv[i + 1] : nullptr)) {
                *kind = "ld-reject";
                std::atomic_fetch_add(&vccd::probe_count, 1);
                vccd::request_message_write(
                    r, "%s: error: unsupported option '%s'\n",
                    strcmp(r->argv[i], "-z") ? r->argv[i] : r->argv[i + 1]);
                return 1;
            }
        if (vccd::linker_backend) { /* --ld PROG */
            std::atomic_fetch_add(&vccd::spawn_count, 1);
            *kind = "ld-spawn";
            return vccd::program_spawn(r, vccd::linker_backend);
        }
        /* links: vld (ld/ld.cpp) in this thread */
        *kind = "ld";
        std::atomic_fetch_add(&vccd::link_count, 1);
        return vccd::linker_run(r);
    }
    if (r->argc == 2 && !strcmp(r->argv[1], "--version")) {
        *kind = "cc-version";
        std::atomic_fetch_add(&vccd::probe_count, 1);
        if (vccd::fd_write_full(r->fds[1], vccd::capabilities_cc_version_text,
                                strlen(vccd::capabilities_cc_version_text))) {
            return 0;
        }
        return 1;
    }
    if (r->argc == 3 && !strcmp(r->argv[2], "-dumpmachine") &&
        !strncmp(r->argv[1], "--target=", 9) && !strchr(r->argv[1], ' ')) {
        /* the target triple normalized as clang: arch-os-env gets the vendor "unknown" */
        const char *t = r->argv[1] + 9, *d1 = strchr(t, '-'),
                   *d2 = d1 ? strchr(d1 + 1, '-') : nullptr;
        std::array<char, 512> line;
        int n;

        *kind = "cc-print";
        std::atomic_fetch_add(&vccd::probe_count, 1);
        if (d2 && !strchr(d2 + 1, '-') && !strncmp(d1 + 1, "linux", 5))
            n = snprintf(line.data(), sizeof line, "%.*s-unknown%s\n",
                         static_cast<int>(d1 - t), t, d1);
        else
            n = snprintf(line.data(), sizeof line, "%s\n", t);
        if (n >= 0 && n < static_cast<int>(sizeof line) &&
            vccd::fd_write_full(r->fds[1], line.data(),
                                static_cast<size_t>(n))) {
            return 0;
        }
        return 1;
    }
    const char *resource_override = nullptr;
    bool resource_query = false;
    bool resource_other = false;
    for (int i = 1; i < r->argc; i++) {
        if (!strcmp(r->argv[i], "-print-resource-dir"))
            resource_query = true;
        else if (!strcmp(r->argv[i], "-resource-dir") && i + 1 < r->argc)
            resource_override = r->argv[++i];
        else if (strncmp(r->argv[i], "--target=", 9))
            resource_other = true;
    }
    if (resource_query && !resource_other) {
        /* clang's answer: -resource-dir if given, else the directory whose
           include/ holds the compiler's own headers */
        const char *include = vccd::capabilities_resource_include;
        size_t length = strlen(include);
        std::array<char, 4096> line{};

        if (length >= 8 && !strcmp(include + length - 8, "/include"))
            length -= 8;
        if (resource_override) {
            include = resource_override;
            length = strlen(include);
        }
        if (!length)
            return 1; /* no resource directory known: not a blank "answer" */
        *kind = "cc-print";
        std::atomic_fetch_add(&vccd::probe_count, 1);
        int n = snprintf(line.data(), sizeof(line), "%.*s\n",
                         static_cast<int>(length), include);
        if (n >= 0 && n < static_cast<int>(sizeof(line)) &&
            vccd::fd_write_full(r->fds[1], line.data(),
                                static_cast<size_t>(n))) {
            return 0;
        }
        return 1;
    }
    if (r->argc == 2 && !strncmp(r->argv[1], "-print-file-name=", 17)) {
        const char *name = r->argv[1] + 17;
        std::array<char, 4096> line;
        int n;

        *kind = "cc-print";
        std::atomic_fetch_add(&vccd::probe_count, 1);
        const char *selected_2;
        if (strcmp(name, "include")) {
            selected_2 = name;
        } else {
            selected_2 = vccd::capabilities_resource_include;
        }
        n = snprintf(line.data(), sizeof(line), "%s\n", selected_2);
        if (n >= 0 && n < static_cast<int>(sizeof(line)) &&
            vccd::fd_write_full(r->fds[1], line.data(),
                                static_cast<size_t>(n))) {
            return 0;
        }
        return 1;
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
            std::atomic_fetch_add(&vccd::compile_count, 1);
            return driver::job_run(r->argc, r->argv, &e);
        }
    if (r->argc == 2 && !strncmp(r->argv[1], "--vccd-diagnostics", 18) &&
        (!r->argv[1][18] || r->argv[1][18] == '=')) {
        *kind = "cc-diags";
        std::atomic_fetch_add(&vccd::probe_count, 1);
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
        static const auto names = std::to_array<const char *const>(
            {"", "cc-probe", "as-probe", "src-probe", "link-probe"});

        *kind = names[static_cast<size_t>(probe)];
        std::atomic_fetch_add(&vccd::probe_count, 1);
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
        std::atomic_fetch_add(
            banner ? &vccd::probe_count : &vccd::preprocess_count, 1);
        return driver::job_run(r->argc, r->argv, &e);
    }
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
        if (status)
            vccd::failure_count++;
        else
            vccd::link_count++;
        return status;
    }
    if (vccd::request_is_compile(r)) {
        /* no fallback: what vcc cannot compile fails, with vcc's diagnostics */
        int status = vccd::compile_in_process(r, nullptr, 0, true);

        *kind = "cc-own";
        std::atomic_fetch_add(
            status ? &vccd::failure_count : &vccd::compile_count, 1);
        return status;
    }
    /* the rest: host programs (no Linux target), compiled for macOS by vcc, linked by vld */
    int status = vccd::host_program_compile(r);

    *kind = "cc-host";
    if (status)
        vccd::failure_count++;
    else
        vccd::host_count++;
    return status;
}

} // namespace vccd
