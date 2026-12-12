#ifndef VCC_HOST_PROCESS_H
#define VCC_HOST_PROCESS_H
/* port::process_run for POSIX. */
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#define environ (*_NSGetEnviron())
#endif

namespace port
{

inline int process_run(const char *path, char *const *argv)
{
    pid_t pid = 0;
    int st = 0;

    if (posix_spawn(&pid, path, nullptr, nullptr, argv, environ))
        return 1;
    while (waitpid(pid, &st, 0) < 0)
        ;
    if (WIFEXITED(st))
        return WEXITSTATUS(st);
    return 1;
}

} // namespace port
#endif
