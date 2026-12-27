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
namespace codegen
{

/* All operations consume their input register; retain a separate bias for %. */
template <class Target>
static CodegenValue
walker_divide_signed_power_of_two(CodegenContext *e, cc::AstQualifiedType t,
                                  CodegenValue a, const EmSdivpow2Recipe *r)
{
    int size = r->bits / 8, ra = walk_value_to_register_t<Target>(e, &a),
        rb = 0;
    CodegenValue bias{};

    if (!r->shift) {
        if (r->remainder) {
            walk_value_free_t<Target>(e, &a);
            return codegen_value_constant(0);
        }
        if (r->negative)
            return Target::op_un(e, lex::LexTokenMinus, size, a);
        return a;
    }
    rb = Target::op_treg(e);
    Target::op_mov(e, rb, ra);
    bias =
        Target::op_bin(e, lex::LexTokenGreaterGreater, size, true,
                       VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                                   .register_number = (uint8_t)rb),
                       codegen_value_constant(r->bits - 1));
    bias = Target::op_bin(e, lex::LexTokenGreaterGreater, size, false, bias,
                          codegen_value_constant(r->bits - r->shift));
    if (r->remainder) {
        int saved = Target::op_treg(e);

        Target::op_mov(e, saved, bias.register_number);
        a = Target::op_bin(e, lex::LexTokenPlus, size, false, a, bias);
        a = Target::op_bin(
            e, lex::LexTokenAmpersand, size, false, a,
            codegen_value_constant((static_cast<I128>(1) << r->shift) - 1));
        return Target::op_bin(e, lex::LexTokenMinus, size, false, a,
                              VCC_LITERAL(CodegenValue,
                                          .kind = CodegenValueRegister,
                                          .register_number = (uint8_t)saved));
    }
    a = Target::op_bin(e, lex::LexTokenPlus, size, false, a, bias);
    a = Target::op_bin(e, lex::LexTokenGreaterGreater, size, true, a,
                       codegen_value_constant(r->shift));
    if (r->negative)
        return Target::op_un(e, lex::LexTokenMinus, size, a);
    return a;
}

} // namespace codegen
#endif
