// The speed suite: the standard set of generated-code speed benchmarks (doc/TESTING.md, "Generated-code speed").
// The programs are rows of PROGRAMS, in groups by the kind of work.  Their sources are in work/testsuites, fetched by
// src/scripts/fetch-testsuites.sh; a library has its driver, the program
// around it, in src/test/speed.  v++ and vcc compile and link each at -O0, -O1 and -O2 (or at the one level of -O), it runs
// under `perf stat`, and it is judged twice: what it prints is what clang's build prints, and the instructions it
// retires (user mode) are at most LIMIT times those of clang's build at the same level.  The limits are a ratchet: a
// gap that closes gets its row lowered in the same change.  Cycles are reported and not judged, since other work on
// the machine moves them.
//
// clang's side is REFERENCES (suite-speed-references.h), and gcc's, which is reported and not judged: `--bless`
// measures both again and writes them, the one mode that runs either.  `--vflags=-fvir-passes=-NAME` shows what the pass NAME is worth.
//
// The references are of one machine for each CPU: x86-64 Linux, and arm64 macOS, whose `time -l` has the counters that
// `perf stat` has on Linux (the kernel's part of them included).  The limits are x86-64's: on arm64 a program only has
// to print what clang's build prints.
//
// The suite is not in CI: it needs work/ and the counters, and fails without them.
#include "check.h"
#include "collector.h"
#include "common/digest.h"
#include "port/tree.h"
#if defined(__aarch64__)
#include "suite-speed-references-arm64.h"
#else
#include "suite-speed-references.h"
#endif
#include <algorithm>
#include <array>
#include <host/posix.h>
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

#if defined(__aarch64__)
constexpr bool ARM64 = true;
constexpr const char *REFERENCES_FILE = "suite-speed-references-arm64.h";
constexpr const char *SSE41_FLAGS = "-I../include";
#else
constexpr bool ARM64 = false;
constexpr const char *REFERENCES_FILE = "suite-speed-references.h";
constexpr const char *SSE41_FLAGS = "-msse4.1 -I../include";
#endif

#if defined(__APPLE__)
/* (there is no gcc: its name is clang's) */
constexpr bool HAS_GCC = false;
constexpr const char *COUNT_COMMAND = "/usr/bin/time -l -o ../perf";
constexpr const char *INSTRUCTIONS = "instructions retired";
constexpr const char *CYCLES = "cycles elapsed";
#else
constexpr bool HAS_GCC = true;
constexpr const char *COUNT_COMMAND =
    "perf stat -x, -e instructions:u,cycles:u -o ../perf --";
constexpr const char *INSTRUCTIONS = "instructions:u";
constexpr const char *CYCLES = "cycles:u";
#endif

struct Program {
    const char *group = nullptr;
    /* below work/testsuites: a source file, or a directory whose sources are the program; null: the driver is
       all of it */
    const char *path = nullptr;
    const char *flags = "";
    const char *only = nullptr; /* the sources of the directory to take (all) */
    const char *left_out = ""; /* sources in the directory of another program */
    const char *driver = nullptr; /* one more source, in src/test/speed */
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
/* (the library is one file.)  One instruction set for every machine: with the best one of each, the counts would differ */
constexpr const char *SIMDJSON_FLAGS =
    "-Isingleheader singleheader/simdjson.cpp -DNDEBUG "
    "-DSIMDJSON_IMPLEMENTATION_ICELAKE=0 "
    "-DSIMDJSON_IMPLEMENTATION_WESTMERE=0";

const auto PROGRAMS = std::to_array<Program>({
    {.group = "branches",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Dhrystone/dry.c",
     .limits = {1.00, 0.53, 1.02}},
    {.group = "branches",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Stanford/Puzzle.c",
     .limits = {1.02, 1.06, 1.08}},
    {.group = "branches",
     .path = "llvm-test-suite/SingleSource/Benchmarks/McGill/chomp.c",
     .limits = {0.81, 1.28, 1.44}},
    {.group = "branches",
     .path = "llvm-test-suite/SingleSource/Benchmarks/McGill/queens.c",
     .limits = {0.97, 0.95, 0.98}},
    {.group = "branches",
     .path = "llvm-test-suite/MultiSource/Benchmarks/FreeBench/fourinarow",
     .flags = FREEBENCH_FLAGS,
     .arguments = "test.in",
     .limits = {0.91, 0.84, 1.35}},
    {.group = "branches",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Fhourstones",
     .flags = "-DUNIX -DTRANSIZE=1050011 -DPROBES=8 -DREPORTPLY=8",
     .input = "input",
     .limits = {0.96, 1.08, 1.14}},
    {.group = "memory",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Stanford/Treesort.c",
     .limits = {0.98, 1.16, 1.19}},
    {.group = "memory",
     .path =
         "llvm-test-suite/SingleSource/Benchmarks/Misc/richards_benchmark.c",
     .limits = {0.98, 1.10, 1.16}},
    {.group = "memory",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Olden/health",
     .flags = "-DTORONTO",
     .arguments = "9 20 1",
     .limits = {1.02, 1.04, 1.08}},
    {.group = "memory",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Olden/perimeter",
     .flags = "-DTORONTO",
     .arguments = "10",
     .limits = {0.96, 1.03, 1.04}},
    {.group = "memory",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Ptrdist/ks",
     .arguments = "KL-4.in",
     .limits = {0.97, 1.17, 1.17}},
    {.group = "memory",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Ptrdist/yacr2",
     .flags = "-DTODD",
     .arguments = "input2.in",
     .limits = {0.97, 1.18, 1.18}},
    {.group = "loops",
     .path = "llvm-test-suite/SingleSource/Benchmarks/BenchmarkGame/n-body.c",
     /* (`advance` is called, as by clang: 3% more instructions than inlined, and the same cycles) */
     .limits = {0.87, 0.98, 1.19}},
    {.group = "loops",
     .path = "llvm-test-suite/SingleSource/Benchmarks/BenchmarkGame/"
             "spectral-norm.c",
     .limits = {1.07, 0.98, 1.25}},
    {.group = "loops",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Misc/mandel.c",
     .limits = {0.97, 1.14, 1.14}},
    {.group = "loops",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Misc/himenobmtxpa.c",
     .limits = {0.79, 1.26, 1.29}},
    {.group = "loops",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Linpack/linpack-pc.c",
     .limits = {1.03, 1.05, 1.17}},
    {.group = "loops",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Polybench/linear-algebra/"
             "kernels/mvt/mvt.c",
     .flags = POLYBENCH_FLAGS,
     .limits = {1.05, 1.07, 1.28}},
    {.group = "loops",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Misc/perlin.c",
     /* (signs flipped without a branch: 4 % more instructions, 17 % fewer cycles) */
     .limits = {0.99, 1.24, 1.06}},
    {.group = "loops",
     .path = "llvm-test-suite/MultiSource/Benchmarks/llubenchmark",
     .arguments = "-i 3000",
     .limits = {0.91, 1.02, 1.02}},
    {.group = "vectorizer",
     .path = "llvm-test-suite/MultiSource/Benchmarks/TSVC/Reductions-flt",
     .arguments = "400 5",
     .limits = {1.07, 1.00, 0.94}},
    {.group = "vectorizer",
     .path = "llvm-test-suite/MultiSource/Benchmarks/TSVC/ControlFlow-flt",
     .arguments = "600 5",
     .limits = {0.96, 1.02, 1.17}},
    {.group = "vectorizer",
     .path = "llvm-test-suite/MultiSource/Benchmarks/TSVC/LinearDependence-dbl",
     .arguments = "900 14",
     .limits = {1.01, 1.04, 1.44}},
    {.group = "vectorizer",
     .path = "llvm-test-suite/MultiSource/Benchmarks/TSVC/Expansion-flt",
     .arguments = "1000 5",
     .limits = {1.05, 1.01, 1.02}},
    {.group = "vectorizer",
     .path = "llvm-test-suite/MultiSource/Benchmarks/TSVC/Symbolics-flt",
     .arguments = "2300 5",
     .limits = {1.07, 1.08, 1.37}},
    {.group = "simd",
     .path = "simdjson",
     .flags = SIMDJSON_FLAGS,
     .driver = "simdjson.cpp",
     .arguments = "jsonexamples/twitter.json 200",
     .limits = {0.89, 1.11, 1.31}},
    {.group = "simd",
     .path = "streamvbyte/src",
     .flags = SSE41_FLAGS,
     .only = "streamvbyte_encode.c streamvbyte_decode.c "
             "streamvbytedelta_encode.c streamvbytedelta_decode.c",
     .driver = "streamvbyte.c",
     .arguments = "2000",
     .limits = {1.06, 1.08, 1.08}},
    {.group = "simd",
     .path = "simdcomp/src",
     .flags = SSE41_FLAGS,
     .only = "simdbitpacking.c simdintegratedbitpacking.c simdcomputil.c "
             "simdpackedselect.c",
     .driver = "simdcomp.c",
     .arguments = "3000",
     .limits = {1.53, 1.06, 1.07}},
    {.group = "bits",
     .driver = "bignum.c",
     .arguments = "200000",
     .limits = {1.02, 0.58, 0.72}},
    {.group = "bits",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Misc-C++/bigfib.cpp",
     .limits = {0.69, 1.06, 1.06}},
    {.group = "bits",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Trimaran/enc-md5",
     .limits = {1.06, 1.03, 1.03}},
    {.group = "bits",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Trimaran/enc-3des",
     .limits = {1.04, 1.00, 1.00}},
    {.group = "bits",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Trimaran/enc-rc4",
     .limits = {1.06, 1.29, 1.58}},
    {.group = "c++",
     .driver = "boxes.cpp",
     .arguments = "6000",
     /* (-O1 computes the four compares of an overlap where it branched: more instructions,
        fewer cycles) */
     .limits = {0.99, 1.02, 0.88}},
    {.group = "c++",
     .path =
         "llvm-test-suite/SingleSource/Benchmarks/Adobe-C++/loop_unroll.cpp",
     .limits = {1.00, 1.05, 1.17}},
    {.group = "c++",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Adobe-C++/"
             "functionobjects.cpp",
     .limits = {1.06, 1.16, 1.10}},
    {.group = "c++",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Adobe-C++/"
             "simple_types_loop_invariant.cpp",
     .limits = {1.01, 1.18, 1.28}},
    {.group = "c++",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Adobe-C++/"
             "simple_types_constant_folding.cpp",
     .limits = {1.02, 1.18, 1.94}},
    {.group = "c++",
     .path = "llvm-test-suite/SingleSource/Benchmarks/Misc-C++/Large/ray.cpp",
     .limits = {0.95, 0.99, 1.01}},
    {.group = "c++",
     .path = "llvm-test-suite/MultiSource/Benchmarks/tramp3d-v4",
     .flags = "-fno-exceptions -std=c++14",
     .arguments = "--cartvis 1.0 0.0 --rhomin 1e-8 -n 4 --domain 32 32 32",
     .limits = {0.96, 0.91, 1.18}},
    {.group = "programs",
     .path = "llvm-test-suite/MultiSource/Applications/lua",
     .flags = "-DLUA_USE_POSIX",
     .left_out = "luac.c print.c",
     .arguments = "bench/binarytrees.lua 12",
     .limits = {0.97, 1.01, 1.06}},
    {.group = "programs",
     .path = "llvm-test-suite/MultiSource/Applications/oggenc",
     .flags = "-fno-strict-aliasing -ffp-contract=off -DFMA_DISABLED=1",
     .arguments = "-Q -s 901820 -",
     .input = "tune",
     .limits = {1.04, 1.11, 1.14}},
    {.group = "programs",
     .path = "llvm-test-suite/MultiSource/Benchmarks/MallocBench/espresso",
     .flags = "-DNOMEMOPT -std=gnu90",
     .arguments = "-t INPUT/largest.espresso",
     .limits = {0.91, 1.18, 1.20}},
    {.group = "programs",
     .path = "llvm-test-suite/MultiSource/Benchmarks/Ptrdist/bc",
     .input = "primes.b",
     .limits = {0.96, 1.11, 1.11}},
    {.group = "programs",
     .path = "llvm-test-suite/MultiSource/Benchmarks/PAQ8p",
     .flags = "-DNOASM -DLLVM",
     .arguments = "-1 small.in",
     .limits = {0.91, 1.10, 1.21}},
});

struct SpeedContext {
    char *sources = nullptr;       /* work/testsuites */
    const char *drivers = nullptr; /* src/test/speed */
    char *scratch = nullptr;       /* a directory per case below it */
    char *tools = nullptr;         /* the directory of v++ and vcc */
    const char *vflags = "";
};

SpeedContext speed;

struct Measurement {
    double instructions = 0, cycles = 0;
    std::array<char, 33> output = {}; /* the MD5 of what the program prints */
};

/* the case's name: the driver's, or the last component of the path, without the extension */
char *program_name(const Program &program)
{
    const char *name = program.driver;
    if (!name)
        name = strrchr(program.path, '/') + 1;
    char *result = text_dup(name);
    if (char *dot = strrchr(result, '.'))
        *dot = 0;
    return result;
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

/* whether NAME is a word of LIST */
bool list_has(const char *list, const char *name)
{
    size_t length = strlen(name);
    for (const char *at = list; (at = strstr(at, name)); at += length)
        if ((at == list || at[-1] == ' ') && (at[length] == ' ' || !at[length]))
            return true;
    return false;
}

/* the program's directory, and its sources by name (sorted: the link order is the same everywhere) */
bool program_sources(const Program &program, char **directory,
                     common::vector<char *> *names)
{
    if (!program.path) {
        *directory = text_dup(speed.drivers);
        return true;
    }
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
    port::DirList entries(path);
    if (!entries)
        return false;
    while (const char *name = entries.next())
        if ((source_is_c(name) || source_is_cxx(name)) &&
            (!program.only || list_has(program.only, name)) &&
            !list_has(program.left_out, name))
            names->push_back(text_dup(name));
    std::sort(names->begin(), names->end(),
              [](const char *a, const char *b) { return strcmp(a, b) < 0; });
    return program.driver || !names->empty();
}

/* the counter EVENT of a `perf stat -x,` or `time -l` file */
double perf_counter(const char *text, const char *event)
{
    const char *at = strstr(text, event);
    if (!at)
        return 0;
    while (at > text && at[-1] != '\n')
        at--;
    return atof(at);
}

/* the commands that compile C and C++, with flags of their own */
struct Compiler {
    const char *c = "", *cxx = "";
};
constexpr Compiler CLANG = {.c = "clang", .cxx = "clang++ -stdlib=libc++"};
/* (its C++ library is its own; what clang only warns about in old C is an error without -fpermissive) */
constexpr Compiler GCC = {.c = "gcc -fpermissive", .cxx = "g++"};

/* build PROGRAM with the compiler at LEVEL and run it in a copy of its directory;
   null, or what went wrong */
char *program_measure(const Program &program, const Compiler &with, int level,
                      int index, Measurement *result)
{
    char *directory = nullptr;
    common::vector<char *> names;
    if (!program_sources(program, &directory, &names))
        return text_format("%s: no sources (src/scripts/fetch-testsuites.sh)",
                           directory);
    char *work = text_format("%s/%d", speed.scratch, index);
    /* (the programs find their inputs in their directory, and some write there) */
    char *command = text_format("rm -rf '%s' && mkdir -p '%s' && cp -r '%s' "
                                "'%s/run' && chmod -R u+w '%s/run'",
                                work, work, directory, work, work);
    if (system(command))
        return text_format("cannot copy %s", directory);

    bool cxx = program.driver && source_is_cxx(program.driver);
    char *sources = text_dup("");
    for (const char *name : names) {
        cxx = cxx || source_is_cxx(name);
        sources = text_format("%s '%s'", sources, name);
    }
    if (program.driver)
        sources =
            text_format("%s '%s/%s'", sources, speed.drivers, program.driver);
    const char *compiler = with.c;
    const char *language = "-std=gnu17 -Wno-implicit-int "
                           "-Wno-implicit-function-declaration";
    if (cxx) {
        compiler = with.cxx;
        language = "";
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
    command =
        text_format("cd '%s/run' && %s ../program %s < '%s' > ../out 2> ../err",
                    work, COUNT_COMMAND, program.arguments, input);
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
    result->instructions = perf_counter(counters, INSTRUCTIONS);
    result->cycles = perf_counter(counters, CYCLES);
    if (result->instructions <= 0 || result->cycles <= 0)
        return text_format("nothing was counted: %s/perf", work);
    return nullptr;
}

const speed_reference::Reference *reference_find(const char *name)
{
    for (const speed_reference::Reference &r : speed_reference::REFERENCES)
        if (r.name && !strcmp(r.name, name))
            return &r;
    return nullptr;
}

/* where the judge, a process of its own, leaves a case's ratios for the report */
char *ratio_path(size_t program, int level)
{
    return text_format("%s/%zu-O%d.ratio", speed.scratch, program, level);
}

char *judge_speed(void *, const Instance &instance)
{
    size_t number = 0;
    while (
        strcmp(strchr(instance.test, '/') + 1, program_name(PROGRAMS[number])))
        number++;
    const Program &program = PROGRAMS[number];
    int level = atoi(instance.value("O"));
    const speed_reference::Reference *reference =
        reference_find(program_name(program));
    if (!reference)
        return text_format("%s has no reference: --bless", instance.test);
    Measurement ours;
    const Compiler own = {
        .c = text_format("'%s/vcc' %s", speed.tools, speed.vflags),
        .cxx = text_format("'%s/v++' -stdlib=libc++ %s", speed.tools,
                           speed.vflags)};
    if (char *why = program_measure(program, own, level, instance.index, &ours))
        return why;
    if (strcmp(ours.output.data(), reference->output))
        return text_format("prints something else than clang's build: "
                           "%s/%d/output",
                           speed.scratch, instance.index);
    auto column = static_cast<size_t>(level);
    const speed_reference::Side &clang = reference->clang,
                                &gcc = reference->gcc;
    double instructions = ours.instructions / clang.instructions[column];
    FILE *f = fopen(ratio_path(number, level), "w");
    if (!f)
        return text_format("cannot write %s", ratio_path(number, level));
    double gcc_instructions = 0, gcc_cycles = 0;
    if (gcc.cycles[column] > 0) {
        gcc_instructions = ours.instructions / gcc.instructions[column];
        gcc_cycles = ours.cycles / gcc.cycles[column];
    }
    fprintf(f, "%f %f %f %f\n", instructions,
            ours.cycles / clang.cycles[column], gcc_instructions, gcc_cycles);
    fclose(f);
    double limit = program.limits[column];
    if (!ARM64 && instructions > limit)
        return text_format("%.3f times clang's instructions, over its limit "
                           "%.2f",
                           instructions, limit);
    return nullptr;
}

/* v++'s instructions and cycles over clang's, then over gcc's; 0: not measured */
constexpr size_t RATIOS = 4;
using Ratios = std::array<double, RATIOS>;
using Row = std::array<Ratios, LEVELS>;

/* geometric means, per level */
struct Mean {
    Row sum = {};
    std::array<int, LEVELS> count = {};
    std::array<bool, RATIOS> absent = {}; /* no reference of that compiler */
    void add(const Row &row)
    {
        for (size_t i = 0; i < row.size(); i++) {
            if (row[i][0] <= 0)
                continue;
            for (size_t k = 0; k < RATIOS; k++)
                if (row[i][k] > 0)
                    sum[i][k] += log(row[i][k]);
                else
                    absent[k] = true;
            count[i]++;
        }
    }
    Row row() const
    {
        Row result = {};
        for (size_t i = 0; i < result.size(); i++)
            for (size_t k = 0; count[i] && k < RATIOS; k++)
                if (!absent[k])
                    result[i][k] = exp(sum[i][k] / count[i]);
        return result;
    }
};

void row_print(const char *name, const Row &row, const bool *shown,
               int decimals)
{
    printf("%-30s", name);
    for (size_t i = 0; i < row.size(); i++)
        for (size_t k = 0; shown[i] && k < RATIOS; k++)
            if (row[i][k] > 0)
                printf(" %6.*f", decimals, row[i][k]);
            else
                printf(" %6s", "-");
    printf("\n");
}

/* a line per program and per group: v++ / clang and v++ / gcc, instructions and cycles at each level that ran */
void report()
{
    std::array<Row, PROGRAMS.size()> rows = {};
    std::array<bool, LEVELS> shown = {};
    for (size_t i = 0; i < rows.size(); i++)
        for (int level = 0; level < LEVELS; level++) {
            char *text = file_text(ratio_path(i, level), nullptr);
            if (!text)
                continue;
            for (double &ratio : rows[i][static_cast<size_t>(level)])
                ratio = strtod(text, &text);
            shown[static_cast<size_t>(level)] = true;
        }
    printf("\nv++ / clang and v++ / gcc (1.0: as fast; higher: slower)\n%-30s",
           "");
    for (int level = 0; level < LEVELS; level++)
        if (shown[static_cast<size_t>(level)])
            printf("  -O%d clang      -O%d gcc  ", level, level);
    printf("\n%-30s", "");
    for (const bool level : shown)
        if (level)
            printf(" %6s %6s %6s %6s", "instr", "cycles", "instr", "cycles");
    printf("\n");
    Mean all;
    for (size_t first = 0; first < PROGRAMS.size();) {
        const char *group = PROGRAMS[first].group;
        Mean mean;
        size_t i = first;
        for (; i < PROGRAMS.size() && !strcmp(group, PROGRAMS[i].group); i++) {
            mean.add(rows[i]);
            all.add(rows[i]);
            if (rows[i] != Row{})
                row_print(text_format("  %s", program_name(PROGRAMS[i])),
                          rows[i], shown.data(), 1);
        }
        if (mean.count != std::array<int, LEVELS>{})
            row_print(text_format("%s, mean", group), mean.row(), shown.data(),
                      2);
        first = i;
    }
    row_print("all, geometric mean", all.row(), shown.data(), 2);
}

/* a compiler's side of a program, as the table's text; null: it could not be measured.  Its builds print one thing
   (output, when it is given already: another compiler's; gcc's C++ library prints some numbers its own way) */
char *side_measure(size_t program, const Compiler &with, char *output)
{
    std::array<Measurement, LEVELS> m;
    const char *name = program_name(PROGRAMS[program]);
    for (int level = 0; level < LEVELS; level++) {
        Measurement &at = m[static_cast<size_t>(level)];
        if (char *why = program_measure(PROGRAMS[program], with, level,
                                        static_cast<int>(program), &at)) {
            fprintf(stderr, "%s, %s -O%d: %s\n", name, with.c, level, why);
            return nullptr;
        }
        if (!*output)
            snprintf(output, at.output.size(), "%s", at.output.data());
        if (strcmp(at.output.data(), output)) {
            fprintf(stderr, "%s: %s -O%d prints something else\n", name, with.c,
                    level);
            return nullptr;
        }
    }
    return text_format("{.instructions = {%.0f, %.0f, %.0f},\n"
                       "               .cycles = {%.0f, %.0f, %.0f}}",
                       m[0].instructions, m[1].instructions, m[2].instructions,
                       m[0].cycles, m[1].cycles, m[2].cycles);
}

/* --bless: clang's and gcc's sides of every program at every level, written over the table */
int references_write(const Host &h)
{
    char *path =
        text_format("%s/src/bin/vtest/%s", h.source_root, REFERENCES_FILE);
    char *text = text_dup("");
    for (size_t i = 0; i < PROGRAMS.size(); i++) {
        const char *name = program_name(PROGRAMS[i]);
        Measurement printed;
        const char *clang = side_measure(i, CLANG, printed.output.data());
        const char *gcc = "{}";
        if (HAS_GCC)
            gcc = side_measure(i, GCC, printed.output.data());
        if (!clang || !gcc)
            return 1;
        fprintf(stderr, "%s\n", name);
        text = text_format("%s    {.name = \"%s\",\n"
                           "     .clang = %s,\n"
                           "     .gcc = %s,\n"
                           "     .output = \"%s\"},\n",
                           text, name, clang, gcc, printed.output.data());
    }
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return 1;
    }
    fprintf(f,
            "/* Written by `vtest speed --bless`. */\n"
            "#ifndef VCC_BIN_VTEST_SUITE_SPEED_REFERENCES_H\n"
            "#define VCC_BIN_VTEST_SUITE_SPEED_REFERENCES_H\n\n"
            "#include \"suite-speed-data.h\"\n\n"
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
    Collector collector;
    for (const Program &p : PROGRAMS) {
        Test &test =
            collector.test(text_format("%s/%s", p.group, program_name(p)));
        test.timeout(180000);
        if (!strcmp(o.level, "-Oall")) {
            test.parametrize("O", {"0", "1", "2"});
        } else if (!strcmp(o.level, "-O0") || !strcmp(o.level, "-O1") ||
                   !strcmp(o.level, "-O2")) {
            const char *level = o.level + 2;
            test.parametrize("O", &level, 1);
        } else {
            fprintf(stderr, "speed: -O 0, 1, 2 or all, not %s\n", o.level);
            return 2;
        }
    }
    if (o.list)
        return collector_run("speed", collector, judge_speed, nullptr, o, true);

    speed.sources = text_format("%s/testsuites", work_directory(h));
    speed.drivers = text_format("%s/src/test/speed", h.source_root);
    const char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = o.out_directory;
    speed.scratch = text_format("%s/speed", scratch);
    char *make = text_format("mkdir -p '%s'", speed.scratch);
    if (system(make))
        return 1;
    /* (the programs are built and run in other directories: an absolute path) */
    speed.scratch = realpath(speed.scratch, nullptr);
    if (!speed.scratch)
        return 1;
    if (o.bless)
        return references_write(h);

    /* (the v++ and vcc beside this vtest) */
    char *tools = own_executable();
    if (!tools)
        return 1;
    *strrchr(tools, '/') = 0;
    speed.tools = tools;
    for (const char *flag : o.vflags)
        speed.vflags = text_format("%s '%s'", speed.vflags, flag);
    for (size_t i = 0; i < PROGRAMS.size(); i++)
        for (int level = 0; level < LEVELS; level++)
            unlink(ratio_path(i, level));
    int status =
        collector_run("speed", collector, judge_speed, nullptr, o, true);
    report();
    return status;
}

Suite speed_suite = {
    .name = "speed",
    .about = "generated-code speed: the standard benchmark set against clang "
             "and gcc (work/, perf; -O 0, 1, 2 or all)",
    .run = run_speed};
SuiteRegistration speed_registration(&speed_suite);

} // namespace

} // namespace vtest_suite
