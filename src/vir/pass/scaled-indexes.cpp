/*
 * scaled-indexes (x86-64): an index that several loads and stores scale by 2, 4 or 8 is scaled in
 * the address of each, where the scale costs nothing.
 *
 *     m = mul i, 4                         m1 = mul i, 4;  p = ptradd a, m1;  x = load p
 *     p = ptradd a, m;  x = load p    =>   ...
 *     ...                                  m2 = mul i, 4;  q = ptradd a, m2;  store q, y
 *     q = ptradd a, m;  store q, y
 *
 * The lowering folds a scale that one address reads (arch/x64/vir/instructions.cpp); one that two
 * read was a copy and a shift in a register of its own.  The index is in a register in place of the
 * product.  Only when every reader is such an address: else the product is made all the same.
 *
 * Why: `t = a[i]; a[i] = a[j]; a[j] = t` had two shifts and two copies in every round of
 * llvm-test-suite's fannkuch.
 *
 * Scratch: f->scratch per value: how often it is read, and how often as such an address's index.
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir
{

namespace
{

constexpr uint32_t INDEX_READ = 1u << 16, READS = INDEX_READ - 1;

bool is_scale(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (v < f->constant_count || in.type != vir::Type::I64 ||
        in.a < f->constant_count || !vir::alias::integer_constant(f, in.b, &k))
        return false;
    if (in.op == vir::Op::Shl)
        return k >= 1 && k <= 3;
    return in.op == vir::Op::Mul && (k == 2 || k == 4 || k == 8);
}

/* v is read once, by the load or store behind it, as its address */
bool is_only_an_address(const vir::Function *f, uint32_t v, uint32_t end)
{
    if ((f->scratch[v] & READS) != 1 || v + 1 >= end)
        return false;
    const vir::Insn &access = f->insns[v + 1];

    return (access.op == vir::Op::Load || access.op == vir::Op::Store) &&
           access.a == v;
}

/* v adds a scaled index to a pointer, for the access behind it, maybe through a displacement */
bool is_indexed_address(const vir::Function *f, uint32_t v, uint32_t end)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (in.op != vir::Op::Ptradd || !is_scale(f, in.b))
        return false;
    if (is_only_an_address(f, v, end))
        return true;
    if ((f->scratch[v] & READS) != 1 || v + 1 >= end)
        return false;
    const vir::Insn &field = f->insns[v + 1];

    return field.op == vir::Op::Ptradd && field.a == v &&
           vir::alias::integer_constant(f, field.b, &k) &&
           k == static_cast<int32_t>(k) && is_only_an_address(f, v + 1, end);
}

/* scale v has several readers, all of them indexed addresses */
bool is_shared(const vir::Function *f, uint32_t v)
{
    const uint32_t reads = f->scratch[v] & READS;

    return reads > 1 && reads < READS && f->scratch[v] / INDEX_READ == reads;
}

/* the reads of each value, a count that stops at READS */
void reads_count(vir::Function *f)
{
    for (uint32_t v = 0; v < f->insn_count; v++)
        f->scratch[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                if (*o < f->insn_count && f->scratch[*o] < READS)
                    f->scratch[*o]++;
        }
    }
}

} // namespace

bool scaled_indexes_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::target_traits(f).scaled_addresses)
        return false;
    reads_count(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t end = f->blocks[b].first + f->blocks[b].insn_count;

        for (uint32_t v = f->blocks[b].first; v < end; v++)
            if (is_indexed_address(f, v, end) &&
                f->scratch[f->insns[v].b] / INDEX_READ < READS)
                f->scratch[f->insns[v].b] += INDEX_READ;
    }
    vir::Editor ed(f);
    uint32_t made = 0;
    const uint32_t blocks = f->block_count;

    for (uint32_t b = 0; b < blocks; b++) {
        const uint32_t first = f->blocks[b].first,
                       end = first + f->blocks[b].insn_count;
        bool any = false;

        for (uint32_t v = first; v < end && !any; v++)
            any = is_indexed_address(f, v, end) && is_shared(f, f->insns[v].b);
        if (!any)
            continue;
        ed.block_restart(b);
        for (uint32_t v = first; v < end; v++) {
            if (!is_indexed_address(f, v, end) ||
                !is_shared(f, f->insns[v].b)) {
                ed.copy(v);
                continue;
            }
            const uint32_t scaled = ed.insert(f->insns[f->insns[v].b], v),
                           address = ed.copy(v);
            if (address)
                f->insns[address].b = scaled;
            made++;
        }
    }
    if (!made || !ed.finish())
        return false;
    ctx->changes += made;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
