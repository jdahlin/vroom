/*
 * unroll (doc/PLAN-vir-passes.md P6, the port of codegen/vir/unroll.cpp): full unrolling of a
 * small loop that runs a constant number of times (acc[k] over four vectors, a copy of a short
 * array).  The counter is a constant in each copy, so the simplifier after it folds the
 * addresses.
 *
 * Only a straight-line loop: a header that branches on counter <cc> constant, a chain of blocks
 * joined by br back to it, no calls.  A block of the chain may leave the loop early (brif to a
 * block of its own, a search's hit: for (i = 0; i < 3; i++) if (k[i] == key) return ...): each
 * copy then ends a block there, and the exit block takes the loop's values it reads as
 * parameters, through an edge block per copy (rule C4).
 *
 * On VIR the header's exit may be an edge block in front of the exit (the exit has parameters):
 * the exit is then the block behind it, and the loop's last copy passes its arguments.
 *
 * The copies go at the end of the entry block, rebuilt on the editing layer; what the loop
 * defined is its last copy's value after it; the loop's blocks are no longer reached.  After a
 * loop is unrolled the function is made canonical and the search starts again from its end
 * (the pre-IR went on with the blocks before: an outer loop whose inner one is gone may then
 * qualify).
 */
#include <array>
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
/* a local array of at most this many bytes, indexed by the counter, is unrolled whatever the
   vectorizer would do: its elements then have constant addresses, and promote-again makes them
   values */
constexpr uint64_t UNROLL_SMALL_SLOT = 64;
constexpr uint32_t UNROLL_SIZE = 640; /* instructions after unrolling */
constexpr uint32_t UNROLL_BLOCKS = 32;
constexpr uint32_t UNROLL_PARAMETERS = 24;
constexpr uint32_t UNROLL_EXIT_VALUES =
    16; /* the loop's values an early exit reads */
constexpr uint32_t NONE = VIR_BLOCK_NONE;

struct Loop {
    uint32_t header, entry, exit;
    uint32_t
        exit_edge; /* the edge block from the header to the exit, NONE if none */
    uint32_t entry_index, latch_index; /* in the header's predecessors */
    std::array<uint32_t, UNROLL_BLOCKS> block; /* the header, then the chain */
    uint32_t block_count;
    uint32_t parameter_count; /* the header's parameters */
    uint32_t counter;         /* the counter's parameter index */
    int64_t first, step;
    unsigned
        narrow; /* the counter's sum is extended again from this many bits (0: none) */
    bool narrow_signed;
    uint32_t trips, size;
    bool vectorizing; /* -fvectorize */
    bool has_vector;  /* the loop computes with vectors already */
    /* (a header parameter or an instruction of the chain each: the size bounds the latter) */
    std::array<uint32_t, UNROLL_SIZE + UNROLL_PARAMETERS> from, to;
    uint32_t mapped;
    /* per block of the chain: the block its brif leaves the loop to (0: none, a br) */
    std::array<uint32_t, UNROLL_BLOCKS> side_exit;
    uint32_t side_exit_count;
    /* per early exit, in the chain's order: the loop's values its region reads */
    std::array<std::array<uint32_t, UNROLL_EXIT_VALUES>, UNROLL_BLOCKS>
        exit_value;
    std::array<uint32_t, UNROLL_BLOCKS> exit_value_count;
    /* per early exit: its block and the blocks only it reaches */
    std::array<std::array<uint32_t, UNROLL_BLOCKS>, UNROLL_BLOCKS> exit_region;
    std::array<uint32_t, UNROLL_BLOCKS> exit_region_count;
};

/* the counter after one more trip: the step added, kept in its type, then in its narrow width */
int64_t counter_advance(const Loop *L, vir::Type type, int64_t v)
{
    v = static_cast<int64_t>(static_cast<uint64_t>(v) +
                             static_cast<uint64_t>(L->step));
    if (type == vir::Type::I32)
        v = static_cast<int32_t>(v);
    if (L->narrow && L->narrow_signed)
        return static_cast<int64_t>(
            static_cast<int32_t>(static_cast<uint32_t>(v)
                                 << (32 - L->narrow)) >>
            (32 - L->narrow));
    if (L->narrow)
        return static_cast<int64_t>(static_cast<uint32_t>(v) &
                                    ((1u << L->narrow) - 1));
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
bool unroll_count(const vir::Function *f, Loop *L)
{
    L->size = 0;
    L->has_vector = false;
    for (uint32_t i = 0; i < L->block_count; i++) {
        uint32_t begin = 0, end = 0;

        block_body(f, L->block[i], &begin, &end);
        for (uint32_t q = begin; q < end; q++) {
            if (!copyable(&f->insns[q]))
                return false;
            L->has_vector |= vir::type_is_vector(f->insns[q].type);
            L->size++;
        }
    }
    return true;
}

/* whether x can be an early exit's block: reached from the chain alone, no parameters */
bool exit_block(const vir::Function *f, const Loop *L, uint32_t x)
{
    const vir::Block *k = &f->blocks[x];

    return x != L->header && x != L->exit && x != L->exit_edge &&
           k->predecessor_count == 1 && !(k->flags & vir::VirBlockFlagLpad) &&
           vir::block_terminator(f, x) && !k->parameter_count;
}

/* whether the chain from block b (its index in L->block: at) leads back to the header */
bool chain_from(const vir::Function *f, Loop *L, uint32_t b, uint32_t at)
{
    L->block_count = at;
    if (b == L->header)
        return at > 1;
    const vir::Block *k = &f->blocks[b];
    uint32_t t = vir::block_terminator(f, b);

    if (at == UNROLL_BLOCKS || b == L->exit || b == L->exit_edge ||
        k->predecessor_count != 1 || !t || (k->flags & vir::VirBlockFlagLpad) ||
        k->parameter_count)
        return false;
    for (uint32_t i = 0; i < at; i++)
        if (L->block[i] == b)
            return false;
    L->block[at] = b;
    const vir::Insn *in = &f->insns[t];
    if (in->op == vir::Op::Br) {
        L->side_exit[at] = 0;
        return chain_from(f, L, in->a, at + 1);
    }
    if (in->op != vir::Op::Brif || in->b == in->c)
        return false;
    /* one successor leaves the loop, the other goes on */
    for (int side = 0; side < 2; side++) {
        uint32_t out = in->b, on = in->c;

        if (side)
            out = in->c, on = in->b;
        if (!exit_block(f, L, out))
            continue;
        L->side_exit[at] = out;
        if (chain_from(f, L, on, at + 1))
            return true;
    }
    return false;
}

/* whether the block after the header's branch starts a chain back to the header */
bool chain(const vir::Function *f, Loop *L, uint32_t b)
{
    L->block[0] = L->header;
    L->side_exit[0] = 0;
    if (!chain_from(f, L, b, 1))
        return false;
    L->side_exit_count = 0;
    for (uint32_t i = 1; i < L->block_count; i++)
        if (L->side_exit[i])
            L->side_exit_count++;
    return true;
}

bool in_loop(const vir::Function *f, const Loop *L, uint32_t v)
{
    uint32_t b = block_of(f, v);

    for (uint32_t i = 0; i < L->block_count; i++)
        if (L->block[i] == b)
            return true;
    return false;
}

/* the blocks only from reaches, from included: their single-predecessor successors, at most
   UNROLL_BLOCKS of them */
uint32_t region(vir::Function *f, const Loop *L, uint32_t from,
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
            bool seen = *s == L->header;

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
bool exit_read(vir::Function *f, Loop *L, uint32_t v, uint32_t exit_of,
               bool after_exit)
{
    if (!in_loop(f, L, v))
        return true;
    if (!exit_of)
        return after_exit && block_of(f, v) == L->header;
    uint32_t n = L->exit_value_count[exit_of];

    for (uint32_t j = 0; j < n; j++)
        if (L->exit_value[exit_of][j] == v)
            return true;
    if (n == UNROLL_EXIT_VALUES)
        return false;
    L->exit_value[exit_of][n] = v;
    L->exit_value_count[exit_of] = n + 1;
    return true;
}

/* the values block b reads: its instructions', a terminator's but a br's, and the arguments
   its predecessors' brs pass it (the pre-IR's parameter operands) */
bool block_reads_check(vir::Function *f, Loop *L, uint32_t b, uint32_t exit_of,
                       bool after_exit)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t begin = 0, end = 0, t = vir::block_terminator(f, b);
    vir::OperandIterator it;

    for (uint32_t j = 0; k->parameter_count && j < k->predecessor_count; j++) {
        uint32_t pt = vir::block_terminator(f, predecessor(f, b, j));

        if (!pt || f->insns[pt].op != vir::Op::Br)
            continue;
        for (uint32_t i = 0; i < k->parameter_count; i++)
            if (!exit_read(f, L, br_argument(f, pt, i), exit_of, after_exit))
                return false;
    }
    block_body(f, b, &begin, &end);
    for (uint32_t x = begin; x < end; x++) {
        vir::operand_iterator_init(&it, f, &f->insns[x], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            if (!exit_read(f, L, *o, exit_of, after_exit))
                return false;
    }
    if (t && f->insns[t].op != vir::Op::Br) {
        vir::operand_iterator_init(&it, f, &f->insns[t], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            if (!exit_read(f, L, *o, exit_of, after_exit))
                return false;
    }
    return true;
}

/* with early exits, the copies no longer all reach the code after the loop: the loop's values
   may be read in an early exit's region (made its block's parameters) and after the header's
   exit (the last copy's), and nowhere else; false when they are */
bool exit_uses(vir::Function *f, Loop *L)
{
    std::array<uint32_t, UNROLL_BLOCKS> after;
    uint32_t after_count = region(f, L, L->exit, after.data());

    if (f->blocks[L->exit].predecessor_count != 1)
        after_count = 0; /* (the exit is reached otherwise too) */
    for (uint32_t i = 0; i < L->block_count; i++) {
        L->exit_value_count[i] = 0;
        L->exit_region_count[i] = 0;
        if (L->side_exit[i])
            L->exit_region_count[i] =
                region(f, L, L->side_exit[i], L->exit_region[i].data());
    }
    if (!vir::dominators_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t exit_of = 0;
        bool after_exit = false;

        /* the loop's values are read only where the header dominates, or in a
           block that its blocks pass arguments to: the rest of the function
           (most of it, in a big one) is not looked at */
        if (!vir::block_dominates(f, L->header, b)) {
            bool fed = false;

            for (uint32_t j = 0; !fed && j < f->blocks[b].predecessor_count;
                 j++)
                fed = vir::block_dominates(f, L->header, predecessor(f, b, j));
            if (!fed)
                continue;
        }

        for (uint32_t i = 0; i < L->block_count; i++) {
            if (L->block[i] == b)
                exit_of = NONE;
            for (uint32_t j = 0; j < L->exit_region_count[i]; j++)
                if (L->exit_region[i][j] == b && exit_of != NONE)
                    exit_of = i;
        }
        if (exit_of == NONE || b == L->exit_edge)
            continue; /* (in the loop) */
        for (uint32_t j = 0; j < after_count; j++)
            after_exit |= after[j] == b;
        if (!block_reads_check(f, L, b, exit_of, after_exit))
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

bool compare_constants(uint32_t cc, vir::Type ty, int64_t a, int64_t b)
{
    auto x = static_cast<uint64_t>(a), y = static_cast<uint64_t>(b);

    if (ty == vir::Type::I32)
        x = static_cast<uint32_t>(x), y = static_cast<uint32_t>(y);
    switch (cc) {
    case 0:
        return x == y;
    case 1:
        return x != y;
    case 2:
        return a < b;
    case 3:
        return a <= b;
    case 4:
        return a > b;
    case 5:
        return a >= b;
    case 6:
        return x < y;
    case 7:
        return x <= y;
    case 8:
        return x > y;
    default:
        return x >= y;
    }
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
bool unroll_trips(const vir::Function *f, Loop *L, bool continues_when_true)
{
    const vir::Insn *branch = &f->insns[vir::block_terminator(f, L->header)];
    uint32_t test = branch->a;
    vir::Insn compare = f->insns[test];
    int64_t bound = 0;

    if (compare.op != vir::Op::Icmp || block_of(f, test) != L->header ||
        !integer_constant(f, compare.b, &bound))
        return false;
    const vir::Block *h = &f->blocks[L->header];
    uint32_t entry = vir::block_terminator(f, L->entry),
             latch = vir::block_terminator(
                 f, predecessor(f, L->header, L->latch_index));

    for (uint32_t i = 0; i < L->parameter_count; i++) {
        uint32_t p = h->first + i;

        if (p != same_value(f, compare.a))
            continue;
        uint32_t first = br_argument(f, entry, i),
                 next = br_argument(f, latch, i);
        vir::Insn add = f->insns[next];
        /* a counter of a narrow type: the sum is extended again from its width (a char) */
        L->narrow = 0;
        L->narrow_signed = false;

        if (add.op == vir::Op::Ext && add.type == vir::Type::I32 &&
            VIR_INSN_FLAG_WIDTH_LOG2(add.flags) < 2 &&
            f->insns[add.a].op == vir::Op::Add) {
            L->narrow = 8u << VIR_INSN_FLAG_WIDTH_LOG2(add.flags);
            L->narrow_signed = (add.flags & vir::VirInsnFlagMs) != 0;
            add = f->insns[add.a];
        }
        if (add.op != vir::Op::Add || same_value(f, add.a) != p ||
            !integer_constant(f, add.b, &L->step) ||
            !integer_constant(f, first, &L->first))
            return false;
        vir::Type type = f->insns[p].type;

        if (type != vir::Type::I32 && type != vir::Type::I64)
            return false;
        L->counter = i;
        int64_t v = L->first;
        for (L->trips = 0; L->trips <= UNROLL_TRIPS; L->trips++) {
            if (compare_constants(compare.flags & 15, type, v, bound) !=
                continues_when_true)
                return true;
            v = counter_advance(L, type, v);
        }
        return false;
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
bool indexes_small_slot(const vir::Function *f, const Loop *L)
{
    for (uint32_t n = 0; n < L->block_count; n++) {
        const vir::Block *k = &f->blocks[L->block[n]];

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

bool unroll_find(vir::Function *f, Loop *L, uint32_t h)
{
    const vir::Block *k = &f->blocks[h];
    uint32_t t = vir::block_terminator(f, h);

    if (k->predecessor_count != 2 || !t || (k->flags & vir::VirBlockFlagLpad) ||
        f->insns[t].op != vir::Op::Brif ||
        k->parameter_count > UNROLL_PARAMETERS)
        return false;
    L->header = h;
    L->parameter_count = k->parameter_count;
    for (int side = 0; side < 2; side++) {
        uint32_t body = f->insns[t].b, out = f->insns[t].c;

        if (side)
            body = f->insns[t].c, out = f->insns[t].b;
        L->exit = out, L->exit_edge = NONE;
        if (edge_block_from_branch(f, out) && predecessor(f, out, 0) == h)
            L->exit_edge = out, L->exit = f->insns[f->blocks[out].first].a;
        if (L->exit_edge != NONE &&
            f->blocks[L->exit].parameter_count > UNROLL_PARAMETERS)
            continue; /* (the exit's arguments are kept in an array of that many) */
        if (L->exit == h || !chain(f, L, body))
            continue;
        uint32_t latch = L->block[L->block_count - 1];

        if (predecessor(f, h, 0) == latch)
            L->latch_index = 0;
        else if (predecessor(f, h, 1) == latch)
            L->latch_index = 1;
        else
            return false;
        L->entry_index = 1 - L->latch_index;
        L->entry = predecessor(f, h, L->entry_index);
        uint32_t et = vir::block_terminator(f, L->entry);

        if (L->entry == latch || !et || f->insns[et].op != vir::Op::Br)
            return false;
        /* (the reads after early exits, the dearest test, last) */
        return unroll_trips(f, L, side == 0) && unroll_count(f, L) &&
               (!L->vectorizing || L->has_vector ||
                L->trips <= UNROLL_SCALAR_TRIPS_VECTORIZING ||
                indexes_small_slot(f, L)) &&
               L->size * (L->trips + 1) <= UNROLL_SIZE &&
               (!L->side_exit_count || exit_uses(f, L));
    }
    return false;
}

/* v in the copy being made */
uint32_t unroll_value(const Loop *L, uint32_t v)
{
    for (uint32_t i = 0; i < L->mapped; i++)
        if (L->from[i] == v)
            return L->to[i];
    return v;
}

void unroll_map(Loop *L, uint32_t from, uint32_t to)
{
    for (uint32_t i = 0; i < L->mapped; i++)
        if (L->from[i] == from) {
            L->to[i] = to;
            return;
        }
    L->from[L->mapped] = from;
    L->to[L->mapped++] = to;
}

/* b is the loop's or one early exit's own: the copies carry its values */
bool unroll_block_is_own(const Loop *L, uint32_t b)
{
    bool own = b == L->exit_edge || b == L->entry;

    for (uint32_t i = 0; i < L->block_count; i++) {
        own |= L->block[i] == b;
        for (uint32_t j = 0; j < L->exit_region_count[i]; j++)
            own |= L->exit_region[i][j] == b;
    }
    return own;
}

/* the records in b of a value of the loop become none */
void unroll_records_clear(const vir::Editor *ed, const Loop *L, uint32_t b)
{
    vir::Function *f = ed->f;
    const vir::Block &k = f->blocks[b];

    for (uint32_t d = 0; d < ed->old_debug_value_count; d++) {
        vir::DebugValue &record = f->debug_values[d];

        if (record.before < k.first ||
            record.before >= k.first + k.insn_count || !record.value)
            continue;
        for (uint32_t i = 0; i < L->block_count; i++) {
            const vir::Block &m = f->blocks[L->block[i]];

            if (record.value >= m.first &&
                record.value < m.first + m.insn_count)
                record.value = 0;
        }
    }
}

/* the blocks an early exit reaches past its region (shared with the normal exit, or below such
   a block): a record of a loop value there is none, not the last copy's */
void unroll_shared_records_clear(vir::Editor *ed, const Loop *L)
{
    vir::Function *f = ed->f;
    uint32_t *reached = vir::context_get()->bs[6],
             *queue = vir::context_get()->bs[7], count = 0;

    memset(reached, 0, static_cast<size_t>(f->block_count) * 4);
    for (uint32_t i = 0; i < L->block_count; i++)
        for (uint32_t j = 0; j < L->exit_region_count[i]; j++) {
            reached[L->exit_region[i][j]] = 1;
            queue[count++] = L->exit_region[i][j];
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
                unroll_block_is_own(L, *s))
                continue;
            reached[*s] = 1;
            queue[count++] = *s;
            unroll_records_clear(ed, L, *s);
        }
    }
}

/* the debug values (D5b) before the original instructions [from, to) as records of this copy
   (their values through the copy's map) before what is appended next; the originals are the
   first ed->old_debug_value_count, sorted */
void unroll_debug_values(vir::Editor *ed, const Loop *L, uint32_t from,
                         uint32_t to)
{
    vir::Function *f = ed->f;
    uint32_t lo = 0, hi = ed->old_debug_value_count;

    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;

        if (f->debug_values[m].before < from)
            lo = m + 1;
        else
            hi = m;
    }
    for (; lo < ed->old_debug_value_count && f->debug_values[lo].before < to;
         lo++) {
        vir::DebugValue d = f->debug_values[lo];

        if (d.value)
            ed->debug_value_add(d.variable, unroll_value(L, d.value));
        else if (f->debug_value_count < VIR_MAX_DEBUG_VALUE)
            f->debug_values[f->debug_value_count++] =
                vir::DebugValue{.before = f->insn_count,
                                .variable = d.variable,
                                .value = 0,
                                .sequence = 0,
                                .constant = d.constant};
    }
}

/* one copy of block b's instructions at the end of the open block, with its debug values */
void unroll_copy(vir::Editor *ed, Loop *L, uint32_t b)
{
    vir::Function *f = ed->f;
    uint32_t begin = 0, end = 0;

    block_body(f, b, &begin, &end);
    for (uint32_t q = begin; q < end; q++) {
        vir::Insn in = f->insns[q];
        vir::OperandIterator it;

        unroll_debug_values(ed, L, q, q + 1);
        vir::operand_iterator_init(&it, f, &in, false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = unroll_value(L, *o);
        unroll_map(L, q, ed->insert(in, q));
    }
    /* (those before the terminator, which is not copied) */
    unroll_debug_values(ed, L, end,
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
void unroll_side_exit(vir::Editor *ed, Loop *L, uint32_t i)
{
    vir::Function *f = ed->f;
    vir::Insn branch = f->insns[vir::block_terminator(f, L->block[i])];
    uint32_t x = L->side_exit[i], n = L->exit_value_count[i];
    uint32_t edge = NONE, on = f->block_count;

    if (n)
        edge = on++;
    branch.a = unroll_value(L, branch.a);
    uint32_t taken = x;
    if (n)
        taken = edge;
    if (branch.b == x)
        branch.b = taken, branch.c = on;
    else
        branch.c = taken, branch.b = on;
    ed->insert(branch, vir::block_terminator(f, L->block[i]));
    if (n) {
        std::array<uint32_t, UNROLL_EXIT_VALUES> args;

        for (uint32_t j = 0; j < n; j++)
            args[j] = unroll_value(L, L->exit_value[i][j]);
        ed->block_add(0);
        ed->insert(br_make(f, x, args.data(), n), branch.a);
    }
    ed->block_add(0);
}

/* the loop unrolled into its entry block on the editing layer */
bool unroll_apply(vir::Function *f, Loop *L)
{
    vir::Editor ed(f);
    const vir::Block *h = &f->blocks[L->header];
    std::array<uint32_t, UNROLL_PARAMETERS> value{}, next{};
    vir::Type type = f->insns[h->first + L->counter].type;
    int64_t counter = L->first;
    uint32_t entry_br = vir::block_terminator(f, L->entry);
    uint32_t latch_br =
        vir::block_terminator(f, predecessor(f, L->header, L->latch_index));
    uint32_t header_first = h->first;
    uint32_t entry_first = f->blocks[L->entry].first;

    L->mapped = 0;
    for (uint32_t i = 0; i < L->parameter_count; i++)
        value[i] = br_argument(f, entry_br, i);
    ed.block_restart(L->entry);
    for (uint32_t q = entry_first; q < entry_br; q++)
        ed.copy(q);
    /* the trips, then the header once more for the test that leaves */
    for (uint32_t trip = 0; trip <= L->trips; trip++) {
        auto u = static_cast<uint64_t>(counter);
        uint32_t hi = 0;

        if (type != vir::Type::I32)
            hi = static_cast<uint32_t>(u >> 32);
        value[L->counter] = ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                                .type = type,
                                                .b = static_cast<uint32_t>(u),
                                                .c = hi},
                                      header_first);
        for (uint32_t i = 0; i < L->parameter_count; i++)
            unroll_map(L, header_first + i, value[i]);
        uint32_t blocks = L->block_count;

        if (trip == L->trips)
            blocks = 1;
        for (uint32_t i = 0; i < blocks; i++) {
            unroll_copy(&ed, L, L->block[i]);
            if (L->side_exit[i] && trip < L->trips)
                unroll_side_exit(&ed, L, i);
        }
        if (trip == L->trips)
            break;
        for (uint32_t i = 0; i < L->parameter_count; i++)
            next[i] = unroll_value(L, br_argument(f, latch_br, i));
        value = next;
        counter = counter_advance(L, type, counter);
    }
    /* the exit now follows the last copy */
    std::array<uint32_t, UNROLL_PARAMETERS> args;
    uint32_t n = 0;

    if (L->exit_edge != NONE) {
        uint32_t edge_br = f->blocks[L->exit_edge].first;

        n = f->blocks[L->exit].parameter_count;
        for (uint32_t j = 0; j < n; j++)
            args[j] = unroll_value(L, br_argument(f, edge_br, j));
        /* (the edge block is bypassed: its debug values come along, D5b) */
        unroll_debug_values(&ed, L, edge_br,
                            edge_br + f->blocks[L->exit_edge].insn_count);
    }
    ed.insert(br_make(f, L->exit, args.data(), n), entry_br);
    if (L->side_exit_count)
        unroll_shared_records_clear(&ed, L);
    /* an early exit's block: a parameter per loop value its region reads */
    for (uint32_t i = 0; i < L->block_count; i++) {
        uint32_t x = L->side_exit[i];

        if (!x)
            continue; /* (exit_value_count is set only for a side exit) */
        uint32_t nv = L->exit_value_count[i];

        /* (a loop value the region only records is not carried out: none) */
        for (uint32_t r = 0; r < L->exit_region_count[i]; r++) {
            const vir::Block &k = f->blocks[L->exit_region[i][r]];

            for (uint32_t d = 0; d < ed.old_debug_value_count; d++) {
                vir::DebugValue &record = f->debug_values[d];
                bool carried = false;

                if (record.before < k.first ||
                    record.before >= k.first + k.insn_count || !record.value)
                    continue;
                /* (the loop's own blocks, unedited: in_loop searches block starts, which
                   the copies have put out of order) */
                bool inside = false;

                for (uint32_t j = 0; j < L->block_count; j++) {
                    const vir::Block &m = f->blocks[L->block[j]];

                    inside |= record.value >= m.first &&
                              record.value < m.first + m.insn_count;
                }
                if (!inside)
                    continue;
                for (uint32_t j = 0; j < nv; j++)
                    carried |= L->exit_value[i][j] == record.value;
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
            parameter[j] =
                ed.insert(vir::Insn{.op = vir::Op::Bparam,
                                    .type = f->insns[L->exit_value[i][j]].type},
                          begin);
        /* its region's reads of them */
        for (uint32_t r = 0; r < L->exit_region_count[i]; r++) {
            uint32_t rb = L->exit_region[i][r], rbegin = 0, rend = 0;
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
                        if (L->exit_value[i][j] == *o)
                            *o = parameter[j];
                /* (and the debug values there, D5b) */
                for (uint32_t k = 0; k < ed.old_debug_value_count; k++)
                    if (f->debug_values[k].before == at)
                        for (uint32_t j = 0; j < nv; j++)
                            if (L->exit_value[i][j] == f->debug_values[k].value)
                                f->debug_values[k].value = parameter[j];
            }
        }
        for (uint32_t q = begin; q < end; q++)
            ed.copy(q);
        if (terminator)
            ed.copy(terminator);
    }
    /* what the loop defined is what its last copy did, for those after it */
    for (uint32_t i = 0; i < L->block_count; i++) {
        const vir::Block *k = &f->blocks[L->block[i]];

        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {
            uint32_t last = unroll_value(L, q);

            if (last != q)
                ed.replace(q, last);
        }
    }
    return ed.finish();
}

} // namespace

} // namespace vir::unrolling

namespace vir
{

bool unroll_run(vir::Function *f, vir::PassContext *ctx)
{
    vir::unrolling::Loop L;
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
    L.vectorizing = !ctx->no_vectorize;
    /* inner loops come later in the order: a loop whose inner one is gone may then qualify */
    for (bool again = true; again;) {
        again = false;
        if (!vir::cfg_build(f))
            return changed;
        for (uint32_t b = f->block_count; b-- > 0;)
            if (unroll_find(f, &L, b)) {
                /* (no trips: the body and latch go all the same) */
                ctx->changes += L.size * std::max(L.trips, 1u);
                if (!unroll_apply(f, &L) ||
                    (L.side_exit_count && !vir::blocks_reverse_postorder(f)))
                    return changed;
                changed = again = true;
                break;
            }
    }
    return changed;
}

} // namespace vir
