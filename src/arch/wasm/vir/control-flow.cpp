/*
 * WebAssembly lowering: branches as structured control flow.
 *
 * A reducible function's code follows its dominator tree (Ramsey, "Beyond
 * Relooper", ICFP 2022).  A block's code is followed by the blocks it
 * dominates immediately, in reverse postorder, each after the end of a
 * `block` that the branches to it leave; a loop's header opens a `loop`,
 * which the branches back to it continue.  A block that leaves a loop comes
 * after that loop's end and not in it, so no value lives in a loop that is
 * not used there and the nesting does not grow from one loop to the next.
 *
 * The others - a loop with two entries, a computed goto, a function that
 * calls setjmp, whose second return enters in the middle - are a ladder:
 * the blocks in VIR's order in one `loop`, each after the end of its own
 * `block`; a branch forward leaves blocks, a branch back stores the target's
 * number in a local and continues the loop, whose `br_table` goes there.
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>

module codegen;

import :internal;
import :wasm_lowering;

extern "C++" {

namespace codegen::wasm
{

static constexpr uint32_t none = vir::BLOCK_NONE;

/* ---- the structure ---- */

static vir::Insn &terminator_of(const vir::Function *f, uint32_t block)
{
    const vir::Block *b = &f->blocks[block];

    return f->insns[b->first + b->insn_count - 1];
}

/* the successor the code of `block` goes on to when nothing else is asked
   for: its last jump's; none for a block whose branches are all alike */
static uint32_t last_target(const vir::Function *f, uint32_t block)
{
    const vir::Insn *in = &terminator_of(f, block);

    switch (in->op) {
    case vir::Op::Br:
        return in->a;
    case vir::Op::Brif:
        return in->c;
    case vir::Op::Invoke:
        return f->extra[in->c + 1 + f->extra[in->c]];
    default:
        return none;
    }
}

/* The branches to a block that only returns are returns: a predecessor's
   `br` with the result in a local is no shorter.  Not when the frame has to be
   put back first. */
void returns_spread(vir::Function *f)
{
    if (f->slot_count)
        return;
    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::Insn *in = &terminator_of(f, b);

        if (in->op != vir::Op::Br || in->a == b)
            continue;
        const vir::Block *target = &f->blocks[in->a];
        const vir::Insn *result = &terminator_of(f, in->a);
        const uint32_t parameters_end = target->first + target->parameter_count;

        if (result->op != vir::Op::Ret ||
            target->insn_count != target->parameter_count + 1U)
            continue;
        uint32_t count = 0;
        if (result->c)
            count = f->extra[result->c];
        if (count > 1)
            continue;
        vir::Insn jump = *result;
        if (count) {
            uint32_t value = f->extra[result->c + 1];

            if (value >= target->first && value < parameters_end)
                value = f->extra[in->c + value - target->first];
            const std::array<uint32_t, 2> list = {1, value};
            jump.c = vir::extra_add(f, list.data(), list.size());
        }
        *in = jump;
    }
}

/* the branches to a block that only branches on: to where it goes */
static void empty_blocks_skip(vir::Function *f)
{
    constexpr uint32_t longest = 8;

    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::Insn *in = &terminator_of(f, b);
        vir::OperandIterator it{};

        if (in->op != vir::Op::Br && in->op != vir::Op::Brif &&
            in->op != vir::Op::Switch)
            continue;
        it = vir::operand_iterator(f, in, true);
        while (uint32_t *target = vir::operand_iterator_next(&it))
            for (uint32_t k = 0; k < longest; k++) {
                const vir::Block *block = &f->blocks[*target];
                const vir::Insn *only = &terminator_of(f, *target);

                if (block->insn_count != 1 || block->parameter_count ||
                    only->op != vir::Op::Br ||
                    f->blocks[only->a].parameter_count)
                    break;
                *target = only->a;
            }
        if (in->op == vir::Op::Brif && in->b == in->c)
            *in = {.op = vir::Op::Br, .a = in->b};
    }
}

/* the blocks in reverse postorder, the last target of each right after it
   when it can be: order (NONE: not reached) and sequence */
static void blocks_order(Lowering *lowering)
{
    vir::Function *f = lowering->function;
    Structure *s = &lowering->structure;
    /* a block under way: which of its successors is next */
    struct Visit {
        uint32_t block, next, end;
    };
    common::vector<Visit> stack;
    common::vector<uint32_t> successors;
    auto enter = [&](uint32_t block) {
        const uint32_t first = successors.size();
        const uint32_t last = last_target(f, block);
        vir::OperandIterator it{};

        s->order[block] = 0;
        it = vir::operand_iterator(f, &terminator_of(f, block), true);
        while (const uint32_t *target = vir::operand_iterator_next(&it))
            if (*target != last)
                successors.push_back(*target);
        if (last != none)
            successors.push_back(last);
        stack.push_back(
            {.block = block, .next = first, .end = successors.size()});
    };

    s->order.assign(f->block_count, none);
    s->sequence.clear();
    enter(0);
    while (!stack.empty()) {
        Visit *top = &stack[stack.size() - 1];

        if (top->next < top->end) {
            const uint32_t target = successors[top->next++];

            if (s->order[target] == none)
                enter(target);
            continue;
        }
        s->sequence.push_back(top->block);
        stack.pop_back();
        uint32_t left = 0;
        if (!stack.empty())
            left = stack.back().end;
        successors.resize(left);
    }
    std::ranges::reverse(s->sequence);
    for (uint32_t k = 0; k < s->sequence.size(); k++)
        s->order[s->sequence[k]] = k;
    stack.release();
    successors.release();
}

/* the loops: per block the header of the innermost one it is in (its own,
   for a header), per header the one around it.  False: one with two
   entries */
static bool loops_find(Lowering *lowering)
{
    const vir::Function *f = lowering->function;
    Structure *s = &lowering->structure;
    common::vector<uint32_t> queue;
    bool reducible = true;

    s->loop.assign(f->block_count, none);
    s->loop_parent.assign(f->block_count, none);
    s->loop_depth.assign(f->block_count, 0);
    /* (an inner loop's header comes after the outer's) */
    for (uint32_t k = s->sequence.size(); k-- > 0 && reducible;) {
        const uint32_t header = s->sequence[k];
        auto add_predecessors = [&](uint32_t block, bool back) {
            const vir::Block *b = &f->blocks[block];

            for (uint32_t j = 0; j < b->predecessor_count; j++) {
                const uint32_t from = f->extra[b->predecessor_first + j];

                if (s->order[from] == none)
                    continue;
                /* (of the header: only the edges back; of a loop inside:
                   not its own edges back) */
                const bool is_back = s->order[from] >= s->order[block];
                if (is_back != back)
                    continue;
                if (is_back && !vir::block_dominates(f, block, from)) {
                    reducible = false;
                    return;
                }
                queue.push_back(from);
            }
        };

        queue.clear();
        add_predecessors(header, true);
        if (queue.empty())
            continue;
        s->loop[header] = header;
        while (!queue.empty() && reducible) {
            uint32_t block = queue.back();

            queue.pop_back();
            if (s->loop[block] == none) {
                s->loop[block] = header;
                add_predecessors(block, false);
                continue;
            }
            /* a block of a loop inside: that whole loop */
            uint32_t inner = s->loop[block];
            while (s->loop_parent[inner] != none)
                inner = s->loop_parent[inner];
            if (inner == header)
                continue;
            s->loop_parent[inner] = header;
            add_predecessors(inner, false);
        }
    }
    queue.release();
    for (const uint32_t header : s->sequence)
        if (s->loop[header] == header) {
            s->loop_depth[header] = 1;
            if (s->loop_parent[header] != none)
                s->loop_depth[header] =
                    s->loop_depth[s->loop_parent[header]] + 1;
        }
    return reducible;
}

/* whether `block` is in the loop of `header` */
static bool in_loop(const Structure *s, uint32_t header, uint32_t block)
{
    uint32_t loop = s->loop[block];

    while (loop != none && s->loop_depth[loop] > s->loop_depth[header])
        loop = s->loop_parent[loop];
    return loop == header;
}

/* where each block goes: in the code after its dominator (children), or
   after the end of the outermost loop its dominator is in and it is not
   (followers of that loop's header); both lists in the blocks' order */
static void blocks_place(Lowering *lowering)
{
    const vir::Function *f = lowering->function;
    Structure *s = &lowering->structure;

    s->first_child.assign(f->block_count, none);
    s->first_follower.assign(f->block_count, none);
    s->next_sibling.assign(f->block_count, none);
    for (uint32_t k = s->sequence.size(); k-- > 1;) {
        const uint32_t block = s->sequence[k];
        const uint32_t dominator = f->blocks[block].immediate_dominator;
        uint32_t left = none;
        for (uint32_t loop = s->loop[dominator];
             loop != none && !in_loop(s, loop, block);
             loop = s->loop_parent[loop])
            left = loop;
        uint32_t *list = &s->first_child[dominator];
        if (left != none)
            list = &s->first_follower[left];
        s->next_sibling[block] = *list;
        *list = block;
    }
}

void control_flow_analyse(Lowering *lowering)
{
    vir::Function *f = lowering->function;
    Structure *s = &lowering->structure;

    s->is_ladder = lowering->setjmp_count != 0;
    s->labels = 0;
    s->next = none;
    s->label.assign(f->block_count, none);
    for (uint32_t b = 0; b < f->block_count && !s->is_ladder; b++)
        s->is_ladder = terminator_of(f, b).op == vir::Op::Ibr;
    if (s->is_ladder)
        return;
    empty_blocks_skip(f);
    f->valid = 0; /* (returns_spread's branches, too) */
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        fail(lowering, "a malformed control flow graph");
    blocks_order(lowering);
    if (!loops_find(lowering)) {
        s->is_ladder = true;
        return;
    }
    blocks_place(lowering);
}

/* ---- the code of all blocks ---- */

static void label_open(Lowering *lowering, const char *what, uint32_t block)
{
    Structure *s = &lowering->structure;

    line(lowering, what);
    s->label[block] = s->labels++;
}

static void label_close(Lowering *lowering, const char *what, uint32_t block)
{
    Structure *s = &lowering->structure;

    line(lowering, what);
    s->label[block] = none;
    s->labels--;
}

static void ladder_lower(Lowering *lowering)
{
    Structure *s = &lowering->structure;
    const uint32_t count = lowering->function->block_count;
    common::Buffer *out = lowering->out;

    line(lowering, "loop");
    s->labels = 1;
    for (uint32_t b = count; b-- > 0;)
        label_open(lowering, "block", b);
    line_unsigned(lowering, "local.get", lowering->block_local);
    common::vtext_string_append(out, "\tbr_table\t{");
    for (uint32_t b = 0; b < count; b++) {
        common::vtext_unsigned_append(out, b);
        common::vtext_string_append(out, ", ");
    }
    /* (a number that is no block's: the last, which nothing computes) */
    common::vtext_unsigned_append(out, count - 1);
    common::vtext_string_append(out, "}\n");
    for (uint32_t b = 0; b < count; b++) {
        label_close(lowering, "end_block", b);
        block_lower(lowering, b);
    }
    line(lowering, "end_loop");
    s->labels = 0;
}

/* whether the code after `block`'s is its last target's `child`, which no
   other branch goes to: no `block` ends there */
static bool runs_into(const Lowering *lowering, uint32_t block, uint32_t child)
{
    const vir::Function *f = lowering->function;
    const Structure *s = &lowering->structure;
    const vir::Block *target = &f->blocks[child];
    uint32_t entries = 0;
    const vir::Insn *in = &terminator_of(f, block);

    /* (a loop's own branches back are to its `loop`) */
    for (uint32_t k = 0; k < target->predecessor_count; k++)
        if (s->order[f->extra[target->predecessor_first + k]] < s->order[child])
            entries++;
    if (entries != 1)
        return false;
    /* (the condition may be turned around) */
    if (in->op == vir::Op::Brif)
        return true;
    return last_target(f, block) == child;
}

void control_flow_lower(Lowering *lowering)
{
    Structure *s = &lowering->structure;
    enum class Step : uint8_t { Code, EndBlock, EndLoop };
    struct Work {
        Step step;
        uint32_t block;
    };
    /* the steps left, the next last */
    common::vector<Work> work;
    common::vector<uint32_t> siblings;
    /* a list's blocks to do after what is done now, each after the end of
       its `block`; the `block`s, the last of the list the outermost */
    auto list_open = [&](uint32_t first, bool labelled) {
        siblings.clear();
        for (uint32_t b = first; b != none; b = s->next_sibling[b])
            siblings.push_back(b);
        for (uint32_t k = siblings.size(); k-- > 0;) {
            work.push_back({.step = Step::Code, .block = siblings[k]});
            if (!k && !labelled)
                break;
            work.push_back({.step = Step::EndBlock, .block = siblings[k]});
            label_open(lowering, "block", siblings[k]);
        }
    };

    if (s->is_ladder) {
        ladder_lower(lowering);
        return;
    }
    work.push_back({.step = Step::Code, .block = 0});
    while (!work.empty()) {
        const Work now = work.back();
        const uint32_t block = now.block;

        work.pop_back();
        if (now.step == Step::EndBlock) {
            label_close(lowering, "end_block", block);
            continue;
        }
        if (now.step == Step::EndLoop) {
            label_close(lowering, "end_loop", block);
            continue;
        }
        if (s->loop[block] == block) {
            list_open(s->first_follower[block], true);
            work.push_back({.step = Step::EndLoop, .block = block});
            label_open(lowering, "loop", block);
        }
        const uint32_t child = s->first_child[block];
        const bool next = child != none && runs_into(lowering, block, child);
        list_open(child, !next);
        s->next = none;
        if (next)
            s->next = child;
        block_lower(lowering, block);
    }
    work.release();
    siblings.release();
}

/* ---- branches ---- */

/* whether the code after the block being lowered is `target`'s */
static bool falls_through(const Lowering *lowering, uint32_t target)
{
    const Structure *s = &lowering->structure;

    if (lowering->nesting)
        return false;
    if (target == s->next)
        return true;
    if (s->label[target] == none || target == lowering->block)
        return false;
    if (s->is_ladder)
        return target == lowering->block + 1;
    /* (the innermost `block` ends next, when it is the target's; not a
       loop, whose label is its start) */
    return s->next == none && s->label[target] == s->labels - 1 &&
           s->order[target] > s->order[lowering->block];
}

static uint32_t depth_of(const Lowering *lowering, uint32_t target)
{
    const Structure *s = &lowering->structure;

    return s->labels - 1 - s->label[target] + lowering->nesting;
}

/* the dispatch to the block whose number is in block_local (a ladder's
   outermost label) */
void dispatch_jump(Lowering *lowering)
{
    line_unsigned(lowering, "br",
                  lowering->structure.labels - 1 + lowering->nesting);
}

void jump(Lowering *lowering, uint32_t target)
{
    if (falls_through(lowering, target))
        return;
    if (lowering->structure.label[target] != none) {
        line_unsigned(lowering, "br", depth_of(lowering, target));
        return;
    }
    if (!lowering->structure.is_ladder)
        fail(lowering, "a branch to a block that is not open");
    line_unsigned(lowering, "i32.const", target);
    line_unsigned(lowering, "local.set", lowering->block_local);
    dispatch_jump(lowering);
}

/* the i32 on the stack nonzero: to `target`; else on */
static void jump_if(Lowering *lowering, uint32_t target)
{
    if (lowering->structure.label[target] != none) {
        line_unsigned(lowering, "br_if", depth_of(lowering, target));
        return;
    }
    line(lowering, "if");
    lowering->nesting++;
    jump(lowering, target);
    lowering->nesting--;
    line(lowering, "end_if");
}

void branch_lower(Lowering *lowering, const vir::Insn *in)
{
    condition_push(lowering, in->a);
    if (falls_through(lowering, in->b)) {
        line(lowering, "i32.eqz");
        condition_shorten(lowering);
        jump_if(lowering, in->c);
        return;
    }
    jump_if(lowering, in->b);
    jump(lowering, in->c);
}

/* ---- switch ---- */

struct SwitchLowering {
    Lowering *lowering;
    const vir::Insn *in;
    const char *type; /* the selector's */
    bool is_wide;

    vir::SwitchCase at(uint32_t k) const
    {
        return vir::switch_case_get(lowering->function, in, k);
    }

    void constant_push(uint64_t value) const
    {
        long long number = static_cast<int32_t>(value);
        if (is_wide)
            number = static_cast<long long>(value);
        common::buffer_format_append(lowering->out, "\t%s.const\t%lld\n", type,
                                     number);
    }

    void operation(const char *name) const
    {
        common::buffer_format_append(lowering->out, "\t%s.%s\n", type, name);
    }

    void compare(const vir::SwitchCase &one) const
    {
        value_push(lowering, in->a);
        constant_push(one.lo);
        if (one.lo == one.hi) {
            operation("eq");
        } else {
            operation("sub");
            constant_push(one.hi - one.lo);
            operation("le_u");
        }
        jump_if(lowering, one.block);
    }

    /* whether cases [first, end) are worth a table: half full */
    bool is_table(uint32_t first, uint32_t end) const
    {
        const uint64_t span = at(end - 1).hi - at(first).lo;
        uint64_t covered = 0;

        if (end - first < 4 || span >= 4096)
            return false;
        for (uint32_t k = first; k < end; k++) {
            vir::SwitchCase one = at(k);

            if (lowering->structure.label[one.block] == none)
                return false;
            covered += one.hi - one.lo + 1;
        }
        return lowering->structure.label[in->b] != none && covered * 2 > span;
    }

    void table(uint32_t first, uint32_t end) const
    {
        common::Buffer *out = lowering->out;
        const uint64_t low = at(first).lo, span = at(end - 1).hi - low;
        uint32_t k = first;

        value_push(lowering, in->a);
        if (low) {
            constant_push(low);
            operation("sub");
        }
        if (is_wide) {
            /* (an index past 32 bits: the default's) */
            line_unsigned(lowering, "local.tee", lowering->scratch_local);
            line(lowering, "i32.wrap_i64\n\ti32.const\t-1");
            line_unsigned(lowering, "local.get", lowering->scratch_local);
            constant_push(span);
            line(lowering, "i64.le_u\n\ti32.select");
        }
        common::vtext_string_append(out, "\tbr_table\t{");
        for (uint64_t entry = 0; entry <= span; entry++) {
            const uint64_t value = low + entry;
            uint32_t target = in->b;

            while (at(k).hi < value)
                k++;
            if (at(k).lo <= value)
                target = at(k).block;
            common::vtext_unsigned_append(out, depth_of(lowering, target));
            common::vtext_string_append(out, ", ");
        }
        common::vtext_unsigned_append(out, depth_of(lowering, in->b));
        common::vtext_string_append(out, "}\n");
    }

    /* cases [first, end): a table, a few comparisons, or by halves */
    void lower(uint32_t first, uint32_t end) const
    {
        if (is_table(first, end)) {
            table(first, end);
            return;
        }
        if (end - first <= 4) {
            for (uint32_t k = first; k < end; k++)
                compare(at(k));
            jump(lowering, in->b);
            return;
        }
        const uint32_t middle = first + (end - first) / 2;

        value_push(lowering, in->a);
        constant_push(at(middle).lo);
        operation("lt_u");
        line(lowering, "if");
        lowering->nesting++;
        lower(first, middle);
        lowering->nesting--;
        line(lowering, "end_if");
        lower(middle, end);
    }
};

void switch_lower(Lowering *lowering, const vir::Insn *in)
{
    const vir::Function *f = lowering->function;
    const bool is_wide = vir::switch_is_wide(f->insns[in->a].type);
    const char *type = "i32";
    if (is_wide)
        type = "i64";

    SwitchLowering{
        .lowering = lowering, .in = in, .type = type, .is_wide = is_wide}
        .lower(0, vir::switch_count(f, in));
}

} // namespace codegen::wasm

} // extern "C++"
