#include "cores.h"
#include "suite.h"
#include "port/fd.h"
#include "port/sync.h"
#include "port/tree.h"
#include <stdio.h>
#include <stdlib.h>

namespace vtest_suite
{

namespace
{

const char *shared_directory = nullptr;
int core_count = 0;
/* one thread of a process looks for a free core at a time, the others wait for it */
port::Mutex taking = PORT_MUTEX_INIT;
thread_local bool holds_core = false;

/* between two looks at the cores: short beside a case, long beside a look */
constexpr int look_interval_microseconds = 3000;

char *core_path(const char *directory, int core)
{
    return text_format("%s/%d", directory, core);
}

/* the descriptor of PATH with its lock held; -1: another holds it */
int lock_take(const char *path)
{
    const int file = port::file_create_readwrite(path);
    if (file < 0)
        return -1;
    if (port::file_lock_try(file))
        return file;
    port::file_close(file);
    return -1;
}

} // namespace

void cores_use(const char *directory)
{
    shared_directory = directory;
    core_count = 0;
    port::FileStat status = {};
    for (;;) {
        char *path = core_path(directory, core_count);
        const bool is_there = !port::path_stat(path, &status);
        free(path);
        if (!is_there)
            break;
        core_count++;
    }
    if (!core_count) {
        fprintf(stderr, "vtest: no cores in %s\n", directory);
        exit(4);
    }
}

const char *cores_directory()
{
    return shared_directory;
}

bool cores_make(const char *directory, int count)
{
    if (!port::tree_remove(directory) || !port::tree_make(directory))
        return false;
    for (int core = 0; core < count; core++) {
        char *path = core_path(directory, core);
        const int file = port::file_create_readwrite(path);
        free(path);
        if (file < 0)
            return false;
        port::file_close(file);
    }
    return true;
}

bool core_try_take(Core *core)
{
    if (!shared_directory)
        return true;
    for (int k = 0; k < core_count; k++) {
        char *path = core_path(shared_directory, k);
        core->file = lock_take(path);
        free(path);
        if (core->file >= 0)
            return true;
    }
    return false;
}

void core_take(Core *core)
{
    if (core_try_take(core)) /* (most often the one this thread gave back) */
        return;
    port::mutex_lock(&taking);
    while (!core_try_take(core))
        port::sleep_microseconds(look_interval_microseconds);
    port::mutex_unlock(&taking);
}

void core_release(Core *core)
{
    if (core->file < 0)
        return;
    /* (a child forked meanwhile has the descriptor too: closing ours would not give the lock back) */
    port::file_unlock(core->file);
    port::file_close(core->file);
    core->file = -1;
}

CaseCore::CaseCore() : is_outermost_(!holds_core)
{
    if (!is_outermost_)
        return;
    core_take(&core_);
    holds_core = true;
}

CaseCore::~CaseCore()
{
    if (!is_outermost_)
        return;
    core_release(&core_);
    holds_core = false;
}

void lock_until_exit(const char *path)
{
    while (lock_take(path) < 0)
        port::sleep_microseconds(look_interval_microseconds);
}

} // namespace vtest_suite
