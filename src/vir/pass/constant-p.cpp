/*
 * constant-p (SPEC-vir.md 7.3, constant_p): __builtin_constant_p answered after the passes
 * that make values constant (slot promotion, inlining, the simplifier, which folds a
 * constant_p of an integer on the way).  An operand that is an integer, float or null pointer
 * constant now gives 1, any other 0; the instruction becomes that iconst, and canon moves
 * it to the constant region.  A required row, after the last simplifier run that can make a
 * value constant: no lowering sees the instruction.  A function that asks is simplified once
 * more first, for -O1, whose table runs no simplifier.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

bool constant_p_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t changes = 0;
    bool asked = false;

    for (uint32_t i = f->constant_count; i < f->insn_count && !asked; i++)
        asked = f->insns[i].op == vir::Op::ConstantP;
    if (!asked)
        return false;
    /* (-O1 runs no simplifier of its own: what folds the operands is run
       here, for a function that asks) */
    bool simplified = vir::simplify_run(f, ctx);

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];

        if (in.op != vir::Op::ConstantP)
            continue;
        const vir::Insn &operand = f->insns[in.a];
        uint32_t answer = 0;
        if (operand.op == vir::Op::Iconst || operand.op == vir::Op::Fconst)
            answer = 1;
        in = vir::Insn{.op = vir::Op::Iconst,
                       .type = vir::Type::I32,
                       .flags = 0,
                       .a = 0,
                       .b = answer,
                       .c = 0};
        changes++;
    }
    if (!changes)
        return simplified;
    ctx->changes += changes;
    bool canonical = vir::canon(f);
    /* (-O1 too: the branches the answers decided, and what only they reach) */
    simplified = vir::simplify_run(f, ctx) || simplified;
    return canonical || simplified;
}

} // namespace vir
