/*
 * The vccd suite: vccd as a long-lived service (TODO.md T12).  Each case starts a private vccd (a socket in a
 * fresh directory under build/, no backend) and checks one property: access to the socket, malformed requests,
 * idle connections, cache invalidation between builds, the client's umask.  Requests go through the real shim
 * (vcc, next to vccd: the build ids match) or by a raw client here that speaks protocol.h, to send what the shim
 * never would.  All 37 cases of the old bench/vccd-test.py are here; the one that needs a second user and the
 * Windows one (a MinGW sysroot, libvccrt.a, Wine) are dropped at collection when the host lacks them.
 */
#include "check.h"
#include "protocol.h"
#include <array>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct VccdContext {
    char *root = nullptr, *build = nullptr;
    CheckCases cases = {};
};
VccdContext vccd_context;

/* connect(2) to a Unix socket path; the address is a union member, so no pointer is cast */
int connect_unix(int fd, const char *path)
{
    union {
        sockaddr base;
        sockaddr_un unix_address;
    } address = {};
    address.unix_address.sun_family = AF_UNIX;
    snprintf(address.unix_address.sun_path,
             sizeof address.unix_address.sun_path, "%s", path);
    return connect(fd, &address.base, sizeof address);
}

double seconds_now()
{
    timespec ts = {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) +
           static_cast<double>(ts.tv_nsec) * 1e-9;
}

void sleep_seconds(double s)
{
    usleep(static_cast<useconds_t>(s * 1e6));
}

/* ---- running a program ---- */

struct Run {
    Array<char *> argv;
    const char *cwd = nullptr;
    Array<char *> environment; /* NAME=VALUE, set in the child */
    const char *unset = nullptr;
    int umask_value = -1;
    bool group = true;
    pid_t join_group = 0; /* the group to join; 0: a new one */
    const char *input = nullptr;
    int timeout = 60;
    /* results */
    int status = 0; /* exit status, 128 + signal, -1 timeout */
    char *out = nullptr, *err = nullptr;
    pid_t pid = 0;
    char *out_path = nullptr, *err_path = nullptr;
};

int temp_counter = 0;

void run_arg(Run *r, const char *a)
{
    r->argv.add() = text_dup(a);
}

/* start: the child's output goes to files named after dir */
void run_start(Run *r, const char *dir)
{
    r->out_path = text_format("%s/run%d.out", dir, temp_counter);
    r->err_path = text_format("%s/run%d.err", dir, temp_counter);
    char *in_path = text_format("%s/run%d.in", dir, temp_counter);
    temp_counter++;
    if (r->input) {
        FILE *f = fopen(in_path, "wb");
        fputs(r->input, f);
        fclose(f);
    }
    r->argv.add() = nullptr;
    r->pid = fork();
    if (r->pid == 0) {
        if (r->group)
            setpgid(0, r->join_group);
        if (r->cwd && chdir(r->cwd))
            _exit(126);
        int out = open(r->out_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int err = open(r->err_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int in = open("/dev/null", O_RDONLY);
        if (r->input) {
            close(in);
            in = open(in_path, O_RDONLY);
        }
        dup2(in, 0);
        dup2(out, 1);
        dup2(err, 2);
        if (r->unset) {
            char *copy = text_dup(r->unset);
            char *rest = copy;
            for (char *w = nullptr; (w = strsep(&rest, " "));)
                if (*w)
                    unsetenv(w);
        }
        for (int i = 0; i < r->environment.n; i++) {
            char *pair = text_dup(r->environment[i]);
            char *eq = strchr(pair, '=');
            *eq = 0;
            setenv(pair, eq + 1, 1);
        }
        if (r->umask_value >= 0)
            umask(static_cast<mode_t>(r->umask_value));
        execv(r->argv[0], r->argv.v);
        _exit(127);
    }
    if (r->group) /* (both sides, so the group exists when the caller goes on) */
        setpgid(r->pid, r->join_group);
}

/* wait for the program, up to its timeout; true when it finished */
bool run_finish(Run *r)
{
    double started = seconds_now();
    int status = 0;
    bool finished = false;
    for (;;) {
        pid_t got = waitpid(r->pid, &status, WNOHANG);
        if (got == r->pid) {
            finished = true;
            break;
        }
        if (seconds_now() - started > r->timeout) {
            kill(r->pid, SIGKILL);
            waitpid(r->pid, &status, 0);
            break;
        }
        usleep(2000);
    }
    size_t length = 0;
    r->out = file_text(r->out_path, &length);
    r->err = file_text(r->err_path, &length);
    if (!r->out)
        r->out = text_dup("");
    if (!r->err)
        r->err = text_dup("");
    if (!finished)
        r->status = -1;
    else if (WIFEXITED(status))
        r->status = WEXITSTATUS(status);
    else
        r->status = 128 + WTERMSIG(status);
    return finished;
}

void run_wait_dir(Run *r, const char *dir)
{
    run_start(r, dir);
    run_finish(r);
}

/* ---- a private server ---- */

struct Server {
    pid_t pid = 0;
    char *dir = nullptr, *sock = nullptr, *log = nullptr;
    char *build = nullptr;
};

struct ServerOptions {
    int workers = 4;
    int umask_value = -1;
    int dir_mode = -1;
    const char *ld = nullptr;
    const char *env_name = nullptr;
    const char *env_value = nullptr;
};

char *build_dir_for(const char *root, const char *prefix)
{
    char *build = text_format("%s/build", root);
    mkdir(build, 0777);
    std::array<char, PATH_MAX> directory = {};
    snprintf(directory.data(), directory.size(), "%s/%s-XXXXXX", build, prefix);
    free(build);
    char *made = mkdtemp(directory.data());
    if (!made)
        return nullptr;
    return text_dup(made);
}

bool server_start(Server *s, VccdContext *c, const ServerOptions &o)
{
    s->dir = build_dir_for(c->root, "vtest-vccd");
    if (!s->dir)
        return false;
    s->build = c->build;
    if (o.dir_mode >= 0)
        chmod(s->dir, static_cast<mode_t>(o.dir_mode));
    s->sock = text_format("%s/vccd.sock", s->dir);
    s->log = text_format("%s/vccd.log", s->dir);
    s->pid = fork();
    if (s->pid == 0) {
        int log = open(s->log, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        dup2(log, 1);
        dup2(log, 2);
        if (o.umask_value >= 0)
            umask(static_cast<mode_t>(o.umask_value));
        if (o.env_name)
            setenv(o.env_name, o.env_value, 1);
        char *vccd = text_format("%s/vccd", c->build);
        char *workers = text_format("%d", o.workers);
        if (o.ld)
            execl(vccd, vccd, "--sock", s->sock, "-j", workers, "--ld", o.ld,
                  static_cast<char *>(nullptr));
        execl(vccd, vccd, "--sock", s->sock, "-j", workers,
              static_cast<char *>(nullptr));
        _exit(127);
    }
    for (int i = 0; i < 500 && access(s->sock, F_OK); i++)
        usleep(20000);
    return access(s->sock, F_OK) == 0;
}

bool server_alive(Server *s)
{
    int st = 0;
    return waitpid(s->pid, &st, WNOHANG) == 0;
}

void server_stop(Server *s, int wait_seconds = 10)
{
    if (!s->pid)
        return;
    kill(s->pid, SIGTERM);
    double started = seconds_now();
    int st = 0;
    while (waitpid(s->pid, &st, WNOHANG) == 0) {
        if (seconds_now() - started > wait_seconds) {
            kill(s->pid, SIGKILL);
            waitpid(s->pid, &st, 0);
            break;
        }
        usleep(5000);
    }
    s->pid = 0;
}

const std::array<const char *, 3> target = {"--target=aarch64-linux-gnu",
                                            "-nostdinc", "-ffreestanding"};

/* the shim's command: the argv start with the shim and the target flags */
void shim_args(Run *r, Server *s, bool with_target)
{
    run_arg(r, text_format("%s/vcc", s->build));
    if (with_target)
        for (const char *t : target)
            run_arg(r, t);
    r->environment.add() = text_format("VCC_SOCK=%s", s->sock);
}

/* compile through the shim: the status; err gets the diagnostics */
int shim_cc(Server *s, const char *cwd, const char *src, const char *out,
            char **err, const char *extra1 = nullptr,
            const char *extra2 = nullptr, int umask_value = -1)
{
    Run r;
    shim_args(&r, s, true);
    if (extra1)
        run_arg(&r, extra1);
    if (extra2)
        run_arg(&r, extra2);
    run_arg(&r, "-c");
    run_arg(&r, "-o");
    run_arg(&r, out);
    run_arg(&r, src);
    r.cwd = cwd;
    r.umask_value = umask_value;
    run_wait_dir(&r, s->dir);
    if (err)
        *err = r.err;
    return r.status;
}

void directory_make(const char *dir)
{
    char *m = text_format("mkdir -p '%s'", dir);
    if (system(m))
        perror("mkdir");
    free(m);
}

void file_set(const char *dir, const char *name, const char *text)
{
    char *path = text_format("%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
    free(path);
}

/* a source file in dir (made when missing) */
char *tu(const char *dir, const char *name = "a.c",
         const char *text = "int v = 1;\n")
{
    directory_make(dir);
    file_set(dir, name, text);
    return text_dup(name);
}

char *object_bytes(const char *dir, const char *name, size_t *length)
{
    char *path = text_format("%s/%s", dir, name);
    char *bytes = file_text(path, length);
    free(path);
    return bytes;
}

bool same_bytes(const char *a, size_t an, const char *b, size_t bn)
{
    return an == bn && !memcmp(a, b, an);
}

/* ---- a raw client ---- */

struct Raw {
    bool got = false;
    int32_t status = 0;
};

struct RawOptions {
    int fd_count = 3;
    std::array<int, 4> fds = {0, 1, 2, 0};
    bool custom_header = false;
    VccdRequestHeader header = {};
    const char *payload = nullptr;
    size_t payload_length = 0;
    bool close_early = false;
    int timeout = 10;
};

Raw raw_request(const char *sock, const char *cwd, Array<char *> &argv,
                Array<char *> &env, const RawOptions &o)
{
    Raw result;
    size_t length = 0;
    const char *data = o.payload;
    char *built = nullptr;
    if (!data) {
        size_t total = strlen(cwd) + 1;
        for (int i = 0; i < argv.n; i++)
            total += strlen(argv[i]) + 1;
        for (int i = 0; i < env.n; i++)
            total += strlen(env[i]) + 1;
        built = static_cast<char *>(malloc(total));
        char *p = built;
        const size_t cwd_length = strlen(cwd) + 1;
        memcpy(p, cwd, cwd_length);
        p += cwd_length;
        for (int i = 0; i < argv.n; i++) {
            memcpy(p, argv[i], strlen(argv[i]) + 1);
            p += strlen(argv[i]) + 1;
        }
        for (int i = 0; i < env.n; i++) {
            memcpy(p, env[i], strlen(env[i]) + 1);
            p += strlen(env[i]) + 1;
        }
        data = built;
        length = total;
    } else {
        length = o.payload_length;
    }
    VccdRequestHeader header = {.magic = VCCD_PROTOCOL_MAGIC,
                                .argc = static_cast<uint32_t>(argv.n),
                                .envc = static_cast<uint32_t>(env.n),
                                .payload_len = static_cast<uint32_t>(length),
                                .build_id = 0,
                                .process_group = 0,
                                .padding = 0};
    if (o.custom_header)
        header = o.header;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    timeval tv = {.tv_sec = o.timeout, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect_unix(fd, sock)) {
        close(fd);
        free(built);
        return result;
    }
    iovec iov = {.iov_base = &header, .iov_len = sizeof header};
    std::array<char, CMSG_SPACE(4 * sizeof(int))> control = {};
    msghdr msg = {};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    if (o.fd_count > 0) {
        msg.msg_control = control.data();
        msg.msg_controllen =
            CMSG_SPACE(static_cast<size_t>(o.fd_count) * sizeof(int));
        cmsghdr *cm = CMSG_FIRSTHDR(&msg);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(static_cast<size_t>(o.fd_count) * sizeof(int));
        memcpy(CMSG_DATA(cm), o.fds.data(),
               static_cast<size_t>(o.fd_count) * sizeof(int));
    }
    signal(SIGPIPE, SIG_IGN);
    if (sendmsg(fd, &msg, MSG_NOSIGNAL) < 0) {
        close(fd);
        free(built);
        return result;
    }
    if (o.close_early) {
        close(fd);
        free(built);
        return result;
    }
    size_t sent = 0;
    while (sent < length) {
        ssize_t n = send(fd, data + sent, length - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            close(fd);
            free(built);
            return result;
        }
        sent += static_cast<size_t>(n);
    }
    std::array<char, 4> reply = {};
    size_t have = 0;
    while (have < 4) {
        ssize_t n = recv(fd, reply.data() + have, 4 - have, 0);
        if (n <= 0)
            break;
        have += static_cast<size_t>(n);
    }
    if (have == 4) {
        memcpy(&result.status, reply.data(), 4);
        result.got = true;
    }
    close(fd);
    free(built);
    return result;
}

Array<char *> strings(std::initializer_list<const char *> list)
{
    Array<char *> a;
    for (const char *s : list)
        a.add() = text_dup(s);
    return a;
}

/* ---- the cases ---- */

char *case_native_compile_and_link(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/native", s.dir);
    tu(d, "foo.c",
       "#include <stdio.h>\nint main(void) { puts(\"native\"); return 7; }\n");
    Run r;
    shim_args(&r, &s, false);
    run_arg(&r, "-o");
    run_arg(&r, "main");
    run_arg(&r, "foo.c");
    r.cwd = d;
    run_wait_dir(&r, s.dir);
    char *problem = nullptr;
    if (r.status) {
        problem = text_format("build: %d %s", r.status, r.err);
    } else {
        Run p;
        run_arg(&p, text_format("%s/main", d));
        p.cwd = d;
        p.timeout = 10;
        run_wait_dir(&p, s.dir);
        if (p.status != 7 || strcmp(p.out, "native\n"))
            problem = text_format("program: %d %s %s", p.status, p.out, p.err);
    }
    server_stop(&s);
    return problem;
}

char *case_command_help(VccdContext *c)
{
    struct Tool {
        const char *name, *option;
    };
    static constexpr std::array<Tool, 16> tools = {
        {{.name = "vcc", .option = "-fsyntax-only"},
         {.name = "vas", .option = "-c"},
         {.name = "vld", .option = "--entry"},
         {.name = "var", .option = "--thin"},
         {.name = "vsh/sh", .option = "-ec"},
         {.name = "vcc-nm", .option = "--numeric-sort"},
         {.name = "vcc-objcopy", .option = "--rename-section"},
         {.name = "vlink", .option = "--entry"},
         {.name = "vnm", .option = "--defined-only"},
         {.name = "vobjcopy", .option = "--add-section"},
         {.name = "vasm", .option = "-gdwarf-N"},
         {.name = "vccd", .option = "--listen-fd"},
         {.name = "vpp", .option = "--batch"},
         {.name = "lextest", .option = "idcheck"},
         {.name = "virtest", .option = "--no-verify"},
         {.name = "viralloc", .option = "--sweep"}}};
    char *dir = build_dir_for(c->root, "vtest-vccd-help");
    for (const Tool &t : tools) {
        Run r;
        run_arg(&r, text_format("%s/%s", c->build, t.name));
        run_arg(&r, "--help");
        r.environment.add() = text_dup("VCC_SOCK=/no-such-vccd.sock");
        r.timeout = 5;
        run_wait_dir(&r, dir);
        if (r.status != 0 || r.err[0] || !strstr(r.out, t.option))
            return text_format("%s --help: status %d, stderr %s, stdout %s",
                               t.name, r.status, r.err, r.out);
    }
    return nullptr;
}

char *case_socket_mode_ignores_umask(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.umask_value = 0;
    o.dir_mode = 0755;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    struct stat st = {};
    stat(s.sock, &st);
    server_stop(&s);
    if (!((st.st_mode & 077) == 0))
        return text_format("socket mode %o: other users can connect",
                           st.st_mode & 0777);
    return nullptr;
}

char *case_default_socket_not_in_tmp(VccdContext *c)
{
    for (const char *f : {"bin/vcc/shim.cpp", "server/vccd.cpp"}) {
        char *path = text_format("%s/src/%s", c->root, f);
        size_t length = 0;
        char *text = file_text(path, &length);
        if (!(text))
            return text_format("cannot read %s", path);
        if (!(!strstr(text, "\"/tmp/vccd.sock\"")))
            return text_format("%s: default socket /tmp/vccd.sock", f);
    }
    return nullptr;
}

char *case_wrong_fd_count(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d);
    Array<char *> argv =
        strings({"vcc", "--target=aarch64-linux-gnu", "-c", "-o", "x.o", src});
    Array<char *> env;
    std::array<int, 2> p = {};
    if (pipe(p.data()))
        return text_dup("pipe");
    char *problem = nullptr;
    for (int variant = 0; variant < 4 && !problem; variant++) {
        RawOptions o;
        if (variant == 0) {
            o.fd_count = 0;
        } else if (variant == 1) {
            o.fd_count = 1;
            o.fds = {p[0], 0, 0, 0};
        } else if (variant == 2) {
            o.fd_count = 2;
            o.fds = {p[0], p[1], 0, 0};
        } else {
            o.fd_count = 4;
            o.fds = {0, 1, 2, p[1]};
        }
        for (int rep = 0; rep < 5 && !problem; rep++) {
            Raw r = raw_request(s.sock, d, argv, env, o);
            if (r.got && r.status == 0)
                problem =
                    text_format("request with %d fds accepted", o.fd_count);
        }
    }
    close(p[0]);
    close(p[1]);
    if (!problem && !server_alive(&s))
        problem = text_dup("vccd died");
    if (!problem) {
        char *err = nullptr;
        int st = shim_cc(&s, d, src, "a.o", &err);
        if (st)
            problem =
                text_format("normal job after bad requests: %d %s", st, err);
    }
    server_stop(&s);
    return problem;
}

char *case_ar_response_file(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *problem = nullptr;
    const std::array<const char *, 2> names = {"a", "b c"};
    for (const char *n : names) {
        char *file = text_format("%s.c", n);
        char *ident = text_dup(n);
        for (char *q = ident; *q; q++)
            if (*q == ' ')
                *q = '_';
        char *text = text_format("int %s(void) { return 1; }\n", ident);
        tu(d, file, text);
        char *out = text_format("%s.o", n);
        char *err = nullptr;
        int st = shim_cc(&s, d, file, out, &err);
        if (st && !problem)
            problem = text_format("cc %s: %d %s", file, st, err);
    }
    if (!problem) {
        file_set(d, "lib.a.rsp", "a.o \"b c.o\"\n");
        Run r;
        run_arg(&r, text_format("%s/var", c->build));
        run_arg(&r, "rcs");
        run_arg(&r, "lib.a");
        run_arg(&r, "@lib.a.rsp");
        r.environment.add() = text_format("VCC_SOCK=%s", s.sock);
        r.cwd = d;
        run_wait_dir(&r, s.dir);
        if (r.status) {
            problem = text_format("var rcs: %d %s", r.status, r.err);
        } else {
            Run t;
            run_arg(&t, text_format("%s/var", c->build));
            run_arg(&t, "t");
            run_arg(&t, "lib.a");
            t.environment.add() = text_format("VCC_SOCK=%s", s.sock);
            t.cwd = d;
            run_wait_dir(&t, s.dir);
            if (strncmp(t.out, "a.o\nb c.o\n", 10))
                problem = text_format("members %s", t.out);
        }
    }
    server_stop(&s);
    return problem;
}

char *case_spawned_tool_env_clean(VccdContext *c)
{
    char *d0 = build_dir_for(c->root, "vtest-vccd-ld");
    char *dump = text_format("%s/env.txt", d0);
    char *script = text_format("%s/ld", d0);
    char *body = text_format("#!/bin/sh\nenv > %s\n", dump);
    file_set(d0, "ld", body);
    chmod(script, 0755);
    Server s;
    ServerOptions o;
    o.ld = script;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    Array<char *> argv = strings({"ld", "x.o", "-o", "x"});
    Array<char *> env = strings({"DYLD_INSERT_LIBRARIES=/nonexistent",
                                 "LD_PRELOAD=/nonexistent", "VCC_TEST_KEEP=1",
                                 "PATH=/usr/bin:/bin"});
    Raw r = raw_request(s.sock, d0, argv, env, {});
    char *problem = nullptr;
    size_t length = 0;
    char *e = file_text(dump, &length);
    if (!r.got || r.status != 0)
        problem = text_format("link status %d", r.status);
    else if (!e || !strstr(e, "VCC_TEST_KEEP=1"))
        problem = text_dup("the request env did not reach the tool");
    else if (strstr(e, "DYLD_INSERT_LIBRARIES") || strstr(e, "LD_PRELOAD"))
        problem = text_dup("loader variables reached the tool");
    server_stop(&s);
    return problem;
}

char *case_request_2mb(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d);
    Array<char *> argv = strings({"vcc", "--target=aarch64-linux-gnu",
                                  "-nostdinc", "-ffreestanding", "-c", "-o"});
    argv.add() = text_format("%s/big.o", d);
    argv.add() = src;
    Array<char *> env;
    size_t big = 2 << 20;
    char *value = static_cast<char *>(malloc(big + 5));
    memcpy(value, "BIG=", 4);
    memset(value + 4, 'x', big);
    value[big + 4] = 0;
    env.add() = value;
    env.add() = text_dup("PATH=/usr/bin:/bin");
    Raw r = raw_request(s.sock, d, argv, env, {});
    server_stop(&s);
    if (!(r.got && r.status == 0))
        return text_format("status %d for a 2 MB request", r.status);
    return nullptr;
}

char *case_sigterm_drains(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    directory_make(d);
    FILE *f = fopen(text_format("%s/big.c", d), "wb");
    for (int i = 0; i < 600000; i++)
        fprintf(f, "int f%d(int x) { return x * %d + (x >> 3) - %d; }\n", i, i,
                i);
    fclose(f);
    Run r;
    shim_args(&r, &s, true);
    run_arg(&r, "-c");
    run_arg(&r, "-o");
    run_arg(&r, "big.o");
    run_arg(&r, "big.c");
    r.cwd = d;
    r.timeout =
        400; /* the TSan build compiles the 600000 functions in minutes */
    run_start(&r, s.dir);
    sleep_seconds(0.4);
    int st = 0;
    if (waitpid(r.pid, &st, WNOHANG) == r.pid) {
        server_stop(&s);
        return text_dup("the job ended before SIGTERM: nothing drained");
    }
    kill(s.pid, SIGTERM);
    run_finish(&r);
    char *problem = nullptr;
    if (r.status)
        problem = text_format("job interrupted: status %d %s", r.status, r.err);
    else if (access(text_format("%s/big.o", d), F_OK))
        problem = text_dup("no object");
    if (!problem) {
        double started = seconds_now();
        while (server_alive(&s) && seconds_now() - started < 10)
            usleep(10000);
        if (!access(s.sock, F_OK))
            problem = text_dup("socket left behind");
    }
    server_stop(&s);
    return problem;
}

char *case_request_env_reaches_job(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    directory_make(text_format("%s/cp", d));
    file_set(d, "cp/e.h", "#define FROM_CPATH 7\n");
    char *src =
        tu(d, "e.c",
           "#include \"e.h\"\nconst char *s = __DATE__; int k = FROM_CPATH;\n");
    Run r;
    shim_args(&r, &s, true);
    run_arg(&r, "-E");
    run_arg(&r, "-P");
    run_arg(&r, src);
    r.environment.add() = text_dup("SOURCE_DATE_EPOCH=0");
    r.environment.add() = text_dup("CPATH=cp");
    r.cwd = d;
    run_wait_dir(&r, s.dir);
    server_stop(&s);
    if (!(r.status == 0))
        return text_format("status %d %s", r.status, r.err);
    if (!(strstr(r.out, "\"Jan  1 1970\"")))
        return text_format("__DATE__ not from SOURCE_DATE_EPOCH: %s", r.out);
    if (!(strstr(r.out, "k = 7")))
        return text_format("CPATH not used");
    return nullptr;
}

char *case_compile_shapes_not_forwarded(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d, "s.c", "int g; int f(void) { return g; }\n");
    struct Shape {
        std::array<const char *, 8> words;
        const char *output;
    };
    const std::array<Shape, 6> shapes = {
        {{.words = {"-c", src, "-O2", "-o", "x0.o"}, .output = "x0.o"},
         {.words = {"-o", "x1.o", "-c", src}, .output = "x1.o"},
         {.words = {"-fPIC", "-c", "-o", "x2.o", src}, .output = "x2.o"},
         {.words = {"-c", src, "-MD", "-MF", "x3.d", "-o", "x3.o"},
          .output = "x3.o"},
         {.words = {"-S", src, "-o", "x4.o"}, .output = "x4.o"},
         {.words = {"-O2", "-S", src}, .output = "s.s"}}};
    char *problem = nullptr;
    for (const Shape &sh : shapes) {
        Run r;
        run_arg(&r, text_format("%s/vcc", c->build));
        if (strcmp(sh.words[0], "-o")) {
            for (const char *t : target)
                run_arg(&r, t);
            for (const char *w : sh.words)
                if (w)
                    run_arg(&r, w);
        } else {
            run_arg(&r, sh.words[0]);
            run_arg(&r, sh.words[1]);
            for (const char *t : target)
                run_arg(&r, t);
            for (size_t i = 2; i < sh.words.size(); i++)
                if (sh.words[i])
                    run_arg(&r, sh.words[i]);
        }
        r.environment.add() = text_format("VCC_SOCK=%s", s.sock);
        r.cwd = d;
        run_wait_dir(&r, s.dir);
        char *path = text_format("%s/%s", d, sh.output);
        if ((r.status || access(path, F_OK)) && !problem)
            problem =
                text_format("%s: status %d %s", sh.words[0], r.status, r.err);
    }
    if (!problem) {
        size_t length = 0;
        char *asm_text = object_bytes(d, "x4.o", &length);
        const char *p = asm_text;
        while (p && (*p == ' ' || *p == '\t' || *p == '\n'))
            p++;
        if (!p || strncmp(p, ".text", 5))
            problem = text_dup("-S did not write assembly");
    }
    server_stop(&s);
    return problem;
}

char *case_dumpmachine_as_clang(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    struct Pair {
        const char *given, *want;
    };
    const std::array<Pair, 3> pairs = {
        {{.given = "aarch64-linux-gnu", .want = "aarch64-unknown-linux-gnu\n"},
         {.given = "arm64-linux-gnu", .want = "arm64-unknown-linux-gnu\n"},
         {.given = "aarch64-unknown-linux-gnu",
          .want = "aarch64-unknown-linux-gnu\n"}}};
    char *problem = nullptr;
    for (const Pair &p : pairs) {
        Run r;
        shim_args(&r, &s, false);
        run_arg(&r, text_format("--target=%s", p.given));
        run_arg(&r, "-dumpmachine");
        r.cwd = s.dir;
        run_wait_dir(&r, s.dir);
        if ((r.status || strcmp(r.out, p.want)) && !problem)
            problem = text_format("%s: status %d %s", p.given, r.status, r.out);
    }
    server_stop(&s);
    return problem;
}

char *case_stdin_not_forwarded(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "h.h", "int y;\n");
    char *problem = nullptr;
    Run e;
    shim_args(&e, &s, true);
    for (const char *w : {"-E", "-P", "-x", "c", "-"})
        run_arg(&e, w);
    e.input = "__clang_major__ __FILE__\n";
    e.cwd = d;
    run_wait_dir(&e, s.dir);
    if (e.status || !strstr(e.out, "\"<stdin>\""))
        problem = text_format("-E -: status %d %s %s", e.status, e.out, e.err);
    if (!problem) {
        size_t cap = 100000;
        char *big = static_cast<char *>(malloc(cap));
        int n = snprintf(big, cap, "#include \"h.h\"\nint big[] = {");
        for (int i = 0; i < 5000; i++)
            n += snprintf(big + n, cap - static_cast<size_t>(n), "1,");
        snprintf(big + n, cap - static_cast<size_t>(n), "1};\n");
        Run r;
        shim_args(&r, &s, true);
        for (const char *w :
             {"-Wp,-MMD,s.d", "-c", "-x", "c", "-", "-o", "s.o"})
            run_arg(&r, w);
        r.input = big;
        r.cwd = d;
        run_wait_dir(&r, s.dir);
        size_t length = 0;
        char *deps = object_bytes(d, "s.d", &length);
        if (r.status || access(text_format("%s/s.o", d), F_OK))
            problem = text_format("-c -: status %d %s", r.status, r.err);
        else if (!deps || strcmp(deps, "s.o: h.h\n"))
            problem = text_format("stdin deps: %s", deps);
    }
    server_stop(&s);
    return problem;
}

char *case_other_build_refused(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d);
    Array<char *> argv = strings({"vcc", "--target=aarch64-linux-gnu",
                                  "-nostdinc", "-ffreestanding", "-c"});
    argv.add() = src;
    Array<char *> env;
    RawOptions o;
    o.custom_header = true;
    o.header = {.magic = VCCD_PROTOCOL_MAGIC,
                .argc = static_cast<uint32_t>(argv.n),
                .envc = 0,
                .payload_len = 0,
                .build_id = 12345,
                .process_group = 0,
                .padding = 0};
    size_t total = strlen(d) + 1;
    for (int i = 0; i < argv.n; i++)
        total += strlen(argv[i]) + 1;
    char *payload = static_cast<char *>(malloc(total));
    char *p = payload;
    memcpy(p, d, strlen(d) + 1);
    p += strlen(d) + 1;
    for (int i = 0; i < argv.n; i++) {
        memcpy(p, argv[i], strlen(argv[i]) + 1);
        p += strlen(argv[i]) + 1;
    }
    o.header.payload_len = static_cast<uint32_t>(total);
    o.payload = payload;
    o.payload_length = total;
    Raw r = raw_request(s.sock, d, argv, env, o);
    char *problem = nullptr;
    if (!r.got || r.status != VCCD_STATUS_RETRY)
        problem = text_format(
            "status %d for a foreign build id (want VCCD_STATUS_RETRY)",
            r.status);
    if (!problem) {
        sleep_seconds(0.5);
        size_t length = 0;
        char *log = file_text(s.log, &length);
        if (!log || !strstr(log, "restarting"))
            problem = text_dup("the idle server did not restart");
    }
    if (!problem) {
        char *err = nullptr;
        int st = shim_cc(&s, d, src, "a.o", &err);
        if (st)
            problem = text_format("the real shim (same build) is served: %d %s",
                                  st, err);
    }
    server_stop(&s);
    return problem;
}

char *case_garbage_requests(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d);
    Array<char *> argv = strings({"vcc", "--target=aarch64-linux-gnu",
                                  "-nostdinc", "-ffreestanding", "-c"});
    argv.add() = src;
    Array<char *> env;
    size_t total = strlen(d) + 1;
    for (int i = 0; i < argv.n; i++)
        total += strlen(argv[i]) + 1;
    char *good = static_cast<char *>(malloc(total + 200));
    char *p = good;
    memcpy(p, d, strlen(d) + 1);
    p += strlen(d) + 1;
    for (int i = 0; i < argv.n; i++) {
        memcpy(p, argv[i], strlen(argv[i]) + 1);
        p += strlen(argv[i]) + 1;
    }
    char *nonul = static_cast<char *>(malloc(total));
    memcpy(nonul, good, total);
    for (size_t i = 0; i < total; i++)
        if (!nonul[i])
            nonul[i] = 'x';
    char *only_cwd = text_dup(d);
    const auto argc = static_cast<uint32_t>(argv.n);
    const auto len = static_cast<uint32_t>(total);
    struct Bad {
        VccdRequestHeader header;
        const char *payload;
        size_t payload_length;
        bool close_early;
        size_t header_bytes;
    };
    const uint32_t m = VCCD_PROTOCOL_MAGIC;
    const std::array<Bad, 12> bad = {{
        {.header = {.magic = 0xdeadbeef,
                    .argc = argc,
                    .envc = 0,
                    .payload_len = len,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = argc,
                    .envc = 0,
                    .payload_len = 1u << 31,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = 1u << 30,
                    .envc = 1u << 30,
                    .payload_len = len,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = argc + 50,
                    .envc = 0,
                    .payload_len = len,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = 0,
                    .envc = 0,
                    .payload_len = len,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = argc,
                    .envc = 0,
                    .payload_len = len + 100,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total,
         .close_early = true,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = argc,
                    .envc = 0,
                    .payload_len = len,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = nonul,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = 0,
                    .argc = 0,
                    .envc = 0,
                    .payload_len = 0,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = "",
         .payload_length = 0,
         .close_early = true,
         .header_bytes = 2},
        {.header = {.magic = m,
                    .argc = 0xffffffffu,
                    .envc = 1,
                    .payload_len = static_cast<uint32_t>(strlen(d) + 1),
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = only_cwd,
         .payload_length = strlen(d) + 1,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = 0xffffffffu,
                    .envc = 2,
                    .payload_len = len,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = argc,
                    .envc = 0,
                    .payload_len = len - 1,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 0},
         .payload = good,
         .payload_length = total - 1,
         .close_early = false,
         .header_bytes = 0},
        {.header = {.magic = m,
                    .argc = argc,
                    .envc = 0,
                    .payload_len = len,
                    .build_id = 0,
                    .process_group = 0,
                    .padding = 1},
         .payload = good,
         .payload_length = total,
         .close_early = false,
         .header_bytes = 0},
    }};
    char *problem = nullptr;
    for (size_t i = 0; i < bad.size() && !problem; i++) {
        RawOptions o;
        o.custom_header = true;
        o.header = bad[i].header;
        o.payload = bad[i].payload;
        o.payload_length = bad[i].payload_length;
        o.close_early = bad[i].close_early;
        o.timeout = 5;
        if (bad[i].header_bytes) {
            /* a header cut short: send 2 bytes and close */
            int fd = socket(AF_UNIX, SOCK_STREAM, 0);
            if (!connect_unix(fd, s.sock)) {
                const std::array<char, 2> cut = {'r', 'o'};
                if (send(fd, cut.data(), cut.size(), MSG_NOSIGNAL) < 0)
                    perror("send");
            }
            close(fd);
        } else {
            Raw r = raw_request(s.sock, d, argv, env, o);
            if (r.got && r.status == 0)
                problem = text_format("garbage request %zu accepted", i);
        }
        if (!problem && !server_alive(&s))
            problem = text_format("vccd died on garbage request %zu", i);
    }
    if (!problem) {
        char *err = nullptr;
        int st = shim_cc(&s, d, src, "a.o", &err);
        if (st)
            problem = text_format("normal job after garbage: %d %s", st, err);
    }
    server_stop(&s);
    return problem;
}

char *case_idle_connections_do_not_stall(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.workers = 2;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    std::array<int, 4> idle = {};
    for (int &fd : idle) {
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (connect_unix(fd, s.sock))
            perror("connect");
    }
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d);
    Run r;
    shim_args(&r, &s, true);
    for (const char *w : {"-c", "-o", "a.o"})
        run_arg(&r, w);
    run_arg(&r, src);
    r.cwd = d;
    r.timeout = 10;
    run_wait_dir(&r, s.dir);
    for (int fd : idle)
        close(fd);
    server_stop(&s);
    if (!(r.status != -1))
        return text_format(
            "job did not finish in 10 s with 4 idle connections open");
    if (!(r.status == 0))
        return text_format("job failed: %d %s", r.status, r.err);
    return nullptr;
}

/* compile, change, compile again; the objects are in 1.o and 2.o */
char *two_builds(Server *s, const char *d, const char *src,
                 const char *change_file, const char *change_text,
                 const char *extra1 = nullptr, const char *extra2 = nullptr)
{
    char *err = nullptr;
    int st = shim_cc(s, d, src, "1.o", &err, extra1, extra2);
    if (!(st == 0))
        return text_format("first build: %d %s", st, err);
    sleep_seconds(0.01);
    file_set(d, change_file, change_text);
    st = shim_cc(s, d, src, "2.o", &err, extra1, extra2);
    if (!(st == 0))
        return text_format("second build: %d %s", st, err);
    return nullptr;
}

/* the same compile in a brand-new server */
bool fresh_object(VccdContext *c, const char *d, const char *src,
                  const char *out, char **bytes, size_t *length)
{
    Server f;
    if (!server_start(&f, c, {}))
        return false;
    char *err = nullptr;
    int st = shim_cc(&f, d, src, out, &err);
    server_stop(&f);
    if (st)
        return false;
    *bytes = object_bytes(d, out, length);
    return true;
}

char *objects_differ(const char *d, const char *what)
{
    size_t an = 0, bn = 0;
    char *a = object_bytes(d, "1.o", &an);
    char *b = object_bytes(d, "2.o", &bn);
    if (!(a && b && !same_bytes(a, an, b, bn)))
        return text_format("%s", what);
    return nullptr;
}

char *case_edited_header_rebuilds(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "h.h", "#define N 1\n");
    char *src = tu(d, "a.c", "#include \"h.h\"\nint v = N;\n");
    char *problem = two_builds(&s, d, src, "h.h", "#define N 22222\n");
    if (!problem)
        problem = objects_differ(
            d, "the object did not change after the header was edited");
    if (!problem) {
        size_t bn = 0, fn = 0;
        char *b = object_bytes(d, "2.o", &bn);
        char *f = nullptr;
        if (!fresh_object(c, d, src, "3.o", &f, &fn) ||
            !same_bytes(b, bn, f, fn))
            problem = text_dup("second build differs from a fresh server");
    }
    server_stop(&s);
    return problem;
}

char *case_edited_main_file_rebuilds(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d, "a.c", "int v = 1;\n");
    char *problem = two_builds(&s, d, src, "a.c", "int v = 22222;\n");
    if (!problem)
        problem = objects_differ(
            d, "the object did not change after the source was edited");
    server_stop(&s);
    return problem;
}

char *case_file_rewritten_within_one_build(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    directory_make(d);
    char *cc = text_format(
        "%s/vcc --target=aarch64-linux-gnu -nostdinc -ffreestanding", c->build);
    char *script =
        text_format("echo '#error error' > t.c; %s -c t.c -o 0.o 2>/dev/null; "
                    "echo 'int v = 1;' > t.c; %s -c t.c -o 1.o && "
                    "echo 'int v = 22222;' > t.c; %s -c t.c -o 2.o && "
                    "echo 'int v = 3;' > t.c; %s -c t.c -o 3.o",
                    cc, cc, cc, cc);
    Run r;
    run_arg(&r, "/bin/sh");
    run_arg(&r, "-c");
    run_arg(&r, script);
    r.environment.add() = text_format("VCC_SOCK=%s", s.sock);
    r.cwd = d;
    run_wait_dir(&r, s.dir);
    char *problem = nullptr;
    if (r.status) {
        problem = text_format("status %d: %s", r.status, r.err);
    } else {
        size_t an = 0, bn = 0, cn = 0, fn = 0;
        char *a = object_bytes(d, "1.o", &an);
        char *b = object_bytes(d, "2.o", &bn);
        char *o3 = object_bytes(d, "3.o", &cn);
        if (same_bytes(a, an, b, bn) || same_bytes(b, bn, o3, cn) ||
            same_bytes(a, an, o3, cn)) {
            problem = text_dup(
                "a rewritten file was compiled with its earlier bytes");
        } else {
            char *f = nullptr;
            if (!fresh_object(c, d, "t.c", "4.o", &f, &fn) ||
                !same_bytes(o3, cn, f, fn))
                problem =
                    text_dup("the last object differs from a fresh server");
        }
    }
    server_stop(&s);
    return problem;
}

char *case_header_created_after_miss(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d, "a.c",
                   "#if __has_include(\"n.h\")\n#include "
                   "\"n.h\"\n#else\n#define N 1\n#endif\nint v = N;\n");
    char *problem = two_builds(&s, d, src, "n.h", "#define N 22222\n");
    if (!problem)
        problem = objects_differ(
            d, "the new header was not found in the second build");
    server_stop(&s);
    return problem;
}

char *case_header_shadowed_by_new_file(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    directory_make(text_format("%s/i1", d));
    directory_make(text_format("%s/i2", d));
    file_set(d, "i2/h.h", "#define N 1\n");
    char *src = tu(d, "a.c", "#include \"h.h\"\nint v = N;\n");
    char *err = nullptr;
    int st = shim_cc(&s, d, src, "1.o", &err, "-Ii1", "-Ii2");
    char *problem = nullptr;
    if (st) {
        problem = text_dup(err);
    } else {
        file_set(d, "i1/h.h", "#define N 22222\n");
        st = shim_cc(&s, d, src, "2.o", &err, "-Ii1", "-Ii2");
        if (st)
            problem = text_dup(err);
        else
            problem = objects_differ(d, "i1/h.h was not picked up");
    }
    server_stop(&s);
    return problem;
}

char *case_output_mode_follows_client_umask(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.umask_value = 022;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d);
    char *err = nullptr;
    int st = shim_cc(&s, d, src, "a.o", &err, nullptr, nullptr, 077);
    struct stat sb = {};
    stat(text_format("%s/a.o", d), &sb);
    server_stop(&s);
    if (!(st == 0))
        return text_format("%s", err);
    if (!((sb.st_mode & 0777) == 0600))
        return text_format("output mode %o with client umask 077 (want 600)",
                           sb.st_mode & 0777);
    return nullptr;
}

/* many clients at once in different directories */
char *parallel_jobs(VccdContext *c, Server *s, int count, int rounds,
                    bool distinct, char **why)
{
    for (int round = 0; round < rounds; round++) {
        Array<Run *> runs;
        for (int i = 0; i < count; i++) {
            char *d = text_format("%s/w%d", s->dir, i);
            char *text =
                text_format("int v%d = %d;\nint f(void) { return v%d * %d; }\n",
                            i, i, i, i);
            char *src = tu(d, "a.c", text);
            auto *r = static_cast<Run *>(calloc(1, sizeof(Run)));
            r->umask_value = -1;
            r->group = true;
            r->timeout = 60;
            shim_args(r, s, true);
            run_arg(r, "-c");
            run_arg(r, "-o");
            run_arg(r, text_format("%d-%d.o", round, i));
            run_arg(r, src);
            r->cwd = d;
            run_start(r, s->dir);
            runs.add() = r;
        }
        for (int i = 0; i < count; i++) {
            run_finish(runs[i]);
            if (runs[i]->status) {
                *why = text_format("job %d: status %d %s", i, runs[i]->status,
                                   runs[i]->err);
                return *why;
            }
            if (distinct) {
                size_t length = 0;
                char *o =
                    object_bytes(text_format("%s/w%d", s->dir, i),
                                 text_format("%d-%d.o", round, i), &length);
                char *name = text_format("v%d", i);
                if (!o || !memmem(o, length, name, strlen(name))) {
                    *why =
                        text_format("job %d: object does not define v%d", i, i);
                    return *why;
                }
            }
        }
    }
    (void)c;
    return nullptr;
}

char *case_concurrent_jobs_isolated(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *why = nullptr;
    parallel_jobs(c, &s, 32, 1, true, &why);
    server_stop(&s);
    return why;
}

char *case_memory_restart_between_builds(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.env_name = "VCC_RESTART_MB";
    o.env_value = "1";
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    char *why = nullptr;
    parallel_jobs(c, &s, 6, 3, false, &why);
    if (!why && !server_alive(&s))
        why = text_dup("vccd died");
    if (!why) {
        size_t length = 0;
        char *log = file_text(s.log, &length);
        int restarts = 0;
        for (const char *at = log; at && (at = strstr(at, "restarting")); at++)
            restarts++;
        if (restarts < 2)
            why = text_format("%d restarts in the log", restarts);
    }
    server_stop(&s);
    return why;
}

/* ---- the cases of the old bench/vccd-test.py that needed more than a socket ---- */

constexpr int long_functions = 600000;

/* a compile still running when the caller goes on: a TU of many functions, in a group of its own */
void write_big_tu(const char *dir, int functions)
{
    directory_make(dir);
    FILE *f = fopen(text_format("%s/big.c", dir), "wb");
    for (int i = 0; i < functions; i++)
        fprintf(f, "int f%d(int x) { return x * %d + (x >> 3) - %d; }\n", i, i,
                i);
    fclose(f);
}

int slow_functions(VccdContext *c)
{
    if (strstr(c->build, "tsan"))
        return long_functions / 4;
    return long_functions;
}

Run *shim_start_cc(Server *s, const char *cwd, const char *src, const char *out,
                   pid_t group)
{
    auto *r = static_cast<Run *>(calloc(1, sizeof(Run)));
    r->umask_value = -1;
    r->group = true;
    r->join_group = group;
    r->timeout = 120;
    shim_args(r, s, true);
    run_arg(r, "-c");
    run_arg(r, "-o");
    run_arg(r, out);
    run_arg(r, src);
    r->cwd = cwd;
    run_start(r, s->dir);
    return r;
}

/* the long job of the caches cases: null, or why it ended before the test could use it */
Run *long_job(VccdContext *c, Server *s, const char *d, char **why)
{
    write_big_tu(d, slow_functions(c));
    Run *r = shim_start_cc(s, d, "big.c", "big.o", 0);
    sleep_seconds(0.5);
    int st = 0;
    if (waitpid(r->pid, &st, WNOHANG) == r->pid) {
        *why = text_dup("the long job ended too early for this test");
        return nullptr;
    }
    return r;
}

void long_job_end(Run *r)
{
    if (!r)
        return;
    kill(r->pid, SIGKILL);
    run_finish(r);
}

/* how often NEEDLE is in TEXT */
int occurrences(const char *text, const char *needle)
{
    int n = 0;
    for (const char *at = text; (at = strstr(at, needle)); at++)
        n++;
    return n;
}

char *case_peer_other_user(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.dir_mode = 0755;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    /* even when the file mode lets it through, the uid check must not */
    chmod(s.sock, 0777);
    char *d = text_format("%s/w", s.dir);
    char *src = tu(d, "a.c");
    chmod(d, 0777);
    Run r;
    for (const char *a : {"/usr/bin/env", "sudo", "-n", "-u", "nobody", "env"})
        run_arg(&r, a);
    run_arg(&r, text_format("VCC_SOCK=%s", s.sock));
    run_arg(&r, text_format("%s/vcc", s.build));
    for (const char *t : target)
        run_arg(&r, t);
    run_arg(&r, "-c");
    run_arg(&r, src);
    r.cwd = d;
    run_wait_dir(&r, s.dir);
    char *problem = nullptr;
    if (!r.status)
        problem = text_dup("a job from uid nobody was run");
    server_stop(&s);
    return problem;
}

char *case_autostart_default_socket(VccdContext *c)
{
    char *t = build_dir_for(c->root, "vtest-auto");
    if (!t)
        return text_dup("no directory");
    char *d = text_format("%s/w", t);
    char *src = tu(d);
    Array<Run *> runs;
    for (int i = 0; i < 4; i++) {
        auto *r = static_cast<Run *>(calloc(1, sizeof(Run)));
        r->umask_value = -1;
        r->group = true;
        r->timeout = 30;
        run_arg(r, text_format("%s/vcc", c->build));
        for (const char *a : target)
            run_arg(r, a);
        run_arg(r, "-c");
        run_arg(r, "-o");
        run_arg(r, text_format("%d.o", i));
        run_arg(r, src);
        r->unset = "VCC_SOCK XDG_RUNTIME_DIR";
        r->environment.add() = text_format("TMPDIR=%s", t);
        r->cwd = d;
        run_start(r, t);
        runs.add() = r;
    }
    char *problem = nullptr;
    for (int i = 0; i < 4; i++) {
        run_finish(runs[i]);
        if (!problem && runs[i]->status)
            problem = text_format("shim %d: exit %d %s", i, runs[i]->status,
                                  runs[i]->err);
    }
    char *pattern = text_format("vccd --sock %s/", t);
    if (!problem) {
        Run p;
        run_arg(&p, "/usr/bin/pgrep");
        run_arg(&p, "-f");
        run_arg(&p, pattern);
        p.group = false;
        run_wait_dir(&p, t);
        int servers = 0;
        for (const char *l = p.out; *l;) {
            servers++;
            const char *nl = strchr(l, '\n');
            if (!nl)
                break;
            l = nl + 1;
        }
        if (servers != 1)
            problem = text_format("%d servers started", servers);
    }
    Run k;
    run_arg(&k, "/usr/bin/pkill");
    run_arg(&k, "-f");
    run_arg(&k, pattern);
    k.group = false;
    run_wait_dir(&k, t);
    return problem;
}

char *case_killed_client_no_output(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    write_big_tu(d, long_functions);
    Run *r = shim_start_cc(&s, d, "big.c", "big.o", 0);
    sleep_seconds(0.4);
    kill(r->pid, SIGKILL);
    run_finish(r);
    sleep_seconds(3);
    char *problem = nullptr;
    if (!access(text_format("%s/big.o", d), F_OK))
        problem = text_dup("object written for a client that had gone");
    if (!problem) {
        /* (a temporary beside the object would be left behind) */
        char *listing = command_output(text_format("ls '%s'", d));
        if (listing && strstr(listing, ".tmp"))
            problem = text_dup("temporary left behind");
    }
    if (!problem) {
        char *err = nullptr;
        int st = shim_cc(&s, d, tu(d), "a.o", &err);
        if (st)
            problem = text_format("server after: %d %s", st, err);
    }
    /* SIGTERM waits for the abandoned job: the next request's new build no longer drains it */
    server_stop(&s, 300);
    return problem;
}

char *case_edit_seen_by_build_started_while_another_runs(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "h.h", "#define N 1\n");
    char *src = tu(d, "a.c", "#include \"h.h\"\nint v = N;\n");
    char *problem = nullptr;
    Run *a = long_job(c, &s, d, &problem);
    if (a) {
        char *err = nullptr;
        int st = shim_cc(&s, d, src, "1.o", &err);
        if (st)
            problem = text_format("%s", err);
        if (!problem) {
            sleep_seconds(0.01);
            file_set(d, "h.h", "#define N 22222\n");
            st = shim_cc(&s, d, src, "2.o", &err);
            if (st)
                problem = text_format("%s", err);
        }
        int wait_status = 0;
        if (!problem && waitpid(a->pid, &wait_status, WNOHANG) == a->pid)
            problem = text_dup("the long job ended before the second build: "
                               "the test did not test the case");
        if (!problem)
            problem = objects_differ(d, "the build started while another ran "
                                        "used the header from before the edit");
        if (!problem) {
            size_t bn = 0, fn = 0;
            char *b = object_bytes(d, "2.o", &bn);
            char *f = nullptr;
            if (!fresh_object(c, d, src, "3.o", &f, &fn) ||
                !same_bytes(b, bn, f, fn))
                problem = text_dup("second build differs from a fresh server");
        }
        long_job_end(a);
    }
    server_stop(&s, 120);
    return problem;
}

/* the other half: a file that did not change is not read again by a build that starts while another
   runs.  The check is a stat (size, mtime, identity), so a rewrite of the same size with the same mtime
   goes unseen: that is how this shows that the cached copy was used */
char *case_unedited_files_hit_the_cache_for_a_new_build(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "h.h", "#define N 1111\n");
    char *src = tu(d, "a.c", "#include \"h.h\"\nint v = N;\n");
    char *problem = nullptr;
    Run *a = long_job(c, &s, d, &problem);
    if (a) {
        char *err = nullptr;
        int st = shim_cc(&s, d, src, "1.o", &err);
        if (st)
            problem = text_format("%s", err);
        if (!problem) {
            char *header = text_format("%s/h.h", d);
            struct stat before = {};
            stat(header, &before);
            FILE *f = fopen(header, "r+");
            fputs("#define N 2222\n", f); /* same size, same inode */
            fclose(f);
            std::array<timespec, 2> times = {before.st_atim, before.st_mtim};
            utimensat(AT_FDCWD, header, times.data(), 0);
            st = shim_cc(&s, d, src, "2.o", &err);
            if (st)
                problem = text_format("%s", err);
        }
        if (!problem) {
            size_t an = 0, bn = 0;
            char *x = object_bytes(d, "1.o", &an);
            char *y = object_bytes(d, "2.o", &bn);
            if (!same_bytes(x, an, y, bn))
                problem = text_dup("an unchanged file (size, mtime) was read "
                                   "again");
        }
        long_job_end(a);
    }
    server_stop(&s, 120);
    return problem;
}

/* two builds at once through one server (Q-SCHED-01): they do not flush each other's caches (at most the
   first switch, when nothing is running), every object is right, and a build after an edit still sees it */
char *case_two_groups_share_caches(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.env_name = "VCC_LOG";
    o.env_value = "1";
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "h.h", "#define N 1\n");
    Array<Run *> leaders;
    for (int i = 0; i < 2; i++) {
        auto *r = static_cast<Run *>(calloc(1, sizeof(Run)));
        r->umask_value = -1;
        r->group = true;
        r->timeout = 120;
        run_arg(r, "/usr/bin/sleep");
        run_arg(r, "60");
        run_start(r, s.dir);
        leaders.add() = r;
    }
    char *problem = nullptr;
    constexpr int jobs = 48, width = 6;
    for (int first = 0; first < jobs && !problem; first += width) {
        Array<Run *> runs;
        for (int i = first; i < first + width; i++) {
            char *name = text_format("a%d.c", i);
            tu(d, name,
               text_format("#include \"h.h\"\nint v%d = N + %d;\nint f%d(void) "
                           "{ return v%d * 3; }\n",
                           i, i, i, i));
            runs.add() = shim_start_cc(&s, d, name, text_format("a%d.o", i),
                                       leaders[i % 2]->pid);
        }
        for (int i = 0; i < runs.n; i++) {
            run_finish(runs[i]);
            int job = first + i;
            if (!problem && runs[i]->status)
                problem = text_format("job %d: %d %s", job, runs[i]->status,
                                      runs[i]->err);
            if (!problem) {
                size_t length = 0;
                char *bytes =
                    object_bytes(d, text_format("a%d.o", job), &length);
                char *want = text_format("v%d", job);
                if (!bytes || !memmem(bytes, length, want, strlen(want)))
                    problem = text_format("job %d: object does not define v%d",
                                          job, job);
            }
        }
    }
    for (int i = 0; i < leaders.n; i++) {
        kill(leaders[i]->pid, SIGKILL);
        run_finish(leaders[i]);
    }
    if (!problem) {
        size_t before_length = 0;
        char *before = object_bytes(d, "a0.o", &before_length);
        sleep_seconds(0.01);
        file_set(d, "h.h", "#define N 22222\n");
        char *err = nullptr;
        int st = shim_cc(&s, d, "a0.c", "b0.o", &err);
        if (st) {
            problem = text_format("%s", err);
        } else {
            size_t after_length = 0;
            char *after = object_bytes(d, "b0.o", &after_length);
            if (same_bytes(before, before_length, after, after_length))
                problem = text_dup("a build after the header edit used the "
                                   "stale header");
        }
    }
    server_stop(&s);
    if (!problem) {
        size_t length = 0;
        char *log = file_text(s.log, &length);
        const char *at = strstr(log, " builds (cache flushes)");
        if (!at) {
            problem = text_dup("no flush count in the vccd log");
        } else {
            const char *start = at;
            while (start > log && start[-1] >= '0' && start[-1] <= '9')
                start--;
            int flushes = atoi(start);
            if (flushes > 2)
                problem = text_format("%d cache flushes: at most one for the "
                                      "first switch and one for the build "
                                      "after the edit",
                                      flushes);
        }
    }
    return problem;
}

/* ---- diagnostics across the build (PLAN-diag.md D7) ---- */

/* the shim's commands run as one build (one process group): the status; err gets the diagnostics */
int shim_build(Server *s, const char *d,
               std::initializer_list<const char *> commands, char **err,
               const char *env_name = nullptr, const char *env_value = nullptr)
{
    char *script = text_dup("");
    const char *separator = "";
    for (const char *command : commands) {
        script = text_format(
            "%s%s%s/vcc --target=aarch64-linux-gnu -nostdinc -ffreestanding "
            "-fno-color-diagnostics -fdiagnostics-style=clang %s",
            script, separator, s->build, command);
        separator = "; ";
    }
    Run r;
    run_arg(&r, "/bin/sh");
    run_arg(&r, "-c");
    run_arg(&r, script);
    r.environment.add() = text_format("VCC_SOCK=%s", s->sock);
    if (env_name)
        r.environment.add() = text_format("%s=%s", env_name, env_value);
    r.cwd = d;
    r.timeout = 60;
    run_wait_dir(&r, s->dir);
    *err = r.err;
    return r.status;
}

/* `vcc --vccd-diagnostics[=WHAT]`: its standard output, null with *why when it fails */
char *diagnostics_query(Server *s, const char *what, char **why)
{
    Run r;
    run_arg(&r, text_format("%s/vcc", s->build));
    if (what)
        run_arg(&r, text_format("--vccd-diagnostics=%s", what));
    else
        run_arg(&r, "--vccd-diagnostics");
    r.environment.add() = text_format("VCC_SOCK=%s", s->sock);
    r.group = false;
    r.timeout = 10;
    run_wait_dir(&r, s->dir);
    if (r.status) {
        *why = text_format("query %s: %d %s", text_or_empty(what), r.status,
                           r.err);
        return nullptr;
    }
    return r.out;
}

char *case_own_warnings_reach_client(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "a.c", "int f(void) { int u; return 0; }\n");
    char *err = nullptr;
    int st = shim_build(&s, d, {"-Wall -c a.c"}, &err);
    char *problem = nullptr;
    if (st)
        problem = text_format("rc %d %s", st, err);
    else if (!strstr(err, "a.c:1:19: warning: unused variable 'u' "
                          "[-Wunused-variable]"))
        problem = text_format("no warning: %s", err);
    server_stop(&s);
    return problem;
}

char *case_header_warning_dedup(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "h.h", "#warning from h\n");
    tu(d, "a.c", "#include \"h.h\"\nint a;\n");
    tu(d, "b.c", "#include \"h.h\"\nint b;\n");
    char *err = nullptr;
    char *problem = nullptr;
    int st = shim_build(&s, d, {"-c a.c", "-c b.c"}, &err);
    if (st || occurrences(err, "warning: from h") != 2)
        problem = text_format("without dedup: %d %s", st, err);
    for (int build = 1; build <= 2 && !problem;
         build++) { /* the second build starts with an empty set */
        st = shim_build(&s, d, {"-c a.c", "-c b.c"}, &err, "VCC_DIAG_DEDUP",
                        "1");
        if (st || occurrences(err, "warning: from h") != 1)
            problem = text_format("dedup build %d: %d %s", build, st, err);
        else if (!strstr(err, "1 header warning left out: printed by another "
                              "TU of this build."))
            problem = text_format("no count: %s", err);
    }
    if (!problem) {
        char *summary = diagnostics_query(&s, nullptr, &problem);
        if (summary &&
            !strstr(summary, "1 header warning left out in this build"))
            problem = text_dup("summary without the count");
    }
    server_stop(&s);
    return problem;
}

/* the value of "KEY":"TEXT" in a JSON line, the basename of a path when BASENAME */
char *json_text(const char *line, const char *key, bool basename)
{
    char *needle = text_format(R"("%s":")", key);
    const char *at = strstr(line, needle);
    if (!at)
        return nullptr;
    at += strlen(needle);
    const char *end = strchr(at, '"');
    if (!end)
        return nullptr;
    if (basename) {
        for (const char *p = at; p < end; p++) {
            if (*p == '/')
                at = p + 1;
        }
    }
    return text_format("%.*s", static_cast<int>(end - at), at);
}

/* the lines of TEXT, each as its own string */
void lines_of(const char *text, Array<char *> *out)
{
    for (const char *at = text; at && *at;) {
        const char *nl = strchr(at, '\n');
        size_t n = strlen(at);
        if (nl)
            n = static_cast<size_t>(nl - at);
        out->add() = text_format("%.*s", static_cast<int>(n), at);
        if (!nl)
            break;
        at = nl + 1;
    }
}

/* the store holds each TU's records; compiling it again replaces exactly them */
char *case_records_replaced_per_tu(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "a.c", "int f(void) { int u; return 0; }\n");
    tu(d, "b.c", "int g(void) { int w; return 0; }\n");
    char *err = nullptr;
    char *problem = nullptr;
    int st = shim_build(&s, d, {"-Wall -c a.c", "-Wall -c b.c"}, &err);
    if (st)
        problem = text_format("%s", err);
    Array<char *> records;
    if (!problem) {
        char *json = diagnostics_query(&s, "json", &problem);
        lines_of(json, &records);
    }
    if (!problem) {
        char *list = text_dup("");
        for (int i = 0; i < records.n; i++)
            list =
                text_format("%s%s ", list,
                            text_or_empty(json_text(records[i], "tu", true)));
        bool both = !strcmp(list, "a.c b.c ") || !strcmp(list, "b.c a.c ");
        if (records.n != 2 || !both)
            problem = text_format("records %s", list);
        for (int i = 0; i < records.n && !problem; i++) {
            const char *location = strstr(records[i], R"("location":)");
            if (!strstr(records[i], R"("flag":"unused-variable")") ||
                !location || !strstr(location, R"("line":1,)"))
                problem = text_format("record %s", records[i]);
        }
    }
    if (!problem) {
        char *summary = diagnostics_query(&s, nullptr, &problem);
        if (summary && (!strstr(summary, "2 warnings and 0 errors in 2 TUs") ||
                        !strstr(summary, "-Wunused-variable")))
            problem = text_format("summary: %s", summary);
    }
    if (!problem) {
        tu(d, "a.c", "int f(void) { return 0; }\n");
        st = shim_build(&s, d, {"-Wall -c a.c"}, &err);
        if (st)
            problem = text_format("%s", err);
    }
    if (!problem) {
        Array<char *> after;
        lines_of(diagnostics_query(&s, "json", &problem), &after);
        if (!problem &&
            (after.n != 1 ||
             strcmp(text_or_empty(json_text(after[0], "tu", true)), "b.c")))
            problem = text_format("after fixing a.c: %d records", after.n);
    }
    if (!problem) { /* past 500 records a TU keeps counts and one "omitted" line */
        char *text = text_dup("void h(void) {\n");
        for (int i = 0; i < 600; i++)
            text = text_format("%sint u%d;\n", text, i);
        text = text_format("%s}\n", text);
        tu(d, "c.c", text);
        st = shim_build(&s, d, {"-Wall -c c.c"}, &err);
        if (st)
            problem = text_format("%s", err);
    }
    if (!problem) {
        Array<char *> all;
        lines_of(diagnostics_query(&s, "json", &problem), &all);
        int in_c = 0;
        char *last = nullptr;
        for (int i = 0; i < all.n; i++) {
            if (strstr(all[i], "/c.c\"")) {
                in_c++;
                last = all[i];
            }
        }
        if (!problem &&
            (in_c != 501 || !last || !strstr(last, R"("omitted":100)")))
            problem = text_format("c.c: %d lines, last %s", in_c,
                                  text_or_empty(last));
    }
    if (!problem) {
        char *summary = diagnostics_query(&s, nullptr, &problem);
        if (summary && !strstr(summary, "601 warnings and 0 errors in 2 TUs"))
            problem = text_format("summary: %s", summary);
    }
    if (!problem) {
        Run p;
        run_arg(&p, text_format("%s/vcc", s.build));
        run_arg(&p, "--vccd-diagnostics=xml");
        p.environment.add() = text_format("VCC_SOCK=%s", s.sock);
        p.group = false;
        p.timeout = 10;
        run_wait_dir(&p, s.dir);
        if (p.status != 1 || !strstr(p.err, "summary or json"))
            problem = text_format("bad query: %d %s", p.status, p.err);
    }
    server_stop(&s);
    return problem;
}

/* ---- links in process ---- */

/* a program of the build directory run to its end in dir: the status, stderr in *err */
int tool_run(Server *s, const char *tool,
             std::initializer_list<const char *> arguments, const char *cwd,
             bool through_vccd, char **err)
{
    Run r;
    run_arg(&r, text_format("%s/%s", s->build, tool));
    for (const char *a : arguments)
        run_arg(&r, a);
    if (through_vccd)
        r.environment.add() = text_format("VCC_SOCK=%s", s->sock);
    r.cwd = cwd;
    r.group = false;
    r.timeout = 30;
    run_wait_dir(&r, s->dir);
    *err = r.err;
    return r.status;
}

bool file_equals(const char *dir, const char *a, const char *b)
{
    size_t an = 0, bn = 0;
    char *x = object_bytes(dir, a, &an);
    char *y = object_bytes(dir, b, &bn);
    return x && y && same_bytes(x, an, y, bn);
}

/* links one after another in one vccd (vld in process, state reset per link) give vlink's output */
char *case_links_in_process_independent(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.workers = 1;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    /* many named sections, so the script's section-name cache grows past its first size */
    constexpr int sections = 1500;
    directory_make(d);
    FILE *f = fopen(text_format("%s/m.c", d), "wb");
    for (int i = 0; i < sections; i++)
        fprintf(f,
                "__attribute__((section(\".t.f%d\"))) int f%d(void) { return "
                "%d; }\n",
                i, i, i);
    for (int k = 0; k < 4; k++)
        fprintf(f,
                "__attribute__((section(\"set_%d\"), used)) static const int "
                "s%d[2] = { %d, %d };\n",
                k, k, k, k);
    fputs("extern const int __start_set_1[], __stop_set_1[];\n"
          "long span(void) { return __stop_set_1 - __start_set_1; }\n",
          f);
    fclose(f);
    char *err = nullptr;
    char *problem = nullptr;
    int st = shim_cc(&s, d, "m.c", "m.o", &err);
    if (st)
        problem = text_format("compile: %s", err);
    file_set(d, "a.lds",
             "SECTIONS { . = 0x10000; .text : { *(.t.*) *(.text*) } .data : { "
             "*(.data*) } }\n");
    file_set(d, "b.lds",
             "SECTIONS { . = 0x40000; .tx : { *(.text*) } .t : { *(.t.f1*) } "
             ".rest : { *(.t.*) } }\n");
    struct Link {
        const char *first, *second, *third, *fourth;
    };
    static constexpr std::array<Link, 4> links = {
        {{.first = "--eh-frame-hdr",
          .second = "-T",
          .third = "a.lds",
          .fourth = nullptr},
         {.first = "-T",
          .second = "b.lds",
          .third = nullptr,
          .fourth = nullptr},
         {.first = "-T", .second = "a.lds", .third = "-e", .fourth = "f7"},
         {.first = "-T", .second = "b.lds", .third = "-e", .fourth = "f3"}}};
    std::array<const char *, 4> out_names = {"out0", "out1", "out2", "out3"};
    std::array<const char *, 4> ref_names = {"ref0", "ref1", "ref2", "ref3"};
    for (size_t i = 0; i < links.size() && !problem; i++) {
        /* (vccd's vld adds --vroom-stubs) */
        Run r;
        run_arg(&r, text_format("%s/vlink", s.build));
        for (const char *a : {"--vroom-stubs", "-o", ref_names[i], "m.o"})
            run_arg(&r, a);
        for (const char *a : {links[i].first, links[i].second, links[i].third,
                              links[i].fourth}) {
            if (a)
                run_arg(&r, a);
        }
        r.cwd = d;
        r.group = false;
        run_wait_dir(&r, s.dir);
        if (r.status)
            problem = text_format("vlink %s: %s", links[i].second, r.err);
    }
    for (int round = 0; round < 3 && !problem; round++) {
        for (size_t i = 0; i < links.size() && !problem; i++) {
            Run r;
            run_arg(&r, text_format("%s/vld", s.build));
            for (const char *a : {"-o", out_names[i], "m.o"})
                run_arg(&r, a);
            for (const char *a : {links[i].first, links[i].second,
                                  links[i].third, links[i].fourth}) {
                if (a)
                    run_arg(&r, a);
            }
            r.environment.add() = text_format("VCC_SOCK=%s", s.sock);
            r.cwd = d;
            r.group = false;
            run_wait_dir(&r, s.dir);
            if (!server_alive(&s))
                problem =
                    text_format("vccd died in link %zu (round %d)", i, round);
            else if (r.status)
                problem =
                    text_format("link %zu (round %d): %s", i, round, r.err);
            else if (!file_equals(d, out_names[i], ref_names[i]))
                problem = text_format(
                    "link %zu (round %d) differs from vlink's", i, round);
        }
    }
    server_stop(&s);
    return problem;
}

/* compile or assemble NAME for a target with the build's vpp: null, or why not */
char *vpp_run(Server *s, const char *d, const char *target_flag,
              const char *input, const char *output, const char *extra)
{
    char *err = nullptr;
    Run r;
    run_arg(&r, text_format("%s/vpp", s->build));
    run_arg(&r, target_flag);
    if (extra) {
        run_arg(&r, extra);
        run_arg(&r, "-ffreestanding");
    }
    for (const char *a : {"-c", "-o", output, input})
        run_arg(&r, a);
    r.cwd = d;
    r.group = false;
    r.timeout = 30;
    run_wait_dir(&r, s->dir);
    err = r.err;
    if (r.status)
        return text_format("%s: %s", input, err);
    return nullptr;
}

/* an x86-64 link leaves nothing behind: the next arm64 link in the same vccd is vlink's */
char *case_link_machine_reset(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.workers = 1;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "m.c",
       "int f(void) { return 1; }\nint _start(void) { return f(); }\n");
    char *problem =
        vpp_run(&s, d, "--target=aarch64-linux-gnu", "m.c", "a.o", "-nostdinc");
    if (!problem)
        problem = vpp_run(&s, d, "--target=x86_64-linux-gnu", "m.c", "x.o",
                          "-nostdinc");
    char *err = nullptr;
    for (const char *name : {"a.o", "x.o"}) {
        if (problem)
            break;
        char *ref = text_format("ref-%s", name);
        if (tool_run(&s, "vlink", {"--vroom-stubs", "-o", ref, name}, d, false,
                     &err))
            problem = text_format("vlink %s: %s", name, err);
    }
    for (const char *name : {"a.o", "x.o", "a.o"}) {
        if (problem)
            break;
        char *out = text_format("out-%s", name);
        if (tool_run(&s, "vld", {"-o", out, name}, d, true, &err))
            problem = text_format("link %s: %s", name, err);
        else if (!file_equals(d, out, text_format("ref-%s", name)))
            problem = text_format("link %s differs from vlink's", name);
    }
    if (!problem) {
        int st =
            tool_run(&s, "vld", {"-o", "mix", "a.o", "x.o"}, d, true, &err);
        if (!st || !strstr(err, "incompatible"))
            problem = text_format("mixed machines: rc %d %s", st, err);
    }
    server_stop(&s);
    return problem;
}

/* a link with a PT_TLS leaves no thread-local base behind: the next link, which has none but a DTPOFF
   relocation, is what a fresh vlink makes */
char *case_link_tls_reset(VccdContext *c)
{
    Server s;
    ServerOptions o;
    o.workers = 1;
    if (!server_start(&s, c, o))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    directory_make(d);
    file_set(d, "tls.s",
             "\t.globl _start\n_start:\tret\n\t.section "
             ".tdata,\"awT\",@progbits\n\t.long 5\n"
             "\t.section .tbss,\"awT\",@nobits\n\t.zero 8\n");
    file_set(d, "dtp.s",
             "\t.globl _start\n_start:\tleaq dv@DTPOFF(%rax), "
             "%rcx\n\tret\n\t.data\n\t.globl dv\ndv:\t.long 1\n");
    char *problem =
        vpp_run(&s, d, "--target=x86_64-linux-gnu", "tls.s", "tls.o", nullptr);
    if (!problem)
        problem = vpp_run(&s, d, "--target=x86_64-linux-gnu", "dtp.s", "dtp.o",
                          nullptr);
    char *err = nullptr;
    if (!problem &&
        tool_run(&s, "vlink", {"--vroom-stubs", "-o", "ref", "dtp.o"}, d, false,
                 &err))
        problem = text_format("vlink: %s", err);
    for (const char *name : {"tls.o", "dtp.o"}) {
        if (problem)
            break;
        if (tool_run(&s, "vld", {"-o", text_format("out-%s", name), name}, d,
                     true, &err))
            problem = text_format("link %s: %s", name, err);
    }
    if (!problem && !file_equals(d, "out-dtp.o", "ref"))
        problem =
            text_dup("the link after a TLS link differs from a fresh vlink's");
    server_stop(&s);
    return problem;
}

/* ---- Windows: the shim for x86_64-w64-mingw32 (PLAN-win64.md WIN8) ---- */

/* the llvm-mingw tree: $VCC_MINGW_SYSROOT, else the newest work/llvm-mingw/llvm-mingw-*-ucrt-*-x86_64 */
char *mingw_sysroot(const char *root)
{
    const char *given = getenv("VCC_MINGW_SYSROOT");
    if (given)
        return text_dup(given);
    const char *work = getenv("VROOM_WORK");
    char *base = text_format("%s/work", root);
    if (work)
        base = text_dup(work);
    char *listing = command_output(
        text_format("ls -d '%s'/llvm-mingw/llvm-mingw-*-ucrt-*-x86_64 "
                    "2>/dev/null | tail -1",
                    base));
    if (!listing || !*listing)
        return nullptr;
    listing[strcspn(listing, "\n")] = 0;
    return listing;
}

char *vccrt_path(VccdContext *c)
{
    const char *given = getenv("VCC_VCCRT");
    if (given)
        return text_dup(given);
    return text_format("%s/vccrt/libvccrt.a", c->build);
}

/* why this host cannot run the Windows case, or null */
const char *win64_missing(VccdContext *c)
{
    char *sysroot = mingw_sysroot(c->root);
    if (!sysroot ||
        access(text_format("%s/x86_64-w64-mingw32/lib", sysroot), F_OK))
        return "no MinGW sysroot (bench/fetch-testsuites.sh llvm-mingw, or "
               "VCC_MINGW_SYSROOT)";
    if (access(vccrt_path(c), F_OK))
        return "no libvccrt.a (cmake -DVCC_WIN64=ON, target vccrt)";
    return nullptr;
}

/* the vcc shim for x86_64-w64-mingw32: vccd compiles (COFF) and links in process (vlink-PE, libvccrt.a, the
   sysroot's CRT); the program runs under Wine when there is one */
char *case_win64_cross_build_through_the_shim(VccdContext *c)
{
    Server s;
    if (!server_start(&s, c, {}))
        return text_dup("vccd did not start");
    char *d = text_format("%s/w", s.dir);
    tu(d, "a.c",
       "#include <stdio.h>\n#include <windows.h>\nint twice(int);\n"
       "int main(void) { printf(\"%d %d\\n\", twice(21), (int)sizeof(long)); "
       "return GetCurrentProcessId() ? 7 : 1; }\n");
    tu(d, "b.c", "int twice(int x) { return 2 * x; }\n");
    char *sysroot = mingw_sysroot(c->root);
    char *vccrt = vccrt_path(c);
    char *win = text_format("%s/vcc --target=x86_64-w64-mingw32 --sysroot=%s",
                            s.build, sysroot);
    Run r;
    run_arg(&r, "/bin/sh");
    run_arg(&r, "-c");
    run_arg(
        &r,
        text_format(
            "%s -O2 -c b.c -o b.o && %s -O2 -v a.c b.o -o a.exe -Wl,-Map=a.map",
            win, win));
    r.environment.add() = text_format("VCC_SOCK=%s", s.sock);
    r.environment.add() = text_format("VCC_VCCRT=%s", vccrt);
    r.environment.add() = text_dup("PATH=/usr/bin:/bin");
    r.cwd = d;
    r.timeout = 120;
    run_wait_dir(&r, s.dir);
    char *problem = nullptr;
    if (r.status)
        problem = text_format("rc %d: %s", r.status, r.err);
    if (!problem) {
        /* `vcc -v` without input: configure scripts read it */
        Run v;
        run_arg(&v, text_format("%s/vcc", s.build));
        run_arg(&v, "--target=x86_64-w64-mingw32");
        run_arg(&v, text_format("--sysroot=%s", sysroot));
        run_arg(&v, "-v");
        v.environment.add() = text_format("VCC_SOCK=%s", s.sock);
        v.group = false;
        v.timeout = 30;
        run_wait_dir(&v, s.dir);
        if (v.status || !strstr(v.err, "clang") ||
            !strstr(v.err, "x86_64-w64-mingw32"))
            problem =
                text_format("`vcc -v` without input: %d %s", v.status, v.err);
    }
    if (!problem) {
        size_t n = 0;
        char *b = object_bytes(d, "b.o", &n);
        char *exe = object_bytes(d, "a.exe", &n);
        if (!b || static_cast<unsigned char>(b[0]) != 0x64 ||
            static_cast<unsigned char>(b[1]) != 0x86)
            problem = text_dup("b.o is not a COFF x86-64 object");
        else if (!exe || exe[0] != 'M' || exe[1] != 'Z')
            problem = text_dup("a.exe is not a PE image");
    }
    if (!problem) {
        bool vlink_line = false;
        Array<char *> lines;
        lines_of(r.err, &lines);
        for (int i = 0; i < lines.n; i++) {
            if (!strncmp(lines[i], "vlink ", 6) &&
                strstr(lines[i], "libvccrt.a"))
                vlink_line = true;
        }
        if (!vlink_line)
            problem = text_format("no vlink line: %s", r.err);
    }
    if (!problem) {
        size_t n = 0;
        char *map = object_bytes(d, "a.map", &n);
        if (!map || strstr(map, "clang_rt") || strstr(map, "libgcc") ||
            strstr(map, "compiler-rt"))
            problem = text_dup("foreign input in the map");
    }
    const char *wine = getenv("WINE");
    if (!wine)
        wine = "/usr/bin/wine";
    if (!problem && !access(wine, X_OK)) {
        /* a prefix of its own, no debug channels, no display; the first program starts Wine's services */
        char *prefix = text_format("%s/wine", s.build);
        for (const char *program : {"cmd", "a.exe"}) {
            Run w;
            run_arg(&w, wine);
            if (!strcmp(program, "cmd")) {
                run_arg(&w, "cmd");
                run_arg(&w, "/c");
                run_arg(&w, "exit");
            } else {
                run_arg(&w, text_format("%s/a.exe", d));
            }
            w.environment.add() = text_format("WINEPREFIX=%s", prefix);
            w.environment.add() = text_dup("WINEDEBUG=-all");
            w.environment.add() = text_dup("WINEDLLOVERRIDES=mscoree,mshtml=");
            w.environment.add() = text_dup("DISPLAY=");
            w.cwd = d;
            w.group = false;
            w.timeout = 300;
            run_wait_dir(&w, s.dir);
            if (strcmp(program, "a.exe"))
                continue;
            char *clean = text_dup(w.out);
            char *to = clean;
            for (const char *from = w.out; *from; from++) {
                if (!(from[0] == '\r' && from[1] == '\n'))
                    *to++ = *from;
            }
            *to = 0;
            if (w.status != 7 || strcmp(clean, "42 4\n"))
                problem = text_format("under Wine: %d %s", w.status, w.out);
        }
    }
    server_stop(&s);
    return problem;
}

struct CaseEntry {
    const char *name;
    char *(*run)(VccdContext *);
};

const std::array<CaseEntry, 37> entries = {{
    {.name = "native-compile-and-link", .run = case_native_compile_and_link},
    {.name = "command-help", .run = case_command_help},
    {.name = "socket-mode-ignores-umask",
     .run = case_socket_mode_ignores_umask},
    {.name = "default-socket-not-in-tmp",
     .run = case_default_socket_not_in_tmp},
    {.name = "wrong-fd-count", .run = case_wrong_fd_count},
    {.name = "ar-response-file", .run = case_ar_response_file},
    {.name = "spawned-tool-env-clean", .run = case_spawned_tool_env_clean},
    {.name = "request-2mb", .run = case_request_2mb},
    {.name = "sigterm-drains", .run = case_sigterm_drains},
    {.name = "request-env-reaches-job", .run = case_request_env_reaches_job},
    {.name = "compile-shapes-not-forwarded",
     .run = case_compile_shapes_not_forwarded},
    {.name = "dumpmachine-as-clang", .run = case_dumpmachine_as_clang},
    {.name = "stdin-not-forwarded", .run = case_stdin_not_forwarded},
    {.name = "other-build-refused", .run = case_other_build_refused},
    {.name = "garbage-requests", .run = case_garbage_requests},
    {.name = "idle-connections-do-not-stall",
     .run = case_idle_connections_do_not_stall},
    {.name = "edited-header-rebuilds", .run = case_edited_header_rebuilds},
    {.name = "edited-main-file-rebuilds",
     .run = case_edited_main_file_rebuilds},
    {.name = "file-rewritten-within-one-build",
     .run = case_file_rewritten_within_one_build},
    {.name = "header-created-after-miss",
     .run = case_header_created_after_miss},
    {.name = "header-shadowed-by-new-file",
     .run = case_header_shadowed_by_new_file},
    {.name = "output-mode-follows-client-umask",
     .run = case_output_mode_follows_client_umask},
    {.name = "concurrent-jobs-isolated", .run = case_concurrent_jobs_isolated},
    {.name = "memory-restart-between-builds",
     .run = case_memory_restart_between_builds},
    {.name = "peer-other-user", .run = case_peer_other_user},
    {.name = "autostart-default-socket", .run = case_autostart_default_socket},
    {.name = "killed-client-no-output", .run = case_killed_client_no_output},
    {.name = "win64-cross-build-through-the-shim",
     .run = case_win64_cross_build_through_the_shim},
    {.name = "two-groups-share-caches", .run = case_two_groups_share_caches},
    {.name = "edit-seen-by-build-started-while-another-runs",
     .run = case_edit_seen_by_build_started_while_another_runs},
    {.name = "unedited-files-hit-the-cache-for-a-new-build",
     .run = case_unedited_files_hit_the_cache_for_a_new_build},
    {.name = "own-warnings-reach-client",
     .run = case_own_warnings_reach_client},
    {.name = "header-warning-dedup", .run = case_header_warning_dedup},
    {.name = "records-replaced-per-tu", .run = case_records_replaced_per_tu},
    {.name = "links-in-process-independent",
     .run = case_links_in_process_independent},
    {.name = "link-machine-reset", .run = case_link_machine_reset},
    {.name = "link-tls-reset", .run = case_link_tls_reset},
}};

char *judge_vccd(void *context, int index)
{
    auto *c = static_cast<VccdContext *>(context);
    for (const CaseEntry &e : entries)
        if (!strcmp(e.name, c->cases.names[index]))
            return e.run(c);
    return text_dup("unknown case");
}

int run_vccd(const Host &h, const Options &o)
{
    vccd_context.cases.suite = "vccd";
    vccd_context.root = text_dup(h.source_root);
    std::array<char, PATH_MAX> self = {};
    ssize_t length = readlink("/proc/self/exe", self.data(), self.size() - 1);
    if (length > 0) {
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
    }
    vccd_context.build = text_dup(self.data());
    bool second_user = false;
    if (!system("sudo -n -u nobody true >/dev/null 2>&1"))
        second_user = true;
    const char *win64 = win64_missing(&vccd_context);
    for (auto entrie : entries) {
        if (!strcmp(entrie.name, "peer-other-user") && !second_user) {
            vccd_context.cases.skipped.add() =
                text_dup("peer-other-user: no passwordless sudo -u nobody (a "
                         "second user)");
            continue;
        }
        if (!strcmp(entrie.name, "win64-cross-build-through-the-shim") &&
            win64) {
            vccd_context.cases.skipped.add() =
                text_format("win64-cross-build-through-the-shim: %s", win64);
            continue;
        }
        vccd_context.cases.names.add() = text_dup(entrie.name);
    }
    vccd_context.cases.judge = judge_vccd;
    vccd_context.cases.context = &vccd_context;
    vccd_context.cases.forked = true;
    return check_run(&vccd_context.cases, o);
}

Suite vccd_suite = {.name = "vccd",
                    .about = "vccd as a service: socket access, malformed "
                             "requests, caches across builds",
                    .run = run_vccd};
SuiteRegistration vccd_registration(&vccd_suite);

} // namespace

} // namespace vtest_suite
