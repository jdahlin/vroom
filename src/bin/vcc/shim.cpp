/*
 * vcc/vas/vld shim: the program make actually runs.  It does as little as
 * possible: one connect(), one sendmsg() carrying argv/env/cwd and fds 0-2
 * (SCM_RIGHTS), then it blocks on a 4-byte exit status.  Which tool is meant
 * is taken from argv[0] by the server.
 *
 * For forwarded requests, no stdio or malloc: the request is assembled in a static buffer (BSS
 * pages are only touched as far as the request reaches).
 *
 *   VCC_SOCK   server socket (default: protocol.h vccd_socket_default)
 *
 * Built with -DVSH it is vsh, a SHELL for make (installed as .../vsh/sh, so
 * make keeps its no-shell fast path for simple commands): `sh -c SCRIPT`
 * goes to vccd, which runs kbuild's object and archive recipes itself
 * (shell.c); anything vccd declines, any other argv, and a missing vccd run
 * the real shell, $VSH_REAL (default /bin/sh), with the same arguments.
 */
#include "port/fd.h"
#include "common/attributes.h"
#include "driver/options-help.h"
#include "ld/options-help.h"
#include "common/cmdlib.h"
#include <sys/file.h>
#include <spawn.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>

#include "protocol.h"

#ifdef MSG_NOSIGNAL
#define SHIM_SEND_NOSIGNAL                                                     \
    MSG_NOSIGNAL /* Linux: no SIGPIPE from a send to a closed peer */
#else
#define SHIM_SEND_NOSIGNAL 0 /* Darwin: SO_NOSIGPIPE on the socket */
#endif

extern char **environ;

static char
    shim_request_buffer[sizeof(VccdRequestHeader) + VCCD_PROTOCOL_PAYLOAD_MAX];

#ifdef VSH
static char **shim_argv;

/* the real shell, in this process: nothing has been written or run yet */
static VNORETURN void shim_real_shell_exec()
{
    const char *sh = getenv("VSH_REAL");

    if (!sh)
        sh = "/bin/sh";
    shim_argv[0] = VUNCONST(char *, sh);
    execv(sh, shim_argv);
    (void)!port::file_write_bytes(2, "vsh: cannot run the real shell\n", 31);
    _exit(127);
}
#endif

static VNORETURN void shim_die(const char *msg)
{
    (void)!port::file_write_bytes(2, msg, strlen(msg));
    _exit(127);
}

static char *shim_string_append(char *p, const char *s)
{
    size_t n = strlen(s) + 1;

    if (p + n > shim_request_buffer + sizeof(shim_request_buffer))
        shim_die("vcc: request too large\n");
    memcpy(p, s, n);
    return p + n;
}

/* the vccd next to this binary (vsh/sh: one directory up); 0 when found */
static int shim_vccd_path_find(char *v, size_t cap)
{
    char exe[4096], rp[4096], *sl;
    uint32_t el = sizeof(exe);
    port::FileStat st;

#ifdef __APPLE__
    if (_NSGetExecutablePath(exe, &el) || !port::path_real(exe, rp) ||
        !(sl = strrchr(rp, '/')))
        return -1;
#else
    (void)el, (void)exe;
    if (!port::path_real("/proc/self/exe", rp) || !(sl = strrchr(rp, '/')))
        return -1;
#endif
    *sl = 0;
    if (static_cast<size_t>(snprintf(v, cap, "%s/vccd", rp)) < cap &&
        !port::path_stat(v, &st))
        return 0;
    if (static_cast<size_t>(snprintf(v, cap, "%s/../vccd", rp)) < cap &&
        !port::path_stat(v, &st))
        return 0;
    return -1;
}

#ifndef VSH
/* no server on the default socket: start one (under a lock, detached, its
 * log in the socket's directory) and wait up to 5 s for it to listen */
static int shim_vccd_start(const char *dir, const struct sockaddr_un *sa)
{
    char v[4200], lk[1200], lg[1200];
    char *av[4];
    int s = -1, lfd, nul, log;
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    pid_t pid;

    if (getenv("VCC_NO_AUTOSTART") || shim_vccd_path_find(v, sizeof(v)))
        return -1;
    snprintf(lk, sizeof(lk), "%s/lock", dir);
    snprintf(lg, sizeof(lg), "%s/vccd.log", dir);
    if ((lfd = port::file_open(
             lk, port::OPEN_RDWR | port::OPEN_CREATE | port::OPEN_CLOEXEC,
             0600)) < 0 ||
        flock(lfd, LOCK_EX))
        return -1;
    for (int t = 0; t < 500; t++) {
        s = socket(AF_UNIX, SOCK_STREAM, 0);
        if (s >= 0 && !connect(s, reinterpret_cast<const struct sockaddr *>(sa),
                               sizeof(*sa)))
            break; /* another client started it while we waited for the lock */
        if (s >= 0)
            port::file_close(s);
        s = -1;
        if (t == 0) {
            av[0] = v, av[1] = "--sock", av[2] = VUNCONST(char *, sa->sun_path),
            av[3] = nullptr;
            nul = port::file_open("/dev/null",
                                  port::OPEN_RDWR | port::OPEN_CLOEXEC);
            log = port::file_open(lg,
                                  port::OPEN_WRITE | port::OPEN_CREATE |
                                      port::OPEN_APPEND | port::OPEN_CLOEXEC,
                                  0600);
            posix_spawn_file_actions_init(&fa);
            posix_spawn_file_actions_adddup2(&fa, nul, 0);
            posix_spawn_file_actions_adddup2(&fa, nul, 1);
            int __fd;
            if (log >= 0) {
                __fd = log;
            } else {
                __fd = nul;
            }
            posix_spawn_file_actions_adddup2(&fa, __fd, 2);
            posix_spawnattr_init(&at);
            posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID);
            if (posix_spawn(&pid, v, &fa, &at, av, environ))
                t = 500;
            posix_spawnattr_destroy(&at);
            posix_spawn_file_actions_destroy(&fa);
            port::file_close(nul);
            if (log >= 0)
                port::file_close(log);
        }
        port::sleep_microseconds(10000);
    }
    port::file_close(lfd); /* (releases the lock) */
    return s;
}
#endif

int main(int argc, char **argv)
{
    if (common::cmdlib_wants_help(argc, argv)) {
        const char *base = strrchr(argv[0], '/');
        const char *tool;
        if (base) {
            tool = base + 1;
        } else {
            tool = argv[0];
        }
        printf("Usage: %s [OPTIONS]\n  --help  Show available options.\n",
               tool);
#ifdef VSH
        puts("  -c SCRIPT   Run a recipe.\n  -ec SCRIPT  Stop at the first "
             "failing command.");
#else
        if (!strcmp(tool, "var") || !strcmp(tool, "ar") ||
            !strcmp(tool, "llvm-ar"))
            puts("  [--thin] OP[MODIFIERS] [POSITION] ARCHIVE [MEMBERS...]\n"
                 "  Operations: r m t p x d q s\n  Modifiers: c P D U u s S T "
                 "i b a");
        else if (!strcmp(tool, "vld") || !strcmp(tool, "ld"))
            ld::linker_options_print();
        else if (!strcmp(tool, "vcc-nm"))
            ld::nm_options_print();
        else if (!strcmp(tool, "vcc-objcopy"))
            ld::objcopy_options_print();
        else {
            puts("  -o FILE INPUT.c    Compile and link an executable.\n"
                 "  -c INPUT.c         Compile to an object.\n"
                 "  --version  -dumpmachine  -print-file-name=NAME\n"
                 "  --vccd-diagnostics[=summary|json]");
            driver::compiler_options_print();
        }
#endif
        return 0;
    }
    const char *path = getenv("VCC_SOCK");
    sockaddr_un sa = {.sun_family = AF_UNIX};
    auto *h = reinterpret_cast<VccdRequestHeader *>(shim_request_buffer);
    char *p = shim_request_buffer + sizeof(*h);
    int fds[3] = {0, 1, 2};
    char cbuf[CMSG_SPACE(sizeof(fds))];
    iovec iov;
    msghdr m = {.msg_name = nullptr};
    cmsghdr *c;
    int32_t status = 0;
    size_t off, got;
    ptrdiff_t n;
    char **e;
    int s, i;

#ifdef VSH
    shim_argv = argv;
    if (argc != 3 || (strcmp(argv[1], "-c") && strcmp(argv[1], "-ec")))
        shim_real_shell_exec();
#endif
    char ddir[1024], dsock[1100];

    int deflt = !path;

    if (deflt) {
        /* (VSH: never creates the directory, a missing server means the real shell) */
#ifdef VSH
        int mk = 0;
#else
        int mk = 1;
#endif
        if (vccd_socket_default(ddir, sizeof(ddir), dsock, sizeof(dsock), mk)) {
#ifdef VSH
            shim_real_shell_exec();
#else
            shim_die("vcc: no private vccd directory (set VCC_SOCK or start "
                     "vccd)\n");
#endif
        }
        path = dsock;
    }
    strncpy(sa.sun_path, path, sizeof(sa.sun_path) - 1);
    s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0 ||
        connect(s, reinterpret_cast<sockaddr *>(&sa), sizeof(sa)) < 0) {
#ifdef VSH
        shim_real_shell_exec();
#else
        if (s >= 0)
            port::file_close(s);
        if (!deflt || (s = shim_vccd_start(ddir, &sa)) < 0)
            shim_die("vcc: cannot connect to vccd (VCC_SOCK)\n");
#endif
    }

    if (!port::path_current_directory(p, VCCD_PROTOCOL_PAYLOAD_MAX))
        shim_die("vcc: getcwd failed\n");
    p += strlen(p) + 1;
    for (i = 0; i < argc; i++)
        p = shim_string_append(p, argv[i]);
    for (e = environ; *e; e++)
        p = shim_string_append(p, *e);
    { /* the client's umask, for files the server creates (last: it wins) */
        char um[16] = "VCC_UMASK=";
        mode_t m2 = umask(0);

        umask(m2);
        um[10] = static_cast<char>('0' + (m2 >> 6 & 7)),
        um[11] = static_cast<char>('0' + (m2 >> 3 & 7)),
        um[12] = static_cast<char>('0' + (m2 & 7));
        p = shim_string_append(p, um);
    }

    { /* the vccd next to this binary gives the build id */
        char v[4200];

        if (!shim_vccd_path_find(v, sizeof(v)))
            h->build_id = vccd_build_id(v);
    }
    h->process_group = static_cast<uint32_t>(getpgrp());
    h->magic = VCCD_PROTOCOL_MAGIC;
    h->argc = static_cast<uint32_t>(argc);
    h->envc = static_cast<uint32_t>(e - environ + 1);
    h->payload_len =
        static_cast<uint32_t>(p - (shim_request_buffer + sizeof(*h)));

    /* VCCD_STATUS_RETRY: the server restarts itself (memory) and has not run
	   the request; it listens again on the same socket in a moment */
    for (int tries = 0;; tries++) {
        memset(cbuf, 0, sizeof(cbuf));
        iov.iov_base = shim_request_buffer;
        iov.iov_len = static_cast<size_t>(p - shim_request_buffer);
        m.msg_iov = &iov;
        m.msg_iovlen = 1;
        m.msg_control = cbuf;
        m.msg_controllen = sizeof(cbuf);
        c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(fds));
        memcpy(CMSG_DATA(c), fds, sizeof(fds));

        /*
		 * The first sendmsg carries the fds; any remainder goes with send.
		 * A server that restarts answers RETRY and closes without reading
		 * the rest: the send then fails with EPIPE (never SIGPIPE: that
		 * would kill the client before it reads the RETRY), and the status
		 * is read all the same.
		 */
#ifdef SO_NOSIGPIPE
        {
            int one = 1;

            (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
        }
#endif
        do
            n = sendmsg(s, &m, SHIM_SEND_NOSIGNAL);
        while (n < 0 && errno == EINTR);
        if (n < 0 && errno != EPIPE && errno != ECONNRESET)
            shim_die("vcc: sendmsg failed\n");
        for (off = n < 0 ? iov.iov_len : static_cast<size_t>(n);
             off < iov.iov_len; off += static_cast<size_t>(n)) {
            n = send(s, shim_request_buffer + off, iov.iov_len - off,
                     SHIM_SEND_NOSIGNAL);
            if (n < 0 && errno == EINTR) {
                n = 0;
                continue;
            }
            if (n < 0 && (errno == EPIPE || errno == ECONNRESET))
                break; /* the status says whether to retry */
            if (n <= 0)
                shim_die("vcc: write failed\n");
        }

        for (got = 0; got < sizeof(status); got += static_cast<size_t>(n)) {
            n = port::file_read_bytes(s,
                                      reinterpret_cast<char *>(&status) + got,
                                      sizeof(status) - got);
            if (n < 0 && errno == EINTR) {
                n = 0;
                continue;
            }
            if (n <= 0)
                shim_die("vcc: server closed the connection\n");
        }
        if (status != static_cast<int32_t>(VCCD_STATUS_RETRY) || tries == 20)
            break;
        port::file_close(s);
        for (int t = 0; t < 500; t++) {
            s = socket(AF_UNIX, SOCK_STREAM, 0);
            if (s >= 0 &&
                !connect(s, reinterpret_cast<sockaddr *>(&sa), sizeof(sa)))
                break;
            if (s >= 0)
                port::file_close(s);
            s = -1;
            port::sleep_microseconds(10000);
        }
        if (s < 0)
            shim_die("vcc: vccd did not come back after restarting\n");
    }
    if (status == static_cast<int32_t>(VCCD_STATUS_MISMATCH))
        shim_die(
            "vcc: vccd runs another build of vcc than this shim; restart it\n");
#ifdef VSH
    if (status == static_cast<int32_t>(VCCD_STATUS_DECLINE)) {
        port::file_close(s);
        shim_real_shell_exec();
    }
#endif
    return status;
}
