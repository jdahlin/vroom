/*
 * The asm-random suite: programs of random inline asm constraint shapes (asm-shapes.cpp), built at the
 * run's level, and run; each checks itself against answers the generator computed.
 *   --set asm-random.programs=N   how many (8 functions each, default 48), each built as C and as C++
 *   --set asm-random.seed=N       the first one's seed (default 1): program k of a run is seed N + k
 * Nothing is stored: the same seed is the same program, and a failure
 * `asm-random/x86-64-SEED [exit] exit K` is asm_case_(K-1) of `vtest --gen asm-shapes x86-64 SEED`.
 * --qemu on x86-64: the arm64 programs, under qemu-aarch64.
 */
#include "collect.h"
#include "collector.h"
#include "option.h"
#include "asm-shapes.h"
#include "source-check.h"
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

OptionSpec programs_option = {.key = "asm-random.programs",
                              .about = "programs, 8 functions each",
                              .minimum = 1,
                              .maximum = 1000000,
                              .initial = "48"};
OptionRegistration programs_option_registration(&programs_option);

OptionSpec seed_option = {.key = "asm-random.seed",
                          .about = "the first program's seed",
                          .minimum = 0,
                          .maximum = 2147483647000000,
                          .initial = "1"};
OptionRegistration seed_option_registration(&seed_option);

void collect_asm_random(const Host &h, const Options &o, Collected *out)
{
    const long long programs = option_int("asm-random.programs");
    const auto first = static_cast<uint64_t>(option_int("asm-random.seed"));
    AsmTarget target = AsmTarget::X64;
    const char *cpu = "x86-64";
    if (!strcmp(h.cpu, "aarch64")) {
        target = AsmTarget::Arm64;
        cpu = "aarch64";
    }
    char *directory = realpath(o.out_directory, nullptr);
    Collector collector;
    for (long long k = 0; k < programs; k++) {
        const uint64_t seed = first + static_cast<uint64_t>(k);
        char *name =
            text_format("%s-%llu", cpu, static_cast<unsigned long long>(seed));
        char *path = text_format("%s/%s.c", directory, name);
        FILE *f = fopen(path, "w");
        if (!f) {
            perror(path);
            exit(2);
        }
        char *program = asm_shapes_program(target, seed);
        fputs(program, f);
        fclose(f);
        free(program);
        collector.test(name).source(path).native({"-w"});
        /* the same program through the C++ front end, whose asm lowering is its own */
        collector.test(text_format("%s-cxx", name))
            .source(path)
            .native({"-w", "-x", "c++", "-std=c++14"});
    }
    collector_cases("asm-random", collector, h, o, out);
}

Suite asm_random_suite = {
    .name = "asm-random",
    .covers = "src/arch/a64",
    .about = "random inline asm constraint shapes, self-checking",
    .collect = collect_asm_random,
    .native_c = true};
SuiteRegistration asm_random_registration(&asm_random_suite);

/* vtest --gen asm-shapes [x86-64|aarch64] [SEED]: one program on standard output */
int run_gen_asm_shapes(vtest_check::Context &c)
{
    AsmTarget target = AsmTarget::X64;
    uint64_t seed = 1;
    for (int k = 0; k < std::ssize(c.files); k++) {
        char *end = nullptr;
        const uint64_t number = strtoull(c.files[k], &end, 0);
        if (!strcmp(c.files[k], "aarch64")) {
            target = AsmTarget::Arm64;
        } else if (!strcmp(c.files[k], "x86-64")) {
            target = AsmTarget::X64;
        } else if (!*end) {
            seed = number;
        } else {
            c.print("usage: vtest --gen asm-shapes [x86-64|aarch64] [SEED]");
            return 2;
        }
    }
    char *program = asm_shapes_program(target, seed);
    c.print("%s", program);
    free(program);
    return 0;
}

vtest_check::Check gen_asm_shapes = {
    .name = "gen-asm-shapes",
    .about = "a random program of inline asm constraint shapes: "
             "[x86-64|aarch64] [SEED]",
    .run = run_gen_asm_shapes,
    .in_all = false};
vtest_check::CheckRegistration gen_asm_shapes_registration(&gen_asm_shapes);

} // namespace

} // namespace vtest_suite
