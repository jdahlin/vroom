// A sampling profiler for Windows: bench/msvc-sample.exe PROGRAM ARGS...  runs the program, and every
// millisecond records the instruction pointer of each of its threads, as offsets into the program's image
// (the "Rva+Base" of link.exe's /MAP file locates them).  Prints "OFFSET COUNT", most frequent first.
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

static uint64_t image_base(DWORD pid)
{
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    MODULEENTRY32 m;
    uint64_t base = 0;

    m.dwSize = sizeof m;
    if (s != INVALID_HANDLE_VALUE && Module32First(s, &m))
        base = (uint64_t)(uintptr_t)m.modBaseAddr;
    if (s != INVALID_HANDLE_VALUE)
        CloseHandle(s);
    return base;
}

static int compare(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

    if (x < y)
        return -1;
    return x > y;
}

int main(int argc, char **argv)
{
    char command[8192] = "";
    for (int i = 1; i < argc; i++) {
        if (i > 1)
            strcat(command, " ");
        strcat(command, argv[i]);
    }
    STARTUPINFOA si = {};
    PROCESS_INFORMATION pi = {};
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
        return 2;
    enum { Max = 1 << 20 };
    uint64_t *rips = (uint64_t *)malloc(sizeof(uint64_t) * Max);
    size_t count = 0;
    uint64_t base = 0;

    while (WaitForSingleObject(pi.hProcess, 1) == WAIT_TIMEOUT && count < Max - 64) {
        if (!base)
            base = image_base(pi.dwProcessId);
        HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 t;
        t.dwSize = sizeof t;
        if (s == INVALID_HANDLE_VALUE)
            continue;
        for (BOOL ok = Thread32First(s, &t); ok; ok = Thread32Next(s, &t)) {
            if (t.th32OwnerProcessID != pi.dwProcessId)
                continue;
            HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, t.th32ThreadID);
            if (!h)
                continue;
            if (SuspendThread(h) != (DWORD)-1) {
                CONTEXT c = {};
                c.ContextFlags = CONTEXT_CONTROL;
                if (GetThreadContext(h, &c) && c.Rip >= base && c.Rip < base + (1ull << 30))
                    rips[count++] = c.Rip - base;
                ResumeThread(h);
            }
            CloseHandle(h);
        }
        CloseHandle(s);
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    // a histogram by 16-byte bucket
    for (size_t i = 0; i < count; i++)
        rips[i] &= ~15ull;
    qsort(rips, count, sizeof(uint64_t), compare);
    printf("base %llx samples %zu\n", (unsigned long long)base, count);
    for (size_t i = 0; i < count;) {
        size_t j = i;
        while (j < count && rips[j] == rips[i])
            j++;
        printf("%llx %zu\n", (unsigned long long)rips[i], j - i);
        i = j;
    }
    return 0;
}
