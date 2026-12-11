/*
 * compile.c: run a -c job in this thread (vccd_compile_in_process), delegate to another program when vcc fails
 * (delegate), and finish kbuild's fixdep step (vccd_compile_fixdep_after).
 *
 * vccd_compile_in_process gives the driver (driver_job_run) a scratch file for diagnostics instead of the client's stderr:
 * a TU vcc fails on is passed on to clang or PROG, which reports in its own words, so vcc's messages
 * reach the client only when the job succeeded or when there is no fallback (`final`).  The
 * diagnostics store (diagnostics-store.c) gets the job's records in either case and drops them again if the TU
 * fell back.  The capture file is per thread and reused.  delegate is the VCC_DELEGATE mode for
 * builds that are not the kernel: a plain -c of a .c file is compiled here, everything else runs as
 * PROG.  vccd_compile_fixdep_after is called by vccd_request_handle() for the compile kinds only, and only when the request
 * carries the VCC_FIXDEP_* variables.
 */
#include <array>
#include "port/fd.h"
#include "vccd-internal.h"

namespace vccd
{

/* a -c job vcc compiles itself.  Its diagnostics go to a scratch file and to the
   client only if it succeeds: a TU vcc fails on goes to clang (or PROG), which
   reports.  final: there is no fallback (no backend), so a failure's
   diagnostics go to the client too.  Its records replace the TU's in the
   build's store (diagnostics-store.c).  src[0..len): the input `-` when vccd has read it
   already (NULL: fd 0). */
static thread_local int compile_capture_fd = -1;

VPRIV int compile_in_process(const struct vccd::Request *r, const char *src,
                             size_t len, bool final)
{
    const char *dd = vccd::request_environment_get(r, "VCC_DIAG_DEDUP");
    vccd::DiagnosticsJob j;
    driver::Environment e = {.cwd = r->cwd,
                             .outfd = r->fds[1],
                             .errfd = -1,
                             .envp = r->envp,
                             .diagnostic_sink = &j.sink,
                             .error_is_terminal =
                                 port::file_is_terminal(r->fds[2]),
                             .infd = r->fds[0],
                             .input_text = src,
                             .input_length = len};
    int st, to;
    off_t n;

    if (vccd::compile_capture_fd < 0) {
        FILE *f = tmpfile(); /* already unlinked */

        if (f) {
            vccd::compile_capture_fd = fcntl(fileno(f), F_DUPFD_CLOEXEC, 3);
        } else {
            vccd::compile_capture_fd = -1;
        }
        if (f)
            fclose(f);
    }
    if (vccd::compile_capture_fd >= 0) {
        e.errfd = vccd::compile_capture_fd;
    } else if (vccd::log_requests) {
        e.errfd = 2;
    } else {
        e.errfd = -1;
    }
    vccd::diagnostics_job_begin(&j, r->cwd, r->argv[r->argc - 1],
                                dd && *dd && strcmp(dd, "0"));
    st = vccd::cxx_prefix_compile(r->argc, r->argv, &e);
    if (st < 0)
        st = driver::job_run(r->argc, r->argv, &e);
    vccd::diagnostics_job_end(&j, st == 0 || final);
    if (vccd::compile_capture_fd >= 0 &&
        (n = port::file_seek(vccd::compile_capture_fd, 0, SEEK_CUR)) > 0) {
        std::array<char, 1 << 14> buf;

        if (st == 0 || final) {
            to = r->fds[2];
        } else if (vccd::log_requests) {
            to = 2;
        } else {
            to = -1;
        }
        for (off_t o = 0; to >= 0 && o < n;) {
            size_t selected;
            if (n - o < static_cast<off_t>(sizeof buf)) {
                selected = static_cast<size_t>(n - o);
            } else {
                selected = static_cast<size_t>(static_cast<off_t>(sizeof buf));
            }
            ptrdiff_t k =
                port::file_pread_bytes(vccd::compile_capture_fd, buf.data(),
                                       static_cast<size_t>(selected), o);

            if (k <= 0 ||
                !vccd::fd_write_full(to, buf.data(), static_cast<size_t>(k)))
                break;
            o += k;
        }
        if (port::file_truncate(vccd::compile_capture_fd, 0) ||
            port::file_seek(vccd::compile_capture_fd, 0, SEEK_SET))
            port::file_close(vccd::compile_capture_fd),
                vccd::compile_capture_fd = -1;
    }
    return st;
}

VPRIV int compile_delegate(const struct vccd::Request *r, const char *prog,
                           const char **kind)
{
    if (vccd::request_is_delegated_compile(
            r, vccd::request_environment_get(r, "VCC_DELEGATE_SKIP"))) {
        if (vccd::compile_in_process(r, nullptr, 0, false) == 0) {
            *kind = "cc-own";
            std::atomic_fetch_add(&vccd::compile_count, 1);
            return 0;
        }
        std::atomic_fetch_add(&vccd::fallback_count, 1);
        if (vccd::log_requests)
            fprintf(stderr, "vccd fallback to %s: %s\n", prog,
                    r->argv[r->argc - 1]);
        *kind = "dg-fallbk";
    } else {
        *kind = "dg";
    }
    std::atomic_fetch_add(&vccd::spawn_count, 1);
    return vccd::program_spawn(r, prog);
}
/*
 * Kbuild's cmd_and_fixdep done here (patches/0008): a compile whose request
 * carries VCC_FIXDEP_D/T/O/CMD (dep file, target, .cmd file, saved command
 * line) gets fixdep's .cmd written and its dep file removed once it has
 * succeeded, so the recipe runs no fixdep and no rm.
 */
VPRIV int compile_fixdep_after(const struct vccd::Request *r, int status)
{
    const char *d = vccd::request_environment_get(r, "VCC_FIXDEP_D"), *t, *o,
               *c;

    if (status || !d)
        return status;
    t = vccd::request_environment_get(r, "VCC_FIXDEP_T");
    o = vccd::request_environment_get(r, "VCC_FIXDEP_O");
    c = vccd::request_environment_get(r, "VCC_FIXDEP_CMD");
    if (!t || !o || !c) {
        vccd::request_message_write(r, "vccd: %s without VCC_FIXDEP_T/O/CMD\n",
                                    "VCC_FIXDEP_D");
        return 2;
    }
    return utils::fixdep_run(r->cwd, d, t, c, o, r->fds[2]);
}

} // namespace vccd
