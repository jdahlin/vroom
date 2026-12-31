/*
 * sum-order (from -O1): the terms of a sum are added in the order in which they are there.
 *
 *     s = add f, x          f is made last,          t = add a, x
 *     t = add s, 77         a and x are there  =>    u = add t, 77
 *     u = add t, a          long before it           v = add f, u
 *
 * The sum was three additions behind f, and is one: the others are made while f is.  A hash's round
 * is such a sum (MD5, SHA), and the next round waits for it.
 *
 * Sums and differences, and the chains of an and, an or or an xor; what is between is read by the
 * chain alone and in its block.  The chain changes only when its result is there earlier for it: a depth
 * in cycles is counted from the block's start, a value from another block or a parameter is there at
 * once.  It stays a chain, no tree of pairs: a loaded term is then the memory operand of its addition.
 *
 * A loaded term that is added where it is loaded needs no register, and one that waits for the end of the chain does:
 * the chain has to gain a cycle for each.  (zlib's crc32 has five chains of eight, all loads, side by
 * side: for one cycle 13 values went to the stack.)
 *
 * Integers wrap (4.1): any order gives the same bits; `nsw` goes.
 *
 * As the ranks of LLVM's Reassociate with MachineCombiner's depths, and GCC's reassoc.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t TERMS_MOST = 8;
/* the integers and the vectors of them: every order of a sum wraps to the same bits */
constexpr uint32_t WRAPPING =
    vir::type_bit(vir::Type::I32) | vir::type_bit(vir::Type::I64) |
    vir::type_bit(vir::Type::I16x8) | vir::type_bit(vir::Type::I32x4) |
    vir::type_bit(vir::Type::I64x2);

struct Term {
    uint32_t value = 0;
    uint32_t depth = 0;
    bool negative = false;
};

/* a chain's terms, and once they are joined its result alone */
struct Terms {
    std::array<Term, TERMS_MOST> term = {};
    uint32_t count = 0;
};

/* cycles until a value is there once its operands are: what today's x86-64 and arm64 CPUs take */
uint32_t latency(vir::Op op)
{
    switch (op) {
    case vir::Op::Bparam:
    case vir::Op::Param:
    case vir::Op::Trunc:
    case vir::Op::Bitcast:
        return 0;
    case vir::Op::Load:
        return 4;
    case vir::Op::Mul:
        return 3;
    case vir::Op::Udiv:
    case vir::Op::Sdiv:
    case vir::Op::Urem:
    case vir::Op::Srem:
        return 12;
    default:
        return 1;
    }
}

class SumOrder
{
  public:
    SumOrder(vir::Function *function, const uint8_t *use_counts)
        : f(function), uses(use_counts)
    {
        std::fill_n(f->scratch, f->insn_count, 0);
    }
    bool block_search(const vir::Block &k);
    void block_rewrite(vir::Editor *ed, uint32_t b);
    uint32_t changes = 0;

  private:
    /* what a value's scratch holds */
    static constexpr uint32_t INSIDE = 1U << 31, /* a piece of a longer chain */
        CHANGED = 1U << 30, ADDRESS = 1U << 29,  /* an address's index */
        DEPTH = ADDRESS - 1;
    vir::Function
        *f; /* scratch: a value's depth in its block, and the bits above */
    const uint8_t *uses;

    uint32_t depth(uint32_t v) const
    {
        return f->scratch[v] & DEPTH;
    }
    bool is_chain(uint32_t v) const
    {
        const vir::Insn &in = f->insns[v];
        if (!(vir::type_bit(in.type) & WRAPPING))
            return false;
        /* (x ^ -1 is one operation with the and that reads it, a mask one with its shift) */
        if (in.op == vir::Op::Xor || in.op == vir::Op::And ||
            in.op == vir::Op::Or)
            return in.b >= f->constant_count;
        return in.op == vir::Op::Add || in.op == vir::Op::Sub;
    }
    /* part, an operand of `reader`, is a piece of reader's chain */
    bool is_inside(uint32_t part, uint32_t reader, uint32_t first) const
    {
        if (part < first || uses[part] != 1 || !is_chain(part) ||
            f->insns[part].type != f->insns[reader].type)
            return false;
        const vir::Op inner = f->insns[part].op, outer = f->insns[reader].op;
        if (outer == vir::Op::Add || outer == vir::Op::Sub)
            return inner == vir::Op::Add || inner == vir::Op::Sub;
        return inner == outer;
    }
    uint32_t depth_made(uint32_t v, uint32_t first) const;
    void readers_mark(const vir::Block &k);
    bool terms_find(uint32_t v, uint32_t first, bool negative,
                    Terms *terms) const;
    Term join(vir::Editor *ed, uint32_t root, const Term &x,
              const Term &y) const;
    uint32_t chain_make(vir::Editor *ed, uint32_t root, Terms *terms) const;
};

uint32_t SumOrder::depth_made(uint32_t v, uint32_t first) const
{
    const vir::Insn &in = f->insns[v];
    const vir::OpcodeInfo &info = vir::opcode_info(in.op);
    const std::array<uint32_t, 3> operands = {in.a, in.b, in.c};
    uint32_t most = 0;

    for (size_t i = 0; i < operands.size(); i++)
        if (vir::operand_kind_is_value(info.operand_kinds[i]) &&
            operands[i] >= first)
            most = std::max(most, depth(operands[i]));
    return std::min<uint32_t>(most + latency(in.op), DEPTH);
}

/* the terms of the chain that ends in v, of the block from `first`; false: too many */
bool SumOrder::terms_find(uint32_t v, uint32_t first, bool negative,
                          Terms *terms) const
{
    const vir::Insn &in = f->insns[v];
    const std::array<uint32_t, 2> parts = {in.a, in.b};

    for (size_t i = 0; i < parts.size(); i++) {
        const bool is_taken = negative != (in.op == vir::Op::Sub && i == 1);
        if (is_inside(parts[i], v, first)) {
            if (!terms_find(parts[i], first, is_taken, terms))
                return false;
            continue;
        }
        if (terms->count == TERMS_MOST)
            return false;
        Term &term = terms->term[terms->count++];
        term = {.value = parts[i], .negative = is_taken};
        if (parts[i] >= first)
            term.depth = depth(parts[i]);
    }
    return true;
}

/* the one operation on two terms of root's chain; without an editor its depth alone */
Term SumOrder::join(vir::Editor *ed, uint32_t root, const Term &x,
                    const Term &y) const
{
    Term result = {.depth = std::max(x.depth, y.depth) + 1,
                   .negative = x.negative && y.negative};
    if (!ed)
        return result;
    vir::Insn in = {.op = f->insns[root].op,
                    .type = f->insns[root].type,
                    .a = x.value,
                    .b = y.value};
    if (in.op == vir::Op::Add || in.op == vir::Op::Sub) {
        in.op = vir::Op::Add;
        if (x.negative != y.negative)
            in.op = vir::Op::Sub;
        if (x.negative && !y.negative)
            std::swap(in.a, in.b);
    }
    /* (a constant is the second operand) */
    if (in.op != vir::Op::Sub && in.a < f->constant_count)
        std::swap(in.a, in.b);
    result.value = ed->insert(in, root);
    return result;
}

/* joins the terms one after the other, the one that is there last at the end; the result's depth, or
   its value with an editor (its terms are new values then) */
uint32_t SumOrder::chain_make(vir::Editor *ed, uint32_t root,
                              Terms *terms) const
{
    std::array<Term, TERMS_MOST> &term = terms->term;

    /* (those that are there at once keep their order: an insertion sort) */
    for (uint32_t i = 1; i < terms->count; i++)
        for (uint32_t k = i; k && term[k].depth < term[k - 1].depth; k--)
            std::swap(term[k], term[k - 1]);
    Term sum = term[0];
    for (uint32_t i = 1; i < terms->count; i++)
        sum = join(ed, root, sum, term[i]);
    if (ed)
        return sum.value;
    return sum.depth;
}

/* what stays as it is: the pieces of longer chains, and an index, whose constant goes last into the
   displacement of the load or store */
void SumOrder::readers_mark(const vir::Block &k)
{
    for (uint32_t v = k.first + k.insn_count; v-- > k.first;) {
        const vir::Insn &in = f->insns[v];
        if (in.op == vir::Op::Ptradd)
            f->scratch[in.b] |= ADDRESS;
        if (f->scratch[v] & ADDRESS &&
            (in.op == vir::Op::Ext || in.op == vir::Op::Shl ||
             in.op == vir::Op::Mul))
            f->scratch[in.a] |= ADDRESS;
        if (!is_chain(v))
            continue;
        for (const uint32_t part : {in.a, in.b})
            if (is_inside(part, v, k.first))
                f->scratch[part] |= INSIDE;
    }
}

/* marks the chains of the block that are made anew; false: none */
bool SumOrder::block_search(const vir::Block &k)
{
    const uint32_t first = k.first, end = k.first + k.insn_count;
    bool any = false;

    readers_mark(k);
    for (uint32_t v = first; v < end; v++) {
        f->scratch[v] |= depth_made(v, first);
        Terms terms;
        if (!is_chain(v) || f->scratch[v] & (INSIDE | ADDRESS) ||
            !terms_find(v, first, false, &terms) || terms.count < 3)
            continue;
        uint32_t held = 0;
        for (uint32_t i = 0; i < terms.count; i++)
            held += terms.term[i].value >= first &&
                    f->insns[terms.term[i].value].op == vir::Op::Load;
        const uint32_t better = chain_make(nullptr, v, &terms);
        if (better >= depth(v) || depth(v) - better < held)
            continue;
        f->scratch[v] = better | CHANGED;
        any = true;
    }
    return any;
}

void SumOrder::block_rewrite(vir::Editor *ed, uint32_t b)
{
    const vir::Block old = f->blocks[b];

    ed->block_restart(b);
    for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
        if (!(f->scratch[v] & CHANGED)) {
            ed->copy(v);
            continue;
        }
        Terms terms;
        terms_find(v, old.first, false, &terms);
        for (Term &term : terms.term)
            term.value = ed->resolve(term.value);
        ed->replace(v, chain_make(ed, v, &terms));
        changes++;
    }
}

} // namespace

bool sum_order_run(vir::Function *f, vir::PassContext *ctx)
{
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    if (!uses)
        return false;
    vir::uses_count(f, uses.get());

    SumOrder order(f, uses.get());
    vir::Editor ed(f);
    const uint32_t block_count = f->block_count;
    for (uint32_t b = 0; b < block_count; b++)
        if (order.block_search(f->blocks[b]))
            order.block_rewrite(&ed, b);
    if (!order.changes)
        return false;
    ctx->changes += order.changes;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
