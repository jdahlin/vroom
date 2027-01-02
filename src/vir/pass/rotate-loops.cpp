/*
 * rotate-loops: a loop that tests first tests at its end, behind a test in front of it.
 *
 *     b0: br h(0)                              b0: brif 0 < n, g, x
 *     h(i): brif i < n, b, x                   g:  br b(0)
 *     b:  t = load s->k                 =>     b(i): t = load s->k
 *         ...                                      ...
 *         br h(i + 1)                              br h(i + 1)
 *     x:                                       h(i'): brif i' < n, l, x     l: br b(i')
 *
 * The loop is then entered without a jump to the test, and the first test often knows more: 0 < n is
 * a test of n alone (n > 0), and one of two constants (0 < 2048) is not made.  Clang does this to
 * every loop.
 *
 * The body of a `for` or `while` may not run at all, so a load in it cannot go in front of the loop:
 * the program might not have made it.  With the first test in front the body is the header, which
 * runs whenever the loop is entered, and block g is entered only then: hoist-loop-loads and
 * loop-carried-loads work on that.
 *
 * The header becomes the block of the test at the end and keeps its parameters, so the latches stay
 * as they are; behind a single latch it needs none and joins it (join-blocks).  A value of it that the loop reads is a parameter of the body, one that is read
 * behind the loop a parameter of the exit; the copy in front passes the entry's.
 *
 * A loop is rotated when
 *  - its header ends in a `brif` between the loop and an exit and holds at most
 *    ROTATE_INSNS_MAX instructions, none that writes memory, calls or is volatile;
 *  - nothing else goes to the block behind the test;
 *  - what the header computes is read only in the loop, and behind the exit when only the header goes there;
 *  - its header is short (ROTATE_SHORT_MAX instructions with the branch), or some load leaves the
 *    loop then (loop-accesses.h).
 * guard-loops makes the copy in front alone, for the loops that a load leaves then, and leaves the
 * test where it is: the passes that make a loop's addresses simple want it there, and what they
 * read has to be out of the loop first (Misc/himenobmtxpa, whose loops read a matrix's sizes for
 * each element).  The copy in front of such a loop is not made again here.
 *
 * Loops apart from each other, none's header above another's and no block next to both, are one edit:
 * an edit numbers the whole function again, which was a tenth of a compile when each loop was one.
 * An inner loop is edited a round before the one around it, up to ROTATE_ROUNDS_MAX.  Behind them
 * the blocks are put in order again: the way past a loop in front of it, its exit behind.  -fno-rotate-loops leaves the pass out.
 */
#include "block-copy.h"
#include "vir/integer-fold.h"
#include "loop-accesses.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

#include <algorithm>

namespace vir
{

namespace
{

constexpr uint32_t ROTATE_INSNS_MAX = 10, ROTATE_SHORT_MAX = 4,
                   ROTATE_VALUES_MAX = 16, ROTATE_ROUNDS_MAX = 32,
                   ROTATE_LOOPS_MAX = 32; /* of a round */
static_assert(ROTATE_VALUES_MAX + ROTATE_INSNS_MAX < BLOCK_COPY_MAX);

struct ValueList {
    std::array<uint32_t, ROTATE_VALUES_MAX> value = {};
    uint32_t count = 0;

    uint32_t find(uint32_t v) const
    {
        uint32_t i = 0;

        while (i < count && value[i] != v)
            i++;
        return i;
    }

    bool add(uint32_t v)
    {
        if (find(v) < count)
            return true;
        if (count == value.size())
            return false;
        value[count++] = v;
        return true;
    }
};

struct Rotation {
    uint32_t header = 0, before = 0, body = 0, exit = 0;
    ValueList in_body, in_exit; /* the header's values read there */
    /* the test stays in the header and only a copy goes in front (guard-loops) */
    bool guards = false;
    bool first_runs = false; /* the first test is known to go to the body */
};

/* the header's instructions may run in front of the loop as well as in it, and end in the test */
bool header_is_copyable(const vir::Function *f, uint32_t h, uint32_t t)
{
    const vir::Block &k = f->blocks[h];

    if (!t || f->insns[t].op != vir::Op::Brif ||
        t - k.first - k.parameter_count > ROTATE_INSNS_MAX ||
        k.parameter_count > ROTATE_VALUES_MAX)
        return false;
    for (uint32_t v = k.first + k.parameter_count; v < t; v++) {
        const vir::Insn &in = f->insns[v];

        if (vir::opcode_info(in.op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA |
             vir::VirEffectT))
            return false;
        if (in.op == vir::Op::Load && (in.flags & vir::VirInsnFlagVol))
            return false;
        if (in.op == vir::Op::Barrier || in.op == vir::Op::Alloca ||
            in.op == vir::Op::VaArg || in.op == vir::Op::VaStart)
            return false;
    }
    return true;
}

/* who reads the header's values, into the two lists; false: a block that neither has them as a
   parameter */
bool readers_find(const LoopAccesses &loop, Rotation *r)
{
    vir::Function *f = loop.f;
    const bool exit_is_own = f->blocks[r->exit].predecessor_count == 1;
    const vir::Block &header = f->blocks[r->header];

    for (uint32_t b = 0; b < f->block_count; b++) {
        if (b == r->header || !loop.dominates(r->header, b))
            continue; /* (a value is read where its block dominates) */
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            if (!vir::may_read_range(f->insns[v], header.first,
                                     header.insn_count))
                continue;
            vir::Insn in = f->insns[v];

            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            for (uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));) {
                if (hoist_home(&loop, *o) != r->header)
                    continue;
                if (loop.dominates(r->body, b)) {
                    if (!r->in_body.add(*o))
                        return false;
                } else if (!exit_is_own || !loop.dominates(r->exit, b) ||
                           !r->in_exit.add(*o)) {
                    return false;
                }
            }
        }
    }
    return true;
}

/* a load of the loop leaves it once the body is its header */
bool load_leaves(LoopAccesses *loop, const Rotation &r, uint32_t count)
{
    const vir::Function *f = loop->f;
    bool inner_cycle = false;

    if (!hoist_writers_collect(loop, count) ||
        !hoist_runs_mark(loop, r.header, count, r.header, &inner_cycle))
        return false;
    /* (or a store does: sink-loop-stores) */
    for (uint32_t i = 0; i < loop->writer_count; i++)
        if (hoist_store_sinks(loop, loop->writers[i], count, r.header))
            return true;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t b = loop->queue[i];
        const vir::Block &k = f->blocks[b];

        if (b == r.header || loop->runs[b] != loop->stamp ||
            (inner_cycle && b != r.body))
            continue;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            const vir::Insn &in = f->insns[v];
            std::array<uint32_t, HOIST_CHAIN_MAX> chain = {};
            bool same_round = false;
            uint32_t links = 0, root = 0;
            int64_t off = 0;
            const int64_t w = hoist_access_bytes(f, &in);

            if (in.op != vir::Op::Load || (in.flags & vir::VirInsnFlagVol) ||
                !w || !hoist_chain(loop, v, &chain, &links) ||
                !hoist_address(f, in.a, &root, &off))
                continue;
            if (hoist_bytes_unwritten(loop, root, off, w, vir::access_tag(&in)))
                return true;
            /* (loop-carried-loads runs behind the rotation) */
            if (!r.guards && !inner_cycle &&
                hoist_carried_store(loop, v, &same_round) && !same_round)
                return true;
        }
    }
    return false;
}

/* a header that is little more than the test: once more in front costs no more than the jump to a
   test at the end, and the first one often knows more (0 < n: a test of n alone) */
bool header_is_short(const vir::Function *f, const Rotation &r)
{
    const vir::Block &k = f->blocks[r.header];

    return k.insn_count - k.parameter_count <= ROTATE_SHORT_MAX;
}

/* r->guards says which of the two is asked for */
bool rotation_find(LoopAccesses *loop, uint32_t h, Rotation *r)
{
    const vir::Function *f = loop->f;
    const uint32_t count = loop->find(h, &r->before);

    if (!count)
        return false;
    const uint32_t t = vir::block_terminator(f, h);

    if (!header_is_copyable(f, h, t))
        return false;
    r->header = h;
    r->body = f->insns[t].b;
    r->exit = f->insns[t].c;
    if (loop->in_loop[r->body] != loop->stamp)
        std::swap(r->body, r->exit);
    if (loop->in_loop[r->body] != loop->stamp ||
        loop->in_loop[r->exit] == loop->stamp || r->body == h ||
        f->blocks[r->body].predecessor_count != 1 ||
        (f->blocks[r->exit].flags & vir::VirBlockFlagLpad))
        return false;
    r->first_runs = loop_first_round_runs(loop, h, r->before);
    if (r->guards)
        return !r->first_runs && load_leaves(loop, *r, count) &&
               readers_find(*loop, r);
    return (header_is_short(f, *r) || load_leaves(loop, *r, count)) &&
           readers_find(*loop, r);
}

/* the header made once more */
struct HeaderCopy : BlockCopy {
    bool goes_to_body = false; /* known */
    /* the block in front of the copy, if one is: what it stored last is what the copy loads
       (`*q = 0; while (!*q && j != 8)`) */
    const vir::Block *in_front = nullptr;

    /* the constant that `in`, renamed, is in the copy; 0: none that is known */
    uint32_t constant_of(const vir::Insn &in, uint32_t at) const
    {
        const vir::Function *f = ed->f;
        const uint32_t operands = vir::integer_operands(in);
        int64_t k = 0, k2 = 0, made = 0;

        if (in.op == vir::Op::Trunc && in.type == vir::Type::I32 &&
            vir::alias::integer_constant(f, in.a, &k))
            return ed->insert(vir::Insn{.op = vir::Op::Iconst,
                                        .type = vir::Type::I32,
                                        .b = static_cast<uint32_t>(k)},
                              at);
        /* (`4 * i < n` of the first i) */
        if (operands && vir::alias::integer_constant(f, in.a, &k) &&
            (operands == 1 || vir::alias::integer_constant(f, in.b, &k2)) &&
            vir::integer_fold(in, k, k2, &made)) {
            uint32_t high = 0;
            if (in.type == vir::Type::I64)
                high = static_cast<uint32_t>(static_cast<uint64_t>(made) >> 32);
            return ed->insert(vir::Insn{.op = vir::Op::Iconst,
                                        .type = in.type,
                                        .b = static_cast<uint32_t>(made),
                                        .c = high},
                              at);
        }
        if (in.op != vir::Op::Load || !in_front)
            return 0;
        for (uint32_t v = in_front->first + in_front->insn_count;
             v-- > in_front->first;) {
            const vir::Insn &store = f->insns[v];

            if (!vir::alias::may_write(store.op))
                continue;
            if (store.op != vir::Op::Store || store.a != in.a ||
                f->insns[store.b].type != in.type ||
                vir::alias::access_bytes(f, &store) !=
                    vir::alias::access_bytes(f, &in) ||
                vir::alias::access_bytes(f, &in) != vir::type_size(in.type) ||
                !vir::alias::integer_constant(f, store.b, &k))
                return 0;
            return store.b;
        }
        return 0;
    }

    /* the branch, or the way it always goes: a counter's first value against a constant (canon
       drops the edge's block with the other way) */
    vir::Insn decided(const vir::Insn &branch) const
    {
        const vir::Function *f = ed->f;
        const vir::Insn &test = f->insns[branch.a];
        int64_t a = 0, b = 0;

        if (vir::alias::integer_constant(f, branch.a, &a)) {
            uint32_t to = branch.b;
            if (!a)
                to = branch.c;
            return {.op = vir::Op::Br, .type = vir::Type::Void, .a = to};
        }
        if (test.op != vir::Op::Icmp ||
            !vir::alias::integer_constant(f, test.a, &a) ||
            !vir::alias::integer_constant(f, test.b, &b))
            return branch;
        uint32_t to = branch.c;
        if (vir::compare_constants(test.flags & 15u, f->insns[test.a].type, a,
                                   b))
            to = branch.b;
        return {.op = vir::Op::Br, .type = vir::Type::Void, .a = to};
    }

    /* the instructions behind the parameters at the end of the open block, the test going to `body`
       and `exit` */
    void make(const Rotation &r, uint32_t body, uint32_t exit)
    {
        for (uint32_t v = old.first + old.parameter_count;
             v < old.first + old.insn_count; v++) {
            debug_values_make(v);
            vir::Insn in = renamed(v);

            if (in.op == vir::Op::Brif) {
                if (in.b == r.body) {
                    in.b = body;
                    in.c = exit;
                } else {
                    in.b = exit;
                    in.c = body;
                }
                in = decided(in);
                if (goes_to_body)
                    in = {
                        .op = vir::Op::Br, .type = vir::Type::Void, .a = body};
            }
            constant_to_the_right(&in);
            value[v - old.first] = constant_of(in, v);
            if (!value[v - old.first])
                value[v - old.first] = ed->insert(in, v);
        }
    }

    /* 0 < n as n > 0: a compare takes a constant as its second operand */
    void constant_to_the_right(vir::Insn *in) const
    {
        int64_t k = 0;

        if (in->op != vir::Op::Icmp ||
            !vir::alias::integer_constant(ed->f, in->a, &k) ||
            vir::alias::integer_constant(ed->f, in->b, &k))
            return;
        std::swap(in->a, in->b);
        in->flags = static_cast<uint16_t>(
            (in->flags & ~15u) |
            static_cast<uint32_t>(
                vir::int_condition_swapped(vir::int_condition(in))));
    }
};

/* a new block that passes the copy's values of `list` to block `to` */
void edge_make(const HeaderCopy &copy, uint32_t block, uint32_t to,
               const ValueList &list, uint32_t at)
{
    vir::Function *f = copy.ed->f;
    std::array<uint32_t, ROTATE_VALUES_MAX> argument = {};
    uint32_t arguments = 0;

    for (uint32_t i = 0; i < list.count; i++)
        argument[i] = copy.of(list.value[i]);
    if (list.count)
        arguments = vir::extra_add(f, argument.data(), list.count);
    copy.ed->block_restart(block);
    copy.ed->insert(vir::Insn{.op = vir::Op::Br,
                              .type = vir::Type::Void,
                              .a = to,
                              .c = arguments},
                    at);
}

/* block b with a parameter for each value of `list` in front, which `parameter` names; the
   variables the header gave a value start with it there */
void block_with_parameters(HeaderCopy *copy, uint32_t b, const ValueList &list,
                           ValueList *parameter)
{
    vir::Editor *ed = copy->ed;
    vir::Function *f = ed->f;
    const vir::Block old = f->blocks[b];

    ed->block_restart(b);
    for (uint32_t i = 0; i < list.count; i++)
        parameter->add(
            ed->insert(vir::Insn{.op = vir::Op::Bparam,
                                 .type = f->insns[list.value[i]].type},
                       list.value[i]));
    for (uint32_t i = 0; i < ed->old_debug_value_count; i++) {
        vir::DebugValue d = f->debug_values[i];

        if (d.before < copy->old.first ||
            d.before >= copy->old.first + copy->old.insn_count)
            continue;
        uint32_t v = d.value;

        if (v >= copy->old.first &&
            v < copy->old.first + copy->old.insn_count) {
            const uint32_t at = list.find(v);

            v = 0;
            if (at < list.count) {
                v = parameter->value[at];
            } else {
                d.value = 0; /* (not passed: the variable has no value) */
                d.constant = vir::Insn{};
            }
        }
        copy->debug_value_make(d, v);
    }
    for (uint32_t v = old.first; v < old.first + old.insn_count; v++)
        ed->copy(v);
}

/* in edit `ed`, before which the function had old_blocks blocks: those that `loop` knows */
bool rotate(const LoopAccesses &loop, const Rotation &r, vir::Editor &ed,
            uint32_t old_blocks)
{
    vir::Function *f = loop.f;
    const uint32_t blocks = f->block_count;
    const uint32_t entry = vir::block_terminator(f, r.before),
                   test = vir::block_terminator(f, r.header);
    const vir::Block old = f->blocks[r.header], before = f->blocks[r.before];
    HeaderCopy first{{.ed = &ed, .old = old}}, last{{.ed = &ed, .old = old}};
    first.goes_to_body = r.first_runs;
    first.in_front = &before;
    ValueList body_parameter, exit_parameter;
    const uint16_t cold =
        f->blocks[r.exit].flags & uint16_t{vir::VirBlockFlagCold};

    for (uint32_t i = 0; i < old.parameter_count; i++)
        first.value[i] = f->extra[f->insns[entry].c + i];
    /* one latch: the test reads what it passes, and needs no parameters */
    bool one_latch = old.predecessor_count == 2 && !r.guards;
    for (uint32_t i = 0; i < old.predecessor_count && one_latch; i++) {
        const uint32_t p = f->extra[old.predecessor_first + i];
        vir::Insn &jump = f->insns[vir::block_terminator(f, p)];

        if (p == r.before)
            continue;
        one_latch = jump.op == vir::Op::Br;
        if (!one_latch)
            break; /* (a branch passes nothing: the header has no parameters) */
        for (uint32_t j = 0; j < old.parameter_count; j++)
            last.value[j] = f->extra[jump.c + j];
        jump.c = 0;
    }
    /* to the body from in front and from the end, to the exit from both */
    for (uint32_t i = 0; i < 4; i++) {
        uint16_t flags = 0;

        if (i & 1)
            flags = cold;
        if (ed.block_add(flags) != blocks + i)
            return false;
    }
    if (!r.guards)
        block_with_parameters(&first, r.body, r.in_body, &body_parameter);
    block_with_parameters(&first, r.exit, r.in_exit, &exit_parameter);
    ed.block_restart(r.before);
    for (uint32_t v = before.first; v < before.first + before.insn_count; v++)
        if (v != entry)
            ed.copy(v);
    first.make(r, blocks, blocks + 1);
    ed.block_restart(r.header);
    if (r.guards) {
        /* (as it was: what reads its values in the loop goes on doing so) */
        for (uint32_t i = 0; i < old.insn_count; i++)
            last.value[i] = ed.copy(old.first + i);
        vir::Insn &branch = f->insns[last.value[old.insn_count - 1]];
        if (branch.b == r.exit)
            branch.b = blocks + 3;
        else
            branch.c = blocks + 3;
        ed.block_restart(blocks);
        ed.insert(vir::Insn{.op = vir::Op::Br,
                            .type = vir::Type::Void,
                            .a = r.header,
                            .c = f->insns[entry].c},
                  entry);
        ed.block_restart(blocks + 2);
        ed.insert({.op = vir::Op::Trap, .type = vir::Type::Void}, test);
    } else {
        if (!one_latch) {
            for (uint32_t i = 0; i < old.parameter_count; i++)
                last.value[i] =
                    ed.insert(f->insns[old.first + i], old.first + i);
        }
        last.make(r, blocks + 2, blocks + 3);
        edge_make(first, blocks, r.body, r.in_body, test);
        edge_make(last, blocks + 2, r.body, r.in_body, test);
    }
    edge_make(first, blocks + 1, r.exit, r.in_exit, test);
    edge_make(last, blocks + 3, r.exit, r.in_exit, test);
    /* the readers behind the exit, by hand: the map has the body's parameters */
    for (uint32_t b = 0; b < old_blocks; b++) {
        if (b == r.header || !loop.dominates(r.exit, b) || !r.in_exit.count)
            continue;
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            if (!vir::may_read_range(f->insns[v], old.first, old.insn_count))
                continue;
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            for (uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));) {
                const uint32_t i = r.in_exit.find(*o);

                if (i < r.in_exit.count)
                    *o = exit_parameter.value[i];
            }
        }
    }
    /* (a debug value elsewhere that names a value of the header, which is no longer above it) */
    for (uint32_t i = 0; i < ed.old_debug_value_count; i++) {
        vir::DebugValue &d = f->debug_values[i];

        if (d.value < old.first || d.value >= old.first + old.insn_count)
            continue;
        uint32_t home = vir::BLOCK_NONE;
        if (d.before < ed.old_insn_count)
            home = hoist_home(&loop, d.before);
        const uint32_t at = r.in_exit.find(d.value);

        if (home < old_blocks && home != r.header &&
            loop.dominates(r.body, home) &&
            r.in_body.find(d.value) < r.in_body.count)
            continue; /* (the map) */
        if (r.guards && home == r.header)
            continue;
        if (home == r.header) {
            d.value = last.of(d.value); /* (the test is behind its value) */
            continue;
        }
        d.constant = vir::Insn{};
        if (home < old_blocks && home != r.header &&
            loop.dominates(r.exit, home) && at < r.in_exit.count) {
            d.value = exit_parameter.value[at];
        } else {
            d.value = 0;
        }
    }
    for (uint32_t i = 0; i < r.in_body.count && !r.guards; i++)
        ed.replace(r.in_body.value[i], body_parameter.value[i]);
    return true;
}

/* neither loop is in or behind the other, and no block is next to both */
bool are_apart(const LoopAccesses &loop, const Rotation &r, const Rotation &q)
{
    return !loop.dominates(r.header, q.header) &&
           !loop.dominates(q.header, r.header) && r.before != q.before &&
           r.before != q.exit && r.exit != q.before && r.exit != q.exit;
}

/* rotates or guards the loops of f, the inner ones first */
bool loops_edit(vir::Function *f, vir::PassContext *ctx, bool guards)
{
    bool changed = false;

    for (uint32_t round = 0; round < ROTATE_ROUNDS_MAX; round++) {
        if (!vir::dominators_build(f))
            return changed;
        LoopAccesses loop = {};
        std::array<Rotation, ROTATE_LOOPS_MAX> found;
        uint32_t count = 0;

        hoist_values_home(&loop, f, ctx);
        /* a later header is the inner one */
        for (uint32_t h = f->block_count; h-- > 1 && count < found.size();) {
            Rotation r{.guards = guards};

            if (rotation_find(&loop, h, &r) &&
                std::all_of(
                    found.begin(), found.begin() + count,
                    [&](const Rotation &q) { return are_apart(loop, r, q); }))
                found[count++] = r;
        }
        if (!count)
            break;
        changed = true;
        const uint32_t old_blocks = f->block_count;
        vir::Editor ed(f);

        for (uint32_t i = 0; i < count; i++)
            if (!rotate(loop, found[i], ed, old_blocks))
                return changed;
        ctx->changes += ed.changes;
        if (!ed.finish())
            return changed;
    }
    return changed;
}

} // namespace

bool guard_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    return loops_edit(f, ctx, true);
}

bool rotate_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    const bool changed = loops_edit(f, ctx, false);

    /* (the test behind a single latch; an exit is behind its loop, not among the loop's blocks,
       where the allocator would keep the loop's values over it) */
    if (changed) {
        vir::join_blocks_run(f, ctx);
        vir::blocks_reverse_postorder(f);
    }
    return changed;
}

} // namespace vir
