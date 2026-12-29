/*
 * rewrite.cpp: the block written again, each group one instruction; without an editor, whether there is an order.
 */
#include <algorithm>

#include "slp-internal.h"

namespace vir::slp
{

constexpr uint8_t STARTED = 1, PLACED = 2;

bool Slp::value_place(vir::Editor *ed, uint32_t v)
{
    if (!in_region(v))
        return true;
    if (group(v) != NONE)
        return group_place(ed, group(v));
    return scalar_place(ed, v);
}

/* the accesses in front of v that may be of the same bytes */
bool Slp::accesses_place(vir::Editor *ed, uint32_t v)
{
    const uint32_t access = access_of[v - first];
    if (access == NONE)
        return true;
    for (uint32_t j = 0; j < access; j++) {
        const uint32_t before = accesses[j].insn;
        if (conflict(j, access) &&
            (group(v) == NONE || group(before) != group(v)) &&
            !value_place(ed, before))
            return false;
    }
    return true;
}

bool Slp::scalar_place(vir::Editor *ed, uint32_t v)
{
    uint8_t &placed = state[v - first];
    if (placed)
        return placed == PLACED;
    placed = STARTED;
    vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
    for (const uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        if (!value_place(ed, *o))
            return false;
    if (!accesses_place(ed, v))
        return false;
    if (ed)
        ed->copy(v);
    placed = PLACED;
    return true;
}

bool Slp::group_place(vir::Editor *ed, uint32_t number)
{
    Group *g = &groups[number];
    if (g->state)
        return g->state == PLACED;
    g->state = STARTED;
    std::array<uint32_t, 2> from = {};
    ByteShuffle bytes = {};
    if (shuffle_find(*g, &from, &bytes)) {
        for (const uint32_t source : from)
            if (source != NONE && !group_place(ed, source))
                return false;
    } else if (g->kind == GroupKind::Gather) {
        for (uint32_t i = 0; i < g->count; i++)
            if (!value_place(ed, g->lanes[i]))
                return false;
    }
    for (const uint32_t source : g->operands)
        if (source != NONE && !group_place(ed, source))
            return false;
    if (g->kind == GroupKind::Sum) {
        Terms terms;
        const uint32_t count = terms_find(g->lanes[0], &terms, number);
        for (uint32_t i = 0; i < count; i++)
            if (!is_in_sum(terms[i], *g) && !value_place(ed, terms[i]))
                return false;
    }
    if (g->kind == GroupKind::Load || g->kind == GroupKind::Store) {
        if (!value_place(ed, f->insns[g->lanes[0]].a))
            return false;
        for (uint32_t i = 0; i < g->count; i++)
            if (!accesses_place(ed, g->lanes[i]))
                return false;
    }
    if (ed)
        group_make(ed, g);
    g->state = PLACED;
    return true;
}

bool Slp::place(vir::Editor *ed)
{
    std::fill(state, state + (end - first), uint8_t{0});
    for (uint32_t g = 0; g < group_count; g++)
        groups[g].state = 0;
    for (uint32_t v = first; v < end; v++) {
        const uint32_t g = group(v);
        if (g == NONE) {
            if (!scalar_place(ed, v))
                return false;
            continue;
        }
        const Lanes &lanes = groups[g].lanes;
        if (v == *std::max_element(lanes.begin(),
                                   lanes.begin() + groups[g].count) &&
            !group_place(ed, g))
            return false;
    }
    return true;
}

/* whether both lanes hold, or one does; for a chain that ends in a branch, whether to go where it
   goes for that (`to`) */
uint32_t Slp::test_make(const LaneBuilder &make, const Group &g) const
{
    const vir::Insn &x = f->insns[g.lanes[0]];
    const bool is_chain = g.count == 1;
    bool any = chain.any;
    if (!is_chain)
        any = is_any(g.lanes[2]);
    const uint32_t lanes =
        make.insn(vir::Op::Vfcmp, vir::Type::I32x4, groups[g.operands[0]].value,
                  groups[g.operands[1]].value, 0, x.flags);
    const uint32_t both = make.insn(vir::Op::Vextract, vir::Type::I64,
                                    make.as(lanes, vir::Type::I64x2));
    uint32_t bits = ~uint32_t{0};
    if (any)
        bits = 0;
    const uint32_t wanted =
        make.insn(vir::Op::Iconst, vir::Type::I64, 0, bits, bits);
    /* (neither lane: the value is that one does) */
    auto condition = vir::IntCondition::Eq;
    if (any && (!is_chain || chain.jump))
        condition = vir::IntCondition::Ne;
    return make.insn(vir::Op::Icmp, vir::Type::I32, both, wanted, 0,
                     static_cast<uint16_t>(condition));
}

/* the end of the block whose chain is one compare now */
void Slp::chain_end(vir::Editor *ed) const
{
    const LaneBuilder make = {.ed = ed, .at = end};
    const uint32_t holds = groups[group(chain.first)].value;

    if (!chain.jump) {
        make.insn(vir::Op::Brif, vir::Type::Void, holds, chain.to, chain.other);
        return;
    }
    const vir::Insn jump = f->insns[chain.jump];
    std::array<uint32_t, PARAMETERS_MAX> passed = {};
    const uint32_t count = f->blocks[jump.a].parameter_count;
    for (uint32_t i = 0; i < count; i++) {
        passed[i] = holds;
        if (f->extra[jump.c + i] != chain.second)
            passed[i] = ed->resolve(f->extra[jump.c + i]);
    }
    make.insn(vir::Op::Br, vir::Type::Void, jump.a, jump.b,
              vir::extra_add(f, passed.data(), count));
}

/* the lanes added up, then what is in none; a value that a loop carries comes last, one addition a
   round */
uint32_t Slp::sum_make(vir::Editor *ed, const Group &g) const
{
    const uint32_t root = g.lanes[0];
    const LaneBuilder make = {.ed = ed, .at = root};
    Terms terms;
    const uint32_t count = terms_find(root, &terms, group(root));
    uint32_t total =
        make.insn(vir::Op::Vreduce, g.type, groups[g.operands[0]].value);

    for (const bool is_last : {false, true})
        for (uint32_t i = 0; i < count; i++)
            if ((f->insns[terms[i]].op == vir::Op::Bparam) == is_last &&
                !is_in_sum(terms[i], g))
                total = make.insn(vir::Op::Add, g.type, total,
                                  ed->resolve(terms[i]));
    return total;
}

/* the vector of scalars, or of lanes of other groups */
uint32_t Slp::gathered(vir::Editor *ed, const Group &g) const
{
    const LaneBuilder make = {
        .ed = ed, .at = g.lanes[0], .goes_round = carried_count != 0};
    const uint32_t round = carried_of(g.lanes, g.count);
    std::array<uint32_t, 2> from = {};
    ByteShuffle bytes = {};
    std::array<uint32_t, 4> words = {};

    if (round != NONE)
        return carried[round].parameter;
    if (shuffle_find(g, &from, &bytes)) {
        if (from[1] == NONE)
            from[1] = from[0];
        for (uint32_t i = 0; i < 16; i++)
            words[i / 4] |= uint32_t{bytes[i]} << (i % 4 * 8);
        const uint32_t x = make.as(groups[from[0]].value, vir::Type::I64x2),
                       y = make.as(groups[from[1]].value, vir::Type::I64x2);
        return make.as(make.insn(vir::Op::Vshuffle, vir::Type::I64x2, x, y,
                                 vir::extra_add(ed->f, words.data(), 4)),
                       g.type);
    }
    const vir::Insn &low = f->insns[g.lanes[0]];
    const uint32_t whole = vector_of(g.lanes, g.count);
    if (whole != NONE) {
        const uint32_t v = ed->resolve(whole);
        uint32_t doubled = v;
        while (ed->f->insns[doubled].op == vir::Op::Bitcast)
            doubled = ed->resolve(ed->f->insns[doubled].a);
        /* (one number of 8 bytes twice, of which the lower is read: a load leaves 0 above it) */
        if (is_half(low.type, g.count) &&
            ed->f->insns[doubled].op == vir::Op::Vsplat &&
            ed->f->insns[doubled].type == vir::Type::F64x2)
            return make.lower(ed->resolve(ed->f->insns[doubled].a), g.type);
        if (!low.b)
            return make.as(v, g.type);
        return make.lower(make.insn(vir::Op::Vextract, vir::Type::F64,
                                    make.as(v, vir::Type::F64x2),
                                    low.b / g.count),
                          g.type);
    }
    const uint32_t number = number_of(g.lanes, g.count);
    if (number != NONE)
        return make.lower(make.as(ed->resolve(number), vir::Type::F64), g.type);
    if (is_half(low.type, g.count))
        return make.pair(ed->resolve(g.lanes[0]), ed->resolve(g.lanes[1]),
                         g.type);
    bool constants = true, equal = true;
    for (uint32_t i = 0; i < g.count; i++) {
        constants = constants && is_constant(g.lanes[i]);
        equal = equal && g.lanes[i] == g.lanes[0];
    }
    if (constants && !equal) {
        for (uint32_t i = 0; i < g.count; i++) {
            const vir::Insn &in = f->insns[g.lanes[i]];
            if (g.count == 4)
                words[i] = in.b;
            else
                words[2 * i] = in.b, words[2 * i + 1] = in.c;
        }
        return make.constant(words, g.type);
    }
    if (low.type == vir::Type::F32 && !equal) {
        /* (each two joined, and the two: a lane put into four is two instructions) */
        const HalfBuilder halves = {.ed = ed, .at = g.lanes[0]};
        const uint32_t x = halves.pair(ed->resolve(g.lanes[0]),
                                       ed->resolve(g.lanes[1]), vir::Type::F64);
        const uint32_t y = halves.pair(ed->resolve(g.lanes[2]),
                                       ed->resolve(g.lanes[3]), vir::Type::F64);
        return halves.vector_pair(x, y, g.type);
    }
    uint32_t v = make.insn(vir::Op::Vsplat, g.type, ed->resolve(g.lanes[0]));
    for (uint32_t i = 1; i < g.count && !equal; i++)
        v = make.insn(vir::Op::Vinsert, g.type, v, ed->resolve(g.lanes[i]), i);
    return v;
}

/* the flags of an access of 8 bytes, as aligned as the lower 4 are */
static uint16_t eight_bytes(uint16_t flags)
{
    uint32_t alignment = VIR_INSN_FLAG_ALIGN_LOG2(flags);
    if (!alignment)
        alignment = 2;
    return static_cast<uint16_t>(3u | alignment << 4);
}

void Slp::group_make(vir::Editor *ed, Group *g)
{
    const vir::Insn low = f->insns[g->lanes[0]];
    const LaneBuilder make = {
        .ed = ed, .at = g->lanes[0], .goes_round = carried_count != 0};

    if (g->kind == GroupKind::Gather) {
        g->value = gathered(ed, *g);
        return;
    }
    if (g->kind == GroupKind::Operation) {
        const uint32_t a = groups[g->operands[0]].value;
        uint32_t b = 0, c = 0;
        uint16_t flags = 0;
        if (is_float(low.type) || g->op == vir::Op::Vfcmp)
            flags = low.flags;
        if (is_shift(g->op))
            b = low.b;
        else if (g->operands[1] != NONE)
            b = groups[g->operands[1]].value;
        if (g->operands[2] != NONE)
            c = groups[g->operands[2]].value;
        if (g->negated) {
            std::array<uint32_t, 4> signs = {};
            const uint32_t size = vir::type_size(low.type) / 4;
            for (uint32_t i = 0; i < g->count; i++)
                if (g->negated >> i & 1)
                    signs[(i + 1) * size - 1] = 0x80000000;
            /* (one after the other: arguments that each make an instruction have no order) */
            const uint32_t bits = make.as(b, vir::Type::I64x2);
            const uint32_t mask = make.constant(signs, vir::Type::I64x2);
            b = make.as(make.insn(vir::Op::Xor, vir::Type::I64x2, bits, mask),
                        g->type);
        }
        if (g->op == vir::Op::Select)
            g->value = make.insn(vir::Op::Vbitsel, g->type, c, a, b);
        else
            g->value = make.insn(g->op, g->type, a, b, c, flags);
    } else if (g->kind == GroupKind::Partial) {
        g->value =
            make.insn(vir::Op::Add, g->type, groups[g->operands[0]].value,
                      groups[g->operands[1]].value);
        return;
    } else if (g->kind == GroupKind::Sum) {
        g->value = sum_make(ed, *g);
        ed->replace(g->lanes[0], g->value);
        return;
    } else if (g->kind == GroupKind::Test) {
        g->value = test_make(make, *g);
        if (g->count == 3)
            ed->replace(g->lanes[2], g->value);
        return;
    } else if (g->kind == GroupKind::Join) {
        ed->replace(g->lanes[3], make.low_bytes(groups[g->operands[0]].value));
        return;
    } else if (g->kind == GroupKind::Store &&
               is_half(f->insns[low.b].type, g->count)) {
        make.insn(vir::Op::Store, vir::Type::Void, ed->resolve(low.a),
                  make.low_bytes(groups[g->operands[0]].value), 0,
                  eight_bytes(low.flags));
        return;
    } else if (g->kind == GroupKind::Load && is_half(low.type, g->count)) {
        g->value = make.lower(make.insn(vir::Op::Load, vir::Type::F64,
                                        ed->resolve(low.a), 0, 0,
                                        eight_bytes(low.flags)),
                              g->type);
    } else {
        /* (as aligned as the lowest; a vector's access has no alias tag) */
        const uint16_t flags =
            low.flags & static_cast<uint16_t>(~vir::VirInsnFlagMs);
        if (g->kind == GroupKind::Store) {
            make.insn(vir::Op::Store, vir::Type::Void, ed->resolve(low.a),
                      groups[g->operands[0]].value, 0, flags);
            return;
        }
        g->value =
            make.insn(vir::Op::Load, g->type, ed->resolve(low.a), 0, 0, flags);
    }
    for (uint32_t i = 0; i < g->count; i++) {
        if (!still_read(g->lanes[i]))
            continue;
        if (g->op != vir::Op::Vfcmp) {
            ed->replace(g->lanes[i],
                        make.insn(vir::Op::Vextract, low.type, g->value, i));
            continue;
        }
        /* (a lane is all ones or 0, a compare 1 or 0) */
        const uint32_t words = make.as(g->value, vir::Type::I32x4);
        const uint32_t words_each = vir::type_lane_size(g->type) / 4;
        const uint32_t ones =
            make.insn(vir::Op::Vextract, vir::Type::I32, words, i * words_each);
        const uint32_t zero = make.insn(vir::Op::Iconst, vir::Type::I32, 0);
        ed->replace(g->lanes[i],
                    make.insn(vir::Op::Sub, vir::Type::I32, zero, ones));
    }
}

} // namespace vir::slp
