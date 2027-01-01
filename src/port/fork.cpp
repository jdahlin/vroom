/* fork.cpp: a process that goes on as several (include/port/fork.h) */
#include "port/fork.h"

#include <stdlib.h>
#ifndef _WIN32
#include <errno.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace port
{

#ifndef _WIN32

bool fork_possible()
{
    return true;
}

int process_fork()
{
    return fork();
}

bool forked_wait()
{
    int status = 0;
    pid_t ended = 0;
    do
        ended = waitpid(-1, &status, 0);
    while (ended < 0 && errno == EINTR);
    return ended > 0;
}

void forked_end()
{
    _exit(0);
}

void *forked_memory(size_t size)
{
    void *memory = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                        MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    return memory == MAP_FAILED ? nullptr : memory;
}

bool forked_error_to(int file)
{
    return dup2(file, 2) == 2;
}

#else

bool fork_possible()
{
    return false;
}

int process_fork()
{
    return -1;
}

bool forked_wait()
{
    return false;
}

void forked_end()
{
    _Exit(0);
}

void *forked_memory(size_t /*size*/)
{
    return nullptr;
}

bool forked_error_to(int /*file*/)
{
    return false;
}

#endif

} // namespace port
