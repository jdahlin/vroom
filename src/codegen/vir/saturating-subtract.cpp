/*
 * (x - w) where x >= w, else 0, in word lanes is x86-64's psubusw.
 * The vectorizer writes it as
 * and(sub(x, w), and(vicmp.uge(x, w), g)): rewrite to and(psubusw(x, w), g).
 * Why: zlib's slide_hash took 22 instructions per 8 entries to clang's 6.
 *
 * Runs on the finished VIR; the compare and mask left without a reader become nops.
 */
#include "preir.h"

namespace codegen
{

static uint32_t virbuild_value_readers(vir::Function *f, uint32_t value)
{
    uint32_t n = 0;

    for (uint32_t u = 0; u < f->insn_count; u++) {
        vir::OperandIterator it;
        uint32_t *q;

        vir::operand_iterator_init(&it, f, &f->insns[u], false);
        while ((q = vir::operand_iterator_next(&it)))
            n += *q == value;
    }
    return n;
}

VPRIV bool virbuild_saturating_subtract_match(codegen_context *e)
{
    vir::Function *f = &e->vir_builder->f;
    bool changed = false;

    if (!CODEGEN_IS_X64(e->compile_context))
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++) {
        vir::Insn *keep = &f->insns[v];

        if (keep->op != vir::Op::And || keep->type != vir::Type::I16x8)
            continue;
        vir::Insn *difference = &f->insns[keep->a];
        const vir::Insn *mask = &f->insns[keep->b];

        if (difference->op != vir::Op::Sub || difference->type != keep->type ||
            mask->op != vir::Op::And)
            continue;
        const vir::Insn *compare = &f->insns[mask->a];

        if (compare->op != vir::Op::Vicmp ||
            (compare->flags & 15) != 9 /* uge */ ||
            compare->a != difference->a || compare->b != difference->b)
            continue;

        /* the difference's lanes below w change: no other reader */
        if (virbuild_value_readers(f, keep->a) != 1)
            continue;
        uint32_t guard = mask->b, test = mask->a, dead = keep->b;

        difference->op = vir::Op::X86;
        difference->flags = 0;
        difference->c = ::x64_x86_operator_code("psubusw");
        keep->b = guard;
        /* canon drops nops, not values without a reader */
        if (!virbuild_value_readers(f, dead)) {
            f->insns[dead] = VCC_LITERAL(vir::Insn, vir::Op::Nop,
                                         vir::Type::Void, 0, 0, 0, 0);
            if (!virbuild_value_readers(f, test))
                f->insns[test] = VCC_LITERAL(vir::Insn, vir::Op::Nop,
                                             vir::Type::Void, 0, 0, 0, 0);
        }
        changed = true;
    }
    return changed;
}

} // namespace codegen
