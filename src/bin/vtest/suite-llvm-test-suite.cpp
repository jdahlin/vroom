// The llvm-test-suite suite: the standard set of generated-code speed benchmarks (doc/TESTING.md, "Generated-code
// speed").  The programs are rows of PROGRAMS, in groups by the kind of work; their sources are llvm-test-suite's
// (work/testsuites/llvm-test-suite, src/scripts/fetch-testsuites.sh llvm-test-suite; VROOM_WORK names another work
// directory).  v++ compiles and links each at the level of -O (0, 1 or 2), it runs under `perf stat`, and it is
// judged twice: what it prints is what clang's build prints, and the instructions it retires (user mode) are at most
// LIMIT times those of clang's build at the same level.  The limits are a ratchet: a gap that closes gets its row
// lowered in the same change.  Cycles are reported and not judged, since other work on the machine moves them.
//
// clang's side is REFERENCES (suite-llvm-test-suite-references.h), which `--bless` measures again and writes: the one
// mode that runs clang.  `--vflags=-fvir-passes=-NAME` shows what the pass NAME is worth.
//
// The suite is not in CI: it needs work/ and perf, and fails without them.
#include "check.h"
#include "collector.h"
#include "common/digest.h"
#include "suite-llvm-test-suite-references.h"
#include <algorithm>
#include <array>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

constexpr int LEVELS = speed_reference::LEVELS;

struct Program {
    const char *group = nullptr;
    /* below llvm-test-suite: a source file, or a directory (every source in it is the program) */
    const char *path = nullptr;
    const char *flags = "";
    const char *left_out = ""; /* sources in the directory of another program */
    const char *arguments = "";
    const char *input = nullptr; /* the file its standard input comes from */
    /* the most instructions at -O0, -O1 and -O2, as a ratio to clang's at the same level */
    std::array<double, LEVELS> limits = {};
};

constexpr const char *POLYBENCH_FLAGS =
    "-I../../../utilities -DPOLYBENCH_DUMP_ARRAYS -DFP_ABSTOLERANCE=1e-5";
constexpr const char *FREEBENCH_FLAGS =
    "-DVERSION='\"1.00\"' -DCOMPDATE='\"today\"' -DCFLAGS='\"\"' "
    "-DHOSTNAME='\"host\"'";

const auto PROGRAMS = std::to_array<Program>({
    {.group = "branches",
     .path = "SingleSource/Benchmarks/Dhrystone/dry.c",
     .limits = {1.02, 0.54, 1.03}},
    {.group = "branches",
     .path = "SingleSource/Benchmarks/Stanford/Puzzle.c",
     .limits = {1.03, 1.08, 1.09}},
    {.group = "branches",
     .path = "SingleSource/Benchmarks/McGill/chomp.c",
     .limits = {0.82, 1.29, 1.40}},
    {.group = "branches",
     .path = "SingleSource/Benchmarks/McGill/queens.c",
     .limits = {0.98, 0.96, 0.99}},
    {.group = "branches",
     .path = "MultiSource/Benchmarks/FreeBench/fourinarow",
     .flags = FREEBENCH_FLAGS,
     .arguments = "test.in",
     .limits = {0.91, 0.85, 1.36}},
    {.group = "branches",
     .path = "MultiSource/Benchmarks/Fhourstones",
     .flags = "-DUNIX -DTRANSIZE=1050011 -DPROBES=8 -DREPORTPLY=8",
     .input = "input",
     .limits = {0.97, 1.09, 1.16}},
    {.group = "memory",
     .path = "SingleSource/Benchmarks/Stanford/Treesort.c",
     .limits = {0.99, 1.17, 1.20}},
    {.group = "memory",
     .path = "SingleSource/Benchmarks/Misc/richards_benchmark.c",
     .limits = {0.99, 1.11, 1.17}},
    {.group = "memory",
     .path = "MultiSource/Benchmarks/Olden/health",
     .flags = "-DTORONTO",
     .arguments = "9 20 1",
     .limits = {1.03, 1.05, 1.09}},
    {.group = "memory",
     .path = "MultiSource/Benchmarks/Olden/perimeter",
     .flags = "-DTORONTO",
     .arguments = "10",
     .limits = {0.97, 1.04, 1.05}},
    {.group = "memory",
     .path = "MultiSource/Benchmarks/Ptrdist/ks",
     .arguments = "KL-4.in",
     .limits = {0.98, 1.18, 1.18}},
    {.group = "memory",
     .path = "MultiSource/Benchmarks/Ptrdist/yacr2",
     .flags = "-DTODD",
     .arguments = "input2.in",
     .limits = {0.98, 1.19, 1.19}},
    {.group = "loops",
     .path = "SingleSource/Benchmarks/BenchmarkGame/n-body.c",
     .limits = {0.88, 0.96, 1.17}},
    {.group = "loops",
     .path = "SingleSource/Benchmarks/BenchmarkGame/spectral-norm.c",
     .limits = {1.08, 0.99, 1.26}},
    {.group = "loops",
     .path = "SingleSource/Benchmarks/Misc/mandel.c",
     .limits = {0.98, 1.15, 1.15}},
    {.group = "loops",
     .path = "SingleSource/Benchmarks/Misc/himenobmtxpa.c",
     .limits = {0.80, 1.27, 1.31}},
    {.group = "loops",
     .path = "SingleSource/Benchmarks/Linpack/linpack-pc.c",
     .limits = {1.04, 1.06, 1.26}},
    {.group = "loops",
     .path =
         "SingleSource/Benchmarks/Polybench/linear-algebra/kernels/mvt/mvt.c",
     .flags = POLYBENCH_FLAGS,
     .limits = {1.06, 1.08, 1.32}},
    {.group = "loops",
     .path = "MultiSource/Benchmarks/llubenchmark",
     .arguments = "-i 3000",
     .limits = {0.92, 1.03, 1.03}},
    {.group = "bits",
     .path = "SingleSource/Benchmarks/Misc-C++/bigfib.cpp",
     .limits = {0.69, 1.07, 1.07}},
    {.group = "bits",
     .path = "MultiSource/Benchmarks/Trimaran/enc-md5",
     .limits = {1.07, 1.27, 1.27}},
    {.group = "bits",
     .path = "MultiSource/Benchmarks/Trimaran/enc-3des",
     .limits = {1.05, 1.01, 1.01}},
    {.group = "bits",
     .path = "MultiSource/Benchmarks/Trimaran/enc-rc4",
     .limits = {1.08, 1.30, 1.64}},
    {.group = "c++",
     .path = "SingleSource/Benchmarks/Adobe-C++/loop_unroll.cpp",
     .limits = {1.01, 1.04, 1.24}},
    {.group = "c++",
     .path = "SingleSource/Benchmarks/Adobe-C++/functionobjects.cpp",
     .limits = {1.07, 1.17, 1.11}},
    {.group = "c++",
     .path =
         "SingleSource/Benchmarks/Adobe-C++/simple_types_loop_invariant.cpp",
     .limits = {1.02, 1.19, 1.68}},
    {.group = "c++",
     .path =
         "SingleSource/Benchmarks/Adobe-C++/simple_types_constant_folding.cpp",
     .limits = {1.03, 1.19, 2.38}},
    {.group = "c++",
     .path = "SingleSource/Benchmarks/Misc-C++/Large/ray.cpp",
     .limits = {0.96, 1.00, 1.02}},
    {.group = "c++",
     .path = "MultiSource/Benchmarks/tramp3d-v4",
     .flags = "-fno-exceptions -std=c++14",
     .arguments = "--cartvis 1.0 0.0 --rhomin 1e-8 -n 4 --domain 32 32 32",
     .limits = {0.97, 2.47, 3.17}},
    {.group = "programs",
     .path = "MultiSource/Applications/lua",
     .flags = "-DLUA_USE_POSIX",
     .left_out = "luac.c print.c",
     .arguments = "bench/binarytrees.lua 12",
     .limits = {0.98, 1.02, 1.07}},
    {.group = "programs",
     .path = "MultiSource/Applications/oggenc",
     .flags = "-fno-strict-aliasing -ffp-contract=off -DFMA_DISABLED=1",
     .arguments = "-Q -s 901820 -",
     .input = "tune",
     .limits = {1.05, 1.12, 1.15}},
    {.group = "programs",
     .path = "MultiSource/Benchmarks/MallocBench/espresso",
     .flags = "-DNOMEMOPT -std=gnu90",
     .arguments = "-t INPUT/largest.espresso"},
    {.group = "programs",
     .path = "MultiSource/Benchmarks/Ptrdist/bc",
     .input = "primes.b",
     .limits = {0.97, 1.12, 1.13}},
    {.group = "programs",
     .path = "MultiSource/Benchmarks/PAQ8p",
     .flags = "-DNOASM -DLLVM",
     .arguments = "-1 small.in",
     .limits = {0.92, 1.23, 1.98}},
});

struct SpeedContext {
    char *sources = nullptr;  /* llvm-test-suite */
    char *scratch = nullptr;  /* a directory per program below it */
    char *compiler = nullptr; /* v++ */
    const char *vflags = "";
    int level = 1;
};

SpeedContext speed;

struct Measurement {
    double instructions = 0, cycles = 0;
    std::array<char, 33> output = {}; /* the MD5 of what the program prints */
};

/* the last component of a row's path: the case's name */
const char *program_name(const Program &program)
{
    return strrchr(program.path, '/') + 1;
}

bool source_is_cxx(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcmp(dot, ".cpp") || !strcmp(dot, ".cc"));
}

bool source_is_c(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && !strcmp(dot, ".c");
}

/* the program's directory, and its sources by name (sorted: the link order is the same everywhere) */
bool program_sources(const Program &program, char **directory,
                     common::vector<char *> *names)
{
    char *path = text_format("%s/%s", speed.sources, program.path);
    struct stat st = {};
    if (!stat(path, &st) && !S_ISDIR(st.st_mode)) {
        char *slash = strrchr(path, '/');
        names->push_back(text_dup(slash + 1));
        *slash = 0;
        *directory = path;
        return true;
    }
    *directory = path;
    DIR *d = opendir(path);
    if (!d)
        return false;
    while (dirent *e = readdir(d))
        if ((source_is_c(e->d_name) || source_is_cxx(e->d_name)) &&
            !strstr(program.left_out, e->d_name))
            names->push_back(text_dup(e->d_name));
    closedir(d);
    std::sort(names->begin(), names->end(),
              [](const char *a, const char *b) { return strcmp(a, b) < 0; });
    return !names->empty();
}

/* the counter EVENT of a `perf stat -x,` file */
double perf_counter(const char *text, const char *event)
{
    const char *at = strstr(text, event);
    if (!at)
        return 0;
    while (at > text && at[-1] != '\n')
        at--;
    return atof(at);
}

/* build PROGRAM with COMPILER (a command and its own flags) at LEVEL and run it in a copy of its directory;
   null, or what went wrong */
char *program_measure(const Program &program, const char *c_compiler,
                      const char *cxx_compiler, int level, int index,
                      Measurement *result)
{
    char *directory = nullptr;
    common::vector<char *> names;
    if (!program_sources(program, &directory, &names))
        return text_format("%s: no sources", directory);
    char *work = text_format("%s/%d", speed.scratch, index);
    /* (the programs find their inputs in their directory, and some write there) */
    char *command = text_format("rm -rf '%s' && mkdir -p '%s' && cp -r '%s' "
                                "'%s/run' && chmod -R u+w '%s/run'",
                                work, work, directory, work, work);
    if (system(command))
        return text_format("cannot copy %s", directory);

    bool cxx = false;
    char *sources = text_dup("");
    for (const char *name : names) {
        cxx = cxx || source_is_cxx(name);
        sources = text_format("%s '%s'", sources, name);
    }
    const char *compiler = c_compiler;
    const char *language = "-std=gnu17 -Wno-implicit-int "
                           "-Wno-implicit-function-declaration";
    if (cxx) {
        compiler = cxx_compiler;
        language = "-stdlib=libc++";
    }
    command = text_format("cd '%s' && %s -O%d -w %s %s %s -lm -o '%s/program' "
                          "> '%s/build.log' 2>&1",
                          directory, compiler, level, language, program.flags,
                          sources, work, work);
    if (system(command))
        return text_format("does not build: %s/build.log", work);

    const char *input = "/dev/null";
    if (program.input)
        input = program.input;
    command = text_format(
        "cd '%s/run' && perf stat -x, -e instructions:u,cycles:u -o ../perf "
        "-- ../program %s < '%s' > ../out 2> ../err",
        work, program.arguments, input);
    if (system(command))
        return text_format("exits with a failure status: %s/err", work);
    command = text_format("cd '%s' && cat out err > output && rm -r run", work);
    if (system(command))
        return text_format("cannot collect the output in %s", work);

    size_t length = 0;
    char *output = file_text(text_format("%s/output", work), &length);
    char *counters = file_text(text_format("%s/perf", work), nullptr);
    if (!output || !counters)
        return text_format("no output or no counters in %s", work);
    std::array<uint8_t, 16> digest = {};
    common::digest_md5(output, length, digest);
    for (size_t i = 0; i < digest.size(); i++)
        snprintf(&result->output[2 * i], 3, "%02x", digest[i]);
    result->instructions = perf_counter(counters, "instructions:u");
    result->cycles = perf_counter(counters, "cycles:u");
    if (result->instructions <= 0)
        return text_format("perf counted no instructions: %s/perf", work);
    return nullptr;
}

const speed_reference::Reference *reference_find(const char *path)
{
    for (const speed_reference::Reference &r : speed_reference::REFERENCES)
        if (!strcmp(r.path, path))
            return &r;
    return nullptr;
}

char *ratio_path(int index)
{
    return text_format("%s/%d.ratio", speed.scratch, index);
}

char *judge_speed(void *, const Instance &instance)
{
    int index = instance.index;
    const Program &program = PROGRAMS[static_cast<size_t>(index)];
    const speed_reference::Reference *reference = reference_find(program.path);
    if (!reference)
        return text_format("%s has no reference: --bless", program.path);
    char *compiler = text_format("%s %s", speed.compiler, speed.vflags);
    Measurement ours;
    if (char *why = program_measure(program, compiler, compiler, speed.level,
                                    index, &ours))
        return why;
    if (strcmp(ours.output.data(), reference->output))
        return text_format("prints something else than clang's build: "
                           "%s/%d/output",
                           speed.scratch, index);
    auto level = static_cast<size_t>(speed.level);
    double instructions = ours.instructions / reference->instructions[level];
    double cycles = ours.cycles / reference->cycles[level];
    double limit = program.limits[level];
    fprintf(stderr, "%-34s %5.2f instructions %5.2f cycles  (limit %.2f)\n",
            instance.test, instructions, cycles, limit);
    FILE *f = fopen(ratio_path(index), "w");
    if (!f)
        return text_format("cannot write %s", ratio_path(index));
    fprintf(f, "%f %f\n", instructions, cycles);
    fclose(f);
    if (instructions > limit)
        return text_format("%.3f times clang's instructions, over its limit "
                           "%.2f",
                           instructions, limit);
    return nullptr;
}

/* the geometric means of a group's programs that ran (all groups: null) */
void group_report(const char *group)
{
    double instructions = 0, cycles = 0;
    int count = 0;
    for (size_t i = 0; i < PROGRAMS.size(); i++) {
        if (group && strcmp(group, PROGRAMS[i].group))
            continue;
        char *text = file_text(ratio_path(static_cast<int>(i)), nullptr);
        if (!text)
            continue;
        char *rest = nullptr;
        instructions += log(strtod(text, &rest));
        cycles += log(strtod(rest, nullptr));
        count++;
    }
    if (!count)
        return;
    if (!group)
        group = "all";
    printf("%-12s %3d programs  %5.3f instructions  %5.3f cycles\n", group,
           count, exp(instructions / count), exp(cycles / count));
}

/* --bless: clang's side of every program at every level, written over the table */
int references_write(const Host &h)
{
    char *path = text_format(
        "%s/src/bin/vtest/suite-llvm-test-suite-references.h", h.source_root);
    char *text = text_dup("");
    for (size_t i = 0; i < PROGRAMS.size(); i++) {
        const Program &program = PROGRAMS[i];
        std::array<Measurement, LEVELS> clang;
        for (int level = 0; level < LEVELS; level++) {
            Measurement &m = clang[static_cast<size_t>(level)];
            if (char *why = program_measure(program, "clang", "clang++", level,
                                            static_cast<int>(i), &m)) {
                fprintf(stderr, "%s, clang -O%d: %s\n", program.path, level,
                        why);
                return 1;
            }
            if (strcmp(m.output.data(), clang[0].output.data())) {
                fprintf(stderr,
                        "%s: clang's -O0 and -O%d print different things\n",
                        program.path, level);
                return 1;
            }
        }
        fprintf(stderr, "%s\n", program.path);
        text = text_format("%s    {.path = \"%s\",\n"
                           "     .instructions = {%.0f, %.0f, %.0f},\n"
                           "     .cycles = {%.0f, %.0f, %.0f},\n"
                           "     .output = \"%s\"},\n",
                           text, program.path, clang[0].instructions,
                           clang[1].instructions, clang[2].instructions,
                           clang[0].cycles, clang[1].cycles, clang[2].cycles,
                           clang[0].output.data());
    }
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return 1;
    }
    fprintf(f,
            "/* Written by `vtest llvm-test-suite --bless`. */\n"
            "#ifndef VCC_BIN_VTEST_SUITE_LLVM_TEST_SUITE_REFERENCES_H\n"
            "#define VCC_BIN_VTEST_SUITE_LLVM_TEST_SUITE_REFERENCES_H\n\n"
            "#include \"suite-llvm-test-suite-data.h\"\n\n"
            "namespace vtest_suite::speed_reference\n{\n\n"
            "const auto REFERENCES = std::to_array<Reference>({\n%s});\n\n"
            "} // namespace vtest_suite::speed_reference\n\n#endif\n",
            text);
    fclose(f);
    printf("%s: %d programs\n", path, static_cast<int>(PROGRAMS.size()));
    return 0;
}

int run_speed(const Host &h, const Options &o)
{
    speed.level = atoi(o.level + 2); /* "-O1" */
    if (o.level[2] < '0' || o.level[2] >= '0' + LEVELS || o.level[3]) {
        fprintf(stderr, "llvm-test-suite: -O 0, 1 or 2, not %s\n", o.level);
        return 2;
    }
    Collector collector;
    for (const Program &p : PROGRAMS)
        collector.test(text_format("%s/%s", p.group, program_name(p)))
            .timeout(180000);
    if (o.list)
        return collector_run("llvm-test-suite", collector, judge_speed, nullptr,
                             o, true);

    speed.sources =
        text_format("%s/testsuites/llvm-test-suite", work_directory(h));
    struct stat st = {};
    if (stat(speed.sources, &st)) {
        fprintf(stderr,
                "no %s: src/scripts/fetch-testsuites.sh llvm-test-suite\n",
                speed.sources);
        return 1;
    }
    const char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = o.out_directory;
    speed.scratch = text_format("%s/llvm-test-suite", scratch);
    char *make = text_format("mkdir -p '%s'", speed.scratch);
    if (system(make))
        return 1;
    /* (the programs are built and run in other directories: an absolute path) */
    speed.scratch = realpath(speed.scratch, nullptr);
    if (!speed.scratch)
        return 1;
    if (o.bless)
        return references_write(h);

    speed.compiler = text_format("'%s/v++'", o.build_directory);
    for (const char *flag : o.vflags)
        speed.vflags = text_format("%s '%s'", speed.vflags, flag);
    for (size_t i = 0; i < PROGRAMS.size(); i++)
        unlink(ratio_path(static_cast<int>(i)));
    int status = collector_run("llvm-test-suite", collector, judge_speed,
                               nullptr, o, true);
    printf("v++ -O%d against clang -O%d, geometric means:\n", speed.level,
           speed.level);
    const char *group = "";
    for (const Program &p : PROGRAMS)
        if (strcmp(group, p.group)) {
            group = p.group;
            group_report(group);
        }
    group_report(nullptr);
    return status;
}

Suite speed_suite = {
    .name = "llvm-test-suite",
    .about = "generated-code speed: the standard benchmark set against clang "
             "(work/, perf; -O 0, 1 or 2)",
    .run = run_speed};
SuiteRegistration speed_registration(&speed_suite);

} // namespace

} // namespace vtest_suite
