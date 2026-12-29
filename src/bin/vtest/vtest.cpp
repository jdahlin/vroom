/*
 * vtest: compile, link and run thousands of tests, two processes in all (x86-64 Linux host).
 *
 *   vtest build MANIFEST -d OUTDIR [-j N] [--link FILE]...
 *   vtest run -d OUTDIR [--timeout MS] [ID...]
 *
 * `run` exits 3 when a test left stdout or stderr unusable (freopen, fclose); it
 * has saved its results, and running it again goes on with the tests not yet run.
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
 *            --msvc: the objects are x86_64-pc-windows-msvc's (the test's own
 *            arguments carry --target=...); the link is vlink's link.exe mode,
 *            `vlink /nologo /OUT:ID.exe /SUBSYSTEM:CONSOLE OBJECT --link ...`
 *            (--link takes libraries and options such as /LIBPATH:DIR), in
 *            this process too.  The images are for a Windows host to run.
 *   run      (`vtest run`, every test that built or the IDs named) the image is mapped and relocated here (no ld.so, no exec): symbols
 *            it needs come from this process's libc (dlsym), exit and _Exit end
 *            the test, a signal or the timeout ends it too (siglongjmp), fd 1 and
 *            2 are ID.out and ID.runerr while it runs.  One test at a time.
 *
 * OUTDIR/build.tsv (build) and results.tsv (run, every test of build.tsv): ID,
 * status, code per line.  Status: built, unsupported (TLS, constructor priorities: built the usual way), compile, link, load (code 1), ok
 * (code: the exit status), signal (code: the signal), timeout.
 */
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <stddef.h>
#include "driver/driver.h"
#include "ld/ld.h"
#include "port/job-regions.h"
#include "port/fault.h"
#include "port/fd.h"
#include "port/resources.h"
#include "port/task.h"
#include "port/clock.h"
#include "port/process.h"
#include "macho-run.h"
#include "msvc-run.h"
#ifdef _WIN32
#include "image-windows.h"
#endif
#include "source-check.h"
#include "suite.h"
#include "cli.h"
#include "option.h"
#include "driver/link-time.h"
#include "fpu-state.h"
#include "named-run.h"
#include "test-list.h"
#include "run-record.h"
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
/* (ELF images are loaded and run in this process; Windows and macOS images are handled apart) */
#include <signal.h>
#ifndef _WIN32
#include <sys/wait.h>
#include <sys/time.h>
#include <unistd.h>
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
#include <dlfcn.h>
#include <elf.h>
#include <setjmp.h>
#include <sys/mman.h>
#endif
#ifdef __APPLE__
#include "macho-run.h"
#include <spawn.h>
extern char **environ;
#endif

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
    char **argv; /* the compiler's arguments, argv[0] "v++" */
    int argc;
    const char *status; /* see the file comment */
    int code;
    double milliseconds; /* compile and link */
};

Test *tests;
int test_count;
const char *out_directory;
std::atomic<long long> compile_nanoseconds, link_nanoseconds, scan_nanoseconds;
int shared_devnull = -1;

struct SharedObject {
    char **argv;
    int argc;
    std::array<char, 4096> object_path;
    bool ok;
};
constexpr int max_shared_objects = 16;
std::array<SharedObject, max_shared_objects> shared_objects;
int shared_object_count;

bool argv_equal(char **a, int an, char **b, int bn)
{
    if (an != bn)
        return false;
    for (int i = 0; i < an; i++)
        if (strcmp(a[i], b[i]))
            return false;
    return true;
}

const char *shared_object_find(char **argv, int argc)
{
    for (int i = 0; i < shared_object_count; i++) {
        if (shared_objects[static_cast<size_t>(i)].ok &&
            argv_equal(shared_objects[static_cast<size_t>(i)].argv,
                       shared_objects[static_cast<size_t>(i)].argc, argv, argc))
            return shared_objects[static_cast<size_t>(i)].object_path.data();
    }
    return nullptr;
}

const char *build_results_name =
    "build.tsv"; /* build --results NAME: a case built alone writes its own file */

void shared_objects_precompile()
{
    shared_object_count = 0;
    for (int ti = 0;
         ti < test_count && shared_object_count < max_shared_objects; ti++) {
        Test *t = &tests[ti];
        for (int first = 0; first < t->argc;) {
            int last = first;
            while (last < t->argc && strcmp(t->argv[last], "--and"))
                last++;
            if (first > 0 && last > first &&
                strstr(t->argv[last - 1], "/src/test/rt/")) {
                int len = last - first;
                bool exists = false;
                for (int s = 0; s < shared_object_count; s++)
                    if (argv_equal(shared_objects[static_cast<size_t>(s)].argv,
                                   shared_objects[static_cast<size_t>(s)].argc,
                                   t->argv + first, len))
                        exists = true;
                if (!exists && shared_object_count < max_shared_objects) {
                    SharedObject &so = shared_objects[static_cast<size_t>(
                        shared_object_count)];
                    so.argv = t->argv + first;
                    so.argc = len;
                    snprintf(so.object_path.data(), so.object_path.size(),
                             "%s/_rt_%d.o", out_directory, shared_object_count);
                    if (strcmp(build_results_name, "build.tsv")) {
                        /* a case built alone: other such processes build theirs beside it, so the object is this one's */
                        snprintf(so.object_path.data(), so.object_path.size(),
                                 "%s/_rt_%d.%d.o", out_directory,
                                 shared_object_count,
                                 static_cast<int>(getpid()));
                    }
                    char **av = static_cast<char **>(
                        calloc(static_cast<size_t>(len) + 6, sizeof(char *)));
                    int n = 0;
                    av[n++] = t->argv[0];
                    for (int k = 0; k < len; k++)
                        av[n++] = so.argv[k];
                    av[n++] = const_cast<char *>("-c");
                    av[n++] = const_cast<char *>("-o");
                    av[n++] = so.object_path.data();
                    av[n] = nullptr;
                    driver::Environment e = {.cwd = t->cwd,
                                             .outfd = shared_devnull,
                                             .errfd = shared_devnull,
                                             .direct_output = true};
                    so.ok = driver::job_run(n, av, &e) == 0;
                    free(av);
                    shared_object_count++;
                }
            }
            first = last + 1;
        }
    }
}

long long clock_nanoseconds()
{
    return static_cast<long long>(port::clock_seconds() * 1e9);
}

int timeout_milliseconds = 20000;
[[maybe_unused]] char **saved_argv; /* for run_main's exec of itself */
#ifdef _WIN32
bool worker_mode = false; /* a run under supervise(): it journals each test */
#endif
[[maybe_unused]] bool link_pie;
int shard_index,
    shard_count =
        1; /* run: only the tests whose position in build.tsv is index (mod count) */
bool
    link_msvc; /* --msvc: COFF objects linked as link.exe would (vlink's /OUT: mode), built only */
bool
    native_all; /* --native-all: every program is linked for the system's loader (an arm64 target) */
const char *dynamic_linker = "/lib64/ld-linux-x86-64.so.2";
/* --wasm wasm32|wasm64: the programs are WebAssembly modules (suite.h: Host::wasm_bits), linked with wasm-ld's
   command line (`-m wasm32`, the --exe-pre options and start-up objects, the objects, the --link archives) and
   run by node, a shard's modules in one process of src/test/rt/wasm-run.mjs */
const char *wasm_target;
[[maybe_unused]] const char *wasm_node, *wasm_launcher, *wasm_pthread_layout;
const char *
    external_linker; /* --linker PROG: ld.lld links, vlink's arm64 has no glibc executables */
char **link_inputs;
char **exe_pre,
    **exe_post; /* the C runtime around a program for the system's loader */
int exe_pre_count, exe_post_count;
int link_input_count;

[[maybe_unused]] const char *program_mode =
    "auto"; /* --program: auto, inprocess or process (suite.h) */

void test_path(char *buffer, size_t size, const Test *t, const char *suffix)
{
    snprintf(buffer, size, "%s/%s%s", out_directory, t->id, suffix);
}

char *file_read(const char *path);

/* what the suite recorded for a case beside its image: ID.args (one argument per line), ID.stdin
   (the bytes standard input reads), ID.timeout (milliseconds for the run) */
struct RunSettings {
    std::array<char *, 64> argv{};
    char *args_text = nullptr;
    std::array<char, 4096> stdin_path{};
    bool has_stdin = false;
    int timeout = 0;
};

void run_settings_read(const Test *t, RunSettings *s)
{
    s->timeout = timeout_milliseconds;
    s->argv[0] = const_cast<char *>("test");
    std::array<char, 4096> path{};
    test_path(path.data(), path.size(), t, ".args");
    if (access(path.data(), R_OK) == 0) {
        s->args_text = file_read(path.data());
        int n = 1;
        char *rest = s->args_text;
        for (char *line = nullptr;
             n < 62 && (line = strsep(&rest, "\n")) != nullptr;)
            if (*line)
                s->argv[static_cast<size_t>(n++)] = line;
    }
    test_path(s->stdin_path.data(), s->stdin_path.size(), t, ".stdin");
    s->has_stdin = access(s->stdin_path.data(), R_OK) == 0;
    test_path(path.data(), path.size(), t, ".timeout");
    if (access(path.data(), R_OK) == 0)
        s->timeout = atoi(file_read(path.data()));
}

[[maybe_unused]] int run_settings_argc(const RunSettings &s)
{
    int n = 0;
    while (s.argv[static_cast<size_t>(n)])
        n++;
    return n;
}

const char *status_text(const Test *t)
{
    if (t->status)
        return t->status;
    return "?";
}

/* what an object needs that running it in this process cannot give: thread-local
   storage (the image gets no TLS block); the harness builds it the usual way */
#if defined(_WIN32) || defined(__APPLE__)
const char *object_unsupported(const char *)
{
    return nullptr; /* (no ELF objects on this host) */
}
#else
const char *object_unsupported(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return nullptr;
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *file = static_cast<char *>(malloc(static_cast<size_t>(length)));
    const char *reason = nullptr;
    if (fread(file, 1, static_cast<size_t>(length), f) ==
        static_cast<size_t>(length)) {
        auto *eh = at<Elf64_Ehdr>(file);
        auto *sh = at<Elf64_Shdr>(file + eh->e_shoff);
        const char *names = file + sh[eh->e_shstrndx].sh_offset;
        for (int i = 0; i < eh->e_shnum; i++) {
            const char *n = names + sh[i].sh_name;
            if (sh[i].sh_flags & SHF_TLS)
                reason = "thread-local storage";
            /* (the sections the link makes are not to be seen yet) */
            if (!strcmp(n, ".vroom.unit"))
                reason = "an object of -flto";
            if (!strncmp(n, ".ctors", 6) || !strncmp(n, ".dtors", 6))
                reason = "constructor priorities (.ctors)";
        }
    }
    fclose(f);
    free(file);
    return reason;
}

#endif

/* compile and link one test: the pool's item */
/* an external linker (ld.lld) with vlink's argument list: a child process, its messages to the case's error file */
int external_link(const char *program, char **args, int count,
                  const char *directory, int errfd)
{
    (void)count;
    args[0] = const_cast<char *>(program);
    return port::process_run_in(program, args, directory, errfd);
}

static const char *wine_program = nullptr; /* --wine: runs Windows images */

void flush_scratch_to_file(int fd, const char *path)
{
    auto end = port::file_seek(fd, 0, SEEK_END);
    if (end <= 0) {
        unlink(path);
        return;
    }
    int out = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (out < 0)
        return;
    std::array<char, 8192> buf{};
    int64_t off = 0;
    while (off < end) {
        auto r = port::file_pread_bytes(fd, buf.data(), buf.size(), off);
        if (r <= 0)
            break;
        auto w = write(out, buf.data(), static_cast<size_t>(r));
        if (w <= 0)
            break;
        off += r;
    }
    close(out);
}

void test_build_one(Test *t)
{
    std::array<char, 4096> object{}, image{}, errfile{};

    test_path(object.data(), object.size(), t, ".o");
    test_path(image.data(), image.size(), t, ".exe");
    test_path(errfile.data(), errfile.size(), t, ".err");
    static thread_local int scratch_err = -1;
    if (scratch_err < 0) {
        std::array<char, 4096> spath = {};
        scratch_err =
            port::file_temporary("build-err", spath.data(), spath.size());
    }
    int errfd = scratch_err;
    if (ftruncate(errfd, 0) == 0)
        port::file_seek(errfd, 0, SEEK_SET);
    int devnull = shared_devnull;
    /* the arguments hold one compile, or several (a test of more than one
       source) apart by "--and": each its own object, all linked */
    constexpr int max_sources = 8;
    std::array<std::array<char, 4096>, max_sources> objects{};
    int object_count = 0;
    int status = 0;
    const char *reason = nullptr;
    long long t0 = 0;
    /* "--vtest-native" in the arguments: a program for the system's loader (C++ exceptions need libstdc++'s
       and the unwinder's run time); "--vtest-link FILE": a library it is linked with.  Both are ours: the
       driver does not see them */
    std::array<char *, 8> extra_links{};
    int extra_link_count = 0;
    int kept = 0;
    bool compile_only = false,
         link_only = false; /* not linked or run / not run */
    int compile_limit_milliseconds =
        0; /* "--vtest-timeout MS": checked after the compile (a job on the pool cannot be killed) */
    long long compile_started = clock_nanoseconds();
    if (native_all)
        reason = "linked for the system's loader";
    for (int i = 0; i < t->argc; i++) {
        if (!strcmp(t->argv[i], "--vtest-native"))
            reason = "linked for the system's loader";
        else if (!strcmp(t->argv[i], "--vtest-compile-only"))
            compile_only = true;
        else if (!strcmp(t->argv[i], "--vtest-link-only"))
            link_only = true;
        else if (!strcmp(t->argv[i], "--vtest-timeout") && i + 1 < t->argc)
            compile_limit_milliseconds = atoi(t->argv[++i]);
        else if (!strcmp(t->argv[i], "--vtest-link") && i + 1 < t->argc &&
                 extra_link_count < static_cast<int>(extra_links.size()))
            extra_links[static_cast<size_t>(extra_link_count++)] = t->argv[++i];
        else
            t->argv[kept++] = t->argv[i];
    }
    t->argc = kept;
#ifdef __APPLE__
    reason =
        nullptr; /* (every Mach-O image is for the system's loader: no crt files, no interpreter) */
#endif
    for (int first = 0; first < t->argc && !status;) {
        int last = first;
        while (last < t->argc && strcmp(t->argv[last], "--and"))
            last++;
        if (object_count == max_sources) {
            dprintf(errfd, "vtest: more than %d sources\n", max_sources);
            status = 1;
            break;
        }
        char *path = objects[static_cast<size_t>(object_count)].data();
        const char *precompiled = nullptr;
        if (first > 0)
            precompiled = shared_object_find(t->argv + first, last - first);
        if (precompiled) {
            snprintf(path, 4096, "%s", precompiled);
            object_count++;
            first = last + 1;
            continue;
        }
        if (object_count == 0)
            snprintf(path, 4096, "%s", object.data());
        else {
            snprintf(path, 4096, "%s", object.data());
            snprintf(path + strlen(path) - 2, 8, ".%d.o", object_count);
        }
        object_count++;
        char **av = static_cast<char **>(
            calloc(static_cast<size_t>(last - first) + 7, sizeof(char *)));
        int n = 0;
        if (first > 0) /* (the driver skips argv[0]: each source gets one) */
            av[n++] = t->argv[0];
        for (int i = first; i < last; i++)
            av[n++] = t->argv[i];
        av[n++] = const_cast<char *>("-c");
        av[n++] = const_cast<char *>("-o");
        av[n++] = path;
        av[n] = nullptr;
        driver::Environment e = {.cwd = t->cwd,
                                 .outfd = devnull,
                                 .errfd = errfd,
                                 .direct_output = true};
        t0 = clock_nanoseconds();
        status = driver::job_run(n, av, &e);
        compile_nanoseconds += clock_nanoseconds() - t0;
        free(av);
        t0 = clock_nanoseconds();
        if (!status && !reason && !link_msvc &&
            !wasm_target) /* (an ELF scan) */
            reason = object_unsupported(path);
        scan_nanoseconds += clock_nanoseconds() - t0;
        first = last + 1;
    }
    int n = 0;
    if (!status && compile_limit_milliseconds &&
        (clock_nanoseconds() - compile_started) / 1000000 >
            compile_limit_milliseconds) {
        dprintf(errfd, "vtest: error: the compile took longer than %d ms\n",
                compile_limit_milliseconds);
        status = 1;
    }
    if (compile_only && !status) {
        t->status = "compiled";
        t->code = 0;
        return;
    }
    if (link_msvc)
        reason =
            nullptr; /* (every image is a Windows loader's: "--vtest-native" has nothing to ask for) */
    if (reason && !exe_post_count &&
        !wasm_target) { /* (no C runtime files given for it) */
        dprintf(errfd, "vtest: not run in this process: %s\n", reason);
        flush_scratch_to_file(errfd, errfile.data());
        t->status = "unsupported";
        t->code = 0;
        return;
    }
    if (status) {
        flush_scratch_to_file(errfd, errfile.data());
        t->status = "compile";
        t->code = status;
        return;
    }
    char **lv = static_cast<char **>(calloc(
        static_cast<size_t>(link_input_count + exe_pre_count + exe_post_count +
                            object_count + extra_link_count) +
            8,
        sizeof(char *)));
    n = 0;
    lv[n++] = const_cast<char *>("vlink");
    std::array<char, 4200> out_option{};
    if (link_msvc) {
        snprintf(out_option.data(), out_option.size(), "/OUT:%s", image.data());
        lv[n++] = const_cast<char *>("/nologo");
        lv[n++] = out_option.data();
        lv[n++] = const_cast<char *>("/SUBSYSTEM:CONSOLE");
        lv[n++] = const_cast<char *>("/OPT:REF");
    } else if (wasm_target) {
        lv[n++] = const_cast<char *>("-m");
        lv[n++] = const_cast<char *>(wasm_target);
    }
#ifndef __APPLE__ /* (Mach-O: vlink picks the format from the first input) */
    else if (link_pie && !reason)
        lv[n++] = const_cast<char *>("-pie");
    else
        lv[n++] = const_cast<char *>("-no-pie");
#endif
    if (!link_msvc) {
        lv[n++] = const_cast<char *>("-o");
        lv[n++] = image.data();
    }
    if (reason && wasm_target) {
        for (int i = 0; i < exe_pre_count; i++)
            lv[n++] = exe_pre[i];
    } else if (reason) {
        /* a program for the system's own loader: the C runtime around the object */
        lv[n++] = const_cast<char *>(
            "--eh-frame-hdr"); /* (the system's unwinder finds frames through it) */
        lv[n++] = const_cast<char *>("--dynamic-linker");
        lv[n++] = const_cast<char *>(dynamic_linker);
        for (int i = 0; i < exe_pre_count; i++)
            lv[n++] = exe_pre[i];
    }
    for (int i = 0; i < object_count; i++)
        lv[n++] = objects[static_cast<size_t>(i)].data();
    if (reason) {
        for (int i = 0; i < extra_link_count; i++)
            lv[n++] = extra_links[static_cast<size_t>(i)];
        for (int i = 0; i < link_input_count; i++)
            lv[n++] = link_inputs[i];
        for (int i = 0; i < exe_post_count; i++)
            lv[n++] = exe_post[i];
    } else {
#ifdef __APPLE__ /* (libc++: every image is for the system's loader) */
        for (int i = 0; i < extra_link_count; i++)
            lv[n++] = extra_links[static_cast<size_t>(i)];
#endif
        for (int i = 0; i < link_input_count; i++)
            lv[n++] = link_inputs[i];
    }
    lv[n] = nullptr;
    t0 = clock_nanoseconds();
    port::Directory dir(out_directory);
    int dup_err = dup(errfd);
    FILE *err = nullptr;
    if (dup_err >= 0)
        err = fdopen(dup_err, "a");
    if (!dir || !err) {
        status = 1;
    } else {
        if (external_linker)
            status =
                external_link(external_linker, lv, n, out_directory, errfd);
        else
            status = ld::ld_main(n, lv, dir.dir(), err);
    }
    link_nanoseconds += clock_nanoseconds() - t0;
    if (err)
        fclose(err);
    else if (dup_err >= 0)
        close(dup_err);
    free(lv);
    if (status) {
        flush_scratch_to_file(errfd, errfile.data());
        t->status = "link";
        t->code = status;
        return;
    }
    t->status = "built";
    if (reason)
        t->status = "native";
    if (link_only)
        t->status = "linked";
}

void test_build(void *arg, size_t k)
{
    long long started = clock_nanoseconds();
    (void)arg;
    test_build_one(&tests[k]);
    tests[k].milliseconds =
        static_cast<double>(clock_nanoseconds() - started) * 1e-6;
}

#ifndef _WIN32
/* a program linked for the system's loader (thread-local storage needs its
   block): a process of its own, same files and verdicts */
void test_run_native(Test *t)
{
    std::array<char, 4096> path{}, outfile{}, errfile{};
    test_path(path.data(), path.size(), t, ".exe");
    test_path(outfile.data(), outfile.size(), t, ".out");
    test_path(errfile.data(), errfile.size(), t, ".runerr");
    RunSettings settings;
    run_settings_read(t, &settings);
    fflush(nullptr);
    pid_t child = fork();
    if (child < 0) {
        t->status = "load";
        t->code = 1;
        return;
    }
    if (child == 0) {
        int out = open(outfile.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int rerr = open(errfile.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int in = open("/dev/null", O_RDONLY);
        if (settings.has_stdin)
            in = open(settings.stdin_path.data(), O_RDONLY);
        dup2(in, 0);
        dup2(out, 1);
        dup2(rerr, 2);
        settings.argv[0] = path.data();
        alarm(static_cast<unsigned>((settings.timeout + 999) / 1000));
        if (const char *wine = wine_program) {
            /* a Windows image on Linux: Wine, without its debug output */
            std::array<char *, 70> av{};
            size_t k = 0;
            av[k++] = const_cast<char *>(wine);
            for (size_t i = 0; settings.argv[i] && k < av.size() - 1; i++)
                av[k++] = settings.argv[i];
            setenv("WINEDEBUG", "-all", 1);
            execvp(wine, av.data());
            _exit(127);
        }
        if (const char *qemu = getenv("VTEST_QEMU_BIN")) {
            /* an arm64 image on another CPU: qemu-user against the cross sysroot */
            std::array<char *, 70> av{};
            size_t k = 0;
            av[k++] = const_cast<char *>(qemu);
            av[k++] = const_cast<char *>("-cpu");
            av[k++] = const_cast<char *>(
                "max"); /* (SVE, SME, atomics: what the tests probe for) */
            av[k++] = const_cast<char *>("-L");
            const char *sysroot = getenv("VTEST_QEMU_SYSROOT");
            if (!sysroot)
                sysroot = "/usr/aarch64-linux-gnu";
            av[k++] = const_cast<char *>(sysroot);
            for (size_t i = 0; settings.argv[i] && k < av.size() - 1; i++)
                av[k++] = settings.argv[i];
            execvp(qemu, av.data());
            _exit(127);
        }
#ifdef __APPLE__
        /* no exec: macOS checks every new file's signature at its first launch (30 ms and more) */
        if (!getenv("VTEST_EXEC"))
            vtest_macho::image_run(path.data(), settings.argv.data(), environ);
#endif
        execv(path.data(), settings.argv.data());
        _exit(127);
    }
    int wstatus = 0;
    while (waitpid(child, &wstatus, 0) != child)
        if (errno != EINTR)
            break;
    if (WIFSIGNALED(wstatus) && WTERMSIG(wstatus) == SIGALRM) {
        t->status = "timeout"; /* (the child's alarm: no polling here) */
        t->code = 0;
        return;
    }
    if (WIFSIGNALED(wstatus)) {
        t->status = "signal";
        t->code = WTERMSIG(wstatus);
        return;
    }
    t->status = "ok";
    t->code = WEXITSTATUS(wstatus);
}
#endif

#if !defined(_WIN32) && !defined(__APPLE__)
/* ---- the loader ---- */

using MainFunction = int (*)(int, char **, char **);

struct Image;
char *address_at(const Image *img, uint64_t address);

struct Image {
    char *base;
    char *map_start;
    size_t size;
    MainFunction main_function;
    char *
        eh_frame; /* the image's unwind tables, registered while the test runs */
    const uint64_t *init_array;
    size_t init_count;
    const uint64_t *fini_array;
    size_t fini_count;
    /* the unwinder linked into the image (libvcc.a), when it has one: the
       frames are registered with it, not with this process's */
    void (*register_frame)(void *);
    void (*deregister_frame)(void *);
};

char *address_at(const Image *img, uint64_t address)
{
    return std::bit_cast<char *>(std::bit_cast<uint64_t>(img->base) + address);
}

sigjmp_buf test_exit;
vtest_fpu::State fpu_inherited; /* (static: read after the jump) */
volatile sig_atomic_t test_running;
volatile int test_exit_code;

const uint64_t *current_fini;
size_t current_fini_count;

/* what the program registered with atexit and __cxa_atexit (the destructors of objects with static storage
   duration are the latter's), run by exit last first; glibc's lists belong to this process, not the test */
struct ExitHandler {
    void (*plain)();
    void (*with_argument)(void *);
    void *argument;
};
constexpr size_t exit_handler_limit = 4096;
std::array<ExitHandler, exit_handler_limit> exit_handlers;
size_t exit_handler_count;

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

[[noreturn]] void test_end(int code)
{
    while (exit_handler_count) {
        const ExitHandler h = exit_handlers[--exit_handler_count];
        if (h.plain)
            h.plain();
        else
            h.with_argument(h.argument);
    }
    /* (what exit does after atexit: the image's destructors, last first) */
    size_t n = current_fini_count;
    current_fini_count = 0;
    while (n--)
        std::bit_cast<void (*)()>(current_fini[n])();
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

const std::array<Override, 6> overrides = {{
    {.name = "atexit", .address = std::bit_cast<void *>(&vtest_atexit)},
    {.name = "__cxa_atexit",
     .address = std::bit_cast<void *>(&vtest_cxa_atexit)},
    {.name = "exit", .address = std::bit_cast<void *>(&vtest_exit)},
    {.name = "_exit", .address = std::bit_cast<void *>(&vtest_exit)},
    {.name = "_Exit", .address = std::bit_cast<void *>(&vtest_exit)},
    {.name = "quick_exit", .address = std::bit_cast<void *>(&vtest_exit)},
}};

void *atomic_library = nullptr;
bool atomic_tried = false;

void *symbol_resolve(const char *name)
{
    for (const Override &o : overrides)
        if (!strcmp(o.name, name))
            return o.address;
    void *address = dlsym(RTLD_DEFAULT, name);
    if (address)
        return address;
    /* the wide atomics of the atomic suite live in libatomic, which this process does not link */
    if (!atomic_tried) {
        atomic_tried = true;
        atomic_library = dlopen("libatomic.so.1", RTLD_NOW);
    }
    if (atomic_library)
        return dlsym(atomic_library, name);
    return nullptr;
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
    uint64_t high = 0, low = ~uint64_t{0};
    for (int i = 0; i < eh->e_phnum; i++)
        if (ph[i].p_type == PT_LOAD) {
            high = std::max(high, ph[i].p_vaddr + ph[i].p_memsz);
            low = std::min(low, ph[i].p_vaddr);
        }
    /* a position independent image goes anywhere; a fixed one (-no-pie) at its
       addresses, one test at a time */
    bool fixed = eh->e_type == ET_EXEC;
    if (!fixed)
        low = 0;
    low &= ~uint64_t{4095};
    size_t size = ((high + 4095) & ~size_t{4095}) - low;
    void *want = nullptr;
    int map_flags = MAP_PRIVATE | MAP_ANONYMOUS;
    if (fixed) {
        want = std::bit_cast<void *>(low);
        map_flags |= MAP_FIXED_NOREPLACE;
    }
    void *base = mmap(want, size, PROT_READ | PROT_WRITE, map_flags, -1, 0);
    if (base == MAP_FAILED) {
        free(file);
        snprintf(why, why_size, "mmap failed");
        return false;
    }
    img->map_start = static_cast<char *>(base);
    img->base = static_cast<char *>(base);
    if (fixed)
        img->base = nullptr;
    img->size = size;
    const Elf64_Dyn *dynamic = nullptr;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_LOAD)
            memcpy(address_at(img, ph[i].p_vaddr), file + ph[i].p_offset,
                   ph[i].p_filesz);
        if (ph[i].p_type == PT_DYNAMIC)
            dynamic = at<Elf64_Dyn>(address_at(img, ph[i].p_vaddr));
    }
    const Elf64_Rela *rela = nullptr, *jmprel = nullptr;
    size_t rela_size = 0, jmprel_size = 0, init_count = 0, fini_count = 0;
    const Elf64_Sym *symtab = nullptr;
    const char *strtab = nullptr;
    const uint64_t *init_array = nullptr, *fini_array = nullptr;
    for (const Elf64_Dyn *d = dynamic; d && d->d_tag != DT_NULL; d++) {
        char *p = address_at(img, d->d_un.d_ptr);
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
        case DT_FINI_ARRAY:
            fini_array = at<uint64_t>(p);
            break;
        case DT_FINI_ARRAYSZ:
            fini_count = d->d_un.d_val / 8;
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
            auto *where = at<uint64_t>(address_at(img, r->r_offset));
            uint32_t type = ELF64_R_TYPE(r->r_info);
            if (type == R_X86_64_IRELATIVE) /* (below: it runs code) */
                continue;
            if (type == R_X86_64_RELATIVE) {
                *where = std::bit_cast<uint64_t>(img->base) +
                         static_cast<uint64_t>(r->r_addend);
                continue;
            }
            if (type != R_X86_64_GLOB_DAT && type != R_X86_64_JUMP_SLOT &&
                type != R_X86_64_64 && type != R_X86_64_COPY) {
                snprintf(why, why_size, "unsupported relocation type %u", type);
                munmap(img->map_start, size);
                free(file);
                return false;
            }
            const Elf64_Sym *s = &symtab[ELF64_R_SYM(r->r_info)];
            void *address = nullptr;
            if (s->st_shndx != SHN_UNDEF && type != R_X86_64_COPY) {
                address = address_at(img, s->st_value);
            } else {
                address = symbol_resolve(strtab + s->st_name);
            }
            if (!address && ELF64_ST_BIND(s->st_info) != STB_WEAK) {
                snprintf(why, why_size, "undefined symbol %s",
                         strtab + s->st_name);
                munmap(img->map_start, size);
                free(file);
                return false;
            }
            if (type == R_X86_64_COPY) {
                memcpy(where, address, s->st_size);
                continue;
            }
            *where = std::bit_cast<uint64_t>(address);
            if (type == R_X86_64_64)
                *where += static_cast<uint64_t>(r->r_addend);
        }
    }
    img->eh_frame = nullptr;
    {
        auto *shdr = at<Elf64_Shdr>(file + eh->e_shoff);
        const char *section_names = file + shdr[eh->e_shstrndx].sh_offset;
        for (int i = 0; i < eh->e_shnum; i++)
            if (!strcmp(section_names + shdr[i].sh_name, ".eh_frame"))
                img->eh_frame = address_at(img, shdr[i].sh_addr);
    }
    /* main, from the file's symbol table */
    img->main_function = nullptr;
    img->register_frame = nullptr;
    img->deregister_frame = nullptr;
    auto *sh = at<Elf64_Shdr>(file + eh->e_shoff);
    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB)
            continue;
        auto *syms = at<Elf64_Sym>(file + sh[i].sh_offset);
        const char *names = file + sh[sh[i].sh_link].sh_offset;
        for (size_t k = 0; k < sh[i].sh_size / sizeof(Elf64_Sym); k++) {
            if (syms[k].st_shndx != SHN_UNDEF &&
                !strcmp(names + syms[k].st_name, "main"))
                img->main_function = std::bit_cast<MainFunction>(
                    address_at(img, syms[k].st_value));
            if (syms[k].st_shndx != SHN_UNDEF &&
                !strcmp(names + syms[k].st_name, "__register_frame"))
                img->register_frame = std::bit_cast<void (*)(void *)>(
                    address_at(img, syms[k].st_value));
            if (syms[k].st_shndx != SHN_UNDEF &&
                !strcmp(names + syms[k].st_name, "__deregister_frame"))
                img->deregister_frame = std::bit_cast<void (*)(void *)>(
                    address_at(img, syms[k].st_value));
        }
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
        mprotect(address_at(img, start), end - start, prot);
    }
    /* an ifunc's slot gets its resolver's answer, now that the code runs */
    for (size_t t = 0; t < 2; t++)
        for (size_t i = 0; tables[t] && i < sizes[t] / sizeof(Elf64_Rela);
             i++) {
            const Elf64_Rela *r = &tables[t][i];
            if (ELF64_R_TYPE(r->r_info) != R_X86_64_IRELATIVE)
                continue;
            auto resolver = std::bit_cast<uint64_t (*)()>(
                address_at(img, static_cast<uint64_t>(r->r_addend)));
            *at<uint64_t>(address_at(img, r->r_offset)) = resolver();
        }
    free(file);
    if (!img->main_function) {
        snprintf(why, why_size, "no main");
        munmap(img->map_start, size);
        return false;
    }
    img->fini_array = fini_array;
    img->fini_count = fini_count;
    img->init_array = init_array;
    img->init_count = init_count;
    return true;
}

/* the machine state at the fault of a test run in this process (port/fault.h), kept by the handler and written after the
   jump as ID.fault, which the suite puts in the run archive's incident: the signal, the faulting address, pc, sp, flags,
   the general registers, the x87 and SSE control state with the x87 stack, and the bytes at sp */
port::FaultState fault_capture;

[[noreturn]] void fault_handler(const port::FaultState &state)
{
    if (!test_running)
        _exit(128 + state.signal);
    fault_capture = state;
    siglongjmp(test_exit, 1000 + state.signal);
}

/* ID.fault: the evidence members of the incident (JSON text), or no file when no state was taken */
void fault_write(const char *path, uint64_t image_base)
{
    const port::FaultState &f = fault_capture;
    if (!f.signal || !f.registers_valid)
        return;
    FILE *file = fopen(path, "w");
    if (!file)
        return;
    fprintf(
        file,
        R"j("signal":%d,"address":"0x%llx","pc":"0x%llx","sp":"0x%llx","flags":"0x%llx","image_base":"0x%llx","regs":")j",
        f.signal, static_cast<unsigned long long>(f.address),
        static_cast<unsigned long long>(f.pc),
        static_cast<unsigned long long>(f.sp),
        static_cast<unsigned long long>(f.flags),
        static_cast<unsigned long long>(image_base));
    for (size_t i = 0; i < f.registers.size(); i++) {
        if (i)
            fputc(' ', file);
        fprintf(file, "%s=0x%llx", port::fault_register_name(i),
                static_cast<unsigned long long>(f.registers[i]));
    }
    fprintf(file, R"j(","x87":"cw=0x%x sw=0x%x tag=0x%x mxcsr=0x%x)j",
            f.x87_control, f.x87_status, f.x87_tag, f.mxcsr);
    for (size_t i = 0; i < 8; i++) {
        fprintf(file, " st%zu=0x", i);
        for (size_t b = 10; b-- > 0;)
            fprintf(file, "%02x", f.x87_stack[i][b]);
    }
    fprintf(file, R"j(","stack":")j");
    for (size_t i = 0; i < f.stack_length; i++)
        fprintf(file, "%02x", f.stack[i]);
    fprintf(file, "\"");
    fclose(file);
}

void signals_install()
{
    port::fault_handlers_install(
        port::FaultCrashes | port::FaultAlarm | port::FaultTrap |
            port::FaultPipe,
        fault_handler,
        {.alternate_stack = true, .stay_unmasked = true, .frames = false});
}

/* libgcc's unwinder learns of the image's .eh_frame, so that backtrace and
   exceptions see through it */
/* libgcc's names */
extern "C" void frame_register(void *) __asm__("__register_frame");
extern "C" void frame_deregister(void *) __asm__("__deregister_frame");

/* glibc's backtrace and pthread_cancel call libgcc_s's unwinder, loaded on
   demand: it learns of the image's frames as well when this process's own
   unwinder (libvcc's, in a tool vcc built) is another one */
void (*system_frame_register)(void *);
void (*system_frame_deregister)(void *);

void system_unwinder_find()
{
    static bool done;

    if (done)
        return;
    done = true;
    void *lib = dlopen("libgcc_s.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!lib)
        return;
    system_frame_register =
        std::bit_cast<void (*)(void *)>(dlsym(lib, "__register_frame"));
    system_frame_deregister =
        std::bit_cast<void (*)(void *)>(dlsym(lib, "__deregister_frame"));
}

/* where an image's frames are registered, as the pair of calls that undo each
   other: the unwinder the image carries (both its symbols, else neither) or
   this process's, and libgcc_s's when that is another one */
struct FrameCalls {
    void (*add)(void *);
    void (*remove)(void *);
};
struct FrameRegistrations {
    FrameCalls first, second;
};

void frame_registrations_make(const Image *img, FrameRegistrations *r)
{
    r->first = {.add = frame_register, .remove = frame_deregister};
    if (img->register_frame && img->deregister_frame)
        r->first = {.add = img->register_frame,
                    .remove = img->deregister_frame};
    r->second = {};
    if (system_frame_register && system_frame_deregister &&
        system_frame_register != r->first.add &&
        system_frame_deregister != r->first.remove)
        r->second = {.add = system_frame_register,
                     .remove = system_frame_deregister};
}

/* ID.program: where the program ran, which the suite puts in the archive's result */
void program_mode_note(const Test *t, const char *actual)
{
    std::array<char, 4096> path{};
    test_path(path.data(), path.size(), t, ".program");
    if (FILE *f = fopen(path.data(), "w")) {
        fputs(actual, f);
        fclose(f);
    }
}

void test_run(Test *t)
{
    bool needs_process =
        !strcmp(t->status, "native") ||
        wine_program; /* (a Windows image: a process of Wine's) */
    if (!strcmp(program_mode, "inprocess") && needs_process) {
        /* forced: no silent fall back to the OS loader */
        std::array<char, 4096> errfile{};
        test_path(errfile.data(), errfile.size(), t, ".err");
        if (FILE *f = fopen(errfile.data(), "a")) {
            fputs("--program=inprocess: this image needs a process of its own "
                  "(the system's loader)\n",
                  f);
            fclose(f);
        }
        t->status = "unsupported";
        t->code = 1;
        return;
    }
    if (needs_process || !strcmp(program_mode, "process")) {
        program_mode_note(t, "process");
        test_run_native(t);
        return;
    }
    program_mode_note(t, "inprocess");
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
    static int run_scratch_out = -1, run_scratch_err = -1;
    if (run_scratch_out < 0) {
        std::array<char, 4096> sp = {};
        run_scratch_out = port::file_temporary("run-out", sp.data(), sp.size());
        run_scratch_err = port::file_temporary("run-err", sp.data(), sp.size());
    }
    for (int fd : {run_scratch_out, run_scratch_err}) {
        if (ftruncate(fd, 0) == 0)
            port::file_seek(fd, 0, SEEK_SET);
    }
    RunSettings settings;
    run_settings_read(t, &settings);
    fflush(nullptr);
    int saved0 = dup(0);
    if (settings.has_stdin) {
        int in = open(settings.stdin_path.data(), O_RDONLY);
        dup2(in, 0);
        close(in);
    }
    int saved1 = dup(1), saved2 = dup(2);
    dup2(run_scratch_out, 1);
    dup2(run_scratch_err, 2);
    itimerval timer = {
        .it_interval = {},
        .it_value = {.tv_sec = settings.timeout / 1000,
                     .tv_usec = (settings.timeout % 1000) * 1000}};
    std::array<char *, 64> &argv = settings.argv;
    int argc = run_settings_argc(settings);
    system_unwinder_find();
    FrameRegistrations registered{};
    frame_registrations_make(
        &img, &registered); /* (before sigsetjmp: read after the jump) */
    int jumped = sigsetjmp(test_exit, 1);
    if (!jumped) {
        test_running = 1;
        exit_handler_count = 0;
        /* a test starts in the state exec would give it, not in the one the test before it left */
        fpu_inherited = vtest_fpu::read();
        vtest_fpu::reset();
        current_fini = img.fini_array;
        current_fini_count = img.fini_count;
        if (img.eh_frame) {
            registered.first.add(img.eh_frame);
            if (registered.second.add)
                registered.second.add(img.eh_frame);
        }
        setitimer(ITIMER_REAL, &timer, nullptr);
        for (size_t k = 0; k < img.init_count; k++)
            std::bit_cast<MainFunction>(img.init_array[k])(argc, argv.data(),
                                                           environ);
        int code = img.main_function(argc, argv.data(), environ);
        test_end(code);
    }
    vtest_fpu::State fpu_left = vtest_fpu::read();
    itimerval stop = {.it_interval = {}, .it_value = {}};
    setitimer(ITIMER_REAL, &stop,
              nullptr); /* before the flag: a late alarm must still unwind */
    test_running = 0;
    if (vtest_fpu::dirty(fpu_inherited))
        vtest_fpu::print(saved2, t->id, "inherited (reset before the run)",
                         fpu_inherited);
    if (vtest_fpu::dirty(fpu_left))
        vtest_fpu::print(saved2, t->id, "left behind", fpu_left);
    if (img.eh_frame) {
        registered.first.remove(img.eh_frame);
        if (registered.second.remove)
            registered.second.remove(img.eh_frame);
    }
    fflush(nullptr);
    dup2(saved0, 0);
    close(saved0);
    dup2(saved1, 1);
    dup2(saved2, 2);
    close(saved1);
    close(saved2);
    flush_scratch_to_file(run_scratch_out, outfile.data());
    if (jumped == 1) {
        t->status = "ok";
        t->code = test_exit_code & 255;
    } else {
        std::array<char, 4096> fault_path{};
        test_path(fault_path.data(), fault_path.size(), t, ".fault");
        fault_write(fault_path.data(), std::bit_cast<uint64_t>(img.base));
        if (jumped == 1000 + SIGALRM) {
            t->status = "timeout";
            t->code = 0;
        } else {
            t->status = "signal";
            t->code = jumped - 1000;
        }
    }
    munmap(img.map_start, img.size);
}

#endif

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
        fprintf(f, "%s\t%s\t%d\t%.2f\n", tests[i].id, status_text(&tests[i]),
                tests[i].code, tests[i].milliseconds);
    bool failed = ferror(f);
    if (fclose(f))
        failed = true;
    if (failed) {
        perror(path.data());
        exit(2);
    }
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
    if (const char *kb = getenv("VTEST_KEEP_KB"))
        port::job_region_keep_bytes =
            ((static_cast<size_t>(atoi(kb)) << 10) + 4095) & ~size_t{4095};
    std::array<char, 4096> stale{};
    snprintf(stale.data(), stale.size(), "%s/results.tsv", out_directory);
    unlink(
        stale.data()); /* the results of an earlier build of this directory */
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
        t->argv[t->argc++] = const_cast<char *>("v++");
        while (line)
            t->argv[t->argc++] = strsep(&line, "\x1f");
        line = end + 1;
    }
#ifdef _WIN32
    shared_devnull = open("NUL", O_WRONLY);
#else
    shared_devnull = open("/dev/null", O_WRONLY);
#endif
    shared_objects_precompile();
    port::task_budget_set(nthr);
    port::task_parallel_for(static_cast<size_t>(test_count), nthr, test_build,
                            nullptr, 0);
    if (shared_devnull >= 0) {
        close(shared_devnull);
        shared_devnull = -1;
    }
    results_write(build_results_name);
    for (int s = 0; s < shared_object_count; s++)
        if (strcmp(build_results_name, "build.tsv"))
            unlink(shared_objects[static_cast<size_t>(s)].object_path.data());
    if (getenv("VTEST_TIMES")) {
        port::ResourceUsage ru = port::resource_usage();
        fprintf(stderr,
                "vtest build: resident at the end %llu MB, peak %llu MB\n",
                static_cast<unsigned long long>(ru.resident_bytes >> 20),
                static_cast<unsigned long long>(ru.peak_resident_bytes >> 20));
    }
    if (getenv("VTEST_TIMES"))
        fprintf(stderr,
                "vtest build: %d tests, compile %.2f s, link %.2f s, object "
                "scan %.2f s (sums over threads)\n",
                test_count, static_cast<double>(compile_nanoseconds) * 1e-9,
                static_cast<double>(link_nanoseconds) * 1e-9,
                static_cast<double>(scan_nanoseconds) * 1e-9);
    return 0;
}

#if !defined(_WIN32) && !defined(__APPLE__)
/* a test that closed or reopened stdout or stderr leaves libc's streams unusable for the next */
bool stdio_damaged()
{
    return ferror(stdout) || ferror(stderr) || fileno(stdout) != 1 ||
           fileno(stderr) != 2;
}

/* freopen and fclose of stdout or stderr overwrite the libc streams; the bytes
   of the pristine ones, put back, make them usable for the next test */
std::array<char, sizeof(FILE) + sizeof(void *)> stdout_pristine;
std::array<char, sizeof(FILE) + sizeof(void *)> stderr_pristine;

void stdio_repair()
{
    memcpy(stdout, stdout_pristine.data(), stdout_pristine.size());
    memcpy(stderr, stderr_pristine.data(), stderr_pristine.size());
}

/* the tests build.tsv lists (those named in only, when there are any) are run */

/* a wasm target's shard: every module of it in one node process (wasm-run.mjs), whose results file gives each
   test its status; a test the launcher has no line for (node died) keeps "load" */
void wasm_tests_run(const bool *wanted)
{
    std::array<char, 4096> manifest{}, results{};
    snprintf(manifest.data(), manifest.size(), "%s/wasm-run-%d.manifest",
             out_directory, shard_index);
    snprintf(results.data(), results.size(), "%s/wasm-run-%d.tsv",
             out_directory, shard_index);
    FILE *m = fopen(manifest.data(), "w");
    if (!m) {
        perror(manifest.data());
        exit(2);
    }
    for (int i = 0; i < test_count; i++) {
        if (!wanted[i])
            continue;
        Test *t = &tests[i];
        std::array<char, 4096> image{}, outfile{}, errfile{};
        test_path(image.data(), image.size(), t, ".exe");
        test_path(outfile.data(), outfile.size(), t, ".out");
        test_path(errfile.data(), errfile.size(), t, ".runerr");
        RunSettings settings;
        run_settings_read(t, &settings);
        const char *stdin_path = "";
        if (settings.has_stdin)
            stdin_path = settings.stdin_path.data();
        fprintf(m, "%s\x1f%s\x1f%s\x1f%s\x1f%s\x1f%d\x1f%s", t->id,
                image.data(), outfile.data(), errfile.data(), stdin_path,
                settings.timeout, image.data());
        for (size_t a = 1; settings.argv[a]; a++)
            fprintf(m, "\x1f%s", settings.argv[a]);
        fprintf(m, "\n");
        t->status = "load";
        t->code = 1;
    }
    fclose(m);
    unlink(results.data());
    int bits = 32;
    if (!strcmp(wasm_target, "wasm64"))
        bits = 64;
    int status = vtest_suite::wasm_launcher_run(
        wasm_node, wasm_launcher, bits, wasm_pthread_layout, manifest.data(),
        results.data());
    if (status)
        fprintf(stderr, "vtest: the wasm launcher ended with %d\n", status);
    if (access(results.data(), R_OK))
        return;
    char *text = file_read(results.data());
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        if (!end)
            break;
        *end = 0;
        char *id = strsep(&line, "\t");
        char *state = strsep(&line, "\t");
        char *code = strsep(&line, "\t");
        for (int i = 0; id && state && code && i < test_count; i++)
            if (wanted[i] && !strcmp(tests[i].id, id)) {
                tests[i].status = state;
                tests[i].code = atoi(code);
            }
        line = end + 1;
    }
}

int run_main(char **only, int only_count, bool resume)
{
    /* a test that reads memory malloc gave it and never wrote sees zeros, as in a
       fresh process: perturb 0xff fills with 0xff ^ 0xff, and the tcache, which
       skips the fill, is off; tunables are read at start, so exec ourselves once */
    if (!wasm_target && !getenv("GLIBC_TUNABLES")) {
        setenv("GLIBC_TUNABLES",
               "glibc.malloc.perturb=255:glibc.malloc.tcache_count=0", 1);
        execv(vtest_suite::own_executable(), saved_argv);
    }
    const char *results_name = "results.tsv";
    std::array<char, 64> shard_name{};
    if (only_count > 0)
        results_name = "results-named.tsv"; /* the full results stay */
    if (shard_count > 1) {
        snprintf(shard_name.data(), shard_name.size(), "results-shard%d.tsv",
                 shard_index);
        results_name = shard_name.data();
    }
    std::array<char, 4096> path{};
    /* what the build left; with --resume (after exit 3) the run's own results so far */
    snprintf(path.data(), path.size(), "%s/%s", out_directory, results_name);
    if (!resume || access(path.data(), R_OK))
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
        t->code = atoi(strsep(&line, "\t"));
        if (line)
            t->milliseconds = atof(line);
        line = end + 1;
    }
    if (wasm_target) {
        bool *wanted = static_cast<bool *>(
            calloc(static_cast<size_t>(test_count) + 1, sizeof(bool)));
        for (int i = 0; i < test_count; i++) {
            bool named = only_count == 0;
            for (int k = 0; k < only_count; k++)
                named |= !strcmp(only[k], tests[i].id);
            wanted[i] = named && i % shard_count == shard_index &&
                        !strcmp(tests[i].status, "native");
        }
        wasm_tests_run(wanted);
        results_write(results_name);
        fflush(nullptr);
        _exit(0);
    }
    signals_install();
    memcpy(stdout_pristine.data(), stdout, stdout_pristine.size());
    memcpy(stderr_pristine.data(), stderr, stderr_pristine.size());
    int devnull = open("/dev/null", O_RDONLY);
    dup2(devnull, 0);
    close(devnull);
    for (int i = 0; i < test_count; i++) {
        bool wanted = only_count == 0;
        for (int k = 0; k < only_count; k++)
            if (!strcmp(only[k], tests[i].id))
                wanted = true;
        if (i % shard_count != shard_index)
            wanted = false;
        if (wanted && (!strcmp(tests[i].status, "built") ||
                       !strcmp(tests[i].status, "native"))) {
            test_run(&tests[i]);
            if (stdio_damaged())
                stdio_repair();
            if (stdio_damaged()) {
                /* (freopen or fclose of stdout: the next run goes on from here) */
                results_write(results_name);
                fflush(nullptr);
                _exit(3);
            }
        }
    }
    results_write(results_name);
    fflush(nullptr);
    _exit(0); /* the tests' atexit handlers point into images that are gone */
}

#endif
/* --isolate: every test a process of its own (macOS: tests otherwise run in the shard's process) */
[[maybe_unused]] bool isolate_tests;

#ifdef __APPLE__
/* a test run in this shard's process (vtest_macho::run_in_process), as an ELF test is on Linux; a process of its own
   (test_run_native) when its image needs dyld (thread-local storage) or --isolate was given */
void test_run_mac(Test *t)
{
    if (isolate_tests || !strcmp(t->status, "native")) {
        test_run_native(t);
        return;
    }
    std::array<char, 4096> path{}, outfile{}, errfile{};
    test_path(path.data(), path.size(), t, ".exe");
    test_path(outfile.data(), outfile.size(), t, ".out");
    test_path(errfile.data(), errfile.size(), t, ".runerr");
    RunSettings settings;
    run_settings_read(t, &settings);
    settings.argv[0] = path.data();
    int code = 0;
    const char *stdin_path = nullptr;
    if (settings.has_stdin)
        stdin_path = settings.stdin_path.data();
    switch (vtest_macho::run_in_process(path.data(), settings.argv.data(),
                                        environ, outfile.data(), errfile.data(),
                                        stdin_path, settings.timeout, &code)) {
    case vtest_macho::Outcome::NotLoaded:
        test_run_native(t);
        return;
    case vtest_macho::Outcome::Exited:
        t->status = "ok";
        t->code = code;
        return;
    case vtest_macho::Outcome::TimedOut:
        t->status = "timeout";
        t->code = 0;
        return;
    case vtest_macho::Outcome::Signalled:
        t->status = "signal";
        t->code = code;
        return;
    }
}

/* The images are Mach-O executables; a shard runs its share one after the other, the suite starts the shards side
   by side. */
int run_main(char **only, int only_count, bool)
{
    const char *results_name = "results.tsv";
    if (only_count > 0)
        results_name = "results-named.tsv";
    std::array<char, 64> shard_name{};
    if (shard_count > 1) {
        snprintf(shard_name.data(), shard_name.size(), "results-shard%d.tsv",
                 shard_index);
        results_name = shard_name.data();
    }
    std::array<char, 4096> list{};
    snprintf(list.data(), list.size(), "%s/build.tsv", out_directory);
    char *text = file_read(list.data());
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
        t->code = atoi(strsep(&line, "\t"));
        if (line)
            t->milliseconds = atof(line);
        line = end + 1;
    }
    for (int i = 0; i < test_count; i++) {
        bool wanted = only_count == 0;
        for (int k = 0; k < only_count; k++)
            wanted |= !strcmp(only[k], tests[i].id);
        if (i % shard_count != shard_index)
            wanted = false;
        if (wanted && (!strcmp(tests[i].status, "built") ||
                       !strcmp(tests[i].status, "native"))) {
            double t0 = port::clock_seconds();
            test_run_mac(&tests[i]);
            tests[i].milliseconds = (port::clock_seconds() - t0) * 1e3;
        }
    }
    results_write(results_name);
    return 0;
}
#endif
#ifdef _WIN32
/* Images run in a worker process of their own run (--worker), which journals each result.  When a program takes the worker
   down (an overflow past the guard page, a fast fail), the worker's exit status is that test's result and another worker
   goes on after it. */
void supervise(const char *journal_path, const char *started_path)
{
    remove(journal_path);
    int count = 0;
    while (saved_argv[count])
        count++;
    std::array<char *, 66> args{};
    for (int k = 0; k < count && k < 64; k++)
        args[static_cast<size_t>(k)] = saved_argv[k];
    args[static_cast<size_t>(count)] = const_cast<char *>("--worker");
    std::array<char, 4096> self{};
    port::process_executable(self.data(), self.size());
    for (int round = 0; round <= test_count; round++) {
        int status = port::process_run(self.data(), args.data());
        if (status == 0)
            return;
        std::array<char, 512> id{};
        FILE *f = fopen(started_path, "rb");
        if (!f)
            return;
        bool got = fgets(id.data(), static_cast<int>(id.size()), f) != nullptr;
        fclose(f);
        if (!got)
            return;
        id[strcspn(id.data(), "\r\n")] = 0;
        f = fopen(journal_path, "ab");
        if (f) {
            fprintf(f, "%s\tok\t%d\t0\n", id.data(), status);
            fclose(f);
        }
    }
}

/* the journal's lines (ID TAB status TAB code TAB milliseconds) into the tests; those they name */
void journal_add(const char *journal_path, const Test *t)
{
    FILE *f = fopen(journal_path, "ab");
    if (!f)
        return;
    fprintf(f, "%s\t%s\t%d\t%.2f\n", t->id, status_text(t), t->code,
            t->milliseconds);
    fclose(f);
}

void journal_apply(const char *journal_path, bool *done)
{
    if (access(journal_path, R_OK))
        return;
    char *text = file_read(journal_path);
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        if (!end)
            break;
        *end = 0;
        char *id = strsep(&line, "\t");
        char *status = strsep(&line, "\t");
        char *code = strsep(&line, "\t");
        for (int k = 0; k < test_count && line; k++) {
            if (strcmp(tests[k].id, id))
                continue;
            tests[k].status = strdup(status);
            tests[k].code = atoi(code);
            tests[k].milliseconds = atof(line);
            done[k] = true;
        }
        line = end + 1;
    }
}

/* The images are run in this process (image-windows.h); one that cannot be, one process each: the exit code is the result. */
int run_main(char **only, int only_count, bool)
{
    std::array<char, 4096> list{};
    snprintf(list.data(), list.size(), "%s/build.tsv", out_directory);
    char *text = file_read(list.data());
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
        t->code = 0;
        if (line)
            t->code = atoi(strsep(&line, "\t"));
        line = end + 1;
    }
    double started = port::clock_seconds();
    int ran = 0, failed = 0;
    std::array<char, 4096> path{};
    std::array<char, 4096> journal_path{}, started_path{};
    snprintf(journal_path.data(), journal_path.size(), "%s/journal-%d.tsv",
             out_directory, shard_index);
    snprintf(started_path.data(), started_path.size(), "%s/started-%d.txt",
             out_directory, shard_index);
    bool *done = static_cast<bool *>(
        calloc(static_cast<size_t>(test_count), sizeof(bool)));
    if (!worker_mode)
        supervise(journal_path.data(), started_path.data());
    journal_apply(journal_path.data(), done);
    for (int i = 0; i < test_count; i++) {
        Test *t = &tests[i];
        if (done[i] || !worker_mode)
            continue;
        bool wanted = only_count == 0;
        for (int k = 0; k < only_count; k++)
            wanted |= !strcmp(only[k], t->id);
        if (i % shard_count != shard_index)
            wanted = false;
        if (!wanted || strcmp(status_text(t), "built"))
            continue;
        if (worker_mode) {
            FILE *f = fopen(started_path.data(), "wb");
            if (f) {
                fputs(t->id, f);
                fclose(f);
            }
        }
        test_path(path.data(), path.size(), t, ".exe");
        struct stat image_stat;
        if (stat(path.data(), &image_stat)) {
            t->status = "load"; /* (no image to start) */
            t->code = 1;
            failed++;
            journal_add(journal_path.data(), t);
            continue;
        }
        /* the child inherits fd 1 and 2: ID.out and ID.runerr while it runs */
        std::array<char, 4096> outfile{}, errfile{};
        test_path(outfile.data(), outfile.size(), t, ".out");
        test_path(errfile.data(), errfile.size(), t, ".runerr");
        int out_fd = open(outfile.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int err_fd = open(errfile.data(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
        fflush(stdout);
        fflush(stderr);
        int saved_out = _dup(1), saved_err = _dup(2);
        if (out_fd >= 0)
            _dup2(out_fd, 1);
        if (err_fd >= 0)
            _dup2(err_fd, 2);
        RunSettings settings;
        run_settings_read(t, &settings);
        int saved_in = -1;
        if (settings.has_stdin) {
            int in = open(settings.stdin_path.data(), O_RDONLY);
            saved_in = _dup(0);
            _dup2(in, 0);
            _close(in);
        }
        settings.argv[0] = path.data();
        int argc = run_settings_argc(settings);
        int code = 0;
        double t0 = port::clock_seconds();
        vtest_windows::ImageResult result = vtest_windows::image_run(
            path.data(), argc, settings.argv.data(), settings.timeout, &code);
        if (result == vtest_windows::ImageResult::NotRun)
            code = port::process_run(path.data(), settings.argv.data());
        t->milliseconds = (port::clock_seconds() - t0) * 1e3;
        fflush(nullptr);
        if (saved_in >= 0) {
            _dup2(saved_in, 0);
            _close(saved_in);
        }
        _dup2(saved_out, 1);
        _dup2(saved_err, 2);
        _close(saved_out);
        _close(saved_err);
        if (out_fd >= 0)
            _close(out_fd);
        if (err_fd >= 0)
            _close(err_fd);
        t->code = code;
        t->status = "ok";
        if (result == vtest_windows::ImageResult::TimedOut) {
            t->status = "timeout";
            t->code = 0;
        }
        ran++;
        failed += code != 0;
        journal_add(journal_path.data(), t);
    }
    if (worker_mode)
        return 0;
    free(done);
    /* a named run leaves the full run's results alone */
    std::array<char, 64> shard_name{};
    const char *results_name = "results.tsv";
    if (only_count)
        results_name = "results-named.tsv";
    if (shard_count > 1) {
        snprintf(shard_name.data(), shard_name.size(), "results-shard%d.tsv",
                 shard_index);
        results_name = shard_name.data();
    }
    results_write(results_name);
    fprintf(stderr, "vtest run: %d images, %d with a non-zero exit, %.2f s\n",
            ran, failed, port::clock_seconds() - started);
    return 0;
}
#endif

} // namespace

int main(int argc, char **argv)
{
    saved_argv = argv;
    /* (as v++: a compile here nests as deep as there, on the pool's threads too) */
    port::stack_limit_raise(16u << 20);
    ld::units_compile = driver::link_units_compile;
    {
        int exit_code = 0;
        int translated_argc = 0;
        char **translated = vtest_suite::cli_translate(
            argc, argv, &translated_argc, &exit_code);
        if (!translated)
            return exit_code;
        argc = translated_argc;
        argv = translated;
        if (!vtest_suite::options_apply(argc, argv))
            return 4;
    }
    /* keep RSS bounded across all vtest modes (build, snapshot, check): trim scratch
       and zeroed job regions past 512 KB between compiles */
    port::job_region_keep_bytes = 512 << 10;
    port::job_region_trim_scratch = true;
#ifdef SIGCHLD
    signal(
        SIGCHLD,
        SIG_DFL); /* (an inherited SIG_IGN reaps children before wait can read their status) */
#endif
    /* vtest --snapshot NAME: the developer-only recording of clang's answers (the only place clang runs);
       run from the checkout, LLVM=DIR picks clang */
    if (argc > 2 && !strcmp(argv[1], "snapshot") && !strcmp(argv[2], "sema2"))
        return system("python3 src/scripts/sema2-oracle.py") != 0;
    if (argc > 2 && !strcmp(argv[1], "snapshot") && !strcmp(argv[2], "diagids"))
        return system(
                   "CLANG_TD_VERSION=${CLANG_TD_VERSION:-$(ls work/clang-td | "
                   "sort -V | tail -1)} python3 src/scripts/clangdiag.py "
                   "names") != 0;
    if (argc > 2 && !strcmp(argv[1], "snapshot") && !strcmp(argv[2], "eh-lsda"))
        return vtest_suite::eh_lsda_snapshot(".");
    if (argc > 1 && !strcmp(argv[1], "msvc-run"))
        return vtest_suite::msvc_run_main(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "gen"))
        return vtest_check::check_main(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "check"))
        return vtest_check::check_main(argc, argv);
#ifdef __APPLE__
    if (argc > 2 &&
        !strcmp(
            argv[1],
            "image-run")) { /* vtest image-run IMAGE [ARG...]: an image through the in-process loader, else exec'd */
        alarm(20); /* (the parent blocks in waitpid: the limit is ours) */
        vtest_macho::image_run(argv[2], argv + 2, environ);
        execv(argv[2], argv + 2);
        _exit(127);
    }
#endif
    if (argc > 3 &&
        !strcmp(argv[1],
                "object-check")) { /* vtest object-check dwarf|cfi FILE */
        char *detail = nullptr;
        bool ok = false;
        if (!strcmp(argv[2], "cfi"))
            ok = vtest_suite::cfi_object_check(argv[3], &detail);
        else
            ok = vtest_suite::dwarf_object_check(argv[3], &detail);
        if (ok)
            printf("ok\n");
        else
            printf("bad: %s\n", detail);
        return !ok;
    }
    if (argc > 1 && !strcmp(argv[1], "all"))
        return vtest_suite::all_main(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "prune"))
        return vtest_suite::run_record_prune(argc - 2, argv + 2);
    if (argc > 1 && !strcmp(argv[1], "rerun"))
        return vtest_suite::run_record_rerun(argc - 2, argv + 2);
    if (argc > 1 && !strcmp(argv[1], "report"))
        return vtest_suite::run_record_report(argc - 2, argv + 2);
    if (argc > 1 &&
        (!strcmp(argv[1], "--run") || !strcmp(argv[1], "--list-runs")))
        return vtest_suite::named_run_main(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "--tests"))
        return vtest_suite::test_list_main(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "show"))
        return vtest_suite::run_record_show(argc - 2, argv + 2);
    if (argc > 1 && (!strcmp(argv[1], "suite") || !strcmp(argv[1], "collect")))
        return vtest_suite::suite_main(argc, argv);
    const char *manifest = nullptr;
    int nthr =
        port::task_jobs_from_environment(port::task_cpus_probe().granted);
    int only_count = 0;
    bool resume = false;
    char **only =
        static_cast<char **>(calloc(static_cast<size_t>(argc), sizeof(char *)));
    bool build = argc > 1 && !strcmp(argv[1], "build");

    link_inputs =
        static_cast<char **>(calloc(static_cast<size_t>(argc), sizeof(char *)));
    exe_pre =
        static_cast<char **>(calloc(static_cast<size_t>(argc), sizeof(char *)));
    exe_post =
        static_cast<char **>(calloc(static_cast<size_t>(argc), sizeof(char *)));
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc)
            out_directory = argv[++i];
        else if (!strcmp(argv[i], "-j") && i + 1 < argc)
            nthr = atoi(argv[++i]);
        else if (
            !strcmp(
                argv[i],
                "--break-crash")) /* the test of `vtest suite --break build-crash`: this process dies of a signal */
            raise(SIGSEGV);
        else if (!strcmp(argv[i], "--pie"))
            link_pie = true;
        else if (!strcmp(argv[i], "--msvc"))
            link_msvc = true;
        else if (!strcmp(argv[i], "--native-all"))
            native_all = true;
        else if (!strcmp(argv[i], "--linker") && i + 1 < argc)
            external_linker = argv[++i];
        else if (!strcmp(argv[i], "--dynamic-linker") && i + 1 < argc)
            dynamic_linker = argv[++i];
        else if (!strcmp(argv[i], "--wasm") && i + 1 < argc)
            wasm_target = argv[++i];
        else if (!strcmp(argv[i], "--wasm-node") && i + 1 < argc)
            wasm_node = argv[++i];
        else if (!strcmp(argv[i], "--wasm-launcher") && i + 1 < argc)
            wasm_launcher = argv[++i];
        else if (!strcmp(argv[i], "--wasm-pthread-layout") && i + 1 < argc)
            wasm_pthread_layout = argv[++i];
#ifdef _WIN32
        else if (!strcmp(argv[i], "--worker"))
            worker_mode = true;
#endif
        else if (!strcmp(argv[i], "--resume"))
            resume = true;
        else if (!strcmp(argv[i], "--exe-pre") && i + 1 < argc)
            exe_pre[exe_pre_count++] = argv[++i];
        else if (!strcmp(argv[i], "--exe-post") && i + 1 < argc)
            exe_post[exe_post_count++] = argv[++i];
        else if (!strcmp(argv[i], "--link") && i + 1 < argc)
            link_inputs[link_input_count++] = argv[++i];
        else if (!strcmp(argv[i], "--timeout") && i + 1 < argc)
            timeout_milliseconds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--wine") && i + 1 < argc)
            wine_program = argv[++i];
        else if (!strcmp(argv[i], "--isolate"))
            isolate_tests = true;
        else if (!strcmp(argv[i], "--program") && i + 1 < argc)
            program_mode = argv[++i];
        else if (!strcmp(argv[i], "--results") && i + 1 < argc)
            build_results_name = argv[++i];
        else if (!strcmp(argv[i], "--shard") && i + 1 < argc) {
            if (sscanf(argv[++i], "%d/%d", &shard_index, &shard_count) != 2 ||
                shard_count < 1 || shard_index < 0 ||
                shard_index >= shard_count) {
                fprintf(stderr, "vtest: --shard K/N\n");
                return 2;
            }
        } else if (build)
            manifest = argv[i];
        else
            only[only_count++] = argv[i];
    }
    bool run = argc > 1 && !strcmp(argv[1], "run");
    if ((!build && !run) || !out_directory || (build && !manifest)) {
        fprintf(stderr,
                "usage: vtest build MANIFEST -d OUTDIR [-j N] [--pie] [--msvc] "
                "[--link FILE]...\n"
                "                  [--exe-pre FILE]... [--exe-post FILE]...\n"
                "       vtest run -d OUTDIR [--timeout MS] [--wine PROG] "
                "[--resume] [ID...]\n");
        return 2;
    }
#ifdef _WIN32
    port::path_make_directory(out_directory);
    out_directory = _fullpath(nullptr, out_directory, 0);
#else
    mkdir(out_directory, 0777);
    out_directory = realpath(
        out_directory, nullptr); /* (the link resolves paths against it) */
#endif
    if (!out_directory) {
        perror("vtest: -d");
        return 2;
    }
    if (build)
        return build_main(manifest, nthr);
    return run_main(only, only_count, resume);
}
