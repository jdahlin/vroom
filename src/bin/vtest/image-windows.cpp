/* Running a built PE image in vtest's process (image-windows.h). */
#include "image-windows.h"
#include <array>
#include <bit>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace vtest_windows
{

namespace
{

/* the test being run: one at a time in this process */
struct Run {
    int argc = 0;
    char **argv = nullptr;
    HANDLE done = nullptr; /* set by whatever ends the program first */
    DWORD thread_id = 0;
    LONG finished = 0;
    DWORD code = 0;
    void *entry = nullptr;
};

Run run;

/* what the program registered with atexit and _register_onexit_function (the destructors of objects with static storage
   duration), run by exit last first; the C runtime's lists belong to this process, not the test */
constexpr size_t handler_limit = 4096;
std::array<void (*)(), handler_limit> handlers;
size_t handler_count = 0;

[[noreturn]] void test_end(DWORD code, bool run_handlers)
{
    while (run_handlers && handler_count)
        handlers[--handler_count]();
    fflush(nullptr);
    if (InterlockedCompareExchange(&run.finished, 1, 0) == 0) {
        run.code = code;
        SetEvent(run.done);
    }
    ExitThread(code);
}

[[noreturn]] void image_exit(int code)
{
    test_end(static_cast<DWORD>(code), true);
}

[[noreturn]] void image_exit_now(int code)
{
    test_end(static_cast<DWORD>(code), false);
}

[[noreturn]] void image_exit_process(UINT code)
{
    test_end(code, false);
}

/* abort() of a release C runtime fails fast: STATUS_STACK_BUFFER_OVERRUN is the process's exit code */
[[noreturn]] void image_abort()
{
    test_end(0xC0000409, false);
}

int image_atexit(void (*function)())
{
    if (handler_count == handler_limit)
        return -1;
    handlers[handler_count++] = function;
    return 0;
}

int image_register_onexit(void *, void (*function)())
{
    return image_atexit(function);
}

int image_initialize_onexit(void *)
{
    return 0;
}

int image_execute_onexit(void *)
{
    return 0; /* (exit runs the list) */
}

void image_cexit()
{
    while (handler_count)
        handlers[--handler_count]();
}

int image_configure_argv(int)
{
    return 0;
}

int *image_argc()
{
    return &run.argc;
}

char ***image_argv()
{
    return &run.argv;
}

struct Patch {
    const char *name;
    void *address;
};

const std::array<Patch, 14> patches = {{
    {.name = "exit", .address = std::bit_cast<void *>(&image_exit)},
    {.name = "_exit", .address = std::bit_cast<void *>(&image_exit_now)},
    {.name = "_Exit", .address = std::bit_cast<void *>(&image_exit_now)},
    {.name = "quick_exit", .address = std::bit_cast<void *>(&image_exit_now)},
    {.name = "ExitProcess",
     .address = std::bit_cast<void *>(&image_exit_process)},
    {.name = "abort", .address = std::bit_cast<void *>(&image_abort)},
    {.name = "_crt_atexit", .address = std::bit_cast<void *>(&image_atexit)},
    {.name = "_register_onexit_function",
     .address = std::bit_cast<void *>(&image_register_onexit)},
    {.name = "_initialize_onexit_table",
     .address = std::bit_cast<void *>(&image_initialize_onexit)},
    {.name = "_execute_onexit_table",
     .address = std::bit_cast<void *>(&image_execute_onexit)},
    {.name = "_cexit", .address = std::bit_cast<void *>(&image_cexit)},
    {.name = "_configure_narrow_argv",
     .address = std::bit_cast<void *>(&image_configure_argv)},
    {.name = "__p___argc", .address = std::bit_cast<void *>(&image_argc)},
    {.name = "__p___argv", .address = std::bit_cast<void *>(&image_argv)},
}};

/* the image's imports bound to the C runtime's patches and to the DLLs' exports (the loader of LoadLibrary leaves an
   executable's import address table as the file has it); false when one cannot be */
bool imports_bind(char *base)
{
    auto *dos = std::bit_cast<IMAGE_DOS_HEADER *>(base);
    auto *nt = std::bit_cast<IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY &directory =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress)
        return true;
    auto *descriptor = std::bit_cast<IMAGE_IMPORT_DESCRIPTOR *>(
        base + directory.VirtualAddress);
    for (; descriptor->Name; descriptor++) {
        if (!descriptor->OriginalFirstThunk)
            return false;
        HMODULE dll = LoadLibraryA(base + descriptor->Name);
        if (!dll)
            return false;
        auto *names = std::bit_cast<IMAGE_THUNK_DATA64 *>(
            base + descriptor->OriginalFirstThunk);
        auto *table =
            std::bit_cast<IMAGE_THUNK_DATA64 *>(base + descriptor->FirstThunk);
        for (; names->u1.AddressOfData; names++, table++) {
            void *address = nullptr;
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) {
                address = std::bit_cast<void *>(GetProcAddress(
                    dll, MAKEINTRESOURCEA(IMAGE_ORDINAL64(names->u1.Ordinal))));
            } else {
                auto *by_name = std::bit_cast<IMAGE_IMPORT_BY_NAME *>(
                    base + names->u1.AddressOfData);
                address =
                    std::bit_cast<void *>(GetProcAddress(dll, by_name->Name));
                for (const Patch &p : patches)
                    if (!strcmp(by_name->Name, p.name))
                        address = p.address;
            }
            if (!address)
                return false;
            DWORD old = 0;
            if (!VirtualProtect(&table->u1.Function, sizeof(ULONGLONG),
                                PAGE_READWRITE, &old))
                return false;
            table->u1.Function = std::bit_cast<ULONGLONG>(address);
            VirtualProtect(&table->u1.Function, sizeof(ULONGLONG), old, &old);
        }
    }
    return true;
}

/* a program that crashes ends its thread with the exception's code, as the process's exit status would be */
LONG WINAPI image_unhandled(EXCEPTION_POINTERS *exception)
{
    if (GetCurrentThreadId() != run.thread_id)
        return EXCEPTION_CONTINUE_SEARCH;
    test_end(exception->ExceptionRecord->ExceptionCode, false);
}

/* a stack overflow leaves a few kilobytes: the thread ends at once, before the program's own handlers use them */
LONG WINAPI image_overflow(EXCEPTION_POINTERS *exception)
{
    const EXCEPTION_RECORD *record = exception->ExceptionRecord;
    if (GetCurrentThreadId() != run.thread_id)
        return EXCEPTION_CONTINUE_SEARCH;
    bool overflow = record->ExceptionCode == EXCEPTION_STACK_OVERFLOW;
    /* (code that does not probe its frames reaches the unmapped pages below the guard: an access violation there) */
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        record->NumberParameters >= 2) {
        auto *tib = std::bit_cast<NT_TIB *>(NtCurrentTeb());
        auto address = static_cast<ULONG_PTR>(record->ExceptionInformation[1]);
        auto limit = std::bit_cast<ULONG_PTR>(tib->StackLimit);
        overflow = address < limit + 4096 && address + 0x100000 > limit;
    }
    if (overflow) {
        if (InterlockedCompareExchange(&run.finished, 1, 0) == 0) {
            run.code = record->ExceptionCode;
            SetEvent(run.done);
        }
        ExitThread(record->ExceptionCode);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

DWORD WINAPI image_thread(void *)
{
    int code = std::bit_cast<int (*)()>(run.entry)();
    test_end(static_cast<DWORD>(code), true);
}

} // namespace

ImageResult image_run(const char *path, int argc, char **argv, int timeout,
                      int *code)
{
    static bool installed = false;
    if (!installed) {
        installed = true;
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        SetUnhandledExceptionFilter(image_unhandled);
        AddVectoredExceptionHandler(1, image_overflow);
    }
    /* thread-local storage is the process loader's: an image that has some runs as a process */
    FILE *file = fopen(path, "rb");
    if (!file)
        return ImageResult::NotRun;
    std::array<char, 1024> header = {};
    size_t got = fread(header.data(), 1, header.size(), file);
    fclose(file);
    if (got < header.size())
        return ImageResult::NotRun;
    auto *header_dos = std::bit_cast<IMAGE_DOS_HEADER *>(header.data());
    if (header_dos->e_lfanew < 0 ||
        static_cast<size_t>(header_dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) >
            header.size())
        return ImageResult::NotRun;
    auto *header_nt = std::bit_cast<IMAGE_NT_HEADERS64 *>(header.data() +
                                                          header_dos->e_lfanew);
    if (header_nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS]
            .VirtualAddress)
        return ImageResult::NotRun;
    std::array<char, 4096> native = {};
    snprintf(native.data(), native.size(), "%s", path);
    for (char *c = native.data(); *c; c++)
        if (*c == '/')
            *c = '\\';
    HMODULE module = LoadLibraryExA(native.data(), nullptr, 0);
    if (!module)
        return ImageResult::NotRun;
    char *base = std::bit_cast<char *>(module);
    auto *dos = std::bit_cast<IMAGE_DOS_HEADER *>(base);
    auto *nt = std::bit_cast<IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    if (!imports_bind(base)) {
        FreeLibrary(module);
        return ImageResult::NotRun;
    }
    run.argc = argc;
    run.argv = argv;
    run.finished = 0;
    run.code = 0;
    run.entry = base + nt->OptionalHeader.AddressOfEntryPoint;
    run.done = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    handler_count = 0;
    HANDLE thread = CreateThread(
        nullptr, nt->OptionalHeader.SizeOfStackReserve, image_thread, nullptr,
        CREATE_SUSPENDED | STACK_SIZE_PARAM_IS_A_RESERVATION, &run.thread_id);
    if (!thread) {
        CloseHandle(run.done);
        FreeLibrary(module);
        return ImageResult::NotRun;
    }
    ResumeThread(thread);
    DWORD wait = timeout;
    if (!timeout)
        wait = INFINITE;
    DWORD waited = WaitForSingleObject(run.done, wait);
    ImageResult result = ImageResult::Exited;
    if (waited == WAIT_TIMEOUT) {
        TerminateThread(thread, 1);
        result = ImageResult::TimedOut;
    }
    *code = static_cast<int>(run.code);
    CloseHandle(thread);
    CloseHandle(run.done);
    /* (the image stays mapped: threads it started may still run its code) */
    return result;
}

} // namespace vtest_windows
