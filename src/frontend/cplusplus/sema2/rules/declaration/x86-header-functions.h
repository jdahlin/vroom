/*
 * x86-header-functions.h: [impl.clang] the functions <immintrin.h> and its
 * headers declare and define nowhere: clang's builtins of those names, each
 * an instruction.  A declaration with C language linkage, clang's name and
 * clang's signature is one (Function::header_instruction); another function
 * of the name is the program's own.
 */
#pragma once

#include "../../context/context.h"

#include <array>
#include <string_view>

namespace cplusplus::sema2
{

/* a type in one of clang's declarations: a fundamental type, or a pointer
   to one with these cv-qualifiers */
struct X86HeaderType {
    FundamentalType type = FundamentalType::Void;
    bool pointer = false;
    CvQualifiers pointee{};

    bool is(Type written) const
    {
        if (!pointer)
            return written == Type::fundamental(type);
        auto to = written.as_pointer();
        return to && to->pointee().unqualified() == Type::fundamental(type) &&
               to->pointee().qualifiers() == pointee;
    }
};

struct X86HeaderFunction {
    std::string_view name;
    X86Operation operation;
    X86HeaderType returns{};
    std::array<X86HeaderType, 3> parameters{};
    uint32_t count = 0;
};

inline constexpr X86HeaderType x86_void{};
inline constexpr X86HeaderType x86_int{.type = FundamentalType::Int};
inline constexpr X86HeaderType x86_unsigned{.type =
                                                FundamentalType::UnsignedInt};
inline constexpr X86HeaderType x86_unsigned_long_long{
    .type = FundamentalType::UnsignedLongLongInt};
inline constexpr X86HeaderType x86_int_pointer{.type = FundamentalType::Int,
                                               .pointer = true};

inline constexpr std::array x86_header_functions = {
    X86HeaderFunction{.name = "_mm_pause", .operation = X86Operation::Pause},
    X86HeaderFunction{.name = "_mm_lfence", .operation = X86Operation::Lfence},
    X86HeaderFunction{.name = "_mm_mfence", .operation = X86Operation::Mfence},
    X86HeaderFunction{.name = "_mm_sfence", .operation = X86Operation::Sfence},
    X86HeaderFunction{
        .name = "_mm_clflush",
        .operation = X86Operation::Clflush,
        .parameters = {{{.pointer = true, .pointee = {.const_ = true}}}},
        .count = 1},
    X86HeaderFunction{.name = "_m_prefetch",
                      .operation = X86Operation::Prefetch,
                      .parameters = {{{.pointer = true}}},
                      .count = 1},
    X86HeaderFunction{
        .name = "_m_prefetchw",
        .operation = X86Operation::PrefetchWrite,
        .parameters = {{{.pointer = true,
                         .pointee = {.const_ = true, .volatile_ = true}}}},
        .count = 1},
    X86HeaderFunction{.name = "_mm_setcsr",
                      .operation = X86Operation::SetMxcsr,
                      .parameters = {x86_unsigned},
                      .count = 1},
    X86HeaderFunction{.name = "_mm_getcsr",
                      .operation = X86Operation::GetMxcsr,
                      .returns = x86_unsigned},
    X86HeaderFunction{.name = "__rdtsc",
                      .operation = X86Operation::Rdtsc,
                      .returns = x86_unsigned_long_long},
    X86HeaderFunction{.name = "__rdtscp",
                      .operation = X86Operation::Rdtscp,
                      .returns = x86_unsigned_long_long,
                      .parameters = {{{.type = FundamentalType::UnsignedInt,
                                       .pointer = true}}},
                      .count = 1},
    X86HeaderFunction{.name = "__cpuid",
                      .operation = X86Operation::Cpuid,
                      .parameters = {x86_int_pointer, x86_int},
                      .count = 2},
    X86HeaderFunction{.name = "__cpuidex",
                      .operation = X86Operation::Cpuid,
                      .parameters = {x86_int_pointer, x86_int, x86_int},
                      .count = 3},
    X86HeaderFunction{.name = "_xgetbv",
                      .operation = X86Operation::Xgetbv,
                      .returns = x86_unsigned_long_long,
                      .parameters = {x86_unsigned},
                      .count = 1},
};

/* the instruction the function `declared`, of this name and with C language
   linkage, is; None: none */
inline X86Operation x86_header_operation(std::string_view name,
                                         Function declared)
{
    if (!name.starts_with('_'))
        return X86Operation::None;
    ParameterList parameters = declared.parameters();
    for (const X86HeaderFunction &known : x86_header_functions) {
        if (name != known.name || parameters.size() != known.count ||
            parameters.variadic() || !known.returns.is(declared.return_type()))
            continue;
        uint32_t i = 0;
        bool same = true;
        for (Parameter parameter : parameters)
            same = known.parameters[i++].is(parameter.type) && same;
        if (same)
            return known.operation;
    }
    return X86Operation::None;
}

} // namespace cplusplus::sema2
