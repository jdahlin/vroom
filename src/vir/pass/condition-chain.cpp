#include "condition-chain.h"
#include "integer-fold.h"
#include "vir/alias.h"

namespace vir
{

uint32_t chain_operand(const vir::Function *f, const vir::Insn &in)
{
    int64_t k = 0;

    if (vir::type_is_vector(in.type))
        return 0;
    if (in.op == vir::Op::Ext || in.op == vir::Op::Trunc)
        return in.a;
    if (in.op == vir::Op::Icmp) {
        if (vir::alias::signed_constant(f, in.b, &k))
            return in.a;
        return 0;
    }
    const uint32_t operands = vir::integer_operands(in);
    if (operands == 1 ||
        (operands == 2 && vir::alias::signed_constant(f, in.b, &k)))
        return in.a;
    if (operands == 2 && vir::alias::signed_constant(f, in.a, &k))
        return in.b;
    return 0;
}

Chain chain_find(const vir::Function *f, uint32_t v, const vir::Block &m)
{
    Chain chain;

    for (;;) {
        if (v < m.first || v >= m.first + m.insn_count)
            return chain;
        if (f->insns[v].op == vir::Op::Bparam) {
            chain.parameter = v;
            return chain;
        }
        if (chain.count == CHAIN_MAX)
            return chain;
        chain.step[chain.count++] = v;
        v = chain_operand(f, f->insns[v]);
        if (!v)
            return chain;
    }
}

bool chain_value(const vir::Function *f, const Chain &chain, int64_t *value)
{
    for (uint32_t i = chain.count; i-- > 0;) {
        const vir::Insn &in = f->insns[chain.step[i]];
        int64_t a = *value, b = 0;

        if (in.op == vir::Op::Icmp) {
            vir::alias::signed_constant(f, in.b, &b);
            *value =
                compare_constants(in.flags & 15, f->insns[in.a].type, a, b);
        } else if (in.op == vir::Op::Trunc) {
            *value = static_cast<int32_t>(a);
        } else if (in.op == vir::Op::Ext) {
            const uint32_t shift =
                64 - (8U << VIR_INSN_FLAG_WIDTH_LOG2(in.flags));
            const uint64_t high = static_cast<uint64_t>(a) << shift;

            *value = static_cast<int64_t>(high >> shift);
            if (in.flags & vir::VirInsnFlagMs)
                *value = static_cast<int64_t>(high) >> shift;
        } else {
            if (vir::alias::signed_constant(f, in.a, &a))
                b = *value;
            else if (vir::integer_operands(in) == 2)
                vir::alias::signed_constant(f, in.b, &b);
            if (!vir::integer_fold(in, a, b, value))
                return false;
        }
    }
    return true;
}

bool chain_branches(const vir::Function *f, const Chain &chain, vir::Type type,
                    int64_t value, bool *taken)
{
    if (!chain_value(f, chain, &value))
        return false;
    if (type == vir::Type::I32)
        value = static_cast<uint32_t>(value);
    *taken = value != 0;
    return true;
}

} // namespace vir
