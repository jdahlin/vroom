/*
 * tail-duplication (from -O2, not for size): a short block where ways meet is copied to the end of each.
 *
 * One that ends in a computed goto:
 *
 *     b1:  br b3 (v2)                     b1:  v7 = ptradd @targets, v2;  v8 = load.8 v7;  br b9 (v8)
 *     b2:  v4 = ...                       b2:  v4 = ...
 *          br b3 (v4)                =>        br b3 (v4)
 *     b3:  v5 = bparam                    b3:  v5 = bparam
 *          v6 = ptradd @targets, v5            v6 = ptradd @targets, v5
 *          ...;  br b9 (...)                   ...;  br b9 (...)
 *     b9:  ibr ...                        b9:  ibr ...
 *
 * (A function has one `ibr`, whose block the layout copies in place of each jump to it.)
 *
 * The processor foretells where an indirect jump goes from the jump and the branches in front of it.  Where an
 * interpreter's `if` jumps or falls through before one goto, the next operation depends on which it was, and whether
 * that is seen depended on where the block stood: CPython's recursive functions had 0.34 or 0.50 wrong guesses for the
 * same code, by whether the two ways met in the goto's own 64 bytes.  With a goto each they are two jumps.  GCC's
 * duplicate_computed_gotos copies to every predecessor; here the last jump left, or the ways that end in a branch,
 * keep the block.
 *
 * And the end of a short loop's round:
 *
 *     b1:  test x; if so, b3              b1:  test x; if so, b3
 *     b2:  ...;  br b4                    b2:  ...;  br b4
 *     b3:  ...;  br b4              =>    b3:  ...;  step i;  if i, b1, else b5
 *     b4:  step i;  if i, b1, else b5     b4:  step i;  if i, b1, else b5
 *
 * The arm guessed to be seldom stands behind the loop, and a round through it took two jumps more than the other: there
 * and back.  Where the guess is wrong, as for CPython's objects that are never freed (a negative count), every round
 * did.  Now it takes one.  As GCC does; clang does not.
 */
#include "../vir-internal.h"
#include "block-copy.h"
#include "vir/edit.h"
#include "vir/loops.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* instructions of a block copied, its parameters and its jump among them */
constexpr uint32_t DISPATCH_COPY_MAX = 24;
/* ... of the end of a loop's round: a jump is not worth more */
constexpr uint32_t ROUND_COPY_MAX = 6;
/* ... and of the whole round: in a longer one the jump is a small part */
constexpr uint32_t ROUND_MAX = 32;
/* ways into it: a switch in a loop may have hundreds */
constexpr uint32_t ROUND_WAYS_MAX = 3;
static_assert(DISPATCH_COPY_MAX <= vir::BLOCK_COPY_MAX);

bool is_dispatch(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];

    return k.insn_count == k.parameter_count + 1U &&
           f->insns[k.first + k.parameter_count].op == vir::Op::Ibr;
}

/* (one with a list, as a call, would need a list of its own) */
bool has_list(vir::Function *f, uint32_t v)
{
    vir::Insn in = f->insns[v];

    if (vir::op_is_call(in.op))
        return true;
    vir::OperandIterator it = vir::operand_iterator(f, &in, false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        if (o != &in.a && o != &in.b && o != &in.c)
            return true;
    return false;
}

/* block b has nothing but a jump and belongs to the branch in front of it */
bool is_edge(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];

    return b && k.insn_count == 1 && k.predecessor_count == 1 && !k.flags &&
           f->insns[k.first].op == vir::Op::Br;
}

/* where one way of a branch leads, behind the block of the edge */
uint32_t edge_target(const vir::Function *f, uint32_t b)
{
    return is_edge(f, b) ? f->insns[f->blocks[b].first].a : b;
}

/* b ends in the branch that begins another round of a short loop, or not */
bool ends_round(const vir::Function *f, const vir::Loops &loops, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const vir::Insn &last = f->insns[k.first + k.insn_count - 1];
    const uint32_t l = loops.inner[b];

    if (last.op != vir::Op::Brif || l == vir::BLOCK_NONE ||
        k.insn_count > ROUND_COPY_MAX || k.predecessor_count > ROUND_WAYS_MAX)
        return false;
    const vir::Loop &loop = loops.loops[l];
    if (edge_target(f, last.b) != loop.head &&
        edge_target(f, last.c) != loop.head)
        return false;
    uint32_t length = 0;
    for (uint32_t in = loop.head; in <= loop.end; in++)
        length += f->blocks[in].insn_count;
    return length <= ROUND_MAX;
}

/* b is short and does nothing but get to the function's `ibr`, or to a loop's next round */
bool is_short_end(vir::Function *f, const vir::Loops &loops, uint32_t b,
                  uint32_t dispatch)
{
    const vir::Block &k = f->blocks[b];

    if (!b || b == dispatch || k.insn_count > DISPATCH_COPY_MAX ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr |
                    vir::VirBlockFlagCold)))
        return false;
    const vir::Insn &last = f->insns[k.first + k.insn_count - 1];
    if (!(last.op == vir::Op::Br && dispatch && last.a == dispatch) &&
        !ends_round(f, loops, b))
        return false;
    for (uint32_t v = k.first + k.parameter_count;
         v < k.first + k.insn_count - 1; v++)
        if (has_list(f, v))
            return false;
    return true;
}

/* block b is the edge of a branch at the end of block `from`, and copied with it */
bool is_edge_of(const vir::Function *f, uint32_t b, uint32_t from)
{
    return is_edge(f, b) && f->extra[f->blocks[b].predecessor_first] == from;
}

/* `ways[b]` is 0 for a block that has a value another block reads: every way to that one leads through b (a loop's
   first operation), and with a copy none would */
void read_elsewhere_exclude(vir::Function *f,
                            const common::vector<uint32_t> &block_of,
                            common::vector<uint32_t> &ways)
{
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = 0; i < f->blocks[b].insn_count; i++) {
            vir::Insn in = f->insns[f->blocks[b].first + i];
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                if (*o < f->insn_count && *o >= f->constant_count &&
                    block_of[*o] != b && !is_edge_of(f, b, block_of[*o]))
                    ways[block_of[*o]] = 0;
        }
}

/* the block that the end of block b gets a copy of, 0: none */
uint32_t copied_at(vir::Function *f, const vir::Loops &loops, uint32_t b,
                   uint32_t dispatch, const common::vector<uint32_t> &ways)
{
    const uint32_t jump = vir::block_terminator(f, b);

    if (!jump || f->insns[jump].op != vir::Op::Br ||
        (f->blocks[b].flags & vir::VirBlockFlagCold))
        return 0;
    const uint32_t to = f->insns[jump].a;
    /* (the last way left has the block) */
    if (to == b || ways[to] < 2 || !is_short_end(f, loops, to, dispatch))
        return 0;
    /* (a way with nothing in it jumps to the end of the round as it would to the copy) */
    if (f->insns[vir::block_terminator(f, to)].op == vir::Op::Brif &&
        f->blocks[b].insn_count == 1)
        return 0;
    return to;
}

/* a debugger finds no value of a copied block in another one: which of the copies ran is not known there */
void debug_values_forget(vir::Function *f,
                         const common::vector<uint32_t> &block_of,
                         const common::vector<uint8_t> &copied)
{
    for (uint32_t i = 0; i < f->debug_value_count; i++) {
        vir::DebugValue &d = f->debug_values[i];

        if (d.value < f->constant_count || !copied[block_of[d.value]] ||
            block_of[d.before] == block_of[d.value])
            continue;
        d.value = 0;
        d.constant = vir::Insn{};
    }
}

/* the jump v with the copy's values, in the open block */
void jump_make(const vir::BlockCopy &copy, uint32_t v)
{
    vir::Function *f = copy.ed->f;
    vir::Insn in = f->insns[v];
    const uint32_t count = f->blocks[in.a].parameter_count;
    std::array<uint32_t, vir::BLOCK_COPY_MAX> list = {};

    for (uint32_t i = 0; i < count; i++)
        list[i] = copy.of(f->extra[in.c + i]);
    if (count)
        in.c = vir::extra_add(f, list.data(), count);
    copy.ed->insert(in, v);
}

/* block `to` behind the parameters, at the end of the open block instead of `jump` to it */
void end_make(vir::Editor &ed, uint32_t jump, uint32_t to)
{
    vir::Function *f = ed.f;
    vir::BlockCopy copy{.ed = &ed, .old = f->blocks[to]};
    const vir::Block &old = copy.old;
    const uint32_t last = old.first + old.insn_count - 1;

    for (uint32_t i = 0; i < old.parameter_count; i++)
        copy.value[i] = f->extra[f->insns[jump].c + i];
    copy.body_make(old.first + old.parameter_count);
    if (f->insns[last].op == vir::Op::Br) {
        jump_make(copy, last);
        return;
    }
    vir::Insn branch = copy.renamed(last);
    const uint32_t made = ed.insert(branch, last);
    for (uint32_t way : {branch.b, branch.c}) {
        if (!is_edge(f, way))
            continue;
        const uint32_t edge = ed.block_add(0);
        jump_make(copy, f->blocks[way].first);
        if (f->insns[made].b == way)
            f->insns[made].b = edge;
        else
            f->insns[made].c = edge;
    }
}

} // namespace

bool tail_duplication_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t dispatch = 0;

    if (ctx->for_size)
        return false;
    for (uint32_t b = 1; b < f->block_count && !dispatch; b++)
        if (is_dispatch(f, b))
            dispatch = b;
    if (f->blocks[dispatch].parameter_count > vir::BLOCK_COPY_MAX)
        return false;
    vir::Loops loops = {.loops = nullptr};
    if (!vir::loops_build(f, &loops) || (!dispatch && !loops.count))
        return false;

    const uint32_t blocks = f->block_count;
    common::Owned<common::vector<uint32_t>> ways;
    ways.resize(blocks);
    for (uint32_t b = 0; b < blocks; b++)
        ways[b] = f->blocks[b].predecessor_count;
    common::Owned<common::vector<uint32_t>> block_of;
    block_of.resize(f->insn_count);
    for (uint32_t b = 0; b < blocks; b++)
        for (uint32_t i = 0; i < f->blocks[b].insn_count; i++)
            block_of[f->blocks[b].first + i] = b;
    read_elsewhere_exclude(f, block_of, ways);

    common::Owned<common::vector<uint32_t>> target; /* per block, 0: none */
    common::Owned<common::vector<uint8_t>> copied;
    bool any = false;
    target.resize(blocks);
    copied.resize(blocks);
    for (uint32_t b = 0; b < blocks; b++) {
        const uint32_t to = copied_at(f, loops, b, dispatch, ways);
        if (!to)
            continue;
        target[b] = to;
        ways[to]--;
        copied[to] = 1;
        any = true;
    }
    if (!any)
        return false;
    debug_values_forget(f, block_of, copied);

    vir::Editor ed(f);
    /* (the ends of rounds first: a copy of one reads the blocks of its edges, which may lead to a goto) */
    for (const vir::Op end : {vir::Op::Brif, vir::Op::Br})
        for (uint32_t b = 0; b < blocks; b++) {
            const uint32_t to = target[b];
            if (!to || f->insns[vir::block_terminator(f, to)].op != end)
                continue;
            const uint32_t first = f->blocks[b].first;
            const uint32_t jump = vir::block_terminator(f, b);
            ed.block_restart(b);
            for (uint32_t v = first; v < jump; v++)
                ed.copy(v);
            end_make(ed, jump, to);
        }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
