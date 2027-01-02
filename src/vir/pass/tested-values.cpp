/*
 * tested-values (from -O1): where a branch has found a number equal to a constant, it is that
 * constant (what LLVM's GVN does with the operands of an equality that dominates).
 *
 *     v3:i32 = icmp.eq v1, 5                 v3:i32 = icmp.eq v1, 5
 *     brif v3, b1, b2                        brif v3, b1, b2
 *   b1:                               =>   b1:
 *     v4:ptr = ptradd v0, v1                 v4:ptr = ptradd v0, 5
 *
 * `n == 5 && std::equal(p, p + n, five)` compares 5 bytes: the loop is one of a known number of
 * rounds, which unroll takes apart, and the bytes are constants.  Skia asks so whether a path is a
 * rectangle.
 *
 * The block that the branch leads to has no other way in, so what it dominates is behind the test.
 *
 * Where the branch has found it unequal, a switch on it has no case for that constant:
 *
 *     brif v3, b1, b2                        brif v3, b1, b2
 *   b2:                               =>   b2:
 *     switch v1, b6 [4: b3, 5: b4]           switch v1, b6 [4: b3]
 *
 * Linux's scoped_seqlock_read calls a function that is nowhere defined if that case is left.
 *
 * What a `br` passes stays as it is: it is in its register there already, and the constant would
 * have to be moved into it.  So do pointers: the only constant they are held against is null.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/pass.h"
#include "halves.h"

namespace vir
{

namespace
{

constexpr uint32_t FACTS_MAX = 256, FACTS_LOOKED_AT = 8;

/* value `value` is constant `constant`, or never is, in what block `block` dominates */
struct Fact {
    uint32_t value = 0, constant = 0, block = 0;
    bool is_equal = false;
    uint32_t next = 0; /* the value's fact before this one, + 1 */
};

struct Facts {
    vir::Function *f = nullptr;
    uint32_t *last = nullptr; /* per value: its last fact, + 1 */
    std::array<Fact, FACTS_MAX> facts = {};
    uint32_t count = 0;

    void add(uint32_t value, uint32_t constant, uint32_t block, bool is_equal)
    {
        const vir::Type type = f->insns[value].type;

        if (value < f->constant_count || count == FACTS_MAX ||
            f->blocks[block].predecessor_count != 1 ||
            (type != vir::Type::I32 && type != vir::Type::I64))
            return;
        facts[count] = Fact{.value = value,
                            .constant = constant,
                            .block = block,
                            .is_equal = is_equal,
                            .next = last[value]};
        last[value] = ++count;
    }
    /* what terminator `out` says in the blocks it leads to */
    void learn(const vir::Insn &out)
    {
        if (out.op != vir::Op::Brif || out.b == out.c)
            return;
        const vir::Insn &test = f->insns[out.a];
        if (test.op != vir::Op::Icmp || !is_constant(f->insns[test.b]) ||
            test.b >= f->constant_count)
            return;
        const vir::IntCondition condition = vir::int_condition(&test);
        if (condition != vir::IntCondition::Eq &&
            condition != vir::IntCondition::Ne)
            return;
        add(test.a, test.b, out.b, condition == vir::IntCondition::Eq);
        add(test.a, test.b, out.c, condition == vir::IntCondition::Ne);
    }
    uint32_t known(uint32_t value, uint32_t block) const
    {
        uint32_t at = last[value];

        for (uint32_t i = 0; at && i < FACTS_LOOKED_AT; i++) {
            const Fact &fact = facts[at - 1];
            if (fact.is_equal && vir::block_dominates(f, fact.block, block))
                return fact.constant;
            at = fact.next;
        }
        return value;
    }
    /* the switch that ends `block` loses the cases of what its selector is not */
    uint32_t cases_drop(vir::Insn &in, uint32_t block)
    {
        const bool is_wide = vir::switch_is_wide(f->insns[in.a].type);
        const uint32_t stride = vir::switch_stride(f->insns[in.a].type);
        uint32_t at = last[in.a], dropped = 0;

        for (uint32_t i = 0; at && i < FACTS_LOOKED_AT;
             i++, at = facts[at - 1].next) {
            const Fact &fact = facts[at - 1];
            const vir::Insn &constant = f->insns[fact.constant];
            uint64_t value = constant.b;
            if (fact.is_equal || !vir::block_dominates(f, fact.block, block))
                continue;
            if (is_wide)
                value |= uint64_t{constant.c} << 32;
            const uint32_t case_count = vir::switch_count(f, &in);
            for (uint32_t k = 0; k < case_count; k++) {
                const vir::SwitchCase one = vir::switch_case_get(f, &in, k);
                if (one.lo != value || one.hi != value ||
                    (f->blocks[one.block].flags & vir::VirBlockFlagAddr))
                    continue;
                uint32_t *cases = &f->extra[in.c + 1];
                for (uint32_t w = k * stride; w < (case_count - 1) * stride;
                     w++)
                    cases[w] = cases[w + stride];
                f->extra[in.c] = case_count - 1;
                dropped++;
                break;
            }
        }
        return dropped;
    }
};

} // namespace

bool tested_values_run(vir::Function *f, vir::PassContext *ctx)
{
    Facts facts = {.f = f, .last = f->scratch};
    uint32_t changed = 0;

    if (!vir::cfg_build(f))
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++)
        f->scratch[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++)
        if (const uint32_t t = vir::block_terminator(f, b))
            facts.learn(f->insns[t]);
    if (!facts.count || !vir::dominators_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        if (k.immediate_dominator == vir::BLOCK_NONE)
            continue;
        for (uint32_t v = k.first + k.parameter_count;
             v < k.first + k.insn_count; v++) {
            if (f->insns[v].op == vir::Op::Br)
                continue;
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            while (uint32_t *o = vir::operand_iterator_next(&it)) {
                const uint32_t constant = facts.known(*o, b);
                if (constant == *o)
                    continue;
                *o = constant;
                changed++;
            }
        }
    }
    uint32_t dropped = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (t && f->insns[t].op == vir::Op::Switch &&
            f->blocks[b].immediate_dominator != vir::BLOCK_NONE)
            dropped += facts.cases_drop(f->insns[t], b);
    }
    ctx->changes += changed + dropped;
    /* (a block may have lost its only way in) */
    if (dropped && !vir::canon(f))
        return false;
    return changed + dropped != 0;
}

} // namespace vir
