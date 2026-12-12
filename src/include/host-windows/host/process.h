#ifndef VCC_HOST_PROCESS_H
#define VCC_HOST_PROCESS_H
/* port::process_run for Windows: CreateProcess with the arguments quoted for the C runtime's parser. */
#include <stdlib.h>
#include <string.h>
#include <windows.h>

namespace port
{

inline int process_run(const char *path, char *const *argv)
{
    size_t length = 1;

    /* a character at most doubles (a quote gets a backslash; the backslashes
       before a quote or the closing quote are doubled) */
    for (size_t i = 0; argv[i]; i++)
        length += 2 * strlen(argv[i]) + 3;
    char *line = static_cast<char *>(malloc(length));

    if (!line)
        return 1;
    char *out = line;

    for (size_t i = 0; argv[i]; i++) {
        size_t backslashes = 0;

        if (i)
            *out++ = ' ';
        *out++ = '"';
        for (const char *c = argv[i]; *c; c++) {
            if (*c == '\\') {
                backslashes++;
                continue;
            }
            if (*c == '"')
                backslashes = 2 * backslashes + 1;
            for (; backslashes; backslashes--)
                *out++ = '\\';
            *out++ = *c;
        }
        for (backslashes *= 2; backslashes; backslashes--)
            *out++ = '\\';
        *out++ = '"';
    }
    *out = 0;
    STARTUPINFOA si = {};
    PROCESS_INFORMATION pi = {};

    si.cb = sizeof si;
    if (!CreateProcessA(path, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr,
                        &si, &pi)) {
        free(line);
        return 1;
    }
    free(line);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

} // namespace port
#endif
