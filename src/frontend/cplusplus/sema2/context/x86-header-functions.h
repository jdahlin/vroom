/*
 * x86-header-functions.h: [impl.clang] the functions <immintrin.h> and its
 * headers declare and define nowhere: clang's builtins of those names, each
 * an instruction.  A declaration is recognized here once
 * (Function::header_instruction).
 */
#pragma once

#include "context.h"

#include <array>
#include <string_view>

namespace cplusplus::sema2
{

struct X86HeaderFunction {
    std::string_view name;
    X86Operation operation;
    uint8_t parameters;
};

inline constexpr std::array x86_header_functions = {
    X86HeaderFunction{
        .name = "_mm_pause", .operation = X86Operation::Pause, .parameters = 0},
    X86HeaderFunction{.name = "_mm_lfence",
                      .operation = X86Operation::Lfence,
                      .parameters = 0},
    X86HeaderFunction{.name = "_mm_mfence",
                      .operation = X86Operation::Mfence,
                      .parameters = 0},
    X86HeaderFunction{.name = "_mm_sfence",
                      .operation = X86Operation::Sfence,
                      .parameters = 0},
    X86HeaderFunction{.name = "_mm_clflush",
                      .operation = X86Operation::Clflush,
                      .parameters = 1},
    X86HeaderFunction{.name = "_m_prefetch",
                      .operation = X86Operation::Prefetch,
                      .parameters = 1},
    X86HeaderFunction{.name = "_m_prefetchw",
                      .operation = X86Operation::PrefetchWrite,
                      .parameters = 1},
    X86HeaderFunction{.name = "_mm_setcsr",
                      .operation = X86Operation::SetMxcsr,
                      .parameters = 1},
    X86HeaderFunction{.name = "_mm_getcsr",
                      .operation = X86Operation::GetMxcsr,
                      .parameters = 0},
    X86HeaderFunction{
        .name = "__rdtsc", .operation = X86Operation::Rdtsc, .parameters = 0},
    X86HeaderFunction{
        .name = "__rdtscp", .operation = X86Operation::Rdtscp, .parameters = 1},
    X86HeaderFunction{
        .name = "__cpuid", .operation = X86Operation::Cpuid, .parameters = 2},
    X86HeaderFunction{
        .name = "__cpuidex", .operation = X86Operation::Cpuid, .parameters = 3},
    X86HeaderFunction{
        .name = "_xgetbv", .operation = X86Operation::Xgetbv, .parameters = 1},
};

/* the instruction a function with C language linkage is; None: none */
constexpr X86Operation x86_header_operation(std::string_view name,
                                            uint32_t parameters)
{
    if (!name.starts_with('_'))
        return X86Operation::None;
    for (const X86HeaderFunction &known : x86_header_functions)
        if (name == known.name && parameters == known.parameters)
            return known.operation;
    return X86Operation::None;
}

} // namespace cplusplus::sema2
