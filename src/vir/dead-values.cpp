/* Dead values removed from a canonical function (include/vir/pass.h): what a pass that rewrites
   operands in place leaves unused, shared so that no pass keeps a cleanup of its own. */
#include "vir/pass.h"
#include "vir-internal.h"

namespace vir
{

bool pure_where_defined(const vir::Function *f, const vir::Insn &in)
{
    if (vir::opcode_info(in.op).effects != vir::VirEffectU ||
        in.type == vir::Type::Void)
        return false;
    /* (a conversion raises inexact, and invalid where it is undefined) */
    const bool conversion = in.op == vir::Op::F2s || in.op == vir::Op::F2u ||
                            in.op == vir::Op::Vf2s;
    return !conversion || !(f->flags & vir::VirFunctionFlagFenv);
}

/* v may go when nothing uses it: a pure instruction (a non-volatile load too), not a parameter
   and, in a function that reads the floating-point environment, not one that may raise
   (SPEC 10.2) */
bool value_removable(const vir::Function *f, uint32_t v)
{
    vir::Op op = f->insns[v].op;
    uint32_t effects = vir::opcode_info(op).effects;

    if (op == vir::Op::Nop || op == vir::Op::Bparam || op == vir::Op::Param)
        return false;
    if (vir::may_raise(op) && (f->flags & vir::VirFunctionFlagFenv))
        return false;
    if (op == vir::Op::Load)
        return !(f->insns[v].flags & vir::VirInsnFlagVol);
    if (vir::pure_where_defined(f, f->insns[v]))
        return true;
    return (effects &
            static_cast<uint32_t>(~(vir::VirEffectUf | vir::VirEffectF))) ==
           vir::VirEffectP;
}

uint32_t dead_values_remove(vir::Function *f)
{
    uint32_t *uses = f->scratch, *stack = vir::context_get()->auxiliary,
             count = 0, removed = 0;

    vir::uses_count(f, uses);
    for (uint32_t v = f->constant_count; v < f->insn_count; v++)
        if (!uses[v] && value_removable(f, v))
            stack[count++] = v;
    while (count) {
        uint32_t v = stack[--count];

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            if (!--uses[*o] && *o >= f->constant_count &&
                value_removable(f, *o))
                stack[count++] = *o;
        /* (nothing counts v's uses any more: where a variable in its low half is now) */
        if (f->insns[v].op == vir::Op::Trunc)
            uses[v] = f->insns[v].a;
        f->insns[v] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        removed++;
    }
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (d.value && f->insns[d.value].op == vir::Op::Nop)
            d.value = uses[d.value]; /* (0: none) */
    if (!removed)
        return 0;
    /* (no edge changed: dominators that the caller has still hold) */
    bool kept = vir::dominators_keep_order(f);
    if (kept && vir::context_get()->check_analyses)
        if (const char *stale = vir::analyses_stale(f, f->valid)) {
            vir::context_get()->stale_analysis = stale;
            kept = false;
        }
    const bool numbered =
        kept ? vir::canon_dominated(f, nullptr) : vir::canon(f);
    return numbered ? removed : 0;
}

bool dead_values_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t removed = dead_values_remove(f);

    ctx->changes += removed;
    return removed != 0;
}

} // namespace vir
