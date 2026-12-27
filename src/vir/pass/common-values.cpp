/*
 * common-values (from -O1, x86-64): an integer that a dominating instruction has made already is
 * that one's.
 *
 *     v1 = ext.4s i          v1 = ext.4s i
 *     v2 = mul v1, 24        v2 = mul v1, 24
 *     ...              =>    ...
 *     v3 = ext.4s i          (v1)
 *     v4 = mul v3, 24        (v2)
 *
 * The simplifier shares these too, but runs in front of the passes that rewrite a loop's
 * addresses (loop-bases, induction-offsets, widen-counters), which make each address's parts anew:
 * Misc/oourafft extended one index up to six times a round.  What an access adds and scales itself
 * stays with each access (is_shared).
 *
 * Two sums that differ in nsw or nuw are one without the flags not both have.  One sweep in the
 * blocks' canonical order, dominators first; f->scratch: per value, the one that it is; the
 * context's auxiliary array: per value kept, its block.
 */
#include <utility>

#include "../vir-internal.h"
#include "common/hash.h"
#include "common/hash-table.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* v is a constant that an access scales its index by */
bool is_scale(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    return in.op == vir::Op::Iconst && !in.c &&
           (in.b == 1 || in.b == 2 || in.b == 4 || in.b == 8);
}

/* a pure instruction of one or two operand fields, all of it in its record, that takes an
   instruction: not a pointer's sum nor its scaled index, which each access computes itself, nor
   a sum with a constant, its displacement */
bool is_shared(const vir::Function *f, const vir::Insn &in)
{
    if (vir::type_is_vector(in.type))
        return false;
    switch (in.op) {
    case vir::Op::Add:
        return in.b >= f->constant_count;
    case vir::Op::Mul:
        return !is_scale(f, in.b);
    case vir::Op::Sub:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Neg:
    case vir::Op::Ext:
        return true;
    default:
        return false;
    }
}

/* op's flags only promise that it does not wrap: they are no part of the value */
bool flags_are_promises(vir::Op op)
{
    return op == vir::Op::Add || op == vir::Op::Sub || op == vir::Op::Mul;
}

bool is_equal(const vir::Insn &x, const vir::Insn &y)
{
    return x.op == y.op && x.type == y.type && x.a == y.a && x.b == y.b &&
           x.c == y.c && (x.flags == y.flags || flags_are_promises(x.op));
}

} // namespace

bool common_values_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *same = f->scratch, *holder = vir::context_get()->auxiliary;
    uint32_t shared = 0;
    common::Owned<common::HashIndex>
        made_values; /* the values kept, by what they are */

    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++)
        same[v] = v;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first + k.parameter_count;
             v < k.first + k.insn_count; v++) {
            vir::Insn &in = f->insns[v];

            if (!is_shared(f, in))
                continue;
            vir::OperandIterator it = {};
            vir::operand_iterator_init(&it, f, &in, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                *o = same[*o];
            const auto kind = static_cast<uint64_t>(std::to_underlying(in.op))
                                  << 8 |
                              std::to_underlying(in.type);
            const uint64_t hash = common::hash_combine(
                common::hash_combine(kind, common::pair_key(in.a, in.b)), in.c);
            const uint32_t made =
                made_values.find(static_cast<uint32_t>(hash), [&](uint32_t x) {
                    return is_equal(f->insns[x], in) &&
                           vir::block_dominates(f, holder[x], b);
                });

            if (made != common::no_index) {
                if (flags_are_promises(in.op))
                    f->insns[made].flags &= in.flags;
                same[v] = made;
                shared++;
                continue;
            }
            holder[v] = b;
            made_values.insert(static_cast<uint32_t>(hash), v);
        }
    }
    if (!shared)
        return false;
    ctx->changes += shared;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = {};

        if (same[v] != v) {
            f->insns[v] =
                vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
            continue;
        }
        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = same[*o];
    }
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (d.value)
            d.value = same[d.value];
    vir::canon(f);
    return true;
}

} // namespace vir
