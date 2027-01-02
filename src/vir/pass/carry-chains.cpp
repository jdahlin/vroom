/*
 * carry-chains (from -O1; x86-64 and arm64): numbers of more than one word are added with the carry that the
 * word before left in the flags.
 *
 *     s = add x, y                          t = addc x, y, c
 *     k = icmp ult s, x                     o = carry t
 *     t = add s, (i64) c           =>
 *     l = icmp ult t, s
 *     o = or k, l
 *
 * c is 0 or 1, the carry of the word before; x + y + c carries once at most, so that the or, xor or
 * sum of the two compares is the carry of all three, whichever two are added first.  The same with
 * two subtractions and their borrows (subb).
 *
 * The last word asks for no carry: `add (add x, y), c` and `add x, c` are an addc when c is a carry
 * made right in front, whose flags are still there (adc x, y; adc $0, x; on arm64 adc x, xzr).
 *
 * What is left of the compares that carry-placement put behind their additions becomes `carry s` too:
 * it reads the flags as the compare does, but not x, whose register the sum can then take.
 *
 * Late: a carry is right behind its addition from here on (the verifier's T6), and the loops are
 * unrolled.  As LLVM's combineAddOrSubToADCOrSBB and GCC's uaddc patterns.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "common/vector.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* how far apart the parts of a sum are looked for */
constexpr uint32_t CARRY_CHAIN_WINDOW = 12;

/* sum is made of x, y and bit (0: it stays as it is), and out, when it is not 0, is its carry */
struct CarryStep {
    uint32_t sum = 0, out = 0;
    uint32_t x = 0, y = 0, bit = 0;
    bool is_out_joined = false; /* out is the or of two compares */
    uint32_t carry = 0;         /* the new carry's value, once it is made */
};

class CarryChains
{
  public:
    CarryChains(vir::Function *function, const uint8_t *use_counts,
                const uint32_t *known_bits)
        : f(function), uses(use_counts), known(known_bits)
    {
        std::fill_n(f->scratch, f->insn_count, 0);
    }
    void block_search(const vir::Block &k);
    bool block_has_steps(const vir::Block &k) const;
    void block_rewrite(vir::Editor *ed, uint32_t b);
    common::Owned<common::vector<CarryStep>> steps;

  private:
    vir::Function *f; /* scratch: of a step's sum and its out, 1 + the step */
    const uint8_t *uses;
    const uint32_t *known;

    bool is_sum(uint32_t v) const
    {
        const vir::Insn &in = f->insns[v];
        return (in.op == vir::Op::Add || in.op == vir::Op::Sub) &&
               (in.type == vir::Type::I32 || in.type == vir::Type::I64);
    }
    bool is_bit(uint32_t v) const
    {
        const vir::Type type = f->insns[v].type;
        return (type == vir::Type::I32 || type == vir::Type::I64) &&
               (known[v] & 0xff) <= 1;
    }
    /* v without the conversions between i32 and i64 that keep a bit what it is */
    uint32_t bit_source(uint32_t v) const
    {
        while ((f->insns[v].op == vir::Op::Ext ||
                f->insns[v].op == vir::Op::Trunc) &&
               is_bit(f->insns[v].a))
            v = f->insns[v].a;
        return v;
    }
    uint32_t compared_sum(uint32_t k, uint32_t first) const;
    bool find_joined(uint32_t out, uint32_t first, CarryStep *step) const;
    bool find_last(uint32_t sum, uint32_t first, CarryStep *step) const;
    bool flags_reach(uint32_t bit, uint32_t sum, uint32_t inner,
                     uint32_t first) const;
    uint32_t bit_make(vir::Editor *ed, uint32_t v, uint32_t at) const;
    void step_add(const CarryStep &step)
    {
        steps.push_back(step);
        f->scratch[step.sum] = steps.size();
        if (step.out)
            f->scratch[step.out] = steps.size();
    }
};

/* the addition or subtraction of the block from `first` whose carry or borrow the compare k is; 0: none */
uint32_t CarryChains::compared_sum(uint32_t k, uint32_t first) const
{
    const vir::Insn &in = f->insns[k];

    if (in.op != vir::Op::Icmp)
        return 0;
    for (uint32_t v = k; v > first && k - v < CARRY_CHAIN_WINDOW;) {
        const vir::Insn &sum = f->insns[--v];
        if (is_sum(v) &&
            vir::carry_compare_kind(sum.op, v, sum.a, sum.b, in.flags & 15,
                                    in.a, in.b) == vir::Carry::Set)
            return v;
    }
    return 0;
}

/* out is the carry of a sum of three, asked for in two compares */
bool CarryChains::find_joined(uint32_t out, uint32_t first,
                              CarryStep *step) const
{
    const vir::Insn &join = f->insns[out];

    if (join.op != vir::Op::Or && join.op != vir::Op::Xor &&
        join.op != vir::Op::Add)
        return false;
    if (join.type != vir::Type::I32 && join.type != vir::Type::I64)
        return false;
    const std::array<uint32_t, 2> compares = {bit_source(join.a),
                                              bit_source(join.b)};
    std::array<uint32_t, 2> sums = {};
    for (size_t i = 0; i < sums.size(); i++) {
        if (compares[i] < first || uses[compares[i]] != 1)
            return false;
        sums[i] = compared_sum(compares[i], first);
        if (!sums[i])
            return false;
    }
    const uint32_t inner = std::min(sums[0], sums[1]),
                   sum = std::max(sums[0], sums[1]);
    const vir::Insn &low = f->insns[inner], &high = f->insns[sum];
    if (inner == sum || low.op != high.op || low.type != high.type ||
        f->scratch[inner] || f->scratch[sum])
        return false;

    /* the inner sum is read here alone */
    uint32_t reads = 1;
    for (const uint32_t k : compares)
        reads += (f->insns[k].a == inner) + (f->insns[k].b == inner);
    if (uses[inner] != reads)
        return false;

    std::array<uint32_t, 3> parts = {low.a, low.b, high.b};
    if (high.a != inner) {
        if (high.op != vir::Op::Add || high.b != inner)
            return false;
        parts[2] = high.a;
    }
    if (parts[2] == inner)
        return false;
    /* (a difference's first part is what the others are taken from) */
    size_t bit = 2;
    const size_t least = high.op == vir::Op::Sub;
    while (!is_bit(parts[bit]) || parts[bit] < f->constant_count) {
        if (bit == least)
            return false;
        bit--;
    }
    std::swap(parts[bit], parts[2]);
    *step = {.sum = sum,
             .out = out,
             .x = parts[0],
             .y = parts[1],
             .bit = parts[2],
             .is_out_joined = true};
    return true;
}

/* nothing between the carry `bit` and `sum` writes the flags: loads, stores, addresses; `inner`
   goes */
bool CarryChains::flags_reach(uint32_t bit, uint32_t sum, uint32_t inner,
                              uint32_t first) const
{
    if (bit < first || bit > sum || sum - bit > CARRY_CHAIN_WINDOW)
        return false;
    for (uint32_t v = bit + 1; v < sum; v++) {
        if (v == inner)
            continue;
        switch (f->insns[v].op) {
        case vir::Op::Load:
        case vir::Op::Store:
        case vir::Op::Ptradd:
        case vir::Op::Ext:
        case vir::Op::Trunc:
            break;
        default:
            return false;
        }
    }
    return true;
}

/* sum adds the carry made in front of it, to one number or to the sum of two that it alone reads */
bool CarryChains::find_last(uint32_t sum, uint32_t first, CarryStep *step) const
{
    const vir::Insn &in = f->insns[sum];

    for (const uint32_t part : {in.b, in.a}) {
        if (part == in.a && in.op == vir::Op::Sub)
            break;
        const uint32_t bit = bit_source(part);
        uint32_t other = in.a, inner = 0;
        if (part == in.a)
            other = in.b;
        if (other >= first && f->insns[other].op == in.op &&
            f->insns[other].type == in.type && uses[other] == 1 &&
            !f->scratch[other])
            inner = other;
        if (part < f->constant_count || !is_bit(part) ||
            !flags_reach(bit, sum, inner, first))
            continue;
        const uint32_t number = f->scratch[bit];
        const bool is_carry =
            number ? steps[number - 1].out == bit : compared_sum(bit, first);
        if (!is_carry)
            continue;
        *step = {.sum = sum, .x = other, .bit = part};
        if (inner) {
            step->x = f->insns[inner].a;
            step->y = f->insns[inner].b;
        }
        return true;
    }
    return false;
}

void CarryChains::block_search(const vir::Block &k)
{
    const uint32_t first = std::max(k.first + k.parameter_count, 1u),
                   end = k.first + k.insn_count;

    for (uint32_t v = first; v < end; v++) {
        CarryStep step;
        if (find_joined(v, first, &step))
            step_add(step);
    }
    for (uint32_t v = first; v < end; v++) {
        CarryStep step;
        if (!f->scratch[v] && is_sum(v) && find_last(v, first, &step))
            step_add(step);
    }
    /* the compares right behind their sums that are left; a branch or a choice reads theirs from
       the flags already */
    for (uint32_t v = first + 1; v < end; v++) {
        if (f->scratch[v] || compared_sum(v, first) != v - 1)
            continue;
        const uint32_t number = f->scratch[v - 1];
        /* (of three numbers, a compare with one of them is not the carry) */
        if (number && (steps[number - 1].out || steps[number - 1].y))
            continue;
        if (v + 1 < end && (f->insns[v + 1].op == vir::Op::Brif ||
                            f->insns[v + 1].op == vir::Op::Select))
            continue;
        if (number) {
            steps[number - 1].out = v;
            f->scratch[v] = number;
        } else if (std::min(f->insns[v - 1].a, f->insns[v - 1].b) >=
                   f->constant_count) { /* (x + constant is an lea) */
            step_add({.sum = v - 1, .out = v});
        }
    }
}

bool CarryChains::block_has_steps(const vir::Block &k) const
{
    for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
        if (f->scratch[v])
            return true;
    return false;
}

/* the i32 that is the bit v */
uint32_t CarryChains::bit_make(vir::Editor *ed, uint32_t v, uint32_t at) const
{
    const uint32_t source = bit_source(v), number = f->scratch[source];

    if (number && steps[number - 1].out == source && steps[number - 1].carry)
        return steps[number - 1].carry;
    if (f->insns[source].type == vir::Type::I32)
        return ed->resolve(source);
    return ed->insert({.op = vir::Op::Trunc,
                       .type = vir::Type::I32,
                       .a = ed->resolve(source)},
                      at);
}

void CarryChains::block_rewrite(vir::Editor *ed, uint32_t b)
{
    const vir::Block old = f->blocks[b];

    ed->block_restart(b);
    for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
        if (!f->scratch[v]) {
            ed->copy(v);
            continue;
        }
        CarryStep &step = steps[f->scratch[v] - 1];
        const vir::Type type = f->insns[v].type;
        if (v == step.out) { /* (made with the sum) */
            uint32_t carry = step.carry;
            if (type == vir::Type::I64)
                carry = ed->insert(
                    {.op = vir::Op::Ext, .type = type, .flags = 2, .a = carry},
                    v);
            ed->replace(v, carry);
            continue;
        }
        if (step.x) {
            vir::Op op = vir::Op::Addc;
            if (f->insns[v].op == vir::Op::Sub)
                op = vir::Op::Subb;
            const uint32_t bit = bit_make(ed, step.bit, v);
            if (op == vir::Op::Addc && step.y && step.x < f->constant_count)
                std::swap(step.x, step.y);
            uint32_t y = 0;
            if (step.y)
                y = ed->resolve(step.y);
            else
                y = ed->insert({.op = vir::Op::Iconst, .type = type}, v);
            ed->replace(v, ed->insert({.op = op,
                                       .type = type,
                                       .a = ed->resolve(step.x),
                                       .b = y,
                                       .c = bit},
                                      v));
        } else {
            ed->copy(v);
        }
        if (step.out)
            step.carry = ed->insert({.op = vir::Op::Carry,
                                     .type = vir::Type::I32,
                                     .a = ed->resolve(v)},
                                    v);
    }
}

} // namespace

bool carry_chains_run(vir::Function *f, vir::PassContext *ctx)
{
    bool any = false;

    for (uint32_t v = f->constant_count; v < f->insn_count && !any; v++)
        any = f->insns[v].op == vir::Op::Icmp && (f->insns[v].flags & 15) >= 6;
    if (!any)
        return false;
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    const common::AutoFree known =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    if (!uses || !known || !vir::known_bits_compute(f, ctx, known.get()))
        return false;
    vir::uses_count(f, uses.get());

    CarryChains chains(f, uses.get(), known.get());
    const uint32_t block_count = f->block_count;
    for (uint32_t b = 0; b < block_count; b++)
        chains.block_search(f->blocks[b]);
    if (chains.steps.empty())
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++)
        if (chains.block_has_steps(f->blocks[b]))
            chains.block_rewrite(&ed, b);
    ctx->changes += chains.steps.size();
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
