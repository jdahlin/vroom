/*
 * vector-operators.h: the WebAssembly instructions that compute from vectors
 * and scalars alone, which VIR's `wasm` names by their place here
 * (SPEC-vir.md 7.5.1e).  Names as LLVM's assembler has them; a letter per
 * operand and one for the result: v v128, i i32, l i64, f f32, d f64, e
 * externref (the two instructions on references).
 */
#ifndef VCC_ARCH_WASM_VECTOR_OPERATORS_H
#define VCC_ARCH_WASM_VECTOR_OPERATORS_H

#include <array>
#include <bit>
#include <cstdint>
#include <string_view>

namespace wasm
{

struct VectorOperator {
    std::string_view name;
    char result;
    std::string_view operands;
    /* the lanes its immediate chooses from; 0: it has none */
    uint8_t lanes;
};

constexpr VectorOperator vector_operator(std::string_view name, char result,
                                         std::string_view operands,
                                         uint8_t lanes = 0)
{
    return {
        .name = name, .result = result, .operands = operands, .lanes = lanes};
}

inline constexpr auto vector_operators = std::to_array<VectorOperator>({
    vector_operator("i8x16.splat", 'v', "i"),
    vector_operator("i8x16.extract_lane_s", 'i', "v", 16),
    vector_operator("i8x16.extract_lane_u", 'i', "v", 16),
    vector_operator("i8x16.replace_lane", 'v', "vi", 16),
    vector_operator("i8x16.eq", 'v', "vv"),
    vector_operator("i8x16.ne", 'v', "vv"),
    vector_operator("i8x16.lt_s", 'v', "vv"),
    vector_operator("i8x16.lt_u", 'v', "vv"),
    vector_operator("i8x16.gt_s", 'v', "vv"),
    vector_operator("i8x16.gt_u", 'v', "vv"),
    vector_operator("i8x16.le_s", 'v', "vv"),
    vector_operator("i8x16.le_u", 'v', "vv"),
    vector_operator("i8x16.ge_s", 'v', "vv"),
    vector_operator("i8x16.ge_u", 'v', "vv"),
    vector_operator("i8x16.abs", 'v', "v"),
    vector_operator("i8x16.neg", 'v', "v"),
    vector_operator("i8x16.all_true", 'i', "v"),
    vector_operator("i8x16.bitmask", 'i', "v"),
    vector_operator("i8x16.shl", 'v', "vi"),
    vector_operator("i8x16.shr_s", 'v', "vi"),
    vector_operator("i8x16.shr_u", 'v', "vi"),
    vector_operator("i8x16.add", 'v', "vv"),
    vector_operator("i8x16.sub", 'v', "vv"),
    vector_operator("i8x16.min_s", 'v', "vv"),
    vector_operator("i8x16.min_u", 'v', "vv"),
    vector_operator("i8x16.max_s", 'v', "vv"),
    vector_operator("i8x16.max_u", 'v', "vv"),
    vector_operator("i8x16.add_sat_s", 'v', "vv"),
    vector_operator("i8x16.add_sat_u", 'v', "vv"),
    vector_operator("i8x16.sub_sat_s", 'v', "vv"),
    vector_operator("i8x16.sub_sat_u", 'v', "vv"),
    vector_operator("i8x16.avgr_u", 'v', "vv"),
    vector_operator("i16x8.splat", 'v', "i"),
    vector_operator("i16x8.extract_lane_s", 'i', "v", 8),
    vector_operator("i16x8.extract_lane_u", 'i', "v", 8),
    vector_operator("i16x8.replace_lane", 'v', "vi", 8),
    vector_operator("i16x8.eq", 'v', "vv"),
    vector_operator("i16x8.ne", 'v', "vv"),
    vector_operator("i16x8.lt_s", 'v', "vv"),
    vector_operator("i16x8.lt_u", 'v', "vv"),
    vector_operator("i16x8.gt_s", 'v', "vv"),
    vector_operator("i16x8.gt_u", 'v', "vv"),
    vector_operator("i16x8.le_s", 'v', "vv"),
    vector_operator("i16x8.le_u", 'v', "vv"),
    vector_operator("i16x8.ge_s", 'v', "vv"),
    vector_operator("i16x8.ge_u", 'v', "vv"),
    vector_operator("i16x8.abs", 'v', "v"),
    vector_operator("i16x8.neg", 'v', "v"),
    vector_operator("i16x8.all_true", 'i', "v"),
    vector_operator("i16x8.bitmask", 'i', "v"),
    vector_operator("i16x8.shl", 'v', "vi"),
    vector_operator("i16x8.shr_s", 'v', "vi"),
    vector_operator("i16x8.shr_u", 'v', "vi"),
    vector_operator("i16x8.add", 'v', "vv"),
    vector_operator("i16x8.sub", 'v', "vv"),
    vector_operator("i16x8.mul", 'v', "vv"),
    vector_operator("i16x8.min_s", 'v', "vv"),
    vector_operator("i16x8.min_u", 'v', "vv"),
    vector_operator("i16x8.max_s", 'v', "vv"),
    vector_operator("i16x8.max_u", 'v', "vv"),
    vector_operator("i16x8.add_sat_s", 'v', "vv"),
    vector_operator("i16x8.add_sat_u", 'v', "vv"),
    vector_operator("i16x8.sub_sat_s", 'v', "vv"),
    vector_operator("i16x8.sub_sat_u", 'v', "vv"),
    vector_operator("i16x8.avgr_u", 'v', "vv"),
    vector_operator("i32x4.splat", 'v', "i"),
    vector_operator("i32x4.extract_lane", 'i', "v", 4),
    vector_operator("i32x4.replace_lane", 'v', "vi", 4),
    vector_operator("i32x4.eq", 'v', "vv"),
    vector_operator("i32x4.ne", 'v', "vv"),
    vector_operator("i32x4.lt_s", 'v', "vv"),
    vector_operator("i32x4.lt_u", 'v', "vv"),
    vector_operator("i32x4.gt_s", 'v', "vv"),
    vector_operator("i32x4.gt_u", 'v', "vv"),
    vector_operator("i32x4.le_s", 'v', "vv"),
    vector_operator("i32x4.le_u", 'v', "vv"),
    vector_operator("i32x4.ge_s", 'v', "vv"),
    vector_operator("i32x4.ge_u", 'v', "vv"),
    vector_operator("i32x4.abs", 'v', "v"),
    vector_operator("i32x4.neg", 'v', "v"),
    vector_operator("i32x4.all_true", 'i', "v"),
    vector_operator("i32x4.bitmask", 'i', "v"),
    vector_operator("i32x4.shl", 'v', "vi"),
    vector_operator("i32x4.shr_s", 'v', "vi"),
    vector_operator("i32x4.shr_u", 'v', "vi"),
    vector_operator("i32x4.add", 'v', "vv"),
    vector_operator("i32x4.sub", 'v', "vv"),
    vector_operator("i32x4.mul", 'v', "vv"),
    vector_operator("i32x4.min_s", 'v', "vv"),
    vector_operator("i32x4.min_u", 'v', "vv"),
    vector_operator("i32x4.max_s", 'v', "vv"),
    vector_operator("i32x4.max_u", 'v', "vv"),
    vector_operator("i64x2.splat", 'v', "l"),
    vector_operator("i64x2.extract_lane", 'l', "v", 2),
    vector_operator("i64x2.replace_lane", 'v', "vl", 2),
    vector_operator("i64x2.eq", 'v', "vv"),
    vector_operator("i64x2.ne", 'v', "vv"),
    vector_operator("i64x2.lt_s", 'v', "vv"),
    vector_operator("i64x2.gt_s", 'v', "vv"),
    vector_operator("i64x2.le_s", 'v', "vv"),
    vector_operator("i64x2.ge_s", 'v', "vv"),
    vector_operator("i64x2.abs", 'v', "v"),
    vector_operator("i64x2.neg", 'v', "v"),
    vector_operator("i64x2.all_true", 'i', "v"),
    vector_operator("i64x2.bitmask", 'i', "v"),
    vector_operator("i64x2.shl", 'v', "vi"),
    vector_operator("i64x2.shr_s", 'v', "vi"),
    vector_operator("i64x2.shr_u", 'v', "vi"),
    vector_operator("i64x2.add", 'v', "vv"),
    vector_operator("i64x2.sub", 'v', "vv"),
    vector_operator("i64x2.mul", 'v', "vv"),
    vector_operator("i8x16.popcnt", 'v', "v"),
    vector_operator("i8x16.swizzle", 'v', "vv"),
    vector_operator("i8x16.relaxed_swizzle", 'v', "vv"),
    vector_operator("i8x16.narrow_i16x8_s", 'v', "vv"),
    vector_operator("i8x16.narrow_i16x8_u", 'v', "vv"),
    vector_operator("i16x8.narrow_i32x4_s", 'v', "vv"),
    vector_operator("i16x8.narrow_i32x4_u", 'v', "vv"),
    vector_operator("i16x8.q15mulr_sat_s", 'v', "vv"),
    vector_operator("i16x8.relaxed_q15mulr_s", 'v', "vv"),
    vector_operator("i16x8.relaxed_dot_i8x16_i7x16_s", 'v', "vv"),
    vector_operator("i16x8.extend_low_i8x16_s", 'v', "v"),
    vector_operator("i16x8.extmul_low_i8x16_s", 'v', "vv"),
    vector_operator("i16x8.extend_high_i8x16_s", 'v', "v"),
    vector_operator("i16x8.extmul_high_i8x16_s", 'v', "vv"),
    vector_operator("i16x8.extadd_pairwise_i8x16_s", 'v', "v"),
    vector_operator("i16x8.extend_low_i8x16_u", 'v', "v"),
    vector_operator("i16x8.extmul_low_i8x16_u", 'v', "vv"),
    vector_operator("i16x8.extend_high_i8x16_u", 'v', "v"),
    vector_operator("i16x8.extmul_high_i8x16_u", 'v', "vv"),
    vector_operator("i16x8.extadd_pairwise_i8x16_u", 'v', "v"),
    vector_operator("i32x4.extend_low_i16x8_s", 'v', "v"),
    vector_operator("i32x4.extmul_low_i16x8_s", 'v', "vv"),
    vector_operator("i32x4.extend_high_i16x8_s", 'v', "v"),
    vector_operator("i32x4.extmul_high_i16x8_s", 'v', "vv"),
    vector_operator("i32x4.extadd_pairwise_i16x8_s", 'v', "v"),
    vector_operator("i32x4.extend_low_i16x8_u", 'v', "v"),
    vector_operator("i32x4.extmul_low_i16x8_u", 'v', "vv"),
    vector_operator("i32x4.extend_high_i16x8_u", 'v', "v"),
    vector_operator("i32x4.extmul_high_i16x8_u", 'v', "vv"),
    vector_operator("i32x4.extadd_pairwise_i16x8_u", 'v', "v"),
    vector_operator("i64x2.extend_low_i32x4_s", 'v', "v"),
    vector_operator("i64x2.extmul_low_i32x4_s", 'v', "vv"),
    vector_operator("i64x2.extend_high_i32x4_s", 'v', "v"),
    vector_operator("i64x2.extmul_high_i32x4_s", 'v', "vv"),
    vector_operator("i64x2.extend_low_i32x4_u", 'v', "v"),
    vector_operator("i64x2.extmul_low_i32x4_u", 'v', "vv"),
    vector_operator("i64x2.extend_high_i32x4_u", 'v', "v"),
    vector_operator("i64x2.extmul_high_i32x4_u", 'v', "vv"),
    vector_operator("i32x4.dot_i16x8_s", 'v', "vv"),
    vector_operator("i32x4.trunc_sat_f32x4_s", 'v', "v"),
    vector_operator("i32x4.trunc_sat_f64x2_s_zero", 'v', "v"),
    vector_operator("i32x4.relaxed_trunc_f32x4_s", 'v', "v"),
    vector_operator("i32x4.relaxed_trunc_f64x2_s_zero", 'v', "v"),
    vector_operator("i32x4.trunc_sat_f32x4_u", 'v', "v"),
    vector_operator("i32x4.trunc_sat_f64x2_u_zero", 'v', "v"),
    vector_operator("i32x4.relaxed_trunc_f32x4_u", 'v', "v"),
    vector_operator("i32x4.relaxed_trunc_f64x2_u_zero", 'v', "v"),
    vector_operator("f32x4.splat", 'v', "f"),
    vector_operator("f32x4.extract_lane", 'f', "v", 4),
    vector_operator("f32x4.replace_lane", 'v', "vf", 4),
    vector_operator("f32x4.eq", 'v', "vv"),
    vector_operator("f32x4.ne", 'v', "vv"),
    vector_operator("f32x4.lt", 'v', "vv"),
    vector_operator("f32x4.gt", 'v', "vv"),
    vector_operator("f32x4.le", 'v', "vv"),
    vector_operator("f32x4.ge", 'v', "vv"),
    vector_operator("f32x4.add", 'v', "vv"),
    vector_operator("f32x4.sub", 'v', "vv"),
    vector_operator("f32x4.mul", 'v', "vv"),
    vector_operator("f32x4.div", 'v', "vv"),
    vector_operator("f32x4.min", 'v', "vv"),
    vector_operator("f32x4.max", 'v', "vv"),
    vector_operator("f32x4.pmin", 'v', "vv"),
    vector_operator("f32x4.pmax", 'v', "vv"),
    vector_operator("f32x4.relaxed_min", 'v', "vv"),
    vector_operator("f32x4.relaxed_max", 'v', "vv"),
    vector_operator("f32x4.abs", 'v', "v"),
    vector_operator("f32x4.neg", 'v', "v"),
    vector_operator("f32x4.sqrt", 'v', "v"),
    vector_operator("f32x4.ceil", 'v', "v"),
    vector_operator("f32x4.floor", 'v', "v"),
    vector_operator("f32x4.trunc", 'v', "v"),
    vector_operator("f32x4.nearest", 'v', "v"),
    vector_operator("f64x2.splat", 'v', "d"),
    vector_operator("f64x2.extract_lane", 'd', "v", 2),
    vector_operator("f64x2.replace_lane", 'v', "vd", 2),
    vector_operator("f64x2.eq", 'v', "vv"),
    vector_operator("f64x2.ne", 'v', "vv"),
    vector_operator("f64x2.lt", 'v', "vv"),
    vector_operator("f64x2.gt", 'v', "vv"),
    vector_operator("f64x2.le", 'v', "vv"),
    vector_operator("f64x2.ge", 'v', "vv"),
    vector_operator("f64x2.add", 'v', "vv"),
    vector_operator("f64x2.sub", 'v', "vv"),
    vector_operator("f64x2.mul", 'v', "vv"),
    vector_operator("f64x2.div", 'v', "vv"),
    vector_operator("f64x2.min", 'v', "vv"),
    vector_operator("f64x2.max", 'v', "vv"),
    vector_operator("f64x2.pmin", 'v', "vv"),
    vector_operator("f64x2.pmax", 'v', "vv"),
    vector_operator("f64x2.relaxed_min", 'v', "vv"),
    vector_operator("f64x2.relaxed_max", 'v', "vv"),
    vector_operator("f64x2.abs", 'v', "v"),
    vector_operator("f64x2.neg", 'v', "v"),
    vector_operator("f64x2.sqrt", 'v', "v"),
    vector_operator("f64x2.ceil", 'v', "v"),
    vector_operator("f64x2.floor", 'v', "v"),
    vector_operator("f64x2.trunc", 'v', "v"),
    vector_operator("f64x2.nearest", 'v', "v"),
    vector_operator("f32x4.convert_i32x4_s", 'v', "v"),
    vector_operator("f32x4.convert_i32x4_u", 'v', "v"),
    vector_operator("f32x4.demote_f64x2_zero", 'v', "v"),
    vector_operator("f64x2.convert_low_i32x4_s", 'v', "v"),
    vector_operator("f64x2.convert_low_i32x4_u", 'v', "v"),
    vector_operator("f64x2.promote_low_f32x4", 'v', "v"),
    vector_operator("v128.not", 'v', "v"),
    vector_operator("v128.and", 'v', "vv"),
    vector_operator("v128.andnot", 'v', "vv"),
    vector_operator("v128.or", 'v', "vv"),
    vector_operator("v128.xor", 'v', "vv"),
    vector_operator("v128.any_true", 'i', "v"),
    vector_operator("i32.trunc_sat_f32_s", 'i', "f"),
    vector_operator("i32.trunc_sat_f64_s", 'i', "d"),
    vector_operator("i64.trunc_sat_f32_s", 'l', "f"),
    vector_operator("i64.trunc_sat_f64_s", 'l', "d"),
    vector_operator("i32.trunc_sat_f32_u", 'i', "f"),
    vector_operator("i32.trunc_sat_f64_u", 'i', "d"),
    vector_operator("i64.trunc_sat_f32_u", 'l', "f"),
    vector_operator("i64.trunc_sat_f64_u", 'l', "d"),
    vector_operator("f32.min", 'f', "ff"),
    vector_operator("f32.max", 'f', "ff"),
    vector_operator("f64.min", 'd', "dd"),
    vector_operator("f64.max", 'd', "dd"),
    vector_operator("ref.is_null", 'i', "e"),
    vector_operator("ref.null_extern", 'e', ""),
});

/* the instructions VIR's `wasmeffect` names by their place here in its
   flags: those that trap or use memory or a global, and those of three
   operands.  p is an address, n an integer of an address's size */
inline constexpr auto effect_operators = std::to_array<VectorOperator>({
    vector_operator("i32.trunc_f32_s", 'i', "f"),
    vector_operator("i32.trunc_f64_s", 'i', "d"),
    vector_operator("i64.trunc_f32_s", 'l', "f"),
    vector_operator("i64.trunc_f64_s", 'l', "d"),
    vector_operator("i32.trunc_f32_u", 'i', "f"),
    vector_operator("i32.trunc_f64_u", 'i', "d"),
    vector_operator("i64.trunc_f32_u", 'l', "f"),
    vector_operator("i64.trunc_f64_u", 'l', "d"),
    vector_operator("memory.atomic.wait32\t0", 'i', "pil"),
    vector_operator("memory.atomic.wait64\t0", 'i', "pll"),
    vector_operator("memory.atomic.notify\t0", 'i', "pi"),
    vector_operator("memory.size\t0", 'n', ""),
    vector_operator("memory.grow\t0", 'n', "n"),
    vector_operator("global.get\t__tls_size", 'n', ""),
    vector_operator("global.get\t__tls_align", 'n', ""),
    vector_operator("global.get\t__tls_base", 'n', ""),
    vector_operator("f32x4.relaxed_madd", 'v', "vvv"),
    vector_operator("f32x4.relaxed_nmadd", 'v', "vvv"),
    vector_operator("f64x2.relaxed_madd", 'v', "vvv"),
    vector_operator("f64x2.relaxed_nmadd", 'v', "vvv"),
    vector_operator("i8x16.relaxed_laneselect", 'v', "vvv"),
    vector_operator("i16x8.relaxed_laneselect", 'v', "vvv"),
    vector_operator("i32x4.relaxed_laneselect", 'v', "vvv"),
    vector_operator("i64x2.relaxed_laneselect", 'v', "vvv"),
    vector_operator("i32x4.relaxed_dot_i8x16_i7x16_add_s", 'v', "vvv"),
    vector_operator("f32x4.relaxed_dot_bf16x8_add_f32", 'v', "vvv"),
    vector_operator("throw\t__cpp_exception", ' ', "p"),
    vector_operator("throw\t__c_longjmp", ' ', "p"),
    vector_operator("i32.atomic.rmw8.and_u\t0", 'i', "pi"),
    vector_operator("i32.atomic.rmw16.and_u\t0", 'i', "pi"),
    vector_operator("i32.atomic.rmw.and\t0", 'i', "pi"),
    vector_operator("i64.atomic.rmw.and\t0", 'l', "pl"),
    vector_operator("i32.atomic.rmw8.or_u\t0", 'i', "pi"),
    vector_operator("i32.atomic.rmw16.or_u\t0", 'i', "pi"),
    vector_operator("i32.atomic.rmw.or\t0", 'i', "pi"),
    vector_operator("i64.atomic.rmw.or\t0", 'l', "pl"),
    vector_operator("i32.atomic.rmw8.xor_u\t0", 'i', "pi"),
    vector_operator("i32.atomic.rmw16.xor_u\t0", 'i', "pi"),
    vector_operator("i32.atomic.rmw.xor\t0", 'i', "pi"),
    vector_operator("i64.atomic.rmw.xor\t0", 'l', "pl"),
});

/* the c of a `wasm` instruction: which, and the lane it takes */
constexpr uint32_t vector_operator_code(uint32_t at, uint32_t lane = 0)
{
    return at | lane << 16;
}
constexpr const VectorOperator &vector_operator_of(uint32_t code)
{
    return vector_operators[code & 0xfff];
}
constexpr uint32_t vector_operator_lane(uint32_t code)
{
    return code >> 16;
}

inline constexpr uint32_t vector_operator_none = UINT32_MAX;
/* `shape`.`operation` ("i32x4", "add"); vector_operator_none: no such */
constexpr uint32_t vector_operator_find(std::string_view shape,
                                        std::string_view operation)
{
    for (uint32_t at = 0; at < vector_operators.size(); at++) {
        const std::string_view name = vector_operators[at].name;

        if (name.size() == shape.size() + 1 + operation.size() &&
            name.starts_with(shape) && name.ends_with(operation))
            return at;
    }
    return vector_operator_none;
}

/* the row of `operators` with this name */
constexpr uint32_t operator_named(const auto &operators, std::string_view name)
{
    for (uint32_t at = 0; at < operators.size(); at++)
        if (operators[at].name == name)
            return at;
    return vector_operator_none;
}

/* the bitwise operations on an object other threads may use: the row of
   effect_operators, for one of 1, 2, 4 or 8 bytes */
enum class AtomicBits : uint8_t { And, Or, Xor };
constexpr uint32_t atomic_bits_row(AtomicBits operation, uint32_t bytes)
{
    constexpr uint32_t sizes = 4;

    return operator_named(effect_operators, "i32.atomic.rmw8.and_u\t0") +
           static_cast<uint32_t>(operation) * sizes +
           static_cast<uint32_t>(std::countr_zero(bytes));
}
static_assert(effect_operators[atomic_bits_row(AtomicBits::Xor, 8)].name ==
              "i64.atomic.rmw.xor\t0");

} // namespace wasm

#endif
