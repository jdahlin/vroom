/*
 * address-offsets (x86-64): the constant of an index is the address's displacement.
 *
 *     s = x * 4;  i = s + 4;  p = ptradd b, i        t = x * 4;  i = ptradd b, t;  p = ptradd i, 4
 *     load p                                  =>      load p
 *
 * `first[n + 1]` with a 64-bit n: the lowering makes `4(%rdi,%rsi,4)` of the second form (an
 * indexed address, then a constant, then the access: arch/x64/vir/folds.cpp) and a shift, an lea and
 * a plain access of the first.  Every reader of the addition i is the index of a ptradd in i's
 * block, so i goes; each of them (an unrolled loop's second load and store, of one array or of two)
 * gets an indexed address of its own in front of it, where the lowering folds it.  A constant that is
 * added to p (the field, in `object->digits[n - 1]`) joins that displacement.  Only for x86-64,
 * whose displacements reach +-2 GiB.
 */
#include <algorithm>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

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

/* p is ptradd b, i with i = x + k in front of it in the block that begins at first */
bool has_offset_index(const vir::Function *f, uint32_t p, uint32_t first,
                      int64_t *k)
{
    const vir::Insn &in = f->insns[p];
    int64_t unused = 0;

    if (in.op != vir::Op::Ptradd || in.b < std::max(first, f->constant_count) ||
        in.b >= p || f->insns[in.a].op == vir::Op::Slotaddr)
        return false;
    const vir::Insn &sum = f->insns[in.b];
    return sum.op == vir::Op::Add && sum.type == vir::Type::I64 &&
           offset_constant(f, sum.b, k) && !offset_constant(f, sum.a, &unused);
}

} // namespace

bool address_offsets_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::target_traits(f).scaled_addresses)
        return false;
    uint32_t *uses = f->scratch;
    uint32_t found = 0;
    int64_t k = 0;

    memset(uses, 0, f->insn_count * sizeof *uses);
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            uses[*o]++;
    }
    /* uses: those that are no such index */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        for (uint32_t p = block.first; p < block.first + block.insn_count; p++)
            if (has_offset_index(f, p, block.first, &k)) {
                uses[f->insns[p].b]--;
                found++;
            }
    }
    if (!found)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block block = f->blocks[b];
        bool changes = false;

        for (uint32_t p = block.first; p < block.first + block.insn_count; p++)
            changes = changes || (has_offset_index(f, p, block.first, &k) &&
                                  !uses[f->insns[p].b]);
        if (!changes)
            continue;
        ed.block_restart(b);
        for (uint32_t p = block.first; p < block.first + block.insn_count;
             p++) {
            /* (p itself, or a constant added to it, which is then its one reader) */
            vir::Insn in = f->insns[p];
            int64_t field = 0;
            if (in.op == vir::Op::Ptradd && in.a >= block.first &&
                uses[in.a] == 1 && offset_constant(f, in.b, &field) &&
                has_offset_index(f, in.a, block.first, &k) &&
                !uses[f->insns[in.a].b] &&
                k + field == static_cast<int32_t>(k + field))
                in = f->insns[in.a];
            else if (!has_offset_index(f, p, block.first, &k) || uses[in.b]) {
                ed.copy(p);
                continue;
            }
            const vir::Insn sum = f->insns[in.b];
            const uint32_t indexed = ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                                                         .type = vir::Type::Ptr,
                                                         .a = in.a,
                                                         .b = sum.a},
                                               p);
            uint32_t displacement = sum.b;
            if (field) {
                const auto bits = static_cast<uint64_t>(k + field);
                displacement =
                    ed.insert({.op = vir::Op::Iconst,
                               .type = vir::Type::I64,
                               .b = static_cast<uint32_t>(bits),
                               .c = static_cast<uint32_t>(bits >> 32)},
                              p);
            }
            ed.replace(p, ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                                              .type = vir::Type::Ptr,
                                              .a = indexed,
                                              .b = displacement},
                                    p));
        }
    }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
