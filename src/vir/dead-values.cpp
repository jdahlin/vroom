/* Dead values removed from a canonical function (include/vir/pass.h): what a pass that rewrites
   operands in place leaves unused, shared so that no pass keeps a cleanup of its own. */
#include "vir/pass.h"
#include "vir-internal.h"

namespace vir
{

bool division_is_pure(const vir::Function *f, const vir::Insn &in)
{
    if (in.op != vir::Op::Sdiv && in.op != vir::Op::Udiv &&
        in.op != vir::Op::Srem && in.op != vir::Op::Urem)
        return false;
    const vir::Insn &by = f->insns[in.b];
    return by.op == vir::Op::Iconst &&
           (by.b || (by.type == vir::Type::I64 && by.c));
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
    if (vir::division_is_pure(f, f->insns[v]))
        return true;
    return (effects &
            static_cast<uint32_t>(~(vir::VirEffectUf | vir::VirEffectF))) ==
           vir::VirEffectP;
}

uint32_t dead_values_remove(vir::Function *f)
{
    uint32_t *uses = f->scratch, *stack = vir::context_get()->auxiliary,
             count = 0, removed = 0;

    for (uint32_t v = 0; v < f->insn_count; v++)
        uses[v] = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it;

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            uses[*o]++;
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++)
        if (!uses[v] && value_removable(f, v))
            stack[count++] = v;
    while (count) {
        uint32_t v = stack[--count];
        vir::OperandIterator it;

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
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
    if (removed && !vir::canon(f))
        return 0;
    return removed;
}

} // namespace vir
