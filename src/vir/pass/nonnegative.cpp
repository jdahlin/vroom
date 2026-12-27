/*
 * The proof that a value is never negative (as a signed one): a constant of no sign bit, a zero
 * extension, a sum or product of such values that promises not to wrap, a remainder of one, and a
 * block parameter whose every incoming value is such a value, assuming itself (a counter that
 * starts at zero and adds a non-negative constant without wrapping stays non-negative).  Values
 * that nested loops pass on to each other are assumed together: each is shown from the others and
 * from what enters the loops.
 */
#include "nonnegative.h"

#include <array>

#include "vir/alias.h"

namespace vir
{

namespace
{

/* (the blocks lie in the order of their values) */
uint32_t block_of_parameter(const vir::Function *f, uint32_t v)
{
    uint32_t low = 0, high = f->block_count;

    while (high - low > 1) {
        const uint32_t middle = low + (high - low) / 2;
        if (f->blocks[middle].first <= v)
            low = middle;
        else
            high = middle;
    }
    return low;
}

struct NonnegativeProof {
    const vir::Function *f = nullptr;
    const uint32_t *forward = nullptr;
    uint32_t budget = 48; /* values looked at */
    uint32_t assumed_count = 0;
    std::array<uint32_t, 4> assumed = {};

    uint32_t resolve(uint32_t v) const
    {
        while (forward && forward[v] != v)
            v = forward[v];
        return v;
    }
    bool holds(uint32_t v, uint32_t depth);
    bool parameter_holds(uint32_t v, uint32_t depth);
    bool is_zero_bias(uint32_t v, uint32_t depth);
};

bool NonnegativeProof::parameter_holds(uint32_t v, uint32_t depth)
{
    const uint32_t b = block_of_parameter(f, v);
    const uint32_t index = v - f->blocks[b].first;

    if (assumed_count == assumed.size() || !f->blocks[b].predecessor_count)
        return false;
    assumed[assumed_count++] = v;
    for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
        const uint32_t p = f->extra[f->blocks[b].predecessor_first + j];
        const uint32_t t = vir::block_terminator(f, p);

        if (!t || f->insns[t].op != vir::Op::Br ||
            !holds(f->extra[f->insns[t].c + index], depth - 1))
            return false;
    }
    return true;
}

/* v is what a signed division by a power of two adds to its dividend, 2^n - 1 or 0: the upper bits
   of the sign bits of a value that has none */
bool NonnegativeProof::is_zero_bias(uint32_t v, uint32_t depth)
{
    const vir::Insn bias = f->insns[resolve(v)];
    int64_t k = 0;

    if (bias.op != vir::Op::Lshr)
        return false;
    const vir::Insn sign = f->insns[resolve(bias.a)];
    return sign.op == vir::Op::Ashr && alias::signed_constant(f, sign.b, &k) &&
           k == 8 * static_cast<int64_t>(vir::type_size(sign.type)) - 1 &&
           holds(sign.a, depth - 1);
}

bool NonnegativeProof::holds(uint32_t v, uint32_t depth)
{
    int64_t k = 0;

    v = resolve(v);
    for (uint32_t j = 0; j < assumed_count; j++)
        if (assumed[j] == v)
            return true;
    if (alias::signed_constant(f, v, &k))
        return k >= 0;
    if (!depth || !budget)
        return false;
    budget--;
    const vir::Insn in = f->insns[v];

    switch (in.op) {
    case vir::Op::Ext:
        if (!(in.flags & vir::VirInsnFlagMs))
            return true;
        /* (a sign extension of fewer bytes than the source has reads a byte's sign) */
        return (uint32_t{1} << VIR_INSN_FLAG_WIDTH_LOG2(in.flags)) >=
                   vir::type_size(f->insns[in.a].type) &&
               holds(in.a, depth - 1);
    case vir::Op::Add:
    case vir::Op::Mul:
        return (in.flags & vir::VirInsnFlagNsw) && holds(in.a, depth - 1) &&
               holds(in.b, depth - 1);
    case vir::Op::And:
        return alias::signed_constant(f, in.b, &k) && k >= 0;
    case vir::Op::Srem:
        return holds(in.a, depth - 1);
    case vir::Op::Sub: /* (x + bias & m) - bias, x % (m + 1) */
        return is_zero_bias(in.b, depth) && holds(in.a, depth - 1);
    case vir::Op::Bparam:
        return parameter_holds(v, depth);
    default:
        return false;
    }
}

} // namespace

bool is_nonnegative(const vir::Function *f, uint32_t v, const uint32_t *forward)
{
    NonnegativeProof proof{.f = f, .forward = forward};

    return proof.holds(v, 7);
}

} // namespace vir
