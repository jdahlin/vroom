/* Lower integer bit builtins to VIR. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "builder.h"
namespace codegen
{

/* Keep baseline x86 population counts in SSA so the allocator can place the
 * intermediates and the optimizer can simplify constant and masked inputs. */
static uint32_t virbuild_population_count(CodegenContext *e, vir::Type ty,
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
    int64_t selected = 0;
    if (ty == vir::Type::I32) {
        selected = 24;
    } else {
        selected = 56;
    }
    return virbuild_insn_append(e, vir::Op::Lshr, ty, 0, x,
                                virbuild_constant_integer(e, ty, selected), 0);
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

VPRIV CodegenValue virbuild_bitop(CodegenContext *e, int bi, int size,
                                  CodegenValue a)
{
    using LowerBitBuiltin = uint32_t (*)(CodegenContext *, vir::Type, uint32_t);
    static const struct {
        int id;
        LowerBitBuiltin lower;
    } bindings[] = {
        {.id = cc::CcBuiltinClz, .lower = virbuild_count_leading_zeros},
        {.id = cc::CcBuiltinClzl, .lower = virbuild_count_leading_zeros},
        {.id = cc::CcBuiltinClzll, .lower = virbuild_count_leading_zeros},
        {.id = cc::CcBuiltinCtz, .lower = virbuild_count_trailing_zeros},
        {.id = cc::CcBuiltinCtzl, .lower = virbuild_count_trailing_zeros},
        {.id = cc::CcBuiltinCtzll, .lower = virbuild_count_trailing_zeros},
        {.id = cc::CcBuiltinPopcount, .lower = virbuild_population_count},
        {.id = cc::CcBuiltinPopcountl, .lower = virbuild_population_count},
        {.id = cc::CcBuiltinPopcountll, .lower = virbuild_population_count},
        {.id = cc::CcBuiltinBswap32, .lower = virbuild_bswap},
        {.id = cc::CcBuiltinBswap64, .lower = virbuild_bswap},
        {.id = cc::CcBuiltinBswap16, .lower = virbuild_bswap16},
        {.id = cc::CcBuiltinParity, .lower = virbuild_population_parity},
        {.id = cc::CcBuiltinParityl, .lower = virbuild_population_parity},
        {.id = cc::CcBuiltinParityll, .lower = virbuild_population_parity},
        {.id = cc::CcBuiltinFfs, .lower = codegen::virbuild_find_first_set},
        {.id = cc::CcBuiltinFfsl, .lower = codegen::virbuild_find_first_set},
        {.id = cc::CcBuiltinFfsll, .lower = codegen::virbuild_find_first_set},
    };
    LowerBitBuiltin lower = nullptr;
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
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}
} // namespace codegen
