/*
 * vtest: compile, link and run thousands of tests, two processes in all (x86-64 Linux host).
 *
 *   vtest build MANIFEST -d OUTDIR [-j N] [--link FILE]...
 *   vtest run -d OUTDIR [--timeout MS] [ID...]
 *
 * The stages are separate processes so that a test can be debugged alone
 * (gdb --args vtest run -d OUTDIR ID) and a crash in one cannot take the
 * compiler down.
 * MANIFEST has one test per line: ID, the working directory and the compiler's
 * arguments, separated by \x1f.  ID names the files in OUTDIR, so it has no '/'.
 *
 *   compile  driver::job_run on the pool (-c -o OUTDIR/ID.o), diagnostics in ID.err
 *   link     ld::ld_main (vlink in this process) as -pie: the object, every --link
 *            FILE (runtime objects, libc.so.6, libm.so.6), into OUTDIR/ID.exe
 *   run      (`vtest run`, every test that built or the IDs named) the image is mapped and relocated here (no ld.so, no exec): symbols
 *            it needs come from this process's libc (dlsym), exit and _Exit end
 *            the test, a signal or the timeout ends it too (siglongjmp), fd 1 and
 *            2 are ID.out and ID.runerr while it runs.  One test at a time.
 *
 * OUTDIR/build.tsv (build) and results.tsv (run, every test of build.tsv): ID,
 * status, code per line.  Status: built, compile, link, load (code 1), ok
 * (code: the exit status), signal (code: the signal), timeout.
 */
#include <array>
#include <atomic>
#include <bit>
#include <stddef.h>
#include "driver/driver.h"
#include "ld/ld.h"
#include "port/fd.h"
#include "port/resources.h"
#include "port/task.h"
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace
{

/* a pointer into a mapped or read file as the structure that is there */
template <class T> T *at(void *p)
{
    return static_cast<T *>(p);
}

struct Test {
    char *id;
    char *cwd;
    char **argv; /* the compiler's arguments, argv[0] "vpp" */
    int argc;
    const char *status; /* see the file comment */
    int code;
};

Test *tests;
int test_count;
const char *out_directory;
char **link_inputs;
int link_input_count;

void test_path(char *buffer, size_t size, const Test *t, const char *suffix)
{
    snprintf(buffer, size, "%s/%s%s", out_directory, t->id, suffix);
}

const char *status_text(const Test *t)
{
    if (t->status)
        return t->status;
    return "?";
}

/* compile and link one test: the pool's item */
void test_build(void *arg, size_t k)
{
    Test *t = &tests[k];
    std::array<char, 4096> object{}, image{}, errfile{};
    (void)arg;

    test_path(object.data(), object.size(), t, ".o");
    test_path(image.data(), image.size(), t, ".exe");
    test_path(errfile.data(), errfile.size(), t, ".err");
    int errfd = open(errfile.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int devnull = open("/dev/null", O_WRONLY);
    char **av = static_cast<char **>(
        calloc(static_cast<size_t>(t->argc) + 6, sizeof(char *)));
    int n = 0;
    for (int i = 0; i < t->argc; i++)
        av[n++] = t->argv[i];
    av[n++] = const_cast<char *>("-c");
    av[n++] = const_cast<char *>("-o");
    av[n++] = object.data();
    av[n] = nullptr;
    driver::Environment e = {.cwd = t->cwd, .outfd = devnull, .errfd = errfd};
    int status = driver::job_run(n, av, &e);
    free(av);
    if (status) {
        t->status = "compile";
        t->code = status;
        close(errfd);
        close(devnull);
        return;
    }
    char **lv = static_cast<char **>(
        calloc(static_cast<size_t>(link_input_count) + 6, sizeof(char *)));
    n = 0;
    lv[n++] = const_cast<char *>("vlink");
    lv[n++] = const_cast<char *>("-pie");
    lv[n++] = const_cast<char *>("-o");
    lv[n++] = image.data();
    lv[n++] = object.data();
    for (int i = 0; i < link_input_count; i++)
        lv[n++] = link_inputs[i];
    lv[n] = nullptr;
    port::Directory dir(out_directory);
    FILE *err = fdopen(errfd, "a");
    if (!dir || !err) {
        status = 1;
    } else {
        status = ld::ld_main(n, lv, dir.dir(), err);
    }
    if (err)
        fclose(err);
    free(lv);
    close(devnull);
    if (status) {
        t->status = "link";
        t->code = status;
        return;
    }
    t->status = "built";
}

/* ---- the loader ---- */

using MainFunction = int (*)(int, char **, char **);

struct Image {
    char *base;
    size_t size;
    MainFunction main_function;
};

sigjmp_buf test_exit;
volatile sig_atomic_t test_running;
volatile int test_exit_code;

[[noreturn]] void test_end(int code)
{
    fflush(nullptr);
    test_exit_code = code;
    siglongjmp(test_exit, 1);
}

/* what the test's exit family does in place of the process's */
[[noreturn]] void vtest_exit(int code)
{
    test_end(code);
}

struct Override {
    const char *name;
    void *address;
};

const std::array<Override, 4> overrides = {{
    {.name = "exit", .address = std::bit_cast<void *>(&vtest_exit)},
    {.name = "_exit", .address = std::bit_cast<void *>(&vtest_exit)},
    {.name = "_Exit", .address = std::bit_cast<void *>(&vtest_exit)},
    {.name = "quick_exit", .address = std::bit_cast<void *>(&vtest_exit)},
}};

void *symbol_resolve(const char *name)
{
    for (const Override &o : overrides)
        if (!strcmp(o.name, name))
            return o.address;
    return dlsym(RTLD_DEFAULT, name);
}

bool image_load(const char *path, Image *img, char *why, size_t why_size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(why, why_size, "cannot open %s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *file = static_cast<char *>(malloc(static_cast<size_t>(length)));
    if (fread(file, 1, static_cast<size_t>(length), f) !=
        static_cast<size_t>(length)) {
        fclose(f);
        free(file);
        snprintf(why, why_size, "cannot read %s", path);
        return false;
    }
    fclose(f);
    auto *eh = at<Elf64_Ehdr>(file);
    auto *ph = at<Elf64_Phdr>(file + eh->e_phoff);
    uint64_t high = 0;
    for (int i = 0; i < eh->e_phnum; i++)
        if (ph[i].p_type == PT_LOAD && ph[i].p_vaddr + ph[i].p_memsz > high)
            high = ph[i].p_vaddr + ph[i].p_memsz;
    size_t size = (high + 4095) & ~size_t{4095};
    void *base = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        free(file);
        snprintf(why, why_size, "mmap failed");
        return false;
    }
    img->base = static_cast<char *>(base);
    img->size = size;
    const Elf64_Dyn *dynamic = nullptr;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_LOAD)
            memcpy(img->base + ph[i].p_vaddr, file + ph[i].p_offset,
                   ph[i].p_filesz);
        if (ph[i].p_type == PT_DYNAMIC)
            dynamic = at<Elf64_Dyn>(img->base + ph[i].p_vaddr);
    }
    const Elf64_Rela *rela = nullptr, *jmprel = nullptr;
    size_t rela_size = 0, jmprel_size = 0, init_count = 0;
    const Elf64_Sym *symtab = nullptr;
    const char *strtab = nullptr;
    const uint64_t *init_array = nullptr;
    for (const Elf64_Dyn *d = dynamic; d && d->d_tag != DT_NULL; d++) {
        char *p = img->base + d->d_un.d_ptr;
        switch (d->d_tag) {
        case DT_RELA:
            rela = at<Elf64_Rela>(p);
            break;
        case DT_RELASZ:
            rela_size = d->d_un.d_val;
            break;
        case DT_JMPREL:
            jmprel = at<Elf64_Rela>(p);
            break;
        case DT_PLTRELSZ:
            jmprel_size = d->d_un.d_val;
            break;
        case DT_SYMTAB:
            symtab = at<Elf64_Sym>(p);
            break;
        case DT_STRTAB:
            strtab = p;
            break;
        case DT_INIT_ARRAY:
            init_array = at<uint64_t>(p);
            break;
        case DT_INIT_ARRAYSZ:
            init_count = d->d_un.d_val / 8;
            break;
        default:
            break;
        }
    }
    const std::array<const Elf64_Rela *, 2> tables = {rela, jmprel};
    const std::array<size_t, 2> sizes = {rela_size, jmprel_size};
    for (size_t t = 0; t < 2; t++) {
        for (size_t i = 0; tables[t] && i < sizes[t] / sizeof(Elf64_Rela);
             i++) {
            const Elf64_Rela *r = &tables[t][i];
            auto *where = at<uint64_t>(img->base + r->r_offset);
            uint32_t type = ELF64_R_TYPE(r->r_info);
            if (type == R_X86_64_RELATIVE) {
                *where = std::bit_cast<uint64_t>(img->base) +
                         static_cast<uint64_t>(r->r_addend);
                continue;
            }
            if (type != R_X86_64_GLOB_DAT && type != R_X86_64_JUMP_SLOT &&
                type != R_X86_64_64) {
                snprintf(why, why_size, "unsupported relocation type %u", type);
                munmap(img->base, size);
                free(file);
                return false;
            }
            const Elf64_Sym *s = &symtab[ELF64_R_SYM(r->r_info)];
            void *address = nullptr;
            if (s->st_shndx != SHN_UNDEF) {
                address = img->base + s->st_value;
            } else {
                address = symbol_resolve(strtab + s->st_name);
            }
            if (!address && ELF64_ST_BIND(s->st_info) != STB_WEAK) {
                snprintf(why, why_size, "undefined symbol %s",
                         strtab + s->st_name);
                munmap(img->base, size);
                free(file);
                return false;
            }
            *where = std::bit_cast<uint64_t>(address);
            if (type == R_X86_64_64)
                *where += static_cast<uint64_t>(r->r_addend);
        }
    }
    /* main, from the file's symbol table */
    img->main_function = nullptr;
    auto *sh = at<Elf64_Shdr>(file + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB)
            continue;
        auto *syms = at<Elf64_Sym>(file + sh[i].sh_offset);
        const char *names = file + sh[sh[i].sh_link].sh_offset;
        for (size_t k = 0; k < sh[i].sh_size / sizeof(Elf64_Sym); k++)
            if (syms[k].st_shndx != SHN_UNDEF &&
                !strcmp(names + syms[k].st_name, "main"))
                img->main_function =
                    std::bit_cast<MainFunction>(img->base + syms[k].st_value);
    }
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD)
            continue;
        int prot = 0;
        if (ph[i].p_flags & PF_R)
            prot |= PROT_READ;
        if (ph[i].p_flags & PF_W)
            prot |= PROT_WRITE;
        if (ph[i].p_flags & PF_X)
            prot |= PROT_EXEC;
        uint64_t start = ph[i].p_vaddr & ~uint64_t{4095};
        uint64_t end = (ph[i].p_vaddr + ph[i].p_memsz + 4095) & ~uint64_t{4095};
        mprotect(img->base + start, end - start, prot);
    }
    free(file);
    if (!img->main_function) {
        snprintf(why, why_size, "no main");
        munmap(img->base, size);
        return false;
    }
    std::array<char *, 2> argv = {const_cast<char *>("test"), nullptr};
    for (size_t i = 0; i < init_count; i++)
        std::bit_cast<MainFunction>(init_array[i])(1, argv.data(), environ);
    return true;
}

[[noreturn]] void signal_handler(int sig)
{
    if (!test_running)
        _exit(128 + sig);
    siglongjmp(test_exit, 1000 + sig);
}

void signals_install()
{
    static std::array<char, 1 << 16> stack;
    stack_t ss = {
        .ss_sp = stack.data(), .ss_flags = 0, .ss_size = stack.size()};
    sigaltstack(&ss, nullptr);
    struct sigaction sa = {.sa_handler = signal_handler,
                           .sa_flags = SA_ONSTACK | SA_NODEFER};
    sigemptyset(&sa.sa_mask);
    const std::array<int, 8> signals = {SIGSEGV, SIGBUS,  SIGFPE,  SIGILL,
                                        SIGABRT, SIGALRM, SIGTRAP, SIGPIPE};
    for (int s : signals)
        sigaction(s, &sa, nullptr);
}

int timeout_milliseconds = 20000;

void test_run(Test *t)
{
    std::array<char, 4096> path{}, outfile{}, errfile{};
    std::array<char, 256> why{};
    Image img{};
    test_path(path.data(), path.size(), t, ".exe");
    if (!image_load(path.data(), &img, why.data(), why.size())) {
        test_path(errfile.data(), errfile.size(), t, ".err");
        FILE *f = fopen(errfile.data(), "a");
        if (f) {
            fprintf(f, "vtest: load: %s\n", why.data());
            fclose(f);
        }
        t->status = "load";
        t->code = 1;
        return;
    }
    test_path(outfile.data(), outfile.size(), t, ".out");
    test_path(errfile.data(), errfile.size(), t, ".runerr");
    int out = open(outfile.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int rerr = open(errfile.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    fflush(nullptr);
    int saved1 = dup(1), saved2 = dup(2);
    dup2(out, 1);
    dup2(rerr, 2);
    close(out);
    close(rerr);
    itimerval timer = {
        .it_interval = {},
        .it_value = {.tv_sec = timeout_milliseconds / 1000,
                     .tv_usec = (timeout_milliseconds % 1000) * 1000}};
    std::array<char *, 2> argv = {const_cast<char *>("test"), nullptr};
    int jumped = sigsetjmp(test_exit, 1);
    if (!jumped) {
        test_running = 1;
        setitimer(ITIMER_REAL, &timer, nullptr);
        int code = img.main_function(1, argv.data(), environ);
        test_end(code);
    }
    test_running = 0;
    itimerval stop = {.it_interval = {}, .it_value = {}};
    setitimer(ITIMER_REAL, &stop, nullptr);
    fflush(nullptr);
    dup2(saved1, 1);
    dup2(saved2, 2);
    close(saved1);
    close(saved2);
    if (jumped == 1) {
        t->status = "ok";
        t->code = test_exit_code & 255;
    } else if (jumped == 1000 + SIGALRM) {
        t->status = "timeout";
        t->code = 0;
    } else {
        t->status = "signal";
        t->code = jumped - 1000;
    }
    munmap(img.base, img.size);
}

void results_write(const char *name)
{
    std::array<char, 4096> path{};
    snprintf(path.data(), path.size(), "%s/%s", out_directory, name);
    FILE *f = fopen(path.data(), "w");
    if (!f) {
        perror(path.data());
        exit(2);
    }
    for (int i = 0; i < test_count; i++)
        fprintf(f, "%s\t%s\t%d\n", tests[i].id, status_text(&tests[i]),
                tests[i].code);
    fclose(f);
}

char *file_read(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text =
        static_cast<char *>(calloc(static_cast<size_t>(length) + 1, 1));
    if (fread(text, 1, static_cast<size_t>(length), f) !=
        static_cast<size_t>(length))
        exit(2);
    fclose(f);
    return text;
}

int build_main(const char *manifest, int nthr)
{
    char *text = file_read(manifest);
    for (char *c = text; *c; c++)
        test_count += *c == '\n';
    tests = static_cast<Test *>(
        calloc(static_cast<size_t>(test_count), sizeof(Test)));
    test_count = 0;
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        if (!end)
            break;
        *end = 0;
        int fields = 1;
        for (char *c = line; *c; c++)
            fields += *c == 0x1f;
        Test *t = &tests[test_count++];
        t->argv = static_cast<char **>(
            calloc(static_cast<size_t>(fields) + 1, sizeof(char *)));
        t->id = strsep(&line, "\x1f");
        t->cwd = strsep(&line, "\x1f");
        t->argv[t->argc++] = const_cast<char *>("vpp");
        while (line)
            t->argv[t->argc++] = strsep(&line, "\x1f");
        line = end + 1;
    }
    port::task_budget_set(nthr);
    port::task_parallel_for(static_cast<size_t>(test_count), nthr, test_build,
                            nullptr, 0);
    results_write("build.tsv");
    return 0;
}

/* the tests build.tsv lists (those named in only, when there are any) are run */
int run_main(char **only, int only_count)
{
    std::array<char, 4096> path{};
    snprintf(path.data(), path.size(), "%s/build.tsv", out_directory);
    char *text = file_read(path.data());
    for (char *c = text; *c; c++)
        test_count += *c == '\n';
    tests = static_cast<Test *>(
        calloc(static_cast<size_t>(test_count), sizeof(Test)));
    test_count = 0;
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        if (!end)
            break;
        *end = 0;
        Test *t = &tests[test_count++];
        t->id = strsep(&line, "\t");
        t->status = strsep(&line, "\t");
        t->code = atoi(line);
        line = end + 1;
    }
    signals_install();
    int devnull = open("/dev/null", O_RDONLY);
    dup2(devnull, 0);
    close(devnull);
    for (int i = 0; i < test_count; i++) {
        bool wanted = only_count == 0;
        for (int k = 0; k < only_count; k++)
            if (!strcmp(only[k], tests[i].id))
                wanted = true;
        if (wanted && !strcmp(tests[i].status, "built"))
            test_run(&tests[i]);
    }
    results_write("results.tsv");
    fflush(nullptr);
    _exit(0); /* the tests' atexit handlers point into images that are gone */
}

} // namespace

int main(int argc, char **argv)
{
    const char *manifest = nullptr;
    int nthr = port::task_jobs_from_environment(6);
    int only_count = 0;
    char **only =
        static_cast<char **>(calloc(static_cast<size_t>(argc), sizeof(char *)));
    bool build = argc > 1 && !strcmp(argv[1], "build");

    port::stack_limit_raise(16u << 20);
    link_inputs =
        static_cast<char **>(calloc(static_cast<size_t>(argc), sizeof(char *)));
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc)
            out_directory = argv[++i];
        else if (!strcmp(argv[i], "-j") && i + 1 < argc)
            nthr = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--link") && i + 1 < argc)
            link_inputs[link_input_count++] = argv[++i];
        else if (!strcmp(argv[i], "--timeout") && i + 1 < argc)
            timeout_milliseconds = atoi(argv[++i]);
        else if (build)
            manifest = argv[i];
        else
            only[only_count++] = argv[i];
    }
    bool run = argc > 1 && !strcmp(argv[1], "run");
    if ((!build && !run) || !out_directory || (build && !manifest)) {
        fprintf(
            stderr,
            "usage: vtest build MANIFEST -d OUTDIR [-j N] [--link FILE]...\n"
            "       vtest run -d OUTDIR [--timeout MS] [ID...]\n");
        return 2;
    }
    mkdir(out_directory, 0777);
    out_directory = realpath(
        out_directory, nullptr); /* (the link resolves paths against it) */
    if (!out_directory) {
        perror("vtest: -d");
        return 2;
    }
    if (build)
        return build_main(manifest, nthr);
    return run_main(only, only_count);
}
