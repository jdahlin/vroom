#include <array>
#include "check-internal.h"
#include <host/posix.h>
#include <stdio.h>
#include <string.h>
#include "port/fd.h"

namespace vtest_suite
{

namespace
{

struct Child {
    pid_t pid = 0;
    int fd = -1;
    int slot = -1;
};

/* the judge in a child: its verdict comes back through a memfd */
bool child_start(CheckCases *c, Pool *pool, int slot, Child *child)
{
    std::array<char, 4096> path = {};
    int fd = port::file_temporary("verdict", path.data(), path.size());
    int index = pool->picked[slot];
    fflush(nullptr);
    pid_t pid = fork();
    if (pid < 0) {
        port::file_temporary_close(fd, path.data());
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

} // namespace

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

} // namespace vtest_suite
