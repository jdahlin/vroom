/* Lower integer bit builtins to VIR. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"

/* Keep baseline x86 population counts in SSA so the allocator can place the
 * intermediates and the optimizer can simplify constant and masked inputs. */
static uint32_t virbuild_population_count(codegen_context *e, vir::Type ty,
                                          uint32_t x)
{
    if (!CODEGEN_IS_X64(e->compile_context) ||
        x86_feature_has(cc::x86_features_get(e->compile_context,
                                             e->walk_state->function_symbol),
                        X86_FEATURE_POPCNT))
        return virbuild_insn_append(e, vir::Op::Popcnt, ty, 0, x, 0, 0);

    uint32_t m1 = virbuild_constant_integer(e, ty, INT64_C(0x5555555555555555));
    uint32_t m2 = virbuild_constant_integer(e, ty, INT64_C(0x3333333333333333));
    uint32_t m4 = virbuild_constant_integer(e, ty, INT64_C(0x0f0f0f0f0f0f0f0f));
    uint32_t ones =
        virbuild_constant_integer(e, ty, INT64_C(0x0101010101010101));
    uint32_t t = virbuild_insn_append(e, vir::Op::Lshr, ty, 0, x,
                                      virbuild_constant_integer(e, ty, 1), 0);
    t = virbuild_insn_append(e, vir::Op::And, ty, 0, t, m1, 0);
    x = virbuild_insn_append(e, vir::Op::Sub, ty, 0, x, t, 0);
    t = virbuild_insn_append(e, vir::Op::Lshr, ty, 0, x,
                             virbuild_constant_integer(e, ty, 2), 0);
    t = virbuild_insn_append(e, vir::Op::And, ty, 0, t, m2, 0);
    x = virbuild_insn_append(e, vir::Op::And, ty, 0, x, m2, 0);
    x = virbuild_insn_append(e, vir::Op::Add, ty, 0, x, t, 0);
    t = virbuild_insn_append(e, vir::Op::Lshr, ty, 0, x,
                             virbuild_constant_integer(e, ty, 4), 0);
    x = virbuild_insn_append(e, vir::Op::Add, ty, 0, x, t, 0);
    x = virbuild_insn_append(e, vir::Op::And, ty, 0, x, m4, 0);
    x = virbuild_insn_append(e, vir::Op::Mul, ty, 0, x, ones, 0);
    int64_t selected;
    if (ty == vir::Type::I32) {
        selected = 24;
    } else {
        selected = 56;
    }
    return virbuild_insn_append(e, vir::Op::Lshr, ty, 0, x,
                                virbuild_constant_integer(e, ty, selected), 0);
}

static uint32_t virbuild_population_parity(codegen_context *e, vir::Type ty,
                                           uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::And, ty, 0,
                                virbuild_population_count(e, ty, x),
                                virbuild_constant_integer(e, ty, 1), 0);
}

static uint32_t virbuild_bswap16(codegen_context *e, vir::Type, uint32_t x)
{
    x = virbuild_insn_append(e, vir::Op::Bswap, vir::Type::I32, 0,
                             virbuild_value_convert(e, x, vir::Type::I32), 0,
                             0);
    return virbuild_insn_append(
        e, vir::Op::Lshr, vir::Type::I32, 0, x,
        virbuild_constant_integer(e, vir::Type::I32, 16), 0);
}

static uint32_t virbuild_count_leading_zeros(codegen_context *e, vir::Type ty,
                                             uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Clz, ty, vir::VIR_INSN_FLAG_NZ, x,
                                0, 0);
}

static uint32_t virbuild_count_trailing_zeros(codegen_context *e, vir::Type ty,
                                              uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Ctz, ty, vir::VIR_INSN_FLAG_NZ, x,
                                0, 0);
}

static uint32_t virbuild_bswap(codegen_context *e, vir::Type ty, uint32_t x)
{
    return virbuild_insn_append(e, vir::Op::Bswap, ty, 0, x, 0, 0);
}

namespace codegen
{
/* ffs: 0 for 0, else one more than the trailing zeros */
static uint32_t virbuild_find_first_set(codegen_context *e, vir::Type ty,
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
        e, vir::Op::Ctz, ty, vir::VIR_INSN_FLAG_NZ,
        virbuild_insn_append(e, vir::Op::Or, ty, 0, x,
                             virbuild_constant_integer(e, ty, top), 0),
        0, 0);
    t = virbuild_insn_append(e, vir::Op::Add, ty, 0, t,
                             virbuild_constant_integer(e, ty, 1), 0);
    return virbuild_insn_append(e, vir::Op::Select, ty, 0, nz, t, zero);
}
} // namespace codegen

VPRIV codegen_value virbuild_bitop(codegen_context *e, int bi, int size,
                                   codegen_value a)
{
    using lower_bit_builtin =
        uint32_t (*)(codegen_context *, vir::Type, uint32_t);
    static const struct {
        int id;
        lower_bit_builtin lower;
    } bindings[] = {
        {.id = cc::CC_BUILTIN_CLZ, .lower = virbuild_count_leading_zeros},
        {.id = cc::CC_BUILTIN_CLZL, .lower = virbuild_count_leading_zeros},
        {.id = cc::CC_BUILTIN_CLZLL, .lower = virbuild_count_leading_zeros},
        {.id = cc::CC_BUILTIN_CTZ, .lower = virbuild_count_trailing_zeros},
        {.id = cc::CC_BUILTIN_CTZL, .lower = virbuild_count_trailing_zeros},
        {.id = cc::CC_BUILTIN_CTZLL, .lower = virbuild_count_trailing_zeros},
        {.id = cc::CC_BUILTIN_POPCOUNT, .lower = virbuild_population_count},
        {.id = cc::CC_BUILTIN_POPCOUNTL, .lower = virbuild_population_count},
        {.id = cc::CC_BUILTIN_POPCOUNTLL, .lower = virbuild_population_count},
        {.id = cc::CC_BUILTIN_BSWAP32, .lower = virbuild_bswap},
        {.id = cc::CC_BUILTIN_BSWAP64, .lower = virbuild_bswap},
        {.id = cc::CC_BUILTIN_BSWAP16, .lower = virbuild_bswap16},
        {.id = cc::CC_BUILTIN_PARITY, .lower = virbuild_population_parity},
        {.id = cc::CC_BUILTIN_PARITYL, .lower = virbuild_population_parity},
        {.id = cc::CC_BUILTIN_PARITYLL, .lower = virbuild_population_parity},
        {.id = cc::CC_BUILTIN_FFS, .lower = codegen::virbuild_find_first_set},
        {.id = cc::CC_BUILTIN_FFSL, .lower = codegen::virbuild_find_first_set},
        {.id = cc::CC_BUILTIN_FFSLL, .lower = codegen::virbuild_find_first_set},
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

    vir::Type ty = virbuild_integer_type(size);
    uint32_t x = virbuild_walker_value_get(e, &a, ty);
    int r = virbuild_result_register_pick(e, &a, nullptr);
    virbuild_register_write(e, r, lower(e, ty, x));
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = (uint8_t)r);
}
