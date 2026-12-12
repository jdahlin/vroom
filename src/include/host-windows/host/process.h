#ifndef VCC_HOST_PROCESS_H
#define VCC_HOST_PROCESS_H
/* port::process_run for Windows: CreateProcess with the arguments quoted for the C runtime's parser. */
#include <stdlib.h>
#include <windows.h>

namespace port
{

inline int process_run(const char *path, char *const *argv)
{
    size_t length = 1;

    for (size_t i = 0; argv[i]; i++) {
        length += 3;
        for (const char *c = argv[i]; *c; c++) {
            length++;
            if (*c == '"')
                length++;
        }
    }
    char *line = static_cast<char *>(malloc(length));

    if (!line)
        return 1;
    char *out = line;

    for (size_t i = 0; argv[i]; i++) {
        if (i)
            *out++ = ' ';
        *out++ = '"';
        for (const char *c = argv[i]; *c; c++) {
            if (*c == '"')
                *out++ = '\\';
            *out++ = *c;
        }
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
