/*
 * clang-unimplemented.h: clang's options that are taken and not implemented.
 *
 * Purpose: a build that passes one goes on, and is told in a warning
 * (-Wunused-command-line-argument) what it does not get: no checks, no profile,
 * no file.  An option that gets implemented leaves this list for its row's own
 * effect.
 * Boundary: options whose absence shows in the result.  One that changes nothing
 * to be seen has a row without an effect, and one that clang has not either has
 * no row.
 */
#ifndef VCC_COMMAND_CLANG_UNIMPLEMENTED_H
#define VCC_COMMAND_CLANG_UNIMPLEMENTED_H

#include <array>
#include <stdint.h>
#include <string_view>

namespace command::clang
{

enum class Unimplemented : uint8_t {
    LinkTimeOptimization,
    ProfileGenerate,
    ProfileUse,
    Coverage,
    CallCounts,
    Xray,
    OpenMp,
    TrappingOverflow,
    StackClashProtection,
    PatternInitialization,
    ClearedRegisters,
    BranchProtectionA64,
    PatchableEntryA64,
    CommonSymbols,
    DebugPrefixes,
    SplitDwarf,
    TimeTrace,
    SavedTemporaries,
    LlvmOutput,
    FileOverlay,
    SerializedDiagnostics,
    SignalingNans,
    LayoutSeed,
    LockAnalysis,
    BlockCoverage,
    CompressedDebug,
    SplitStack,
    OptimizationRecord,
    OptimizationRemarks /* the last one */
};
inline constexpr size_t unimplemented_count =
    static_cast<size_t>(Unimplemented::OptimizationRemarks) + 1;

/* what happens in place of what was asked, by Unimplemented */
inline constexpr std::array<std::string_view, unimplemented_count>
    unimplemented_effects = {"nothing is optimized at link time",
                             "no profile is recorded",
                             "the profile is not used",
                             "no coverage is recorded",
                             "no calls are counted",
                             "nothing is instrumented",
                             "OpenMP's pragmas are ignored",
                             "signed overflow does not trap",
                             "large frames are not probed",
                             "variables are left uninitialized",
                             "registers are not cleared",
                             "branches are not protected",
                             "no space is left at functions' entries",
                             "tentative definitions are not common symbols",
                             "debug information keeps the paths",
                             "the debug information stays in the object",
                             "no trace is written",
                             "no intermediate files are kept",
                             "there is no LLVM IR to write",
                             "files are read from where they are",
                             "the file is not written",
                             "signaling NaNs are taken as quiet ones",
                             "structures keep the order they are written in",
                             "no locks are checked",
                             "no coverage is recorded",
                             "debug information is not compressed",
                             "the stack is one piece",
                             "no record is written",
                             "no optimization is reported"};
static_assert(!unimplemented_effects.back().empty());

/* -fsanitize='s names, but for array-bounds, which is implemented */
inline constexpr auto sanitizer_names =
    std::to_array<std::string_view>({"undefined",
                                     "address",
                                     "kernel-address",
                                     "hwaddress",
                                     "kernel-hwaddress",
                                     "memtag",
                                     "memtag-stack",
                                     "memtag-heap",
                                     "memtag-globals",
                                     "thread",
                                     "memory",
                                     "kernel-memory",
                                     "leak",
                                     "fuzzer",
                                     "fuzzer-no-link",
                                     "dataflow",
                                     "realtime",
                                     "type",
                                     "numerical",
                                     "scudo",
                                     "cfi",
                                     "cfi-icall",
                                     "cfi-vcall",
                                     "kcfi",
                                     "safe-stack",
                                     "shadow-call-stack",
                                     "integer",
                                     "nullability",
                                     "implicit-conversion",
                                     "alignment",
                                     "bool",
                                     "builtin",
                                     "enum",
                                     "float-cast-overflow",
                                     "float-divide-by-zero",
                                     "function",
                                     "integer-divide-by-zero",
                                     "local-bounds",
                                     "nonnull-attribute",
                                     "null",
                                     "object-size",
                                     "pointer-overflow",
                                     "return",
                                     "returns-nonnull-attribute",
                                     "shift",
                                     "shift-base",
                                     "shift-exponent",
                                     "signed-integer-overflow",
                                     "unreachable",
                                     "unsigned-integer-overflow",
                                     "unsigned-shift-base",
                                     "vla-bound",
                                     "vptr",
                                     "alloc-token"});

/* gcc's optimizations that neither clang nor vroom has, as -fNAME[=VALUE] and
   -fno-NAME.  Taken with clang's warning: builds written for gcc pass them */
inline constexpr auto gcc_optimizations =
    std::to_array<std::string_view>({"align-jumps",
                                     "align-labels",
                                     "align-loops",
                                     "branch-count-reg",
                                     "caller-saves",
                                     "default-inline",
                                     "defer-pop",
                                     "devirtualize",
                                     "expensive-optimizations",
                                     "float-store",
                                     "gcse",
                                     "gcse-after-reload",
                                     "gcse-las",
                                     "gcse-sm",
                                     "inline-functions-called-once",
                                     "inline-limit",
                                     "inline-small-functions",
                                     "ipa-cp",
                                     "ivopts",
                                     "keep-inline-functions",
                                     "merge-constants",
                                     "modulo-sched",
                                     "modulo-sched-allow-regmoves",
                                     "profile-correction",
                                     "profile-values",
                                     "unit-at-a-time",
                                     "peel-loops",
                                     "prefetch-loop-arrays",
                                     "rename-registers",
                                     "reorder-blocks",
                                     "schedule-insns",
                                     "schedule-insns2",
                                     "single-precision-constant",
                                     "strength-reduce",
                                     "tracer",
                                     "tree-dce",
                                     "tree-ter",
                                     "tree-vrp",
                                     "unroll-all-loops",
                                     "unsafe-loop-optimizations",
                                     "unswitch-loops",
                                     "use-linker-plugin",
                                     "variable-expansion-in-unroller",
                                     "vect-cost-model",
                                     "web",
                                     "whole-program"});

/* those a command has asked for and not taken back */
struct UnimplementedOptions {
    std::array<std::string_view, unimplemented_count> words{}; /* or empty */
    std::array<bool, sanitizer_names.size()> sanitizers{};
};

} // namespace command::clang
#endif
