/*
 * tools.c: run the linker, nm and objcopy inside the server instead of as processes.
 *
 * vccd_linker_run_in_process calls ld_main (ELF, or Mach-O by the first input) with the request's cwd as a
 * directory fd and a FILE on its stderr, so the link needs no fork.  vccd_linker_run adds --vroom-stubs and
 * answers -v.  nm and objcopy keep state in globals, so vccd_objcopy_run runs them one at a time
 * (under a task-aware mutex: a waiting job gives its core away).  Ownership: the fds and FILEs made
 * here are closed here on every path; the request's own fds are not (the worker closes them).
 */
#include "port/fd.h"
#include "port/sync.h"
#include "common/attributes.h"
#include "vccd-internal.h"

namespace vccd
{

/* argv[0] plus extra, then argv[1..]: a NULL-terminated copy (free it) */
static char **argv_with_extra(const struct vccd::Request *r, const char *extra)
{
    char **av = static_cast<char **>(
        malloc((static_cast<size_t>(r->argc) + 2) * sizeof(char *)));
    int n = 0;

    if (!av)
        return nullptr;
    av[n++] = r->argv[0];
    if (extra)
        av[n++] = VUNCONST(char *, extra);
    for (int i = 1; i < r->argc; i++)
        av[n++] = r->argv[i];
    av[n] = nullptr;
    return av;
}

/* ld_main (ELF, or Mach-O by the first input) with the request's cwd and stderr */
VPRIV int linker_run_in_process(const struct vccd::Request *r, int argc,
                                char **argv)
{
    int dfd = port::file_open(r->cwd, port::OPEN_READ | O_DIRECTORY |
                                          port::OPEN_CLOEXEC),
        efd = port::file_dup(r->fds[2]), status = 1;
    FILE *err;
    if (efd >= 0) {
        err = fdopen(efd, "w");
    } else {
        err = nullptr;
    }

    if (dfd < 0 || !err) {
        vccd::request_message_write(r, "%s: error: %s\n",
                                    "cannot set up the link");
        if (efd >= 0 && !err)
            port::file_close(efd);
    } else {
        status = ld::ld_main(argc, argv, dfd, err);
    }
    if (err)
        fclose(err);
    if (dfd >= 0)
        port::file_close(dfd);
    return status;
}

/*
 * A link with vld in this thread.  --vroom-stubs is what vroom-ld did for
 * lld: -O0 keeps branches that -O2 proves dead, so their callees may not
 * exist; vld defines them as trapping stubs (listed in OUT.vroom-stubs).
 * A clean link has none.  -v/--version without inputs: the version line.
 */
VPRIV int linker_run(const struct vccd::Request *r)
{
    bool version = false, input = false;
    char **av;
    int status;

    for (int i = 1; i < r->argc; i++) {
        const char *a = r->argv[i];

        if (!strcmp(a, "-v") || !strcmp(a, "--version") || !strcmp(a, "-V"))
            version = true;
        else if (a[0] != '-')
            input = true;
    }
    if (version && !input) {
        static constexpr char pre[] = "vld (vroom) ";

        if (vccd::fd_write_full(r->fds[1], pre, sizeof pre - 1) &&
            vccd::fd_write_full(r->fds[1], vccd::capabilities_ld_version_text,
                                strlen(vccd::capabilities_ld_version_text))) {
            return 0;
        }
        return 1;
    }
    if (!(av = vccd::argv_with_extra(r, "--vroom-stubs"))) {
        vccd::request_message_write(r, "%s: error: %s\n", "out of memory");
        return 1;
    }
    status = vccd::linker_run_in_process(r, r->argc + 1, av);
    free(av);
    return status;
}

/* vcc-nm / vcc-objcopy: ld/objcopy.cpp keeps per-run state in globals, so one at a time */
VPRIV int objcopy_run(const struct vccd::Request *r, bool nm)
{
    static port::Mutex lock = PORT_MUTEX_INIT;
    int dfd = port::file_open(r->cwd, port::OPEN_READ | O_DIRECTORY |
                                          port::OPEN_CLOEXEC),
        efd = port::file_dup(r->fds[2]),
        ofd = nm ? port::file_dup(r->fds[1]) : -1;
    FILE *err = efd >= 0 ? fdopen(efd, "w") : nullptr,
         *out = ofd >= 0 ? fdopen(ofd, "w") : nullptr;
    int status = 1;

    if (dfd < 0 || !err || (nm && !out)) {
        vccd::request_message_write(r, "%s: error: %s\n",
                                    "cannot set up nm/objcopy");
        if (efd >= 0 && !err)
            port::file_close(efd);
        if (ofd >= 0 && !out)
            port::file_close(ofd);
    } else {
        port::task_mutex_lock(&lock);
        if (nm) {
            status = ld::nm_main(r->argc, r->argv, dfd, out, err);
        } else {
            status = ld::objcopy_main(r->argc, r->argv, dfd, err);
        }
        port::mutex_unlock(&lock);
    }
    if (out && fclose(out)) {
        if (!(status)) {
            status = 1;
        }
    }
    if (err)
        fclose(err);
    if (dfd >= 0)
        port::file_close(dfd);
    return status;
}

} // namespace vccd
