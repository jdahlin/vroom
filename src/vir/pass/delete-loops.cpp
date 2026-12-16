/*
 * delete-loops: a loop that ends and has no effect goes, as clang's loop-deletion:
 * `for (i = 0; i < n; ++i);`, a sum nothing reads.  The header branches to the loop's exit
 * instead, and canon drops what is no longer reached.  A value read after the loop is computed
 * first when the loop counts in steps of one to its bound and the value grows by the same
 * amount each round (`for (...) s += 3;`), as clang's indvars.
 *
 * A loop here has one back edge and no cycle inside (an inner loop goes first, then the outer
 * one).  It ends: either an exit is a test marked finite (the source's language lets a loop
 * without effects be taken to end, C11 6.8.5p6), or a test every round passes is on a header
 * parameter the latch advances by a constant, compared with a value from outside.
 */
#include <array>
#include "../vir-internal.h"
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

/* a block's state in Loop::mark */
constexpr uint32_t OUTSIDE = 0, INSIDE = 1, ON_PATH = 2, DONE = 3;

/* a header parameter read after the loop, and what a round adds to it (subtracts) */
struct Final {
    uint32_t parameter = 0; /* its index */
    uint32_t addend = 0;
    bool subtracts = false;
};

struct Loop {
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

bool in_loop(const vir::Function *f, const Loop *L, uint32_t v)
{
    if (v < f->constant_count)
        return false;
    for (uint32_t i = 0; i < L->count; i++) {
        const vir::Block &k = f->blocks[L->list[i]];

        if (v >= k.first && v < k.first + k.insn_count)
            return true;
    }
    return false;
}

/* the blocks that reach the latch without passing the header */
void loop_collect(const vir::Function *f, Loop *L)
{
    L->count = 0;
    L->mark[L->header] = INSIDE;
    L->list[L->count++] = L->header;
    if (L->latch != L->header) {
        L->mark[L->latch] = INSIDE;
        L->list[L->count++] = L->latch;
    }
    for (uint32_t i = 1; i < L->count; i++) {
        uint32_t b = L->list[i];

        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t p = predecessor(f, b, j);

            if (L->mark[p] == OUTSIDE) {
                L->mark[p] = INSIDE;
                L->list[L->count++] = p;
            }
        }
    }
}

/* whether a cycle that does not pass the header is reachable from b */
bool has_inner_cycle(vir::Function *f, Loop *L, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);
    vir::OperandIterator it = {};

    L->mark[b] = ON_PATH;
    vir::operand_iterator_init(&it, f, &f->insns[t], true);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        uint32_t s = *o;

        if (s == L->header || L->mark[s] == OUTSIDE || L->mark[s] == DONE)
            continue;
        if (L->mark[s] == ON_PATH || has_inner_cycle(f, L, s))
            return true;
    }
    L->mark[b] = DONE;
    return false;
}

bool header_parameter(const vir::Function *f, const Loop *L, uint32_t v)
{
    const vir::Block &k = f->blocks[L->header];

    return v >= k.first && v < k.first + k.parameter_count;
}

/* whether the loop only computes, and every edge out of it goes to one block */
bool effect_free(vir::Function *f, Loop *L)
{
    L->exit = NONE;
    for (uint32_t i = 0; i < L->count; i++) {
        uint32_t b = L->list[i];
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
            if (L->mark[*o] != OUTSIDE)
                continue;
            /* (an exit with parameters is reached through a br of its own, which passes them) */
            if (L->exit != NONE &&
                (L->exit != *o || f->blocks[*o].parameter_count))
                return false;
            L->exit = *o;
            L->exit_branch = t;
        }
    }
    if (L->exit == NONE)
        return false;
    /* what the exit is given is from before the loop, or a header parameter's final value */
    const vir::Insn &out = f->insns[L->exit_branch];

    for (uint32_t i = 0; i < f->blocks[L->exit].parameter_count; i++)
        if (out.op != vir::Op::Br ||
            (in_loop(f, L, f->extra[out.c + i]) &&
             !header_parameter(f, L, f->extra[out.c + i])))
            return false;
    return true;
}

/* v, read after the loop: false if it is not a header parameter or there are too many */
bool final_add(const vir::Function *f, Loop *L, uint32_t v)
{
    if (!header_parameter(f, L, v))
        return false;
    uint32_t index = v - f->blocks[L->header].first;

    for (uint32_t j = 0; j < L->final_count; j++)
        if (L->finals[j].parameter == index)
            return true;
    if (L->final_count == FINALS)
        return false;
    L->finals[L->final_count++] = {.parameter = index};
    return true;
}

/* what is read after the loop of what it defines: header parameters alone */
bool values_read_outside(vir::Function *f, Loop *L)
{
    L->final_count = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        if (L->mark[b] != OUTSIDE)
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                if (in_loop(f, L, *o) && !final_add(f, L, *o))
                    return false;
        }
    }
    const vir::Insn &out = f->insns[L->exit_branch];

    for (uint32_t i = 0; i < f->blocks[L->exit].parameter_count; i++) {
        uint32_t v = f->extra[out.c + i];

        if (in_loop(f, L, v) && !final_add(f, L, v))
            return false;
    }
    return true;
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

vir::IntCondition inverse(vir::IntCondition c)
{
    using enum vir::IntCondition;
    static constexpr std::array table = {Ne,  Eq,  Sge, Sgt, Sle,
                                         Slt, Uge, Ugt, Ule, Ult};

    return table[std::to_underlying(c)];
}

vir::IntCondition swapped(vir::IntCondition c)
{
    using enum vir::IntCondition;
    static constexpr std::array table = {Eq,  Ne,  Sgt, Sge, Slt,
                                         Sle, Ugt, Uge, Ult, Ule};

    return table[std::to_underlying(c)];
}

/* whether the branch that ends b leaves the loop sooner or later */
bool exit_is_reached(const vir::Function *f, const Loop *L, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);
    const vir::Insn &branch = f->insns[t];

    if (branch.op != vir::Op::Brif ||
        (L->mark[branch.b] == OUTSIDE) == (L->mark[branch.c] == OUTSIDE))
        return false;
    const vir::Insn &compare = f->insns[branch.a];

    if (compare.op != vir::Op::Icmp)
        return false;
    vir::IntCondition stay = vir::int_condition(&compare);

    if (L->mark[branch.b] == OUTSIDE)
        stay = inverse(stay);
    const vir::Block &header = f->blocks[L->header];
    const vir::Insn &latch = f->insns[vir::block_terminator(f, L->latch)];

    for (uint32_t side = 0; side < 2; side++) {
        uint32_t x = compare.a, bound = compare.b;
        vir::IntCondition c = stay;

        if (side)
            x = compare.b, bound = compare.a, c = swapped(stay);
        if (in_loop(f, L, bound))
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
bool loop_ends(const vir::Function *f, const Loop *L)
{
    for (uint32_t i = 0; i < L->count; i++)
        if (vir::block_dominates(f, L->list[i], L->latch) &&
            exit_is_reached(f, L, L->list[i]))
            return true;
    return false;
}

/* what the latch adds to header parameter i each round, when it is the same every round */
bool round_addend(const vir::Function *f, const Loop *L, uint32_t i, Final *out)
{
    uint32_t p = f->blocks[L->header].first + i;
    const vir::Insn &latch = f->insns[vir::block_terminator(f, L->latch)];

    if (latch.op != vir::Op::Br)
        return false;
    const vir::Insn &next = f->insns[f->extra[latch.c + i]];
    vir::Type type = f->insns[p].type;

    if ((type != vir::Type::I32 && type != vir::Type::I64) ||
        (next.op != vir::Op::Add && next.op != vir::Op::Sub) || next.a != p ||
        in_loop(f, L, next.b))
        return false;
    out->addend = next.b;
    out->subtracts = next.op == vir::Op::Sub;
    return true;
}

/* whether the values read after the loop can be computed before it: the loop is left from the
   header alone, after as many rounds as its counter is from the bound */
bool finals_computable(vir::Function *f, Loop *L)
{
    if (!L->final_count)
        return true;
    uint32_t edges = 0;

    for (uint32_t i = 0; i < L->count; i++) {
        uint32_t t = vir::block_terminator(f, L->list[i]);
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            edges += L->mark[*o] == OUTSIDE;
    }
    const vir::Insn &branch = f->insns[vir::block_terminator(f, L->header)];

    if (edges != 1 || branch.op != vir::Op::Brif ||
        (L->mark[branch.b] == OUTSIDE) == (L->mark[branch.c] == OUTSIDE))
        return false;
    const vir::Insn &compare = f->insns[branch.a];

    if (compare.op != vir::Op::Icmp || in_loop(f, L, compare.b) ||
        !header_parameter(f, L, compare.a))
        return false;
    L->counter = compare.a - f->blocks[L->header].first;
    L->bound = compare.b;
    L->stay = vir::int_condition(&compare);
    if (L->mark[branch.b] == OUTSIDE)
        L->stay = inverse(L->stay);
    Final counter = {};

    if (!round_addend(f, L, L->counter, &counter) ||
        !vir::alias::integer_constant(f, counter.addend, &L->step) ||
        (L->step != 1 && L->step != -1))
        return false;
    if (counter.subtracts)
        L->step = -L->step;
    using enum vir::IntCondition;
    bool up = L->step == 1 &&
              (L->stay == Ne || L->stay == Slt || L->stay == Ult),
         down = L->step == -1 &&
                (L->stay == Ne || L->stay == Sgt || L->stay == Ugt);

    if (!up && !down)
        return false;
    for (uint32_t j = 0; j < L->final_count; j++)
        if (!round_addend(f, L, L->finals[j].parameter, &L->finals[j]))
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
void finals_emit(vir::Editor &ed, const Loop *L, const vir::Block &header,
                 const std::array<uint32_t, FINALS> &entry, uint32_t counter,
                 uint32_t at)
{
    vir::Function *f = ed.f;
    vir::Type wide = f->insns[counter].type;
    uint32_t from = counter, to = L->bound;

    if (L->step < 0)
        from = L->bound, to = counter;
    uint32_t rounds = ed.insert(instruction(vir::Op::Sub, wide, to, from), at);

    if (L->stay != vir::IntCondition::Ne) {
        uint32_t runs = ed.insert(
            instruction(vir::Op::Icmp, vir::Type::I32, counter, L->bound, 0,
                        static_cast<uint16_t>(std::to_underlying(L->stay))),
            at);
        uint32_t zero = ed.insert(instruction(vir::Op::Iconst, wide, 0), at);

        rounds = ed.insert(
            instruction(vir::Op::Select, wide, runs, rounds, zero), at);
    }
    for (uint32_t j = 0; j < L->final_count; j++) {
        const Final &last = L->finals[j];
        uint32_t p = entry[j], times = rounds;
        vir::Type type = f->insns[p].type;

        if (type == vir::Type::I64 && wide == vir::Type::I32)
            times =
                ed.insert(instruction(vir::Op::Ext, type, rounds, 0, 0, 2), at);
        else if (type != wide)
            times = ed.insert(instruction(vir::Op::Trunc, type, rounds), at);
        uint32_t total =
            ed.insert(instruction(vir::Op::Mul, type, times, last.addend), at);
        vir::Op op = vir::Op::Add;

        if (last.subtracts)
            op = vir::Op::Sub;
        uint32_t value = ed.insert(instruction(op, type, p, total), at);

        ed.replace(header.first + last.parameter, value);
    }
}

/* whether a test that leaves the loop is one the language lets be taken to do so: the loop,
   having no effect, ends */
bool assumed_to_end(const vir::Function *f, const Loop *L)
{
    for (uint32_t i = 0; i < L->count; i++) {
        const vir::Insn &branch =
            f->insns[vir::block_terminator(f, L->list[i])];

        if (branch.op == vir::Op::Brif &&
            (branch.flags & vir::VirInsnFlagFinite) &&
            (L->mark[branch.b] == OUTSIDE) != (L->mark[branch.c] == OUTSIDE))
            return true;
    }
    return false;
}

/* the header passes nothing on and branches to the exit */
bool loop_delete(vir::Function *f, const Loop *L)
{
    const vir::Insn &out = f->insns[L->exit_branch];
    uint32_t args = 0, n = f->blocks[L->exit].parameter_count,
             terminator = vir::block_terminator(f, L->header);

    if (n)
        args = out.c; /* (the same values, a list of its own is not needed) */
    vir::Editor ed(f);
    vir::Block header = f->blocks[L->header];

    for (uint32_t i = 0; i < L->count; i++)
        ed.debug_values_none(L->list[i], false);
    ed.block_restart(L->header);
    std::array<uint32_t, FINALS> entry = {};
    uint32_t counter = 0;

    for (uint32_t i = 0; i < header.parameter_count; i++) {
        uint32_t copy = ed.copy(header.first + i);

        if (i == L->counter)
            counter = copy;
        for (uint32_t j = 0; j < L->final_count; j++)
            if (L->finals[j].parameter == i)
                entry[j] = copy;
    }
    if (L->final_count)
        finals_emit(ed, L, header, entry, counter, terminator);
    ed.insert(vir::Insn{.op = vir::Op::Br,
                        .type = vir::Type::Void,
                        .a = L->exit,
                        .c = args},
              terminator);
    return ed.finish();
}

/* deletes one loop of f; false when none can go */
bool delete_one(vir::Function *f)
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    Loop L = {.mark = vir::context_get()->auxiliary, .list = f->scratch};

    for (L.header = 0; L.header < f->block_count; L.header++) {
        const vir::Block &k = f->blocks[L.header];
        uint32_t back_edges = 0;

        for (uint32_t j = 0; j < k.predecessor_count; j++) {
            uint32_t p = predecessor(f, L.header, j);

            if (vir::block_dominates(f, L.header, p))
                back_edges++, L.latch = p;
        }
        if (back_edges != 1)
            continue;
        for (uint32_t b = 0; b < f->block_count; b++)
            L.mark[b] = OUTSIDE;
        loop_collect(f, &L);
        if (L.count > LOOP_BLOCKS || !effect_free(f, &L) ||
            (!assumed_to_end(f, &L) && !loop_ends(f, &L)) ||
            has_inner_cycle(f, &L, L.header) || !values_read_outside(f, &L) ||
            !finals_computable(f, &L))
            continue;
        return loop_delete(f, &L);
    }
    return false;
}

} // namespace

bool delete_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    while (delete_one(f)) {
        ctx->changes++;
        changed = true;
    }
    return changed;
}

} // namespace vir
