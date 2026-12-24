/*
 * address-offsets (x86-64): the constant of an index is the address's displacement.
 *
 *     s = x * 4;  i = s + 4;  p = ptradd b, i        t = x * 4;  i = ptradd b, t;  p = ptradd i, 4
 *     load p                                  =>      load p
 *
 * `first[n + 1]` with a 64-bit n: the lowering makes `4(%rdi,%rsi,4)` of the second form (an
 * indexed address, then a constant, then the access: arch/x64/vir/folds.cpp) and a shift, an lea and
 * a plain access of the first.  The addition i is read once, by p, in the block of p and before it, and the base
 * is defined before i, so i itself becomes the indexed pointer and p its sum with the constant:
 * no instruction moves or is added.  Only for x86-64, whose displacements reach +-2 GiB.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

bool offset_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn &c = f->insns[v];

    if (v >= f->constant_count || c.op != vir::Op::Iconst ||
        c.type != vir::Type::I64)
        return false;
    *k = static_cast<int64_t>(static_cast<uint64_t>(c.b) |
                              static_cast<uint64_t>(c.c) << 32);
    return *k == static_cast<int32_t>(*k);
}

} // namespace

bool address_offsets_run(vir::Function *f, vir::PassContext *ctx)
{
    (void)ctx;
    if (f->target != vir::Target::X8664linux)
        return false;
    uint32_t *uses = f->scratch;
    bool changed = false;

    for (uint32_t v = 0; v < f->insn_count; v++)
        uses[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++) {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                uses[*o]++;
        }
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t first = f->blocks[b].first,
                 end = first + f->blocks[b].insn_count;

        for (uint32_t p = first; p < end; p++) {
            vir::Insn &in = f->insns[p];
            int64_t k = 0, unused = 0;

            if (in.op != vir::Op::Ptradd || in.b < f->constant_count ||
                in.b < first || in.b >= p)
                continue;
            uint32_t i = in.b, base = in.a;
            const vir::Insn sum = f->insns[i];

            if (sum.op != vir::Op::Add || sum.type != vir::Type::I64 ||
                uses[i] != 1 || !offset_constant(f, sum.b, &k) ||
                offset_constant(f, sum.a, &unused) ||
                (base >= first && base >= i) ||
                f->insns[base].op == vir::Op::Slotaddr)
                continue;
            vir::debug_values_forget(f, i);
            f->insns[i] = vir::Insn{.op = vir::Op::Ptradd,
                                    .type = vir::Type::Ptr,
                                    .flags = 0,
                                    .a = base,
                                    .b = sum.a,
                                    .c = 0};
            in.a = i;
            in.b = sum.b;
            changed = true;
        }
    }
    /* (the constants in order of first use) */
    if (changed && !vir::canon(f))
        return false;
    return changed;
}

} // namespace vir
