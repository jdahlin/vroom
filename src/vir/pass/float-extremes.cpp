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
 * It goes behind the other selects by the same compare (the index of the largest so far), which
 * then read the flags of the compare in front of them.
 *
 * On lanes the compare is a vfcmp and the choice a vbitsel by its mask, the vectorizer's form:
 * minps and maxps instead of a compare and three logic instructions.
 *
 * As LLVM's X86ISD::FMIN and FMAX.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t OrderedLess = 2,
                   OrderedGreater = 4; /* (fcmp's conditions) */

/* makes the select q an fmin or fmax if it is one; the compare it was chosen by, 0: it is none */
uint32_t extreme_make(vir::Function *f, uint32_t q)
{
    vir::Insn &in = f->insns[q];
    const uint32_t by = in.a;

    vir::Op compared = vir::Op::Fcmp;
    if (in.op == vir::Op::Vbitsel &&
        (in.type == vir::Type::F32x4 || in.type == vir::Type::F64x2))
        compared = vir::Op::Vfcmp;
    else if (in.op != vir::Op::Select ||
             (in.type != vir::Type::F32 && in.type != vir::Type::F64))
        return 0;
    const vir::Insn &compare = f->insns[in.a];
    const uint32_t condition = compare.flags & 15;
    if (compare.op != compared ||
        (condition != OrderedLess && condition != OrderedGreater))
        return 0;
    /* the smaller of the two is chosen where they are ordered */
    bool smaller = condition == OrderedLess;
    if (in.b == compare.b && in.c == compare.a)
        smaller = !smaller;
    else if (in.b != compare.a || in.c != compare.b)
        return 0;
    vir::Op op = vir::Op::Fmax;
    if (smaller)
        op = vir::Op::Fmin;
    in = {.op = op, .type = in.type, .a = in.b, .b = in.c};
    return by;
}

struct ExtremesBehind {
    vir::Function *f;
    const uint32_t
        *by; /* per value: the compare that chose it, 0: it is no new extreme */

    /* instruction v is a select by the compare of extreme q in front of it, which does not read q */
    bool reads_flags(uint32_t q, uint32_t v) const
    {
        const vir::Insn &in = f->insns[v];

        return in.op == vir::Op::Select && in.a == by[q] && in.b != q &&
               in.c != q;
    }
    /* the extremes of the block behind the selects that follow them */
    void block_make(vir::Editor &ed, uint32_t b) const
    {
        const vir::Block k = f->blocks[b];
        const uint32_t end = k.first + k.insn_count;

        ed.block_restart(b);
        for (uint32_t v = k.first; v < end; v++) {
            uint32_t next = v + 1;

            while (by[v] && next < end && reads_flags(v, next))
                ed.copy(next++);
            ed.copy(v);
            v = next - 1;
        }
    }
    bool has_flags_read(uint32_t b) const
    {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v + 1 < k.first + k.insn_count; v++)
            if (by[v] && reads_flags(v, v + 1))
                return true;
        return false;
    }
};

} // namespace

bool float_extremes_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t made = 0;

    for (uint32_t q = 0; q < f->insn_count; q++) {
        f->scratch[q] = 0;
        if (q >= f->constant_count)
            f->scratch[q] = extreme_make(f, q);
        if (f->scratch[q])
            made++;
    }
    if (!made)
        return false;
    ctx->changes += made;
    const ExtremesBehind behind = {.f = f, .by = f->scratch};
    const uint32_t blocks = f->block_count;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++)
        if (behind.has_flags_read(b))
            behind.block_make(ed, b);
    if (ed.changes && !ed.finish())
        return true;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
