/*
 * A value of 8 bytes as its two halves and back, a vector of 16 as two of 8: what pair-loads makes
 * of the pieces a slot's bytes were stored in, and slot-halves of an access of 8 bytes to two
 * floats.  Two floats are joined in a vector register, two integers shifted and or'ed.
 */
#pragma once
#include "vir/edit.h"

namespace vir
{

inline bool is_constant(const vir::Insn &in)
{
    return in.op == vir::Op::Iconst || in.op == vir::Op::Fconst;
}

/* makes the instructions at the end of ed's open block, at the source location of value at */
struct HalfBuilder {
    vir::Editor *ed = nullptr;
    uint32_t at = 0;

    uint32_t insn(vir::Op op, vir::Type type, uint32_t a, uint32_t b,
                  uint32_t c, uint16_t flags = 0) const
    {
        return ed->insert(
            vir::Insn{
                .op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }
    uint32_t as(uint32_t v, vir::Type type) const
    {
        if (ed->f->insns[v].type == type)
            return v;
        return insn(vir::Op::Bitcast, type, v, 0, 0);
    }
    /* the 4 bytes of v in the low half of an i64, the high one 0 */
    uint32_t wide(uint32_t v) const
    {
        return insn(vir::Op::Ext, vir::Type::I64, as(v, vir::Type::I32), 0, 0,
                    2);
    }
    uint32_t pair(uint32_t low, uint32_t high, vir::Type type) const
    {
        const vir::Insn x = ed->f->insns[low], y = ed->f->insns[high];
        vir::Type made = vir::Type::I64;
        uint32_t v = 0;

        if (is_constant(x) && is_constant(y)) {
            vir::Op op = vir::Op::Iconst;
            if (type == vir::Type::F64)
                op = vir::Op::Fconst;
            return insn(op, type, 0, x.b, y.b);
        }
        if (x.type == vir::Type::F32 && y.type == vir::Type::F32) {
            v = insn(vir::Op::Vsplat, vir::Type::F32x4, low, 0, 0);
            if (low != high)
                v = insn(vir::Op::Vinsert, vir::Type::F32x4, v, high, 1);
            v = insn(vir::Op::Bitcast, vir::Type::F64x2, v, 0, 0);
            v = insn(vir::Op::Vextract, vir::Type::F64, v, 0, 0);
            made = vir::Type::F64;
        } else {
            uint32_t up =
                insn(vir::Op::Shl, vir::Type::I64, wide(high),
                     insn(vir::Op::Iconst, vir::Type::I64, 0, 32, 0), 0);
            v = insn(vir::Op::Or, vir::Type::I64, wide(low), up, 0);
        }
        if (made != type)
            v = insn(vir::Op::Bitcast, type, v, 0, 0);
        return v;
    }
    /* the vector of which v is a lane of 8 bytes, 0: none */
    uint32_t vector_of(uint32_t v, uint32_t *lane) const
    {
        const vir::Insn *in = &ed->f->insns[v];
        while (in->op == vir::Op::Bitcast &&
               !vir::type_is_vector(ed->f->insns[ed->resolve(in->a)].type))
            in = &ed->f->insns[ed->resolve(in->a)];
        if (in->op != vir::Op::Vextract || vir::type_size(in->type) != 8)
            return 0;
        *lane = in->b;
        v = ed->resolve(in->a);
        while (ed->f->insns[v].op == vir::Op::Bitcast)
            v = ed->resolve(ed->f->insns[v].a);
        return v;
    }
    /* two halves of 8 bytes as a vector */
    uint32_t vector_pair(uint32_t low, uint32_t high, vir::Type type) const
    {
        uint32_t first = 0, second = 0;
        const uint32_t whole = vector_of(low, &first);
        if (whole && !first && whole == vector_of(high, &second) && second)
            return as(whole, type);
        vir::Type lane = vir::Type::I64, made = vir::Type::I64x2;
        if (ed->f->insns[low].type == vir::Type::F64 ||
            ed->f->insns[high].type == vir::Type::F64)
            lane = vir::Type::F64, made = vir::Type::F64x2;
        low = as(low, lane);
        high = as(high, lane);
        uint32_t v = insn(vir::Op::Vsplat, made, low, 0, 0);
        if (low != high)
            v = insn(vir::Op::Vinsert, made, v, high, 1);
        return as(v, type);
    }
    /* two halves of 16 or 32 bytes as one vector */
    uint32_t vector_joined(uint32_t low, uint32_t high, vir::Type type) const
    {
        const vir::Insn x = ed->f->insns[low], y = ed->f->insns[high];

        if (x.op == vir::Op::Vhalf && y.op == vir::Op::Vhalf && !x.b && y.b &&
            ed->resolve(x.a) == ed->resolve(y.a))
            return ed->resolve(x.a);
        return insn(vir::Op::Vjoin, type, low, high, 0);
    }
    /* `type`, narrower than the piece it is read from, at `offset` in it */
    uint32_t part(uint32_t v, vir::Type type, int64_t offset) const
    {
        vir::Type vector = vir::Type::F64x2;
        if (type == vir::Type::I64)
            vector = vir::Type::I64x2;
        else if (type == vir::Type::F32)
            vector = vir::Type::F32x4;
        else if (type == vir::Type::I32)
            vector = vir::Type::I32x4;
        /* (of a vector of more than 16 bytes, the half it is in first) */
        for (uint32_t size = vir::type_size(ed->f->insns[v].type);
             size > 16 && size > vir::type_size(type); size /= 2) {
            vir::Type half = vir::Type::I64x4;
            if (size == 32)
                half = vir::Type::I64x2;
            v = insn(vir::Op::Vhalf, half, v, offset >= size / 2, 0);
            offset %= size / 2;
        }
        const vir::Insn in = ed->f->insns[v];
        const vir::Type from = in.type;
        if (vir::type_is_vector(type))
            return as(v, type);
        uint32_t lane = 0;
        if (is_constant(in) && vir::type_size(from) == 8 &&
            vir::type_size(type) == 4) {
            vir::Op op = vir::Op::Iconst;
            if (type == vir::Type::F32)
                op = vir::Op::Fconst;
            uint32_t bits = in.b;
            if (offset)
                bits = in.c;
            return insn(op, type, 0, bits, 0);
        }
        const uint32_t whole = vector_of(v, &lane);
        if (whole) { /* (a lane of that vector itself) */
            v = whole;
            offset += lane * int64_t{8};
        } else if (from == vir::Type::I64) {
            if (offset)
                v = insn(vir::Op::Lshr, from, v,
                         insn(vir::Op::Iconst, vir::Type::I64, 0, 32, 0), 0);
            return as(insn(vir::Op::Trunc, vir::Type::I32, v, 0, 0), type);
        } else if (from == vir::Type::F64)
            v = insn(vir::Op::Vsplat, vir::Type::F64x2, v, 0, 0);
        return insn(vir::Op::Vextract, type, as(v, vector),
                    static_cast<uint32_t>(offset) / vir::type_size(type), 0);
    }
};

} // namespace vir
