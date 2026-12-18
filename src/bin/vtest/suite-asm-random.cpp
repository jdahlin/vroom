/*
 * The asm-random suite: programs of random inline asm constraint shapes (asm-shapes.cpp), built at the
 * run's level, and run; each checks itself against answers the generator computed.
 *   VTEST_PROGRAMS=N   how many (8 functions each, default 48), each built as C and as C++
 *   VTEST_SEED=N       the first one's seed (default 1): program k of a run is seed N + k
 * Nothing is stored: the same seed is the same program, and a failure
 * `asm-random/x86-64-SEED [exit] exit K` is asm_case_(K-1) of `vtest --gen asm-shapes x86-64 SEED`.
 * VTEST_QEMU=1 on x86-64: the arm64 programs, under qemu-aarch64.
 */
#include "asm-shapes.h"
#include "collect.h"
#include "source-check.h"
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void collect_asm_random(const Host &h, const Options &o, Collected *out)
{
    int programs = 48;
    uint64_t first = 1;
    if (const char *e = getenv("VTEST_PROGRAMS"))
        programs = atoi(e);
    if (const char *e = getenv("VTEST_SEED"))
        first = strtoull(e, nullptr, 0);
    AsmTarget target = AsmTarget::X64;
    const char *cpu = "x86-64";
    if (!strcmp(h.cpu, "aarch64")) {
        target = AsmTarget::Arm64;
        cpu = "aarch64";
    }
    char *directory = realpath(o.out_directory, nullptr);
    for (int k = 0; k < programs; k++) {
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
        Array<char *> flags;
        flags.add() = text_dup("-w");
        native_case_add(h, o, out, "asm-random", name, path, flags, false);
        /* the same program through the C++ front end, whose asm lowering is its own */
        for (const char *flag : {"-x", "c++", "-std=c++14"})
            flags.add() = text_dup(flag);
        native_case_add(h, o, out, "asm-random", text_format("%s-cxx", name),
                        path, flags, false);
    }
}

Suite asm_random_suite = {
    .name = "asm-random",
    .covers = "src/arch/a64",
    .about = "random inline asm constraint shapes, self-checking "
             "(VTEST_PROGRAMS=N, VTEST_SEED=N)",
    .collect = collect_asm_random,
    .native_c = true};
SuiteRegistration asm_random_registration(&asm_random_suite);

/* vtest --gen asm-shapes [x86-64|aarch64] [SEED]: one program on standard output */
int run_gen_asm_shapes(vtest_check::Context &c)
{
    AsmTarget target = AsmTarget::X64;
    uint64_t seed = 1;
    for (int k = 0; k < c.files.n; k++) {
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
