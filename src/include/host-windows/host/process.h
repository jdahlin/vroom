#ifndef VCC_HOST_PROCESS_H
#define VCC_HOST_PROCESS_H
/* port::process_run for Windows: CreateProcess with the arguments quoted for the C runtime's parser. */
#include <string>
#include <windows.h>

namespace port
{

inline int process_run(const char *path, char *const *argv)
{
    std::string line;

    for (size_t i = 0; argv[i]; i++) {
        if (i)
            line += ' ';
        line += '"';
        for (const char *c = argv[i]; *c; c++) {
            if (*c == '"')
                line += '\\';
            line += *c;
        }
        line += '"';
    }
    STARTUPINFOA si = {};
    PROCESS_INFORMATION pi = {};

    si.cb = sizeof si;
    if (!CreateProcessA(path, line.data(), nullptr, nullptr, TRUE, 0, nullptr,
                        nullptr, &si, &pi))
        return 1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

} // namespace port
#endif
