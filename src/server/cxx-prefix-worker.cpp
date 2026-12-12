/*
 * cxx-prefix-worker.cpp: C++ compiles with -fcxx-prefix=FILE share the
 * analysed prefix (doc/PLAN-cxx-snapshot.md CS5, CS6).  Linux.
 *
 * vccd's side (vccd_cxx_prefix_compile): per key (the arguments but for the
 * job's files, the directory, the environment variables the driver reads) a
 * worker, `vccd --cxx-prefix-worker` on one end of a SOCK_SEQPACKET pair.
 * vccd is threaded and never forks itself.  A job is one message: its files,
 * and the descriptors for stdout, the diagnostics and the answer.
 *
 * The worker (vccd_cxx_prefix_worker_main) runs the driver on the first job's
 * command line up to the stop after the prefix, then forks a child per
 * message; the child takes the job's files and finishes as any compile.  The
 * parent stays single-threaded and never compiles past the stop.
 *
 * Validation: every path the prefix asked the filesystem about, found or not,
 * is compared before each fork (a header edited, replaced, or one that now
 * shadows another); a difference answers `stale` and ends the worker, and
 * vccd starts a new one.
 *
 * A worker writes one byte on the control socket when it reaches the stop
 * (never read, only looked at), so vccd tells a prefix that does not work
 * from a worker that was killed.  A stale one stops reading, answers what is
 * queued and exits.
 *
 * Anything that goes wrong (the prefix has errors, the child fails or dies,
 * the job is not eligible) leaves the job to the caller, which compiles it
 * without the worker: every error a user sees is that path's.
 */
#include "port/fd.h"
#include "port/sync.h"
#include <array>
#include <sys/syscall.h>
#include <unistd.h>
#include "vccd-internal.h"
#include "common/digest.h"
#include "common/span.h"

namespace vccd
{
#ifdef __linux__
} // namespace vccd
#include "common/attributes.h"
namespace vccd
{

} // namespace vccd
extern char **environ;
namespace vccd
{

enum { CxxPrefixOk = 'o', CxxPrefixFailed = 'f', CxxPrefixStale = 's' };
enum {
    CxxPrefixRetrySeconds = 2, /* a prefix that did not work */
    CxxPrefixWorkers = 8,      /* LLVM: 15 keys over 5 PCHs, ~150 MB each */
    CxxPrefixMessageBytes = 1 << 17,
};

/* strings, NUL after each */
struct CxxPrefixMessage {
    char data[vccd::CxxPrefixMessageBytes];
    size_t length;
    bool full;
};

static void cxx_prefix_put(CxxPrefixMessage *m, const char *s)
{
    size_t n = strlen(s) + 1;

    if (m->length + n > sizeof m->data) {
        m->full = true;
        return;
    }
    memcpy(m->data + m->length, s, n);
    m->length += n;
}

static const char *cxx_prefix_get(const struct CxxPrefixMessage *m, size_t *at)
{
    const char *s = m->data + *at;

    if (*at >= m->length)
        return "";
    *at += strlen(s) + 1;
    return s;
}

/* ---- the worker process ------------------------------------------------ */

struct CxxPrefixFile {
    char *path;
    bool found;
    dev_t device;
    ino_t inode;
    off_t size;
    timespec modified;
};

struct CxxPrefixServer {
    int control;
    CxxPrefixFile *files;
    size_t count, capacity;
    int reply; /* the child's */
    CxxPrefixMessage message;
};

static void cxx_prefix_stat(CxxPrefixFile *f)
{
    port::FileStat st;

    f->found = port::path_stat(f->path, &st) == 0;
    if (!f->found)
        return;
    f->device = st.st_dev;
    f->inode = st.st_ino;
    f->size = st.st_size;
    f->modified = st.st_mtim;
}

static void cxx_prefix_probe(void *context, const char *path)
{
    auto *s = static_cast<CxxPrefixServer *>(context);

    if (s->count == s->capacity) {
        if (s->capacity) {
            s->capacity = 2 * s->capacity;
        } else {
            s->capacity = 1024;
        }
        s->files = static_cast<CxxPrefixFile *>(
            realloc(s->files, s->capacity * sizeof *s->files));
        if (!s->files)
            _exit(2);
    }
    CxxPrefixFile *f = &s->files[s->count++];

    memset(f, 0, sizeof *f);
    f->path = strdup(path);
    cxx_prefix_stat(f);
}

static bool cxx_prefix_unchanged(const struct CxxPrefixServer *s, size_t count)
{
    for (const auto &file : common::vspan(s->files, count)) {
        const struct CxxPrefixFile *was = &file;
        CxxPrefixFile is = *was;

        cxx_prefix_stat(&is);
        if (is.found != was->found)
            return false;
        if (is.found && (is.device != was->device || is.inode != was->inode ||
                         is.size != was->size ||
                         is.modified.tv_sec != was->modified.tv_sec ||
                         is.modified.tv_nsec != was->modified.tv_nsec))
            return false;
    }
    return true;
}

/* one message and its descriptors; false at the socket's end */
static bool cxx_prefix_receive(int fd, CxxPrefixMessage *m, int *descriptors,
                               int want)
{
    char control[CMSG_SPACE(3 * sizeof(int))];
    iovec v = {.iov_base = m->data, .iov_len = sizeof m->data};
    msghdr h = {};
    ptrdiff_t n;

    h.msg_iov = &v;
    h.msg_iovlen = 1;
    h.msg_control = control;
    h.msg_controllen = sizeof control;
    do
        n = recvmsg(fd, &h, MSG_CMSG_CLOEXEC);
    while (n < 0 && errno == EINTR);
    if (n <= 0)
        return false;
    m->length = static_cast<size_t>(n);
    if (!want)
        return true;
    cmsghdr *c = CMSG_FIRSTHDR(&h);

    if (!c || c->cmsg_len != CMSG_LEN((size_t)want * sizeof(int)))
        return false;
    memcpy(descriptors, CMSG_DATA(c), static_cast<size_t>(want) * sizeof(int));
    return true;
}

static void cxx_prefix_answer(int fd, char status)
{
    while (port::file_write_bytes(fd, &status, 1) < 0 && errno == EINTR)
        ;
}

/* at the stop: a child per job; returns in the child only */
static void cxx_prefix_serve(void *context, driver::Files *files)
{
    auto *s = static_cast<CxxPrefixServer *>(context);
    /* (the child's own probes come after these) */
    size_t prefix_files = s->count;
    char ready = 'r';

    while (send(s->control, &ready, 1, MSG_NOSIGNAL) < 0 && errno == EINTR)
        ;
    for (;;) {
        std::array<int, 3> fd;

        if (!cxx_prefix_receive(s->control, &s->message, fd.data(), 3))
            _exit(0);
        if (!cxx_prefix_unchanged(s, prefix_files)) {
            /* no more sends; every job queued hears `stale` */
            shutdown(s->control, SHUT_RD);
            do {
                cxx_prefix_answer(fd[2], vccd::CxxPrefixStale);
                for (int entry : fd)
                    port::file_close(entry);
            } while (cxx_prefix_receive(s->control, &s->message, fd.data(), 3));
            _exit(0);
        }
        pid_t child = fork();

        if (child == 0) {
            size_t at = 0;
            const char *mask;

            port::file_close(s->control);
            port::file_dup_to(fd[0], 1);
            port::file_dup_to(fd[1], 2);
            s->reply = fd[2];
            files->main_file = cxx_prefix_get(&s->message, &at);
            files->output_file = cxx_prefix_get(&s->message, &at);
            files->depfile = cxx_prefix_get(&s->message, &at);
            files->depfile_target = cxx_prefix_get(&s->message, &at);
            mask = cxx_prefix_get(&s->message, &at);
            driver::client_umask = atoi(mask);
            if (!*files->depfile)
                files->depfile = nullptr;
            int delta = atoi(cxx_prefix_get(&s->message, &at));
            static std::array<char *, 4096> delta_argv;

            if (delta >= static_cast<int>(delta_argv.size()) - 1) {
                /* more arguments than the child can take: the job is not
                   run as a delta with some of them dropped */
                cxx_prefix_answer(fd[2], vccd::CxxPrefixFailed);
                _exit(0);
            }
            if (delta > 0) {
                for (int i = 0; i < delta; i++)
                    delta_argv[static_cast<size_t>(i)] =
                        const_cast<char *>(cxx_prefix_get(&s->message, &at));
                files->delta_argc = delta;
                files->delta_argv = delta_argv.data();
            }
            return;
        }
        if (child < 0)
            cxx_prefix_answer(fd[2], vccd::CxxPrefixFailed);
        for (int entry : fd)
            port::file_close(entry);
    }
}

#ifndef __GLIBC__
/* musl's posix_spawn has no closefrom action: a worker spawned while another
   request holds a pipe not yet marked close-on-exec would keep it open for
   the worker's life, and that pipe's reader would never see EOF.  The worker
   closes everything above its control socket itself. */
static void cxx_prefix_close_inherited()
{
    if (syscall(SYS_close_range, 4U, ~0U, 0U) == 0)
        return;
    long limit = sysconf(_SC_OPEN_MAX);

    if (limit < 0 || limit > 65536)
        limit = 65536;
    for (int fd = 4; fd < limit; fd++)
        close(fd);
}
#endif

VPRIV int cxx_prefix_worker_main(int control)
{
    static CxxPrefixServer s;
    static std::array<char *, 8192> strings;
    size_t at = 0, n = 0;

#ifndef __GLIBC__
    cxx_prefix_close_inherited();
#endif
    s.control = control;
    s.reply = -1;
    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    if (!cxx_prefix_receive(control, &s.message, nullptr, 0))
        return 1;
    /* cwd, the environment up to an empty string, the arguments */
    static CxxPrefixMessage start;

    start = s.message;
    const char *cwd = cxx_prefix_get(&start, &at);

    while (at < start.length && n < 8190) {
        const char *e = cxx_prefix_get(&start, &at);

        if (!*e)
            break;
        strings[n++] = VUNCONST(char *, e);
    }
    strings[n++] = nullptr;
    char **argv = strings.data() + n;
    int argc = 0;

    while (at < start.length && n < 8190) {
        strings[n++] = VUNCONST(char *, cxx_prefix_get(&start, &at));
        argc++;
    }
    strings[n] = nullptr;
    driver::Environment e = {};

    e.cwd = cwd;
    e.outfd = 1;
    e.errfd = 2;
    e.envp = strings.data();
    e.cxx_boundary = cxx_prefix_serve;
    e.cxx_boundary_context = &s;
    e.cxx_probe = cxx_prefix_probe;
    e.cxx_probe_context = &s;
    if (port::path_change_directory(cwd))
        return 1;
    int status = driver::job_run(argc, argv, &e);

    if (s.reply < 0) /* the parent: the stop was not reached */
        return 1;
    char status_2;
    if (status) {
        status_2 = vccd::CxxPrefixFailed;
    } else {
        status_2 = vccd::CxxPrefixOk;
    }
    cxx_prefix_answer(s.reply, status_2);
    _exit(0);
}

/* ---- vccd's side ------------------------------------------------------- */

struct CxxPrefixWorker {
    char *key;
    size_t key_length;
    int control;   /* -1: no process; with a key: its prefix does not work */
    pid_t process; /* 0: reaped */
    int busy;
    uint64_t used, generation;
    time_t broken; /* when its prefix was found not to work */
};

static std::array<CxxPrefixWorker, vccd::CxxPrefixWorkers> cxx_prefix_workers;
static port::Mutex cxx_prefix_mutex = PORT_MUTEX_INIT;

struct CxxPrefixJob {
    const char *main_file, *output_file, *dependency_file, *dependency_target;
    int main_index;
    char dependency_name[4096];
    /* -include-pch (doc/PLAN-pch.md P2): the recipe, and whole command line
       the child takes its include path, warnings and macros from */
    const char *pch;
    int argc;
    char **argv;
};

static bool cxx_prefix_suffix(const char *s, const char *suffix)
{
    size_t n = strlen(s), k = strlen(suffix);

    return n > k && !strcmp(s + n - k, suffix);
}

/* a -c of one C++ file with -fcxx-prefix=, its files named as the worker can
   take them */
static bool cxx_prefix_job_read(int argc, char **argv, CxxPrefixJob *j)
{
    bool prefix = false, compile = false, dependencies = false;

    memset(j, 0, sizeof *j);
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (!strncmp(a, "-fcxx-prefix=", 13))
            prefix = true;
        else if (!strcmp(a, "-include-pch") && i + 1 < argc) {
            if (j->pch)
                return false;
            j->pch = argv[++i];
            prefix = true;
        } else if (!strcmp(a, "-c") || !strcmp(a, "-S"))
            compile = true;
        else if (!strcmp(a, "-E") || !strcmp(a, "-M") || !strcmp(a, "-MM") ||
                 !strcmp(a, "-fsyntax-only") || !strncmp(a, "-Wp,", 4) ||
                 !strcmp(a, "-MQ") || !strcmp(a, "-") ||
                 !strncmp(a, "-fcxx-dump", 10))
            return false;
        else if (!strcmp(a, "-MD") || !strcmp(a, "-MMD"))
            dependencies = true;
        else if (vccd::option_takes_value(a)) {
            if (i + 1 >= argc)
                return false;
            if (!strcmp(a, "-o"))
                j->output_file = argv[i + 1];
            if (!strcmp(a, "-MF"))
                j->dependency_file = argv[i + 1];
            if (!strcmp(a, "-MT")) {
                if (j->dependency_target)
                    return false;
                j->dependency_target = argv[i + 1];
            }
            i++;
        } else if (a[0] != '-') {
            if (j->main_file ||
                !(cxx_prefix_suffix(a, ".cpp") || cxx_prefix_suffix(a, ".cc") ||
                  cxx_prefix_suffix(a, ".cxx")))
                return false;
            j->main_file = a;
            j->main_index = i;
        }
    }
    if (!prefix || !compile || !j->main_file || !j->output_file)
        return false;
    if (!dependencies) {
        j->dependency_file = nullptr;
        return !j->dependency_target;
    }
    if (!j->dependency_target)
        j->dependency_target = j->output_file;
    if (!j->dependency_file) {
        const char *slash = strrchr(j->output_file, '/');
        const char *dot = strrchr(j->output_file, '.');
        int stem = static_cast<int>(strlen(j->output_file));

        if (dot && (!slash || dot > slash))
            stem = static_cast<int>(dot - j->output_file);
        snprintf(j->dependency_name, sizeof j->dependency_name, "%.*s.d", stem,
                 j->output_file);
        j->dependency_file = j->dependency_name;
    }
    return true;
}

static bool cxx_prefix_environment_counts(const char *e)
{
    static const auto names = std::to_array<const char *const>(
        {"CPATH=", "CPLUS_INCLUDE_PATH=", "C_INCLUDE_PATH=",
         "SOURCE_DATE_EPOCH=", "VCC_"});

    if (!strncmp(e, "VCC_FIXDEP_", 11)) /* each job's own */
        return false;
    for (const auto *name : names)
        if (!strncmp(e, name, strlen(name)))
            return true;
    return false;
}

/* the key: the directory, the environment, the arguments with the job's files
   left out; and the worker's first message, the same with them in */
static void cxx_prefix_describe(int argc, char **argv,
                                const driver::Environment *env,
                                const struct CxxPrefixJob *j,
                                CxxPrefixMessage *key, CxxPrefixMessage *start)
{
    std::array<char, 4096> here;
    const char *cwd = env->cwd;

    if (!cwd) {
        if (port::path_current_directory(here.data(), sizeof here)) {
            cwd = here.data();
        } else {
            cwd = ".";
        }
    }
    cxx_prefix_put(key, cwd);
    cxx_prefix_put(start, cwd);
    for (char **e = env->envp; e && *e; e++)
        if (cxx_prefix_environment_counts(*e)) {
            cxx_prefix_put(key, *e);
            cxx_prefix_put(start, *e);
        }
    cxx_prefix_put(key, "");
    cxx_prefix_put(start, "");
    for (int i = 0; i < argc; i++) {
        const char *a = argv[i];

        cxx_prefix_put(start, a);
        if (i == j->main_index)
            continue;
        cxx_prefix_put(key, a);
        if (!strcmp(a, "-o") || !strcmp(a, "-MF") || !strcmp(a, "-MT")) {
            i++;
            cxx_prefix_put(start, argv[i]);
        }
    }
}

static uint64_t cxx_prefix_clock;

static void cxx_prefix_drop(CxxPrefixWorker *w)
{
    if (w->control >= 0) {
        /* the worker ends at its next read, also while jobs still hold
           their copies of the socket */
        shutdown(w->control, SHUT_RDWR);
        port::file_close(w->control);
        if (w->process)
            waitpid(w->process, nullptr, 0);
        w->control = -1;
        /* the jobs still holding it were not answered by what is there now */
        w->generation = ++cxx_prefix_clock;
    }
}

static bool cxx_prefix_start(CxxPrefixWorker *w,
                             const struct CxxPrefixMessage *start)
{
    int pair[2], error;
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    sigset_t none;
    char name[] = "vccd", option[] = "--cxx-prefix-worker";
    auto argv = std::to_array<char *>({name, option, nullptr});

    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair))
        return false;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, pair[1], 3);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
    /* other requests' descriptors are open: none of them (glibc 2.34; musl
       has no closefrom action: the worker closes them itself) */
#ifdef __GLIBC__
    posix_spawn_file_actions_addclosefrom_np(&actions, 4);
#endif
    posix_spawnattr_init(&attributes);
    sigemptyset(&none);
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK);
    error = posix_spawn(&w->process, "/proc/self/exe", &actions, &attributes,
                        argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    port::file_close(pair[1]);
    if (error || send(pair[0], start->data, start->length, MSG_NOSIGNAL) < 0) {
        port::file_close(pair[0]);
        return false;
    }
    w->control = pair[0];
    return true;
}

/* a job's hold on a worker: its own descriptor of the control socket, which
   stays valid whatever happens to the worker meanwhile */
struct CxxPrefixHold {
    CxxPrefixWorker *worker;
    int control;
    uint64_t generation;
};

/* the worker of key, started if need be; false: none */
static bool cxx_prefix_acquire(const struct CxxPrefixMessage *key,
                               const struct CxxPrefixMessage *start,
                               CxxPrefixHold *hold)
{
    CxxPrefixWorker *w = nullptr, *oldest = nullptr;
    bool start_it = false;

    port::mutex_lock(&cxx_prefix_mutex);
    for (auto &entry : cxx_prefix_workers) {
        CxxPrefixWorker *x = &entry;

        if (x->key && x->key_length == key->length &&
            !memcmp(x->key, key->data, key->length)) {
            w = x;
            break;
        }
        if (!x->busy && (!oldest || !x->key || x->used < oldest->used))
            oldest = x;
    }
    if (w) {
        start_it = w->control < 0 &&
                   time(nullptr) - w->broken >= vccd::CxxPrefixRetrySeconds;
    } else if (oldest) {
        if (oldest->key)
            cxx_prefix_drop(oldest);
        free(oldest->key);
        oldest->key = static_cast<char *>(malloc(key->length));
        if (oldest->key) {
            memcpy(oldest->key, key->data, key->length);
            oldest->key_length = key->length;
            oldest->control = -1;
            w = oldest;
            start_it = true;
        }
    }
    if (w && start_it) {
        w->generation = ++cxx_prefix_clock;
        if (!cxx_prefix_start(w, start)) {
            free(w->key);
            w->key = nullptr;
            w = nullptr;
        } else if (vccd::log_requests)
            fprintf(stderr, "vccd cxx-prefix: worker %d started\n",
                    static_cast<int>(w->process));
    }
    hold->control = -1;
    if (w && w->control >= 0)
        hold->control = fcntl(w->control, F_DUPFD_CLOEXEC, 3);
    if (hold->control >= 0) {
        hold->worker = w;
        hold->generation = w->generation;
        w->busy++;
        w->used = ++cxx_prefix_clock;
    }
    port::mutex_unlock(&cxx_prefix_mutex);
    return hold->control >= 0;
}

/* the job to w; the answer, or 0 when the child or the worker died */
static char cxx_prefix_run(int control_socket, const struct CxxPrefixJob *j,
                           int outfd, int errfd)
{
    auto *m =
        static_cast<CxxPrefixMessage *>(calloc(1, sizeof(CxxPrefixMessage)));
    std::array<int, 2> reply;
    char status = 0;
    std::array<char, 16> mask;

    if (!m || pipe2(reply.data(), port::OPEN_CLOEXEC)) {
        free(m);
        return 0;
    }
    int umask_ = driver::client_umask;

    if (umask_ < 0) {
        mode_t process = umask(0);

        umask(process);
        umask_ = static_cast<int>(process);
    }
    snprintf(mask.data(), sizeof mask, "%d", umask_);
    cxx_prefix_put(m, j->main_file);
    cxx_prefix_put(m, j->output_file);
    const char *selected;
    if (j->dependency_file) {
        selected = j->dependency_file;
    } else {
        selected = "";
    }
    cxx_prefix_put(m, selected);
    const char *selected_2;
    if (j->dependency_target) {
        selected_2 = j->dependency_target;
    } else {
        selected_2 = "";
    }
    cxx_prefix_put(m, selected_2);
    cxx_prefix_put(m, mask.data());
    int delta_count = 0;
    if (j->pch)
        delta_count = j->argc;
    snprintf(mask.data(), mask.size(), "%d", delta_count);
    cxx_prefix_put(m, mask.data());
    if (j->pch)
        for (int i = 0; i < j->argc; i++)
            cxx_prefix_put(m, j->argv[i]);

    int descriptors[3] = {outfd, errfd, reply[1]};
    char control[CMSG_SPACE(sizeof descriptors)] = {};
    iovec v = {.iov_base = m->data, .iov_len = m->length};
    msghdr h = {};

    h.msg_iov = &v;
    h.msg_iovlen = 1;
    h.msg_control = control;
    h.msg_controllen = sizeof control;
    cmsghdr *c = CMSG_FIRSTHDR(&h);

    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof descriptors);
    memcpy(CMSG_DATA(c), descriptors, sizeof descriptors);
    bool sent = !m->full && sendmsg(control_socket, &h, MSG_NOSIGNAL) >= 0;

    if (!sent && errno == EPIPE) /* it stopped reading: stale, or gone */
        status = vccd::CxxPrefixStale;

    port::file_close(reply[1]);
    if (sent) {
        ptrdiff_t n;

        do
            n = port::file_read_bytes(reply[0], &status, 1);
        while (n < 0 && errno == EINTR);
        if (n != 1)
            status = 0;
    }
    port::file_close(reply[0]);
    free(m);
    return status;
}

/* after a job; whether another worker is worth a try */
static bool cxx_prefix_release(CxxPrefixHold *hold, char status)
{
    CxxPrefixWorker *w = hold->worker;
    bool again = status == vccd::CxxPrefixStale;

    port::mutex_lock(&cxx_prefix_mutex);
    w->busy--;
    if (w->generation != hold->generation) {
        again = again || !status; /* replaced meanwhile */
    } else if (w->control >= 0 && status == vccd::CxxPrefixStale) {
        cxx_prefix_drop(w);
        free(w->key);
        w->key = nullptr;
    } else if (w->control >= 0 && !status) {
        char byte;
        ptrdiff_t n = recv(w->control, &byte, 1, MSG_DONTWAIT | MSG_PEEK);

        if (n == 0) {
            /* ended without reaching the stop: the key stays, broken */
            cxx_prefix_drop(w);
            w->broken = time(nullptr);
        } else {
            /* the child died, or the worker was killed (it may still be
               dying): a new worker either way */
            cxx_prefix_drop(w);
            free(w->key);
            w->key = nullptr;
            again = true;
        }
    }
    port::mutex_unlock(&cxx_prefix_mutex);
    port::file_close(hold->control);
    return again;
}

VPRIV int cxx_prefix_compile(int argc, char **argv,
                             const driver::Environment *env)
{
    CxxPrefixJob j;
    /* -Xclang X is X (CMake passes its PCH options so) */
    char **unwrapped = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 1, sizeof *unwrapped));
    int kept = 0;

    if (!unwrapped)
        return -1;
    for (int i = 0; i < argc; i++)
        if (!i || strcmp(argv[i], "-Xclang") || i + 1 >= argc)
            unwrapped[kept++] = argv[i];
    argv = unwrapped;
    argc = kept;
    if (env->errfd < 0 || !cxx_prefix_job_read(argc, argv, &j)) {
        free(unwrapped);
        return -1;
    }
    auto *key =
        static_cast<CxxPrefixMessage *>(calloc(2, sizeof(CxxPrefixMessage)));

    if (!key)
        return -1;
    CxxPrefixMessage *start = key + 1;
    int result = -1;
    driver::PchPrefix recipe = {};
    char **line = argv;
    int line_count = argc;

    if (j.pch) {
        const char *cwd = env->cwd;
        std::array<char, 4096> here;

        if (!cwd && port::path_current_directory(here.data(), here.size()))
            cwd = here.data();
        if (!cwd || !driver::pch_prefix_open(cwd, argc, argv, &recipe)) {
            free(unwrapped);
            free(key);
            return -1;
        }
        line = recipe.argv;
        line_count = recipe.argc;
        j.argc = argc;
        j.argv = argv;
        j.main_index = 0;
        for (int i = 1; i < line_count; i++)
            if (line[i] == j.main_file)
                j.main_index = i;
    }
    cxx_prefix_describe(line_count, line, env, &j, key, start);
    if (j.pch)
        cxx_prefix_put(key, recipe.hash.data());
    /* further tries with a new worker, after `stale` */
    for (int attempt = 0; attempt < 3 && !key->full && !start->full;
         attempt++) {
        CxxPrefixHold hold;

        if (!cxx_prefix_acquire(key, start, &hold))
            break;
        FILE *diagnostics = tmpfile();
        char status = 0;

        if (diagnostics)
            status = cxx_prefix_run(hold.control, &j, env->outfd,
                                    fileno(diagnostics));
        bool again = cxx_prefix_release(&hold, status);

        if (status == vccd::CxxPrefixOk) {
            std::array<char, 1 << 14> buffer;
            ptrdiff_t k;
            off_t at = 0;

            while (
                (k = port::file_pread_bytes(fileno(diagnostics), buffer.data(),
                                            sizeof buffer, at)) > 0) {
                if (!vccd::fd_write_full(env->errfd, buffer.data(),
                                         static_cast<size_t>(k)))
                    break;
                at += k;
            }
            result = 0;
        }
        if (diagnostics && status != vccd::CxxPrefixOk && vccd::log_requests) {
            /* what the child said before it failed (the job is compiled
               again the normal way, which says it to the user) */
            std::array<char, 2048> buffer;
            ptrdiff_t k = port::file_pread_bytes(
                fileno(diagnostics), buffer.data(), buffer.size() - 1, 0);

            if (k > 0) {
                buffer[static_cast<size_t>(k)] = 0;
                fprintf(stderr, "vccd cxx-prefix: worker job failed (%c): %s\n",
                        status, buffer.data());
            }
        }
        if (diagnostics)
            fclose(diagnostics);
        if (!again)
            break;
    }
    if (vccd::log_requests)
        fprintf(stderr, "vccd cxx-prefix: %s %s\n", j.main_file,
                result ? "compiled without a worker" : "compiled by a worker");
    if (j.pch)
        driver::pch_prefix_close(&recipe);
    free(unwrapped);
    free(key);
    return result;
}

#else

VPRIV int vccd_cxx_prefix_worker_main(int control)
{
    (void)control;
    return 1;
}

VPRIV int vccd_cxx_prefix_compile(int argc, char **argv,
                                  const driver_environment *env)
{
    (void)argc, (void)argv, (void)env;
    return -1;
}

#endif

} // namespace vccd
