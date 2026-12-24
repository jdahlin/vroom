/* The simplifier's rules on the lanes of vectors:
 *
 *   - a vector whose every lane is that lane of one other vector is the other vector (a class of
 *     16 bytes that travelled as two f64);
 *   - a lane of a splat, or the lane just inserted, is the scalar; another lane than the one
 *     inserted is that lane of the vector inserted into;
 *   - the bits of the bits of a value are the bits of the value.
 */
#include <array>

#include "simplify-internal.h"

namespace vir::simplify
{

namespace
{

uint32_t lane_bytes(const vir::Function *f, uint32_t v)
{
    return vir::type_size(vir::type_element(f->insns[v].type));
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

/* the vector whose lanes the insertions that end in q put back in their places, 0: none */
uint32_t rebuilt_vector(const State *state, uint32_t q)
{
    const vir::Function *f = state->f;
    const uint32_t bytes = lane_bytes(f, q), lanes = 16 / bytes;
    std::array<uint32_t, 4> lane = {};
    uint32_t v = q;

    while (f->insns[v].op == vir::Op::Vinsert && lane_bytes(f, v) == bytes) {
        const vir::Insn &insert = f->insns[v];
        if (!lane[insert.c])
            lane[insert.c] = insert.b;
        v = bits_of(state, insert.a);
    }
    uint32_t whole = 0;
    if (f->insns[v].op != vir::Op::Vsplat || lane_bytes(f, v) != bytes)
        whole = whole_of(state, v); /* (it has the lanes not inserted) */
    for (uint32_t i = 0; i < lanes; i++) {
        uint32_t scalar = lane[i];
        if (!scalar && whole)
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
        if (v == state->resolve(in.a) && f->insns[v].type != in.type)
            return false;
        return becomes(state, q, v, r);
    }
    if (vir::type_size(f->insns[in.a].type) != 16 ||
        f->insns[in.a].type == vir::Type::I16x8)
        return false;
    if (in.op == vir::Op::Vinsert) {
        const uint32_t whole = rebuilt_vector(state, q);
        return whole && becomes(state, q, whole, r);
    }
    const uint32_t v = bits_of(state, in.a);
    const vir::Insn from = f->insns[v];
    if (lane_bytes(f, v) != vir::type_size(in.type) ||
        from.type == vir::Type::I16x8)
        return false;
    if (from.op == vir::Op::Vsplat)
        return becomes(state, q, state->resolve(from.a), r);
    if (from.op != vir::Op::Vinsert)
        return false;
    if (from.c == in.b)
        return becomes(state, q, state->resolve(from.b), r);
    if (f->insns[from.a].type != f->insns[in.a].type)
        return false;
    use_count_decrement(state, in.a);
    use_count_increment(state, from.a);
    f->insns[q].a = from.a;
    return true;
}

} // namespace vir::simplify
