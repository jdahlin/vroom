#include "msvc-run.h"
#include "collect.h"
#include "directive.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>
#include "port/fd.h"
#include "port/sync.h"

namespace vtest_suite
{

namespace
{

bool program_selectable(const char *source)
{
    const std::array<const char *, 7> excluded = {
        "__FILE__",   "assert",     "cxx-run-units", "source_location",
        "arm_neon.h", "arm_acle.h", "arm_sve.h"};
    bool selectable = true;
    for (const char *key : excluded)
        selectable &= !strstr(source, key);
    return selectable;
}

/* whether the Windows target has what the program needs (cxx-run-requires) */
bool target_meets(const char *source, const char *cpu)
{
    char *needs = directive_text(source, "cxx-run-requires");
    if (!needs)
        return true;
    if (!strncmp(needs, "cpu=", 4))
        return !strcmp(needs + 4, cpu);
    if (!strncmp(needs, "os=", 3))
        return !strcmp(needs + 3, "windows");
    return strcmp(needs, "os!=windows") != 0;
}

/* why the program is not for the Windows target, by its `//% requires` and `//% skip` (null: it is).
   Both runners compile at -O1 */
char *target_unmet(const char *source, const char *path, const char *cpu)
{
    DirectiveSpec spec;
    char *error = nullptr;
    if (!directives_parse(source, path, &spec, &error))
        return nullptr; /* (an error is the cxx-run suite's to report) */
    Host host = {};
    host.cpu = cpu;
    host.os = "windows";
    host.native_triple = text_format("%s-pc-windows-msvc", cpu);
    Options options = {};
    options.level = "1";
    return directive_unmet(spec, host, options);
}

struct Program {
    char *stem = nullptr;
    char *directory = nullptr; /* below the source root */
};

/* DIRECTORY's programs the job can run, those of the names in SHADOW left out */
void programs_add(const char *root, const char *directory, const char *cpu,
                  const common::vector<char *> &shadow,
                  common::vector<Program> *out)
{
    char **names = nullptr;
    int n =
        directory_names(text_format("%s/%s", root, directory), ".cpp", &names);
    for (int i = 0; i < n; i++) {
        bool shadowed = false;
        for (int k = 0; k < std::ssize(shadow); k++)
            shadowed |= !strcmp(shadow[k], names[i]);
        char *source = file_text(
            text_format("%s/%s/%s", root, directory, names[i]), nullptr);
        if (shadowed || !source || !program_selectable(source) ||
            !target_meets(source, cpu))
            continue;
        Program &p = out->emplace_back();
        p.stem = text_dup(names[i]);
        *strrchr(p.stem, '.') = 0;
        p.directory = text_dup(directory);
    }
}

} // namespace

MsvcSelection msvc_run_select(const char *root, int count, const char *cpu)
{
    /* as the cxx-run suite: a program of run-msvc (the Microsoft ABI's values)
       in place of run's of the same name */
    char **twins = nullptr;
    int n = directory_names(text_format("%s/src/test/cxx/run-msvc", root),
                            ".cpp", &twins);
    common::vector<char *> shadow;
    for (int i = 0; i < n; i++)
        shadow.push_back(twins[i]);
    common::vector<Program> kept;
    programs_add(root, "src/test/cxx/run-msvc", cpu, {}, &kept);
    programs_add(root, "src/test/cxx/run", cpu, shadow, &kept);
    int step = std::max(1, static_cast<int>(kept.size()) / std::max(count, 1));
    MsvcSelection s = {.sources = text_dup(""), .expected = text_dup("")};
    for (int i = 0; i < std::ssize(kept); i += step) {
        const Program &p = kept[i];
        char *path = text_format("%s/%s.cpp", p.directory, p.stem);
        char *source = file_text(text_format("%s/%s", root, path), nullptr);
        /* (left out here and not of `kept`: the sample stays the same
           programs when one of them gets a skip) */
        if (target_unmet(source, path, cpu))
            continue;
        common::vector<char *> flags;
        run_flag_words(source, path, &flags);
        s.sources = text_format("%s%s %s", s.sources, p.stem, path);
        for (int f = 0; f < std::ssize(flags); f++)
            s.sources = text_format("%s %s", s.sources, flags[f]);
        s.sources = text_format("%s\n", s.sources);
        Expectation e;
        char *expect =
            text_format("%s/%s/%s.windows.expect", root, p.directory, p.stem);
        if (!file_exists(expect))
            expect = text_format("%s/%s/%s.expect", root, p.directory, p.stem);
        expectation_read(expect, &e);
        s.expected = text_format("%s%s %d\n", s.expected, p.stem, e.exit_code);
        s.count++;
    }
    return s;
}

int msvc_run_judge(const char *results, char **report)
{
    const std::array<const char *, 5> failures = {"FAIL", "LINK", "COMPILE",
                                                  "CRASH", "EMPTY"};
    int pass = 0, failed = 0;
    char *out = text_dup("");
    char *copy = text_dup(results);
    for (char *rest = copy, *line = nullptr; (line = strsep(&rest, "\n"));) {
        size_t word = strcspn(line, " \t\r");
        if (word == 4 && !strncmp(line, "PASS", word))
            pass++;
        for (const char *failure : failures) {
            if (word != strlen(failure) || strncmp(line, failure, word) != 0)
                continue;
            out = text_format("%s%s\n", out, line);
            failed++;
        }
    }
    *report = text_format("%smsvc-run-tests: %d pass, %d failed\n", out, pass,
                          failed);
    /* (no result at all: the job ran nothing) */
    if (failed || !pass)
        return 1;
    return 0;
}

static bool text_write(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f)
        return false;
    const bool written = fputs(text, f) >= 0;
    return !fclose(f) && written;
}

char *msvc_run_verdict(const char *name, const port::ChildExit &how, int want)
{
    if (how.signal)
        return text_format("FAIL  %s crashed (%d) want %d\n", name, how.signal,
                           want);
    if ((how.code & 255) != want)
        return text_format("FAIL  %s exit %d want %d\n", name, how.code, want);
    return text_format("PASS  %s\n", name);
}

/* a process of the pool, its output in LOG */
struct PoolJob {
    common::vector<char *> argv; /* null-terminated */
    char *log = nullptr;
    port::ChildProcess child;
    port::ChildExit how;
    bool started = false;
    bool ended = false;
};

/* every job of JOBS, WIDTH at a time; one that takes over a minute is ended */
static void pool_run(common::vector<PoolJob> *jobs, int width)
{
    constexpr int limit_milliseconds = 60000;
    const int count = static_cast<int>(std::ssize(*jobs));
    for (int first = 0; first < count; first += width) {
        const int last = std::min(first + width, count);
        for (int i = first; i < last; i++) {
            PoolJob &job = (*jobs)[i];
            const int in = port::file_open_read(port::NULL_DEVICE);
            const int out = port::file_create(job.log);
            job.started =
                port::process_start(job.argv[0], job.argv.data(), &job.child,
                                    nullptr, in, out, out);
            port::file_close(in);
            port::file_close(out);
        }
        for (int i = first; i < last; i++) {
            PoolJob &job = (*jobs)[i];
            if (!job.started)
                continue;
            job.ended =
                port::process_wait(&job.child, limit_milliseconds, &job.how);
            if (!job.ended)
                port::process_kill(&job.child);
        }
    }
}

/* the line of LOG that names an error, else its first */
static char *error_line(const char *log)
{
    char *said = file_text(log, nullptr);
    if (!said)
        return text_dup("");
    const char *line = strstr(said, "error");
    if (!line)
        return text_format("%.*s", static_cast<int>(strcspn(said, "\r\n")),
                           said);
    while (line > said && line[-1] != '\n')
        line--;
    return text_format("%.*s", static_cast<int>(strcspn(line, "\r\n")), line);
}

struct Expected {
    char *name = nullptr;
    int status = 0;
};

/* the programs of DIRECTORY (emit-arm64's archive) linked, run and judged */
static int programs_run(const char *directory, const char *linker,
                        const char *runtime, int width)
{
    char *expected =
        file_text(text_format("%s/expected.txt", directory), nullptr);
    char *results =
        file_text(text_format("%s/compile.txt", directory), nullptr);
    if (!expected || !results) {
        fprintf(stderr, "vtest msvc-run: %s is not emit-arm64's archive\n",
                directory);
        return 2;
    }
    const char *refused = results;
    common::vector<Expected> programs;
    common::vector<PoolJob> links;
    for (char *rest = expected, *line = nullptr;
         (line = strsep(&rest, "\n"));) {
        char *space = strchr(line, ' ');
        if (!space)
            continue;
        *space = 0;
        char *object = text_format("%s/%s.obj", directory, line);
        if (!file_exists(object)) {
            if (!strstr(refused, text_format("COMPILE  %s ", line)))
                results = text_format("%sEMPTY  %s no object\n", results, line);
            continue;
        }
        programs.push_back({.name = line, .status = atoi(space + 1)});
        PoolJob job;
        job.log = text_format("%s/%s.link", directory, line);
        for (char *argument : {text_dup(linker), text_dup("/nologo"),
                               text_format("/OUT:%s/%s.exe", directory, line),
                               text_dup("/SUBSYSTEM:CONSOLE"), object})
            job.argv.push_back(argument);
        for (const char *library :
             {"msvcrt.lib", "vcruntime.lib", "ucrt.lib", "kernel32.lib",
              "oldnames.lib", "legacy_stdio_definitions.lib", runtime})
            job.argv.push_back(text_dup(library));
        job.argv.push_back(nullptr);
        links.push_back(job);
    }
    pool_run(&links, width);
    common::vector<PoolJob> runs;
    common::vector<Expected> linked;
    for (int i = 0; i < std::ssize(programs); i++) {
        const PoolJob &link = links[i];
        const char *name = programs[i].name;
        if (!link.ended || link.how.code || link.how.signal) {
            results = text_format("%sLINK  %s exit %d %s\n", results, name,
                                  link.how.code, error_line(link.log));
            continue;
        }
        PoolJob job;
        job.log = text_format("%s/%s.out", directory, name);
        job.argv.push_back(text_format("%s/%s.exe", directory, name));
        job.argv.push_back(nullptr);
        runs.push_back(job);
        linked.push_back(programs[i]);
    }
    pool_run(&runs, width);
    for (int i = 0; i < std::ssize(linked); i++) {
        const char *line = nullptr;
        if (runs[i].ended)
            line =
                msvc_run_verdict(linked[i].name, runs[i].how, linked[i].status);
        else
            line =
                text_format("FAIL  %s did not start or end\n", linked[i].name);
        results = text_format("%s%s", results, line);
    }
    char *report = nullptr;
    const int status = msvc_run_judge(results, &report);
    fputs(report, stdout);
    return status;
}

/* the headers a program is compiled with (src/ci-tests.cmake, msvc.archives), as
   msvc-run-tests.ps1's: libc++'s, clang's, then the runner's */
static void arm64_header_flags(common::vector<char *> *argv)
{
    for (const char *flag : {"-isystem", "build/msvc-libcxx/v1", "-isystem",
                             "build/msvc-clang-include"})
        argv->push_back(text_dup(flag));
    for (int i = 0;; i++) {
        char *directory = text_format("build/msvc-win/%d", i);
        if (!file_exists(directory))
            return;
        argv->push_back(text_dup("-isystem"));
        argv->push_back(directory);
    }
}

/* the programs of SOURCES (MsvcSelection) as DIRECTORY/NAME.obj; false: a file could not be written */
static bool arm64_objects_write(const char *compiler, const char *sources,
                                const char *directory)
{
    common::vector<PoolJob> compiles;
    common::vector<char *> names;
    char *copy = text_dup(sources);
    for (char *rest = copy, *line = nullptr; (line = strsep(&rest, "\n"));) {
        char *path = strchr(line, ' ');
        if (!path)
            continue;
        *path++ = 0;
        names.push_back(line);
        PoolJob &job = compiles.emplace_back();
        job.log = text_format("%s/%s.log", directory, line);
        for (const char *word : {compiler, "--target=aarch64-pc-windows-msvc",
                                 "-std=c++20", "-w", "-O1"})
            job.argv.push_back(text_dup(word));
        arm64_header_flags(&job.argv);
        job.argv.push_back(text_dup("-c"));
        /* (the source, then its own flags: no shell reads them, one has a digit separator's quote) */
        for (char *word = nullptr; (word = strsep(&path, " "));)
            if (*word)
                job.argv.push_back(word);
        job.argv.push_back(text_dup("-o"));
        job.argv.push_back(text_format("%s/%s.obj", directory, line));
        job.argv.push_back(nullptr);
    }
    pool_run(&compiles, static_cast<int>(port::online_cpus()));
    char *refused = text_dup("");
    for (int i = 0; i < std::ssize(compiles); i++) {
        const PoolJob &job = compiles[i];
        if (!job.ended)
            refused = text_format("%sCOMPILE  %s did not start or end\n",
                                  refused, names[i]);
        else if (job.how.code || job.how.signal)
            refused = text_format("%sCOMPILE  %s %s\n", refused, names[i],
                                  error_line(job.log));
        remove(job.log);
    }
    fputs(refused, stdout);
    return text_write(text_format("%s/compile.txt", directory), refused);
}

int msvc_run_main(int argc, char **argv)
{
    const char *usage =
        "usage: vtest --msvc-run emit TGZ [-n N] | emit-arm64 TGZ [-n N] | "
        "run DIRECTORY LINKER RUNTIME [-j N] | judge RESULTS\n";
    if (argc < 4) {
        fputs(usage, stderr);
        return 2;
    }
    const bool arm64 = !strcmp(argv[2], "emit-arm64");
    if (arm64 || !strcmp(argv[2], "emit")) {
        int count = 100;
        for (int i = 4; i + 1 < argc; i++)
            if (!strcmp(argv[i], "-n"))
                count = atoi(argv[i + 1]);
        const char *cpu = "x86_64";
        if (arm64)
            cpu = "aarch64";
        MsvcSelection s = msvc_run_select(".", count, cpu);
        char *directory = text_format("%s.dir", argv[3]);
        if (system(text_format("rm -rf '%s' && mkdir -p '%s'", directory,
                               directory)))
            return 1;
        if (!text_write(text_format("%s/sources.txt", directory), s.sources) ||
            !text_write(text_format("%s/expected.txt", directory), s.expected))
            return 1;
        const char *slash = strrchr(argv[0], '/');
        if (arm64 &&
            (!slash ||
             !arm64_objects_write(text_format("%.*s/v++",
                                              static_cast<int>(slash - argv[0]),
                                              argv[0]),
                                  s.sources, directory)))
            return 1;
        if (system(text_format("tar -czf '%s' -C '%s' . && rm -rf '%s'",
                               argv[3], directory, directory)))
            return 1;
        printf("%d sources selected\n", s.count);
        return 0;
    }
    if (!strcmp(argv[2], "run") && argc >= 6) {
        int width = 8;
        if (argc >= 8 && !strcmp(argv[6], "-j"))
            width = std::max(atoi(argv[7]), 1);
        return programs_run(argv[3], argv[4], argv[5], width);
    }
    if (!strcmp(argv[2], "judge")) {
        size_t length = 0;
        char *results = file_text(argv[3], &length);
        if (!results) {
            fprintf(stderr, "vtest msvc-run: cannot read %s\n", argv[3]);
            return 2;
        }
        char *report = nullptr;
        int status = msvc_run_judge(results, &report);
        fputs(report, stdout);
        return status;
    }
    fputs(usage, stderr);
    return 2;
}

} // namespace vtest_suite
