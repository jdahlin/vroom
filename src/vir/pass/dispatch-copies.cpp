/*
 * dispatch-copies (from -O2, not for size): each way into a short block that ends in a computed goto has the goto
 * to itself.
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
 */
#include "../vir-internal.h"
#include "block-copy.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* instructions of a block copied, its parameters and its jump among them */
constexpr uint32_t DISPATCH_COPY_MAX = 24;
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

/* b is short and does nothing but get to the function's `ibr` */
bool leads_to_dispatch(vir::Function *f, uint32_t b, uint32_t dispatch)
{
    const vir::Block &k = f->blocks[b];

    if (!b || b == dispatch || k.insn_count > DISPATCH_COPY_MAX ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr |
                    vir::VirBlockFlagCold)))
        return false;
    const vir::Insn &last = f->insns[k.first + k.insn_count - 1];
    if (last.op != vir::Op::Br || last.a != dispatch)
        return false;
    for (uint32_t v = k.first + k.parameter_count;
         v < k.first + k.insn_count - 1; v++)
        if (has_list(f, v))
            return false;
    return true;
}

/* `ways[b]` is 0 for a block that has a value another block reads: every way to that one leads through b (a loop's
   first operation), and with a copy none would */
void read_elsewhere_exclude(vir::Function *f, common::vector<uint32_t> &ways)
{
    common::Owned<common::vector<uint32_t>> block_of;

    block_of.resize(f->insn_count);
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = 0; i < f->blocks[b].insn_count; i++)
            block_of[f->blocks[b].first + i] = b;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = 0; i < f->blocks[b].insn_count; i++) {
            vir::Insn in = f->insns[f->blocks[b].first + i];
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                if (*o < f->insn_count && block_of[*o] != b)
                    ways[block_of[*o]] = 0;
        }
}

/* block `to` behind the parameters, at the end of the open block instead of `jump` to it */
void dispatch_make(vir::Editor &ed, uint32_t jump, uint32_t to)
{
    vir::Function *f = ed.f;
    vir::BlockCopy copy{.ed = &ed, .old = f->blocks[to]};
    const vir::Block &old = copy.old;
    const uint32_t last = old.first + old.insn_count - 1;
    std::array<uint32_t, vir::BLOCK_COPY_MAX> list = {};

    for (uint32_t i = 0; i < old.parameter_count; i++)
        copy.value[i] = f->extra[f->insns[jump].c + i];
    for (uint32_t v = old.first + old.parameter_count; v < last; v++) {
        copy.debug_values_make(v);
        copy.value[v - old.first] = ed.insert(copy.renamed(v), v);
    }
    copy.debug_values_make(last);
    vir::Insn in = f->insns[last];
    const uint32_t count = f->blocks[in.a].parameter_count;
    for (uint32_t i = 0; i < count; i++)
        list[i] = copy.of(f->extra[in.c + i]);
    if (count)
        in.c = vir::extra_add(f, list.data(), count);
    ed.insert(in, last);
}

} // namespace

bool dispatch_copies_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t dispatch = 0;

    if (ctx->for_size)
        return false;
    for (uint32_t b = 1; b < f->block_count && !dispatch; b++)
        if (is_dispatch(f, b))
            dispatch = b;
    if (!dispatch || f->blocks[dispatch].parameter_count > vir::BLOCK_COPY_MAX)
        return false;

    const uint32_t blocks = f->block_count;
    common::Owned<common::vector<uint32_t>> ways;
    ways.resize(blocks);
    for (uint32_t b = 0; b < blocks; b++)
        ways[b] = f->blocks[b].predecessor_count;
    read_elsewhere_exclude(f, ways);

    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t jump = vir::block_terminator(f, b);

        if (!jump || f->insns[jump].op != vir::Op::Br ||
            (old.flags & vir::VirBlockFlagCold))
            continue;
        const uint32_t to = f->insns[jump].a;
        /* (the last way left has the block) */
        if (to == b || ways[to] < 2 ||
            f->blocks[to].first >= ed.old_insn_count ||
            !leads_to_dispatch(f, to, dispatch))
            continue;
        ways[to]--;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < jump; v++)
            ed.copy(v);
        dispatch_make(ed, jump, to);
    }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
