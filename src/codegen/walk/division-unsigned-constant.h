/*
 * division-unsigned-constant.h: unsigned division or remainder by a constant as a multiply-high and shifts, with the
 * correction step for large magic numbers, for the walker (recipe: opt/udivconst.c).
 *
 * walk_division_unsigned_constant_check says whether the target has the registers for the peak (a saved numerator and the
 * magic constant); walk_division_unsigned_constant_emit builds the sequence through the walker's Target (a widened product for 32 bits,
 * Target::(umulhi) for 64), so it is the same for every CPU and for VIR.  A divisor above 2^(W-1) is just a
 * compare.  The caller checks _ok first and keeps operand evaluation order.
 */
#ifndef VCC_CODEGEN_WALK_DIVISION_UNSIGNED_CONSTANT_H
#define VCC_CODEGEN_WALK_DIVISION_UNSIGNED_CONSTANT_H

#include "common/literal.h"

/* During multiplication, a saved numerator and a materialized large magic
 * need two extra registers. Correction/rematerialized divisor never exceed
 * that peak; simple quotients need only the magic. A lazy address needs its
 * own input register before any of these temporaries are allocated. */
template <class Target>
static bool walker_divide_unsigned_constant_check(codegen_context *e,
                                                  codegen_value a,
                                                  const em_udivconst_recipe *r)
{
    int extra =
        (a.kind != CODEGEN_VALUE_REGISTER) + 1 + (r->add || r->remainder);
    return Target::op_nfree(e) >= extra;
}

/* Unsigned32 uses a complete widened product. Unsigned64 asks the target for
 * the high half, including preservation of any implicit machine registers. */
template <class Target>
static codegen_value
walker_divide_unsigned_constant(codegen_context *e, cc::ast_qualified_type ty,
                                codegen_value a, const em_udivconst_recipe *r)
{
    int size = r->bits / 8, input = walk_value_to_register_t<Target>(e, &a),
        saved = -1;
    if (r->bits == 32)
        Target::op_ext(e, input, 4, false);
    if (r->remainder || r->add) {
        saved = Target::op_treg(e);
        Target::op_mov(e, saved, input);
    }
    codegen_value q;
    if (r->compare) {
        q = Target::op_cmp(e, lex::LEX_TOKEN_GREATER_EQUAL, size, false, a,
                           codegen_value_constant(r->divisor));
    } else {
        if (r->bits == 64) {
            q = Target::op_umulhi(e, a, codegen_value_constant(r->magic));
            if (!r->add && r->shift)
                q = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false,
                                   q, codegen_value_constant(r->shift));
        } else {
            q = Target::op_bin(e, lex::LEX_TOKEN_STAR, 8, false, a,
                               codegen_value_constant(r->magic));
            int high = 32 + r->shift;
            if (r->add)
                high = 32;
            q = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, q,
                               codegen_value_constant(high));
        }
        if (r->add) {
            int correction = saved;
            if (r->remainder) {
                correction = Target::op_treg(e);
                Target::op_mov(e, correction, saved);
            }
            codegen_value n = {.kind = CODEGEN_VALUE_REGISTER,
                               .register_number =
                                   static_cast<uint8_t>(correction)};
            int qr = q.register_number;
            n = Target::op_bin(e, lex::LEX_TOKEN_MINUS, size, false, n, q);
            Target::op_tkeep(e, qr);
            n = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, size, false,
                               n, codegen_value_constant(1));
            q = Target::op_bin(e, lex::LEX_TOKEN_PLUS, size, false, n, q);
            q = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, size, false,
                               q, codegen_value_constant(r->shift));
        }
    }
    if (r->remainder) {
        q = Target::op_bin(e, lex::LEX_TOKEN_STAR, size, false, q,
                           codegen_value_constant(r->divisor));
        q = Target::op_bin(e, lex::LEX_TOKEN_MINUS, size, false,
                           VCC_LITERAL(codegen_value,
                                       .kind = CODEGEN_VALUE_REGISTER,
                                       .register_number = (uint8_t)saved),
                           q);
    }
    return q;
}

#endif
