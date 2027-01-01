/*
 * builtin-arguments.h: [impl.clang] the arguments of a builtin that shall be
 * constants, and which: what clang's SemaChecking.cpp asks of each.  Both
 * front ends evaluate the argument, converted to its parameter's type (an
 * alignment as written), and ask here.
 */
#pragma once

#include <array>
#include <stdint.h>
#include <string_view>
#include "common/int128.h"

namespace frontend
{

enum class ConstantArgumentKind : uint8_t {
    Range,       /* an integer from 0 to `limit` */
    Alignment,   /* a power of two, at least `limit` */
    Probability, /* a floating-point number from 0 to 1 */
};

struct ConstantArgument {
    std::string_view builtin;
    uint8_t at; /* the argument, from 0 */
    ConstantArgumentKind kind;
    uint32_t limit;
};

inline constexpr auto constant_arguments = std::to_array<ConstantArgument>({
    {"__builtin_object_size", 1, ConstantArgumentKind::Range, 3},
    {"__builtin_dynamic_object_size", 1, ConstantArgumentKind::Range, 3},
    {"__builtin_return_address", 0, ConstantArgumentKind::Range, 0xffff},
    {"__builtin_frame_address", 0, ConstantArgumentKind::Range, 0xffff},
    {"__builtin_isfpclass", 1, ConstantArgumentKind::Range, 0x3ff},
    {"__builtin_prefetch", 1, ConstantArgumentKind::Range, 1},
    {"__builtin_prefetch", 2, ConstantArgumentKind::Range, 3},
    {"__builtin_memcpy_inline", 2, ConstantArgumentKind::Range, UINT32_MAX},
    {"__builtin_memset_inline", 2, ConstantArgumentKind::Range, UINT32_MAX},
    {"__builtin_assume_aligned", 1, ConstantArgumentKind::Alignment, 1},
    /* (in bits) */
    {"__builtin_alloca_with_align", 1, ConstantArgumentKind::Alignment, 8},
    {"__builtin_alloca_with_align_uninitialized", 1,
     ConstantArgumentKind::Alignment, 8},
    {"__builtin_expect_with_probability", 2, ConstantArgumentKind::Probability,
     1},
});

/* what is asked of argument `at` of the builtin, or null */
constexpr const ConstantArgument *constant_argument(std::string_view builtin,
                                                    uint32_t at)
{
    for (const ConstantArgument &row : constant_arguments)
        if (row.at == at && row.builtin == builtin)
            return &row;
    return {};
}

/* clang's error for an alignment that is not one, or null */
constexpr const char *alignment_fault(const ConstantArgument &is,
                                      common::UInt128 value)
{
    if (value == 0 || (value & (value - 1)) != 0)
        return "requested alignment is not a power of 2";
    if (value < is.limit)
        return "requested alignment must be 8 or greater";
    return {};
}

inline constexpr const char *probability_not_constant =
    "probability argument to __builtin_expect_with_probability must be "
    "constant floating-point expression";
inline constexpr const char *probability_out_of_range =
    "probability argument to __builtin_expect_with_probability is outside the "
    "range [0.0, 1.0]";

} // namespace frontend
