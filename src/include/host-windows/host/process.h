#ifndef VCC_HOST_PROCESS_H
#define VCC_HOST_PROCESS_H
/* port::process_run for Windows: CreateProcess with arguments quoted for the
   Microsoft C runtime's command-line parser:
   https://learn.microsoft.com/en-us/cpp/c-language/parsing-c-command-line-arguments */
#include <stddef.h>
#include <stdlib.h>
#include <windows.h>

namespace port
{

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

inline int process_run(const char *path, char *const *argv)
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
    BOOL started = CreateProcessA(path, line, nullptr, nullptr, TRUE, 0,
                                  nullptr, nullptr, &si, &pi);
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

} // namespace port
#endif
