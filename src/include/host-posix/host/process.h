#ifndef VCC_HOST_PROCESS_H
#define VCC_HOST_PROCESS_H
/* port::process_run for POSIX. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <mach-o/dyld.h>
#define environ (*_NSGetEnviron())
#endif

#include <ctype.h>
#include <array>
#include <stdio.h>
#include <sys/utsname.h>

namespace port
{

/* the process's environment: "NAME=value" each, then a null */
inline char **process_environment()
{
    return environ;
}

inline int process_run(const char *path, char *const *argv)
{
    pid_t pid = 0;
    int st = 0;

    if (posix_spawnp(&pid, path, nullptr, nullptr, argv, environ))
        return 1;
    while (waitpid(pid, &st, 0) < 0) {
        if (errno != EINTR)
            return 1; /* (no status to read: an ignored SIGCHLD reaps the child) */
    }
    if (WIFEXITED(st))
        return WEXITSTATUS(st);
    return 1;
}

/* a program started and not yet waited for */
struct ChildProcess {
    pid_t pid = 0;
};

/* how a program ended: it exited with `code`, or a signal ended it (`signal` is not 0) */
struct ChildExit {
    int code = 0;
    int signal = 0;
};

inline bool process_start(const char *path, char *const *argv,
                          ChildProcess *child, const char *directory = nullptr,
                          int in_fd = -1, int out_fd = -1, int err_fd = -1)
{
    posix_spawn_file_actions_t actions;

    posix_spawn_file_actions_init(&actions);
    if (directory)
        posix_spawn_file_actions_addchdir_np(&actions, directory);
    if (in_fd >= 0)
        posix_spawn_file_actions_adddup2(&actions, in_fd, 0);
    if (out_fd >= 0)
        posix_spawn_file_actions_adddup2(&actions, out_fd, 1);
    if (err_fd >= 0)
        posix_spawn_file_actions_adddup2(&actions, err_fd, 2);
    int failed =
        posix_spawnp(&child->pid, path, &actions, nullptr, argv, environ);

    posix_spawn_file_actions_destroy(&actions);
    return !failed;
}

/* the user `nobody`, whom a limit and a file's mode hold for, as they do not for root */
inline constexpr uid_t UnprivilegedUser = 65534;

inline bool process_give_unprivileged(const char *path)
{
    return geteuid() != 0 ||
           chown(path, UnprivilegedUser, UnprivilegedUser) == 0;
}

inline bool process_start_unprivileged(const char *path, char *const *argv,
                                       ChildProcess *child,
                                       const char *directory = nullptr,
                                       int in_fd = -1, int out_fd = -1,
                                       int err_fd = -1)
{
    if (geteuid() != 0)
        return process_start(path, argv, child, directory, in_fd, out_fd,
                             err_fd);
    /* (posix_spawn has no attribute for the user: util-linux's setpriv becomes it, and then the program) */
    std::array<char, 32> user{}, group{};
    snprintf(user.data(), user.size(), "--reuid=%u", UnprivilegedUser);
    snprintf(group.data(), group.size(), "--regid=%u", UnprivilegedUser);
    std::array<char *, 64> command{
        const_cast<char *>("setpriv"), user.data(), group.data(),
        const_cast<char *>("--clear-groups"), const_cast<char *>(path)};
    size_t n = 5;
    for (char *const *argument = argv + 1; *argument; argument++) {
        if (n + 1 == command.size())
            return false;
        command[n++] = *argument;
    }
    return process_start(command[0], command.data(), child, directory, in_fd,
                         out_fd, err_fd);
}

/*
 * process_start_connected(path, directory, child, &connection): start a program that talks with this one: what it
 * writes is read from the connection, and what is sent there is what it reads.  connection_send and
 * connection_receive are of exactly n bytes; false: the program is gone, or sends nothing for as
 * long as connection_limit says (0: for ever, as it is at first).
 */
inline bool process_start_connected(const char *path, const char *directory,
                                    ChildProcess *child, int *connection)
{
    std::array<int, 2> ends{};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends.data()))
        return false;
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);
    std::array<char *, 2> arguments{const_cast<char *>(path), nullptr};
    const bool is_started = process_start(path, arguments.data(), child,
                                          directory, ends[1], ends[1]);
    close(ends[1]);
    if (is_started)
        *connection = ends[0];
    else
        close(ends[0]);
    return is_started;
}

inline bool connection_send(int connection, const void *from, size_t n)
{
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    const char *at = static_cast<const char *>(from);
    while (n) {
        const ssize_t sent = send(connection, at, n, flags);
        if (sent < 0 && errno == EINTR)
            continue;
        if (sent <= 0)
            return false;
        at += sent;
        n -= static_cast<size_t>(sent);
    }
    return true;
}

inline bool connection_receive(int connection, void *to, size_t n)
{
    char *at = static_cast<char *>(to);
    while (n) {
        const ssize_t got = recv(connection, at, n, 0);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            return false;
        at += got;
        n -= static_cast<size_t>(got);
    }
    return true;
}

inline void connection_limit(int connection, uint32_t seconds)
{
    timeval limit{};
    limit.tv_sec = static_cast<time_t>(seconds);
    setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
}

inline void connection_close(int connection)
{
    close(connection);
}

inline bool process_wait(ChildProcess *child, int milliseconds, ChildExit *how)
{
    int st = 0;
    long long waited_us = 0;

    for (;;) {
        /* (no limit: block, no polling sleeps) */
        int wait_flags = WNOHANG;
        if (milliseconds < 0)
            wait_flags = 0;
        pid_t done = waitpid(child->pid, &st, wait_flags);

        if (done == child->pid)
            break;
        if (done < 0 && errno != EINTR)
            return false;
        if (milliseconds >= 0 && waited_us >= milliseconds * 1000LL)
            return false;
        usleep(500);
        waited_us += 500; /* (at least: the sleep and the call take time too) */
    }
    how->code = 0;
    how->signal = 0;
    if (WIFSIGNALED(st))
        how->signal = WTERMSIG(st);
    else
        how->code = WEXITSTATUS(st);
    return true;
}

inline void process_kill(ChildProcess *child)
{
    ChildExit ignored;

    kill(child->pid, SIGKILL);
    process_wait(child, -1, &ignored);
}

inline ptrdiff_t process_executable(char *out, size_t cap)
{
#ifdef __APPLE__
    std::array<char, PATH_MAX> path{}, resolved{};
    uint32_t size = path.size();
    /* (the file itself, as Linux's link says: not a symbolic link to it) */
    if (_NSGetExecutablePath(path.data(), &size) != 0 ||
        !realpath(path.data(), resolved.data()) ||
        strlen(resolved.data()) >= cap)
        return -1;
    memcpy(out, resolved.data(), strlen(resolved.data()) + 1);
    return static_cast<ptrdiff_t>(strlen(out));
#else
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);

    if (n <= 0)
        return -1;
    out[n] = 0;
    return n;
#endif
}

/*
 * process_run_in(path, argv, directory, output_fd): run a program to its end with `directory` as its working
 * directory and, when output_fd is not -1, that descriptor as its standard output and error; the exit status, 1
 * when it cannot start.
 */
inline int process_run_in(const char *path, char *const *argv,
                          const char *directory, int output_fd)
{
    pid_t pid = 0;
    int st = 0;
    posix_spawn_file_actions_t actions;

    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, directory);
    if (output_fd >= 0) {
        posix_spawn_file_actions_adddup2(&actions, output_fd, 1);
        posix_spawn_file_actions_adddup2(&actions, output_fd, 2);
    }
    int failed = posix_spawnp(&pid, path, &actions, nullptr, argv, environ);

    posix_spawn_file_actions_destroy(&actions);
    if (failed)
        return 1;
    while (waitpid(pid, &st, 0) < 0) {
        if (errno != EINTR)
            return 1; /* (no status to read: an ignored SIGCHLD reaps the child) */
    }
    if (WIFEXITED(st))
        return WEXITSTATUS(st);
    return 1;
}

/*
 * host_machine(&cpu, &os): the CPU and the operating system this program runs on, as the names the tools use
 * ("x86_64", "aarch64"; "linux", "darwin", "windows").
 */
struct HostMachine {
    std::array<char, 65> cpu = {};
    std::array<char, 65> os = {};
};
inline void host_machine(HostMachine *machine)
{
    utsname name = {};

    uname(&name);
    snprintf(machine->cpu.data(), machine->cpu.size(), "%s", name.machine);
    snprintf(machine->os.data(), machine->os.size(), "%s", name.sysname);
    for (char *c = machine->os.data(); *c; c++)
        *c = static_cast<char>(tolower(static_cast<unsigned char>(*c)));
}

} // namespace port
#endif
