/* One guarded membership mask, using existing scalar lowering operations. */
#include "x64-internal.h"

VPRIV void x64_switch_bitset(codegen_context *e, int source, int size,
                             const em_switch_bitset_recipe *recipe,
                             uint32_t target, uint32_t dflt)
{
    int index = x64_treg(e);
    codegen_value offset = {.kind = CODEGEN_VALUE_REGISTER,
                            .register_number = static_cast<uint8_t>(index)};
    int width = recipe->bits / 8;

    x64_record_emit_three_registers(e, X64_OP_MOV, size, index, source,
                                    X64_REGISTER_NONE);
    if (recipe->lo)
        offset = x64_bin(e, lex::LEX_TOKEN_MINUS, size, false, offset,
                         codegen_value_constant(recipe->lo));
    /* x86 masks variable shift counts. Reject every index outside the mask
	 * before the shift, including negative and wrapped controlling values. */
    x64_cmpbr(e, lex::LEX_TOKEN_GREATER, size, false, offset,
              codegen_value_constant(recipe->span), dflt);
    x64_tkeep(e, offset.register_number);
    codegen_value member = x64_bin(
        e, lex::LEX_TOKEN_GREATER_GREATER, width, false,
        codegen_value_constant(static_cast<i128>(recipe->mask)), offset);
    member = x64_bin(e, lex::LEX_TOKEN_AMPERSAND, width, false, member,
                     codegen_value_constant(1));
    x64_brz(e, member, width, true, target);
    x64_jump(e, dflt);
}
