/*
 * unroll (doc/PLAN-vir-passes.md P6, the port of codegen/vir/unroll.cpp): full unrolling of a
 * small loop that runs a constant number of times (acc[k] over four vectors, a copy of a short
 * array).  The counter is a constant in each copy, so the simplifier after it folds the
 * addresses.
 *
 * Only a straight-line loop: a header that branches on counter <cc> constant, a chain of blocks
 * joined by br back to it, no calls.  Its test may also be that of a loop over an array, a pointer
 * against its end (`for (int x : a)`), as in the next form.  A block of the chain may leave the loop early (brif to a
 * block of its own, a search's hit: for (i = 0; i < 3; i++) if (k[i] == key) return ...): each
 * copy then ends a block there, and the exit block takes the loop's values it reads as
 * parameters, through an edge block per copy (rule C4).
 *
 * Or a loop that tests at its end (do ... while), of the same straight line without early exits:
 * a chain of blocks whose last one's brif goes back to the header.  Its test compares two values
 * that move by a constant a round from one value or from constants, so a pointer against its end
 * counts too, whatever the pointer is:
 *
 *     end = p + 64;  do { *p = ...; p += 16; } while (p != end);       (four rounds)
 *
 * (Skia's pipeline stages on N slots; one round is the body in place.)
 *
 * On VIR the header's exit may be an edge block in front of the exit (the exit has parameters):
 * the exit is then the block behind it, and the loop's last copy passes its arguments.
 *
 * With -fvectorize a scalar loop of more than eight rounds is left to the vectorizer, which runs
 * later; `unroll-left`, behind it, unrolls those it did not take (Shootout/matrix: a row of ten
 * times a column).
 *
 * The copies go at the end of the entry block, rebuilt on the editing layer; what the loop
 * defined is its last copy's value after it; the loop's blocks are no longer reached.  After an
 * edit the function is made canonical and the search starts again from its end
 * (the pre-IR went on with the blocks before: an outer loop whose inner one is gone may then
 * qualify).  One edit unrolls all the loops found that share no block, but a loop with early exits
 * is alone in its: that edits the blocks it leaves to.
 */
#include <array>
#include "../float-constants.h"
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::unrolling
{

namespace
{

constexpr uint32_t UNROLL_TRIPS = 16;
/* with the vectorizer, which runs later: a longer loop of scalars is its */
constexpr uint32_t UNROLL_SCALAR_TRIPS_VECTORIZING = 8;
/* instructions after unrolling, before they fold, of a loop that the vectorizer left */
constexpr uint32_t UNROLL_LEFT_SIZE = 256;
/* a local array of at most this many bytes, indexed by the counter, is unrolled whatever the
   vectorizer would do: its elements then have constant addresses, and promote-again makes them
   values */
constexpr uint64_t UNROLL_SMALL_SLOT = 128;
constexpr uint32_t UNROLL_SIZE = 640; /* instructions after unrolling */
constexpr uint32_t UNROLL_BLOCKS = 32;
constexpr uint32_t UNROLL_PARAMETERS = 24;
constexpr uint32_t UNROLL_EXIT_VALUES =
    16; /* the loop's values an early exit reads */
constexpr uint32_t NONE = VIR_BLOCK_NONE;

/* the loops without early exits that one edit unrolls, at most */
constexpr uint32_t UNROLL_BATCH = 64;

/* what is kept of a loop until its batch is unrolled */
struct LoopShape {
    uint32_t header, entry, exit;
    uint32_t
        exit_edge; /* the edge block from the header to the exit, NONE if none */
    uint32_t entry_index, latch_index; /* in the header's predecessors */
    std::array<uint32_t, UNROLL_BLOCKS> block; /* the header, then the chain */
    uint32_t block_count;
    uint32_t parameter_count; /* the header's parameters */
    uint32_t
        counter; /* the counter's parameter index, NONE: it has no constant start */
    bool
        over_small_slot; /* the pointer it counts by walks a small local array */
    int64_t first, step;
    unsigned
        narrow; /* the counter's sum is extended again from this many bits (0: none) */
    bool narrow_signed;
    uint32_t trips, size;
    bool tests_at_end; /* bottom_find's */
    bool vectorizing;  /* -fvectorize */
    bool vectorized;   /* ... and the vectorizer has run (unroll-left) */
    bool has_vector;   /* the loop computes with vectors already */
    /* per block of the chain: the block its brif leaves the loop to (0: none, a br) */
    std::array<uint32_t, UNROLL_BLOCKS> side_exit;
    uint32_t side_exit_count;
};

struct Loop : LoopShape {
    /* (a header parameter or an instruction of the chain each: the size bounds the latter) */
    std::array<uint32_t, UNROLL_SIZE + UNROLL_PARAMETERS> from, to;
    uint32_t mapped;
    /* per early exit, in the chain's order: the loop's values its region reads */
    std::array<std::array<uint32_t, UNROLL_EXIT_VALUES>, UNROLL_BLOCKS>
        exit_value;
    std::array<uint32_t, UNROLL_BLOCKS> exit_value_count;
    /* per early exit: its block and the blocks only it reaches */
    std::array<std::array<uint32_t, UNROLL_BLOCKS>, UNROLL_BLOCKS> exit_region;
    std::array<uint32_t, UNROLL_BLOCKS> exit_region_count;
};

/* the counter after one more trip: the step added, kept in its type, then in its narrow width */
int64_t counter_advance(const Loop *loop, vir::Type type, int64_t v)
{
    v = static_cast<int64_t>(static_cast<uint64_t>(v) +
                             static_cast<uint64_t>(loop->step));
    if (type == vir::Type::I32)
        v = static_cast<int32_t>(v);
    if (loop->narrow && loop->narrow_signed)
        return static_cast<int64_t>(
            static_cast<int32_t>(static_cast<uint32_t>(v)
                                 << (32 - loop->narrow)) >>
            (32 - loop->narrow));
    if (loop->narrow)
        return static_cast<int64_t>(static_cast<uint32_t>(v) &
                                    ((1u << loop->narrow) - 1));
    return v;
}

uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[f->blocks[b].predecessor_first + i];
}

/* the argument br t passes to its target's parameter i */
uint32_t br_argument(const vir::Function *f, uint32_t t, uint32_t i)
{
    return f->extra[f->insns[t].c + i];
}

/* b's non-parameter, non-terminator instructions: [*begin, *end) */
void block_body(const vir::Function *f, uint32_t b, uint32_t *begin,
                uint32_t *end)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t t = vir::block_terminator(f, b);

    *begin = k->first + k->parameter_count;
    *end = k->first + k->insn_count;
    if (t)
        *end = t;
}

uint32_t block_of(const vir::Function *f, uint32_t v)
{
    if (v < f->constant_count)
        return NONE;
    uint32_t lo = 0, hi = f->block_count;

    while (lo < hi) { /* the last block that starts at or before v */
        uint32_t m = lo + (hi - lo) / 2;

        if (f->blocks[m].first <= v)
            lo = m + 1;
        else
            hi = m;
    }
    return lo - 1;
}

bool copyable(const vir::Insn *in)
{
    if (vir::opcode_info(in->op).effects & (vir::VirEffectC | vir::VirEffectT))
        return false;
    switch (in->op) {
    case vir::Op::Call:
    case vir::Op::Asm:
    case vir::Op::VaStart:
    case vir::Op::VaArg:
    case vir::Op::Aload:
    case vir::Op::Astore:
    case vir::Op::Axchg:
    case vir::Op::Axadd:
    case vir::Op::Acas:
    case vir::Op::Afence:
    case vir::Op::Barrier:
    case vir::Op::Labeladdr:
    case vir::Op::Setjmp:
    case vir::Op::Alloca:
    case vir::Op::Stacksave:
    case vir::Op::Stackrestore:
        return false;
    case vir::Op::Load:
    case vir::Op::Store:
        return !(in->flags & vir::VirInsnFlagVol);
    default:
        return true;
    }
}

/* the instructions a copy of L's blocks has; false when one cannot be copied */
bool unroll_count(const vir::Function *f, Loop *loop)
{
    loop->size = 0;
    loop->has_vector = false;
    for (uint32_t i = 0; i < loop->block_count; i++) {
        uint32_t begin = 0, end = 0;

        block_body(f, loop->block[i], &begin, &end);
        for (uint32_t q = begin; q < end; q++) {
            if (!copyable(&f->insns[q]))
                return false;
            loop->has_vector |= vir::type_is_vector(f->insns[q].type);
            loop->size++;
        }
    }
    return true;
}

/* whether x can be an early exit's block: reached from the chain alone, no parameters */
bool exit_block(const vir::Function *f, const Loop *loop, uint32_t x)
{
    const vir::Block *k = &f->blocks[x];

    return x != loop->header && x != loop->exit && x != loop->exit_edge &&
           k->predecessor_count == 1 && !(k->flags & vir::VirBlockFlagLpad) &&
           vir::block_terminator(f, x) && !k->parameter_count;
}

/* whether the chain from block b (its index in L->block: at) leads back to the header */
bool chain_from(const vir::Function *f, Loop *loop, uint32_t b, uint32_t at)
{
    loop->block_count = at;
    if (b == loop->header)
        return at > 1;
    const vir::Block *k = &f->blocks[b];
    uint32_t t = vir::block_terminator(f, b);

    if (at == UNROLL_BLOCKS || b == loop->exit || b == loop->exit_edge ||
        k->predecessor_count != 1 || !t || (k->flags & vir::VirBlockFlagLpad) ||
        k->parameter_count)
        return false;
    for (uint32_t i = 0; i < at; i++)
        if (loop->block[i] == b)
            return false;
    loop->block[at] = b;
    const vir::Insn *in = &f->insns[t];
    if (in->op == vir::Op::Br) {
        loop->side_exit[at] = 0;
        return chain_from(f, loop, in->a, at + 1);
    }
    if (in->op != vir::Op::Brif || in->b == in->c)
        return false;
    /* one successor leaves the loop, the other goes on */
    for (int side = 0; side < 2; side++) {
        uint32_t out = in->b, on = in->c;

        if (side)
            out = in->c, on = in->b;
        if (!exit_block(f, loop, out))
            continue;
        loop->side_exit[at] = out;
        if (chain_from(f, loop, on, at + 1))
            return true;
    }
    return false;
}

/* whether the block after the header's branch starts a chain back to the header */
bool chain(const vir::Function *f, Loop *loop, uint32_t b)
{
    loop->block[0] = loop->header;
    loop->side_exit[0] = 0;
    if (!chain_from(f, loop, b, 1))
        return false;
    loop->side_exit_count = 0;
    for (uint32_t i = 1; i < loop->block_count; i++)
        if (loop->side_exit[i])
            loop->side_exit_count++;
    return true;
}

bool in_loop(const vir::Function *f, const Loop *loop, uint32_t v)
{
    uint32_t b = block_of(f, v);

    for (uint32_t i = 0; i < loop->block_count; i++)
        if (loop->block[i] == b)
            return true;
    return false;
}

/* the blocks only from reaches, from included: their single-predecessor successors, at most
   UNROLL_BLOCKS of them */
uint32_t region(vir::Function *f, const Loop *loop, uint32_t from,
                uint32_t *blocks)
{
    uint32_t count = 0;

    blocks[count++] = from;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t t = vir::block_terminator(f, blocks[i]);
        vir::OperandIterator it;

        if (!t)
            continue;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        for (uint32_t *s = nullptr;
             count < UNROLL_BLOCKS && (s = vir::operand_iterator_next(&it));) {
            bool seen = *s == loop->header;

            for (uint32_t j = 0; j < count; j++)
                seen |= blocks[j] == *s;
            if (!seen && f->blocks[*s].predecessor_count == 1)
                blocks[count++] = *s;
        }
    }
    return count;
}

/* a read of loop value v in a block outside the loop: an early exit's region (index exit_of)
   records it; elsewhere only the header's values after the header's exit; false if not */
bool exit_read(vir::Function *f, Loop *loop, uint32_t v, uint32_t exit_of,
               bool after_exit)
{
    if (!in_loop(f, loop, v))
        return true;
    if (!exit_of)
        return after_exit && block_of(f, v) == loop->header;
    uint32_t n = loop->exit_value_count[exit_of];

    for (uint32_t j = 0; j < n; j++)
        if (loop->exit_value[exit_of][j] == v)
            return true;
    if (n == UNROLL_EXIT_VALUES)
        return false;
    loop->exit_value[exit_of][n] = v;
    loop->exit_value_count[exit_of] = n + 1;
    return true;
}

/* the values block b reads: its instructions', a terminator's but a br's, and the arguments
   its predecessors' brs pass it (the pre-IR's parameter operands) */
bool block_reads_check(vir::Function *f, Loop *loop, uint32_t b,
                       uint32_t exit_of, bool after_exit)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t begin = 0, end = 0, t = vir::block_terminator(f, b);
    vir::OperandIterator it;

    for (uint32_t j = 0; k->parameter_count && j < k->predecessor_count; j++) {
        uint32_t pt = vir::block_terminator(f, predecessor(f, b, j));

        if (!pt || f->insns[pt].op != vir::Op::Br)
            continue;
        for (uint32_t i = 0; i < k->parameter_count; i++)
            if (!exit_read(f, loop, br_argument(f, pt, i), exit_of, after_exit))
                return false;
    }
    block_body(f, b, &begin, &end);
    for (uint32_t x = begin; x < end; x++) {
        vir::operand_iterator_init(&it, f, &f->insns[x], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            if (!exit_read(f, loop, *o, exit_of, after_exit))
                return false;
    }
    if (t && f->insns[t].op != vir::Op::Br) {
        vir::operand_iterator_init(&it, f, &f->insns[t], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            if (!exit_read(f, loop, *o, exit_of, after_exit))
                return false;
    }
    return true;
}

/* with early exits, the copies no longer all reach the code after the loop: the loop's values
   may be read in an early exit's region (made its block's parameters) and after the header's
   exit (the last copy's), and nowhere else; false when they are */
bool exit_uses(vir::Function *f, Loop *loop)
{
    std::array<uint32_t, UNROLL_BLOCKS> after;
    uint32_t after_count = region(f, loop, loop->exit, after.data());

    if (f->blocks[loop->exit].predecessor_count != 1)
        after_count = 0; /* (the exit is reached otherwise too) */
    for (uint32_t i = 0; i < loop->block_count; i++) {
        loop->exit_value_count[i] = 0;
        loop->exit_region_count[i] = 0;
        if (loop->side_exit[i])
            loop->exit_region_count[i] = region(f, loop, loop->side_exit[i],
                                                loop->exit_region[i].data());
    }
    if (!vir::dominators_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t exit_of = 0;
        bool after_exit = false;

        /* the loop's values are read only where the header dominates, or in a
           block that its blocks pass arguments to: the rest of the function
           (most of it, in a big one) is not looked at */
        if (!vir::block_dominates(f, loop->header, b)) {
            bool fed = false;

            for (uint32_t j = 0; !fed && j < f->blocks[b].predecessor_count;
                 j++)
                fed =
                    vir::block_dominates(f, loop->header, predecessor(f, b, j));
            if (!fed)
                continue;
        }

        for (uint32_t i = 0; i < loop->block_count; i++) {
            if (loop->block[i] == b)
                exit_of = NONE;
            for (uint32_t j = 0; j < loop->exit_region_count[i]; j++)
                if (loop->exit_region[i][j] == b && exit_of != NONE)
                    exit_of = i;
        }
        if (exit_of == NONE || b == loop->exit_edge)
            continue; /* (in the loop) */
        for (uint32_t j = 0; j < after_count; j++)
            after_exit |= after[j] == b;
        if (!block_reads_check(f, loop, b, exit_of, after_exit))
            return false;
    }
    return true;
}

bool integer_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

    if (in->op != vir::Op::Iconst)
        return false;
    if (in->type == vir::Type::I32)
        *k = static_cast<int32_t>(in->b);
    else
        *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                                  static_cast<uint64_t>(in->c) << 32);
    return true;
}

/* v of constants alone, as arithmetic not folded yet: `1 * sizeof(int)`, extended */
bool constant_of(const vir::Function *f, uint32_t v, int64_t *k, int depth = 4)
{
    if (integer_constant(f, v, k))
        return true;
    const vir::Insn &in = f->insns[v];
    int64_t a = 0, b = 0;
    if (!depth || in.type != vir::Type::I64)
        return false;
    if (in.op == vir::Op::Ext) {
        const bool is_word = VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2;
        if (!is_word || !integer_constant(f, in.a, &a))
            return false;
        if (in.flags & vir::VirInsnFlagMs)
            *k = static_cast<int32_t>(a);
        else
            *k = static_cast<uint32_t>(a);
        return true;
    }
    if (in.op == vir::Op::Neg) {
        if (!constant_of(f, in.a, &b, depth - 1))
            return false;
        *k = static_cast<int64_t>(0 - static_cast<uint64_t>(b));
        return true;
    }
    if (in.op != vir::Op::Mul || !constant_of(f, in.a, &a, depth - 1) ||
        !constant_of(f, in.b, &b, depth - 1))
        return false;
    *k = static_cast<int64_t>(static_cast<uint64_t>(a) *
                              static_cast<uint64_t>(b));
    return true;
}

/* v behind the pairs that give a value back, trunc(ext(x)) of x's type: a
   counter that was a slot (promote's values, before the simplifier) */
uint32_t same_value(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Trunc) {
        const vir::Insn &wide = f->insns[f->insns[v].a];
        /* (an extension of fewer bits than trunc keeps changes x) */
        if (wide.op != vir::Op::Ext ||
            f->insns[wide.a].type != f->insns[v].type ||
            (8u << VIR_INSN_FLAG_WIDTH_LOG2(wide.flags)) < 32)
            break;
        v = wide.a;
    }
    return v;
}

/* the loop's counter and trip count from the header's branch; false when not constant */
bool unroll_trips(const vir::Function *f, Loop *loop, bool continues_when_true)
{
    const vir::Insn *branch = &f->insns[vir::block_terminator(f, loop->header)];
    uint32_t test = branch->a;
    vir::Insn compare = f->insns[test];
    int64_t bound = 0;

    if (compare.op != vir::Op::Icmp || block_of(f, test) != loop->header ||
        !integer_constant(f, compare.b, &bound))
        return false;
    const vir::Block *h = &f->blocks[loop->header];
    uint32_t entry = vir::block_terminator(f, loop->entry),
             latch = vir::block_terminator(
                 f, predecessor(f, loop->header, loop->latch_index));

    for (uint32_t i = 0; i < loop->parameter_count; i++) {
        uint32_t p = h->first + i;

        if (p != same_value(f, compare.a))
            continue;
        uint32_t first = br_argument(f, entry, i),
                 next = br_argument(f, latch, i);
        vir::Insn add = f->insns[next];
        /* a counter of a narrow type: the sum is extended again from its width (a char) */
        loop->narrow = 0;
        loop->narrow_signed = false;

        if (add.op == vir::Op::Ext && add.type == vir::Type::I32 &&
            VIR_INSN_FLAG_WIDTH_LOG2(add.flags) < 2 &&
            f->insns[add.a].op == vir::Op::Add) {
            loop->narrow = 8u << VIR_INSN_FLAG_WIDTH_LOG2(add.flags);
            loop->narrow_signed = (add.flags & vir::VirInsnFlagMs) != 0;
            add = f->insns[add.a];
        }
        if (add.op != vir::Op::Add || same_value(f, add.a) != p ||
            !integer_constant(f, add.b, &loop->step) ||
            !integer_constant(f, first, &loop->first))
            return false;
        vir::Type type = f->insns[p].type;

        if (type != vir::Type::I32 && type != vir::Type::I64)
            return false;
        loop->counter = i;
        loop->over_small_slot = false;
        int64_t v = loop->first;
        for (loop->trips = 0; loop->trips <= UNROLL_TRIPS; loop->trips++) {
            if (compare_constants(compare.flags & 15, type, v, bound) !=
                continues_when_true)
                return true;
            v = counter_advance(loop, type, v);
        }
        return false;
    }
    return false;
}

/* what a moving value is counted from */
enum class RootKind : uint8_t { None, Value, Slot, Symbol };

/* a value in round k: root (none: a constant) + offset + k * step, in 64 bits */
struct Moving {
    RootKind kind;
    uint32_t root; /* the value, the slot or the symbol */
    uint64_t offset, step;
};

/* v without the constants added to it, which *offset gets */
uint32_t without_constants(const vir::Function *f, uint32_t v, uint64_t *offset)
{
    int64_t k = 0;

    while (
        (f->insns[v].op == vir::Op::Add || f->insns[v].op == vir::Op::Ptradd) &&
        constant_of(f, f->insns[v].b, &k)) {
        *offset += static_cast<uint64_t>(k);
        v = f->insns[v].a;
    }
    return v;
}

/* how v moves from round to round; false when it is not by a constant from outside */
bool moving(const vir::Function *f, const Loop *loop, uint32_t v, Moving *out)
{
    *out = {};
    v = without_constants(f, v, &out->offset);
    const uint32_t first = f->blocks[loop->header].first;
    if (v >= first && v < first + loop->parameter_count) {
        const uint32_t latch = vir::block_terminator(
            f, predecessor(f, loop->header, loop->latch_index));
        if (without_constants(f, br_argument(f, latch, v - first),
                              &out->step) != v)
            return false;
        const uint32_t entry = vir::block_terminator(f, loop->entry);
        v = without_constants(f, br_argument(f, entry, v - first),
                              &out->offset);
    }
    int64_t k = 0;
    if (integer_constant(f, v, &k)) {
        out->offset += static_cast<uint64_t>(k);
        return true;
    }
    const vir::Insn &in = f->insns[v];
    out->kind = RootKind::Value;
    out->root = v;
    if (in.op != vir::Op::Slotaddr && in.op != vir::Op::Symaddr)
        return !in_loop(f, loop, v);
    /* (the addresses of one object are different constants) */
    out->kind = RootKind::Symbol;
    if (in.op == vir::Op::Slotaddr)
        out->kind = RootKind::Slot;
    out->root = in.a;
    out->offset += static_cast<uint64_t>(in.b) | static_cast<uint64_t>(in.c)
                                                     << 32;
    return true;
}

/* the rounds of a loop whose test compares two moving values, first_trips of them in front of
   the first test; false when not constant */
bool moving_trips(const vir::Function *f, Loop *loop, uint32_t test,
                  bool continues_when_true, uint32_t first_trips)
{
    const vir::Insn compare = f->insns[test];
    Moving a = {}, b = {};

    if (compare.op != vir::Op::Icmp || !moving(f, loop, compare.a, &a) ||
        !moving(f, loop, compare.b, &b) || a.kind != b.kind || a.root != b.root)
        return false;
    const uint32_t cc = compare.flags & 15;
    /* (which of two is less depends on where the root is, whether they are equal does not) */
    if (a.kind != RootKind::None && cc > 1)
        return false;
    vir::Type type = f->insns[compare.a].type;
    if (type != vir::Type::I32)
        type = vir::Type::I64;
    if (type == vir::Type::I32 && cc > 1)
        return false; /* (the sums wrap at 32 bits) */
    loop->counter = NONE;
    loop->first = loop->step = 0; /* (what the counter would be) */
    loop->narrow = 0;
    loop->over_small_slot =
        a.kind == RootKind::Slot && f->slot[a.root].size <= UNROLL_SMALL_SLOT;
    if (a.kind != RootKind::None) {
        a.offset -= b.offset, a.step -= b.step;
        b = {};
    }
    for (loop->trips = first_trips; loop->trips <= UNROLL_TRIPS;
         loop->trips++) {
        if (compare_constants(cc, type, static_cast<int64_t>(a.offset),
                              static_cast<int64_t>(b.offset)) !=
            continues_when_true)
            return true;
        a.offset += a.step, b.offset += b.step;
    }
    return false;
}

/* the rounds of a loop that counts in floating point from a constant to a constant
   (`for (x = 1.0; x < 3.0; x = x + 1.0)`), by counting as it would; first_trips as moving_trips'.
   The test reads the counter or, at the loop's end, its next value */
bool float_trips(const vir::Function *f, Loop *loop, uint32_t test,
                 bool continues_when_true, uint32_t first_trips)
{
    const vir::Insn compare = f->insns[test];
    const uint32_t first = f->blocks[loop->header].first;
    double bound = 0, step = 0, value = 0;

    if (compare.op != vir::Op::Fcmp || compare.type != vir::Type::I32 ||
        (f->flags & vir::VirFunctionFlagFenv) ||
        !vir::float_constant(f, compare.b, &bound))
        return false;
    uint32_t counter = compare.a;
    if (first_trips) {
        if (f->insns[counter].op != vir::Op::Fadd)
            return false;
        counter = f->insns[counter].a;
    }
    if (counter < first || counter >= first + loop->parameter_count)
        return false;
    const uint32_t latch = vir::block_terminator(
                       f, predecessor(f, loop->header, loop->latch_index)),
                   entry = vir::block_terminator(f, loop->entry);
    const uint32_t next = br_argument(f, latch, counter - first);
    const vir::Insn &sum = f->insns[next];
    if (sum.op != vir::Op::Fadd || sum.a != counter ||
        (first_trips && next != compare.a) ||
        !vir::float_constant(f, sum.b, &step) ||
        !vir::float_constant(f, br_argument(f, entry, counter - first), &value))
        return false;
    loop->counter = NONE;
    loop->first = loop->step = 0;
    loop->narrow = 0;
    loop->over_small_slot = false;
    for (loop->trips = 0; loop->trips <= UNROLL_TRIPS; loop->trips++) {
        if (loop->trips >= first_trips &&
            vir::float_compare(compare.flags & 15, value, bound) !=
                continues_when_true)
            return true;
        value += step;
        if (sum.type == vir::Type::F32)
            value = static_cast<float>(value);
    }
    return false;
}

/* b is an edge's own block from a brif (or switch): a br alone, one predecessor that does not
   end in br */
bool edge_block_from_branch(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1 ||
        f->insns[k->first].op != vir::Op::Br)
        return false;
    uint32_t t = vir::block_terminator(f, predecessor(f, b, 0));
    return t && f->insns[t].op != vir::Op::Br;
}

/* whether the loop loads or stores a small slot at an offset that is not constant */
bool indexes_small_slot(const vir::Function *f, const Loop *loop)
{
    if (loop->over_small_slot)
        return true;
    for (uint32_t n = 0; n < loop->block_count; n++) {
        const vir::Block *k = &f->blocks[loop->block[n]];

        for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
            const vir::Insn *in = &f->insns[v];

            if ((in->op != vir::Op::Load && in->op != vir::Op::Store) ||
                in->a < f->constant_count ||
                f->insns[in->a].op != vir::Op::Ptradd)
                continue;
            uint32_t slot = 0;
            int64_t offset = 0;

            if (vir::alias::slot_address(f, f->insns[in->a].a, &slot,
                                         &offset) &&
                f->slot[slot].size <= UNROLL_SMALL_SLOT)
                return true;
        }
    }
    return false;
}

/* whether a loop of these rounds is this row's to unroll, or the vectorizer's */
bool trips_fit(const vir::Function *f, const Loop *loop)
{
    if (loop->vectorized)
        return !loop->has_vector &&
               loop->size * (loop->trips + 1) <= UNROLL_LEFT_SIZE;
    return !loop->vectorizing || loop->has_vector ||
           loop->trips <= UNROLL_SCALAR_TRIPS_VECTORIZING ||
           indexes_small_slot(f, loop);
}

bool unroll_find(vir::Function *f, Loop *loop, uint32_t h)
{
    const vir::Block *k = &f->blocks[h];
    uint32_t t = vir::block_terminator(f, h);

    if (k->predecessor_count != 2 || !t || (k->flags & vir::VirBlockFlagLpad) ||
        f->insns[t].op != vir::Op::Brif ||
        k->parameter_count > UNROLL_PARAMETERS)
        return false;
    loop->header = h;
    loop->parameter_count = k->parameter_count;
    for (int side = 0; side < 2; side++) {
        uint32_t body = f->insns[t].b, out = f->insns[t].c;

        if (side)
            body = f->insns[t].c, out = f->insns[t].b;
        loop->exit = out, loop->exit_edge = NONE;
        if (edge_block_from_branch(f, out) && predecessor(f, out, 0) == h)
            loop->exit_edge = out,
            loop->exit = f->insns[f->blocks[out].first].a;
        if (loop->exit_edge != NONE &&
            f->blocks[loop->exit].parameter_count > UNROLL_PARAMETERS)
            continue; /* (the exit's arguments are kept in an array of that many) */
        if (loop->exit == h || !chain(f, loop, body))
            continue;
        uint32_t latch = loop->block[loop->block_count - 1];

        if (predecessor(f, h, 0) == latch)
            loop->latch_index = 0;
        else if (predecessor(f, h, 1) == latch)
            loop->latch_index = 1;
        else
            return false;
        loop->entry_index = 1 - loop->latch_index;
        loop->entry = predecessor(f, h, loop->entry_index);
        uint32_t et = vir::block_terminator(f, loop->entry);

        if (loop->entry == latch || !et || f->insns[et].op != vir::Op::Br)
            return false;
        /* (the reads after early exits, the dearest test, last) */
        return (unroll_trips(f, loop, side == 0) ||
                moving_trips(f, loop, f->insns[t].a, side == 0, 0) ||
                float_trips(f, loop, f->insns[t].a, side == 0, 0)) &&
               unroll_count(f, loop) && trips_fit(f, loop) &&
               loop->size * (loop->trips + 1) <= UNROLL_SIZE &&
               (!loop->side_exit_count || exit_uses(f, loop));
    }
    return false;
}

/* the loop of header h that tests at its end: loop->exit is where its last block's brif leaves
   to, loop->exit_edge the block of the edge back */
bool bottom_find(vir::Function *f, Loop *loop, uint32_t h)
{
    const vir::Block *k = &f->blocks[h];

    if (k->predecessor_count != 2 || (k->flags & vir::VirBlockFlagLpad) ||
        !k->parameter_count || k->parameter_count > UNROLL_PARAMETERS)
        return false;
    loop->header = h;
    loop->parameter_count = k->parameter_count;
    loop->side_exit_count = 0;
    loop->block_count = 0;
    uint32_t b = h, t = vir::block_terminator(f, h);
    loop->block[loop->block_count++] = b;
    while (t && f->insns[t].op == vir::Op::Br) {
        b = f->insns[t].a;
        const vir::Block *next = &f->blocks[b];
        if (next->predecessor_count != 1 || next->parameter_count ||
            (next->flags & vir::VirBlockFlagLpad) ||
            loop->block_count == UNROLL_BLOCKS)
            return false;
        loop->block[loop->block_count++] = b;
        t = vir::block_terminator(f, b);
    }
    if (!t || f->insns[t].op != vir::Op::Brif || f->insns[t].b == f->insns[t].c)
        return false;
    uint32_t back = f->insns[t].b;
    loop->exit = f->insns[t].c;
    const bool goes_back = edge_block_from_branch(f, back) &&
                           f->insns[f->blocks[back].first].a == h;
    if (!goes_back) {
        std::swap(back, loop->exit);
        if (!edge_block_from_branch(f, back) ||
            f->insns[f->blocks[back].first].a != h)
            return false;
    }
    loop->exit_edge = back;
    loop->latch_index = 0;
    if (predecessor(f, h, 0) != back)
        loop->latch_index = 1;
    loop->entry_index = 1 - loop->latch_index;
    loop->entry = predecessor(f, h, loop->entry_index);
    const uint32_t entry = vir::block_terminator(f, loop->entry);
    if (loop->entry == back || !entry || f->insns[entry].op != vir::Op::Br)
        return false;
    return (moving_trips(f, loop, f->insns[t].a, goes_back, 1) ||
            float_trips(f, loop, f->insns[t].a, goes_back, 1)) &&
           unroll_count(f, loop) && trips_fit(f, loop) &&
           loop->size * loop->trips <= UNROLL_SIZE;
}

/* v in the copy being made */
uint32_t unroll_value(const Loop *loop, uint32_t v)
{
    for (uint32_t i = 0; i < loop->mapped; i++)
        if (loop->from[i] == v)
            return loop->to[i];
    return v;
}

void unroll_map(Loop *loop, uint32_t from, uint32_t to)
{
    for (uint32_t i = 0; i < loop->mapped; i++)
        if (loop->from[i] == from) {
            loop->to[i] = to;
            return;
        }
    loop->from[loop->mapped] = from;
    loop->to[loop->mapped++] = to;
}

/* b is the loop's or one early exit's own: the copies carry its values */
bool unroll_block_is_own(const Loop *loop, uint32_t b)
{
    bool own = b == loop->exit_edge || b == loop->entry;

    for (uint32_t i = 0; i < loop->block_count; i++) {
        own |= loop->block[i] == b;
        for (uint32_t j = 0; j < loop->exit_region_count[i]; j++)
            own |= loop->exit_region[i][j] == b;
    }
    return own;
}

/* the records in b of a value of the loop become none */
void unroll_records_clear(const vir::Editor *ed, const Loop *loop, uint32_t b)
{
    vir::Function *f = ed->f;
    const vir::Block &k = f->blocks[b];

    for (uint32_t d = 0; d < ed->old_debug_value_count; d++) {
        vir::DebugValue &record = f->debug_values[d];

        if (record.before < k.first ||
            record.before >= k.first + k.insn_count || !record.value)
            continue;
        for (uint32_t i = 0; i < loop->block_count; i++) {
            const vir::Block &m = f->blocks[loop->block[i]];

            if (record.value >= m.first &&
                record.value < m.first + m.insn_count)
                record.value = 0;
        }
    }
}

/* the blocks an early exit reaches past its region (shared with the normal exit, or below such
   a block): a record of a loop value there is none, not the last copy's */
void unroll_shared_records_clear(vir::Editor *ed, const Loop *loop)
{
    vir::Function *f = ed->f;
    uint32_t *reached = vir::context_get()->bs[6],
             *queue = vir::context_get()->bs[7], count = 0;

    memset(reached, 0, static_cast<size_t>(f->block_count) * 4);
    for (uint32_t i = 0; i < loop->block_count; i++)
        for (uint32_t j = 0; j < loop->exit_region_count[i]; j++) {
            reached[loop->exit_region[i][j]] = 1;
            queue[count++] = loop->exit_region[i][j];
        }
    while (count) {
        uint32_t t = vir::block_terminator(f, queue[--count]);
        vir::OperandIterator it;
        uint32_t *s = nullptr;

        if (!t)
            continue;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        while ((s = vir::operand_iterator_next(&it))) {
            if (*s >= f->block_count || reached[*s] ||
                unroll_block_is_own(loop, *s))
                continue;
            reached[*s] = 1;
            queue[count++] = *s;
            unroll_records_clear(ed, loop, *s);
        }
    }
}

/* the debug values (D5b) before the original instructions [from, to) as records of this copy
   (their values through the copy's map) before what is appended next; the originals are the
   first ed->old_debug_value_count, sorted */
void unroll_debug_values(vir::Editor *ed, const Loop *loop, uint32_t from,
                         uint32_t to)
{
    vir::Function *f = ed->f;
    for (uint32_t lo = ed->debug_value_from(from);
         lo < ed->old_debug_value_count && f->debug_values[lo].before < to;
         lo++) {
        vir::DebugValue d = f->debug_values[lo];

        if (d.value)
            ed->debug_value_add(d.variable, unroll_value(loop, d.value));
        else
            vir::debug_value_push(f, vir::DebugValue{.before = f->insn_count,
                                                     .variable = d.variable,
                                                     .value = 0,
                                                     .sequence = 0,
                                                     .constant = d.constant});
    }
}

/* one copy of block b's instructions at the end of the open block, with its debug values */
void unroll_copy(vir::Editor *ed, Loop *loop, uint32_t b)
{
    vir::Function *f = ed->f;
    uint32_t begin = 0, end = 0;

    block_body(f, b, &begin, &end);
    for (uint32_t q = begin; q < end; q++) {
        vir::Insn in = f->insns[q];
        vir::OperandIterator it;

        unroll_debug_values(ed, loop, q, q + 1);
        vir::operand_iterator_init(&it, f, &in, false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = unroll_value(loop, *o);
        unroll_map(loop, q, ed->insert(in, q));
    }
    /* (those before the terminator, which is not copied) */
    unroll_debug_values(ed, loop, end,
                        f->blocks[b].first + f->blocks[b].insn_count);
}

/* a br to target with the arguments args[0..n) */
vir::Insn br_make(vir::Function *f, uint32_t target, const uint32_t *args,
                  uint32_t n)
{
    uint32_t c = 0;

    if (n)
        c = vir::extra_add(f, args, n);
    return vir::Insn{
        .op = vir::Op::Br, .type = vir::Type::Void, .a = target, .c = c};
}

struct Copies {
    std::array<std::array<uint32_t, UNROLL_EXIT_VALUES>, UNROLL_BLOCKS>
        parameter; /* per early exit: its new parameters, in the rebuilt block */
};

/* the open block ends in the chain block i's brif: its early exit (through an edge block that
   passes this copy's values, when the exit takes any) or on to a new block, which is open
   after */
void unroll_side_exit(vir::Editor *ed, Loop *loop, uint32_t i)
{
    vir::Function *f = ed->f;
    vir::Insn branch = f->insns[vir::block_terminator(f, loop->block[i])];
    uint32_t x = loop->side_exit[i], n = loop->exit_value_count[i];
    uint32_t edge = NONE, on = f->block_count;

    if (n)
        edge = on++;
    branch.a = unroll_value(loop, branch.a);
    uint32_t taken = x;
    if (n)
        taken = edge;
    if (branch.b == x)
        branch.b = taken, branch.c = on;
    else
        branch.c = taken, branch.b = on;
    ed->insert(branch, vir::block_terminator(f, loop->block[i]));
    if (n) {
        std::array<uint32_t, UNROLL_EXIT_VALUES> args;

        for (uint32_t j = 0; j < n; j++)
            args[j] = unroll_value(loop, loop->exit_value[i][j]);
        ed->block_add(0);
        ed->insert(br_make(f, x, args.data(), n), branch.a);
    }
    ed->block_add(0);
}

/* the loop unrolled into its entry block on the editing layer */
void unroll_apply(vir::Editor &ed, Loop *loop)
{
    vir::Function *f = ed.f;
    const vir::Block *h = &f->blocks[loop->header];
    std::array<uint32_t, UNROLL_PARAMETERS> value{}, next{};
    vir::Type type = vir::Type::Void;
    if (loop->counter != NONE)
        type = f->insns[h->first + loop->counter].type;
    int64_t counter = loop->first;
    uint32_t entry_br = vir::block_terminator(f, loop->entry);
    uint32_t latch_br = vir::block_terminator(
        f, predecessor(f, loop->header, loop->latch_index));
    uint32_t header_first = h->first;
    uint32_t entry_first = f->blocks[loop->entry].first;

    loop->mapped = 0;
    for (uint32_t i = 0; i < loop->parameter_count; i++)
        value[i] = br_argument(f, entry_br, i);
    ed.block_restart(loop->entry);
    for (uint32_t q = entry_first; q < entry_br; q++)
        ed.copy(q);
    /* the trips, then the header once more for the test that leaves */
    for (uint32_t trip = 0; trip <= loop->trips; trip++) {
        auto u = static_cast<uint64_t>(counter);
        uint32_t hi = 0;

        if (type != vir::Type::I32)
            hi = static_cast<uint32_t>(u >> 32);
        if (loop->counter != NONE)
            value[loop->counter] =
                ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                    .type = type,
                                    .b = static_cast<uint32_t>(u),
                                    .c = hi},
                          header_first);
        for (uint32_t i = 0; i < loop->parameter_count; i++)
            unroll_map(loop, header_first + i, value[i]);
        uint32_t blocks = loop->block_count;

        if (trip == loop->trips)
            blocks = 1;
        for (uint32_t i = 0; i < blocks; i++) {
            unroll_copy(&ed, loop, loop->block[i]);
            if (loop->side_exit[i] && trip < loop->trips)
                unroll_side_exit(&ed, loop, i);
        }
        if (trip == loop->trips)
            break;
        for (uint32_t i = 0; i < loop->parameter_count; i++)
            next[i] = unroll_value(loop, br_argument(f, latch_br, i));
        value = next;
        counter = counter_advance(loop, type, counter);
    }
    /* the exit now follows the last copy */
    std::array<uint32_t, UNROLL_PARAMETERS> args;
    uint32_t n = 0;

    if (loop->exit_edge != NONE) {
        uint32_t edge_br = f->blocks[loop->exit_edge].first;

        n = f->blocks[loop->exit].parameter_count;
        for (uint32_t j = 0; j < n; j++)
            args[j] = unroll_value(loop, br_argument(f, edge_br, j));
        /* (the edge block is bypassed: its debug values come along, D5b) */
        unroll_debug_values(&ed, loop, edge_br,
                            edge_br + f->blocks[loop->exit_edge].insn_count);
    }
    ed.insert(br_make(f, loop->exit, args.data(), n), entry_br);
    if (loop->side_exit_count)
        unroll_shared_records_clear(&ed, loop);
    /* an early exit's block: a parameter per loop value its region reads */
    for (uint32_t i = 0; i < loop->block_count; i++) {
        uint32_t x = loop->side_exit[i];

        if (!x)
            continue; /* (exit_value_count is set only for a side exit) */
        uint32_t nv = loop->exit_value_count[i];

        /* (a loop value the region only records is not carried out: none) */
        for (uint32_t r = 0; r < loop->exit_region_count[i]; r++) {
            const vir::Block &k = f->blocks[loop->exit_region[i][r]];

            for (uint32_t d = 0; d < ed.old_debug_value_count; d++) {
                vir::DebugValue &record = f->debug_values[d];
                bool carried = false;

                if (record.before < k.first ||
                    record.before >= k.first + k.insn_count || !record.value)
                    continue;
                /* (the loop's own blocks, unedited: in_loop searches block starts, which
                   the copies have put out of order) */
                bool inside = false;

                for (uint32_t j = 0; j < loop->block_count; j++) {
                    const vir::Block &m = f->blocks[loop->block[j]];

                    inside |= record.value >= m.first &&
                              record.value < m.first + m.insn_count;
                }
                if (!inside)
                    continue;
                for (uint32_t j = 0; j < nv; j++)
                    carried |= loop->exit_value[i][j] == record.value;
                if (!carried)
                    record.value = 0;
            }
        }
        if (!nv)
            continue;
        std::array<uint32_t, UNROLL_EXIT_VALUES> parameter;
        uint32_t begin = 0, end = 0, terminator = vir::block_terminator(f, x);

        block_body(f, x, &begin, &end);
        ed.block_restart(x);
        for (uint32_t j = 0; j < nv; j++)
            parameter[j] = ed.insert(
                vir::Insn{.op = vir::Op::Bparam,
                          .type = f->insns[loop->exit_value[i][j]].type},
                begin);
        /* its region's reads of them */
        for (uint32_t r = 0; r < loop->exit_region_count[i]; r++) {
            uint32_t rb = loop->exit_region[i][r], rbegin = 0, rend = 0;
            uint32_t rt = vir::block_terminator(f, rb);

            if (rb == x)
                rbegin = begin, rend = end, rt = terminator;
            else
                block_body(f, rb, &rbegin, &rend);
            for (uint32_t y = rbegin; y <= rend; y++) {
                uint32_t at = y;

                if (y == rend)
                    at = rt;
                if (!at)
                    continue;
                vir::OperandIterator it;

                vir::operand_iterator_init(&it, f, &f->insns[at], false);
                for (uint32_t *o = nullptr;
                     (o = vir::operand_iterator_next(&it));)
                    for (uint32_t j = 0; j < nv; j++)
                        if (loop->exit_value[i][j] == *o)
                            *o = parameter[j];
                /* (and the debug values there, D5b) */
                for (uint32_t k = 0; k < ed.old_debug_value_count; k++)
                    if (f->debug_values[k].before == at)
                        for (uint32_t j = 0; j < nv; j++)
                            if (loop->exit_value[i][j] ==
                                f->debug_values[k].value)
                                f->debug_values[k].value = parameter[j];
            }
        }
        for (uint32_t q = begin; q < end; q++)
            ed.copy(q);
        if (terminator)
            ed.copy(terminator);
    }
    /* what the loop defined is what its last copy did, for those after it */
    for (uint32_t i = 0; i < loop->block_count; i++) {
        const vir::Block *k = &f->blocks[loop->block[i]];

        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {
            uint32_t last = unroll_value(loop, q);

            if (last != q)
                ed.replace(q, last);
        }
    }
}

/* bottom_find's loop: its rounds one after the other in its entry block, which then goes to
   the exit */
void bottom_apply(vir::Editor &ed, Loop *loop)
{
    vir::Function *f = ed.f;
    std::array<uint32_t, UNROLL_PARAMETERS> value{};
    const uint32_t header_first = f->blocks[loop->header].first;
    const uint32_t entry_br = vir::block_terminator(f, loop->entry);
    const uint32_t entry_first = f->blocks[loop->entry].first;
    const vir::Block back = f->blocks[loop->exit_edge];

    loop->mapped = 0;
    for (uint32_t i = 0; i < loop->parameter_count; i++)
        value[i] = br_argument(f, entry_br, i);
    ed.block_restart(loop->entry);
    for (uint32_t q = entry_first; q < entry_br; q++)
        ed.copy(q);
    for (uint32_t trip = 0; trip < loop->trips; trip++) {
        for (uint32_t i = 0; i < loop->parameter_count; i++)
            unroll_map(loop, header_first + i, value[i]);
        for (uint32_t i = 0; i < loop->block_count; i++)
            unroll_copy(&ed, loop, loop->block[i]);
        if (trip + 1 == loop->trips)
            break;
        unroll_debug_values(&ed, loop, back.first,
                            back.first + back.insn_count);
        for (uint32_t i = 0; i < loop->parameter_count; i++)
            value[i] = unroll_value(
                loop,
                br_argument(f, vir::block_terminator(f, loop->exit_edge), i));
    }
    ed.insert(br_make(f, loop->exit, nullptr, 0), entry_br);
    /* what the loop defined is what its last round did, for those after it */
    for (uint32_t i = 0; i < loop->block_count; i++) {
        const vir::Block k = f->blocks[loop->block[i]];

        for (uint32_t q = k.first; q < k.first + k.insn_count; q++) {
            uint32_t last = unroll_value(loop, q);

            if (last != q)
                ed.replace(q, last);
        }
    }
}

/* loops that share no block: one edit unrolls them all */
struct Batch {
    std::array<LoopShape, UNROLL_BATCH> loop = {};
    uint32_t count = 0;
    uint32_t size = 0; /* the instructions their copies are */
};

/* the loop's own block number i: its chain, its entry and the edge's block; NONE behind them */
uint32_t own_block(const LoopShape &loop, uint32_t i)
{
    if (i < loop.block_count)
        return loop.block[i];
    if (i == loop.block_count)
        return loop.entry;
    return NONE;
}

/* the loop goes with those of the batch: it edits no block that they read, and the reverse */
bool batch_takes(const vir::Function *f, const Batch &batch, const Loop &loop)
{
    if (!batch.count)
        return true;
    if (batch.count == UNROLL_BATCH || loop.side_exit_count ||
        f->insn_count + batch.size + 2 * UNROLL_SIZE > VIR_MAX_INS / 2)
        return false;
    for (uint32_t k = 0; k < batch.count; k++) {
        const LoopShape &other = batch.loop[k];

        if (other.exit_edge == loop.entry || loop.exit_edge == other.entry)
            return false;
        for (uint32_t i = 0; own_block(loop, i) != NONE; i++)
            for (uint32_t j = 0; own_block(other, j) != NONE; j++)
                if (own_block(loop, i) == own_block(other, j))
                    return false;
    }
    return true;
}

/* the batch's loops unrolled; false when a limit stopped it */
bool batch_apply(vir::Function *f, Batch &batch, Loop *loop)
{
    vir::Editor ed(f);
    const bool side_exits = batch.loop[0].side_exit_count != 0;

    for (uint32_t k = 0; k < batch.count; k++) {
        /* (what a loop with early exits has besides is still in *loop: it is alone) */
        static_cast<LoopShape &>(*loop) = batch.loop[k];
        if (loop->tests_at_end)
            bottom_apply(ed, loop);
        else
            unroll_apply(ed, loop);
    }
    return ed.finish() && (!side_exits || vir::blocks_reverse_postorder(f));
}

} // namespace

} // namespace vir::unrolling

namespace vir
{

static bool loops_unroll(vir::Function *f, vir::PassContext *ctx,
                         bool vectorized)
{
    vir::unrolling::Loop loop;
    bool changed = false;

    bool latch = false;

    for (uint32_t b = 0; b < f->block_count; b++) {
        if (f->blocks[b].flags & vir::VirBlockFlagAddr)
            return false; /* (a computed goto's dispatch) */
        uint32_t t = vir::block_terminator(f, b);

        /* a loop's latch: a br back to its header (canon's order: the header comes first) */
        latch |= t && f->insns[t].op == vir::Op::Br && f->insns[t].a <= b;
    }
    if (!latch)
        return false;
    loop.vectorizing = !ctx->no_vectorize;
    loop.vectorized = vectorized;
    /* inner loops come later in the order: a loop whose inner one is gone may then qualify */
    for (;;) {
        vir::unrolling::Batch batch;

        if (!vir::cfg_build(f))
            return changed;
        for (uint32_t b = f->block_count; b-- > 0;) {
            loop.tests_at_end = bottom_find(f, &loop, b);
            if ((!loop.tests_at_end && !unroll_find(f, &loop, b)) ||
                !batch_takes(f, batch, loop))
                continue;
            batch.loop[batch.count++] = loop;
            batch.size += loop.size * (loop.trips + 1);
            /* (no trips: the body and latch go all the same) */
            ctx->changes += loop.size * std::max(loop.trips, 1u);
            if (loop.side_exit_count)
                break;
        }
        if (!batch.count)
            return changed;
        if (!batch_apply(f, batch, &loop))
            return changed;
        changed = true;
    }
}

bool unroll_run(vir::Function *f, vir::PassContext *ctx)
{
    return loops_unroll(f, ctx, false);
}

bool unroll_left_run(vir::Function *f, vir::PassContext *ctx)
{
    return loops_unroll(f, ctx, true);
}

} // namespace vir
