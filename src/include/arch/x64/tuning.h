/*
 * What the code generator does differently for one x86-64 CPU than for another: -mtune=CPU, else
 * -march=CPU.  A choice here never changes which instructions may be used (x86features.h does) nor
 * what a program computes, only how fast it is on that CPU.
 *
 * One row per CPU that was measured, and `generic` for every other one: a new CPU starts from
 * generic and gets a row of its own when somebody has timed it, not from its older sibling's.  A pass asks for
 * a property ("a sum has four accumulators"), never for a CPU's name.
 */
#pragma once
#include <array>
#include <string_view>

namespace x64
{

struct Tuning {
    /* the accumulators a vector loop spreads an integer sum over (1, 2 or 4): a sum in one
       register waits for its last addition, one round after the other */
    int sum_accumulators;
    /* a sequentially consistent fence is a locked `or` of the stack, not mfence */
    int fence_by_lock;
    /* tzcnt, bsf and blsr wait for what wrote their destination last, though they do not read it:
       xor it first */
    int scan_waits_for_destination;
    /* a fused multiply-add takes longer from its addend to its result than an addition does: a sum
       that a loop carries is an addition */
    int fused_addend_waits;
    /* the register a vector loop uses, in bytes, where the features have it (16, 32 or 64): a CPU may
       run 512 bits as two halves, or slower clocked */
    int loop_vector_bytes;
};

struct CpuTuning {
    std::string_view cpu;
    Tuning tuning;
};

inline constexpr Tuning generic_tuning = {.sum_accumulators = 2,
                                          .fence_by_lock = 1,
                                          .scan_waits_for_destination = 0,
                                          .fused_addend_waits = 0,
                                          .loop_vector_bytes = 32};

inline constexpr auto cpu_tunings = std::to_array<CpuTuning>({
    /* Measured on a Ryzen 7 9700X, against AMD's guide 58455 (1.00).  A vector addition takes 2
       cycles and four start in one (8 of 32 bytes from memory: 16 cycles in one accumulator, 4 in
       four); mfence 82 cycles, a locked or 20; tzcnt and blsr 1 cycle each into one register,
       0.38 with the xor (2.9.9); an fma is 4 cycles from any operand, an addition 2.  A `mov a, b` is one operation with the add, and, shift, ... of a
       right behind it (2.9.4: eight pairs 1.39 cycles, taken apart 2.50), which needs no property
       here: the two-address pass makes the copy there (GCC's torture tests at -O2: 5122 pairs,
       53 taken apart).  Two loads and a store of 64 bytes start in a cycle or two: y[i] += a * x[i] takes
       0.24 cycles for 16 bytes on zmm, 0.41 on ymm and 0.82 on xmm registers in the first level cache,
       0.49, 0.60 and 0.80 in the second. */
    {.cpu = "znver5",
     .tuning = {.sum_accumulators = 4,
                .fence_by_lock = 1,
                .scan_waits_for_destination = 1,
                .fused_addend_waits = 1,
                .loop_vector_bytes = 64}},
});

constexpr Tuning tuning_of(std::string_view cpu)
{
    for (const CpuTuning &row : cpu_tunings)
        if (row.cpu == cpu)
            return row.tuning;
    return generic_tuning;
}

} // namespace x64
