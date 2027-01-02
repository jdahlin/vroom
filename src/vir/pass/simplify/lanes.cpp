/* The simplifier's rules on the lanes of vectors:
 *
 *   - a vector whose every lane is that lane of one other vector is the other vector (a class of
 *     16 bytes that travelled as two f64);
 *   - a lane of a splat, or the lane just inserted, is the scalar; another lane than the one
 *     inserted is that lane of the vector inserted into, also where the lanes are halves of a
 *     wider scalar on the way (a point of two floats that travelled as an f64);
 *   - a scalar inserted where the vector has it already is that vector (a splat put together lane
 *     by lane);
 *   - a lane put together from narrower constants is a constant (a point of two floats);
 *   - the bits of the bits of a value are the bits of the value, and those of a constant one.
 */
#include <array>

#include "simplify-internal.h"

namespace vir::simplify
{

namespace
{

uint32_t lane_bytes(const vir::Function *f, uint32_t v)
{
    return vir::type_lane_size(f->insns[v].type);
}

/* v without bitcasts; of vectors, those that keep the lanes as they are */
uint32_t bits_of(const State *state, uint32_t v)
{
    const vir::Function *f = state->f;

    v = state->resolve(v);
    while (f->insns[v].op == vir::Op::Bitcast) {
        const uint32_t from = state->resolve(f->insns[v].a);
        if (lane_bytes(f, from) != lane_bytes(f, v))
            break;
        v = from;
    }
    return v;
}

/* v without any bitcast */
uint32_t whole_of(const State *state, uint32_t v)
{
    v = state->resolve(v);
    while (state->f->insns[v].op == vir::Op::Bitcast)
        v = state->resolve(state->f->insns[v].a);
    return v;
}

/* q becomes v's bits, or is v */
bool becomes(State *state, uint32_t q, uint32_t v, uint32_t *r)
{
    vir::Insn &in = state->f->insns[q];

    if (state->f->insns[v].type == in.type) {
        *r = v;
        return false;
    }
    use_count_decrement(state, in.a);
    if (in.op == vir::Op::Vinsert || in.op == vir::Op::Vjoin)
        use_count_decrement(state, in.b);
    use_count_increment(state, v);
    in = vir::Insn{.op = vir::Op::Bitcast, .type = in.type, .a = v};
    return true;
}

/* the scalar that is lane `lane` of v, a vector of lanes of `bytes`; 0: not known */
uint32_t lane_scalar(const State *state, uint32_t v, uint32_t lane,
                     uint32_t bytes)
{
    const vir::Function *f = state->f;

    v = bits_of(state, v);
    while (f->insns[v].op == vir::Op::Vinsert && lane_bytes(f, v) == bytes) {
        if (f->insns[v].c == lane)
            return state->resolve(f->insns[v].b);
        v = bits_of(state, f->insns[v].a);
    }
    if (f->insns[v].op == vir::Op::Vsplat && lane_bytes(f, v) == bytes)
        return state->resolve(f->insns[v].a);
    return 0;
}

/* the vector whose lanes the insertions that end in q put back in their places, 0: none; only the
   `size` bytes at `offset` are looked at */
uint32_t rebuilt_vector(const State *state, uint32_t q, uint32_t offset,
                        uint32_t size)
{
    const vir::Function *f = state->f;
    const uint32_t bytes = lane_bytes(f, q), first = offset / bytes,
                   end = (offset + size) / bytes;
    std::array<uint32_t, 4> lane = {};
    uint32_t v = q;

    while (f->insns[v].op == vir::Op::Vinsert && lane_bytes(f, v) == bytes) {
        const vir::Insn &insert = f->insns[v];
        if (!lane[insert.c])
            lane[insert.c] = insert.b;
        v = bits_of(state, insert.a);
    }
    const bool splat =
        f->insns[v].op == vir::Op::Vsplat && lane_bytes(f, v) == bytes;
    uint32_t whole = 0;
    if (!splat)
        whole = whole_of(state, v); /* (it has the lanes not inserted) */
    for (uint32_t i = first; i < end; i++) {
        uint32_t scalar = lane[i];
        if (!scalar && !splat)
            continue;
        if (!scalar)
            scalar = f->insns[v].a;
        const vir::Insn &from = f->insns[whole_of(state, scalar)];
        if (from.op != vir::Op::Vextract || from.b != i ||
            vir::type_size(from.type) != bytes)
            return 0;
        const uint32_t vector = whole_of(state, from.a);
        if (whole && whole != vector)
            return 0;
        whole = vector;
    }
    return whole;
}

/* q takes a lane out of a vector put together from narrower ones: where all of those that it reads
   are one vector's own, in their places, it reads that vector (two floats of a point, joined) */
bool wide_lane_simplify(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    const uint32_t cast = state->resolve(in.a), size = vir::type_size(in.type);

    if (f->insns[cast].op != vir::Op::Bitcast || state->use_counts[cast] != 1)
        return false;
    const uint32_t v = state->resolve(f->insns[cast].a);
    if (f->insns[v].op != vir::Op::Vinsert || lane_bytes(f, v) >= size)
        return false;
    const uint32_t whole = rebuilt_vector(state, v, in.b * size, size);
    if (!whole)
        return false;
    use_count_increment(state, whole);
    if (f->insns[whole].type == f->insns[cast].type) {
        use_count_decrement(state, cast);
        f->insns[q].a = whole;
        return true;
    }
    use_count_decrement(state, v);
    f->insns[cast].a = whole;
    return true;
}

/* the bits of v, a constant number */
bool constant_bits(const State *state, uint32_t v, uint64_t *bits)
{
    const vir::Insn &in = state->f->insns[v];

    if (!state->is_constant(v) ||
        (in.op != vir::Op::Iconst && in.op != vir::Op::Fconst))
        return false;
    *bits = static_cast<uint64_t>(in.c) << 32 | uint64_t{in.b};
    return true;
}

/* the constant of a type of 4 or 8 bytes that is the low ones of `bits` */
uint32_t constant_of_bits(State *state, vir::Type type, uint64_t bits)
{
    const auto low = static_cast<uint32_t>(bits);

    if (type == vir::Type::F32)
        return constant_make(state, vir::Op::Fconst, type, 0, low, 0);
    if (type == vir::Type::F64)
        return constant_make(state, vir::Op::Fconst, type, 0, low,
                             static_cast<uint32_t>(bits >> 32));
    return constant_integer(state, type, static_cast<int64_t>(bits));
}

/* q takes 8 bytes out of a vector of narrower lanes, both of them constants: the constant */
bool wide_lane_constant(State *state, uint32_t q, uint32_t *r)
{
    const vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    const uint32_t v = whole_of(state, in.a);

    if (vir::type_size(in.type) != 8 ||
        vir::type_size(f->insns[v].type) != 16 || lane_bytes(f, v) != 4)
        return false;
    const std::array half = {lane_scalar(state, v, 2 * in.b, 4),
                             lane_scalar(state, v, 2 * in.b + 1, 4)};
    uint64_t low = 0, high = 0;
    if (!half[0] || !half[1] || !constant_bits(state, half[0], &low) ||
        !constant_bits(state, half[1], &high))
        return false;
    *r = constant_of_bits(state, in.type, high << 32 | (low & UINT32_MAX));
    return true;
}

/* q takes a lane out of a vector: the scalar that was put there, or the lane of an earlier vector.
   A lane is found by its bytes, so that it is followed through a wider scalar as well: two floats
   joined, moved as an f64 and split again.  A lane of a wider constant is a constant. */
bool lane_follow(State *state, uint32_t q, uint32_t *r)
{
    constexpr uint32_t STEPS_MAX = 16;
    const vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    const uint32_t size = vir::type_size(in.type);
    const vir::Type type = f->insns[in.a].type;
    uint32_t v = state->resolve(in.a), at = in.b * size;
    uint32_t vector = in.a, lane = in.b;

    if (lane_bytes(f, v) != size)
        return false;
    for (uint32_t step = 0; step < STEPS_MAX; step++) {
        const vir::Insn &from = f->insns[v];
        if (from.type == type)
            vector = v, lane = at / size;
        if (vir::type_size(from.type) != 16)
            break;
        if (from.op == vir::Op::Bitcast) {
            v = state->resolve(from.a);
            continue;
        }
        if (from.op != vir::Op::Vsplat && from.op != vir::Op::Vinsert)
            break;
        const uint32_t width = lane_bytes(f, v);
        if (width < size)
            break;
        uint32_t scalar = from.a;
        if (from.op == vir::Op::Vinsert) {
            if (from.c != at / width) {
                v = state->resolve(from.a);
                continue;
            }
            scalar = from.b;
        }
        if (width == size)
            return becomes(state, q, state->resolve(scalar), r);
        const uint32_t whole = whole_of(state, scalar);
        const vir::Insn &wide = f->insns[whole];
        uint64_t bits = 0;
        if (width == 8 && constant_bits(state, whole, &bits)) {
            *r = constant_of_bits(state, in.type, bits >> at % width * 8);
            return false;
        }
        if (wide.op != vir::Op::Vextract || vir::type_size(wide.type) != width)
            break;
        v = state->resolve(wide.a);
        at = wide.b * width + at % width;
    }
    if (vector == state->resolve(in.a) || vector == in.a)
        return false;
    use_count_decrement(state, in.a);
    use_count_increment(state, vector);
    state->f->insns[q].a = vector;
    state->f->insns[q].b = lane;
    return true;
}

/* the bitwise operation a vector instruction is, in x86's code or VIR's own */
enum class Bitwise : uint8_t { None, And, Or, Xor, Not };

Bitwise bitwise_of(const State *state, const vir::Insn &in)
{
    if (!vir::type_is_vector(in.type))
        return Bitwise::None;
    if (in.op == vir::Op::And)
        return Bitwise::And;
    if (in.op == vir::Op::Or)
        return Bitwise::Or;
    if (in.op == vir::Op::Xor)
        return Bitwise::Xor;
    if (in.op == vir::Op::Not)
        return Bitwise::Not;
    if (in.op != vir::Op::X86 || !state->bitwise.known)
        return Bitwise::None;
    if (in.c == state->bitwise.op_and)
        return Bitwise::And;
    if (in.c == state->bitwise.op_or)
        return Bitwise::Or;
    if (in.c == state->bitwise.op_xor)
        return Bitwise::Xor;
    return Bitwise::None;
}

/* whether every bit of v is `bit` */
bool bits_all(const State *state, uint32_t v, int64_t bit)
{
    int64_t k = 0;
    const vir::Insn &in = state->f->insns[whole_of(state, v)];

    return in.op == vir::Op::Vsplat &&
           value_integer_constant(state, state->resolve(in.a), &k) && k == bit;
}

/* the vector of which v is the complement, 0: none */
uint32_t complement_of(const State *state, uint32_t v)
{
    const vir::Insn &in = state->f->insns[whole_of(state, v)];
    const Bitwise operation = bitwise_of(state, in);

    if (operation == Bitwise::Not)
        return whole_of(state, in.a);
    if (operation == Bitwise::Xor && bits_all(state, in.b, -1))
        return whole_of(state, in.a);
    if (operation == Bitwise::Xor && bits_all(state, in.a, -1))
        return whole_of(state, in.b);
    return 0;
}

/* whether q alone reads v, a value shortly before it, but for lanes taken out that nothing reads
   (what promoting a class leaves of its copies, until the pass's end) */
bool read_once(const State *state, uint32_t v, uint32_t q)
{
    constexpr uint32_t DISTANCE_MAX = 64;
    uint32_t reads = state->use_counts[v];

    if (reads == 1)
        return true;
    if (v >= q || q - v > DISTANCE_MAX || q >= state->value_count)
        return false;
    for (uint32_t i = v + 1; i < q; i++)
        if (state->f->insns[i].op == vir::Op::Vextract &&
            !state->use_counts[i] && state->f->insns[i].a == v)
            reads--;
    return reads == 1;
}

/* whether v is `value & ~mask`; the value */
bool clear_side(const State *state, uint32_t v, uint32_t mask, uint32_t *value)
{
    const vir::Insn &in = state->f->insns[v];

    if (bitwise_of(state, in) != Bitwise::And)
        return false;
    if (complement_of(state, in.a) == mask) {
        *value = state->resolve(in.b);
        return true;
    }
    *value = state->resolve(in.a);
    return complement_of(state, in.b) == mask;
}

} // namespace

/* a half of two joined halves is that half; the halves of one vector joined are the vector */
bool halves_simplify(State *state, uint32_t q, uint32_t *r)
{
    const vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    const vir::Insn first = f->insns[whole_of(state, in.a)];

    if (in.op == vir::Op::Vhalf) {
        if (first.op != vir::Op::Vjoin)
            return false;
        uint32_t half = first.a;
        if (in.b)
            half = first.b;
        return becomes(state, q, state->resolve(half), r);
    }
    const vir::Insn second = f->insns[whole_of(state, in.b)];
    if (first.op != vir::Op::Vhalf || second.op != vir::Op::Vhalf || first.b ||
        !second.b)
        return false;
    const uint32_t whole = whole_of(state, first.a);
    return whole == whole_of(state, second.a) && becomes(state, q, whole, r);
}

bool lanes_simplify(State *state, uint32_t q, uint32_t *r)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];

    if (in.op == vir::Op::Bitcast) {
        const uint32_t v = whole_of(state, in.a);
        uint64_t bits = 0;
        if (!vir::type_is_vector(in.type) && constant_bits(state, v, &bits)) {
            *r = constant_of_bits(state, in.type, bits);
            return false;
        }
        if (v == state->resolve(in.a) && f->insns[v].type != in.type)
            return false;
        return becomes(state, q, v, r);
    }
    if (vir::type_size(f->insns[in.a].type) != 16 ||
        f->insns[in.a].type == vir::Type::I16x8)
        return false;
    if (in.op == vir::Op::Vinsert) {
        const uint32_t vector = state->resolve(in.a);
        if (lane_scalar(state, vector, in.c, lane_bytes(f, q)) ==
            state->resolve(in.b))
            return becomes(state, q, vector, r);
        const uint32_t whole = rebuilt_vector(state, q, 0, 16);
        return whole && becomes(state, q, whole, r);
    }
    if (wide_lane_constant(state, q, r))
        return false;
    if (wide_lane_simplify(state, q))
        return true;
    return lane_follow(state, q, r);
}

/* the lowest lane of a vector as an operand of an arm64 instruction is the vector: what is above a
   scalar in its register is no part of it */
bool neon_operands_simplify(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const bool is_into = f->insns[q].op == vir::Op::Neoninto ||
                         (f->insns[q].flags & vir::VirInsnFlagInto);
    bool changed = false;

    auto widen = [&](uint32_t &operand) {
        const uint32_t v = state->resolve(operand);
        const vir::Insn &from = f->insns[v];
        if (from.op != vir::Op::Vextract || from.b ||
            (from.type != vir::Type::F64 && from.type != vir::Type::F32) ||
            vir::type_size(f->insns[from.a].type) != 16)
            return;
        use_count_decrement(state, v);
        use_count_increment(state, from.a);
        operand = from.a;
        changed = true;
    };
    if (!is_into)
        widen(f->insns[q].a);
    widen(f->insns[q].b);
    if (f->insns[q].op == vir::Op::Neoninto)
        widen(f->insns[q].c);
    return changed;
}

/* bits and'ed with none are none, and those and'ed with all or or'ed with none themselves; and
   `(t & mask) | (e & ~mask)` is one choice by the mask's bits.  Each side read here alone:
   otherwise it is computed all the same. */
bool mask_choice_simplify(State *state, uint32_t q, uint32_t *r)
{
    const vir::Insn in = state->f->insns[q];
    const Bitwise operation = bitwise_of(state, in);

    if (operation != Bitwise::And && operation != Bitwise::Or)
        return false;
    const std::array<uint32_t, 2> side = {state->resolve(in.a),
                                          state->resolve(in.b)};
    for (uint32_t s = 0; s < 2; s++) {
        uint32_t left = 0;
        if (operation == Bitwise::And && bits_all(state, side[s], 0))
            left = side[s];
        else if ((operation == Bitwise::And && bits_all(state, side[s], -1)) ||
                 (operation == Bitwise::Or && bits_all(state, side[s], 0)))
            left = side[1 - s];
        if (!left || state->f->insns[left].type != in.type)
            continue;
        *r = left;
        return false;
    }
    if (operation != Bitwise::Or || in.type == vir::Type::I16x8 ||
        !read_once(state, side[0], q) || !read_once(state, side[1], q))
        return false;
    for (uint32_t s = 0; s < 2; s++) {
        const vir::Insn set = state->f->insns[side[s]];
        if (bitwise_of(state, set) != Bitwise::And)
            continue;
        const std::array<uint32_t, 2> of = {state->resolve(set.a),
                                            state->resolve(set.b)};
        for (uint32_t m = 0; m < 2; m++) {
            const uint32_t mask = of[m], kept = of[1 - m];
            uint32_t clear = 0;
            if (!clear_side(state, side[1 - s], whole_of(state, mask),
                            &clear) ||
                state->f->insns[mask].type != in.type ||
                state->f->insns[kept].type != in.type ||
                state->f->insns[clear].type != in.type)
                continue;
            use_count_increment(state, mask);
            use_count_increment(state, kept);
            use_count_increment(state, clear);
            use_count_decrement(state, in.a);
            use_count_decrement(state, in.b);
            state->f->insns[q] = {.op = vir::Op::Vbitsel,
                                  .type = in.type,
                                  .a = mask,
                                  .b = kept,
                                  .c = clear};
            return true;
        }
    }
    return false;
}

} // namespace vir::simplify
