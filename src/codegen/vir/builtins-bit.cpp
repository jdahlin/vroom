/* Lower integer bit builtins to VIR. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"

/* Keep baseline x86 population counts in SSA so the allocator can place the
 * intermediates and the optimizer can simplify constant and masked inputs. */
static uint32_t virbuild_population_count(codegen_context *e, uint32_t ty,
                                          uint32_t x)
{
    if (!CODEGEN_IS_X64(e->compile_context) ||
        x86_feature_has(cc::x86_features_get(e->compile_context,
                                             e->walk_state->function_symbol),
                        X86_FEATURE_POPCNT))
        return virbuild_insn_append(e, vir::VIR_OP_POPCNT, ty, 0, x, 0, 0);

    uint32_t m1 = virbuild_constant_integer(e, ty, INT64_C(0x5555555555555555));
    uint32_t m2 = virbuild_constant_integer(e, ty, INT64_C(0x3333333333333333));
    uint32_t m4 = virbuild_constant_integer(e, ty, INT64_C(0x0f0f0f0f0f0f0f0f));
    uint32_t ones =
        virbuild_constant_integer(e, ty, INT64_C(0x0101010101010101));
    uint32_t t = virbuild_insn_append(e, vir::VIR_OP_LSHR, ty, 0, x,
                                      virbuild_constant_integer(e, ty, 1), 0);
    t = virbuild_insn_append(e, vir::VIR_OP_AND, ty, 0, t, m1, 0);
    x = virbuild_insn_append(e, vir::VIR_OP_SUB, ty, 0, x, t, 0);
    t = virbuild_insn_append(e, vir::VIR_OP_LSHR, ty, 0, x,
                             virbuild_constant_integer(e, ty, 2), 0);
    t = virbuild_insn_append(e, vir::VIR_OP_AND, ty, 0, t, m2, 0);
    x = virbuild_insn_append(e, vir::VIR_OP_AND, ty, 0, x, m2, 0);
    x = virbuild_insn_append(e, vir::VIR_OP_ADD, ty, 0, x, t, 0);
    t = virbuild_insn_append(e, vir::VIR_OP_LSHR, ty, 0, x,
                             virbuild_constant_integer(e, ty, 4), 0);
    x = virbuild_insn_append(e, vir::VIR_OP_ADD, ty, 0, x, t, 0);
    x = virbuild_insn_append(e, vir::VIR_OP_AND, ty, 0, x, m4, 0);
    x = virbuild_insn_append(e, vir::VIR_OP_MUL, ty, 0, x, ones, 0);
    int64_t selected;
    if (ty == vir::VIR_TYPE_I32) {
        selected = 24;
    } else {
        selected = 56;
    }
    return virbuild_insn_append(e, vir::VIR_OP_LSHR, ty, 0, x,
                                virbuild_constant_integer(e, ty, selected), 0);
}

static uint32_t virbuild_population_parity(codegen_context *e, uint32_t ty,
                                           uint32_t x)
{
    return virbuild_insn_append(e, vir::VIR_OP_AND, ty, 0,
                                virbuild_population_count(e, ty, x),
                                virbuild_constant_integer(e, ty, 1), 0);
}

static uint32_t virbuild_bswap16(codegen_context *e, uint32_t, uint32_t x)
{
    x = virbuild_insn_append(e, vir::VIR_OP_BSWAP, vir::VIR_TYPE_I32, 0,
                             virbuild_value_convert(e, x, vir::VIR_TYPE_I32), 0,
                             0);
    return virbuild_insn_append(
        e, vir::VIR_OP_LSHR, vir::VIR_TYPE_I32, 0, x,
        virbuild_constant_integer(e, vir::VIR_TYPE_I32, 16), 0);
}

static uint32_t virbuild_count_leading_zeros(codegen_context *e, uint32_t ty,
                                             uint32_t x)
{
    return virbuild_insn_append(e, vir::VIR_OP_CLZ, ty, vir::VIR_INSN_FLAG_NZ,
                                x, 0, 0);
}

static uint32_t virbuild_count_trailing_zeros(codegen_context *e, uint32_t ty,
                                              uint32_t x)
{
    return virbuild_insn_append(e, vir::VIR_OP_CTZ, ty, vir::VIR_INSN_FLAG_NZ,
                                x, 0, 0);
}

static uint32_t virbuild_bswap(codegen_context *e, uint32_t ty, uint32_t x)
{
    return virbuild_insn_append(e, vir::VIR_OP_BSWAP, ty, 0, x, 0, 0);
}

namespace codegen
{
/* ffs: 0 for 0, else one more than the trailing zeros */
static uint32_t virbuild_find_first_set(codegen_context *e, uint32_t ty,
                                        uint32_t x)
{
    uint32_t zero = virbuild_constant_integer(e, ty, 0);
    uint32_t nz = virbuild_insn_append(e, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32,
                                       1, x, zero, 0);
    /* (the top bit set: never zero, and the lowest set bit of a nonzero x unchanged) */
    int64_t top = INT64_MIN;
    if (ty == vir::VIR_TYPE_I32)
        top = INT32_MIN;
    uint32_t t = virbuild_insn_append(
        e, vir::VIR_OP_CTZ, ty, vir::VIR_INSN_FLAG_NZ,
        virbuild_insn_append(e, vir::VIR_OP_OR, ty, 0, x,
                             virbuild_constant_integer(e, ty, top), 0),
        0, 0);
    t = virbuild_insn_append(e, vir::VIR_OP_ADD, ty, 0, t,
                             virbuild_constant_integer(e, ty, 1), 0);
    return virbuild_insn_append(e, vir::VIR_OP_SELECT, ty, 0, nz, t, zero);
}
} // namespace codegen

VPRIV codegen_value virbuild_bitop(codegen_context *e, int bi, int size,
                                   codegen_value a)
{
    using lower_bit_builtin =
        uint32_t (*)(codegen_context *, uint32_t, uint32_t);
    static const struct {
        int id;
        lower_bit_builtin lower;
    } bindings[] = {
        {cc::CC_BUILTIN_CLZ, virbuild_count_leading_zeros},
        {cc::CC_BUILTIN_CLZL, virbuild_count_leading_zeros},
        {cc::CC_BUILTIN_CLZLL, virbuild_count_leading_zeros},
        {cc::CC_BUILTIN_CTZ, virbuild_count_trailing_zeros},
        {cc::CC_BUILTIN_CTZL, virbuild_count_trailing_zeros},
        {cc::CC_BUILTIN_CTZLL, virbuild_count_trailing_zeros},
        {cc::CC_BUILTIN_POPCOUNT, virbuild_population_count},
        {cc::CC_BUILTIN_POPCOUNTL, virbuild_population_count},
        {cc::CC_BUILTIN_POPCOUNTLL, virbuild_population_count},
        {cc::CC_BUILTIN_BSWAP32, virbuild_bswap},
        {cc::CC_BUILTIN_BSWAP64, virbuild_bswap},
        {cc::CC_BUILTIN_BSWAP16, virbuild_bswap16},
        {cc::CC_BUILTIN_PARITY, virbuild_population_parity},
        {cc::CC_BUILTIN_PARITYL, virbuild_population_parity},
        {cc::CC_BUILTIN_PARITYLL, virbuild_population_parity},
        {cc::CC_BUILTIN_FFS, codegen::virbuild_find_first_set},
        {cc::CC_BUILTIN_FFSL, codegen::virbuild_find_first_set},
        {cc::CC_BUILTIN_FFSLL, codegen::virbuild_find_first_set},
    };
    lower_bit_builtin lower = nullptr;
    for (auto binding : bindings) {
        if (binding.id == bi) {
            lower = binding.lower;
            break;
        }
    }
    if (!lower)
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_builtin));

    uint32_t ty = virbuild_integer_type(size);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_result_register_pick(e, &a, nullptr);
    virbuild_register_write(e, r, lower(e, ty, x));
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = (uint8_t)r);
}
