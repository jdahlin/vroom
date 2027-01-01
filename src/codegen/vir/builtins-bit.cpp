/* Lower integer bit builtins to VIR. */
module;

#include <array>
#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;
import :walk;
import :builder;

extern "C++" {

namespace codegen
{

static uint32_t virbuild_population_count(CodegenContext *e, vir::Type ty,
                                          uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Popcnt, ty, 0, x, 0, 0);
}

static uint32_t virbuild_population_parity(CodegenContext *e, vir::Type ty,
                                           uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::And, ty, 0,
                                virbuild_population_count(e, ty, x),
                                virbuild_constant_integer(e, ty, 1), 0);
}

static uint32_t virbuild_bswap16(CodegenContext *e, vir::Type, uint32_t x)
{
    x = virbuild_insn_append(e, vir::Op::Bswap, vir::Type::I32, 0,
                             virbuild_value_convert(e, x, vir::Type::I32), 0,
                             0);
    return virbuild_insn_append(
        e, vir::Op::Lshr, vir::Type::I32, 0, x,
        virbuild_constant_integer(e, vir::Type::I32, 16), 0);
}

static uint32_t virbuild_count_leading_zeros(CodegenContext *e, vir::Type ty,
                                             uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Clz, ty, vir::VirInsnFlagNz, x, 0,
                                0);
}

static uint32_t virbuild_count_trailing_zeros(CodegenContext *e, vir::Type ty,
                                              uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Ctz, ty, vir::VirInsnFlagNz, x, 0,
                                0);
}

static uint32_t virbuild_bswap(CodegenContext *e, vir::Type ty, uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Bswap, ty, 0, x, 0, 0);
}

/* ffs: 0 for 0, else one more than the trailing zeros */
static uint32_t virbuild_find_first_set(CodegenContext *e, vir::Type ty,
                                        uint32_t x)
{
    uint32_t zero = virbuild_constant_integer(e, ty, 0);
    uint32_t nz =
        virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32, 1, x, zero, 0);
    /* (the top bit set: never zero, and the lowest set bit of a nonzero x unchanged) */
    int64_t top = INT64_MIN;
    if (ty == vir::Type::I32)
        top = INT32_MIN;
    uint32_t t = virbuild_insn_append(
        e, vir::Op::Ctz, ty, vir::VirInsnFlagNz,
        virbuild_insn_append(e, vir::Op::Or, ty, 0, x,
                             virbuild_constant_integer(e, ty, top), 0),
        0, 0);
    t = virbuild_insn_append(e, vir::Op::Add, ty, 0, t,
                             virbuild_constant_integer(e, ty, 1), 0);
    return virbuild_insn_append(e, vir::Op::Select, ty, 0, nz, t, zero);
}

CodegenValue virbuild_bitop(CodegenContext *e, cc::BuiltinId bi, int size,
                            CodegenValue a)
{
    using LowerBitBuiltin = uint32_t (*)(CodegenContext *, vir::Type, uint32_t);
    struct Binding {
        cc::BuiltinId id;
        LowerBitBuiltin lower;
    };
    static const auto bindings = std::to_array<Binding>({
        {.id = cc::BuiltinId::Clz, .lower = virbuild_count_leading_zeros},
        {.id = cc::BuiltinId::Clzl, .lower = virbuild_count_leading_zeros},
        {.id = cc::BuiltinId::Clzll, .lower = virbuild_count_leading_zeros},
        {.id = cc::BuiltinId::Ctz, .lower = virbuild_count_trailing_zeros},
        {.id = cc::BuiltinId::Ctzl, .lower = virbuild_count_trailing_zeros},
        {.id = cc::BuiltinId::Ctzll, .lower = virbuild_count_trailing_zeros},
        {.id = cc::BuiltinId::Popcount, .lower = virbuild_population_count},
        {.id = cc::BuiltinId::Popcountl, .lower = virbuild_population_count},
        {.id = cc::BuiltinId::Popcountll, .lower = virbuild_population_count},
        {.id = cc::BuiltinId::Bswap32, .lower = virbuild_bswap},
        {.id = cc::BuiltinId::Bswap64, .lower = virbuild_bswap},
        {.id = cc::BuiltinId::Bswap16, .lower = virbuild_bswap16},
        {.id = cc::BuiltinId::Parity, .lower = virbuild_population_parity},
        {.id = cc::BuiltinId::Parityl, .lower = virbuild_population_parity},
        {.id = cc::BuiltinId::Parityll, .lower = virbuild_population_parity},
        {.id = cc::BuiltinId::Ffs, .lower = codegen::virbuild_find_first_set},
        {.id = cc::BuiltinId::Ffsl, .lower = codegen::virbuild_find_first_set},
        {.id = cc::BuiltinId::Ffsll, .lower = codegen::virbuild_find_first_set},
    });
    LowerBitBuiltin lower = nullptr;
    for (auto binding : bindings) {
        if (binding.id == bi) {
            lower = binding.lower;
            break;
        }
    }
    if (!lower)
        virbuild_fail(e, virbuild_failure(VirbuildFailureUnsupportedBuiltin));

    vir::Type ty = virbuild_integer_type(size);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_result_register_pick(e, &a, nullptr);
    virbuild_register_write(e, r, lower(e, ty, x));
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}
} // namespace codegen

} // extern "C++"
