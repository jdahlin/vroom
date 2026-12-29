/*
 * An instruction as what it does and its operands, apart: for the passes that find two pieces of code to be
 * the same (merge-blocks, default-cases).
 */
#pragma once
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "common/hash.h"

namespace vir
{

/* the instruction without the operands that are values, and those in order; false: its lists are not
   ones this knows */
struct InsnShape {
    vir::Insn insn = {};
    std::array<uint64_t, 16> operand = {};
    uint32_t count = 0;
    const uint32_t *signature = nullptr; /* a call's */

    bool read(vir::Function *f, uint32_t v)
    {
        insn = f->insns[v];
        count = 0;
        if (insn.op == vir::Op::Invoke || insn.op == vir::Op::Asm)
            return false;
        vir::Insn direct = insn;
        vir::OperandIterator it = vir::operand_iterator(f, &insn, false);

        while (const uint32_t *p = vir::operand_iterator_next(&it)) {
            if (count == operand.size())
                return false;
            operand[count++] = *p;
            if (p == &insn.a)
                direct.a = 0;
            else if (p == &insn.b)
                direct.b = 0;
            else if (p == &insn.c)
                direct.c = 0;
            else if (insn.op != vir::Op::Call && insn.op != vir::Op::Br &&
                     insn.op != vir::Op::Ret)
                return false;
        }
        /* (a call has a list and a signature of its own: how many operands it has is in `count`) */
        signature = nullptr;
        if (insn.op == vir::Op::Call) {
            signature = &f->extra[insn.b];
            direct.b = direct.c = 0;
        }
        /* (so have a jump's arguments and a return's values) */
        if (insn.op == vir::Op::Br || insn.op == vir::Op::Ret)
            direct.c = 0;
        insn = direct;
        return true;
    }

    uint64_t hash(uint64_t seed) const
    {
        seed = common::hash_combine(
            seed, static_cast<uint64_t>(insn.op) << 32 |
                      static_cast<uint64_t>(insn.type) << 16 | insn.flags);
        seed = common::hash_combine(seed, static_cast<uint64_t>(insn.a) << 32 |
                                              insn.b);
        seed = common::hash_combine(seed, insn.c);
        for (uint32_t i = 0; i < count; i++)
            seed = common::hash_combine(seed, operand[i]);
        return seed;
    }

    /* the same but for the operands */
    bool does_as(const InsnShape &other) const
    {
        if (insn.op != other.insn.op || insn.type != other.insn.type ||
            insn.flags != other.insn.flags || insn.a != other.insn.a ||
            insn.b != other.insn.b || insn.c != other.insn.c ||
            count != other.count)
            return false;
        return !signature ||
               std::equal(signature,
                          signature + 3 +
                              2 * vir::signature_group_count(signature[0]),
                          other.signature);
    }

    bool operator==(const InsnShape &other) const
    {
        if (!does_as(other))
            return false;
        for (uint32_t i = 0; i < count; i++)
            if (operand[i] != other.operand[i])
                return false;
        return true;
    }
};

} // namespace vir
