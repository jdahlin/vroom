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

/* The saved input and materialized magic are the peak two extra registers.
 * The final sign-bit temporary reuses the magic's released allocation. */
template <class Target>
static bool walker_divide_signed_constant_check(codegen_context *e,
                                                codegen_value a,
                                                const em_sdivconst_recipe *r)
{
    int extra =
        (a.kind != CODEGEN_VALUE_REGISTER) + 1 + (r->add || r->remainder);
    return Target::op_nfree(e) >= extra;
}

template <class Target>
static codegen_value
walker_divide_signed_constant(codegen_context *e, cc::ast_qualified_type ty,
                              codegen_value a, const em_sdivconst_recipe *r)
{
    int size = r->bits / 8, input = walk_value_to_register_t<Target>(e, &a),
        saved = -1;
    codegen_value q;

    if (r->bits == 32)
        Target::op_ext(e, input, 4, true);
    if (r->add || r->remainder) {
        saved = Target::op_treg(e);
        Target::op_mov(e, saved, input);
    }
    if (r->bits == 64)
        q = Target::op_smulhi(e, a, codegen_value_constant(r->magic));
    else {
        q = Target::op_bin(e, lex::LEX_TOKEN_STAR, 8, false, a,
                           codegen_value_constant(r->magic));
        q = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, true, q,
                           codegen_value_constant(32));
    }
    if (r->add) {
        codegen_value n = {.kind = CODEGEN_VALUE_REGISTER,
                           .register_number = static_cast<uint8_t>(saved)};

        q = Target::op_bin(e, lex::LEX_TOKEN_PLUS, size, false, q, n);
        if (r->remainder)
            Target::op_tkeep(e, saved);
    }
    if (r->shift)
        q = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, size, true, q,
                           codegen_value_constant(r->shift));
    {
        int sign = Target::op_treg(e);
        codegen_value s = {.kind = CODEGEN_VALUE_REGISTER,
                           .register_number = static_cast<uint8_t>(sign)};

        Target::op_mov(e, sign, q.register_number);
        s = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, size, false, s,
                           codegen_value_constant(r->bits - 1));
        q = Target::op_bin(e, lex::LEX_TOKEN_PLUS, size, false, q, s);
    }
    if (r->remainder) {
        q = Target::op_bin(e, lex::LEX_TOKEN_STAR, size, false, q,
                           codegen_value_constant(r->divisor));
        return Target::op_bin(e, lex::LEX_TOKEN_MINUS, size, false,
                              VCC_LITERAL(codegen_value,
                                          .kind = CODEGEN_VALUE_REGISTER,
                                          .register_number = (uint8_t)saved),
                              q);
    }
    if (r->negative)
        return Target::op_un(e, lex::LEX_TOKEN_MINUS, size, q);
    return q;
}

#endif
