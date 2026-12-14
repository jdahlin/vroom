/*
 * The vccd suite: vccd as a long-lived service (TODO.md T12).  Each case starts a private vccd (a socket in a
 * fresh directory under build/, no backend) and checks one property: access to the socket, malformed requests,
 * idle connections, cache invalidation between builds, the client's umask.  Requests go through the real shim
 * (vcc, next to vccd: the build ids match) or by a raw client here that speaks protocol.h, to send what the shim
 * never would.  The cases of the old bench/vccd-test.py that remain Python are listed in doc/PLAN-tests.md.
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
            setpgid(0, 0);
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
    r.timeout = 120;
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

struct CaseEntry {
    const char *name;
    char *(*run)(VccdContext *);
};

const std::array<CaseEntry, 24> entries = {{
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
    for (auto entrie : entries)
        vccd_context.cases.names.add() = text_dup(entrie.name);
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
