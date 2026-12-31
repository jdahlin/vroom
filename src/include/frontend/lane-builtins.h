/*
 * lane-builtins.h: clang's type-generic builtins of a vector's lanes
 * (__builtin_elementwise_pow, __builtin_reduce_maximum) and of a scalar as
 * one lane: how many arguments, of what, and what a lane of the result is.
 */
#pragma once

#include <array>
#include <stdint.h>
#include <string_view>

namespace frontend
{

enum class LaneOperand : uint8_t { Floating, Integer };

enum class LaneForm : uint8_t {
    Each,     /* a lane of the result of each lane of the arguments */
    Sum,      /* a reduction: the second argument, or `none`, and the lanes,
                 with the operator `lane` between them */
    Smallest, /* a reduction: `lane` of what the lanes before it gave ($a) and
                 the next ($b) */
};

/* `lane` is C.  $a, $b and $c: the arguments' lanes; $u: an integer lane's
   unsigned type; $n: its bits; $f: the suffix of the C library's functions of
   a floating-point lane; $z: $b, or $n without a second argument */
struct LaneBuiltin {
    const char *name;
    LaneOperand operand;
    uint8_t least, most; /* arguments */
    LaneForm form;
    const char *lane;
    const char *none = "";
};

/* the C library's function of the same name */
constexpr LaneBuiltin lane_function(const char *name, uint8_t arguments,
                                    const char *lane)
{
    return {.name = name,
            .operand = LaneOperand::Floating,
            .least = arguments,
            .most = arguments,
            .form = LaneForm::Each,
            .lane = lane};
}

constexpr LaneBuiltin lane_bits(const char *name, uint8_t least, uint8_t most,
                                const char *lane)
{
    return {.name = name,
            .operand = LaneOperand::Integer,
            .least = least,
            .most = most,
            .form = LaneForm::Each,
            .lane = lane};
}

/* IEEE 754-2019's maximum and minimum: of a NaN a NaN, and -0 below +0 */
inline constexpr const char *lane_maximum =
    "$a != $a || $b != $b ? $a + $b : "
    "$a == $b ? (__builtin_signbit($a) ? $b : $a) : $a > $b ? $a : $b";
inline constexpr const char *lane_minimum =
    "$a != $a || $b != $b ? $a + $b : "
    "$a == $b ? (__builtin_signbit($a) ? $a : $b) : $a < $b ? $a : $b";
/* ... maximumNumber and minimumNumber: of a NaN and a number the number */
inline constexpr const char *lane_maximum_number =
    "$a != $a ? $b : $b != $b ? $a : "
    "$a == $b ? (__builtin_signbit($a) ? $b : $a) : $a > $b ? $a : $b";
inline constexpr const char *lane_minimum_number =
    "$a != $a ? $b : $b != $b ? $a : "
    "$a == $b ? (__builtin_signbit($a) ? $a : $b) : $a < $b ? $a : $b";

inline constexpr auto lane_builtins = std::to_array<LaneBuiltin>({
    lane_function("__builtin_elementwise_acos", 1, "__builtin_acos$f($a)"),
    lane_function("__builtin_elementwise_asin", 1, "__builtin_asin$f($a)"),
    lane_function("__builtin_elementwise_atan", 1, "__builtin_atan$f($a)"),
    lane_function("__builtin_elementwise_atan2", 2,
                  "__builtin_atan2$f($a, $b)"),
    lane_function("__builtin_elementwise_canonicalize", 1, "$a * 1"),
    lane_function("__builtin_elementwise_ceil", 1, "__builtin_ceil$f($a)"),
    lane_function("__builtin_elementwise_copysign", 2,
                  "__builtin_copysign$f($a, $b)"),
    lane_function("__builtin_elementwise_cos", 1, "__builtin_cos$f($a)"),
    lane_function("__builtin_elementwise_cosh", 1, "__builtin_cosh$f($a)"),
    lane_function("__builtin_elementwise_exp", 1, "__builtin_exp$f($a)"),
    lane_function("__builtin_elementwise_exp10", 1, "__builtin_exp10$f($a)"),
    lane_function("__builtin_elementwise_exp2", 1, "__builtin_exp2$f($a)"),
    lane_function("__builtin_elementwise_floor", 1, "__builtin_floor$f($a)"),
    lane_function("__builtin_elementwise_fma", 3,
                  "__builtin_fma$f($a, $b, $c)"),
    lane_function("__builtin_elementwise_fmod", 2, "__builtin_fmod$f($a, $b)"),
    /* (the second argument's lanes are integers) */
    lane_function("__builtin_elementwise_ldexp", 2,
                  "__builtin_ldexp$f($a, $b)"),
    lane_function("__builtin_elementwise_log", 1, "__builtin_log$f($a)"),
    lane_function("__builtin_elementwise_log10", 1, "__builtin_log10$f($a)"),
    lane_function("__builtin_elementwise_log2", 1, "__builtin_log2$f($a)"),
    lane_function("__builtin_elementwise_maximum", 2, lane_maximum),
    lane_function("__builtin_elementwise_maximumnum", 2, lane_maximum_number),
    lane_function("__builtin_elementwise_maxnum", 2,
                  "__builtin_fmax$f($a, $b)"),
    lane_function("__builtin_elementwise_minimum", 2, lane_minimum),
    lane_function("__builtin_elementwise_minimumnum", 2, lane_minimum_number),
    lane_function("__builtin_elementwise_minnum", 2,
                  "__builtin_fmin$f($a, $b)"),
    lane_function("__builtin_elementwise_nearbyint", 1,
                  "__builtin_nearbyint$f($a)"),
    lane_function("__builtin_elementwise_pow", 2, "__builtin_pow$f($a, $b)"),
    lane_function("__builtin_elementwise_rint", 1, "__builtin_rint$f($a)"),
    lane_function("__builtin_elementwise_round", 1, "__builtin_round$f($a)"),
    lane_function("__builtin_elementwise_roundeven", 1,
                  "__builtin_roundeven$f($a)"),
    lane_function("__builtin_elementwise_sin", 1, "__builtin_sin$f($a)"),
    lane_function("__builtin_elementwise_sinh", 1, "__builtin_sinh$f($a)"),
    lane_function("__builtin_elementwise_sqrt", 1, "__builtin_sqrt$f($a)"),
    lane_function("__builtin_elementwise_tan", 1, "__builtin_tan$f($a)"),
    lane_function("__builtin_elementwise_tanh", 1, "__builtin_tanh$f($a)"),
    lane_function("__builtin_elementwise_trunc", 1, "__builtin_trunc$f($a)"),
    lane_bits("__builtin_elementwise_bitreverse", 1, 1,
              "__builtin_bitreverse$n(($u)$a)"),
    lane_bits("__builtin_elementwise_clmul", 2, 2,
              "({ $u __x = ($u)$a, __y = ($u)$b, __r = 0; for (int __i = 0; "
              "__i < $n; __i++) if (__y >> __i & 1) __r ^= ($u)(__x << __i); "
              "__r; })"),
    lane_bits("__builtin_elementwise_clzg", 1, 2,
              "($u)$a ? __builtin_clzll(($u)$a) - (64 - $n) : $z"),
    lane_bits("__builtin_elementwise_ctzg", 1, 2,
              "($u)$a ? __builtin_ctzll(($u)$a) : $z"),
    lane_bits("__builtin_elementwise_fshl", 3, 3,
              "($u)$c % $n ? ($u)(($u)$a << ($u)$c % $n | ($u)$b >> ($n - "
              "($u)$c % $n)) : $a"),
    lane_bits("__builtin_elementwise_fshr", 3, 3,
              "($u)$c % $n ? ($u)(($u)$b >> ($u)$c % $n | ($u)$a << ($n - "
              "($u)$c % $n)) : $b"),
    lane_bits("__builtin_elementwise_pdep", 2, 2,
              "({ $u __x = ($u)$a, __m = ($u)$b, __r = 0; for (; __m; __m &= "
              "($u)(__m - 1), __x >>= 1) if (__x & 1) __r |= __m & -__m; __r; "
              "})"),
    lane_bits("__builtin_elementwise_pext", 2, 2,
              "({ $u __x = ($u)$a, __m = ($u)$b, __r = 0, __k = 1; for (; __m; "
              "__m &= ($u)(__m - 1), __k = ($u)(__k << 1)) if (__x & (__m & "
              "-__m)) __r |= __k; __r; })"),
    lane_bits("__builtin_elementwise_popcount", 1, 1,
              "__builtin_popcountll(($u)$a)"),
    {.name = "__builtin_reduce_assoc_fadd",
     .operand = LaneOperand::Floating,
     .least = 1,
     .most = 2,
     .form = LaneForm::Sum,
     .lane = " + ",
     .none = "-0.0f"},
    {.name = "__builtin_reduce_in_order_fadd",
     .operand = LaneOperand::Floating,
     .least = 2,
     .most = 2,
     .form = LaneForm::Sum,
     .lane = " + "},
    {.name = "__builtin_reduce_maximum",
     .operand = LaneOperand::Floating,
     .least = 1,
     .most = 1,
     .form = LaneForm::Smallest,
     .lane = lane_maximum},
    {.name = "__builtin_reduce_minimum",
     .operand = LaneOperand::Floating,
     .least = 1,
     .most = 1,
     .form = LaneForm::Smallest,
     .lane = lane_minimum},
    {.name = "__builtin_reduce_mul",
     .operand = LaneOperand::Integer,
     .least = 1,
     .most = 1,
     .form = LaneForm::Sum,
     .lane = " * ($u)",
     .none = "1ull"},
});

constexpr const LaneBuiltin *lane_builtin(std::string_view name)
{
    for (const LaneBuiltin &row : lane_builtins)
        if (row.name == name)
            return &row;
    return {};
}

} // namespace frontend
