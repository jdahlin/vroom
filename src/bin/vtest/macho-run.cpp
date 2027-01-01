/* In-process loader for vlink's arm64 Mach-O executables (macho-run.h). */
#ifdef __APPLE__
#include "macho-run.h"
#include "common/bytes.h"
#include <algorithm>
#include <array>
#include <bit>
#include <dlfcn.h>
#include <fcntl.h>
#include <initializer_list>
#include <libkern/OSCacheControl.h>
#include <mach-o/fixup-chains.h>
#include <mach-o/loader.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace vtest_macho
{

namespace
{

constexpr uint32_t ChainedImportBytes = 4;

struct Mapped {
    uint8_t *file = nullptr;
    size_t size = 0;
};

bool file_map(const char *path, Mapped *m)
{
    int fd = open(path, O_RDONLY);
    struct stat st = {};
    if (fd < 0 || fstat(fd, &st) || st.st_size < 32) {
        if (fd >= 0)
            close(fd);
        return false;
    }
    m->size = static_cast<size_t>(st.st_size);
    void *p = mmap(nullptr, m->size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    m->file = p == MAP_FAILED ? nullptr : static_cast<uint8_t *>(p);
    return m->file != nullptr;
}

/* what a test that runs in this process does in place of the process's exit
   family: the handlers it registered run (last first), then the test ends by a
   jump back to run_in_process */
struct ExitHandler {
    void (*plain)();
    void (*with_argument)(void *);
    void *argument;
};
constexpr size_t exit_handler_limit = 4096;
std::array<ExitHandler, exit_handler_limit> exit_handlers;
size_t exit_handler_count;
sigjmp_buf test_exit;
volatile int test_exit_code;
volatile sig_atomic_t test_running;
pid_t test_process; /* the shard: a child that the test forked ends for good */

int vtest_atexit(void (*function)())
{
    if (exit_handler_count == exit_handler_limit)
        return -1;
    exit_handlers[exit_handler_count++] = {
        .plain = function, .with_argument = nullptr, .argument = nullptr};
    return 0;
}

int vtest_cxa_atexit(void (*function)(void *), void *argument, void *)
{
    if (exit_handler_count == exit_handler_limit)
        return -1;
    exit_handlers[exit_handler_count++] = {
        .plain = nullptr, .with_argument = function, .argument = argument};
    return 0;
}

[[noreturn]] void vtest_exit(int code)
{
    while (exit_handler_count) {
        const ExitHandler h = exit_handlers[--exit_handler_count];
        if (h.plain)
            h.plain();
        else
            h.with_argument(h.argument);
    }
    fflush(nullptr);
    if (getpid() != test_process)
        _exit(code);
    test_exit_code = code;
    siglongjmp(test_exit, 1);
}

struct Override {
    const char *name;
    void *address;
};
/* a function's address, as dlsym gives it */
template <class Function> void *function_address(Function *function)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): as dlsym returns one
    return reinterpret_cast<void *>(function);
}

const std::array<Override, 6> overrides = {{
    {.name = "atexit", .address = function_address(vtest_atexit)},
    {.name = "__cxa_atexit", .address = function_address(vtest_cxa_atexit)},
    {.name = "exit", .address = function_address(vtest_exit)},
    {.name = "_exit", .address = function_address(vtest_exit)},
    {.name = "_Exit", .address = function_address(vtest_exit)},
    {.name = "quick_exit", .address = function_address(vtest_exit)},
}};

void *symbol_resolve(const char *name, bool in_process)
{
    if (in_process)
        for (const Override &o : overrides)
            if (!strcmp(o.name, name))
                return o.address;
    return dlsym(RTLD_DEFAULT, name);
}

/* a mapped image: where it is, its entry and initialisers (run by the caller)
 */
struct Loaded {
    uint8_t *base = nullptr;
    size_t total = 0;
    uint8_t *image = nullptr;
    uint64_t entry = 0;
    std::array<void *, 64> initializers{};
    size_t initializer_count = 0;
};

using Entry = int(int, char **, char **, char **);

/* the code at address, called */
int entry_call(void *address, int argc, char **argv, char **envp, char **apple)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): mapped code
    return reinterpret_cast<Entry *>(address)(argc, argv, envp, apple);
}

/* map path and apply its fixups; the initialisers it has are collected, not
 * run.  in_process: exit and atexit are ours */
bool image_map(const char *path, bool in_process, Loaded *out)
{
    Mapped f{};
    if (!file_map(path, &f))
        return false;
    const auto *header = common::object_at<const mach_header_64>(f.file);
    if (header->magic != MH_MAGIC_64 || header->cputype != CPU_TYPE_ARM64 ||
        header->filetype != MH_EXECUTE)
        return false;

    uint64_t low = UINT64_MAX, high = 0, text_size = 0, entry = 0;
    const linkedit_data_command *fixups = nullptr;
    const uint8_t *lc = f.file + sizeof *header;
    for (uint32_t i = 0; i < header->ncmds; i++) {
        const auto *c = common::object_at<const load_command>(lc);
        if (c->cmdsize < 8 || lc + c->cmdsize > f.file + f.size)
            return false;
        if (c->cmd == LC_SEGMENT_64) {
            const auto *s = common::object_at<const segment_command_64>(lc);
            const auto *sec =
                common::object_at<const section_64>(lc + sizeof *s);
            for (uint32_t k = 0; k < s->nsects; k++) {
                uint32_t type = sec[k].flags & SECTION_TYPE;
                if (type == S_THREAD_LOCAL_REGULAR ||
                    type == S_THREAD_LOCAL_ZEROFILL ||
                    type == S_THREAD_LOCAL_VARIABLES ||
                    type == S_THREAD_LOCAL_VARIABLE_POINTERS ||
                    type == S_THREAD_LOCAL_INIT_FUNCTION_POINTERS)
                    return false; /* (thread-local storage is dyld's: exec it) */
            }
            if (strcmp(s->segname, SEG_PAGEZERO) && s->vmsize) {
                low = std::min<uint64_t>(low, s->vmaddr);
                high = std::max<uint64_t>(high, s->vmaddr + s->vmsize);
                if (!strcmp(s->segname, SEG_TEXT))
                    text_size = s->vmsize;
                if (s->fileoff + s->filesize > f.size)
                    return false;
            }
        } else if (c->cmd == LC_MAIN) {
            entry = common::object_at<const entry_point_command>(lc)->entryoff;
        } else if (c->cmd == LC_DYLD_CHAINED_FIXUPS) {
            fixups = common::object_at<const linkedit_data_command>(lc);
        } else if (c->cmd == LC_DYLD_INFO || c->cmd == LC_DYLD_INFO_ONLY ||
                   c->cmd == LC_UNIXTHREAD) {
            return false; /* (not what vlink writes) */
        }
        lc += c->cmdsize;
    }
    if (low == UINT64_MAX || !entry || !fixups || !text_size ||
        fixups->dataoff + fixups->datasize > f.size)
        return false;

    /* the imports first: nothing is mapped yet when one is missing.  A program
     that unwinds is exec'd: dyld tells the unwinder where an image's tables are
   */
    const auto *fh = common::object_at<const dyld_chained_fixups_header>(
        f.file + fixups->dataoff);
    if (fh->imports_format != DYLD_CHAINED_IMPORT ||
        fh->imports_offset + fh->imports_count * ChainedImportBytes >
            fixups->datasize)
        return false;
    const auto *imports = common::object_at<const dyld_chained_import>(
        common::object_at<const uint8_t>(fh) + fh->imports_offset);
    const char *names = common::object_at<const char>(fh) + fh->symbols_offset;
    void **resolved =
        static_cast<void **>(calloc(fh->imports_count + 1, sizeof(void *)));
    for (uint32_t i = 0; i < fh->imports_count; i++) {
        const char *name = names + imports[i].name_offset;
        if (*name == '_')
            name++;
        if (strstr(name, "_personality_v0") || !strcmp(name, "__cxa_throw") ||
            !strncmp(name, "_Unwind_", 8)) {
            free(resolved);
            return false;
        }
        resolved[i] = symbol_resolve(name, in_process);
        if (!resolved[i] && !imports[i].weak_import) {
            free(resolved);
            return false;
        }
    }

    auto total = static_cast<size_t>(high - low);
    auto *base = static_cast<uint8_t *>(
        mmap(nullptr, total, PROT_READ | PROT_WRITE | PROT_EXEC,
             MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0));
    if (base == MAP_FAILED) {
        free(resolved);
        return false;
    }
    if (total > text_size &&
        mmap(base + text_size, total - text_size, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == MAP_FAILED) {
        free(resolved);
        return false;
    }
    pthread_jit_write_protect_np(0);
    lc = f.file + sizeof *header;
    uint64_t text_address = 0;
    for (uint32_t i = 0; i < header->ncmds; i++) {
        const auto *c = common::object_at<const load_command>(lc);
        if (c->cmd == LC_SEGMENT_64) {
            const auto *s = common::object_at<const segment_command_64>(lc);
            if (strcmp(s->segname, SEG_PAGEZERO) && s->vmsize) {
                memcpy(base + (s->vmaddr - low), f.file + s->fileoff,
                       s->filesize);
                if (!strcmp(s->segname, SEG_TEXT))
                    text_address = s->vmaddr;
            }
        }
        lc += c->cmdsize;
    }
    uint8_t *image =
        base + (text_address - low); /* the mach header, as dyld's slid base */

    /* the chains: a rebase adds the image base, a bind is the import's address */
    const auto *starts = common::object_at<const dyld_chained_starts_in_image>(
        common::object_at<const uint8_t>(fh) + fh->starts_offset);
    bool ok = true;
    for (uint32_t i = 0; ok && i < starts->seg_count; i++) {
        if (!starts->seg_info_offset[i])
            continue;
        const auto *seg =
            common::object_at<const dyld_chained_starts_in_segment>(
                common::object_at<const uint8_t>(starts) +
                starts->seg_info_offset[i]);
        if (seg->pointer_format != DYLD_CHAINED_PTR_64_OFFSET) {
            ok = false;
            break;
        }
        for (uint32_t page = 0; page < seg->page_count; page++) {
            uint16_t start = seg->page_start[page];
            if (start == DYLD_CHAINED_PTR_START_NONE)
                continue;
            auto *slot = common::object_at<uint64_t>(
                image + seg->segment_offset +
                static_cast<uint64_t>(page) * seg->page_size + start);
            for (;;) {
                uint64_t v = *slot, next = (v >> 51) & 0xfff;
                if (v >> 63) {
                    uint32_t ordinal = v & 0xffffff;
                    if (ordinal >= fh->imports_count) {
                        ok = false;
                        break;
                    }
                    *slot = std::bit_cast<uint64_t>(resolved[ordinal]) +
                            ((v >> 24) & 0xff);
                } else {
                    *slot = std::bit_cast<uint64_t>(image) +
                            (v & 0xfffffffffull) + (((v >> 36) & 0xff) << 56);
                }
                if (!next)
                    break;
                slot = common::object_at<uint64_t>(
                    common::object_at<uint8_t>(slot) + next * 4);
            }
        }
    }
    free(resolved);
    pthread_jit_write_protect_np(1);
    if (!ok)
        return false; /* (the mapping is left: the caller execs, in a child that is
                     going away) */
    sys_icache_invalidate(base, text_size);

    out->base = base;
    out->total = total;
    out->image = image;
    out->entry = entry;
    /* initialisers: __mod_init_func pointers and __init_offsets */
    lc = f.file + sizeof *header;
    for (uint32_t i = 0; i < header->ncmds; i++) {
        const auto *c = common::object_at<const load_command>(lc);
        if (c->cmd == LC_SEGMENT_64) {
            const auto *s = common::object_at<const segment_command_64>(lc);
            const auto *sec =
                common::object_at<const section_64>(lc + sizeof *s);
            for (uint32_t k = 0; k < s->nsects; k++) {
                uint32_t type = sec[k].flags & SECTION_TYPE;
                uint8_t *where = base + (sec[k].addr - low);
                if (type == S_MOD_INIT_FUNC_POINTERS) {
                    for (uint64_t n = 0;
                         n < sec[k].size / 8 && out->initializer_count < 64;
                         n++)
                        out->initializers[out->initializer_count++] =
                            common::object_at<void *>(where)[n];
                } else if (type == S_INIT_FUNC_OFFSETS) {
                    for (uint64_t n = 0;
                         n < sec[k].size / 4 && out->initializer_count < 64;
                         n++)
                        out->initializers[out->initializer_count++] =
                            image + common::object_at<uint32_t>(where)[n];
                }
            }
        }
        lc += c->cmdsize;
    }
    return true;
}

/* a test may close or reopen a standard stream (freopen of stdout to a file,
   then fclose): the next test, in this process, would print to a closed stream.
   A closed stream is opened again on its descriptor (append: nothing is
   truncated) and the stream's descriptor number put back. */
void stdio_repair(FILE *f, int fd, const char *mode)
{
    if (fileno(f) == fd) {
        clearerr(f);
        return;
    }
    if (freopen(fd == 0 ? "/dev/stdin"
                        : (fd == 1 ? "/dev/stdout" : "/dev/stderr"),
                mode, f)) {
        int n = fileno(f);
        if (n != fd && n >= 0) {
            dup2(n, fd);
            close(n);
            f->_file = static_cast<short>(fd);
        }
    }
}

[[noreturn]] void signal_handler(int sig)
{
    if (!test_running)
        _exit(128 + sig);
    if (getpid() != test_process) {
        signal(sig, SIG_DFL);
        raise(sig);
        _exit(128 + sig);
    }
    siglongjmp(test_exit, 1000 + sig);
}

void signals_install()
{
    static bool done;
    if (done)
        return;
    done = true;
    static std::array<char, 1 << 16> stack;
    stack_t ss = {};
    ss.ss_sp = stack.data();
    ss.ss_size = sizeof stack;
    sigaltstack(&ss, nullptr);
    struct sigaction sa = {};
    sa.sa_handler = signal_handler;
    sa.sa_flags = SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    for (int sig :
         {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGALRM, SIGTRAP, SIGPIPE})
        sigaction(sig, &sa, nullptr);
}

} // namespace

bool image_run(const char *path, char **argv, char **envp)
{
    Loaded l{};
    if (!image_map(path, false, &l))
        return false;
    int argc = 0;
    while (argv[argc])
        argc++;
    std::array<char *, 2> apple = {argv[0], nullptr};
    for (size_t k = 0; k < l.initializer_count; k++)
        entry_call(l.initializers[k], argc, argv, envp, apple.data());
    exit(entry_call(l.image + l.entry, argc, argv, envp, apple.data()));
}

Outcome run_in_process(const char *path, char **argv, char **envp,
                       const char *out_path, const char *err_path,
                       const char *stdin_path, int timeout_milliseconds,
                       int *code)
{
    Loaded l{};
    if (!image_map(path, true, &l))
        return Outcome::NotLoaded;
    signals_install();
    int argc = 0;
    while (argv[argc])
        argc++;
    std::array<char *, 2> apple = {argv[0], nullptr};
    fflush(nullptr);
    int out = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int err = open(err_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int saved0 = dup(0), saved1 = dup(1), saved2 = dup(2);
    if (stdin_path) {
        int in = open(stdin_path, O_RDONLY);
        if (in >= 0) {
            dup2(in, 0);
            close(in);
        }
    }
    dup2(out, 1);
    dup2(err, 2);
    close(out);
    close(err);
    itimerval timer = {};
    timer.it_value.tv_sec = timeout_milliseconds / 1000;
    timer.it_value.tv_usec = (timeout_milliseconds % 1000) * 1000;
    int jumped = sigsetjmp(test_exit, 1);
    if (!jumped) {
        test_process = getpid();
        test_running = 1;
        exit_handler_count = 0;
        setitimer(ITIMER_REAL, &timer, nullptr);
        for (size_t k = 0; k < l.initializer_count; k++)
            entry_call(l.initializers[k], argc, argv, envp, apple.data());
        int result =
            entry_call(l.image + l.entry, argc, argv, envp, apple.data());
        vtest_exit(result);
    }
    itimerval stop = {};
    setitimer(ITIMER_REAL, &stop,
              nullptr); /* (before the flag: a late alarm must still unwind) */
    test_running = 0;
    fflush(nullptr);
    dup2(saved0, 0);
    dup2(saved1, 1);
    dup2(saved2, 2);
    stdio_repair(stdin, 0, "r");
    stdio_repair(stdout, 1, "a");
    stdio_repair(stderr, 2, "a");
    close(saved0);
    close(saved1);
    close(saved2);
    munmap(l.base, l.total);
    if (jumped == 1) {
        *code = test_exit_code & 255;
        return Outcome::Exited;
    }
    if (jumped == 1000 + SIGALRM) {
        *code = 0;
        return Outcome::TimedOut;
    }
    *code = jumped - 1000;
    return Outcome::Signalled;
}

} // namespace vtest_macho
#endif
