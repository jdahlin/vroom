/*
 * The wasm test runtime's own tests (src/test/wasm-runtime, doc/PLAN-wasm.md W3): objects that clang compiled
 * once (NAME.wasm32.o, NAME.wasm64.o, checked in beside their sources) linked against the emscripten sysroot
 * with the link line of `vtest SUITE --target wasm32|wasm64` (wasm-target.cpp) and run, every module of a width
 * in one process of src/test/rt/wasm-run.mjs, as the shards of a suite run them.  Judged: the launcher's status
 * of each (ok, signal, timeout), the exit code and standard output.  What it shows is that the sysroot, the link
 * line and the launcher work with no code of vcc's WebAssembly code generator in the picture: arguments and
 * standard input, a growing heap, setjmp and longjmp, C++ exceptions, threads, exit() below main and from a
 * thread, and that a trap, a stack overflow and a program that never ends are each reported for that case alone.
 *
 * The programs with threads are also compiled by v++, at -O0 and -O2: thread-local storage, atomics and
 * libc++'s <thread>, which no other suite runs with shared memory.
 *
 * The linker is vlink (`-m wasm32|wasm64`), or the one `--linker PROG` names (wasm-ld).  Without the sysroot or
 * node (src/scripts/fetch-testsuites.sh emscripten node), or without the linker, every case is dropped with
 * that reason.
 */
#include "check.h"
#include "collector.h"
#include "port/fd.h"
#include "port/path.h"
#include "port/process.h"
#include "port/tree.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

struct Program {
    const char *name = nullptr;
    bool threads = false;
    const char *status = nullptr; /* the launcher's: ok, signal, timeout */
    int code =
        0; /* the exit code or the signal; -1: the width of a pointer in bytes */
    const char *output = nullptr;
    /* the source v++ compiles, and at which level; else clang's object */
    const char *source = nullptr;
    const char *level = nullptr;
};

/* (in this order in the launcher's manifest: the cases after the hang, the traps and the threads still run) */
const std::array<Program, 16> programs = {{
    {.name = "basics",
     .threads = false,
     .status = "ok",
     .code = -1,
     .output = "argument 1: one\nargument 2: two words\ninput: a line of "
               "input\n0.33333333333333333333\nsum 820\n"},
    {.name = "longjmp",
     .threads = false,
     .status = "ok",
     .code = 5,
     .output = "round 0 value 0 seen 0\nround 1 value 7 seen 1\nround 2 "
               "value 7 seen 1\n"},
    {.name = "hang",
     .threads = false,
     .status = "timeout",
     .code = 0,
     .output = ""},
    {.name = "exceptions",
     .threads = false,
     .status = "ok",
     .code = 9,
     .output = "~thrower\n~thrower\nrethrow\ncaught 1\n~thrower\nrethrow\n"
               "caught 2\ntotal 30\n"},
    {.name = "trap",
     .threads = false,
     .status = "signal",
     .code = 4,
     .output = "before\n"},
    {.name = "uncaught",
     .threads = false,
     .status = "signal",
     .code = 4,
     .output = ""},
    {.name = "recursion",
     .threads = false,
     .status = "signal",
     .code = 11,
     .output = ""},
    {.name = "threads",
     .threads = true,
     .status = "ok",
     .code = 0,
     .output = "200000 400000 500000\n"},
    {.name = "thread-exceptions",
     .threads = true,
     .status = "ok",
     .code = 7,
     .output = "42\n"},
    /* (the first module again, after everything that ended badly) */
    {.name = "basics-again",
     .threads = false,
     .status = "ok",
     .code = -1,
     .output = "argument 1: one\nargument 2: two words\ninput: a line of "
               "input\n0.33333333333333333333\nsum 820\n"},
    /* v++'s code with threads: atomics, thread-local storage, exceptions */
    {.name = "threads-O0",
     .threads = true,
     .status = "ok",
     .code = 0,
     .output = "200000 400000 500000\n",
     .source = "threads.c",
     .level = "-O0"},
    {.name = "threads-O2",
     .threads = true,
     .status = "ok",
     .code = 0,
     .output = "200000 400000 500000\n",
     .source = "threads.c",
     .level = "-O2"},
    {.name = "thread-exceptions-O0",
     .threads = true,
     .status = "ok",
     .code = 7,
     .output = "42\n",
     .source = "thread-exceptions.cpp",
     .level = "-O0"},
    {.name = "thread-exceptions-O2",
     .threads = true,
     .status = "ok",
     .code = 7,
     .output = "42\n",
     .source = "thread-exceptions.cpp",
     .level = "-O2"},
    {.name = "std-thread-O0",
     .threads = true,
     .status = "ok",
     .code = 0,
     .output = "84000 1008 16 7\n",
     .source = "std-thread.cpp",
     .level = "-O0"},
    {.name = "std-thread-O2",
     .threads = true,
     .status = "ok",
     .code = 0,
     .output = "84000 1008 16 7\n",
     .source = "std-thread.cpp",
     .level = "-O2"},
}};

/* what one width's run left: the launcher's line per program, or why there is none */
struct Width {
    Host host = {};
    char *work = nullptr;
    std::array<char *, programs.size()> link_error = {};
    std::array<char *, programs.size()> status = {};
    std::array<int, programs.size()> code = {};
};

struct Context {
    std::array<Width, 2> widths{};
};

Host suite_host;
char *suite_linker, *suite_compiler;
FixtureRef<Context> runs;

const char *object_name(const Program &p)
{
    if (!strcmp(p.name, "basics-again"))
        return "basics";
    return p.name;
}

/* a command run in the width's directory, its output in LOG; what it said when it failed */
char *tool_run(const Width &w, const char *what, const char *log,
               common::vector<char *> *a)
{
    a->push_back(nullptr);
    int log_fd = port::file_create(log);
    int status = port::process_run_in((*a)[0], a->data(), w.work, log_fd);
    port::file_close(log_fd);
    if (!status)
        return nullptr;
    size_t n = 0;
    return text_format("%s failed: %.400s", what,
                       text_or_empty(file_text(log, &n)));
}

/* v++'s object of the program's source */
char *program_compile(const Width &w, const Program &p, const char *target,
                      const char *object)
{
    const Host &h = w.host;
    common::vector<char *> a;
    a.push_back(suite_compiler);
    a.push_back(text_format("--target=%s-unknown-emscripten", target));
    for (const char *flag :
         {"-c", "-w", "-pthread", "-fwasm-exceptions", p.level})
        a.push_back(text_dup(flag));
    for (const char *directory :
         {"include/compat", "include/c++/v1", "include"}) {
        a.push_back(text_dup("-isystem"));
        a.push_back(text_format("%s/%s", h.wasm_sysroot, directory));
    }
    a.push_back(
        text_format("%s/src/test/wasm-runtime/%s", h.source_root, p.source));
    a.push_back(text_dup("-o"));
    a.push_back(text_dup(object));
    return tool_run(w, "compile", text_format("%s/%s.log", w.work, p.name), &a);
}

/* link every program of the width, run them in one node process, read the results */
void width_run(Width &w, const char *target)
{
    w.host = suite_host;
    const char *host_arch =
        expect_arch; /* (the probe sets it; this suite runs for the host) */
    host_probe_wasm(&w.host, target);
    expect_arch = host_arch;
    const Host &h = w.host;
    w.work =
        text_format("%s/build/vtest-wasm-runtime/%s", h.source_root, target);
    port::tree_make(w.work);
    char *manifest = text_format("%s/manifest", w.work);
    char *results = text_format("%s/results.tsv", w.work);
    char *input = text_format("%s/input", w.work);
    if (FILE *f = fopen(input, "w")) {
        fputs("a line of input\n", f);
        fclose(f);
    }
    FILE *m = fopen(manifest, "w");
    if (!m)
        return;
    for (size_t i = 0; i < programs.size(); i++) {
        const Program &p = programs[i];
        char *image = text_format("%s/%s.wasm", w.work, p.name);
        char *object = text_format("%s/src/test/wasm-runtime/%s.%s.o",
                                   h.source_root, object_name(p), target);
        if (p.source) {
            object = text_format("%s/%s.o", w.work, p.name);
            w.link_error[i] = program_compile(w, p, target, object);
            if (w.link_error[i])
                continue;
        }
        common::vector<char *> a;
        a.push_back(suite_linker);
        a.push_back(text_dup("-m"));
        a.push_back(text_dup(target));
        a.push_back(text_dup("-o"));
        a.push_back(image);
        wasm_link_prefix(h, p.threads, &a);
        a.push_back(object);
        wasm_link_libraries(h, p.threads, true, &a);
        w.link_error[i] =
            tool_run(w, "link", text_format("%s/%s.link", w.work, p.name), &a);
        if (w.link_error[i])
            continue;
        /* (a second of time: only the program that never ends uses it up) */
        fprintf(m,
                "%s\x1f%s\x1f%s/%s.out\x1f%s/%s.err\x1f%s\x1f%d\x1f%s\x1f"
                "one\x1ftwo words\n",
                p.name, image, w.work, p.name, w.work, p.name, input, 1000,
                image);
    }
    fclose(m);
    unlink(results);
    wasm_launcher_run(h.node, h.wasm_launcher, h.wasm_bits,
                      h.wasm_pthread_layout, manifest, results);
    size_t n = 0;
    char *text = file_text(results, &n);
    if (!text)
        return;
    for (char *line = text, *end = nullptr; (end = strchr(line, '\n'));
         line = end + 1) {
        *end = 0;
        char *rest = line;
        char *id = strsep(&rest, "\t");
        char *state = strsep(&rest, "\t");
        char *code = strsep(&rest, "\t");
        for (size_t i = 0; id && state && code && i < programs.size(); i++)
            if (!strcmp(programs[i].name, id)) {
                w.status[i] = text_dup(state);
                w.code[i] = atoi(code);
            }
    }
}

const char *runs_up(FixtureFrame &, Context &c)
{
    width_run(c.widths[0], "wasm32");
    width_run(c.widths[1], "wasm64");
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    const Context &c = instance.get(runs);
    const char *target = instance.value("target");
    const Width &w = c.widths[static_cast<size_t>(!strcmp(target, "wasm64"))];
    size_t at = 0;
    for (size_t i = 0; i < programs.size(); i++)
        if (!strcmp(programs[i].name, instance.test))
            at = i;
    const Program &p = programs[at];
    if (w.link_error[at])
        return text_dup(w.link_error[at]);
    char *err_path = text_format("%s/%s.err", w.work, p.name);
    size_t n = 0;
    char *err = file_text(err_path, &n);
    if (!w.status[at])
        return text_dup("the launcher wrote no result for it");
    int want = p.code;
    if (want < 0)
        want = w.host.wasm_bits / 8;
    if (strcmp(w.status[at], p.status) || w.code[at] != want)
        return text_format("%s %d, expected %s %d: %.300s", w.status[at],
                           w.code[at], p.status, want, text_or_empty(err));
    char *out = file_text(text_format("%s/%s.out", w.work, p.name), &n);
    if (strcmp(text_or_empty(out), p.output))
        return text_format("output differs: %.300s", text_or_empty(out));
    if (!strcmp(p.name, "basics") &&
        strcmp(text_or_empty(err), "to standard error\n"))
        return text_format("standard error differs: %.300s",
                           text_or_empty(err));
    return nullptr;
}

/* the toolchain's program beside this one */
char *tool_beside(const char *name)
{
    std::array<char, 4096> self = {};
    if (port::process_executable(self.data(), self.size()) > 0)
        if (char *slash = port::path_last_separator(self.data())) {
            *slash = 0;
            return text_format("%s/%s", self.data(), name);
        }
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    runs = collector.fixtures().add<Context, runs_up>("runs", FixtureSuite);
    /* the linker: --linker's (suite.cpp hands it on as VTEST_LINKER), else the vlink beside this program */
    const char *why = nullptr;
    if (const char *other = getenv("VTEST_LINKER")) {
        suite_linker = tool_path(other);
        if (!suite_linker)
            why = "the linker of --linker is not on PATH";
    } else {
        suite_linker = tool_beside("vlink");
    }
    suite_compiler = tool_beside("v++");
    const char *host_arch =
        expect_arch; /* (the probe sets it; this suite runs for the host) */
    for (const char *target : {"wasm32", "wasm64"}) {
        Host probe = h;
        host_probe_wasm(&probe, target);
        if (!why && !host_has_native_runtime(probe))
            why = "no emscripten sysroot or no node in work/ "
                  "(src/scripts/fetch-testsuites.sh emscripten node)";
    }
    expect_arch = host_arch;
    if (why) {
        collector.drop(text_format("wasm-runtime: %s", why));
    } else {
        for (const Program &p : programs)
            collector.test(p.name)
                .parametrize("target", {"wasm32", "wasm64"})
                .uses({runs});
    }
    return collector_run("wasm-runtime", collector, judge, nullptr, o, true);
}

Suite wasm_runtime_suite = {
    .name = "wasm-runtime",
    .covers = "src/test/wasm-runtime src/test/rt/wasm-run.mjs",
    .about = "the wasm targets' sysroot, link line and node launcher on "
             "objects clang compiled",
    .run = run_suite};
SuiteRegistration wasm_runtime_registration(&wasm_runtime_suite);

} // namespace

} // namespace vtest_suite
