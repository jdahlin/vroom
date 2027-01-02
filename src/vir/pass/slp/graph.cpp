/*
 * graph.cpp: the graph of groups, from the values it starts from back to their operands, and the accesses of memory.
 */
#include <algorithm>

#include "slp-internal.h"

namespace vir::slp
{

bool Slp::access_add(uint32_t v)
{
    // TODO: #2149 the whole region is left alone instead of its first accesses
    if (access_count == ACCESSES_MAX)
        return false;
    const vir::Insn &in = f->insns[v];
    Bytes bytes = accessed_bytes(f, in, escaped);
    if (!bytes.is_private && bytes.root < f->insn_count) {
        const Address address = address_split(f, in.a);
        uint32_t r = 0;
        while (r < root_count && (roots[r].base != address.base ||
                                  roots[r].index != address.index ||
                                  roots[r].extension != address.extension ||
                                  roots[r].scale != address.scale))
            r++;
        if (r == ROOTS_MAX)
            return false;
        if (r == root_count)
            roots[root_count++] = address;
        /* (behind the values and the slots that accessed_bytes names) */
        bytes.root = f->insn_count + f->slot_count + r;
        bytes.offset = static_cast<int64_t>(address.offset);
    }
    access_of[v - first] = access_count;
    accesses[access_count++] = {.insn = v, .bytes = bytes};
    return true;
}

bool Slp::accesses_find()
{
    access_count = root_count = 0;
    for (uint32_t v = first; v < end; v++) {
        access_of[v - first] = NONE;
        const vir::Op op = f->insns[v].op;
        if ((op == vir::Op::Load || op == vir::Op::Store) && !access_add(v))
            return false;
    }
    return true;
}

/* accesses number x and y, one of them a store, may be of the same bytes */
bool Slp::conflict(uint32_t x, uint32_t y) const
{
    const Access &p = accesses[x], &q = accesses[y];
    return (f->insns[p.insn].op == vir::Op::Store ||
            f->insns[q.insn].op == vir::Op::Store) &&
           may_overlap(p.bytes, q.bytes);
}

/* how many bytes y is behind x in memory, 0 when that is not known */
int64_t Slp::apart(uint32_t x, uint32_t y) const
{
    const Bytes &p = accesses[access_of[x - first]].bytes,
                &q = accesses[access_of[y - first]].bytes;
    if (p.root != q.root || p.is_private != q.is_private)
        return 0;
    return static_cast<int64_t>(static_cast<uint64_t>(q.offset) -
                                static_cast<uint64_t>(p.offset));
}

/* loads, or stores, of whole lanes, one behind the other */
bool Slp::are_beside(const Lanes &lanes, uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        vir::Type lane = in.type;
        if (in.op == vir::Op::Store)
            lane = f->insns[in.b].type;
        if (!in_region(lanes[i]) || access_of[lanes[i] - first] == NONE ||
            in.op != f->insns[lanes[0]].op ||
            (1u << vir::insn_width_log2(in.flags)) != vir::type_size(lane))
            return false;
        /* (-mstrict-align: one access is as aligned as it is wide) */
        if (!i && aligned_accesses &&
            (1u << vir::insn_align_log2(in.flags)) <
                count * vir::type_size(lane))
            return false;
        if (i && apart(lanes[i - 1], lanes[i]) != vir::type_size(lane))
            return false;
    }
    return true;
}

/* a store in front of the loads wrote some of their bytes */
bool Slp::was_stored(const Lanes &lanes, uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t load = access_of[lanes[i] - first];
        for (uint32_t j = 0; j < load; j++)
            if (accesses[j].bytes.root == accesses[load].bytes.root &&
                conflict(j, load))
                return true;
    }
    return false;
}

/* the vector of which the values are the lanes from a multiple of `count` on, NONE */
uint32_t Slp::vector_of(const Lanes &lanes, uint32_t count) const
{
    const vir::Insn &low = f->insns[lanes[0]];
    if (low.op != vir::Op::Vextract || low.b % count ||
        vir::type_size(f->insns[low.a].type) != 16)
        return NONE;
    for (uint32_t i = 1; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        if (in.op != vir::Op::Vextract || in.type != low.type ||
            in.a != low.a || in.b != low.b + i)
            return NONE;
    }
    return low.a;
}

/* the i64 of which the two floats are the halves, NONE */
uint32_t Slp::number_of(const Lanes &lanes, uint32_t count) const
{
    std::array<uint32_t, 2> parts = {};
    if (count != 2)
        return NONE;
    for (uint32_t i = 0; i < 2; i++) {
        const vir::Insn &cast = f->insns[lanes[i]];
        if (cast.op != vir::Op::Bitcast || cast.type != vir::Type::F32)
            return NONE;
        const vir::Insn &part = f->insns[cast.a];
        if (part.op != vir::Op::Trunc || part.type != vir::Type::I32 ||
            f->insns[part.a].type != vir::Type::I64)
            return NONE;
        parts[i] = part.a;
    }
    const vir::Insn &shift = f->insns[parts[1]];
    uint64_t k = 0;
    if (shift.op != vir::Op::Lshr || shift.a != parts[0] ||
        !address_integer(f, shift.b, &k) || k != 32)
        return NONE;
    return parts[0];
}

/* the number of the loop's pair that the values are, NONE */
uint32_t Slp::carried_of(const Lanes &lanes, uint32_t count) const
{
    for (uint32_t i = 0; i < carried_count && count == 2; i++)
        if (carried[i].assumed && carried[i].lanes == lanes)
            return i;
    return NONE;
}

/* how well x and y go side by side in two lanes */
uint32_t Slp::score(uint32_t x, uint32_t y, uint32_t depth) const
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];

    if (x == y || (is_constant(x) && is_constant(y)))
        return 2;
    if (carried_of({x, y}, 2) != NONE)
        return 4;
    if (p.op == vir::Op::Vextract && q.op == vir::Op::Vextract)
        return 4 * (p.a == q.a && p.type == q.type && q.b == p.b + 1);
    if (!in_region(x) || !in_region(y) || p.type != q.type)
        return 0;
    if (p.op == vir::Op::Load && q.op == vir::Op::Load) {
        const int64_t distance = apart(x, y);
        if (distance == vir::type_size(p.type))
            return 4;
        return 3 * (distance == -int64_t{vir::type_size(p.type)});
    }
    const bool alike = p.op == q.op;
    if ((!alike && !are_opposite(p.op, q.op)) || !has_lanes(p.op, p.type))
        return 0;
    uint32_t sum = 1 + alike;
    if (!depth)
        return sum;
    if (is_unary(p.op) || is_shift(p.op))
        return sum + score(p.a, q.a, depth - 1);
    uint32_t operands = score(p.a, q.a, depth - 1) + score(p.b, q.b, depth - 1);
    if (commutes(p.op) || commutes(q.op))
        operands = std::max(operands, score(p.a, q.b, depth - 1) +
                                          score(p.b, q.a, depth - 1));
    if (p.op == vir::Op::Fma)
        operands += score(p.c, q.c, depth - 1);
    return sum + operands;
}

/* the values are one operation, or additions and subtractions, done in this region */
bool Slp::operation_match(const Lanes &lanes, uint32_t count,
                          uint8_t *negated) const
{
    const vir::Insn &low = f->insns[lanes[0]];
    uint8_t subtracts = 0;
    bool mixed = false;

    if (!has_lanes(low.op, low.type) ||
        (is_half(low.type, count) &&
         (low.op == vir::Op::Fdiv || low.op == vir::Op::Fsqrt)))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        if (!in_region(lanes[i]) || in.type != low.type)
            return false;
        if (in.op != low.op) {
            if (!are_opposite(low.op, in.op))
                return false;
            mixed = true;
        }
        if (in.op == vir::Op::Fsub)
            subtracts |= static_cast<uint8_t>(1u << i);
        /* (what an integer operation promises of its result is dropped) */
        if (is_float(in.type) && in.flags != low.flags)
            return false;
        uint64_t k = 0;
        if (is_shift(in.op) && (in.b != low.b || !address_integer(f, in.b, &k)))
            return false;
        for (uint32_t j = 0; j < i; j++)
            if (lanes[i] == lanes[j])
                return false;
    }
    *negated = 0;
    if (mixed)
        *negated = subtracts;
    return true;
}

/* no value is computed from another one of them */
bool Slp::are_independent(const Lanes &lanes, uint32_t count)
{
    const auto [low, high] =
        std::minmax_element(lanes.begin(), lanes.begin() + count);
    uint8_t *read = state;

    std::fill(read + (*low - first), read + (*high - first) + 1, uint8_t{0});
    for (uint32_t v = *high; v >= *low; v--) {
        const bool member = std::find(lanes.begin(), lanes.begin() + count,
                                      v) != lanes.begin() + count;
        if (member && read[v - first])
            return false;
        if (!member && !read[v - first])
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            if (*o >= *low && *o < *high)
                read[*o - first] = 1;
    }
    return true;
}

/* the operands lane by lane, those of an operation that commutes in the better order */
void Slp::operands_order(const Lanes &lanes, uint32_t count, Lanes *a,
                         Lanes *b) const
{
    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[lanes[i]];
        (*a)[i] = in.a, (*b)[i] = in.b;
        if (!i)
            continue;
        uint32_t &x = (*a)[i - 1], &y = (*b)[i - 1];
        const uint32_t straight = score(x, in.a, SCORE_DEPTH) +
                                  score(y, in.b, SCORE_DEPTH),
                       crossed = score(x, in.b, SCORE_DEPTH) +
                                 score(y, in.a, SCORE_DEPTH);
        if (crossed <= straight)
            continue;
        if (commutes(in.op))
            (*a)[i] = in.b, (*b)[i] = in.a;
        else if (i == 1 && commutes(f->insns[lanes[0]].op))
            std::swap(x, y);
    }
}

uint32_t Slp::group_add(const Group &made)
{
    if (group_count == GROUPS_MAX)
        return NONE;
    groups[group_count] = made;
    if (made.kind != GroupKind::Gather)
        for (uint32_t i = 0; i < made.count; i++)
            group_of[made.lanes[i] - first] = group_count;
    return group_count++;
}

/* the group of these values; NONE: too many */
uint32_t Slp::build(const Lanes &lanes, uint32_t count, uint32_t depth)
{
    for (uint32_t g = 0; g < group_count; g++)
        if (groups[g].count == count && groups[g].lanes == lanes &&
            groups[g].kind != GroupKind::Store)
            return g;
    const vir::Type lane = f->insns[lanes[0]].type;
    Group made = {.type = vector_type(lane), .count = count, .lanes = lanes};
    bool is_free = depth < DEPTH_MAX;
    for (uint32_t i = 0; i < count; i++)
        is_free = is_free && in_region(lanes[i]) && group(lanes[i]) == NONE;
    if (!is_free)
        return group_add(made);
    const bool loads = are_beside(lanes, count) && !was_stored(lanes, count);
    if (!loads && count == 2 &&
        score(lanes[1], lanes[0], SCORE_DEPTH) >
            score(lanes[0], lanes[1], SCORE_DEPTH)) {
        /* (the other way round, and then shuffled) */
        if (build({lanes[1], lanes[0]}, count, depth + 1) == NONE)
            return NONE;
        return group_add(made);
    }
    if (loads) {
        made.kind = GroupKind::Load;
        return group_add(made);
    }
    if (!operation_match(lanes, count, &made.negated) ||
        !are_independent(lanes, count))
        return group_add(made);
    made.op = f->insns[lanes[0]].op;
    Lanes a = {}, b = {};
    if (made.op == vir::Op::Select) {
        const uint32_t mask = compares_build(lanes, count, depth);
        if (mask == NONE)
            return NONE;
        if (mask == NOT_ALIKE)
            return group_add(made);
        made.operands[2] = mask;
        for (uint32_t i = 0; i < count; i++)
            a[i] = f->insns[lanes[i]].b, b[i] = f->insns[lanes[i]].c;
    } else {
        operands_order(lanes, count, &a, &b);
    }
    made.kind = GroupKind::Operation;
    if (made.negated)
        made.op = vir::Op::Fadd;
    const uint32_t g = group_add(made);
    if (g == NONE)
        return NONE;
    const uint32_t x = build(a, count, depth + 1);
    uint32_t y = NONE;
    groups[g].operands[0] = x;
    if (x == NONE || is_unary(made.op) || is_shift(made.op)) {
        if (x == NONE)
            return NONE;
        return g;
    }
    y = build(b, count, depth + 1);
    groups[g].operands[1] = y;
    if (y == NONE)
        return NONE;
    if (made.op == vir::Op::Fma) {
        Lanes addends = {};
        for (uint32_t i = 0; i < count; i++)
            addends[i] = f->insns[lanes[i]].c;
        const uint32_t z = build(addends, count, depth + 1);
        groups[g].operands[2] = z;
        if (z == NONE)
            return NONE;
    }
    return g;
}

/* the mask of what the selects ask, when those are compares alike; NOT_ALIKE */
uint32_t Slp::compares_build(const Lanes &selects, uint32_t count,
                             uint32_t depth)
{
    const vir::Type type = f->insns[selects[0]].type;
    const vir::Insn &low = f->insns[f->insns[selects[0]].a];
    Group made = {.kind = GroupKind::Operation,
                  .op = vir::Op::Vfcmp,
                  .type = vir::Type::I32x4,
                  .count = count};
    Lanes a = {}, b = {};

    if (type == vir::Type::F64)
        made.type = vir::Type::I64x2;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t v = f->insns[selects[i]].a;
        const vir::Insn &in = f->insns[v];
        if (in.op != vir::Op::Fcmp || in.flags != low.flags || !in_region(v) ||
            f->insns[in.a].type != type)
            return NOT_ALIKE;
        for (uint32_t j = 0; j < i; j++)
            if (made.lanes[j] == v)
                return NOT_ALIKE;
        made.lanes[i] = v, a[i] = in.a, b[i] = in.b;
    }
    const uint32_t before = group(made.lanes[0]);
    if (before != NONE && groups[before].lanes == made.lanes)
        return before;
    for (uint32_t i = 0; i < count; i++)
        if (group(made.lanes[i]) != NONE)
            return NOT_ALIKE;
    if (!are_independent(made.lanes, count))
        return NOT_ALIKE;
    const uint32_t g = group_add(made);
    if (g == NONE)
        return NONE;
    const uint32_t x = build(a, count, depth + 1);
    if (x == NONE)
        return NONE;
    const uint32_t y = build(b, count, depth + 1);
    groups[g].operands = {x, y, NONE};
    if (y == NONE)
        return NONE;
    return g;
}

/* v is an addition that only another one of the sum reads */
bool Slp::is_partial(uint32_t v, vir::Type type) const
{
    return in_region(v) && f->insns[v].op == vir::Op::Add &&
           f->insns[v].type == type && uses[v] == 1;
}

/* the terms of the sum, in order, and `mark` as the group of its additions; how many, 0: too many */
uint32_t Slp::terms_find(uint32_t root, Terms *terms, uint32_t mark) const
{
    const vir::Type type = f->insns[root].type;
    Terms stack = {root};
    uint32_t top = 1, count = 0;

    while (top) {
        const uint32_t v = stack[--top];
        group_of[v - first] = mark;
        for (const uint32_t o : {f->insns[v].b, f->insns[v].a}) {
            if (top == TERMS_MAX || count == TERMS_MAX)
                return 0;
            if (is_partial(o, type))
                stack[top++] = o;
            else
                (*terms)[count++] = o;
        }
    }
    return count;
}

/* the first load that v is computed from, NONE */
uint32_t Slp::load_of(uint32_t v) const
{
    for (uint32_t depth = 0; depth < SCORE_DEPTH + 2; depth++) {
        if (!in_region(v))
            return NONE;
        const vir::Insn &in = f->insns[v];
        if (in.op == vir::Op::Load)
            return v;
        if (!has_lanes(in.op, in.type))
            return NONE;
        v = in.a;
    }
    return NONE;
}

/* the terms in the order of what they are and load, four (or two) alike as a vector, and all of
   those added; false: too large */
bool Slp::sum_build(uint32_t root)
{
    struct Term {
        uint32_t value = 0, access = 0;
    };
    const vir::Type type = f->insns[root].type;
    const uint32_t lane_count = 16 / vir::type_size(type);
    Terms terms;
    std::array<Term, TERMS_MAX> sorted;
    const uint32_t g = group_add(
        {.kind = GroupKind::Sum, .type = type, .count = 1, .lanes = {root}});

    if (g == NONE)
        return false;
    const uint32_t count = terms_find(root, &terms, g);
    uint32_t sorted_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t load = load_of(terms[i]);
        if (load != NONE && uses[terms[i]] == 1 && group(terms[i]) == NONE)
            sorted[sorted_count++] = {.value = terms[i],
                                      .access = access_of[load - first]};
    }
    std::sort(sorted.begin(), sorted.begin() + sorted_count,
              [this](const Term &x, const Term &y) {
                  const vir::Op p = f->insns[x.value].op,
                                q = f->insns[y.value].op;
                  if (p != q)
                      return p < q;
                  if (x.access != y.access) {
                      const Bytes &a = accesses[x.access].bytes,
                                  &b = accesses[y.access].bytes;
                      if (a.root != b.root)
                          return a.root < b.root;
                      if (a.offset != b.offset)
                          return a.offset < b.offset;
                  }
                  return x.value < y.value;
              });
    uint32_t total = NONE;
    for (uint32_t i = 0; i + lane_count <= sorted_count;) {
        Lanes lanes = {};
        uint8_t negated = 0;
        for (uint32_t k = 0; k < lane_count; k++)
            lanes[k] = sorted[i + k].value;
        if (!operation_match(lanes, lane_count, &negated) &&
            (!are_beside(lanes, lane_count) || was_stored(lanes, lane_count))) {
            i++;
            continue;
        }
        i += lane_count;
        const uint32_t made = build(lanes, lane_count, 0);
        if (made == NONE)
            return false;
        if (total == NONE) {
            total = made;
            continue;
        }
        total = group_add({.kind = GroupKind::Partial,
                           .type = groups[made].type,
                           .lanes = {root},
                           .operands = {total, made, NONE}});
        if (total == NONE)
            return false;
    }
    groups[g].operands[0] = total;
    return true;
}

/* the sum reads v as a lane */
bool Slp::is_in_sum(uint32_t v, const Group &sum) const
{
    for (uint32_t g = sum.operands[0]; g != NONE;) {
        const bool is_partial = groups[g].kind == GroupKind::Partial;
        uint32_t vector = g;
        if (is_partial)
            vector = groups[g].operands[1];
        const Group &of = groups[vector];
        if (std::find(of.lanes.begin(), of.lanes.begin() + of.count, v) !=
            of.lanes.begin() + of.count)
            return true;
        if (!is_partial)
            return false;
        g = groups[g].operands[0];
    }
    return false;
}

bool Slp::test_build(const Start &start)
{
    uint32_t second = start.lanes[1];
    if (start.count == 1)
        second = chain.second;
    const vir::Insn &x = f->insns[start.lanes[0]], &y = f->insns[second];
    Lanes a = {x.a, y.a}, b = {x.b, y.b};
    /* (either is the lower lane) */
    if (score(y.a, x.a, SCORE_DEPTH) + score(y.b, x.b, SCORE_DEPTH) >
        score(x.a, y.a, SCORE_DEPTH) + score(x.b, y.b, SCORE_DEPTH))
        a = {y.a, x.a}, b = {y.b, x.b};
    const uint32_t g = group_add({.kind = GroupKind::Test,
                                  .type = vir::Type::I32,
                                  .count = start.count,
                                  .lanes = start.lanes});
    if (g == NONE)
        return false;
    const uint32_t left = build(a, 2, 0);
    if (left == NONE)
        return false;
    const uint32_t right = build(b, 2, 0);
    groups[g].operands = {left, right, NONE};
    return right != NONE;
}

bool Slp::start_build(const Start &start)
{
    for (uint32_t i = 0; i < start.count; i++)
        if (group(start.lanes[i]) != NONE)
            return true; /* (in the group of another already) */
    const vir::Insn &low = f->insns[start.lanes[0]];
    if (low.op == vir::Op::Vsplat) {
        const uint32_t join = group_add({.kind = GroupKind::Join,
                                         .type = vir::Type::F64,
                                         .count = start.count,
                                         .lanes = start.lanes});
        if (join == NONE)
            return false;
        const uint32_t halves =
            build({low.a, f->insns[start.lanes[1]].b}, 2, 0);
        groups[join].operands[0] = halves;
        return halves != NONE;
    }
    if (low.op == vir::Op::Fcmp)
        return test_build(start);
    if (start.count == 1)
        return sum_build(start.lanes[0]);
    if (low.op != vir::Op::Store)
        return build(start.lanes, start.count, 0) != NONE;
    Lanes values = {};
    for (uint32_t i = 0; i < start.count; i++)
        values[i] = f->insns[start.lanes[i]].b;
    const Group store = {.kind = GroupKind::Store,
                         .type = vector_type(f->insns[values[0]].type),
                         .count = start.count,
                         .lanes = start.lanes};
    const uint32_t g = group_add(store);
    if (g == NONE)
        return false;
    groups[g].operands[0] = build(values, start.count, 0);
    return groups[g].operands[0] != NONE;
}

} // namespace vir::slp
