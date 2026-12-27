/*
 * float-extremes (every level; x86-64): the smaller or larger of two floats, chosen by a strict
 * compare of the two, is one operation.
 *
 *     v2:i32 = fcmp.olt v0, v1
 *     v3:f32 = select v2, v0, v1       =>     v3:f32 = fmin v0, v1
 *
 * minss and maxss give their second operand where the two are equal (0.0 and -0.0) or unordered,
 * as a select by a strict compare gives its last: `a < b ? a : b` is fmin a, b, `a < b ? b : a`
 * is fmax b, a.  `a <= b ? a : b` gives the first of two equal values, and b for a NaN: neither.
 *
 * As one operation it has no flags to keep, and its second operand may be in memory (load-sink):
 * the compare and the select both read the values, which kept them in registers.
 *
 * On lanes the compare is a vfcmp and the choice a vbitsel by its mask, the vectorizer's form:
 * minps and maxps instead of a compare and three logic instructions.
 *
 * As LLVM's X86ISD::FMIN and FMAX.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t OrderedLess = 2,
                   OrderedGreater = 4; /* (fcmp's conditions) */

/* makes the select q an fmin or fmax if it is one */
bool extreme_make(vir::Function *f, uint32_t q)
{
    vir::Insn &in = f->insns[q];

    vir::Op compared = vir::Op::Fcmp;
    if (in.op == vir::Op::Vbitsel &&
        (in.type == vir::Type::F32x4 || in.type == vir::Type::F64x2))
        compared = vir::Op::Vfcmp;
    else if (in.op != vir::Op::Select ||
             (in.type != vir::Type::F32 && in.type != vir::Type::F64))
        return false;
    const vir::Insn &compare = f->insns[in.a];
    const uint32_t condition = compare.flags & 15;
    if (compare.op != compared ||
        (condition != OrderedLess && condition != OrderedGreater))
        return false;
    /* the smaller of the two is chosen where they are ordered */
    bool smaller = condition == OrderedLess;
    if (in.b == compare.b && in.c == compare.a)
        smaller = !smaller;
    else if (in.b != compare.a || in.c != compare.b)
        return false;
    vir::Op op = vir::Op::Fmax;
    if (smaller)
        op = vir::Op::Fmin;
    in = {.op = op, .type = in.type, .a = in.b, .b = in.c};
    return true;
}

} // namespace

bool float_extremes_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t made = 0;

    for (uint32_t q = f->constant_count; q < f->insn_count; q++)
        if (extreme_make(f, q))
            made++;
    if (!made)
        return false;
    ctx->changes += made;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
