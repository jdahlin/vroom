/*
 * copies.cpp: the conversions that are no instruction on a target, out of the way of its register
 * allocator.  The last thing in front of a lowering (x86-64's and arm64's): the function is not well typed
 * afterwards.
 */
#include <string.h>

#include "common/span.h"
#include "vir-internal.h"
#include "vir/pass.h"
#include "vir/register-allocation.h"
#include "vir/target-traits.h"

namespace vir
{

namespace
{

/* the value whose register holds v's bits: under casts between a pointer and a number, when `scalar` allows it
   the low half of 64 bits, unless f->scratch says that the half stays, and with `vectors` casts between
   vectors of one size and, when `scalar` allows it, a float that is a vector's low lane; v itself when it
   is no copy */
uint32_t copied_value(const Function *f, uint32_t v, bool scalar, bool vectors)
{
    for (;;) {
        const Insn &in = f->insns[v];
        const bool cast =
            in.op == Op::I2p || in.op == Op::P2i ||
            (vectors && in.op == Op::Bitcast && type_is_vector(in.type) &&
             type_is_vector(f->insns[in.a].type));
        const bool low = vectors && scalar && in.op == Op::Vextract && !in.b &&
                         register_class(in.type);
        const bool half = scalar && in.op == Op::Trunc &&
                          in.type == Type::I32 &&
                          f->insns[in.a].type == Type::I64 && !f->scratch[v];

        if (!cast && !low && !half)
            return v;
        v = in.a;
    }
}

/* in reads the low part of a register, whatever is above it, and its own type says how much (a
   store and a compare are marked) */
bool reads_low_part(const Function *f, const Insn &in)
{
    switch (in.op) {
    case Op::Fadd:
    case Op::Fsub:
    case Op::Fmul:
    case Op::Fdiv:
        return !type_is_vector(in.type);
    case Op::Fneg:
    case Op::Fabs:
    case Op::Fsqrt:
    case Op::Fround:
    case Op::Fma:
    case Op::Fmin:
    case Op::Fmax:
        return !type_is_vector(in.type) && target_traits(f).scalars_are_lanes;
    case Op::Bitcast: /* (to a general register) */
        return !type_is_vector(in.type) && !register_class(in.type) &&
               target_traits(f).scalars_are_lanes;
    case Op::Vsplat:
    case Op::Vinsert:
        return target_traits(f).scalars_are_lanes;
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::Lshr:
    case Op::Ashr:
        return in.type == Type::I32;
    case Op::
        Store: /* (of a float, or of a number of 32 bits: its flags have the width) */
        return !type_is_vector(f->insns[in.b].type) &&
               (register_class(f->insns[in.b].type) ||
                f->insns[in.b].type == Type::I32);
    case Op::Icmp:
        return f->insns[in.a].type == Type::I32;
    default:
        return false;
    }
}

/* f->scratch: the values that something reads, but for those that need the low part alone, when
   `whole` asks for the others */
void readers_mark(Function *f, bool whole)
{
    memset(f->scratch, 0, size_t{f->insn_count} * 4);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {

        if (whole && reads_low_part(f, f->insns[i]))
            continue;
        OperandIterator it = operand_iterator(f, &f->insns[i], false);
        for (uint32_t *p = nullptr; (p = operand_iterator_next(&it));)
            f->scratch[*p] = 1;
    }
}

} // namespace

/* A cast between vectors, or between a pointer and a number, is no instruction, but its result is a
   value of its own to the allocator: where both live on, a second register and a copy.  What reads the
   cast reads what it casts, and with `vectors` a scalar operation the vector that its operand is the low
   lane of.  So is the low half of a number (a counter of 64 bits that a sum reads as an int): what reads
   it reads the number, when that leaves no reader of the half, else both registers live on.  The types no
   longer fit after this, which only the lowering sees. */
void copies_bypass(Function *f, bool vectors)
{
    bool changed = false;

    readers_mark(f, true);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const bool scalar = reads_low_part(f, f->insns[i]);

        if (scalar && f->insns[i].op == Op::Icmp)
            f->insns[i].flags |= VirInsnFlagLowHalf;

        OperandIterator it = operand_iterator(f, &f->insns[i], false);
        for (uint32_t *p = nullptr; (p = operand_iterator_next(&it));) {
            const uint32_t v = copied_value(f, *p, scalar, vectors);
            changed |= v != *p;
            *p = v;
        }
        if (vectors && scalar && f->insns[i].op == Op::Store &&
            type_is_vector(f->insns[f->insns[i].b].type))
            f->insns[i].flags |= VirInsnFlagLowLane;
    }
    if (!changed)
        return;
    /* (a variable that was a copy nothing reads now is in what it was a copy of) */
    if (f->debug_value_count)
        readers_mark(f, false);
    for (auto &record : common::vspan(f->debug_values, f->debug_value_count))
        if (record.value && !f->scratch[record.value])
            record.value = copied_value(f, record.value, true, vectors);
    dead_values_remove(f);
    function_compact(f);
}

} // namespace vir
