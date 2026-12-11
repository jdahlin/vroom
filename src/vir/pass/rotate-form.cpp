/*
 * rotate-form: (x << k) | (x >> (width - k)), 0 < k < width, is x rotated left by k (xor and add
 * of the two shifts likewise: their bits do not overlap), as C code writes a rotate and as
 * __builtin_rotateleft32 is built.  One rotl in place of two shifts, an or and the copy the
 * second shift of x needs.  After the simplifier, which knows no rotl; the shifts left unused go.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* v is the shift named of some value by a constant: the value and the count
   (a shift reads its count modulo the width: the low word is enough) */
bool constant_shift(const vir::Function *f, uint32_t v, vir::Op op,
                    uint32_t *value, uint32_t *count)
{
    const vir::Insn *in = &f->insns[v];

    if (v < f->constant_count || in->op != op || in->b >= f->constant_count ||
        f->insns[in->b].op != vir::Op::Iconst)
        return false;
    *value = in->a;
    *count = f->insns[in->b].b;
    return true;
}

bool rotate_make(vir::Function *f, uint32_t q)
{
    vir::Insn *in = &f->insns[q];

    if ((in->op != vir::Op::Or && in->op != vir::Op::Xor &&
         in->op != vir::Op::Add) ||
        (in->type != vir::Type::I32 && in->type != vir::Type::I64))
        return false;
    uint32_t width = 64;

    if (in->type == vir::Type::I32)
        width = 32;
    for (int side = 0; side < 2; side++) {
        uint32_t left = in->a, right = in->b, x = 0, y = 0, k = 0, m = 0;

        if (side)
            left = in->b, right = in->a;
        if (!constant_shift(f, left, vir::Op::Shl, &x, &k) ||
            !constant_shift(f, right, vir::Op::Lshr, &y, &m) || x != y || !k ||
            k >= width || m != width - k)
            continue;
        /* the left shift's constant becomes rotl's b, which has the result
           type and is the count itself: one of another type, or outside the
           width, stays two shifts */
        const vir::Insn &count = f->insns[f->insns[left].b];
        if (count.type != in->type || count.c)
            continue;
        in->op = vir::Op::Rotl;
        in->flags = 0;
        in->a = x;
        in->b = f->insns[left].b;
        return true;
    }
    return false;
}

} // namespace

bool rotate_form_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t made = 0;

    for (uint32_t q = f->constant_count; q < f->insn_count; q++)
        if (rotate_make(f, q))
            made++;
    if (!made)
        return false;
    ctx->changes += made;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
