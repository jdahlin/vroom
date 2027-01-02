/*
 * A shift's count is read modulo the width (SPEC-vir.md 7.3), so it may have
 * either integer type: take it from in front of an extension or truncation.
 * The conversion would else be a value of its own, with a register and a copy
 * (x86-64: zlib's inflate_fast moved each code length out of rcx and back).
 * A mask that keeps all the bits that the shift reads (`k & 63`) goes as well.
 *
 * Runs on the finished VIR, after the builder's rewrites, which expect a count
 * of the shifted value's type; canon removes a conversion left without a use.
 */
module;

#include <stdint.h>

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen
{

bool virbuild_shift_counts_narrow(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;
    bool changed = false;

    for (uint32_t v = 0; v < f->insn_count; v++) {
        vir::Insn *i = &f->insns[v];

        if ((i->op != vir::Op::Shl && i->op != vir::Op::Lshr &&
             i->op != vir::Op::Ashr) ||
            (i->type != vir::Type::I32 && i->type != vir::Type::I64))
            continue;
        const uint32_t read = i->type == vir::Type::I64 ? 63 : 31;

        for (;;) {
            const vir::Insn &count = f->insns[i->b];
            const bool is_mask = count.op == vir::Op::And &&
                                 f->insns[count.b].op == vir::Op::Iconst &&
                                 (f->insns[count.b].b & read) == read;

            if (!is_mask && count.op != vir::Op::Ext &&
                count.op != vir::Op::Trunc)
                break;
            const vir::Type from = f->insns[count.a].type;
            if (from != vir::Type::I32 && from != vir::Type::I64)
                break;
            i->b = count.a;
            changed = true;
        }
    }
    return changed;
}
} // namespace codegen

} // extern "C++"
