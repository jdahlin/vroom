#include "check.h"
#include <atomic>
#include "driver/driver.h"
#include "port/clock.h"
#include "port/task.h"
#include <algorithm>
#include <array>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct Verdict {
    char *why = nullptr;
};

struct Pool {
    CheckCases *cases = nullptr;
    Array<int> picked;
    Array<Verdict> verdicts;
};

char *bytes_of(int fd, size_t *length)
{
    auto end = lseek(fd, 0, SEEK_END);
    size_t n = 0;
    if (end > 0)
        n = static_cast<size_t>(end);
    char *text = static_cast<char *>(malloc(n + 1));
    size_t got = 0;
    while (got < n) {
        auto r = pread(fd, text + got, n - got, static_cast<off_t>(got));
        if (r <= 0)
            break;
        got += static_cast<size_t>(r);
    }
    text[got] = 0;
    *length = got;
    return text;
}

struct Child {
    pid_t pid = 0;
    int fd = -1;
    int slot = -1;
};

/* the judge in a child: its verdict comes back through a memfd */
bool child_start(CheckCases *c, Pool *pool, int slot, Child *child)
{
    int fd = memfd_create("verdict", 0);
    int index = pool->picked[slot];
    fflush(nullptr);
    pid_t pid = fork();
    if (pid < 0) {
        close(fd);
        return false;
    }
    if (pid == 0) {
        char *why = c->judge(c->context, index);
        if (why) {
            size_t length = strlen(why);
            auto written = write(fd, why, length);
            if (written < 0)
                _exit(3);
        }
        _exit(0);
    }
    child->pid = pid;
    child->fd = fd;
    child->slot = slot;
    return true;
}

void child_finish(Pool *pool, const Child &child, int status)
{
    char *result = nullptr;
    if (WIFSIGNALED(status))
        result = text_format("crashed: signal %d", WTERMSIG(status));
    else if (WEXITSTATUS(status))
        result = text_format("the judge exited with %d", WEXITSTATUS(status));
    else {
        size_t length = 0;
        char *text = bytes_of(child.fd, &length);
        if (length)
            result = text;
        else
            free(text);
    }
    close(child.fd);
    pool->verdicts[child.slot].why = result;
}

void run_forked(Pool *pool, int width)
{
    Array<Child> running;
    int next = 0, live = 0;
    while (next < pool->picked.n || live) {
        while (next < pool->picked.n && live < width) {
            Child child = {};
            if (!child_start(pool->cases, pool, next, &child)) {
                pool->verdicts[next].why = text_dup("fork failed");
                next++;
                continue;
            }
            running.add() = child;
            live++;
            next++;
        }
        int status = 0;
        pid_t done = waitpid(-1, &status, 0);
        if (done < 0)
            break;
        for (int i = 0; i < running.n; i++)
            if (running[i].pid == done) {
                child_finish(pool, running[i], status);
                running[i] = running[running.n - 1];
                running.n--;
                live--;
                break;
            }
    }
}

void judge_item(void *arg, size_t i)
{
    auto *pool = static_cast<Pool *>(arg);
    int slot = static_cast<int>(i);
    pool->verdicts[slot].why =
        pool->cases->judge(pool->cases->context, pool->picked[slot]);
}

bool matches(const Options &o, const char *name)
{
    if (!o.filters.n)
        return true;
    auto &f = const_cast<Array<char *> &>(o.filters);
    for (int i = 0; i < f.n; i++)
        if (strstr(name, f[i]))
            return true;
    return false;
}

} // namespace

int check_run(CheckCases *cases, const Options &o)
{
    double t0 = port::clock_seconds();
    Pool pool = {};
    pool.cases = cases;
    for (int i = 0; i < cases->names.n; i++) {
        if (!matches(o, cases->names[i]))
            continue;
        if (o.list)
            printf("%s\n", cases->names[i]);
        pool.picked.add() = i;
        pool.verdicts.add();
    }
    if (o.list) {
        if (o.why)
            for (int i = 0; i < cases->skipped.n; i++)
                printf("dropped %s\n", cases->skipped[i]);
        fprintf(stderr, "%s: %d collected, %d dropped\n", cases->suite,
                pool.picked.n, cases->skipped.n);
        return 0;
    }
    if (!pool.picked.n) {
        fprintf(stderr, "%s: no case collected (%d dropped)\n", cases->suite,
                cases->skipped.n);
        return 2;
    }
    int width = std::max(1, std::min(o.jobs, pool.picked.n));
    port::task_budget_set(width);
    if (cases->forked) {
        /* children are forked from the main thread only: the pool is not used */
        run_forked(&pool, width);
    } else
        port::task_parallel_for(static_cast<size_t>(pool.picked.n), width,
                                judge_item, &pool, 0);
    int failed = 0;
    for (int i = 0; i < pool.picked.n; i++) {
        const char *why = pool.verdicts[i].why;
        if (!why)
            continue;
        failed++;
        if (!o.quiet)
            printf("FAIL %s\n    %s\n", cases->names[pool.picked[i]], why);
    }
    printf("%s: %d passed, %d failed, %d dropped  (%.2f s)\n", cases->suite,
           pool.picked.n - failed, failed, cases->skipped.n,
           port::clock_seconds() - t0);
    return failed != 0;
}

void capture_begin(Capture *c)
{
    fflush(nullptr);
    c->out_fd = memfd_create("stdout", 0);
    c->err_fd = memfd_create("stderr", 0);
    c->saved_out = dup(1);
    c->saved_err = dup(2);
    dup2(c->out_fd, 1);
    dup2(c->err_fd, 2);
}

void capture_end(Capture *c, char **out, size_t *out_length, char **err,
                 size_t *err_length)
{
    fflush(nullptr);
    dup2(c->saved_out, 1);
    dup2(c->saved_err, 2);
    close(c->saved_out);
    close(c->saved_err);
    *out = bytes_of(c->out_fd, out_length);
    *err = bytes_of(c->err_fd, err_length);
    close(c->out_fd);
    close(c->err_fd);
}

int compile_capture(const char *cwd, char **argv, int argc, char **err,
                    char **out)
{
    int errfd = memfd_create("diagnostics", 0);
    int outfd = memfd_create("output", 0);
    std::array<char *, 64> av{};
    int n = 0;
    av[static_cast<size_t>(n++)] = const_cast<char *>("v++");
    for (int i = 0; i < argc && n < 62; i++)
        av[static_cast<size_t>(n++)] = argv[i];
    driver::Environment e = {.cwd = cwd, .outfd = outfd, .errfd = errfd};
    int status = driver::job_run(n, av.data(), &e);
    size_t length = 0;
    *err = bytes_of(errfd, &length);
    char *text = bytes_of(outfd, &length);
    if (out)
        *out = text;
    else
        free(text);
    close(errfd);
    close(outfd);
    return status;
}

namespace
{

void files_walk(const char *root, const char *relative,
                const char *const *suffixes, int suffix_count,
                Array<char *> *out)
{
    char *dir = text_dup(root);
    if (relative[0]) {
        free(dir);
        dir = text_format("%s/%s", root, relative);
    }
    DIR *d = opendir(dir);
    if (d) {
        while (dirent *e = readdir(d)) {
            if (e->d_name[0] == '.')
                continue;
            char *rel = text_dup(e->d_name);
            if (relative[0]) {
                free(rel);
                rel = text_format("%s/%s", relative, e->d_name);
            }
            char *full = text_format("%s/%s", root, rel);
            struct stat st = {};
            if (!stat(full, &st) && S_ISDIR(st.st_mode))
                files_walk(root, rel, suffixes, suffix_count, out);
            else {
                size_t length = strlen(rel);
                for (int s = 0; s < suffix_count; s++) {
                    size_t sl = strlen(suffixes[s]);
                    if (length >= sl &&
                        !strcmp(rel + length - sl, suffixes[s])) {
                        out->add() = text_dup(rel);
                        break;
                    }
                }
            }
            free(full);
            free(rel);
        }
        closedir(d);
    }
    free(dir);
}

bool path_less(const char *a, const char *b)
{
    return strcmp(a, b) < 0;
}

} // namespace

void files_below(const char *dir, const char *const *suffixes, int suffix_count,
                 Array<char *> *out)
{
    int first = out->n;
    files_walk(dir, "", suffixes, suffix_count, out);
    std::sort(out->v + first, out->v + out->n, path_less);
}

/* the text of function NAME in the assembly: after its label up to its .size line; null when missing */
char *asm_function_body(const char *assembly, const char *name)
{
    char *label = text_format("\n%s:", name);
    const char *at = strstr(assembly, label);
    free(label);
    if (!at)
        return nullptr;
    const char *start = strchr(at + 1, '\n');
    if (!start)
        return nullptr;
    start++;
    const char *end = nullptr;
    for (const char *line = start; *line;) {
        const char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!strncmp(p, ".size", 5) && (p[5] == ' ' || p[5] == '\t')) {
            p += 5;
            while (*p == ' ' || *p == '\t')
                p++;
            size_t n = strlen(name);
            if (!strncmp(p, name, n)) {
                const char *q = p + n;
                while (*q == ' ' || *q == '\t')
                    q++;
                if (*q == ',') {
                    end = line;
                    break;
                }
            }
        }
        const char *next = strchr(line, '\n');
        if (!next)
            break;
        line = next + 1;
    }
    if (!end)
        return nullptr;
    auto length = static_cast<size_t>(end - start);
    char *copy = static_cast<char *>(malloc(length + 1));
    memcpy(copy, start, length);
    copy[length] = 0;
    return copy;
}

} // namespace vtest_suite
