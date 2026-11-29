/*
 * division-signed-power-of-two.h: signed division or remainder by a power of two for the walker: add a bias so that the
 * shift rounds toward zero, as C requires (recipe: opt/sdivpow2.c).
 *
 * The sequence is built through the walker's Target (target.h), so it is the same for every CPU and for VIR.  Every
 * operation consumes its input register: the remainder case keeps a copy of the bias in a separate
 * temporary.  d == 1 (shift 0) is handled without a bias.
 */
#ifndef VCC_CODEGEN_WALK_DIVISION_SIGNED_POWER_OF_TWO_H
#define VCC_CODEGEN_WALK_DIVISION_SIGNED_POWER_OF_TWO_H

#include "common/literal.h"

/* All operations consume their input register; retain a separate bias for %. */
template <class Target>
static codegen_value
walker_divide_signed_power_of_two(codegen_context *e, ast_qualified_type t,
                                  codegen_value a, const em_sdivpow2_recipe *r)
{
    int size = r->bits / 8, ra = Target::value_to_register(e, &a), rb;
    codegen_value bias;

    if (!r->shift) {
        if (r->remainder) {
            Target::value_free(e, &a);
            return codegen_value_constant(0);
        }
        if (r->negative)
            return Target::unary(e, LEX_TOKEN_MINUS, size, a);
        return a;
    }
    rb = Target::temporary_register(e);
    Target::move(e, rb, ra);
    bias = Target::binary(e, LEX_TOKEN_GREATER_GREATER, size, true,
                          VCC_LITERAL(codegen_value,
                                      .kind = CODEGEN_VALUE_REGISTER,
                                      .register_number = (uint8_t)rb),
                          codegen_value_constant(r->bits - 1));
    bias = Target::binary(e, LEX_TOKEN_GREATER_GREATER, size, false, bias,
                          codegen_value_constant(r->bits - r->shift));
    if (r->remainder) {
        int saved = Target::temporary_register(e);

        Target::move(e, saved, bias.register_number);
        a = Target::binary(e, LEX_TOKEN_PLUS, size, false, a, bias);
        a = Target::binary(e, LEX_TOKEN_AMPERSAND, size, false, a,
                           codegen_value_constant(((i128)1 << r->shift) - 1));
        return Target::binary(e, LEX_TOKEN_MINUS, size, false, a,
                              VCC_LITERAL(codegen_value,
                                          .kind = CODEGEN_VALUE_REGISTER,
                                          .register_number = (uint8_t)saved));
    }
    a = Target::binary(e, LEX_TOKEN_PLUS, size, false, a, bias);
    a = Target::binary(e, LEX_TOKEN_GREATER_GREATER, size, true, a,
                       codegen_value_constant(r->shift));
    if (r->negative)
        return Target::unary(e, LEX_TOKEN_MINUS, size, a);
    return a;
}

#endif
