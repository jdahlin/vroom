/*
 * delete-loops: a loop that ends and has no effect goes, as clang's loop-deletion:
 * `for (i = 0; i < n; ++i);`, a sum nothing reads.  The header branches to the loop's exit
 * instead, and canon drops what is no longer reached.  A value read after the loop is computed
 * first when the loop counts in steps of one to its bound and the value grows by the same
 * amount each round (`for (...) s += 3;`), as clang's indvars.  The amount may be computed in the
 * loop from what does not change there: the rounds of an inner loop that went
 * (Shootout/nestedloop).
 *
 * A loop here has one back edge and no cycle inside (an inner loop goes first, then the outer
 * one).  It ends: either the back edge is marked finite (the source's language lets a loop
 * without effects be taken to end, C11 6.8.5p6), or a test every round passes is on a header
 * parameter the latch advances by a constant, compared with a value from outside.
 */
#include <array>
#include <string.h>

#include "../vir-internal.h"
#include "common/vector.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t NONE = VIR_BLOCK_NONE;
/* a larger loop is left alone (has_inner_cycle recurses once per block) */
constexpr uint32_t LOOP_BLOCKS = 64;
/* header parameters read after the loop, whose final values are computed */
constexpr uint32_t FINALS = 16;

/* instructions an amount that is computed in the loop may take, and how deep they may read
   each other */
constexpr uint32_t ADDEND_INSTRUCTIONS = 16, ADDEND_DEPTH = 8;

/* a block's state in Loop::mark */
constexpr uint32_t OUTSIDE = 0, INSIDE = 1, ON_PATH = 2, DONE = 3;

/* a header parameter read after the loop, and what a round adds to it (subtracts) */
struct Final {
    uint32_t parameter = 0; /* its index */
    uint32_t addend = 0;    /* NONE: it stays as it was */
    bool subtracts = false;
    /* the ext that each round ends with, in a sum of 8 or 16 bits; 0: none */
    uint32_t extension = 0;
    /* the counter of a loop that ends when it is the bound (`p != end`): the bound */
    bool is_bound = false;
};

struct Loop {
    bool kept = false; /* found out not to go */
    uint32_t header = 0, latch = 0;
    uint32_t *mark = nullptr; /* per block */
    uint32_t *list = nullptr; /* the loop's blocks */
    uint32_t count = 0;
    uint32_t exit = NONE,
             exit_branch = 0; /* the block behind it and a br or brif to it */
    std::array<Final, FINALS> finals = {};
    uint32_t final_count = 0;
    /* with finals: the header leaves when `counter <stay> bound` fails, the counter a header
       parameter stepping by +1 or -1 */
    uint32_t counter = 0, bound = 0;
    int64_t step = 0;
    vir::IntCondition stay = vir::IntCondition::Eq;
};

uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[f->blocks[b].predecessor_first + i];
}

bool in_loop(const vir::Function *f, const Loop *loop, uint32_t v)
{
    if (v < f->constant_count)
        return false;
    for (uint32_t i = 0; i < loop->count; i++) {
        const vir::Block &k = f->blocks[loop->list[i]];

        if (v >= k.first && v < k.first + k.insn_count)
            return true;
    }
    return false;
}

/* the blocks that reach the latch without passing the header */
void loop_collect(const vir::Function *f, Loop *loop)
{
    loop->count = 0;
    loop->mark[loop->header] = INSIDE;
    loop->list[loop->count++] = loop->header;
    if (loop->latch != loop->header) {
        loop->mark[loop->latch] = INSIDE;
        loop->list[loop->count++] = loop->latch;
    }
    for (uint32_t i = 1; i < loop->count; i++) {
        uint32_t b = loop->list[i];

        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t p = predecessor(f, b, j);

            if (loop->mark[p] == OUTSIDE) {
                loop->mark[p] = INSIDE;
                loop->list[loop->count++] = p;
            }
        }
    }
}

/* whether a cycle that does not pass the header is reachable from b */
bool has_inner_cycle(vir::Function *f, Loop *loop, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);
    vir::OperandIterator it = {};

    loop->mark[b] = ON_PATH;
    vir::operand_iterator_init(&it, f, &f->insns[t], true);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        uint32_t s = *o;

        if (s == loop->header || loop->mark[s] == OUTSIDE ||
            loop->mark[s] == DONE)
            continue;
        if (loop->mark[s] == ON_PATH || has_inner_cycle(f, loop, s))
            return true;
    }
    loop->mark[b] = DONE;
    return false;
}

bool header_parameter(const vir::Function *f, const Loop *loop, uint32_t v)
{
    const vir::Block &k = f->blocks[loop->header];

    return v >= k.first && v < k.first + k.parameter_count;
}

/* whether the loop only computes, and every edge out of it goes to one block */
bool effect_free(vir::Function *f, Loop *loop)
{
    loop->exit = NONE;
    for (uint32_t i = 0; i < loop->count; i++) {
        uint32_t b = loop->list[i];
        const vir::Block &k = f->blocks[b];
        uint32_t t = vir::block_terminator(f, b);

        if (!t || (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            return false;
        for (uint32_t v = k.first + k.parameter_count; v < t; v++)
            if (f->insns[v].op != vir::Op::Nop && !vir::value_removable(f, v))
                return false;
        vir::Op op = f->insns[t].op;

        if (op != vir::Op::Br && op != vir::Op::Brif && op != vir::Op::Switch)
            return false;
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
            if (loop->mark[*o] != OUTSIDE)
                continue;
            /* (an exit with parameters is reached through a br of its own, which passes them) */
            if (loop->exit != NONE &&
                (loop->exit != *o || f->blocks[*o].parameter_count))
                return false;
            loop->exit = *o;
            loop->exit_branch = t;
        }
    }
    if (loop->exit == NONE)
        return false;
    /* what the exit is given is from before the loop, or a header parameter's final value */
    const vir::Insn &out = f->insns[loop->exit_branch];

    for (uint32_t i = 0; i < f->blocks[loop->exit].parameter_count; i++)
        if (out.op != vir::Op::Br ||
            (in_loop(f, loop, f->extra[out.c + i]) &&
             !header_parameter(f, loop, f->extra[out.c + i])))
            return false;
    return true;
}

/* v, read after the loop: false if it is not a header parameter or there are too many */
bool final_add(const vir::Function *f, Loop *loop, uint32_t v)
{
    if (!header_parameter(f, loop, v))
        return false;
    uint32_t index = v - f->blocks[loop->header].first;

    for (uint32_t j = 0; j < loop->final_count; j++)
        if (loop->finals[j].parameter == index)
            return true;
    if (loop->final_count == FINALS)
        return false;
    loop->finals[loop->final_count++] = {.parameter = index};
    return true;
}

/* marks the loop's blocks, or clears them for the next one */
void marks_set(const Loop &loop, uint32_t mark)
{
    for (uint32_t i = 0; i < loop.count; i++)
        loop.mark[loop.list[i]] = mark;
}

/* what is read after each loop of what it defines: header parameters alone, else the loop is
   `kept`.  The loops have no block in common, so one look at each operand tells it of all of them
   (Adobe-C++/simple_types_constant_folding's main has hundreds).  owner: room for a number per
   value */
void values_read_outside(vir::Function *f, common::vector<Loop> &loops,
                         uint32_t *owner)
{
    memset(owner, 0, f->insn_count * sizeof *owner);
    for (uint32_t l = 0; l < loops.size(); l++)
        for (uint32_t i = 0; i < loops[l].count; i++) {
            const vir::Block &k = f->blocks[loops[l].list[i]];
            for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
                owner[v] = l + 1;
        }
    for (const vir::Block &k : f->blocks_range()) {
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it)) {
                if (!owner[*o] || owner[*o] == owner[v])
                    continue;
                Loop &loop = loops[owner[*o] - 1];
                loop.kept = loop.kept || !final_add(f, &loop, *o);
            }
        }
    }
    for (uint32_t l = 0; l < loops.size(); l++) {
        Loop &loop = loops[l];
        const vir::Insn &out = f->insns[loop.exit_branch];

        for (uint32_t i = 0; i < f->blocks[loop.exit].parameter_count; i++) {
            const uint32_t v = f->extra[out.c + i];

            loop.kept =
                loop.kept || (owner[v] == l + 1 && !final_add(f, &loop, v));
        }
    }
}

/* whether v is header parameter p advanced: p + step, or p - step */
bool advances(const vir::Function *f, uint32_t v, uint32_t p, int64_t *step)
{
    const vir::Insn &in = f->insns[v];

    if ((in.op != vir::Op::Add && in.op != vir::Op::Sub) || in.a != p ||
        !vir::alias::integer_constant(f, in.b, step) || !*step ||
        *step == INT64_MIN)
        return false;
    if (in.op == vir::Op::Sub)
        *step = -*step;
    return true;
}

/* whether `x <stay> bound` with x advancing by step cannot hold for ever */
bool ends(vir::IntCondition stay, int64_t step, uint16_t flags)
{
    bool one = step == 1 || step == -1, nsw = flags & vir::VirInsnFlagNsw,
         nuw = flags & vir::VirInsnFlagNuw;

    switch (stay) {
    case vir::IntCondition::Ne:
        return one;
    case vir::IntCondition::Slt:
        return step > 0 && (one || nsw);
    case vir::IntCondition::Ult:
        return step > 0 && (one || nuw);
    case vir::IntCondition::Sgt:
        return step < 0 && (one || nsw);
    case vir::IntCondition::Ugt:
        return step < 0 && (one || nuw);
    case vir::IntCondition::Sle:
        return step > 0 && nsw;
    case vir::IntCondition::Sge:
        return step < 0 && nsw;
    case vir::IntCondition::Ule:
        return step > 0 && nuw;
    default: /* x >= 0 unsigned and x == bound: nothing to conclude */
        return false;
    }
}

/* whether the branch that ends b leaves the loop sooner or later */
bool exit_is_reached(const vir::Function *f, const Loop *loop, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);
    const vir::Insn &branch = f->insns[t];

    if (branch.op != vir::Op::Brif ||
        (loop->mark[branch.b] == OUTSIDE) == (loop->mark[branch.c] == OUTSIDE))
        return false;
    const vir::Insn &compare = f->insns[branch.a];

    if (compare.op != vir::Op::Icmp)
        return false;
    vir::IntCondition stay = vir::int_condition(&compare);

    if (loop->mark[branch.b] == OUTSIDE)
        stay = vir::int_condition_inverted(stay);
    const vir::Block &header = f->blocks[loop->header];
    const vir::Insn &latch = f->insns[vir::block_terminator(f, loop->latch)];

    for (uint32_t side = 0; side < 2; side++) {
        uint32_t x = compare.a, bound = compare.b;
        vir::IntCondition c = stay;

        if (side)
            x = compare.b, bound = compare.a,
            c = vir::int_condition_swapped(stay);
        if (in_loop(f, loop, bound))
            continue;
        for (uint32_t i = 0; i < header.parameter_count; i++) {
            uint32_t p = header.first + i, next = 0;
            int64_t step = 0;

            if (latch.op == vir::Op::Br)
                next = f->extra[latch.c + i];
            else
                continue;
            if ((x == p || x == next) && advances(f, next, p, &step) &&
                ends(c, step, f->insns[next].flags))
                return true;
        }
    }
    return false;
}

/* whether a block every round passes (it dominates the latch) leaves the loop in the end */
bool loop_ends(const vir::Function *f, const Loop *loop)
{
    for (uint32_t i = 0; i < loop->count; i++)
        if (vir::block_dominates(f, loop->list[i], loop->latch) &&
            exit_is_reached(f, loop, loop->list[i]))
            return true;
    return false;
}

/* the number of instructions of the loop that v takes, which computes the same every round;
   above ADDEND_INSTRUCTIONS when it does not, or may not run where the loop would not have */
uint32_t unchanging_size(vir::Function *f, const Loop *loop, uint32_t v,
                         uint32_t depth)
{
    constexpr uint32_t none = ADDEND_INSTRUCTIONS + 1;
    if (!in_loop(f, loop, v))
        return 0;
    vir::Insn &in = f->insns[v];
    const uint32_t effects =
        vir::opcode_info(in.op).effects &
        ~static_cast<uint32_t>(vir::VirEffectUf | vir::VirEffectF);

    if (!depth || effects != vir::VirEffectP || in.op == vir::Op::Bparam ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64))
        return none;
    vir::OperandIterator it = {};
    uint32_t size = 1;

    vir::operand_iterator_init(&it, f, &in, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        if (o != &in.a && o != &in.b && o != &in.c)
            return none;
        size += unchanging_size(f, loop, *o, depth - 1);
        if (size >= none)
            return none;
    }
    return size;
}

/* v, whose unchanging_size is small enough, computed at the end of the open block; header: the
   loop's as it was, which the edit has started again */
uint32_t unchanging_emit(vir::Editor &ed, const Loop *loop,
                         const vir::Block &header, uint32_t v, uint32_t at)
{
    vir::Function *f = ed.f;
    const bool in_header =
        v >= header.first && v < header.first + header.insn_count;
    if (!in_header && !in_loop(f, loop, v))
        return v;
    vir::Insn made = f->insns[v];
    const vir::OpcodeInfo &info = vir::opcode_info(made.op);
    vir::OperandIterator it = {};

    vir::operand_iterator_init(&it, f, &made, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        *o = unchanging_emit(ed, loop, header, *o, at);
    /* (it runs now also when the loop would not) */
    if (info.effects & vir::VirEffectUf)
        made.flags &= static_cast<uint16_t>(~info.flags_mask);
    return ed.insert(made, at);
}

/* v is what `extension` would make of it: a constant in its range, or its result */
bool is_extended(const vir::Function *f, uint32_t v, const vir::Insn &extension)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (in.op == vir::Op::Ext)
        return in.flags == extension.flags;
    if (!vir::alias::integer_constant(f, v, &k))
        return false;
    if (in.type == vir::Type::I32 && extension.flags & vir::VirInsnFlagMs)
        k = static_cast<int32_t>(in.b);
    const uint32_t bits = 8u << VIR_INSN_FLAG_WIDTH_LOG2(extension.flags);
    if (extension.flags & vir::VirInsnFlagMs)
        return k >= -(int64_t{1} << (bits - 1)) && k < int64_t{1} << (bits - 1);
    return k >= 0 && k < int64_t{1} << bits;
}

/* header parameter i has the range of `extension` where the loop is entered: a loop of no rounds
   leaves it as it is */
bool entered_extended(const vir::Function *f, const Loop *loop, uint32_t i,
                      const vir::Insn &extension)
{
    for (uint32_t j = 0; j < f->blocks[loop->header].predecessor_count; j++) {
        const uint32_t p = predecessor(f, loop->header, j);
        const vir::Insn &br = f->insns[vir::block_terminator(f, p)];
        if (loop->mark[p] == OUTSIDE &&
            (br.op != vir::Op::Br ||
             !is_extended(f, f->extra[br.c + i], extension)))
            return false;
    }
    return true;
}

/* what the latch adds to header parameter i each round, when it is the same every round */
bool round_addend(vir::Function *f, const Loop *loop, uint32_t i, Final *out)
{
    uint32_t p = f->blocks[loop->header].first + i;
    const vir::Insn &latch = f->insns[vir::block_terminator(f, loop->latch)];

    if (latch.op != vir::Op::Br)
        return false;
    uint32_t sum = f->extra[latch.c + i], extension = 0;
    if (f->insns[sum].op == vir::Op::Ext &&
        VIR_INSN_FLAG_WIDTH_LOG2(f->insns[sum].flags) < 2 &&
        entered_extended(f, loop, i, f->insns[sum])) {
        extension = sum;
        sum = f->insns[sum].a;
        if (sum == p) {
            out->addend = NONE;
            return true;
        }
    }
    const vir::Insn &next = f->insns[sum];
    vir::Type type = f->insns[p].type;
    const vir::Insn &from = f->insns[next.a];
    /* (the sum is extended from its low bits: the one it is made of may be too) */
    const bool from_parameter =
        next.a == p || (extension && from.op == vir::Op::Ext && from.a == p &&
                        from.flags == f->insns[extension].flags);

    if ((type != vir::Type::I32 && type != vir::Type::I64) ||
        next.type != type ||
        (next.op != vir::Op::Add && next.op != vir::Op::Sub) ||
        !from_parameter ||
        unchanging_size(f, loop, next.b, ADDEND_DEPTH) > ADDEND_INSTRUCTIONS)
        return false;
    out->addend = next.b;
    out->subtracts = next.op == vir::Op::Sub;
    out->extension = extension;
    return true;
}

/* what v is an address into, constants and offsets left out */
uint32_t address_root(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Ptradd)
        v = f->insns[v].a;
    return v;
}

/* after a loop that runs while the counter is not the bound it is the bound, for a pointer when
   both are addresses in one object */
bool ends_at_bound(const vir::Function *f, const Loop *loop)
{
    const uint32_t p = f->blocks[loop->header].first + loop->counter;
    const vir::Insn &latch = f->insns[vir::block_terminator(f, loop->latch)];

    if (loop->stay != vir::IntCondition::Ne)
        return false;
    if (f->insns[p].type != vir::Type::Ptr)
        return true;
    const uint32_t object = address_root(f, loop->bound);
    if (latch.op != vir::Op::Br ||
        address_root(f, f->extra[latch.c + loop->counter]) != p)
        return false;
    for (uint32_t j = 0; j < f->blocks[loop->header].predecessor_count; j++) {
        const uint32_t from = predecessor(f, loop->header, j);
        const vir::Insn &br = f->insns[vir::block_terminator(f, from)];
        if (loop->mark[from] == OUTSIDE &&
            (br.op != vir::Op::Br ||
             address_root(f, f->extra[br.c + loop->counter]) != object))
            return false;
    }
    return true;
}

/* whether the values read after the loop can be computed before it: the loop is left from the
   header alone, after as many rounds as its counter is from the bound */
bool finals_computable(vir::Function *f, Loop *loop)
{
    if (!loop->final_count)
        return true;
    uint32_t edges = 0;

    for (uint32_t i = 0; i < loop->count; i++) {
        uint32_t t = vir::block_terminator(f, loop->list[i]);
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            edges += loop->mark[*o] == OUTSIDE;
    }
    const vir::Insn &branch = f->insns[vir::block_terminator(f, loop->header)];

    if (edges != 1 || branch.op != vir::Op::Brif ||
        (loop->mark[branch.b] == OUTSIDE) == (loop->mark[branch.c] == OUTSIDE))
        return false;
    const vir::Insn &compare = f->insns[branch.a];

    if (compare.op != vir::Op::Icmp || in_loop(f, loop, compare.b) ||
        !header_parameter(f, loop, compare.a))
        return false;
    loop->counter = compare.a - f->blocks[loop->header].first;
    loop->bound = compare.b;
    loop->stay = vir::int_condition(&compare);
    if (loop->mark[branch.b] == OUTSIDE)
        loop->stay = vir::int_condition_inverted(loop->stay);
    bool all_bound = true;
    for (uint32_t j = 0; j < loop->final_count; j++) {
        loop->finals[j].is_bound = loop->finals[j].parameter == loop->counter &&
                                   ends_at_bound(f, loop);
        all_bound = all_bound && loop->finals[j].is_bound;
    }
    if (all_bound)
        return true;
    Final counter = {};

    if (!round_addend(f, loop, loop->counter, &counter) || counter.extension ||
        counter.addend == NONE ||
        !vir::alias::integer_constant(f, counter.addend, &loop->step) ||
        (loop->step != 1 && loop->step != -1))
        return false;
    if (counter.subtracts)
        loop->step = -loop->step;
    using enum vir::IntCondition;
    bool up = loop->step == 1 &&
              (loop->stay == Ne || loop->stay == Slt || loop->stay == Ult),
         down = loop->step == -1 &&
                (loop->stay == Ne || loop->stay == Sgt || loop->stay == Ugt);

    if (!up && !down)
        return false;
    for (uint32_t j = 0; j < loop->final_count; j++)
        if (!loop->finals[j].is_bound &&
            !round_addend(f, loop, loop->finals[j].parameter, &loop->finals[j]))
            return false;
    return true;
}

vir::Insn instruction(vir::Op op, vir::Type type, uint32_t a, uint32_t b = 0,
                      uint32_t c = 0, uint16_t flags = 0)
{
    return vir::Insn{
        .op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c};
}

/* at the end of the header, which only the entry reaches now: each value read after the loop
   is its value on entry plus the rounds times what a round adds.  entry: the parameters'
   copies */
void finals_emit(vir::Editor &ed, const Loop *loop, const vir::Block &header,
                 const std::array<uint32_t, FINALS> &entry, uint32_t counter,
                 uint32_t at)
{
    vir::Function *f = ed.f;
    bool all_bound = true;
    for (uint32_t j = 0; j < loop->final_count; j++) {
        if (loop->finals[j].is_bound)
            ed.replace(header.first + loop->finals[j].parameter, loop->bound);
        else
            all_bound = false;
    }
    if (all_bound)
        return;
    vir::Type wide = f->insns[counter].type;
    uint32_t from = counter, to = loop->bound;

    if (loop->step < 0)
        from = loop->bound, to = counter;
    uint32_t rounds = ed.insert(instruction(vir::Op::Sub, wide, to, from), at);

    if (loop->stay != vir::IntCondition::Ne) {
        uint32_t runs = ed.insert(
            instruction(vir::Op::Icmp, vir::Type::I32, counter, loop->bound, 0,
                        static_cast<uint16_t>(std::to_underlying(loop->stay))),
            at);
        uint32_t zero = ed.insert(instruction(vir::Op::Iconst, wide, 0), at);

        rounds = ed.insert(
            instruction(vir::Op::Select, wide, runs, rounds, zero), at);
    }
    for (uint32_t j = 0; j < loop->final_count; j++) {
        const Final &last = loop->finals[j];
        if (last.is_bound)
            continue;
        uint32_t p = entry[j], times = rounds;
        vir::Type type = f->insns[p].type;

        if (last.addend == NONE) {
            ed.replace(header.first + last.parameter, p);
            continue;
        }
        if (type == vir::Type::I64 && wide == vir::Type::I32)
            times =
                ed.insert(instruction(vir::Op::Ext, type, rounds, 0, 0, 2), at);
        else if (type != wide)
            times = ed.insert(instruction(vir::Op::Trunc, type, rounds), at);
        const uint32_t addend =
            unchanging_emit(ed, loop, header, last.addend, at);
        uint32_t total =
            ed.insert(instruction(vir::Op::Mul, type, times, addend), at);
        vir::Op op = vir::Op::Add;

        if (last.subtracts)
            op = vir::Op::Sub;
        uint32_t value = ed.insert(instruction(op, type, p, total), at);
        if (last.extension) {
            vir::Insn extension = f->insns[last.extension];
            extension.a = value;
            value = ed.insert(extension, at);
        }

        ed.replace(header.first + last.parameter, value);
    }
}

/* whether the language lets the loop be taken to end: its back edge is that of a source loop
   marked so (not an inner test's: that one may leave an outer loop that never ends) */
bool assumed_to_end(const vir::Function *f, const Loop *loop)
{
    const vir::Insn &latch = f->insns[vir::block_terminator(f, loop->latch)];

    return latch.op == vir::Op::Br && (latch.flags & vir::VirInsnFlagFinite);
}

/* the header passes nothing on and branches to the exit */
void loop_delete(vir::Editor &ed, const Loop *loop)
{
    vir::Function *f = ed.f;
    const vir::Insn &out = f->insns[loop->exit_branch];
    uint32_t args = 0, n = f->blocks[loop->exit].parameter_count,
             terminator = vir::block_terminator(f, loop->header);

    if (n)
        args = out.c; /* (the same values, a list of its own is not needed) */
    vir::Block header = f->blocks[loop->header];

    for (uint32_t i = 0; i < loop->count; i++)
        ed.debug_values_none(loop->list[i], false);
    ed.block_restart(loop->header);
    /* (no loop's header any more, so not one of few rounds either) */
    f->blocks[loop->header].flags &=
        static_cast<uint16_t>(~uint32_t{vir::VirBlockFlagShort});
    std::array<uint32_t, FINALS> entry = {};
    uint32_t counter = 0;

    for (uint32_t i = 0; i < header.parameter_count; i++) {
        uint32_t copy = ed.copy(header.first + i);

        if (i == loop->counter)
            counter = copy;
        for (uint32_t j = 0; j < loop->final_count; j++)
            if (loop->finals[j].parameter == i)
                entry[j] = copy;
    }
    if (loop->final_count)
        finals_emit(ed, loop, header, entry, counter, terminator);
    ed.insert(vir::Insn{.op = vir::Op::Br,
                        .type = vir::Type::Void,
                        .a = loop->exit,
                        .c = args},
              terminator);
}

/* the loops of f that end, have no effect and none inside, their blocks in `list` */
void loops_find(vir::Function *f, common::vector<Loop> &loops, uint32_t *mark,
                uint32_t *list)
{
    for (uint32_t b = 0; b < f->block_count; b++)
        mark[b] = OUTSIDE;
    for (uint32_t h = 0; h < f->block_count; h++) {
        Loop loop = {.header = h, .mark = mark, .list = list};
        uint32_t back_edges = 0;

        for (uint32_t j = 0; j < f->blocks[h].predecessor_count; j++) {
            uint32_t p = predecessor(f, h, j);

            if (vir::block_dominates(f, h, p))
                back_edges++, loop.latch = p;
        }
        if (back_edges != 1)
            continue;
        loop_collect(f, &loop);
        if (loop.count <= LOOP_BLOCKS && effect_free(f, &loop) &&
            (assumed_to_end(f, &loop) || loop_ends(f, &loop)) &&
            !has_inner_cycle(f, &loop, h)) {
            loops.push_back(loop);
            list += loop.count;
        }
        marks_set(loop, OUTSIDE);
    }
}

/* deletes the innermost loops of f that can go; how many */
uint32_t innermost_delete(vir::Function *f)
{
    if (f->insn_count > VIR_MAX_INS - f->block_count || !vir::cfg_build(f) ||
        !vir::dominators_build(f))
        return 0;
    common::Owned<common::vector<Loop>> loops;
    uint32_t *mark = vir::context_get()->auxiliary, deleted = 0;

    loops_find(f, loops, mark, f->scratch);
    if (loops.empty())
        return 0;
    values_read_outside(f, loops, f->scratch + f->block_count);
    for (Loop &loop : loops) {
        marks_set(loop, INSIDE);
        loop.kept = loop.kept || !finals_computable(f, &loop);
        marks_set(loop, OUTSIDE);
        deleted += !loop.kept;
    }
    if (!deleted)
        return 0;
    /* (it takes the marks' room, and leaves the lists alone until it is finished) */
    vir::Editor ed(f);
    for (const Loop &loop : loops)
        if (!loop.kept)
            loop_delete(ed, &loop);
    if (!ed.finish())
        return 0;
    return deleted;
}

} // namespace

bool delete_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    while (const uint32_t deleted = innermost_delete(f)) {
        ctx->changes += deleted;
        changed = true;
        /* (the loop around it reads its sum through the header's parameters, which one edge
           gives their values now) */
        parameters_trivial_remove(f, ctx);
    }
    return changed;
}

} // namespace vir
