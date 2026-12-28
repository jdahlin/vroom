/*
 * switch-values: a switch that only chooses values computes them (LLVM's SimplifyCFG,
 * SwitchToLookupTable, without its tables in memory).
 *
 *     switch v, D [3: A, 4: B, 5: C]            i = v - 3
 *     A: br J(0)   B: br J(-1)   C: br J(-1)    brif (i ule 2), T, D
 *                                          =>   T: br J(x)
 *
 * Every case leads to one block J, through a block that only passes arguments, or returns; each
 * argument x is, of i:
 *
 *   Same     one value for all cases
 *   Prefix   one value below some i and another from there on: a compare and a select
 *   Linear   constants at equal distances: i * distance + the first
 *   Packed   constants close to each other: a field of one constant, shifted down
 *   Bit      two values of any kind: a bit of one constant chooses
 *
 * A value between the cases that is none of them takes the default's arguments, when the default
 * leads to J too (else the switch stays, as it does when an argument has none of these forms).
 * Cases at either end that pass what the default passes are not looked at.  A jump through a
 * table becomes one compare that a loop's branches predict well (Skia's SkPath iterator: how many
 * points a verb has).
 */
#include <array>
#include <bit>
#include "common/keep-extremum.h"
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "block-snapshot.h"

namespace vir
{

namespace
{

using vir::snapshot::blocks;
using vir::snapshot::blocks_save;
using vir::snapshot::terminator;

constexpr uint32_t RUNS_MAX = 64;
constexpr uint32_t ARGUMENTS_MAX = 8;
/* arguments that are not the same for all cases: each is a few instructions for one jump */
constexpr uint32_t COMPUTED_MAX = 3;
constexpr uint16_t ConditionUlt = 6;
constexpr uint16_t ConditionUle = 7;

/* where a target of the switch leads, and the values it passes: f->extra[list ...] */
struct Destination {
    uint32_t join = vir::BLOCK_NONE; /* NONE: it returns */
    uint32_t count = 0, list = 0;
};

/* the selector's values first to last, counted from the lowest case, that pass the same */
struct Run {
    uint64_t first = 0, last = 0;
    uint32_t list = 0;
};

enum class Form : uint8_t { Same, Prefix, Linear, Packed, Bit };

struct Argument {
    Form form = Form::Same;
    uint32_t value =
        0; /* Same; Prefix: below `base`; Bit: where the bit is set */
    uint32_t otherwise = 0; /* Prefix, Bit: the other */
    uint64_t base = 0;  /* Prefix: the bound; Linear, Packed: what is added */
    uint64_t bits = 0;  /* Linear: the distance; Packed, Bit: the constant */
    uint32_t width = 0; /* Packed: a field's bits, a power of two */
};

struct Plan {
    uint64_t low = 0, span = 0;
    Destination destination;
    std::array<Run, RUNS_MAX> runs = {};
    uint32_t run_count = 0;
    std::array<Argument, ARGUMENTS_MAX> arguments = {};
};

Destination destination_of(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = blocks[b];
    const vir::Insn &in = f->insns[terminator(f, b)];

    if (!k.parameter_count && k.insn_count == 1 &&
        !(k.flags & vir::VirBlockFlagAddr)) {
        if (in.op == vir::Op::Br)
            return {.join = in.a,
                    .count = blocks[in.a].parameter_count,
                    .list = in.c};
        if (in.op == vir::Op::Ret && in.c)
            return {.join = vir::BLOCK_NONE,
                    .count = f->extra[in.c],
                    .list = in.c + 1};
        if (in.op == vir::Op::Ret)
            return {};
    }
    return {.join = b};
}

bool same_values(const vir::Function *f, uint32_t count, uint32_t a, uint32_t b)
{
    for (uint32_t i = 0; i < count; i++)
        if (f->extra[a + i] != f->extra[b + i])
            return false;
    return true;
}

/* the runs of switch `in`; false when its cases do not lead to one place */
bool runs_find(const vir::Function *f, const vir::Insn &in, Plan *plan)
{
    uint32_t first = 0, end = vir::switch_count(f, &in);

    if (!end)
        return false;
    const Destination to =
        destination_of(f, vir::switch_case_get(f, &in, 0).block);
    const Destination by_default = destination_of(f, in.b);
    const bool has_default =
        by_default.join == to.join && by_default.count == to.count;

    if (to.count > ARGUMENTS_MAX)
        return false;
    for (uint32_t k = 0; k < end; k++) {
        const Destination other =
            destination_of(f, vir::switch_case_get(f, &in, k).block);

        if (other.join != to.join || other.count != to.count)
            return false;
    }
    while (
        has_default && first < end &&
        same_values(
            f, to.count, by_default.list,
            destination_of(f, vir::switch_case_get(f, &in, first).block).list))
        first++;
    while (has_default && first < end &&
           same_values(
               f, to.count, by_default.list,
               destination_of(f, vir::switch_case_get(f, &in, end - 1).block)
                   .list))
        end--;
    if (first == end)
        return false;

    plan->destination = to;
    plan->low = vir::switch_case_get(f, &in, first).lo;
    plan->span = vir::switch_case_get(f, &in, end - 1).hi - plan->low;
    plan->run_count = 0;
    for (uint32_t k = first; k < end; k++) {
        const vir::SwitchCase c = vir::switch_case_get(f, &in, k);
        const uint32_t list = destination_of(f, c.block).list;
        std::array<Run, 2> next = {
            Run{.first = 0, .last = 0, .list = by_default.list},
            Run{.first = c.lo - plan->low,
                .last = c.hi - plan->low,
                .list = list}};
        uint32_t from = 1;

        if (plan->run_count) {
            const Run &before = plan->runs[plan->run_count - 1];

            if (before.last + 1 != next[1].first) { /* (values of no case) */
                if (!has_default)
                    return false;
                next[0].first = before.last + 1;
                next[0].last = next[1].first - 1;
                from = 0;
            }
        }
        for (uint32_t i = from; i < next.size(); i++) {
            if (plan->run_count) {
                Run &before = plan->runs[plan->run_count - 1];

                if (same_values(f, to.count, before.list, next[i].list)) {
                    before.last = next[i].last;
                    continue;
                }
            }
            if (plan->run_count == RUNS_MAX)
                return false;
            plan->runs[plan->run_count++] = next[i];
        }
    }
    return true;
}

bool is_integer(vir::Type type)
{
    return type == vir::Type::I32 || type == vir::Type::I64;
}

/* the bits of integer constant v, sign-extended */
bool constant_of(const vir::Function *f, uint32_t v, uint64_t *bits)
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Iconst || !is_integer(in.type))
        return false;
    *bits = static_cast<uint64_t>(in.b) | static_cast<uint64_t>(in.c) << 32;
    if (in.type == vir::Type::I32)
        *bits = static_cast<uint64_t>(
            static_cast<int64_t>(static_cast<int32_t>(in.b)));
    return true;
}

/* bits i.first .. i.last of a constant */
uint64_t run_bits(const Run &run)
{
    return (~uint64_t{0} >> (63 - (run.last - run.first))) << run.first;
}

/* argument i as a sum or a field of a constant */
bool constants_form(const vir::Function *f, const Plan &plan, uint32_t i,
                    Argument *argument)
{
    std::array<uint64_t, RUNS_MAX> values = {};
    int64_t least = INT64_MAX, most = INT64_MIN;
    bool linear = plan.run_count > 2;

    for (uint32_t r = 0; r < plan.run_count; r++) {
        if (!constant_of(f, f->extra[plan.runs[r].list + i], &values[r]))
            return false;
        const auto value = static_cast<int64_t>(values[r]);
        common::keep_min(least, value);
        common::keep_max(most, value);
        linear = linear && plan.runs[r].first == plan.runs[r].last &&
                 (r < 2 || values[r] - values[r - 1] == values[1] - values[0]);
    }
    if (linear) {
        *argument = {.form = Form::Linear,
                     .base = values[0],
                     .bits = values[1] - values[0]};
        return true;
    }
    const uint64_t range =
        static_cast<uint64_t>(most) - static_cast<uint64_t>(least);
    const uint32_t width =
        std::bit_ceil(static_cast<uint32_t>(std::bit_width(range)));

    if (plan.span >= 64 || (plan.span + 1) * width > 64)
        return false;
    *argument = {.form = Form::Packed,
                 .base = static_cast<uint64_t>(least),
                 .width = width};
    for (uint32_t r = 0; r < plan.run_count; r++)
        for (uint64_t at = plan.runs[r].first; at <= plan.runs[r].last; at++)
            argument->bits |= (values[r] - static_cast<uint64_t>(least))
                              << (at * width);
    return true;
}

/* how argument i is computed; false when it has none of the forms */
bool argument_form(const vir::Function *f, const Plan &plan, uint32_t i,
                   Argument *argument)
{
    const uint32_t value = f->extra[plan.runs[0].list + i];
    uint32_t other = value, changes = 0, before = value;
    uint64_t bound = 0;
    bool two = true;

    for (uint32_t r = 1; r < plan.run_count; r++) {
        const uint32_t v = f->extra[plan.runs[r].list + i];

        if (v != before) {
            changes++;
            bound = plan.runs[r].first;
        }
        if (v != value) {
            two = two && (other == value || other == v);
            other = v;
        }
        before = v;
    }
    if (!changes) {
        *argument = {.form = Form::Same, .value = value};
        return true;
    }
    const vir::Type type = f->insns[value].type;
    const bool selects = is_integer(type) || type == vir::Type::Ptr ||
                         type == vir::Type::F32 || type == vir::Type::F64;
    if (changes == 1 && selects) {
        *argument = {.form = Form::Prefix,
                     .value = value,
                     .otherwise = other,
                     .base = bound};
        return true;
    }
    if (constants_form(f, plan, i, argument))
        return true;
    if (!two || !selects || plan.span >= 64)
        return false;
    *argument = {.form = Form::Bit, .value = value, .otherwise = other};
    for (uint32_t r = 0; r < plan.run_count; r++)
        if (f->extra[plan.runs[r].list + i] == value)
            argument->bits |= run_bits(plan.runs[r]);
    return true;
}

bool plan_make(const vir::Function *f, const vir::Insn &in, Plan *plan)
{
    uint32_t computed = 0;

    if (!runs_find(f, in, plan))
        return false;
    for (uint32_t i = 0; i < plan->destination.count; i++) {
        if (!argument_form(f, *plan, i, &plan->arguments[i]))
            return false;
        if (plan->arguments[i].form != Form::Same)
            computed++;
    }
    return computed <= COMPUTED_MAX;
}

/* the code of one plan, at the end of the editor's open block */
struct Writer {
    vir::Editor &ed;
    uint32_t at;     /* the switch: the source location */
    uint32_t index;  /* the selector less the lowest case */
    vir::Type type_; /* its type */

    uint32_t constant(vir::Type type, uint64_t k) const
    {
        vir::Insn in = {.op = vir::Op::Iconst,
                        .type = type,
                        .b = static_cast<uint32_t>(k),
                        .c = static_cast<uint32_t>(k >> 32)};

        if (type == vir::Type::I32)
            in.c = 0;
        return ed.insert(in, at);
    }
    uint32_t binary(vir::Op op, vir::Type type, uint32_t a, uint32_t b) const
    {
        return ed.insert({.op = op, .type = type, .a = a, .b = b}, at);
    }
    /* v, of type from, zero-extended or cut to type to */
    uint32_t converted(uint32_t v, vir::Type from, vir::Type to) const
    {
        if (from == to)
            return v;
        if (to == vir::Type::I32)
            return ed.insert({.op = vir::Op::Trunc, .type = to, .a = v}, at);
        return ed.insert({.op = vir::Op::Ext, .type = to, .flags = 2, .a = v},
                         at);
    }
    uint32_t sum(vir::Type type, uint32_t v, uint64_t k) const
    {
        if (!k)
            return v;
        return binary(vir::Op::Add, type, v, constant(type, k));
    }
    /* `bits` shifted down by index * width, and its low `width` bits, as type */
    uint32_t field(uint64_t bits, uint64_t count, uint32_t width,
                   vir::Type type) const
    {
        vir::Type of = vir::Type::I64;
        uint32_t amount = index;

        if (count * width <= 32)
            of = vir::Type::I32;
        if (width > 1)
            amount = binary(vir::Op::Shl, type_, index,
                            constant(type_, static_cast<uint64_t>(
                                                std::countr_zero(width))));
        const uint32_t down =
            binary(vir::Op::Lshr, of, constant(of, bits), amount);
        return converted(binary(vir::Op::And, of, down,
                                constant(of, ~uint64_t{0} >> (64 - width))),
                         of, type);
    }
    uint32_t argument(const Argument &argument, uint64_t span,
                      vir::Type type) const;
};

uint32_t Writer::argument(const Argument &argument, uint64_t span,
                          vir::Type type) const
{
    uint32_t condition = 0;

    switch (argument.form) {
    case Form::Same:
        return argument.value;
    case Form::Linear:
        return sum(type,
                   binary(vir::Op::Mul, type, converted(index, type_, type),
                          constant(type, argument.bits)),
                   argument.base);
    case Form::Packed:
        return sum(type, field(argument.bits, span + 1, argument.width, type),
                   argument.base);
    case Form::Prefix:
        condition = ed.insert({.op = vir::Op::Icmp,
                               .type = vir::Type::I32,
                               .flags = ConditionUlt,
                               .a = index,
                               .b = constant(type_, argument.base)},
                              at);
        break;
    case Form::Bit:
        condition = field(argument.bits, span + 1, 1, vir::Type::I32);
        break;
    }
    return ed.insert({.op = vir::Op::Select,
                      .type = type,
                      .a = condition,
                      .b = argument.value,
                      .c = argument.otherwise},
                     at);
}

/* block b, which ends in switch t, rebuilt */
void switch_replace(vir::Editor &ed, uint32_t b, uint32_t t, const Plan &plan)
{
    vir::Function *f = ed.f;
    const vir::Insn in = f->insns[t];
    const uint32_t cases = vir::switch_count(f, &in);
    std::array<uint32_t, ARGUMENTS_MAX + 1> words = {};

    ed.block_restart(b);
    for (uint32_t v = blocks[b].first; v < t; v++)
        ed.copy(v);
    Writer writer{
        .ed = ed, .at = t, .index = in.a, .type_ = f->insns[in.a].type};
    writer.index = writer.sum(writer.type_, in.a, uint64_t{0} - plan.low);
    const uint32_t inside =
        ed.insert({.op = vir::Op::Icmp,
                   .type = vir::Type::I32,
                   .flags = ConditionUle,
                   .a = writer.index,
                   .b = writer.constant(writer.type_, plan.span)},
                  t);
    const uint32_t branch = ed.insert(
        {.op = vir::Op::Brif, .type = vir::Type::Void, .a = inside, .c = in.b},
        t);
    f->insns[branch].b = ed.block_add(0);
    for (uint32_t k = 0; k < cases; k++)
        ed.debug_values_none(vir::switch_case_get(f, &in, k).block, false);
    words[0] = plan.destination.count;
    for (uint32_t i = 0; i < plan.destination.count; i++)
        words[i + 1] =
            writer.argument(plan.arguments[i], plan.span,
                            f->insns[f->extra[plan.runs[0].list + i]].type);
    if (plan.destination.join == vir::BLOCK_NONE) {
        vir::Insn ret = {.op = vir::Op::Ret, .type = vir::Type::Void};

        if (plan.destination.count)
            ret.c = vir::extra_add(f, words.data(), plan.destination.count + 1);
        ed.insert(ret, t);
        return;
    }
    vir::Insn br = {
        .op = vir::Op::Br, .type = vir::Type::Void, .a = plan.destination.join};
    if (plan.destination.count)
        br.c = vir::extra_add(f, &words[1], plan.destination.count);
    ed.insert(br, t);
}

} // namespace

bool switch_values_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t count = f->block_count;
    bool has_switch = false;

    for (uint32_t b = 0; b < count; b++) {
        const uint32_t t = vir::block_terminator(f, b);

        has_switch = has_switch || (t && f->insns[t].op == vir::Op::Switch);
    }
    if (!has_switch)
        return false;

    blocks_save(f);
    vir::Editor ed(f);
    for (uint32_t b = 0; b < count; b++) {
        const uint32_t t = terminator(f, b);
        Plan plan;

        if (t && f->insns[t].op == vir::Op::Switch &&
            plan_make(f, f->insns[t], &plan))
            switch_replace(ed, b, t, plan);
    }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::blocks_reverse_postorder(f);
    return true;
}

} // namespace vir
