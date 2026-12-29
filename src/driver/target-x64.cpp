/*
 * target-x64.c: resolve the x86-64 target's CPU and feature set from the options, and reject x86
 * switches on arm64.
 *
 * driver_target_features_parse follows clang: the CPU first (-march=, `native` asking the host through
 * port/x86native.h), then every -m[no-]feature in command-line order, each applying the feature
 * table's dependencies (include/arch/x64/x86features.h, generated from clang by
 * tools/gen-x86features.py).  Besides the result in job->x64_features it keeps the raw, on and off
 * sets that the code generator and the predefined macros need.  An unknown CPU or feature fails the
 * job with status 1.  On arm64 and Darwin the same switches (-mavx2, -mno-sse ...) are errors, as in
 * clang, except -msse4 and -msse4.2 which clang only calls unused.  Called once per job, after the
 * option loop and before anything reads the feature fields.
 */
module;

#include <string_view>
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* Resolve CPU first, then feature options in command-line order, as clang. */
static const char *target_features_parse(int argc, char **argv,
                                         X86Features *features,
                                         X86Features *disabled,
                                         X86Features *raw, X86Features *on,
                                         X86Features *off, const char **cpu)
{
    *cpu = "x86-64";
    for (int i = 1; i < argc; i++)
        if (!strncmp(argv[i], "-march=", 7))
            *cpu = argv[i] + 7;
    if (!strcmp(*cpu, "native")) {
        if (!port::x86_native_features(features, disabled, cpu))
            return "native";
        *on = *features;
        *off = *disabled;
    } else if (!x86_cpu_features(*cpu, features))
        return *cpu;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strncmp(a, "-mcpu=", 6))
            return a;
        if (!strncmp(a, "-mtune=", 7)) {
            X86Features unused = {0};
            if (strcmp(a + 7, "generic") && strcmp(a + 7, "native") &&
                !x86_cpu_features(a + 7, &unused))
                return a;
            continue;
        }
        if (!strcmp(a, "-mllvm")) {
            i++;
            continue;
        }
        /* -mprefer-vector-width=N: the vectorizer's width, no feature (tuning_find) */
        if (!strncmp(a, "-mprefer-vector-width=", 22))
            continue;
        /* These driver switches control generated entry/return sequences. */
        if (!strcmp(a, "-mfunction-return=thunk-extern") ||
            !strcmp(a, "-mfunction-return=keep") ||
            !strcmp(a, "-mretpoline-external-thunk") ||
            !strcmp(a, "-mindirect-branch-cs-prefix"))
            continue;
        if (!strcmp(a, "-mgeneral-regs-only")) {
            const auto bits = std::to_array<const unsigned>(
                {X86_FEATURE_X87, X86_FEATURE_MMX, X86_FEATURE_SSE});
            for (auto bit : bits) {
                x86_feature_apply(features, bit, false);
                for (unsigned w = 0; w < X86_FEATURE_WORDS; w++) {
                    uint64_t cleared =
                        x86_feature_deps[bit].disabled_with.bits[w];
                    off->bits[w] |= cleared;
                    on->bits[w] &= ~cleared;
                }
                disabled->bits[bit / 64] |= UINT64_C(1) << (bit % 64);
            }
            continue;
        }
        if (strncmp(a, "-m", 2))
            continue;
        bool enable = strncmp(a, "-mno-", 5) != 0;
        const char *name = a + (enable ? 2 : 5);
        if (!strcmp(name, "80387"))
            name = "x87";
        if (!strcmp(name, "sse4")) {
            if (enable) {
                name = "sse4.2";
            } else {
                name = "sse4.1";
            }
        }
        int bit = x86_feature_find(name);
        if (bit < 0 ||
            !x86_feature_has(x86_cli_valid, static_cast<unsigned>(bit))) {
            /* Driver/code-model switches are not instruction-set feature names. */
            if (!strncmp(name, "arch=", 5) || !strncmp(name, "tune=", 5) ||
                !strncmp(name, "cmodel=", 7) ||
                !strncmp(name, "stack-alignment=", 16) ||
                !strncmp(name, "stack-protector-guard", 21) ||
                !strcmp(name, "64") || !strcmp(name, "red-zone") ||
                !strcmp(name, "stackrealign") ||
                !strcmp(name, "omit-leaf-frame-pointer") ||
                !strcmp(name, "stack-arg-probe") ||
                !strcmp(name, "accumulate-outgoing-args") ||
                /* (what x86-64 does; clang refuses 387 there) */
                !strcmp(name, "fpmath=sse") ||
                !strcmp(name, "outline-atomics") || !strcmp(name, "outline") ||
                !strcmp(name, "strict-align") ||
                /* Windows (MinGW): record layout and the driver's (link) switches */
                !strcmp(name, "ms-bitfields") || !strcmp(name, "unicode") ||
                !strcmp(name, "windows") || !strcmp(name, "console") ||
                !strcmp(name, "threads") || !strcmp(name, "dll") ||
                /* the kernel's: no instructions vcc emits (3DNow!, x87 returns, al before varargs, regparm) */
                !strcmp(name, "3dnow") || !strcmp(name, "3dnowa") ||
                !strcmp(name, "fp-ret-in-387") ||
                !strcmp(name, "skip-rax-setup") ||
                !strncmp(name, "regparm=", 8) || !strcmp(name, "retpoline"))
                continue;
            return a;
        }
        /* Clang's driver retains only the last spelling of each feature before
					dependency expansion; an overridden enable must not leave prerequisites. */
        bool superseded = false;
        for (int j = i + 1; j < argc; j++) {
            const char *later = argv[j];
            if (!strcmp(later, "-mllvm")) {
                j++;
                continue;
            }
            if (strncmp(later, "-m", 2))
                continue;
            if (strncmp(later, "-mno-", 5)) {
                later += 2;
            } else {
                later += 5;
            }
            const char *current = a + (enable ? 2 : 5);
            if (!strcmp(later, current)) {
                superseded = true;
                break;
            }
        }
        if (superseded)
            continue;
        x86_feature_apply(features, static_cast<unsigned>(bit), enable);
        X86Features expanded =
            x86_feature_change(static_cast<unsigned>(bit), enable);
        for (unsigned w = 0; w < X86_FEATURE_WORDS; w++) {
            uint64_t change = expanded.bits[w];
            if (enable)
                on->bits[w] |= change, off->bits[w] &= ~change;
            else
                off->bits[w] |= change, on->bits[w] &= ~change;
        }
        x64::feature_mark(disabled, static_cast<unsigned>(bit), !enable);
    }
    *raw = *features;
    x86_features_finish(features, *disabled);
    return nullptr;
}

/* the CPU to tune for: the last -mtune= (`native`: this host's), else the -march= CPU, whose
   names target_features_parse has checked */
static x64::Tuning cpu_tuning_find(int argc, char **argv, const char *cpu)
{
    for (int i = 1; i < argc; i++)
        if (!strncmp(argv[i], "-mtune=", 7))
            cpu = argv[i] + 7;
    if (!strcmp(cpu, "native")) {
        X86Features features, disabled;

        if (!port::x86_native_features(&features, &disabled, &cpu))
            return x64::generic_tuning;
    }
    return x64::tuning_of(cpu);
}

/* ... with the vectorizer's width as the last -mprefer-vector-width= has it (`none`: any) */
static x64::Tuning tuning_find(int argc, char **argv, const char *cpu)
{
    constexpr std::string_view option = "-mprefer-vector-width=";
    x64::Tuning tuning = cpu_tuning_find(argc, argv, cpu);

    for (int i = 1; i < argc; i++) {
        const std::string_view argument = argv[i];
        if (!argument.starts_with(option))
            continue;
        const std::string_view width = argument.substr(option.size());
        if (width == "128")
            tuning.loop_vector_bytes = 16;
        else if (width == "256")
            tuning.loop_vector_bytes = 32;
        else if (width == "512" || width == "none")
            tuning.loop_vector_bytes = 64;
    }
    return tuning;
}

/* 0 to go on; 1: the job ends (status and message set) */
int target_features_check(driver::Job *job, int argc, char **argv)
{
    if (job->target_wasm)
        return driver::target_wasm_features_check(job, argc, argv);
    if (!job->target_x64) {
        /* arm64: x86 instruction-set switches (-mavx2, -mno-sse, ...) are
		   errors, as clang's TargetSpecific options; -msse4/-msse4.2 are
		   only unused there, so they stay accepted. */
        for (int i = 1; i < argc; i++) {
            const char *a = argv[i];
            if (!strcmp(a, "-mllvm")) {
                i++;
                continue;
            }
            if (strncmp(a, "-m", 2))
                continue;
            const char *name = a + (strncmp(a, "-mno-", 5) ? 2 : 5);
            if (!strcmp(name, "sse4") || !strcmp(name, "sse4.2"))
                continue;
            if (!strcmp(name, "80387"))
                name = "x87";
            int bit = x86_feature_find(name);
            if (bit < 0 ||
                !x86_feature_has(x86_cli_valid, static_cast<unsigned>(bit)))
                continue;
            const char *selected = nullptr;
            if (job->darwin) {
                selected = "arm64-apple-darwin";
            } else {
                selected = "aarch64-unknown-linux-gnu";
            }
            dprintf(job->errfd,
                    "vcc: error: unsupported option '%s' for target '%s'\n", a,
                    selected);
            job->status = 1;
            return 1;
        }
    }
    /* (elsewhere it means nothing, as clang says) */
    if (job->target_msvc && job->async_exceptions) {
        dprintf(job->errfd, "vcc: error: -fasync-exceptions is not supported: "
                            "only C++ exceptions run destructors\n");
        job->status = 1;
        return 1;
    }
    if (job->target_x64) {
        const char *unsupported = driver::target_features_parse(
            argc, argv, &job->x64_features, &job->x64_features_disabled,
            &job->x64_features_raw, &job->x64_features_forced_on,
            &job->x64_features_forced_off, &job->x64_cpu);
        if (unsupported) {
            if (!strcmp(unsupported, "native"))
                dprintf(job->errfd, "vcc: error: -march=native requires a "
                                    "matching x86-64 host; use an explicit x86 "
                                    "CPU name for cross-compilation\n");
            else
                dprintf(
                    job->errfd,
                    "vcc: error: unsupported x86 target CPU or feature '%s'\n",
                    unsupported);
            job->status = 1;
            return 1;
        }
        job->x64_tuning = driver::tuning_find(argc, argv, job->x64_cpu);
        job->no_sse = !x86_feature_has(job->x64_features, X86_FEATURE_SSE);
        job->no_sse2 = !x86_feature_has(job->x64_features, X86_FEATURE_SSE2);
        job->no_mmx = !x86_feature_has(job->x64_features, X86_FEATURE_MMX);
        job->general_regs_only =
            0; /* already applied in option order; derive SIMD restriction below */
    }
    return 0;
}

} // namespace driver

} // extern "C++"
