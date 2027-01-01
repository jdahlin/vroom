#ifndef VCC_HOST_PROCESS_H
#define VCC_HOST_PROCESS_H
/* port::process_run for Windows: CreateProcess with arguments quoted for the
   Microsoft C runtime's command-line parser:
   https://learn.microsoft.com/en-us/cpp/c-language/parsing-c-command-line-arguments */
#include <array>
#include <stddef.h>
#include <stdlib.h>
#include <windows.h>

namespace port
{

/* the process's environment: "NAME=value" each, then a null */
inline char **process_environment()
{
    return _environ;
}

/* CreateProcess accepts at most 32767 characters including the NUL. The
   first pass counts and validates, the second writes the same encoding. */
inline bool process_command_char(char *out, size_t *length, char c)
{
    if (*length >= 32766)
        return false;
    if (out)
        out[*length] = c;
    ++*length;
    return true;
}

inline bool process_command_line(char *out, char *const *argv, size_t *length)
{
    size_t n = 0;
    for (size_t i = 0; argv[i]; ++i) {
        if ((i && !process_command_char(out, &n, ' ')) ||
            !process_command_char(out, &n, '"'))
            return false;
        const char *p = argv[i];
        /* The CRT parses argv[0] as a program name: backslashes are literal
           and a quote cannot be represented inside it. */
        if (i == 0) {
            for (; *p; ++p)
                if (*p == '"' || !process_command_char(out, &n, *p))
                    return false;
            if (!process_command_char(out, &n, '"'))
                return false;
            continue;
        }
        while (*p) {
            size_t slashes = 0;
            while (*p == '\\') {
                ++slashes;
                ++p;
            }
            /* Backslashes before a quote or the closing quote are doubled;
               a literal quote needs one more backslash. */
            bool quote = *p == '"';
            size_t copies = slashes;
            if (quote || !*p) {
                if (slashes > 16383)
                    return false;
                copies = slashes * 2 + static_cast<size_t>(quote);
            }
            for (size_t j = 0; j < copies; ++j)
                if (!process_command_char(out, &n, '\\'))
                    return false;
            if (*p && !process_command_char(out, &n, *p++))
                return false;
        }
        if (!process_command_char(out, &n, '"'))
            return false;
    }
    if (out)
        out[n] = '\0';
    *length = n;
    return true;
}

struct ChildProcess {
    HANDLE process = nullptr;
};

struct ChildExit {
    int code = 0;
    int signal = 0;
};

inline bool process_start(const char *path, char *const *argv,
                          ChildProcess *child, const char *directory = nullptr,
                          int in_fd = -1, int out_fd = -1, int err_fd = -1)
{
    size_t n;
    if (!process_command_line(nullptr, argv, &n))
        return false;
    char *line = static_cast<char *>(malloc(n + 1));
    if (!line)
        return false;
    if (!process_command_line(line, argv, &n)) {
        free(line);
        return false;
    }
    STARTUPINFOA si = {};
    PROCESS_INFORMATION pi = {};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    int fds[3] = {in_fd, out_fd, err_fd};
    HANDLE *slots[3] = {&si.hStdInput, &si.hStdOutput, &si.hStdError};
    for (int i = 0; i < 3; i++) {
        if (fds[i] < 0)
            continue;
        HANDLE h = reinterpret_cast<HANDLE>(_get_osfhandle(fds[i]));
        SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        *slots[i] = h;
    }
    BOOL started = CreateProcessA(path, line, nullptr, nullptr, TRUE, 0,
                                  nullptr, directory, &si, &pi);
    free(line);
    if (!started)
        return false;
    CloseHandle(pi.hThread);
    child->process = pi.hProcess;
    return true;
}

/* (no root here) */
inline bool process_give_unprivileged(const char *)
{
    return true;
}
inline bool process_start_unprivileged(const char *path, char *const *argv,
                                       ChildProcess *child,
                                       const char *directory = nullptr,
                                       int in_fd = -1, int out_fd = -1,
                                       int err_fd = -1)
{
    return process_start(path, argv, child, directory, in_fd, out_fd, err_fd);
}

// TODO: #2144 not on this host yet, so Rust has no procedural macros here
inline bool process_start_connected(const char *, const char *, ChildProcess *,
                                    int *)
{
    return false;
}
inline bool connection_send(int, const void *, size_t)
{
    return false;
}
inline bool connection_receive(int, void *, size_t)
{
    return false;
}
inline void connection_limit(int, uint32_t)
{
}
inline void connection_close(int)
{
}

inline bool process_wait(ChildProcess *child, int milliseconds, ChildExit *how)
{
    DWORD wait = INFINITE;
    DWORD code = 1;

    if (milliseconds >= 0)
        wait = static_cast<DWORD>(milliseconds);
    if (WaitForSingleObject(child->process, wait) != WAIT_OBJECT_0)
        return false;
    GetExitCodeProcess(child->process, &code);
    CloseHandle(child->process);
    child->process = nullptr;
    how->code = static_cast<int>(code);
    how->signal = 0;
    /* an NTSTATUS error: an exception ended it, the closest thing to a signal
       (codes above are small negative exit statuses) */
    if (code >= 0xC0000000u && code < 0xD0000000u) {
        how->code = 0;
        how->signal = static_cast<int>(code & 0xff);
    }
    return true;
}

inline void process_kill(ChildProcess *child)
{
    ChildExit ignored;

    TerminateProcess(child->process, 1);
    process_wait(child, -1, &ignored);
}

/* (with "/" for the separators) */
inline ptrdiff_t process_executable(char *out, size_t cap)
{
    DWORD n = GetModuleFileNameA(nullptr, out, static_cast<DWORD>(cap));

    if (n == 0 || n >= cap)
        return -1;
    for (char *c = out; *c; c++)
        if (*c == '\\')
            *c = '/'; /* (the tools join paths with '/') */
    return static_cast<ptrdiff_t>(n);
}

inline int process_run_in(const char *path, char *const *argv,
                          const char *directory, int output_fd)
{
    size_t n;
    if (!process_command_line(nullptr, argv, &n))
        return 1;
    char *line = static_cast<char *>(malloc(n + 1));
    if (!line)
        return 1;
    if (!process_command_line(line, argv, &n)) {
        free(line);
        return 1;
    }
    STARTUPINFOA si = {};
    PROCESS_INFORMATION pi = {};
    si.cb = sizeof si;
    if (output_fd >= 0) {
        HANDLE out = reinterpret_cast<HANDLE>(_get_osfhandle(output_fd));
        SetHandleInformation(out, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = out;
        si.hStdError = out;
    }
    BOOL started = CreateProcessA(path, line, nullptr, nullptr, TRUE, 0,
                                  nullptr, directory, &si, &pi);
    free(line);
    if (!started)
        return 1;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_OBJECT_0)
        (void)GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

inline int process_run(const char *path, char *const *argv)
{
    return process_run_in(path, argv, nullptr, -1);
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
    SYSTEM_INFO info;

    GetNativeSystemInfo(&info);
    snprintf(machine->cpu.data(), machine->cpu.size(), "x86_64");
    if (info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64)
        snprintf(machine->cpu.data(), machine->cpu.size(), "aarch64");
    snprintf(machine->os.data(), machine->os.size(), "windows");
}

} // namespace port
#endif
