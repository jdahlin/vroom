/*
 * loops.cpp: two values that a loop carries round become the lanes of one.
 */
#include <algorithm>

#include "slp-internal.h"

namespace vir::slp
{

/* the uses of the header's parameters in the loop.  One behind it that is not behind `exit` counts
   as well: no lane is taken out for it */
void Slp::uses_count(const LoopFinder &finder)
{
    inside = {};
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        if (finder.in_loop[b] != finder.stamp && exit != vir::BLOCK_NONE &&
            finder.dominates(exit, b))
            continue;
        for (uint32_t v = k.first + k.parameter_count;
             v < k.first + k.insn_count; v++) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                if (*o >= parameter_first &&
                    *o < parameter_first + parameter_count)
                    inside[*o - parameter_first]++;
        }
    }
}

/* the loop of header h, when it has one latch, which ends in a `br`, and parameters to pair; the
   region is the end of the latch */
bool Slp::loop_find(LoopFinder &finder, uint32_t h)
{
    const vir::Block &k = f->blocks[h];
    uint32_t doubles = 0, floats = 0;

    if (k.parameter_count > PARAMETERS_MAX || k.predecessor_count < 2)
        return false;
    for (uint32_t i = 0; i < k.parameter_count; i++) {
        doubles += f->insns[k.first + i].type == vir::Type::F64;
        floats += f->insns[k.first + i].type == vir::Type::F32;
    }
    if ((doubles < 2 && floats < 2) || !finder.find(h, &preheader))
        return false;
    header = h;
    parameter_first = k.first, parameter_count = k.parameter_count;
    latch = exit = vir::BLOCK_NONE;
    uint32_t latches = 0;
    for (uint32_t i = 0; i < k.predecessor_count; i++) {
        const uint32_t p = f->extra[k.predecessor_first + i];
        if (finder.in_loop[p] == finder.stamp)
            latch = p, latches++;
    }
    if (latches != 1 || latch == h ||
        f->insns[vir::block_terminator(f, latch)].op != vir::Op::Br)
        return false;
    /* the block it leaves to, when that is one, entered from the loop alone */
    uint32_t leaves = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &out = f->blocks[b];
        uint32_t from = 0;
        if (finder.in_loop[b] == finder.stamp)
            continue;
        for (uint32_t i = 0; i < out.predecessor_count; i++)
            from += finder.in_loop[f->extra[out.predecessor_first + i]] ==
                    finder.stamp;
        leaves += from != 0;
        if (from && from == out.predecessor_count &&
            !(out.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            exit = b;
    }
    if (leaves != 1)
        exit = vir::BLOCK_NONE;
    uses_count(finder);

    const vir::Block &last = f->blocks[latch];
    end = first = vir::block_terminator(f, latch);
    while (first > last.first + last.parameter_count &&
           !is_boundary(f->insns[first - 1]) && end - first < REGION_MAX)
        first--;
    loop_first = k.first;
    return end - first >= 2;
}

/* what the pairs of all starts gain together, NOT_MADE: one of them is not a group */
int Slp::carried_gain()
{
    if (!starts_build(0, start_count))
        return NOT_MADE;
    for (uint32_t s = 0; s < start_count; s++) {
        const uint32_t g = group(starts[s].lanes[0]);
        if (g == NONE || groups[g].lanes != starts[s].lanes)
            return NOT_MADE;
    }
    int sum = 0;
    for (uint32_t g = 0; g < group_count; g++)
        sum += gain(groups[g]);
    return sum;
}

/* the pairs of the loop's parameters, one after the other as they gain */
bool Slp::carried_find()
{
    const uint32_t passed = f->insns[vir::block_terminator(f, latch)].c;
    std::array<bool, PARAMETERS_MAX> paired = {};
    int most = 0;

    start_count = carried_count = 0;
    pairs_grow = true;
    for (uint32_t i = 0; i < parameter_count; i++)
        for (uint32_t j = i + 1; j < parameter_count && !paired[i]; j++) {
            const vir::Type lane = f->insns[parameter_first + i].type;
            if (paired[j] || !is_float(lane) ||
                f->insns[parameter_first + j].type != lane)
                continue;
            /* (either may be the lower one) */
            Carried best;
            Start start;
            for (const auto &[low, high] :
                 std::array<std::array<uint32_t, 2>, 2>{{{i, j}, {j, i}}}) {
                const Lanes next = {f->extra[passed + low],
                                    f->extra[passed + high]};
                uint8_t negated = 0;
                if (!in_region(next[0]) || !in_region(next[1]) ||
                    next[0] == next[1] ||
                    (!operation_match(next, 2, &negated) &&
                     !are_beside(next, 2)))
                    continue;
                carried[carried_count++] = {
                    .lanes = {parameter_first + low, parameter_first + high}};
                starts[start_count++] = {.lanes = next, .count = 2};
                const int all = carried_gain();
                carried_count--, start_count--;
                if (all <= most)
                    continue;
                most = all;
                best = carried[carried_count], start = starts[start_count];
            }
            if (!start.count)
                continue;
            carried[carried_count++] = best, starts[start_count++] = start;
            paired[i] = paired[j] = true;
        }
    pairs_grow = false;
    /* those that lose go, or that the loop reads one of, and what was made of them */
    while (carried_count) {
        const bool are_made = carried_gain() != NOT_MADE;
        starts_judge();
        uint32_t kept = 0;
        for (uint32_t s = 0; s < carried_count; s++) {
            const Carried pair = carried[s];
            if (!are_made || starts[s].loses ||
                inside[pair.lanes[0] - parameter_first] != pair.read[0] ||
                inside[pair.lanes[1] - parameter_first] != pair.read[1])
                continue;
            starts[kept] = starts[s];
            carried[kept++] = pair;
        }
        if (kept == carried_count)
            return place(nullptr);
        carried_count = start_count = kept;
    }
    return false;
}

/* a `br` to the header with the pairs behind its other arguments */
void Slp::branch_make(vir::Editor *ed, const vir::Insn &branch, bool is_latch,
                      uint32_t at)
{
    const LaneBuilder make = {.ed = ed, .at = at, .goes_round = true};
    const uint32_t from = parameter_first;
    std::array<uint32_t, PARAMETERS_MAX> passed = {};
    uint32_t count = 0;

    for (uint32_t i = 0; i < parameter_count; i++) {
        bool stays = true;
        for (uint32_t s = 0; s < carried_count; s++)
            stays = stays && carried[s].lanes[0] != from + i &&
                    carried[s].lanes[1] != from + i;
        if (stays)
            passed[count++] = ed->resolve(f->extra[branch.c + i]);
    }
    for (uint32_t s = 0; s < carried_count; s++) {
        if (is_latch) {
            passed[count++] = groups[group(starts[s].lanes[0])].value;
            continue;
        }
        const uint32_t x = f->extra[branch.c + carried[s].lanes[0] - from],
                       y = f->extra[branch.c + carried[s].lanes[1] - from];
        const vir::Type type = vector_type(f->insns[x].type);
        passed[count++] = make.pair(ed->resolve(x), ed->resolve(y), type);
    }
    make.insn(branch.op, branch.type, branch.a, branch.b,
              vir::extra_add(f, passed.data(), count), branch.flags);
}

/* the parameters, what is passed for them and the latch's region written again */
bool Slp::carried_make(vir::PassContext *ctx)
{
    vir::Editor ed(f);
    const vir::Block front = f->blocks[preheader], top = f->blocks[header],
                     round = f->blocks[latch];
    const uint32_t enter = vir::block_terminator(f, preheader),
                   again = vir::block_terminator(f, latch);

    /* the parameters' variables have no value of their own any more */
    for (auto &record : common::vspan(f->debug_values, f->debug_value_count))
        for (uint32_t s = 0; s < carried_count; s++)
            if (record.value == carried[s].lanes[0] ||
                record.value == carried[s].lanes[1])
                record.value = 0;

    ed.block_restart(preheader);
    for (uint32_t v = front.first; v < enter; v++)
        ed.copy(v);
    const vir::Insn entering = f->insns[enter];
    branch_make(&ed, entering, false, enter);

    ed.block_restart(header);
    for (uint32_t v = top.first; v < top.first + top.insn_count; v++) {
        if (v == parameter_first + parameter_count)
            for (uint32_t s = 0; s < carried_count; s++) {
                const uint32_t low = carried[s].lanes[0];
                carried[s].parameter = ed.insert(
                    vir::Insn{.op = vir::Op::Bparam,
                              .type = vector_type(f->insns[low].type)},
                    low);
            }
        bool stays = true;
        for (uint32_t s = 0; s < carried_count; s++)
            stays =
                stays && v != carried[s].lanes[0] && v != carried[s].lanes[1];
        if (stays)
            ed.copy(v);
    }

    ed.block_restart(latch);
    for (uint32_t v = round.first; v < first; v++)
        ed.copy(v);
    place(&ed);
    const vir::Insn closing = f->insns[again];
    branch_make(&ed, closing, true, again);

    if (exit != vir::BLOCK_NONE) {
        const vir::Block out = f->blocks[exit];
        ed.block_restart(exit);
        for (uint32_t v = out.first; v < out.first + out.insn_count; v++) {
            if (v == out.first + out.parameter_count)
                for (uint32_t s = 0; s < carried_count; s++)
                    for (uint32_t i = 0; i < 2; i++) {
                        const uint32_t lane = carried[s].lanes[i];
                        const LaneBuilder make = {.ed = &ed, .at = v};
                        ed.replace(lane, make.insn(vir::Op::Vextract,
                                                   f->insns[lane].type,
                                                   carried[s].parameter, i));
                    }
            ed.copy(v);
        }
    }
    ctx->changes += carried_count;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir::slp
