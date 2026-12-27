/*
 * induction-offsets: a loop counter's scaled value becomes a counter of its own (strength
 * reduction of the address arithmetic, as LLVM's loop strength reduction does for an array walk).
 *
 *     b1(i:i32):                           b1(o:i64):
 *       c = icmp.uge i, 192                  c = icmp.uge o, 6144
 *       brif c, out, body                    brif c, out, body
 *     body:                         =>     body:
 *       e = ext.4u i                         p = ptradd a, o
 *       k = mul e, 32                        ...
 *       p = ptradd a, k                      o1 = add o, 32
 *       ...                                  br b1(o1)
 *       i1 = add i, 1
 *       br b1(i1)
 *
 * Stockfish's NNUE accumulator update walks three arrays of 32-byte vectors by an index; the
 * lowering made the byte offset again each round (a copy, a shift, the counter's own add and
 * compare: nine instructions around three vector ones, where clang's loop has four).
 *
 * The loop: a header h with two predecessors, a preheader P (not dominated by h) and a latch L
 * (dominated by h), both ending in a br to h.  A parameter i of h (i32 or i64) whose argument from
 * L is `add i, c` (c a constant from 1 to 2^20).  For each scale S among
 *  - i64: `mul i, S`, `shl i, k` (S = 2^k);
 *  - i32: `ext.4u i` (S = 1, read other than by a mul or shl of a constant) and its `mul e, S`,
 *    `shl e, k`; only when the add cannot wrap: h ends in `brif (icmp i, N)` (or an icmp of
 *    i's widening, N at most 2^32: C++'s `i < N` with a size_t N) whose edge into the
 *    loop (to a block B with h its only predecessor, B dominating L) holds for i <= M (ult: N - 1,
 *    ule: N, uge and ugt on the other edge alike) with M + c < 2^32, and 1 <= S < 2^31;
 *  - i32: `ext.4s i` and its scaled values, when i does not overflow: its add is nsw, or c is 1 and
 *    `i < N` holds in the loop.  N may then be any value from outside the loop (`i < count`), and
 *    the compare reads N*S made in the preheader.  Only when i goes and has one scale, or a
 *    scale is none of an address's 1, 2, 4 and 8; when i goes and has several of those, they stay
 *    as they are, scales of one counter of 64 bits (S = 1; on x86-64 with a constant N too).  So they do when the loop's body reads i
 *    as itself too (p[i] = q[i] + i): what reads it reads the low half of that counter, which costs less
 *    than an extension for each access (x86-64: arm64's accesses extend their index themselves).
 * h gets a parameter o_S: i64, zext(init) * S from P, o_S + c*S from L.  It holds i * S at every
 * point h dominates, so each of those values reads it.  For an i32 counter whose only other readers
 * are its add (read only by L's br) and that compare (read only by the brif), i goes: the compare
 * reads o_S of the first scale against N*S (exact: both sides below 2^63, S > 0).  An i64 counter
 * goes likewise when it starts at a constant, N is one and no value of i times S reaches 2^63.  At most
 * IND_SCALES scales per counter; one counter per edit, IND_EDITS edits per function; the values
 * left unread go (dead_values_remove).
 *
 * Scratch: f->scratch per value: 0 kept, 1..IND_SCALES read the new parameter of that scale,
 * IND_DROP left out, IND_COMPARE made again on the offset.  The context's block array 6: the
 * blocks rebuilt (a stamp).
 */
#include <algorithm>
#include <array>
#include <bit>
#include <string.h>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t IND_SCALES = 4, IND_EDITS = 32, IND_PARAMETERS = 64,
                   IND_DROP = 0x40000000u, IND_COMPARE = 0x40000001u;
constexpr uint64_t IND_STEP_MAX = uint64_t{1} << 20,
                   IND_SCALE_MAX = uint64_t{1} << 31;

struct Counter {
    uint32_t header, pre, latch, index; /* index: of the parameter in h's */
    uint32_t value, next;               /* i, and L's argument add i, c */
    uint64_t step;
    bool narrow;   /* i32: the scaled values read ext.4u i */
    bool bounded;  /* i32: add i, c does not wrap where L runs */
    uint64_t most; /* i64: no value of i is above it, 0: not known */
    bool sign;     /* i32: signed compares, the scaled values read ext.4s i */
    uint32_t compare;     /* the header's icmp i, N, 0 if none */
    uint64_t bound;       /* its N */
    uint32_t bound_value; /* ... when it is no constant, 0: it is */
    bool
        signed_only; /* i32: it does not wrap as a signed number (ind_never_overflows) */
    std::array<uint64_t, IND_SCALES> scale;
    uint32_t scale_count;
    bool
        drop; /* i and its add go, the compare reads the first scale's offset */
    bool widen_only; /* the only scale is 1: the scaled values stay */
    /* widen_only: i goes, and what else reads it is behind this block's head and reads the
       offset's low half made there; 0: nothing does */
    uint32_t body;
};

bool ind_constant(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = c->b | static_cast<uint64_t>(c->c) << 32;
    return true;
}

bool ind_dominates(const vir::Function *f, uint32_t a, uint32_t b)
{
    const vir::Block *x = &f->blocks[a], *y = &f->blocks[b];

    return x->preorder <= y->preorder && y->preorder <= x->preorder_last;
}

/* the scale value v (a mul or shl of the counter's value x by a constant) makes; 0: none */
uint64_t ind_scale_of(const vir::Function *f, uint32_t v, uint32_t x)
{
    const vir::Insn *in = &f->insns[v];
    uint64_t k = 0;

    if (in->type != vir::Type::I64)
        return 0;
    if (in->op == vir::Op::Mul) {
        if (in->a == x && ind_constant(f, in->b, &k))
            return k;
        if (in->b == x && ind_constant(f, in->a, &k))
            return k;
        return 0;
    }
    if (in->op == vir::Op::Shl && in->a == x && ind_constant(f, in->b, &k) &&
        k < 63)
        return uint64_t{1} << k;
    return 0;
}

/* v a zero extension (a sign extension, when sign) of the low four bytes of i to i64 */
bool ind_is_widening(const vir::Function *f, uint32_t v, uint32_t i, bool sign)
{
    const vir::Insn *in = &f->insns[v];
    uint32_t kind = 2u;

    if (sign)
        kind = 6u; /* (2: 4 bytes wide, 4: signed) */
    return in->op == vir::Op::Ext && in->a == i && in->type == vir::Type::I64 &&
           (in->flags & 7u) == kind;
}

/* the slot of scale s in C, a new one if there is room; IND_SCALES: none */
uint32_t ind_scale_slot(Counter *counter, uint64_t s)
{
    for (uint32_t k = 0; k < counter->scale_count; k++)
        if (counter->scale[k] == s)
            return k;
    if (counter->scale_count == IND_SCALES)
        return IND_SCALES;
    counter->scale[counter->scale_count] = s;
    return counter->scale_count++;
}

bool ind_scale_fits(const Counter *counter, uint64_t s)
{
    return s && !counter->widen_only && (!counter->narrow || s < IND_SCALE_MAX);
}

/* i32: whether the header's compare bounds i where L runs so that add i, c does not wrap */
bool ind_bounded(vir::Function *f, Counter *counter)
{
    uint32_t t = vir::block_terminator(f, counter->header);
    const vir::Insn *br = &f->insns[t];

    if (!t || br->op != vir::Op::Brif)
        return false;
    const vir::Insn *cmp = &f->insns[br->a];
    uint64_t n = 0;

    /* i itself, or its widening against a bound of 64 bits (C++'s `i < N` with a size_t N) */
    if (cmp->op != vir::Op::Icmp || !ind_constant(f, cmp->b, &n))
        return false;
    vir::IntCondition code = vir::int_condition(cmp);
    bool sign =
        code == vir::IntCondition::Slt || code == vir::IntCondition::Sle ||
        code == vir::IntCondition::Sgt || code == vir::IntCondition::Sge;
    if (cmp->a == counter->value) {
        n &= 0xffffffffu;
        if (sign)
            n = static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int32_t>(n)));
    } else if (sign || !ind_is_widening(f, cmp->a, counter->value, false) ||
               n > uint64_t{1} << 32) {
        return false;
    }
    uint32_t inside = 0;
    uint64_t most = 0;

    if (code == vir::IntCondition::Ult || code == vir::IntCondition::Ule ||
        code == vir::IntCondition::Slt || code == vir::IntCondition::Sle) {
        inside = br->b;
        most = n - static_cast<uint64_t>(code == vir::IntCondition::Ult ||
                                         code == vir::IntCondition::Slt);
    } else if (code == vir::IntCondition::Uge ||
               code == vir::IntCondition::Ugt ||
               code == vir::IntCondition::Sge ||
               code == vir::IntCondition::Sgt) {
        inside = br->c;
        most = n - static_cast<uint64_t>(code == vir::IntCondition::Uge ||
                                         code == vir::IntCondition::Sge);
    } else {
        return false;
    }
    if (code == vir::IntCondition::Ult && !n)
        return false; /* (the loop never runs: nothing to gain) */
    const vir::Block *b = &f->blocks[inside];

    /* (signed: i + c stays below 2^31; the bound is at most 2^31 - 1 - c) */
    uint64_t limit = uint64_t{1} << 32;
    if (sign)
        limit = uint64_t{1} << 31;
    if (inside == counter->header || b->predecessor_count != 1 ||
        !ind_dominates(f, inside, counter->latch))
        return false;
    if (sign) {
        if (static_cast<int64_t>(most) + static_cast<int64_t>(counter->step) >=
            static_cast<int64_t>(limit))
            return false;
    } else if (most + counter->step >= limit) {
        return false;
    }
    counter->sign = sign;
    counter->compare = br->a;
    counter->bound = n;
    return true;
}

/* i64: from a constant and against one, i has a largest value, the one that leaves; the compare is
   the header's then */
void ind_wide_bound(vir::Function *f, Counter *counter)
{
    constexpr uint64_t LARGEST = uint64_t{1} << 62;
    const vir::Insn &br = f->insns[vir::block_terminator(f, counter->header)];
    const uint32_t entry = vir::block_terminator(f, counter->pre);
    uint64_t first = 0, n = 0;

    if (br.op != vir::Op::Brif || f->insns[br.a].op != vir::Op::Icmp ||
        f->insns[br.a].a != counter->value ||
        !ind_constant(f, f->insns[br.a].b, &n) ||
        !ind_constant(f, f->extra[f->insns[entry].c + counter->index],
                      &first) ||
        n >= LARGEST || first >= LARGEST)
        return;
    /* (both are no negative numbers: signed and unsigned order are one) */
    uint32_t inside = br.b;
    switch (vir::int_condition(&f->insns[br.a])) {
    case vir::IntCondition::Ult:
    case vir::IntCondition::Ule:
    case vir::IntCondition::Slt:
    case vir::IntCondition::Sle:
        break;
    case vir::IntCondition::Uge:
    case vir::IntCondition::Ugt:
    case vir::IntCondition::Sge:
    case vir::IntCondition::Sgt:
        inside = br.c;
        break;
    default:
        return;
    }
    if (inside == counter->header || f->blocks[inside].predecessor_count != 1 ||
        !ind_dominates(f, inside, counter->latch))
        return;
    counter->compare = br.a;
    counter->bound = n;
    counter->most = std::max(first, n + counter->step);
}

/* the block of value v (a canonical function's blocks hold consecutive ranges in block order) */
uint32_t ind_block_of(const vir::Function *f, uint32_t v)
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

/* i32: i is the same number in 64 bits, signed, on every round: its add is nsw, or it adds 1 behind
   `i < N`.  The compare with an N from outside the loop, if that is the header's */
bool ind_never_overflows(vir::Function *f, Counter *counter)
{
    const uint32_t t = vir::block_terminator(f, counter->header);
    const vir::Insn &br = f->insns[t];
    bool strict = false;

    counter->compare = 0;
    if (br.op == vir::Op::Brif && f->insns[br.a].op == vir::Op::Icmp &&
        f->insns[br.a].a == counter->value) {
        const vir::Insn &cmp = f->insns[br.a];
        const vir::IntCondition code = vir::int_condition(&cmp);
        uint64_t n = 0;
        const bool constant = ind_constant(f, cmp.b, &n);

        if ((code == vir::IntCondition::Slt || code == vir::IntCondition::Sle ||
             code == vir::IntCondition::Sgt ||
             code == vir::IntCondition::Sge) &&
            (constant ||
             (cmp.b >= f->constant_count &&
              !ind_dominates(f, counter->header, ind_block_of(f, cmp.b))))) {
            counter->compare = br.a;
            counter->bound = static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int32_t>(n)));
            if (!constant)
                counter->bound_value = cmp.b;
        }
        uint32_t inside = br.b;
        if (code == vir::IntCondition::Sge)
            inside = br.c;
        strict = counter->step == 1 &&
                 (code == vir::IntCondition::Slt ||
                  code == vir::IntCondition::Sge) &&
                 inside != counter->header &&
                 f->blocks[inside].predecessor_count == 1 &&
                 ind_dominates(f, inside, counter->latch);
    }
    counter->sign = true;
    counter->signed_only = true;
    return strict || f->insns[counter->next].flags & vir::VirInsnFlagNsw;
}

/* what an access can multiply its index by (x86-64's scales; arm64's are its own size) */
bool ind_scale_is_free(uint64_t scale)
{
    return scale <= 8 && std::has_single_bit(scale);
}

bool ind_scales_are_free(const Counter &counter)
{
    for (uint32_t k = 0; k < counter.scale_count; k++)
        if (!ind_scale_is_free(counter.scale[k]))
            return false;
    return true;
}

/* a counter whose bound is not known, or of 64 bits, wins when it goes and one offset takes its place, or when a scale is
   no address's: else its widening and a free scale are as short as an offset more */
bool ind_pays(const Counter &counter)
{
    return (counter.narrow && counter.drop && counter.scale_count == 1) ||
           !ind_scales_are_free(counter);
}

/* another index is computed from i and a number from outside the loop (r[k - i]): widen-counters,
   which comes later, makes that in 64 bits too, but only of an i that is still there */
bool ind_index_is_computed(const vir::Function *f, const Counter &counter)
{
    const vir::Block &header = f->blocks[counter.header];

    for (uint32_t b = counter.header; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        if (k.preorder > header.preorder_last ||
            !ind_dominates(f, counter.header, b))
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            const vir::Insn &in = f->insns[v];
            if (in.op != vir::Op::Ext || in.type != vir::Type::I64)
                continue;
            const vir::Insn &index = f->insns[in.a];
            if (!ind_is_widening(f, v, in.a, true) ||
                (index.op != vir::Op::Add && index.op != vir::Op::Sub) ||
                !(index.flags & vir::VirInsnFlagNsw))
                continue;
            uint32_t other = index.a;
            if (other == counter.value)
                other = index.b;
            else if (index.b != counter.value)
                continue;
            if (other >= f->constant_count && other < header.first)
                return true;
        }
    }
    return false;
}

/* set in a value's word of the auxiliary array: something widens it or scales it by a constant.  A
   counter without that has nothing to gain (VIR_MAX_BLK is below it) */
constexpr uint32_t IND_READER_MULTIPLIES = 1u << 31;

/* the last block that reads each value, into the context's auxiliary array */
void ind_readers_find(vir::Function *f)
{
    uint32_t *last = vir::context_get()->auxiliary;

    memset(last, 0, f->insn_count * sizeof *last);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            vir::value_operands_each(
                f, &f->insns[v], [&](uint32_t o, uint32_t) {
                    uint32_t multiplies = last[o] & IND_READER_MULTIPLIES;

                    if (ind_scale_of(f, v, o) ||
                        ind_is_widening(f, v, o, false) ||
                        ind_is_widening(f, v, o, true))
                        multiplies = IND_READER_MULTIPLIES;
                    last[o] = b | multiplies;
                });
        }
    }
}

/* the last block that reads i, i + c, the compare or a widening of i */
uint32_t ind_last_block(const vir::Function *f, const Counter *counter)
{
    const uint32_t *last = vir::context_get()->auxiliary;
    const auto reader = [last](uint32_t v) {
        return last[v] & ~IND_READER_MULTIPLIES;
    };
    const uint32_t end = reader(counter->value);
    uint32_t most = std::max(end, reader(counter->next));

    if (counter->compare)
        most = std::max(most, reader(counter->compare));
    if (!counter->narrow)
        return most;
    for (uint32_t b = counter->header; b <= end; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            if (ind_is_widening(f, v, counter->value, counter->sign))
                most = std::max(most, reader(v));
    }
    return most;
}

/* the uses of i and its widenings: the scales they ask for into C and the tags into f->scratch;
   false: nothing to gain.  They are where the header dominates, up to the last block that has
   one: the rest of a large function is not read for every counter in it */
bool ind_uses_classify(vir::Function *f, Counter *counter)
{
    counter->scale_count = 0;
    if (!(vir::context_get()->auxiliary[counter->value] &
          IND_READER_MULTIPLIES))
        return false;
    uint32_t *tag = f->scratch;
    const uint32_t end = ind_last_block(f, counter);
    uint32_t other = 0, compare_uses = 0, next_uses = 0;

    for (uint32_t v = 0; v < f->insn_count; v++)
        tag[v] = 0;
    /* the widenings' and the scaled values' readers, block by block */
    for (uint32_t b = counter->header; b <= end; b++) {
        const vir::Block *k = &f->blocks[b];

        if (!ind_dominates(f, counter->header, b))
            continue;
        for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
            vir::OperandIterator it;
            const uint32_t *o = nullptr;

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            while ((o = vir::operand_iterator_next(&it))) {
                if (*o == counter->value) {
                    if (v == counter->next) {
                        continue;
                    }
                    if (v == counter->compare) {
                        continue;
                    }
                    if (counter->narrow && counter->bounded &&
                        ind_is_widening(f, v, counter->value, counter->sign)) {
                        continue;
                    }
                    if (!counter->narrow) {
                        uint64_t s = ind_scale_of(f, v, counter->value);
                        uint32_t slot = 0;

                        if (s && ind_scale_fits(counter, s) &&
                            (slot = ind_scale_slot(counter, s)) != IND_SCALES) {
                            tag[v] = slot + 1;
                            continue;
                        }
                    }
                    other++;
                    if (counter->body && !ind_dominates(f, counter->body, b))
                        counter->body = 0;
                }
                if (counter->compare && *o == counter->compare)
                    compare_uses++;
                if (*o == counter->next)
                    next_uses++;
                if (counter->narrow && counter->bounded && *o < f->insn_count &&
                    ind_is_widening(f, *o, counter->value, counter->sign)) {
                    uint64_t s = ind_scale_of(f, v, *o);
                    uint32_t slot = 0;

                    if (s && ind_scale_fits(counter, s) &&
                        (slot = ind_scale_slot(counter, s)) != IND_SCALES)
                        tag[v] = slot + 1;
                }
            }
        }
    }
    /* a widening read other than by a scaled value reads the offset of scale 1 */
    if (counter->narrow && counter->bounded) {
        for (uint32_t b = counter->header; b <= end; b++) {
            const vir::Block *k = &f->blocks[b];

            if (!ind_dominates(f, counter->header, b))
                continue;
            for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
                vir::OperandIterator it;
                const uint32_t *o = nullptr;

                vir::operand_iterator_init(&it, f, &f->insns[v], false);
                while ((o = vir::operand_iterator_next(&it))) {
                    if (*o >= f->insn_count || tag[v] ||
                        v == counter->compare ||
                        !ind_is_widening(f, *o, counter->value,
                                         counter->sign) ||
                        tag[*o])
                        continue;
                    uint32_t slot = ind_scale_slot(counter, 1);

                    if (slot == IND_SCALES)
                        return false;
                    tag[*o] = slot + 1;
                }
            }
        }
    }
    if (!counter->scale_count)
        return false;
    /* (the compare and the add have one reader each: the brif, L's br) */
    const bool exact =
        counter->bounded ||
        (counter->most &&
         counter->scale[0] < (uint64_t{1} << 63) / counter->most);
    const bool exits = other && !counter->body;
    counter->drop = exact && !exits && compare_uses == 1 && next_uses == 1;
    if (!other)
        counter->body = 0;
    if (counter->drop) {
        /* (a widening the scaled values alone read goes with i) */
        for (uint32_t v = 0; v < f->insn_count; v++)
            if (!tag[v] && ind_is_widening(f, v, counter->value, counter->sign))
                tag[v] = IND_DROP;
        tag[counter->value] = IND_DROP;
        tag[counter->next] = IND_DROP;
        tag[counter->compare] = IND_COMPARE;
    }
    return true;
}

/* the block that each round enters from the header, and nothing else does; 0: none */
uint32_t ind_body(const vir::Function *f, const Counter *counter)
{
    const vir::Insn &br = f->insns[vir::block_terminator(f, counter->header)];

    if (br.op != vir::Op::Brif)
        return 0;
    for (const uint32_t b : {br.b, br.c})
        if (b != counter->header && f->blocks[b].predecessor_count == 1 &&
            ind_dominates(f, b, counter->latch))
            return b;
    return 0;
}

/* the counter of parameter j of header h, if it is one */
bool ind_counter(vir::Function *f, uint32_t h, uint32_t pre, uint32_t latch,
                 uint32_t j, Counter *counter)
{
    const vir::Block *hb = &f->blocks[h];
    uint32_t i = hb->first + j,
             next = f->extra[f->insns[vir::block_terminator(f, latch)].c + j];
    const vir::Insn *a = &f->insns[next];
    uint64_t c = 0;

    *counter = Counter{};
    counter->header = h;
    counter->pre = pre;
    counter->latch = latch;
    counter->index = j;
    counter->value = i;
    counter->next = next;
    if ((f->insns[i].type != vir::Type::I32 &&
         f->insns[i].type != vir::Type::I64) ||
        a->op != vir::Op::Add || a->a != i || !ind_constant(f, a->b, &c))
        return false;
    if (f->insns[i].type == vir::Type::I32)
        c &= 0xffffffffu;
    if (!c || c > IND_STEP_MAX)
        return false;
    counter->step = c;
    counter->narrow = f->insns[i].type == vir::Type::I32;
    counter->bounded = counter->narrow && (ind_bounded(f, counter) ||
                                           ind_never_overflows(f, counter));
    if (counter->narrow && !counter->bounded)
        return false;
    if (!counter->narrow)
        ind_wide_bound(f, counter);
    if (!ind_uses_classify(f, counter))
        return false;
    /* (a scale that an address has stays) */
    if (!counter->narrow)
        return ind_pays(*counter);
    if (f->target == vir::Target::X8664linux && counter->sign &&
        ind_scales_are_free(*counter) && ind_index_is_computed(f, *counter))
        return false;
    /* (with a constant bound as well: x86-64's addresses scale one counter by each size read) */
    const bool shares =
        f->target == vir::Target::X8664linux && counter->sign && counter->drop;
    if ((!counter->signed_only && !shares) || ind_pays(*counter))
        return true;
    counter->widen_only = true;
    if (f->target == vir::Target::X8664linux)
        counter->body = ind_body(f, counter);
    return ind_uses_classify(f, counter) && counter->drop;
}

uint32_t ind_constant_insert(vir::Editor &ed, uint64_t k, uint32_t at)
{
    return ed.insert(vir::Insn{.op = vir::Op::Iconst,
                               .type = vir::Type::I64,
                               .b = static_cast<uint32_t>(k),
                               .c = static_cast<uint32_t>(k >> 32)},
                     at);
}

/* the br t (to C's header, read before its block began again) made again: its arguments
   without i if it goes, and with add */
void ind_branch_rebuild(vir::Editor &ed, vir::Function *f,
                        const Counter *counter, uint32_t t, uint32_t np,
                        const uint32_t *add)
{
    std::array<uint32_t, IND_PARAMETERS + IND_SCALES> w;
    uint32_t n = 0, list = f->insns[t].c;

    for (uint32_t j = 0; j < np; j++)
        if (!counter->drop || j != counter->index)
            w[n++] = f->extra[list + j];
    for (uint32_t k = 0; k < counter->scale_count; k++)
        w[n++] = add[k];
    uint32_t made = vir::extra_add(f, w.data(), n);

    if (!made) {
        ed.failed = true;
        return;
    }
    ed.insert(vir::Insn{.op = vir::Op::Br,
                        .type = vir::Type::Void,
                        .flags = f->insns[t].flags,
                        .a = counter->header,
                        .c = made},
              t);
}

/* C made: the blocks that hold a tagged value, the header, the preheader and the latch rebuilt */
bool ind_apply(vir::Function *f, vir::PassContext *ctx, const Counter *counter)
{
    vir::Context *x = vir::context_get();
    uint32_t *rebuilt = x->bs[6], *tag = f->scratch, nb = f->block_count,
             values = f->insn_count;
    std::array<uint32_t, IND_SCALES> offset, initial, stepped;

    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];

        rebuilt[b] = b == counter->header || b == counter->pre ||
                     b == counter->latch ||
                     (counter->body && b == counter->body);
        for (uint32_t v = k->first; v < k->first + k->insn_count; v++)
            rebuilt[b] = rebuilt[b] || tag[v];
    }
    /* (the tags, before the editor's own use of f->scratch) */
    vir::Editor ed(f);
    uint32_t parameters = f->blocks[counter->header].parameter_count;
    uint32_t pre_t = vir::block_terminator(f, counter->pre);
    uint32_t init = f->extra[f->insns[pre_t].c + counter->index];
    uint32_t bound = 0; /* N * S, when N is no constant */

    /* the preheader: each offset's first value */
    {
        uint32_t first = f->blocks[counter->pre].first;

        ed.block_restart(counter->pre);
        for (uint32_t v = first; v < pre_t; v++)
            ed.copy(v);
        uint64_t kc = 0;
        bool known = ind_constant(f, init, &kc);
        uint32_t wide = init;

        uint16_t extension = 2;
        if (counter->sign)
            extension = 6;
        if (counter->narrow && !known)
            wide = ed.insert(vir::Insn{.op = vir::Op::Ext,
                                       .type = vir::Type::I64,
                                       .flags = extension,
                                       .a = init},
                             pre_t);
        if (counter->narrow)
            kc &= 0xffffffffu;
        if (counter->narrow && counter->sign)
            kc = static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int32_t>(kc)));
        for (uint32_t s = 0; s < counter->scale_count; s++) {
            if (known) {
                initial[s] =
                    ind_constant_insert(ed, kc * counter->scale[s], pre_t);
            } else if (counter->scale[s] == 1) {
                initial[s] = wide;
            } else {
                initial[s] =
                    ed.insert(vir::Insn{.op = vir::Op::Mul,
                                        .type = vir::Type::I64,
                                        .a = wide,
                                        .b = ind_constant_insert(
                                            ed, counter->scale[s], pre_t)},
                              pre_t);
            }
        }
        if (counter->drop && counter->bound_value) {
            bound = ed.insert(vir::Insn{.op = vir::Op::Ext,
                                        .type = vir::Type::I64,
                                        .flags = extension,
                                        .a = counter->bound_value},
                              pre_t);
            if (counter->scale[0] != 1)
                bound = ed.insert(vir::Insn{.op = vir::Op::Mul,
                                            .type = vir::Type::I64,
                                            .a = bound,
                                            .b = ind_constant_insert(
                                                ed, counter->scale[0], pre_t)},
                                  pre_t);
        }
        ind_branch_rebuild(ed, f, counter, pre_t, parameters, initial.data());
    }
    /* the loop's blocks: the header's new parameters first (its block may also be the latch) */
    for (uint32_t b = 0; b < nb; b++) {
        if (!rebuilt[b] || b == counter->pre)
            continue;
        uint32_t t = vir::block_terminator(f, b), first = f->blocks[b].first,
                 body = first + f->blocks[b].parameter_count;

        ed.block_restart(b);
        for (uint32_t v = first; v < body; v++)
            if (!(b == counter->header && tag[v] == IND_DROP))
                ed.copy(v);
        if (b == counter->header)
            for (uint32_t s = 0; s < counter->scale_count; s++)
                offset[s] = ed.insert(
                    vir::Insn{.op = vir::Op::Bparam, .type = vir::Type::I64},
                    first);
        if (counter->body && b == counter->body)
            ed.replace(counter->value,
                       ed.insert(vir::Insn{.op = vir::Op::Trunc,
                                           .type = vir::Type::I32,
                                           .a = offset[0]},
                                 first));
        for (uint32_t v = body; v < t; v++) {
            if (tag[v] == IND_DROP)
                continue;
            if (tag[v] == IND_COMPARE) {
                const vir::Insn *cmp = &f->insns[v];
                uint32_t n = bound;
                if (!n)
                    n = ind_constant_insert(
                        ed, counter->bound * counter->scale[0], v);

                ed.replace(v, ed.insert(vir::Insn{.op = vir::Op::Icmp,
                                                  .type = vir::Type::I32,
                                                  .flags = cmp->flags,
                                                  .a = offset[0],
                                                  .b = n},
                                        v));
                continue;
            }
            if (!tag[v])
                ed.copy(v);
        }
        if (b == counter->latch) {
            for (uint32_t s = 0; s < counter->scale_count; s++)
                stepped[s] = ed.insert(
                    vir::Insn{.op = vir::Op::Add,
                              .type = vir::Type::I64,
                              .a = offset[s],
                              .b = ind_constant_insert(
                                  ed, counter->step * counter->scale[s], t)},
                    t);
            ind_branch_rebuild(ed, f, counter, t, parameters, stepped.data());
        } else {
            ed.copy(t);
        }
    }
    /* the scaled values read the offsets (after the copies, which map their originals too) */
    for (uint32_t v = 0; v < values; v++)
        if (tag[v] && tag[v] <= IND_SCALES)
            ed.replace(v, offset[tag[v] - 1]);
    ctx->changes += ed.changes;
    return ed.finish();
}

/* the first counter of a loop to make, into *C */
bool ind_find(vir::Function *f, Counter *counter)
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    ind_readers_find(f);
    for (uint32_t h = 1; h < f->block_count; h++) {
        const vir::Block *hb = &f->blocks[h];

        if (hb->predecessor_count != 2 || !hb->parameter_count ||
            hb->parameter_count > IND_PARAMETERS ||
            (hb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            continue;
        uint32_t p0 = f->extra[hb->predecessor_first],
                 p1 = f->extra[hb->predecessor_first + 1], pre = 0, latch = 0;

        if (ind_dominates(f, h, p0) && !ind_dominates(f, h, p1)) {
            latch = p0;
            pre = p1;
        } else if (ind_dominates(f, h, p1) && !ind_dominates(f, h, p0)) {
            latch = p1;
            pre = p0;
        } else {
            continue;
        }
        uint32_t tp = vir::block_terminator(f, pre),
                 tl = vir::block_terminator(f, latch);

        if (!tp || !tl || f->insns[tp].op != vir::Op::Br ||
            f->insns[tl].op != vir::Op::Br ||
            (f->blocks[pre].flags & vir::VirBlockFlagLpad))
            continue;
        for (uint32_t j = 0; j < hb->parameter_count; j++)
            if (ind_counter(f, h, pre, latch, j, counter))
                return true;
    }
    return false;
}

} // namespace

bool induction_offsets_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t e = 0; e < IND_EDITS; e++) {
        Counter counter;

        if (!ind_find(f, &counter))
            break;
        changed = true;
        if (!ind_apply(f, ctx, &counter))
            return true;
    }
    if (changed)
        vir::dead_values_remove(f);
    return changed;
}

} // namespace vir
