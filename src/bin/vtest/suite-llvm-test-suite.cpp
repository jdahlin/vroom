// The llvm-test-suite suite: generated-code speed against clang.  Ten programs of llvm-test-suite's
// SingleSource/Benchmarks (work/testsuites/llvm-test-suite, src/scripts/fetch-testsuites.sh llvm-test-suite;
// VROOM_WORK names another work directory) are compiled by v++ at the level of -O, linked by clang
// (so only the generated code differs), run under `perf stat`, and judged twice: the output is the
// suite's reference output, and the instructions retired (user mode) are at most LIMIT times what clang
// -O1/-O2 retired, kept in src/scripts/llvm-test-suite/clang-OL.json (measured once on a quiet machine).
// The limits are the rows of PROGRAMS: a gap that closes gets its row lowered in the same change, so the
// suite is a ratchet.  Without perf, a program, clang or the work directory the suite fails (it is not in
// CI: it needs work/).
#include "check.h"
#include "collector.h"
#include "collect.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

/* a benchmark, and the most instructions it may take at -O1 as a ratio to clang's; md5: the clang build's
   output of a Polybench program, whose own reference is a hash made another way */
struct Program {
    const char *name = nullptr;
    double limit = 0;
    const char *md5 = nullptr;
};

const auto PROGRAMS = std::to_array<Program>({
    {.name = "Dhrystone/dry", .limit = 1.12},
    {.name = "Stanford/Puzzle", .limit = 1.27},
    {.name = "Stanford/Treesort", .limit = 1.12},
    {.name = "McGill/chomp", .limit = 1.32},
    {.name = "Misc/richards_benchmark", .limit = 1.33},
    {.name = "Misc/mandel", .limit = 1.25},
    {.name = "BenchmarkGame/n-body", .limit = 1.05},
    {.name = "BenchmarkGame/spectral-norm", .limit = 1.08},
    {.name = "Polybench/linear-algebra/kernels/mvt/mvt",
     .limit = 1.22,
     .md5 = "ccab35356cdee87b7c30bff4c0e9179f"},
    {.name = "Adobe-C++/loop_unroll", .limit = 1.35},
});

struct SpeedContext {
    char *sources = nullptr; /* .../SingleSource/Benchmarks */
    char *scratch = nullptr;
    char *clang_json = nullptr; /* the file's text */
    char *compiler = nullptr;   /* v++ */
    int level = 1;
};

SpeedContext speed;

char *file_read(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return nullptr;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = static_cast<char *>(calloc(static_cast<size_t>(n) + 1, 1));
    if (text &&
        fread(text, 1, static_cast<size_t>(n), f) != static_cast<size_t>(n))
        text[0] = 0;
    fclose(f);
    return text;
}

/* the number after `"KEY":` in the first object after `"NAME": {` of the reference file */
double clang_counter(const char *name, const char *key)
{
    char *needle = text_format("\"SingleSource/Benchmarks/%s\": {", name);
    const char *at = strstr(speed.clang_json, needle);
    free(needle);
    if (!at)
        return 0;
    char *k = text_format("\"%s\": ", key);
    const char *v = strstr(at, k);
    free(k);
    if (!v)
        return 0;
    return atof(strchr(v, ':') + 1);
}

/* the instructions:u of a `perf stat -x,` file */
double perf_instructions(const char *path)
{
    char *text = file_read(path);
    if (!text)
        return 0;
    const char *at = strstr(text, "instructions:u");
    double n = 0;
    if (at) {
        const char *line = at;
        while (line > text && line[-1] != '\n')
            line--;
        n = atof(line);
    }
    free(text);
    return n;
}

char *judge_speed(void *, const Instance &instance)
{
    const char *name = instance.test;
    int index = instance.index;
    const Program &program = PROGRAMS[static_cast<size_t>(index)];
    bool cxx = strstr(name, "-C++") || strstr(name, "Adobe-C++");
    const char *extension = "c";
    if (cxx)
        extension = "cpp";
    char *base = text_format("%s/%s", speed.sources, name);
    char *object = text_format("%s/%d.o", speed.scratch, index);
    char *exe = text_format("%s/%d.exe", speed.scratch, index);
    char *perf = text_format("%s/%d.perf", speed.scratch, index);
    char *out = text_format("%s/%d.out", speed.scratch, index);
    char *command = nullptr;

    unlink(perf);
    const char *extra = "";
    char *polybench = nullptr;
    if (strstr(name, "Polybench/")) {
        polybench =
            text_format("-I %s/Polybench/utilities -DPOLYBENCH_DUMP_ARRAYS "
                        "-DFP_ABSTOLERANCE=1e-5",
                        speed.sources);
        extra = polybench;
    }
    if (cxx)
        command =
            text_format("%s -O%d -w -x c++ -stdlib=libc++ -c %s.%s -o %s 2>&1",
                        speed.compiler, speed.level, base, extension, object);
    else
        command = text_format(
            "%s -O%d -w -Wno-implicit-int -std=gnu17 %s -c %s.%s -o %s 2>&1",
            speed.compiler, speed.level, extra, base, extension, object);
    if (system(command))
        return text_format("v++ cannot compile %s.%s", base, extension);
    free(command);
    const char *linker = "clang";
    if (cxx)
        linker = "clang++";
    command =
        text_format("%s %s -stdlib=libc++ -lm -o %s 2>&1", linker, object, exe);
    if (system(command))
        return text_format("clang cannot link %s", object);
    free(command);
    /* (lit's reference outputs end with the program's exit status) */
    command = text_format(
        "cd %s && perf stat -x, -e instructions:u -o %s -- %s > %s 2> %s.err"
        " && echo 'exit 0' >> %s",
        speed.scratch, perf, exe, out, out, out);
    if (system(command))
        return text_format("%s exits with a failure status", name);
    free(command);
    if (polybench) {
        /* Polybench dumps its arrays on stderr and the suite's reference is a hash of them that
           no tool here computes the same way: the row's md5 is that of what
           the clang build prints (the full data set) */
        const char *sum = program.md5;
        command = text_format(
            "test \"$(md5sum < %s.err | cut -d' ' -f1)\" = \"%s\"", out, sum);
        if (!sum || system(command))
            return text_format("%s: its output is not the md5 of its row",
                               name);
    } else {
        command = text_format("cmp -s %s %s.reference_output", out, base);
        if (system(command))
            return text_format("%s: output differs from %s.reference_output",
                               name, base);
    }
    free(command);
    double instructions = perf_instructions(perf);
    double reference = clang_counter(name, "instructions");
    if (instructions <= 0 || reference <= 0)
        return text_format(
            "%s: no instruction count (perf, or no clang reference)", name);
    double ratio = instructions / reference;
    double limit = program.limit;
    fprintf(stderr, "%-44s %6.2fx clang's instructions (limit %.2f)\n", name,
            ratio, limit);
    if (ratio > limit)
        return text_format(
            "%s: %.2fx clang's instructions, over its limit %.2f", name, ratio,
            limit);
    return nullptr;
}

int run_speed(const Host &h, const Options &o)
{
    speed.level = atoi(o.level + 2); /* "-O1" */
    char *root = work_directory(h);
    speed.sources = text_format(
        "%s/testsuites/llvm-test-suite/SingleSource/Benchmarks", root);
    struct stat st = {};
    if (stat(speed.sources, &st)) {
        fprintf(stderr,
                "no %s: src/scripts/fetch-testsuites.sh llvm-test-suite\n",
                speed.sources);
        return 1;
    }
    speed.clang_json =
        file_read(text_format("%s/src/scripts/llvm-test-suite/clang-O%d.json",
                              h.source_root, speed.level));
    if (!speed.clang_json || speed.level != 1) {
        fprintf(stderr,
                "needs src/scripts/llvm-test-suite/clang-O%d.json, and limits "
                "for -O%d: none\n",
                speed.level, speed.level);
        return 1;
    }
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    speed.scratch = text_format("%s/llvm-test-suite", scratch);
    char *make = text_format("mkdir -p '%s'", speed.scratch);
    if (system(make))
        return 1;
    /* (the programs run with it as their directory: an absolute path) */
    speed.scratch = realpath(speed.scratch, nullptr);
    if (!speed.scratch)
        return 1;
    const char *bin = getenv("VCC_BIN");
    if (bin && *bin)
        speed.compiler = text_format("%s/v++", bin);
    else
        speed.compiler = text_format("%s/build/linux/src/v++", h.source_root);
    Collector collector;
    for (const Program &p : PROGRAMS)
        collector.test(p.name);
    return collector_run("llvm-test-suite", collector, judge_speed, nullptr, o,
                         true);
}

Suite speed_suite = {
    .name = "llvm-test-suite",
    .about = "generated code vs clang: instructions of llvm-test-suite's "
             "benchmarks under limits (work/, perf; -O 1)",
    .run = run_speed};
SuiteRegistration speed_registration(&speed_suite);

} // namespace

} // namespace vtest_suite
