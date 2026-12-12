/*
 * request.c: receive a request from a connection, validate it, split it into cwd, argv and
 * environment, and the small helpers that work on it (say, vccd_request_environment_get, vccd_request_log).
 *
 * vccd_request_receive takes the header and the three fds (SCM_RIGHTS, close-on-exec) and then the payload into
 * the worker's buffer; vccd_request_split points into that buffer, so a struct req is valid only while the
 * buffer is: until the thread's next request.  Everything arrives from a client we do not trust
 * (the socket is 0600 and vccd checks the peer, but the bytes are still checked): the header is checked before it is used, the
 * counts in 64 bits, the payload's last byte must be a NUL so the strlen's stay inside it.  A request
 * that fails any check closes its fds and is dropped.  `say` writes a message to the client's
 * stderr in the form `TOOL: error: ...`.
 */
#include <array>
#include "port/fd.h"
#include "vccd-internal.h"
#include "common/span.h"

namespace vccd
{

VPRIV bool fd_read_full(int fd, char *p, size_t n)
{
    while (n) {
        ptrdiff_t r = port::file_read_bytes(fd, p, n);

        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return false;
        p += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}

VPRIV bool fd_write_full(int fd, const char *p, size_t n)
{
    while (n) {
        ptrdiff_t r = port::file_write_bytes(fd, p, n);

        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return false;
        p += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}

VPRIV bool request_receive(vccd::Worker *w, int conn, vccd::Request *r)
{
    auto *h = reinterpret_cast<VccdRequestHeader *>(w->raw);
    std::array<char, CMSG_SPACE(16 * sizeof(int))> cbuf = {0};
    iovec iov = {.iov_base = h, .iov_len = sizeof(*h)};
    int nfd = 0, bad = 0;
    msghdr m = {.msg_name = nullptr};
    cmsghdr *c;

    m.msg_iov = &iov;
    m.msg_iovlen = 1;
    m.msg_control = cbuf.data();
    m.msg_controllen = sizeof(cbuf);
    r->fds[0] = r->fds[1] = r->fds[2] = -1;
    pollfd pf = {.fd = conn, .events = POLLIN, .revents = 0};
    /* the shim sends right after connecting: a silent client frees the worker
	   (macOS: SO_RCVTIMEO does not bound recvmsg with MSG_WAITALL) */
    ptrdiff_t got;
    if (poll(&pf, 1, 2000) == 1) {
        got = recvmsg(conn, &m, MSG_WAITALL);
    } else {
        got = -1;
    }

    /* exactly three fds (stdin, stdout, stderr); any other count closes all we got */
    if (got < 0)
        m.msg_controllen = 0;
#pragma clang diagnostic push /* musl's CMSG_NXTHDR compares mixed signs */
#pragma clang diagnostic ignored "-Wsign-compare"
    for (c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
#pragma clang diagnostic pop
        if (c->cmsg_len < CMSG_LEN(0)) /* (CMSG_NXTHDR would not advance) */
            break;
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS)
            continue;
        size_t k = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);

        for (size_t i = 0; i < k; i++) {
            int fd;

            memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof(int));
            fcntl(fd, F_SETFD, FD_CLOEXEC);
            if (nfd < 3)
                r->fds[nfd] = fd;
            else
                port::file_close(fd), bad = 1;
            nfd++;
        }
    }
    if (bad || nfd != 3 || (m.msg_flags & MSG_CTRUNC) ||
        got != static_cast<ptrdiff_t>(sizeof(*h))) {
        for (int &fd : r->fds)
            if (fd >= 0)
                port::file_close(fd), fd = -1;
        return false;
    }
    if (h->magic != VCCD_PROTOCOL_MAGIC ||
        h->payload_len > VCCD_PROTOCOL_PAYLOAD_MAX || h->payload_len == 0 ||
        h->padding ||
        1 + static_cast<uint64_t>(h->argc) + h->envc >
            VCCD_STRINGS_MAX) /* (64 bits: argc 0xffffffff wraps to a small count) */
        return false;
    if (!vccd::fd_read_full(conn, w->raw + sizeof(*h), h->payload_len))
        return false;
    if (w->raw[sizeof(*h) + h->payload_len - 1])
        return false; /* the last string's NUL: vccd_request_split's strlen stays in the payload */
    return vccd::request_split(w->raw, w->strings, r);
}

/* the strings of a request in raw (header + payload): cwd, argv..., envp... */
VPRIV bool request_split(char *raw, char **strs, vccd::Request *r)
{
    auto *h = reinterpret_cast<VccdRequestHeader *>(raw);
    size_t off, i, n;

    r->raw = raw;
    r->raw_length = sizeof(*h) + h->payload_len;

    /* split NUL-separated strings: cwd, argv..., envp... */
    n = 0;
    for (off = sizeof(*h); off < r->raw_length && n < VCCD_STRINGS_MAX - 2;
         off += strlen(raw + off) + 1)
        strs[n++] = raw + off;
    if (n != 1 + h->argc + h->envc || h->argc < 1)
        return false;
    r->cwd = strs[0];
    r->argv = strs + 1;
    r->argc = static_cast<int>(h->argc);
    /* argv and envp each need a NULL terminator: shift envp up by one */
    for (i = n; i > 1 + h->argc; i--)
        strs[i] = strs[i - 1];
    strs[1 + h->argc] = nullptr;
    r->envp = strs + 2 + h->argc;
    r->envp[h->envc] = nullptr;
    if (strrchr(r->argv[0], '/')) {
        r->tool = strrchr(r->argv[0], '/') + 1;
    } else {
        r->tool = r->argv[0];
    }
    return true;
}

VPRIV void request_message_write(const struct vccd::Request *r, const char *fmt,
                                 const char *arg)
{
    std::array<char, 512> line;
    int n = snprintf(line.data(), sizeof(line), fmt, r->tool, arg);

    if (n > 0)
        (void)!port::file_write_bytes(r->fds[2], line.data(),
                                      n < static_cast<int>(sizeof(line))
                                          ? static_cast<size_t>(n)
                                          : static_cast<int>(sizeof(line)) - 1);
}
VPRIV double clock_milliseconds()
{
    timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

VPRIV const char *request_environment_get(const struct vccd::Request *r,
                                          const char *name)
{
    size_t n = strlen(name);

    for (char **e = r->envp; *e; e++)
        if (!strncmp(*e, name, n) && (*e)[n] == '=')
            return *e + n + 1;
    return nullptr;
}
VPRIV void request_log(const struct vccd::Request *r, const char *kind,
                       int status, double t0)
{
    if (vccd::log_requests) {
        double t1 = vccd::clock_milliseconds();

        /* @: start time (monotonic ms), for concurrency timelines; last: the input */
        const char *selected;
        if (kind[0] == 'b') {
            selected = "";
        } else if (r->argc > 1) {
            selected = r->argv[1];
        } else {
            selected = "";
        }
        const char *selected_2;
        if (kind[0] == 'b' || r->argc < 2) {
            selected_2 = "";
        } else {
            selected_2 = r->argv[r->argc - 1];
        }
        fprintf(stderr, "vccd %-10s %7.2f ms rc=%d @%.2f %s %.200s\n", kind,
                t1 - t0, status, t0, selected, selected_2);
        if (status &&
            !strcmp(
                kind,
                "cc-host")) { /* the whole command line of a failed host job */
            fputs("vccd   argv:", stderr);
            for (auto *entry : common::vspan(r->argv, r->argc))
                fprintf(stderr, " %s", entry);
            fputc('\n', stderr);
        }
    }
}

} // namespace vccd
