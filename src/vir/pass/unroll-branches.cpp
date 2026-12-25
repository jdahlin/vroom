/*
 * unroll-branches: full unrolling of a loop that branches or calls inside and that a test of a
 * counter of constant start and step bounds to a few rounds, as clang unrolls a decoder's inner
 * loop:
 *
 *     do {                                        (shift 0, 7, 14: three rounds)
 *         if (pos == end) refill();
 *         byte = buf[pos++];
 *         result |= (byte & 0x7f) << shift;
 *         shift += 7;
 *         if (!(byte & 0x80)) break;
 *     } while (shift < 16);
 *
 * Stockfish reads its network that way (read_leb_128); with the loop kept, `shift` and `result`
 * live across the refill call on every byte, which with the callee-saved registers taken puts
 * them in memory, and the shift is by a register.  unroll (vir/pass/unroll.cpp) takes only a
 * straight-line loop without calls; this one takes what is left.
 *
 * The loop: a header h with one predecessor from outside, the entry, and back edges from the
 * latches, which h dominates (the natural loop: the blocks that reach a latch without passing h).
 * A parameter p of h takes a constant from the entry and `add p, step` (step constant) from
 * every latch; a block X of the loop that dominates every latch ends in `brif (icmp q, K)`, one
 * side in the loop and one out, where q is p or that addition and K a constant.  The rounds run
 * until X's test leaves (at most UNROLL_BRANCHES_TRIPS), the count from the constants, with the
 * counter's wrap at its width.
 *
 * Or the counter is a pointer (std::equal, std::find): it starts at `first`, each latch adds a
 * constant to it, and the test is whether it is `first` and a constant, for being equal or not.
 *
 * The rewrite makes one copy of the loop's blocks per round: the entry goes to the first copy's
 * header, a latch of a copy to the next copy's header, p reads its constant (or first and a
 * constant) in each copy, and X's brif becomes a br to the side the constants choose (in the last copy out of the loop, so
 * that copy's latches are not reached).  A value of the loop that a block outside reads goes
 * through a new slot: each copy stores it where it is defined, the reader loads it, and the
 * promotion after (promote-again) makes the values meet again at the joins.  The blocks of the
 * old loop are no longer reached.
 *
 * Only a loop that branches inside or calls (straight-line ones are unroll's) of at most
 * UNROLL_BRANCHES_SIZE instructions over all copies; no asm, setjmp, label address, switch,
 * indirect branch, invoke or stack allocation in it.  One loop per edit, at most
 * UNROLL_BRANCHES_LOOPS per function.
 */
#include <array>
#include "common/scoped-cleanup.h"
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::branch_unrolling
{

namespace
{

constexpr uint32_t UNROLL_BRANCHES_TRIPS = 8;
constexpr uint32_t UNROLL_BRANCHES_SIZE =
    480; /* instructions over all copies */
constexpr uint32_t UNROLL_BRANCHES_BLOCKS = 32;
constexpr uint32_t UNROLL_BRANCHES_DEMOTED = 16; /* values read outside */
constexpr uint32_t UNROLL_BRANCHES_LOOPS = 4;
constexpr uint32_t PEEL_SIZE =
    60; /* instructions of a loop a copy of which goes in front of it */
constexpr uint32_t PEEL_LOOPS =
    1; /* (a second run would peel the same loop again) */
constexpr uint32_t UNROLL_BRANCHES_LIST =
    64; /* words of a copied operand list */

struct BranchLoop {
    uint32_t header = 0, entry = 0;
    std::array<uint32_t, UNROLL_BRANCHES_BLOCKS> block =
        {}; /* in block order */
    uint32_t block_count = 0;
    uint32_t counter = 0; /* the counter: h's parameter (a value) */
    uint32_t test = 0;    /* X's brif */
    uint32_t trips = 0;   /* copies */
    int64_t first = 0, step = 0;
    uint32_t start =
        0; /* a pointer that counts: what `first` is counted from; else 0 */
    unsigned narrow =
        0; /* a counter of fewer bits (a char) is extended again each round: its width, 0 none */
    bool narrow_signed = false;
    bool next_tested =
        false; /* the test reads the counter after this round's addition */
    std::array<uint32_t, UNROLL_BRANCHES_DEMOTED> demoted = {}, slot = {};
    uint32_t demoted_count = 0;
};

bool in_loop(const BranchLoop &loop, uint32_t b)
{
    for (uint32_t i = 0; i < loop.block_count; i++)
        if (loop.block[i] == b)
            return true;
    return false;
}

uint32_t block_of_value(const vir::Function *f, uint32_t v)
{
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

bool value_in_loop(const vir::Function *f, const BranchLoop &loop, uint32_t v)
{
    return v >= f->constant_count && v < f->insn_count &&
           in_loop(loop, block_of_value(f, v));
}

uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[f->blocks[b].predecessor_first + i];
}

/* the counter's value in round n */
int64_t counter_at(const BranchLoop &loop, vir::Type ty, uint32_t n)
{
    auto v = static_cast<int64_t>(static_cast<uint64_t>(loop.first) +
                                  static_cast<uint64_t>(loop.step) * n);
    if (ty == vir::Type::I32)
        v = static_cast<int32_t>(v);
    if (loop.narrow && loop.narrow_signed)
        v = static_cast<int32_t>(static_cast<uint32_t>(v)
                                 << (32 - loop.narrow)) >>
            (32 - loop.narrow);
    else if (loop.narrow)
        v = static_cast<int64_t>(static_cast<uint32_t>(v) &
                                 ((1u << loop.narrow) - 1));
    return v;
}

bool copyable(const vir::Function *f, const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Asm:
    case vir::Op::Asmgoto:
    case vir::Op::Setjmp:
    case vir::Op::Labeladdr:
    case vir::Op::Switch:
    case vir::Op::Ibr:
    case vir::Op::Invoke:
    case vir::Op::Alloca:
    case vir::Op::Stacksave:
    case vir::Op::Stackrestore:
    case vir::Op::VaStart:
    case vir::Op::VaArg:
        return false;
    case vir::Op::Call:
    case vir::Op::Ret:
        return in.c < f->extra_count && f->extra[in.c] < UNROLL_BRANCHES_LIST;
    case vir::Op::
        Br: /* (its arguments are copied through a list of that many) */
        return in.a < f->block_count &&
               f->blocks[in.a].parameter_count <= UNROLL_BRANCHES_LIST;
    default:
        return true;
    }
}

/* the natural loop of header h (its latches: the predecessors it dominates), when it has one
   entry; false otherwise */
bool loop_blocks(const vir::Function *f, uint32_t h, BranchLoop *loop)
{
    const vir::Block *k = &f->blocks[h];

    loop->header = h;
    loop->entry = VIR_BLOCK_NONE;
    loop->start = 0;
    loop->block[0] = h;
    loop->block_count = 1;
    for (uint32_t i = 0; i < k->predecessor_count; i++) {
        uint32_t p = predecessor(f, h, i);

        if (vir::block_dominates(f, h, p)) {
            if (!in_loop(*loop, p)) {
                if (loop->block_count == UNROLL_BRANCHES_BLOCKS)
                    return false;
                loop->block[loop->block_count++] = p;
            }
        } else if (loop->entry == VIR_BLOCK_NONE) {
            loop->entry = p;
        } else {
            return false;
        }
    }
    if (loop->entry == VIR_BLOCK_NONE || loop->block_count == 1)
        return false;
    /* backwards from the latches to h */
    for (uint32_t w = 1; w < loop->block_count; w++)
        for (uint32_t i = 0; i < f->blocks[loop->block[w]].predecessor_count;
             i++) {
            uint32_t p = predecessor(f, loop->block[w], i);

            if (in_loop(*loop, p))
                continue;
            if (!vir::block_dominates(f, h, p) ||
                loop->block_count == UNROLL_BRANCHES_BLOCKS)
                return false;
            loop->block[loop->block_count++] = p;
        }
    /* block order (the copies are made in it: a definition before its uses) */
    for (uint32_t i = 1; i < loop->block_count; i++)
        for (uint32_t j = i; j > 0 && loop->block[j - 1] > loop->block[j]; j--)
            std::swap(loop->block[j - 1], loop->block[j]);
    return loop->block[0] == h;
}

/* block x's brif when it leaves the loop and every round passes it, else 0 */
uint32_t bounding_test(const vir::Function *f, const BranchLoop &loop,
                       uint32_t x)
{
    const vir::Block &k = f->blocks[loop.header];
    const uint32_t t = vir::block_terminator(f, x);

    if (!t || f->insns[t].op != vir::Op::Brif ||
        in_loop(loop, f->insns[t].b) == in_loop(loop, f->insns[t].c) ||
        f->insns[f->insns[t].a].op != vir::Op::Icmp)
        return 0;
    for (uint32_t j = 0; j < k.predecessor_count; j++) {
        const uint32_t p = predecessor(f, loop.header, j);
        if (p != loop.entry && !vir::block_dominates(f, x, p))
            return 0;
    }
    return t;
}

/* the constant that every latch adds to the header's pointer parameter pi, 0: none */
int64_t pointer_step(const vir::Function *f, const BranchLoop &loop,
                     uint32_t pi)
{
    const vir::Block &k = f->blocks[loop.header];
    int64_t step = 0;

    for (uint32_t j = 0; j < k.predecessor_count; j++) {
        const uint32_t q = predecessor(f, loop.header, j);
        if (q == loop.entry)
            continue;
        const vir::Insn &latch = f->insns[vir::block_terminator(f, q)];
        if (latch.op != vir::Op::Br)
            return 0;
        uint64_t added = 0;
        if (vir::alias::without_constants(f, f->extra[latch.c + pi], &added) !=
                k.first + pi ||
            !added || (step && step != static_cast<int64_t>(added)))
            return 0; /* (one that adds nothing is a round more) */
        step = static_cast<int64_t>(added);
    }
    return step;
}

/* the same for a pointer that runs to another at a constant distance */
bool pointer_trips(const vir::Function *f, BranchLoop *loop)
{
    const vir::Block &k = f->blocks[loop->header];
    const vir::Insn &enter = f->insns[vir::block_terminator(f, loop->entry)];

    if (enter.op != vir::Op::Br)
        return false;
    for (uint32_t i = 0; i < loop->block_count; i++) {
        const uint32_t t = bounding_test(f, *loop, loop->block[i]);
        if (!t)
            continue;
        const vir::Insn &compare = f->insns[f->insns[t].a];
        const auto condition = vir::int_condition(&compare);
        if (condition > vir::IntCondition::Ne ||
            f->insns[compare.a].type != vir::Type::Ptr)
            continue;
        /* (the loop goes on while they differ) */
        uint32_t equal = f->insns[t].b;
        if (condition == vir::IntCondition::Ne)
            equal = f->insns[t].c;
        if (in_loop(*loop, equal))
            continue;
        std::array<uint64_t, 2> offset = {};
        std::array<uint32_t, 2> root = {
            vir::alias::without_constants(f, compare.a, &offset[0]),
            vir::alias::without_constants(f, compare.b, &offset[1])};
        if (root[1] >= k.first && root[1] < k.first + k.parameter_count) {
            std::swap(root[0], root[1]);
            std::swap(offset[0], offset[1]);
        }
        if (root[0] < k.first || root[0] >= k.first + k.parameter_count)
            continue;
        const uint32_t pi = root[0] - k.first;
        const uint32_t start = f->extra[enter.c + pi];
        uint64_t start_offset = 0;
        const int64_t step = pointer_step(f, *loop, pi);
        if (!step ||
            vir::alias::without_constants(f, start, &start_offset) != root[1])
            continue;
        const auto distance =
            static_cast<int64_t>(offset[1] - offset[0] - start_offset);
        if (distance % step || distance / step < 0 ||
            distance / step >= UNROLL_BRANCHES_TRIPS)
            continue;
        loop->counter = root[0];
        loop->test = t;
        loop->start = start;
        loop->first = 0;
        loop->narrow = 0; /* (of a parameter that was looked at before) */
        loop->step = step;
        loop->trips = static_cast<uint32_t>(distance / step) + 1;
        return true;
    }
    return false;
}

/* the counter, the test that bounds it and the number of rounds */
bool loop_trips(const vir::Function *f, BranchLoop *loop)
{
    const vir::Block *k = &f->blocks[loop->header];
    uint32_t et = vir::block_terminator(f, loop->entry);

    if (!et || f->insns[et].op != vir::Op::Br)
        return false;
    for (uint32_t i = 0; i < loop->block_count; i++) {
        const uint32_t t = bounding_test(f, *loop, loop->block[i]);
        int64_t bound = 0;

        if (!t)
            continue;
        const vir::Insn &compare = f->insns[f->insns[t].a];
        if (!vir::alias::integer_constant(f, compare.b, &bound))
            continue;
        for (uint32_t pi = 0; pi < k->parameter_count; pi++) {
            uint32_t p = k->first + pi;
            vir::Type ty = f->insns[p].type;
            uint32_t step_value = 0;
            int64_t first = 0, step = 0;

            if ((ty != vir::Type::I32 && ty != vir::Type::I64) ||
                !vir::alias::integer_constant(f, f->extra[f->insns[et].c + pi],
                                              &first))
                continue;
            bool counts = true, latched = false;
            loop->narrow = 0;
            loop->narrow_signed = false;
            for (uint32_t j = 0; j < k->predecessor_count && counts; j++) {
                uint32_t q = predecessor(f, loop->header, j);
                if (q == loop->entry)
                    continue;
                uint32_t lt = vir::block_terminator(f, q);
                uint32_t next = f->extra[f->insns[lt].c + pi];
                const vir::Insn *addp = &f->insns[next];
                int64_t s = 0;

                unsigned latch_narrow = 0;
                bool latch_signed = false;

                if (addp->op == vir::Op::Ext && addp->type == vir::Type::I32 &&
                    VIR_INSN_FLAG_WIDTH_LOG2(addp->flags) < 2) {
                    latch_narrow = 8u << VIR_INSN_FLAG_WIDTH_LOG2(addp->flags);
                    latch_signed = (addp->flags & vir::VirInsnFlagMs) != 0;
                    addp = &f->insns[addp->a];
                }
                /* (every latch steps the counter the same way: a plain sum is not a narrow one) */
                if (latched && (latch_narrow != loop->narrow ||
                                latch_signed != loop->narrow_signed))
                    counts = false;
                loop->narrow = latch_narrow;
                loop->narrow_signed = latch_signed;
                latched = true;
                const vir::Insn &add = *addp;
                counts = counts && f->insns[lt].op == vir::Op::Br &&
                         add.op == vir::Op::Add && add.a == p &&
                         vir::alias::integer_constant(f, add.b, &s) &&
                         (!step_value || s == step);
                step = s;
                step_value = next;
            }
            /* (a test of the counter extended from its own width reads the same value) */
            uint32_t tested_value = compare.a;
            const vir::Insn &tested = f->insns[tested_value];

            if (loop->narrow && tested.op == vir::Op::Ext &&
                tested.type == vir::Type::I32 &&
                8u << VIR_INSN_FLAG_WIDTH_LOG2(tested.flags) == loop->narrow &&
                ((tested.flags & vir::VirInsnFlagMs) != 0) ==
                    loop->narrow_signed)
                tested_value = tested.a;
            bool next_tested = tested_value == step_value;
            if (!counts || (tested_value != p && !next_tested))
                continue;
            loop->counter = p;
            loop->test = t;
            loop->first = first;
            loop->step = step;
            loop->next_tested = next_tested;
            if (loop->narrow && counter_at(*loop, ty, 0) != first)
                continue;
            for (uint32_t n = 0; n < UNROLL_BRANCHES_TRIPS; n++) {
                int64_t q = counter_at(*loop, ty, n + next_tested);
                bool taken =
                    compare_constants(compare.flags & 15, ty, q, bound);
                uint32_t to = f->insns[t].c;
                if (taken)
                    to = f->insns[t].b;
                if (!in_loop(*loop, to)) {
                    loop->trips = n + 1;
                    return true;
                }
            }
            return false;
        }
    }
    return false;
}

/* what the copies may hold: no straight-line loop (unroll's), within the size; the values that
   blocks outside read */
bool loop_contents(const vir::Function *f, BranchLoop *loop, bool peel)
{
    uint32_t size = 0;
    bool branches = loop->block_count > 2, calls = false;

    for (uint32_t i = 0; i < loop->block_count; i++) {
        const vir::Block *k = &f->blocks[loop->block[i]];
        /* (a block whose address is taken stays one block: a labeladdr names it) */
        if (k->flags & vir::VirBlockFlagAddr)
            return false;
        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {
            if (!copyable(f, f->insns[q]))
                return false;
            calls |= f->insns[q].op == vir::Op::Call;
        }
        size += k->insn_count;
    }
    if ((!branches && !calls && !peel) ||
        size * loop->trips > UNROLL_BRANCHES_SIZE ||
        (peel && (calls || size > PEEL_SIZE)))
        return false;
    loop->demoted_count = 0;
    /* (a value of the loop is read only where its definition dominates, so the header does) */
    for (uint32_t b = 0; b < f->block_count; b++) {
        if (!vir::block_dominates(f, loop->header, b) || in_loop(*loop, b))
            continue;
        const vir::Block *k = &f->blocks[b];
        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {
            vir::Insn in = f->insns[q];
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, const_cast<vir::Function *>(f), &in,
                                       false);
            for (uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));) {
                if (!value_in_loop(f, *loop, *o))
                    continue;
                bool known = false;
                for (uint32_t j = 0; j < loop->demoted_count; j++)
                    known |= loop->demoted[j] == *o;
                uint32_t bytes = vir::type_size(f->insns[*o].type);
                if (known)
                    continue;
                if (loop->demoted_count == UNROLL_BRANCHES_DEMOTED ||
                    vir::type_is_vector(f->insns[*o].type) ||
                    (bytes != 4 && bytes != 8))
                    return false;
                loop->demoted[loop->demoted_count++] = *o;
            }
        }
    }
    return true;
}

/* load and store flags for a value of type ty in its own slot */
uint16_t slot_access_flags(vir::Type ty)
{
    uint32_t log2 = 2;
    if (vir::type_size(ty) == 8)
        log2 = 3;
    return static_cast<uint16_t>(log2 | log2 << 4);
}

struct Copier {
    vir::Editor *ed;
    BranchLoop *loop;
    uint32_t *
        value; /* old value -> this copy's (f->scratch): itself outside the loop */
    uint32_t old_count;
    uint32_t first_block;
    uint32_t round;
    bool
        peel; /* one copy in front of the loop, which stays: its latches go to the header */
};

/* v is a value of the loop (the map marks them: the blocks move while the edit runs) */
bool loop_value(const Copier &copier, uint32_t v)
{
    return v < copier.old_count && copier.value[v] != v;
}

uint32_t copy_block_id(const Copier &copier, uint32_t round, uint32_t b)
{
    for (uint32_t i = 0; i < copier.loop->block_count; i++)
        if (copier.loop->block[i] == b)
            return copier.first_block + round * copier.loop->block_count + i;
    return b;
}

/* stores of the demoted v (defined as this copy's nv) */
void demoted_store(Copier *copier, uint32_t v, uint32_t nv)
{
    vir::Function *f = copier->ed->f;

    for (uint32_t j = 0; j < copier->loop->demoted_count; j++) {
        if (copier->loop->demoted[j] != v)
            continue;
        uint32_t at = copier->ed->insert(vir::Insn{.op = vir::Op::Slotaddr,
                                                   .type = vir::Type::Ptr,
                                                   .a = copier->loop->slot[j]},
                                         v);
        copier->ed->insert(
            vir::Insn{.op = vir::Op::Store,
                      .type = vir::Type::Void,
                      .flags = slot_access_flags(f->insns[v].type),
                      .a = at,
                      .b = nv},
            v);
    }
}

/* the open block gets this round's copy of old instruction q */
void copy_insn(Copier *copier, uint32_t q)
{
    vir::Function *f = copier->ed->f;
    const BranchLoop &loop = *copier->loop;
    vir::Insn in = f->insns[q];
    std::array<uint32_t, UNROLL_BRANCHES_LIST + 1> words;

    if (q == loop.test) {
        /* (in the last round out of the loop) */
        uint32_t to = in.c;
        if (in_loop(loop, in.b) == (copier->round + 1 < loop.trips))
            to = in.b;
        copier->value[q] = copier->ed->insert(
            vir::Insn{.op = vir::Op::Br,
                      .type = vir::Type::Void,
                      .a = copy_block_id(*copier, copier->round, to)},
            q);
        return;
    }
    if ((in.op == vir::Op::Call || in.op == vir::Op::Ret) && in.c) {
        uint32_t n = f->extra[in.c] + 1;
        for (uint32_t i = 0; i < n; i++)
            words[i] = f->extra[in.c + i];
        in.c = vir::extra_add(f, words.data(), n);
    } else if (in.op == vir::Op::Br && f->blocks[in.a].parameter_count) {
        uint32_t n = f->blocks[in.a].parameter_count;
        for (uint32_t i = 0; i < n; i++)
            words[i] = f->extra[in.c + i];
        in.c = vir::extra_add(f, words.data(), n);
    }
    vir::OperandIterator it = {};
    vir::operand_iterator_init(&it, f, &in, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        if (loop_value(*copier, *o))
            *o = copier->value[*o];
    vir::operand_iterator_init(&it, f, &in, true);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        uint32_t round = copier->round;
        /* (a peeled copy's latch goes to the loop's own header) */
        if (copier->peel && *o == loop.header)
            continue;
        /* (a latch goes to the next round's header; the last round's are not reached) */
        if (*o == loop.header && round + 1 < loop.trips)
            round++;
        *o = copy_block_id(*copier, round, *o);
    }
    copier->value[q] = copier->ed->insert(in, q);
}

/* the records before q, for the copy being made (D5a) */
void copy_debug_values(const Copier *copier, uint32_t q)
{
    vir::Function *f = copier->ed->f;

    for (uint32_t k = 0; k < copier->ed->old_debug_value_count; k++) {
        vir::DebugValue d = f->debug_values[k];

        if (d.before != q)
            continue;
        if (d.value) {
            uint32_t v = d.value;

            if (loop_value(*copier, v))
                v = copier->value[v];
            copier->ed->debug_value_add(d.variable, v);
        } else if (f->debug_value_count < VIR_MAX_DEBUG_VALUE) {
            d.before = f->insn_count;
            f->debug_values[f->debug_value_count++] = d;
        }
    }
}

bool loop_unroll(vir::Function *f, BranchLoop *loop, vir::PassContext *ctx)
{
    uint32_t old_blocks = f->block_count, old_count = f->insn_count;

    for (uint32_t v = 0; v < old_count; v++)
        f->scratch[v] = v;
    for (uint32_t i = 0; i < loop->block_count; i++) {
        const vir::Block &k = f->blocks[loop->block[i]];
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            f->scratch[v] = VIR_BLOCK_NONE;
    }
    vir::Editor ed(f);

    for (uint32_t j = 0; j < loop->demoted_count; j++) {
        loop->slot[j] = vir::slot_add(
            f, vir::type_size(f->insns[loop->demoted[j]].type),
            vir::type_size(f->insns[loop->demoted[j]].type), 0, INT64_MIN);
        if (loop->slot[j] == VIR_BLOCK_NONE)
            return false;
    }
    Copier copier{.ed = &ed,
                  .loop = loop,
                  .value = f->scratch,
                  .old_count = old_count,
                  .first_block = old_blocks};
    /* (D5a: outside the loop a record of a loop value is none: no copy's is the one) */
    for (uint32_t b = 0; b < old_blocks; b++) {
        if (in_loop(*loop, b))
            continue;
        const vir::Block &k = f->blocks[b];

        for (auto &d : common::vspan(f->debug_values, ed.old_debug_value_count))
            if (d.before >= k.first && d.before < k.first + k.insn_count &&
                d.value && loop_value(copier, d.value))
                d.value = 0;
    }
    for (uint32_t i = 0; i < loop->trips * loop->block_count; i++)
        if (ed.block_add(f->blocks[loop->block[i % loop->block_count]].flags &
                         ~vir::VirBlockFlagCold) != old_blocks + i)
            return false;
    /* the entry, to the first round's header */
    uint32_t entry_first = f->blocks[loop->entry].first,
             entry_end = entry_first + f->blocks[loop->entry].insn_count;
    ed.block_restart(loop->entry);
    for (uint32_t q = entry_first; q < entry_end; q++) {
        uint32_t n = ed.copy(q);
        if (n && f->insns[n].op == vir::Op::Br && f->insns[n].a == loop->header)
            f->insns[n].a = old_blocks;
    }
    for (copier.round = 0; copier.round < loop->trips; copier.round++)
        for (uint32_t i = 0; i < loop->block_count; i++) {
            const vir::Block old = f->blocks[loop->block[i]];

            ed.block_restart(old_blocks + copier.round * loop->block_count + i);
            for (uint32_t q = old.first; q < old.first + old.parameter_count;
                 q++)
                copier.value[q] = ed.insert(f->insns[q], q);
            if (loop->block[i] == loop->header) {
                /* (the counter is this round's constant, or that far from its start) */
                vir::Type ty = f->insns[loop->counter].type;
                if (loop->start)
                    ty = vir::Type::I64;
                auto u =
                    static_cast<uint64_t>(counter_at(*loop, ty, copier.round));
                uint32_t high = 0; /* (an i32's c is 0) */
                if (ty == vir::Type::I64)
                    high = static_cast<uint32_t>(u >> 32);
                uint32_t now =
                    ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                        .type = ty,
                                        .b = static_cast<uint32_t>(u),
                                        .c = high},
                              loop->counter);
                if (loop->start)
                    now = ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                                              .type = vir::Type::Ptr,
                                              .a = loop->start,
                                              .b = now},
                                    loop->counter);
                copier.value[loop->counter] = now;
            }
            for (uint32_t q = old.first; q < old.first + old.parameter_count;
                 q++)
                demoted_store(&copier, q, copier.value[q]);
            for (uint32_t q = old.first + old.parameter_count;
                 q < old.first + old.insn_count; q++) {
                copy_debug_values(&copier, q);
                copy_insn(&copier, q);
                demoted_store(&copier, q, copier.value[q]);
            }
        }
    /* the readers outside load what the copies stored */
    for (uint32_t b = 0; b < old_blocks; b++) {
        if (in_loop(*loop, b) || b == loop->entry)
            continue;
        const vir::Block old = f->blocks[b];
        bool reads = false;
        for (uint32_t q = old.first; q < old.first + old.insn_count && !reads;
             q++) {
            vir::Insn in = f->insns[q];
            vir::OperandIterator it = {};
            vir::operand_iterator_init(&it, f, &in, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                reads |= loop_value(copier, *o);
        }
        if (!reads)
            continue;
        ed.block_restart(b);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
            vir::Insn in = f->insns[q];
            vir::OperandIterator it = {};
            vir::operand_iterator_init(&it, f, &in, false);
            for (uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));) {
                if (!loop_value(copier, *o))
                    continue;
                for (uint32_t j = 0; j < loop->demoted_count; j++)
                    if (loop->demoted[j] == *o) {
                        vir::Type ty = f->insns[*o].type;
                        uint32_t at =
                            ed.insert(vir::Insn{.op = vir::Op::Slotaddr,
                                                .type = vir::Type::Ptr,
                                                .a = loop->slot[j]},
                                      q);
                        *o = ed.insert(vir::Insn{.op = vir::Op::Load,
                                                 .type = ty,
                                                 .flags = slot_access_flags(ty),
                                                 .a = at},
                                       q);
                    }
            }
            ed.replace(q, ed.insert(in, q));
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

/* whether v is, or is computed from, target (through at most depth operands deep) */
bool value_reaches(const vir::Function *f, uint32_t v, uint32_t target,
                   uint32_t depth)
{
    if (v == target)
        return true;
    if (!depth || v < f->constant_count || v >= f->insn_count)
        return false;
    vir::Insn in = f->insns[v];
    vir::OperandIterator it = {};

    vir::operand_iterator_init(&it, const_cast<vir::Function *>(f), &in, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        if (value_reaches(f, *o, target, depth - 1))
            return true;
    return false;
}

/* whether v is computed from a slot's address, within depth operands */
bool value_from_slot(const vir::Function *f, uint32_t v, uint32_t depth)
{
    if (f->insns[v].op == vir::Op::Slotaddr)
        return true;
    if (!depth || v < f->constant_count || v >= f->insn_count)
        return false;
    vir::Insn in = f->insns[v];
    vir::OperandIterator it = {};

    vir::operand_iterator_init(&it, const_cast<vir::Function *>(f), &in, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        if (value_from_slot(f, *o, depth - 1))
            return true;
    return false;
}

/* a loop worth one iteration in front of it: it enters with an integer constant in a header
   parameter, reads a local array at an index computed from that parameter, and branches on what
   it read (the first round's test then folds when the array's bytes are known:
   while (i <= 1) if (a[i] == b[i + 1]) i++; over two string copies) */
bool loop_peels(const vir::Function *f, const BranchLoop &loop)
{
    uint32_t et = vir::block_terminator(f, loop.entry);
    const vir::Block *k = &f->blocks[loop.header];

    if (!et || f->insns[et].op != vir::Op::Br || !k->parameter_count)
        return false;
    for (uint32_t pi = 0; pi < k->parameter_count; pi++) {
        uint32_t p = k->first + pi;
        int64_t first = 0;

        if (!vir::alias::integer_constant(f, f->extra[f->insns[et].c + pi],
                                          &first))
            continue;
        for (uint32_t i = 0; i < loop.block_count; i++) {
            const vir::Block *b = &f->blocks[loop.block[i]];

            for (uint32_t q = b->first; q < b->first + b->insn_count; q++) {
                if (f->insns[q].op != vir::Op::Load ||
                    !value_from_slot(f, f->insns[q].a, 4) ||
                    !value_reaches(f, f->insns[q].a, p, 5))
                    continue;
                for (uint32_t j = 0; j < loop.block_count; j++) {
                    uint32_t t = vir::block_terminator(f, loop.block[j]);

                    if (t && f->insns[t].op == vir::Op::Brif &&
                        value_reaches(f, f->insns[t].a, q, 12))
                        return true;
                }
            }
        }
    }
    return false;
}

/* one copy of the loop in front of it: the entry goes to the copy, whose header parameters are
   the entry's arguments, and whose latches go to the loop's own header; the exits are shared.
   What the loop defines and blocks outside read goes through slots, as in loop_unroll */
bool loop_peel(vir::Function *f, BranchLoop *loop, vir::PassContext *ctx)
{
    uint32_t old_blocks = f->block_count, old_count = f->insn_count;
    uint32_t et = vir::block_terminator(f, loop->entry);
    std::array<uint32_t, UNROLL_BRANCHES_LIST> arguments = {};
    uint32_t header_params = f->blocks[loop->header].parameter_count;

    if (header_params > UNROLL_BRANCHES_LIST)
        return false;
    for (uint32_t i = 0; i < header_params; i++)
        arguments[i] = f->extra[f->insns[et].c + i];
    for (uint32_t v = 0; v < old_count; v++)
        f->scratch[v] = v;
    for (uint32_t i = 0; i < loop->block_count; i++) {
        const vir::Block &k = f->blocks[loop->block[i]];
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            f->scratch[v] = VIR_BLOCK_NONE;
    }
    vir::Editor ed(f);

    for (uint32_t j = 0; j < loop->demoted_count; j++) {
        loop->slot[j] = vir::slot_add(
            f, vir::type_size(f->insns[loop->demoted[j]].type),
            vir::type_size(f->insns[loop->demoted[j]].type), 0, INT64_MIN);
        if (loop->slot[j] == VIR_BLOCK_NONE)
            return false;
    }
    Copier copier{.ed = &ed,
                  .loop = loop,
                  .value = f->scratch,
                  .old_count = old_count,
                  .first_block = old_blocks,
                  .round = 0,
                  .peel = true};
    for (uint32_t b = 0; b < old_blocks; b++) {
        if (in_loop(*loop, b))
            continue;
        const vir::Block &k = f->blocks[b];

        for (auto &d : common::vspan(f->debug_values, ed.old_debug_value_count))
            if (d.before >= k.first && d.before < k.first + k.insn_count &&
                d.value && loop_value(copier, d.value))
                d.value = 0;
    }
    for (uint32_t i = 0; i < loop->block_count; i++) {
        uint16_t flags =
            f->blocks[loop->block[i]].flags & ~vir::VirBlockFlagCold;

        if (ed.block_add(flags) != old_blocks + i)
            return false;
    }
    /* the entry, to the copy of the header (which has no parameters) */
    uint32_t entry_first = f->blocks[loop->entry].first,
             entry_end = entry_first + f->blocks[loop->entry].insn_count;
    ed.block_restart(loop->entry);
    for (uint32_t q = entry_first; q < entry_end; q++) {
        uint32_t n = ed.copy(q);
        if (n && f->insns[n].op == vir::Op::Br &&
            f->insns[n].a == loop->header) {
            f->insns[n].a = old_blocks;
            f->insns[n].c = 0;
        }
    }
    /* the copy */
    for (uint32_t i = 0; i < loop->block_count; i++) {
        const vir::Block old = f->blocks[loop->block[i]];

        ed.block_restart(old_blocks + i);
        if (loop->block[i] == loop->header) {
            for (uint32_t pi = 0; pi < old.parameter_count; pi++) {
                copier.value[old.first + pi] = arguments[pi];
                demoted_store(&copier, old.first + pi, arguments[pi]);
            }
        } else {
            for (uint32_t q = old.first; q < old.first + old.parameter_count;
                 q++)
                copier.value[q] = ed.insert(f->insns[q], q);
            for (uint32_t q = old.first; q < old.first + old.parameter_count;
                 q++)
                demoted_store(&copier, q, copier.value[q]);
        }
        for (uint32_t q = old.first + old.parameter_count;
             q < old.first + old.insn_count; q++) {
            copy_debug_values(&copier, q);
            copy_insn(&copier, q);
            demoted_store(&copier, q, copier.value[q]);
        }
    }
    /* the loop itself, now storing what blocks outside read, too */
    if (loop->demoted_count) {
        for (uint32_t i = 0; i < loop->block_count; i++) {
            const vir::Block old = f->blocks[loop->block[i]];

            ed.block_restart(loop->block[i]);
            std::array<uint32_t, UNROLL_BRANCHES_LIST> copied = {};

            for (uint32_t q = old.first; q < old.first + old.parameter_count;
                 q++)
                copied[q - old.first] = ed.copy(q);
            for (uint32_t q = old.first; q < old.first + old.parameter_count;
                 q++)
                demoted_store(&copier, q, copied[q - old.first]);
            for (uint32_t q = old.first + old.parameter_count;
                 q < old.first + old.insn_count; q++)
                demoted_store(&copier, q, ed.copy(q));
        }
    }
    /* the readers outside load what both stored */
    for (uint32_t b = 0; b < old_blocks; b++) {
        if (in_loop(*loop, b) || b == loop->entry)
            continue;
        const vir::Block old = f->blocks[b];
        bool reads = false;
        for (uint32_t q = old.first; q < old.first + old.insn_count && !reads;
             q++) {
            vir::Insn in = f->insns[q];
            vir::OperandIterator it = {};
            vir::operand_iterator_init(&it, f, &in, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                reads |= loop_value(copier, *o);
        }
        if (!reads)
            continue;
        ed.block_restart(b);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
            vir::Insn in = f->insns[q];
            vir::OperandIterator it = {};
            vir::operand_iterator_init(&it, f, &in, false);
            for (uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));) {
                if (!loop_value(copier, *o))
                    continue;
                for (uint32_t j = 0; j < loop->demoted_count; j++)
                    if (loop->demoted[j] == *o) {
                        vir::Type ty = f->insns[*o].type;
                        uint32_t at =
                            ed.insert(vir::Insn{.op = vir::Op::Slotaddr,
                                                .type = vir::Type::Ptr,
                                                .a = loop->slot[j]},
                                      q);
                        *o = ed.insert(vir::Insn{.op = vir::Op::Load,
                                                 .type = ty,
                                                 .flags = slot_access_flags(ty),
                                                 .a = at},
                                       q);
                    }
            }
            ed.replace(q, ed.insert(in, q));
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

} // namespace vir::branch_unrolling

namespace vir
{

bool unroll_branches_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::branch_unrolling::BranchLoop;
    using vir::branch_unrolling::PEEL_LOOPS;
    using vir::branch_unrolling::UNROLL_BRANCHES_LOOPS;
    bool any = false;

    for (uint32_t round = 0; round < UNROLL_BRANCHES_LOOPS; round++) {
        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            return any;
        BranchLoop loop;
        bool found = false;
        for (uint32_t h = 0; h < f->block_count && !found; h++)
            found = loop_blocks(f, h, &loop) &&
                    (loop_trips(f, &loop) || pointer_trips(f, &loop)) &&
                    loop_contents(f, &loop, false);
        if (!found)
            break;
        if (!loop_unroll(f, &loop, ctx))
            return any;
        any = true;
    }
    /* (a round has one way in: what the loop carried is what the round before passes) */
    if (any)
        vir::parameters_trivial_remove(f, ctx);
    for (uint32_t round = 0; round < PEEL_LOOPS; round++) {
        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            return any;
        BranchLoop branch_loop;
        bool found = false;
        for (uint32_t h = 0; h < f->block_count && !found; h++) {
            branch_loop.trips = 1;
            branch_loop.test = VIR_BLOCK_NONE;
            found = loop_blocks(f, h, &branch_loop) &&
                    loop_contents(f, &branch_loop, true) &&
                    loop_peels(f, branch_loop);
        }
        if (!found)
            break;
        if (!loop_peel(f, &branch_loop, ctx))
            return any;
        any = true;
    }
    return any;
}

} // namespace vir

namespace vir
{

/* whether a path leads from block from to block target, not passing block `blocked` (each
   block is walked once) */
static bool block_reaches(vir::Function *f, uint32_t from, uint32_t target,
                          uint32_t blocked)
{
    common::AutoFree seen = static_cast<uint8_t *>(calloc(f->block_count, 1));
    common::AutoFree stack =
        static_cast<uint32_t *>(calloc(f->block_count, sizeof(uint32_t)));
    uint32_t n = 0;

    if (!seen || !stack)
        return true;
    stack[n++] = from;
    seen[from] = 1;
    seen[blocked] = 1;
    while (n) {
        uint32_t b = stack[--n], t = vir::block_terminator(f, b);

        if (b == target)
            return true;
        if (!t)
            continue;
        vir::Insn in = f->insns[t];
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &in, true);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            if (*o < f->block_count && !seen[*o]) {
                seen[*o] = 1;
                stack[n++] = *o;
            }
    }
    return false;
}

/* a loop whose header's test is decided by the constants it is entered with is not entered: the
   entry runs the header's instructions with those constants and goes to the exit the test
   chooses (what peeling a loop in front of it leaves of the loop itself when the copy ran it to
   its end).  The header's values that blocks after read are the copies'; the loop's own blocks
   are no longer reached. */
bool loop_entry_fold_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::branch_unrolling::copyable;

    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    for (uint32_t h = 0; h < f->block_count; h++) {
        const vir::Block *k = &f->blocks[h];
        uint32_t entry = VIR_BLOCK_NONE, ht = vir::block_terminator(f, h);

        if (!k->parameter_count || k->predecessor_count < 2 || !ht ||
            f->insns[ht].op != vir::Op::Brif || k->insn_count > 32)
            continue;
        bool shaped = true;
        for (uint32_t i = 0; i < k->predecessor_count; i++) {
            uint32_t p = f->extra[k->predecessor_first + i];

            if (vir::block_dominates(f, h, p))
                continue;
            shaped &= entry == VIR_BLOCK_NONE;
            entry = p;
        }
        if (!shaped || entry == VIR_BLOCK_NONE)
            continue;
        uint32_t et = vir::block_terminator(f, entry);

        if (!et || f->insns[et].op != vir::Op::Br)
            continue;
        const vir::Insn &compare = f->insns[f->insns[ht].a];
        std::array<int64_t, 2> value = {};

        if (compare.op != vir::Op::Icmp ||
            (f->insns[compare.a].type != vir::Type::I32 &&
             f->insns[compare.a].type != vir::Type::I64))
            continue;
        bool known = true;
        std::array<uint32_t, 2> operand = {compare.a, compare.b};
        for (uint32_t i = 0; i < 2; i++) {
            uint32_t o = operand[i];

            if (vir::alias::integer_constant(f, o, &value[i]))
                continue;
            if (o >= k->first && o < k->first + k->parameter_count &&
                vir::alias::integer_constant(
                    f, f->extra[f->insns[et].c + (o - k->first)], &value[i]))
                continue;
            known = false;
        }
        for (uint32_t q = k->first; q < k->first + k->insn_count && known; q++)
            known = copyable(f, f->insns[q]) && f->insns[q].op != vir::Op::Call;
        if (!known)
            continue;
        bool taken = compare_constants(
            compare.flags & 15, f->insns[compare.a].type, value[0], value[1]);
        uint32_t to = f->insns[ht].c;

        if (taken)
            to = f->insns[ht].b;
        if (to >= f->block_count || f->blocks[to].parameter_count ||
            f->blocks[to].predecessor_count != 1 || to == h ||
            block_reaches(f, to, h, entry))
            continue;
        for (uint32_t v = 0; v < f->insn_count; v++)
            f->scratch[v] = v;
        vir::Editor ed(f);
        uint32_t first = f->blocks[entry].first,
                 end = first + f->blocks[entry].insn_count;

        ed.block_restart(entry);
        for (uint32_t q = first; q < end; q++) {
            if (q == et)
                break;
            ed.copy(q);
        }
        for (uint32_t pi = 0; pi < k->parameter_count; pi++) {
            uint32_t argument = f->extra[f->insns[et].c + pi];

            f->scratch[k->first + pi] = argument;
            ed.replace(k->first + pi, argument);
        }
        for (uint32_t q = k->first + k->parameter_count; q < ht; q++) {
            vir::Insn in = f->insns[q];
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &in, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                if (*o < f->insn_count)
                    *o = f->scratch[*o];
            f->scratch[q] = ed.insert(in, q);
            ed.replace(q, f->scratch[q]);
        }
        ed.insert(
            vir::Insn{.op = vir::Op::Br, .type = vir::Type::Void, .a = to}, et);
        ctx->changes += 1;
        return ed.finish();
    }
    return false;
}

} // namespace vir
