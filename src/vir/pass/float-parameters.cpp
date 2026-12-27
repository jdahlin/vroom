/*
 * float-parameters: a block parameter that carries the bits of a float as an integer carries the
 * float.
 *
 *     b1(p:i64):                          b1(p:f64):
 *       x = bitcast p : f64                 ...x is p...
 *       ...                         =>      br b1(y)
 *       z = bitcast y : i64
 *       br b1(z)
 *
 * A record that is copied goes in integers, a complex number's two doubles too, and a promoted
 * slot's parameters have the type of the copy.  A loop then moved each number to a general register
 * and back every round, which takes longer than the addition (Misc/mandel-2).
 *
 * A parameter qualifies when it is only read as the float of its size, or passed on by a br to
 * another that qualifies, and something does read it.  Each br to it passes the float inside the
 * bitcast, or a bitcast made in front of the br; the parameter's readers have one of the new
 * parameter, for the simplifier to fold.
 *
 * Scratch: f->scratch per value (OTHER, CANDIDATE, READ_AS_FLOAT).
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t PARAMETERS_MAX = 64;

/* a value's state in f->scratch: no such parameter; one that nothing seen yet speaks against; one
   that is read as a float */
constexpr uint32_t OTHER = 0, CANDIDATE = 1, READ_AS_FLOAT = 2;

vir::Type float_of(vir::Type type)
{
    if (type == vir::Type::I64)
        return vir::Type::F64;
    if (type == vir::Type::I32)
        return vir::Type::F32;
    return vir::Type::Void;
}

/* the parameter that operand `at` of br `in` is passed to */
uint32_t parameter_passed_to(const vir::Function *f, const vir::Insn &in,
                             const uint32_t *at)
{
    return f->blocks[in.a].first + static_cast<uint32_t>(at - &f->extra[in.c]);
}

/* takes away the candidates that instruction i reads as something else, and marks those it reads as
   a float, itself or where it passes them; whether anything changed */
bool readers_check(vir::Function *f, uint32_t i)
{
    uint32_t *state = f->scratch;
    vir::Insn &in = f->insns[i];
    vir::OperandIterator it = {};
    bool any = false;

    vir::operand_iterator_init(&it, f, &in, false);
    for (const uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        if (*o >= f->insn_count || state[*o] == OTHER)
            continue;
        uint32_t reads_as = OTHER;

        if (in.op == vir::Op::Bitcast && in.type == float_of(f->insns[*o].type))
            reads_as = READ_AS_FLOAT;
        else if (in.op == vir::Op::Br)
            reads_as = state[parameter_passed_to(f, in, o)];
        if (reads_as == CANDIDATE || state[*o] == reads_as)
            continue;
        state[*o] = reads_as;
        any = true;
    }
    return any;
}

/* the parameters that qualify marked in f->scratch; false: none */
bool parameters_find(vir::Function *f)
{
    uint32_t *state = f->scratch;
    bool any = false;

    for (uint32_t v = 0; v < f->insn_count; v++)
        state[v] = OTHER;
    for (uint32_t b = 1; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        if (k.parameter_count > PARAMETERS_MAX ||
            (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            continue;
        for (uint32_t v = k.first; v < k.first + k.parameter_count; v++)
            if (float_of(f->insns[v].type) != vir::Type::Void) {
                state[v] = CANDIDATE;
                any = true;
            }
    }
    /* (one that goes takes with it those passed to it, most of them further up) */
    for (bool changed = any; changed;) {
        changed = false;
        for (uint32_t v = f->insn_count; v-- > f->constant_count;)
            changed = readers_check(f, v) || changed;
    }
    any = false;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (state[v] == CANDIDATE)
            state[v] = OTHER; /* (only handed round) */
        any = any || state[v] == READ_AS_FLOAT;
    }
    return any;
}

/* whether a parameter of the block from value `first` on qualifies */
bool any_qualifies(const vir::Function *f, uint32_t first, uint32_t count)
{
    for (uint32_t v = first; v < first + count; v++)
        if (f->scratch[v] == READ_AS_FLOAT)
            return true;
    return false;
}

struct FloatParameters {
    vir::Editor ed;
    uint32_t *first = nullptr; /* per block: its first value before the edit */

    uint32_t bitcast(uint32_t v, vir::Type type, uint32_t at)
    {
        return ed.insert(
            vir::Insn{.op = vir::Op::Bitcast, .type = type, .a = v}, at);
    }
    void parameters_make(const vir::Block &old);
    void branch_make(uint32_t t);
};

void FloatParameters::parameters_make(const vir::Block &old)
{
    vir::Function *f = ed.f;
    std::array<uint32_t, PARAMETERS_MAX> made = {};

    for (uint32_t i = 0; i < old.parameter_count; i++) {
        const uint32_t v = old.first + i;

        made[i] = ed.copy(v);
        if (f->scratch[v] == READ_AS_FLOAT && made[i])
            f->insns[made[i]].type = float_of(f->insns[v].type);
    }
    for (uint32_t i = 0; i < old.parameter_count; i++) {
        const uint32_t v = old.first + i;

        if (f->scratch[v] == READ_AS_FLOAT)
            ed.replace(v, bitcast(made[i], f->insns[v].type, v));
    }
}

/* br t again, passing floats to the parameters that are some now */
void FloatParameters::branch_make(uint32_t t)
{
    vir::Function *f = ed.f;
    vir::Insn br = f->insns[t];
    const uint32_t count = f->blocks[br.a].parameter_count;
    std::array<uint32_t, PARAMETERS_MAX> argument = {};

    for (uint32_t i = 0; i < count; i++) {
        const vir::Type type = float_of(f->insns[first[br.a] + i].type);

        argument[i] = f->extra[br.c + i];
        if (f->scratch[first[br.a] + i] != READ_AS_FLOAT)
            continue;
        const vir::Insn &in = f->insns[argument[i]];
        if (in.op == vir::Op::Bitcast && f->insns[in.a].type == type)
            argument[i] = in.a;
        else
            argument[i] = bitcast(argument[i], type, t);
    }
    br.c = vir::extra_add(f, argument.data(), count);
    ed.replace(t, ed.insert(br, t));
}

} // namespace

bool float_parameters_run(vir::Function *f, vir::PassContext *ctx)
{
    if (f->block_count < 2 || !parameters_find(f))
        return false;
    FloatParameters floats = {.ed = vir::Editor(f),
                              .first = vir::context_get()->bs[7]};
    const uint32_t blocks = f->block_count;

    for (uint32_t b = 0; b < blocks; b++)
        floats.first[b] = f->blocks[b].first;
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t t = vir::block_terminator(f, b);
        const bool has = any_qualifies(f, old.first, old.parameter_count);
        const bool passes =
            t && f->insns[t].op == vir::Op::Br &&
            any_qualifies(f, floats.first[f->insns[t].a],
                          f->blocks[f->insns[t].a].parameter_count);

        if (!has && !passes)
            continue;
        floats.ed.block_restart(b);
        floats.parameters_make(old);
        for (uint32_t v = old.first + old.parameter_count;
             v < old.first + old.insn_count; v++) {
            if (v == t && passes)
                floats.branch_make(t);
            else
                floats.ed.copy(v);
        }
    }
    ctx->changes += floats.ed.changes;
    return floats.ed.finish();
}

} // namespace vir
