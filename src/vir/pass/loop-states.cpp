/*
 * loop-states (from -O2): a loop that keeps a flag, which every way round leaves as it is or sets to one
 * of two numbers, becomes a loop for each: where it is in the code says what the flag is, and nothing
 * tests it.
 *
 *     br h(0)                                    br h(0)
 *     h(p): ...; brif c, x, l                    h: ...; brif c, x, h'
 *     x: brif p, y, z                    =>      x: ...; br g            (p is 0: z)
 *     y: ...; br h(0)
 *     z: ...; br h(1)                            g: ...; brif c, y, g'
 *     l: br h(p)                                 y: ...; br h            (p is 1)
 *
 * A reader that pairs up what it reads is one (`if (has) { has = false; use(kept, x); } else { has =
 * true; kept = x; }`), and so are `first` flags and quotes in a scanner.  As LLVM's jump threading, which
 * copies less where less is enough.
 *
 * What a way round passes may also be a few steps from the flag (`has = !has`).  It is seen through blocks that only hand their parameters on (Route), and such blocks
 * go: the ways meet again at the headers alone.
 *
 * Two numbers and no more: the loop of the one that it starts with has the other's inside, and with a third two
 * loops could enter each other.  What is read behind the loop must come from one of the two: only that one
 * has ways out then, and keeps the blocks that there are.  The loop has no call, and STATE_INSNS_MAX instructions
 * at most; the function grows by those once.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "condition-chain.h"
#include "natural-loop.h"
#include "port/reserve.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t STATE_BLOCKS_MAX = 32, STATE_INSNS_MAX = 48,
                   STATE_PARAMETERS_MAX = 16, STATE_LOOPS_MAX = 4,
                   RELAYS_MAX = 8;

/* where a br goes, past the blocks that only hand on what they are passed */
struct Route {
    uint32_t to = 0, count = 0;
    uint16_t flags = 0; /* of the last jump */
    std::array<uint32_t, STATE_PARAMETERS_MAX> argument = {};
};

/* one of the two loops */
struct LoopCopy {
    int64_t number = 0; /* what the flag is in it */
    std::array<bool, STATE_BLOCKS_MAX> reached = {};
    bool leaves = false; /* has a way out */
};

struct Scratch {
    uint32_t *in_loop, *queue, *uses;
    uint32_t *copy; /* per value of the loop: that of the new blocks */
};
thread_local Scratch scratch;

void scratch_reserve()
{
    if (scratch.copy)
        return;
    const auto reserve = [](uint32_t count) {
        return static_cast<uint32_t *>(port::vreserve(
            static_cast<size_t>(count) * sizeof(uint32_t), "vir: loop-states"));
    };
    scratch.in_loop = reserve(vir::MAX_BLK);
    scratch.queue = reserve(vir::MAX_BLK);
    scratch.uses = reserve(vir::MAX_INS);
    scratch.copy = reserve(vir::MAX_INS);
}

struct LoopStates {
    vir::Function *f = nullptr;
    LoopFinder finder;
    uint32_t header = 0, before = 0; /* ... and the block in front of it */
    uint32_t count = 0;
    std::array<uint32_t, STATE_BLOCKS_MAX> blocks = {}; /* in order */
    uint32_t flag = 0; /* the header's parameter */
    std::array<LoopCopy, 2> copies = {};
    uint32_t state_count = 0;

    bool in_loop(uint32_t b) const
    {
        return finder.in_loop[b] == finder.stamp;
    }
    uint32_t place(uint32_t b) const
    {
        return static_cast<uint32_t>(
            std::ranges::find(blocks.begin(), blocks.begin() + count, b) -
            blocks.begin());
    }
    bool is_relay(uint32_t b) const;
    bool route_find(uint32_t t, Route *route) const;
    void exits_add();
    bool loop_find(uint32_t h);
    bool chain_from_flag(uint32_t v, Chain *chain) const;
    bool number_passed(uint32_t v, int64_t number, int64_t *passed) const;
    int branch_decided(const vir::Insn &brif, int64_t number) const;
    bool state_add(int64_t number);
    bool state_follow(uint32_t s);
    bool is_read_behind() const;
    bool flag_find();
    bool divide(vir::PassContext *ctx);
};

/* block b does nothing but pass its parameters on, and nobody else reads them */
bool LoopStates::is_relay(uint32_t b) const
{
    const vir::Block &k = f->blocks[b];

    if (b == header || k.insn_count != k.parameter_count + 1U ||
        k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr))
        return false;
    const vir::Insn &br = f->insns[k.first + k.parameter_count];
    if (br.op != vir::Op::Br)
        return false;
    for (uint32_t i = 0; i < k.parameter_count; i++) {
        uint32_t here = 0;
        for (uint32_t j = 0; j < f->blocks[br.a].parameter_count; j++)
            here += f->extra[br.c + j] == k.first + i;
        if (here != scratch.uses[k.first + i])
            return false;
    }
    return true;
}

bool LoopStates::route_find(uint32_t t, Route *route) const
{
    const vir::Insn &first = f->insns[t];

    *route = Route{.to = first.a,
                   .count = f->blocks[first.a].parameter_count,
                   .flags = first.flags};
    if (route->count > STATE_PARAMETERS_MAX)
        return false;
    for (uint32_t i = 0; i < route->count; i++)
        route->argument[i] = f->extra[first.c + i];
    for (uint32_t steps = 0; in_loop(route->to) && is_relay(route->to);
         steps++) {
        const vir::Block &k = f->blocks[route->to];
        const vir::Insn &br = f->insns[k.first + k.parameter_count];
        const Route from = *route;

        if (steps == RELAYS_MAX)
            return false;
        *route = Route{.to = br.a,
                       .count = f->blocks[br.a].parameter_count,
                       .flags = br.flags};
        if (route->count > STATE_PARAMETERS_MAX)
            return false;
        for (uint32_t i = 0; i < route->count; i++) {
            const uint32_t v = f->extra[br.c + i];
            route->argument[i] = v;
            if (v >= k.first && v < k.first + k.parameter_count)
                route->argument[i] = from.argument[v - k.first];
        }
    }
    return true;
}

/* the blocks that only jump out of the loop with what they pass are copied with it: as many as there is room for */
void LoopStates::exits_add()
{
    const uint32_t loop_count = count;

    for (uint32_t i = 0; i < loop_count; i++) {
        const vir::Insn &last = f->insns[vir::block_terminator(f, blocks[i])];
        if (last.op != vir::Op::Brif)
            continue;
        for (const uint32_t to : {last.b, last.c}) {
            const vir::Block &k = f->blocks[to];
            if (in_loop(to) || count == STATE_BLOCKS_MAX || k.insn_count != 1 ||
                k.predecessor_count != 1 || f->insns[k.first].op != vir::Op::Br)
                continue;
            finder.in_loop[to] = finder.stamp;
            blocks[count++] = to;
        }
    }
}

/* the loop of header h, when its blocks may be copied */
bool LoopStates::loop_find(uint32_t h)
{
    uint32_t instructions = 0;

    header = h;
    count = finder.find(h, &before);
    if (!count || count > STATE_BLOCKS_MAX ||
        !vir::loop_is_plain(f, finder, count))
        return false;
    std::copy_n(finder.queue, count, blocks.begin());
    exits_add();
    std::sort(blocks.begin(), blocks.begin() + count,
              [](uint32_t x, uint32_t y) { return x < y; });
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block &k = f->blocks[blocks[i]];
        const uint32_t t = vir::block_terminator(f, blocks[i]);

        if (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr) || !t ||
            t != k.first + k.insn_count - 1 ||
            (f->insns[t].op != vir::Op::Br && f->insns[t].op != vir::Op::Brif))
            return false;
        instructions += k.insn_count - k.parameter_count - 1;
        for (uint32_t v = k.first; v < t; v++)
            if (f->insns[v].op == vir::Op::Alloca)
                return false;
    }
    return instructions <= STATE_INSNS_MAX;
}

/* the steps from the flag to v; false: v is no such value */
bool LoopStates::chain_from_flag(uint32_t v, Chain *chain) const
{
    *chain = Chain{.parameter = flag};
    while (v != flag) {
        if (v < f->constant_count || chain->count == CHAIN_MAX)
            return false;
        chain->step[chain->count++] = v;
        v = vir::chain_operand(f, f->insns[v]);
        if (!v)
            return false;
    }
    return true;
}

/* the way the branch goes when the flag is `number`: 0 or 1, the target's place; -1: not known */
int LoopStates::branch_decided(const vir::Insn &brif, int64_t number) const
{
    Chain chain;
    bool taken = false;

    if (!chain_from_flag(brif.a, &chain) ||
        !vir::chain_branches(f, chain, f->insns[brif.a].type, number, &taken))
        return -1;
    return taken ? 0 : 1;
}

/* what v, passed for the flag, is when the flag is `number`; false: not known */
bool LoopStates::number_passed(uint32_t v, int64_t number,
                               int64_t *passed) const
{
    Chain chain;

    if (vir::alias::signed_constant(f, v, passed))
        return true;
    *passed = number;
    return chain_from_flag(v, &chain) && vir::chain_value(f, chain, passed);
}

/* false: a third number */
bool LoopStates::state_add(int64_t number)
{
    for (uint32_t s = 0; s < state_count; s++)
        if (copies[s].number == number)
            return true;
    if (state_count == copies.size())
        return false;
    copies[state_count++] = LoopCopy{.number = number};
    return true;
}

/* what loop s reaches: its blocks, its ways out, and the numbers that it passes on; false: one is not known */
bool LoopStates::state_follow(uint32_t s)
{
    std::array<uint32_t, STATE_BLOCKS_MAX> work = {place(header)};
    uint32_t waiting = 1;
    LoopCopy &copy = copies[s];

    copy.reached[work[0]] = true;
    while (waiting) {
        const uint32_t b = blocks[work[--waiting]];
        const vir::Insn &last = f->insns[vir::block_terminator(f, b)];
        std::array<uint32_t, 2> to = {last.b, last.c};
        uint32_t ways = 2;
        Route route;

        if (last.op == vir::Op::Br) {
            if (!route_find(vir::block_terminator(f, b), &route))
                return false;
            to[0] = route.to;
            ways = 1;
            const uint32_t passed =
                route.argument[flag - f->blocks[header].first];
            int64_t number = 0;
            if (route.to == header &&
                (!number_passed(passed, copy.number, &number) ||
                 !state_add(number)))
                return false;
        } else if (const int way = branch_decided(last, copy.number);
                   way >= 0) {
            to[0] = to[static_cast<uint32_t>(way)];
            ways = 1;
        }
        for (uint32_t k = 0; k < ways; k++) {
            if (!in_loop(to[k])) {
                copy.leaves = true;
                continue;
            }
            const uint32_t at = place(to[k]);
            if (to[k] == header || copy.reached[at])
                continue;
            copy.reached[at] = true;
            work[waiting++] = at;
        }
    }
    return true;
}

/* a value of the loop is read behind it */
bool LoopStates::is_read_behind() const
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        if (in_loop(b))
            continue;
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            vir::Insn in = f->insns[i];
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            for (const uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));)
                if (*o >= f->constant_count &&
                    in_loop(vir::block_holding(f, *o)))
                    return true;
        }
    }
    return false;
}

/* a parameter of the header that is such a flag, whose number decides a branch */
bool LoopStates::flag_find()
{
    const vir::Block &h = f->blocks[header];
    const vir::Insn &in = f->insns[vir::block_terminator(f, before)];

    if (h.parameter_count > STATE_PARAMETERS_MAX)
        return false;
    for (uint32_t i = 0; i < h.parameter_count; i++) {
        int64_t number = 0;
        bool decides = false;

        flag = h.first + i;
        if ((f->insns[flag].type != vir::Type::I32 &&
             f->insns[flag].type != vir::Type::I64) ||
            !vir::alias::signed_constant(f, f->extra[in.c + i], &number))
            continue;
        for (uint32_t b = 0; b < count && !decides; b++) {
            const vir::Insn &last =
                f->insns[vir::block_terminator(f, blocks[b])];
            decides =
                last.op == vir::Op::Brif && branch_decided(last, number) >= 0;
        }
        if (!decides)
            continue;
        copies = {};
        state_count = 0;
        state_add(number);
        bool known = true;
        for (uint32_t s = 0; known && s < state_count; s++)
            known = state_follow(s);
        if (known && state_count == 2 &&
            !(copies[0].leaves && copies[1].leaves && is_read_behind()))
            return true;
    }
    return false;
}

/* One of the two loops as it is made: in new blocks, or where the old ones are. */
struct LoopMaker {
    const LoopStates &loop;
    vir::Editor &ed;
    const std::array<vir::Block, STATE_BLOCKS_MAX> &old;
    const std::array<Route, STATE_BLOCKS_MAX> &routes;
    const std::array<uint32_t, STATE_BLOCKS_MAX> &made; /* the new blocks */
    uint32_t state = 0,
             stays = 0;  /* this loop, and the one in the old blocks */
    uint32_t number = 0; /* the constant that the flag is */

    bool is_new() const
    {
        return state != stays;
    }
    uint32_t of(uint32_t v) const
    {
        if (v == loop.flag)
            return number;
        return is_new() ? scratch.copy[v] : v;
    }
    /* the block that b of the loop is in loop s */
    uint32_t block_of(uint32_t b, uint32_t s) const
    {
        return s != stays && loop.in_loop(b) ? made[loop.place(b)] : b;
    }
    void jump_make(uint32_t at) const;
    void branch_make(const vir::Insn &last, uint32_t t) const;
    void debug_values_make(uint32_t v) const;
    void block_make(uint32_t at);
};

/* the br of the loop's block `at` */
void LoopMaker::jump_make(uint32_t at) const
{
    const Route &route = routes[at];
    const uint32_t first = old[loop.place(loop.header)].first;
    std::array<uint32_t, STATE_PARAMETERS_MAX> arguments = {};
    uint32_t count = 0, next = state;

    for (uint32_t i = 0; i < route.count; i++) {
        int64_t passed = 0;

        if (route.to != loop.header || first + i != loop.flag) {
            arguments[count++] = of(route.argument[i]);
            continue;
        }
        if (loop.number_passed(route.argument[i], loop.copies[state].number,
                               &passed))
            next = passed == loop.copies[0].number ? 0 : 1;
    }
    vir::Insn br = {.op = vir::Op::Br,
                    .type = vir::Type::Void,
                    .flags = route.flags,
                    .a = block_of(route.to, next)};
    if (count)
        br.c = vir::extra_add(ed.f, arguments.data(), count);
    ed.insert(br, old[at].first + old[at].insn_count - 1);
}

void LoopMaker::branch_make(const vir::Insn &last, uint32_t t) const
{
    vir::Insn in = last;
    const int way = loop.branch_decided(last, loop.copies[state].number);

    if (way >= 0) {
        in = vir::Insn{.op = vir::Op::Br,
                       .type = vir::Type::Void,
                       .a = block_of(way ? last.c : last.b, state)};
    } else {
        in.a = of(last.a);
        in.b = block_of(last.b, state);
        in.c = block_of(last.c, state);
    }
    ed.insert(in, t);
}

/* the debug values in front of v, for the new loop's instruction made next */
void LoopMaker::debug_values_make(uint32_t v) const
{
    vir::Function *f = ed.f;

    for (uint32_t i = ed.debug_value_from(v);
         i < ed.old_debug_value_count && f->debug_values[i].before == v; i++) {
        vir::DebugValue d = f->debug_values[i];

        if (d.value) {
            ed.debug_value_add(d.variable, of(d.value));
        } else {
            d.before = f->insn_count;
            vir::debug_value_push(f, d);
        }
    }
}

void LoopMaker::block_make(uint32_t at)
{
    const vir::Block &k = old[at];
    const uint32_t t = k.first + k.insn_count - 1;

    ed.block_restart(block_of(loop.blocks[at], state));
    for (uint32_t v = k.first; v < t; v++) {
        if (v == loop.flag)
            continue;
        if (!is_new()) {
            ed.copy(v);
            continue;
        }
        vir::Insn in = ed.f->insns[v];
        vir::OperandIterator it = vir::operand_iterator(ed.f, &in, false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = of(*o);
        debug_values_make(v);
        scratch.copy[v] = ed.insert(in, v);
    }
    /* (the flag's constant, where the header's parameters are behind it) */
    if (is_new())
        debug_values_make(t);
    const vir::Insn last = ed.f->insns[t];
    if (last.op == vir::Op::Br)
        jump_make(at);
    else
        branch_make(last, t);
}

bool LoopStates::divide(vir::PassContext *ctx)
{
    /* (what is behind the loop reads the values of the old blocks) */
    const uint32_t stays = copies[1].leaves && !copies[0].leaves ? 1 : 0;
    const uint32_t entry = vir::block_terminator(f, before);
    std::array<vir::Block, STATE_BLOCKS_MAX> old = {};
    std::array<uint32_t, STATE_BLOCKS_MAX> made = {};
    std::array<Route, STATE_BLOCKS_MAX> routes = {};

    for (uint32_t i = 0; i < count; i++) {
        const uint32_t t = vir::block_terminator(f, blocks[i]);

        old[i] = f->blocks[blocks[i]];
        if (f->insns[t].op == vir::Op::Br && !route_find(t, &routes[i]))
            return false;
    }
    vir::Editor ed(f);
    for (uint32_t v = 0; v < ed.old_insn_count; v++)
        scratch.copy[v] = v;
    for (uint32_t i = 0; i < count; i++)
        if (copies[1 - stays].reached[i])
            made[i] = ed.block_add(old[i].flags);
    if (ed.failed)
        return false;
    /* the block in front of the loop: its jump loses the flag, and it makes the constants (canon moves them) */
    const vir::Block front = f->blocks[before];
    std::array<uint32_t, 2> numbers = {};
    std::array<uint32_t, STATE_PARAMETERS_MAX> arguments = {};
    const uint32_t header_first = f->blocks[header].first,
                   header_parameters = f->blocks[header].parameter_count;
    uint32_t argument_count = 0;
    ed.block_restart(before);
    for (uint32_t v = front.first; v < entry; v++)
        ed.copy(v);
    for (uint32_t s = 0; s < 2; s++) {
        const auto bits = static_cast<uint64_t>(copies[s].number);
        vir::Insn constant = {.op = vir::Op::Iconst,
                              .type = f->insns[flag].type,
                              .b = static_cast<uint32_t>(bits)};
        if (constant.type == vir::Type::I64)
            constant.c = static_cast<uint32_t>(bits >> 32);
        numbers[s] = ed.insert(constant, entry);
    }
    for (uint32_t i = 0; i < header_parameters; i++)
        if (header_first + i != flag)
            arguments[argument_count++] = f->extra[f->insns[entry].c + i];
    vir::Insn jump = f->insns[entry];
    jump.a = stays ? made[place(header)] : header;
    jump.c = 0;
    if (argument_count)
        jump.c = vir::extra_add(f, arguments.data(), argument_count);
    ed.insert(jump, entry);
    for (uint32_t turn = 0; turn < 2; turn++) {
        LoopMaker maker = {.loop = *this,
                           .ed = ed,
                           .old = old,
                           .routes = routes,
                           .made = made,
                           .state = turn ? stays : 1 - stays,
                           .stays = stays};
        maker.number = numbers[maker.state];
        for (uint32_t i = 0; i < count; i++)
            if (copies[maker.state].reached[i])
                maker.block_make(i);
    }
    ed.replace(flag, numbers[stays]);
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool loop_states_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    if (ctx->for_size)
        return false;
    scratch_reserve();
    for (uint32_t round = 0; round < STATE_LOOPS_MAX; round++) {
        LoopStates loop = {.f = f,
                           .finder = {.f = f,
                                      .in_loop = scratch.in_loop,
                                      .queue = scratch.queue}};
        bool found = false;

        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            break;
        for (uint32_t b = 0; b < f->block_count; b++)
            scratch.in_loop[b] = 0;
        for (uint32_t v = 0; v < f->insn_count; v++)
            scratch.uses[v] = 0;
        for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[i], false);
            for (const uint32_t *o = nullptr;
                 (o = vir::operand_iterator_next(&it));)
                scratch.uses[*o]++;
        }
        for (uint32_t h = f->block_count; h-- > 1 && !found;)
            found = f->blocks[h].parameter_count &&
                    f->blocks[h].predecessor_count > 1 && loop.loop_find(h) &&
                    loop.flag_find();
        if (!found)
            break;
        if (!loop.divide(ctx))
            break;
        changed = true;
    }
    if (changed && !vir::is_failed())
        vir::blocks_reverse_postorder(f);
    return changed;
}

} // namespace vir
