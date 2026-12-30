/*
 * lower-quads.cpp: f128: its 16 bytes in memory, as a u128's.  No CPU
 * calculates with one: prelude-quads.cpp has the functions, of its bits, for
 * a program and for a constant.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

struct QuadRow {
    std::string_view name;
    const char *function;
};
/* core's intrinsics of an f128 that need no library */
static constexpr auto quad_functions = std::to_array<QuadRow>({
    {.name = "sqrtf128", .function = "__quad_root"},
    {.name = "fmaf128", .function = "__quad_fused"},
    {.name = "fmuladdf128", .function = "__quad_fused"},
    {.name = "floorf128", .function = "__quad_floor"},
    {.name = "ceilf128", .function = "__quad_ceiling"},
    {.name = "truncf128", .function = "__quad_truncated"},
    {.name = "roundf128", .function = "__quad_nearest"},
    {.name = "round_ties_evenf128", .function = "__quad_nearest_even"},
    {.name = "copysignf128", .function = "__quad_signed"},
});

const char *quad_function(std::string_view intrinsic)
{
    for (const QuadRow &row : quad_functions)
        if (row.name == intrinsic)
            return row.function;
    return nullptr;
}

Value FunctionLowering::quad_arithmetic(Binary op, Value x, Value y)
{
    const char *function = "__quad_add";
    switch (op) {
    case Binary::Sub:
        function = "__quad_subtract";
        break;
    case Binary::Mul:
        function = "__quad_multiply";
        break;
    case Binary::Div:
        function = "__quad_divide";
        break;
    case Binary::Rem:
        function = "__quad_remainder";
        break;
    default:
        VCHECK(op == Binary::Add);
        break;
    }
    const std::array<Value, 2> both = {x, y};
    return call_prelude(function, both.data());
}

/* (2 is what __quad_order says of a NaN) */
Value FunctionLowering::quad_compare(Compare how, Value x, Value y)
{
    const std::array<Value, 2> both = {x, y};
    const Value order = call_prelude("__quad_order", both.data());
    switch (how) {
    case Compare::Gt:
        return b.compare(Compare::Eq, order, b.integer(order.type, 1), false);
    case Compare::Ge:
        return b.compare(Compare::Lt, order, b.integer(order.type, 2), false);
    default:
        return b.compare(how, order, b.integer(order.type, 0), true);
    }
}

/* one of them is an f128, not both; an integer as float_to_integer has it */
Value FunctionLowering::quad_convert(Value v, Type *from, Type *to)
{
    Type *bits = types.integer(Type::wide_bits, false);
    if (from->is_quad() && !to->is(Type::Kind::Float)) {
        Bits least = 0;
        if (to->is_signed)
            least = Bits{1} << (to->bits - 1);
        const std::array<Value, 3> arguments = {
            v, wide_number(integer_greatest(*to)), wide_number(least)};
        return convert_number(
            call_prelude("__quad_to_integer", arguments.data()), bits, to);
    }
    if (from->is_quad()) {
        const char *function = "__quad_to_double";
        if (to->is_half())
            function = "__quad_to_half";
        else if (to == types.f32)
            function = "__quad_to_single";
        return call_prelude(function, &v);
    }
    if (from->is(Type::Kind::Float)) {
        v = convert_number(v, from, types.f64);
        return call_prelude("__quad_of_double", &v);
    }
    const std::array<Value, 2> arguments = {
        convert_number(v, from,
                       types.integer(Type::wide_bits, from->is_signed)),
        b.integer(vir::Type::I32, static_cast<int64_t>(from->is_signed))};
    return call_prelude("__quad_of_integer", arguments.data());
}

/* v with its sign set, cleared or the other */
Value FunctionLowering::quad_with_sign(Binary op, Value v)
{
    auto [low, high] = open_wide(v);
    int64_t mask = INT64_MIN;
    if (op == Binary::And)
        mask = INT64_MAX;
    return make_wide(
        {.low = low,
         .high = combine(op, high, b.integer(vir::Type::I64, mask))});
}

} // namespace rust

} // extern "C++"
