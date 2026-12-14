/*
 * division-signed-constant.h: signed division or remainder by a constant as a multiply-high, shifts and a sign
 * correction, for the walker: the code behind the recipe of opt/sdivconst.c.
 *
 * walk_division_signed_constant_check says whether the target has the registers the sequence needs (the saved input and
 * the magic constant are the peak, Target::(nfree) >= extra); walk_division_signed_constant_emit then builds the sequence through
 * the lowering interface the walker's Target (smulhi for 64 bits, a widened multiply for 32), so it is the same for
 * every CPU and for VIR.  The caller checks _ok first and keeps operand evaluation order.
 */
#ifndef VCC_CODEGEN_WALK_DIVISION_SIGNED_CONSTANT_H
#define VCC_CODEGEN_WALK_DIVISION_SIGNED_CONSTANT_H

#include "common/literal.h"
namespace codegen
{

/* The saved input and materialized magic are the peak two extra registers.
 * The final sign-bit temporary reuses the magic's released allocation. */
template <class Target>
static bool walker_divide_signed_constant_check(CodegenContext *e,
                                                CodegenValue a,
                                                const EmSdivconstRecipe *r)
{
    int extra = (a.kind != CodegenValueRegister) + 1 + (r->add || r->remainder);
    return Target::op_nfree(e) >= extra;
}

template <class Target>
static CodegenValue
walker_divide_signed_constant(CodegenContext *e, cc::AstQualifiedType ty,
                              CodegenValue a, const EmSdivconstRecipe *r)
{
    int size = r->bits / 8, input = walk_value_to_register_t<Target>(e, &a),
        saved = -1;
    CodegenValue q;

    if (r->bits == 32)
        Target::op_ext(e, input, 4, true);
    if (r->add || r->remainder) {
        saved = Target::op_treg(e);
        Target::op_mov(e, saved, input);
    }
    if (r->bits == 64)
        q = Target::op_smulhi(e, a, codegen_value_constant(r->magic));
    else {
        q = Target::op_bin(e, lex::LexTokenStar, 8, false, a,
                           codegen_value_constant(r->magic));
        q = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, true, q,
                           codegen_value_constant(32));
    }
    if (r->add) {
        CodegenValue n = {.kind = CodegenValueRegister,
                          .register_number = static_cast<uint8_t>(saved)};

        q = Target::op_bin(e, lex::LexTokenPlus, size, false, q, n);
        if (r->remainder)
            Target::op_tkeep(e, saved);
    }
    if (r->shift)
        q = Target::op_bin(e, lex::LexTokenGreaterGreater, size, true, q,
                           codegen_value_constant(r->shift));
    {
        int sign = Target::op_treg(e);
        CodegenValue s = {.kind = CodegenValueRegister,
                          .register_number = static_cast<uint8_t>(sign)};

        Target::op_mov(e, sign, q.register_number);
        s = Target::op_bin(e, lex::LexTokenGreaterGreater, size, false, s,
                           codegen_value_constant(r->bits - 1));
        q = Target::op_bin(e, lex::LexTokenPlus, size, false, q, s);
    }
    if (r->remainder) {
        q = Target::op_bin(e, lex::LexTokenStar, size, false, q,
                           codegen_value_constant(r->divisor));
        return Target::op_bin(e, lex::LexTokenMinus, size, false,
                              VCC_LITERAL(CodegenValue,
                                          .kind = CodegenValueRegister,
                                          .register_number = (uint8_t)saved),
                              q);
    }
    if (r->negative)
        return Target::op_un(e, lex::LexTokenMinus, size, q);
    return q;
}

} // namespace codegen
#endif
