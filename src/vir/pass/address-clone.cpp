/*
 * address-clone (doc/PLAN-vir-passes.md, the port of codegen/vir/address-clone.cpp; x86-64): a
 * pointer plus a constant that several loads and stores use becomes one pointer addition in
 * front of each of them.
 *
 *     p = ptradd b, 776            p1 = ptradd b, 776;  load p1
 *     load p; ...; store p, x  =>  ...;  p2 = ptradd b, 776;  store p2, x
 *
 * A pointer addition with a single use, the next instruction's address, is its displacement
 * (the lowering folds it, arch/x64/vir/folds.cpp); with two or more uses it is a register of
 * its own and an lea.  The clones are single-use, so each folds, and `p` lives no longer: the
 * base does instead, which is live anyway where it is used again, and several offsets of one
 * base share it.  What keeps `p` (a call argument, a stored pointer) is left as it was; a `p`
 * all of whose uses were cloned goes.
 *
 * An indexed address whose base adds a constant, an element of a row of a table (zlib's crc32
 * braid: crc_braid_table[k][byte]), is rewritten so the constant comes last:
 *
 *     r = ptradd b, 1024                      p1 = ptradd b, x
 *     p = ptradd r, x;  load p        =>      p2 = ptradd p1, 1024;  load p2
 *
 * which the lowering makes one operand, 1024(b,x,4) with x's scale (folds.cpp,
 * x64::vir_memory_offset_fold), instead of an lea of the row and an access through it.
 *
 * Only for x86-64 (displacements reach +-2 GiB; arm64's scaled and unscaled immediates are a
 * few KiB and what the lowering folds there is decided by its own range), and not for the
 * addresses of frame slots, which the slot passes handle.  -fno-address-clone leaves it out.
 *
 * Which additions qualify depends only on the use counts before the pass, so it is decided
 * first; the blocks with a cloned use or an addition that goes are then rebuilt on the editing
 * layer (vir/edit.h).  Scratch: f->scratch per value, the uses in the low bits, ADDRESS_CLONE
 * flags above; a block to rebuild is marked in its terminator's word (a terminator has no uses).
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t CLONE_QUALIFIES = 1u << 31, CLONE_REBUILD = 1u << 30,
                   CLONE_ROW = 1u << 29, CLONE_COUNT = (1u << 29) - 1;

/* p is a pointer addition of a constant that fits a displacement to something not a slot */
bool clone_candidate(const vir::Function *f, uint32_t p)
{
    const vir::Insn *in = &f->insns[p];

    if (in->op != vir::Op::Ptradd)
        return false;
    const vir::Insn *base = &f->insns[in->a], *off = &f->insns[in->b];
    if (base->op == vir::Op::Slotaddr || off->op != vir::Op::Iconst)
        return false;
    auto k = static_cast<int64_t>(static_cast<uint64_t>(off->b) |
                                  static_cast<uint64_t>(off->c) << 32);
    return k == static_cast<int32_t>(k);
}

/* the address q reads, if q is a load or store whose address qualifies; else 0 */
uint32_t clone_address(const vir::Function *f, const uint32_t *s, uint32_t q)
{
    const vir::Insn *in = &f->insns[q];

    if (in->op != vir::Op::Load && in->op != vir::Op::Store)
        return 0;
    if (in->a >= f->insn_count || !(s[in->a] & CLONE_QUALIFIES))
        return 0;
    return in->a;
}

bool row_offset_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

    if (in->op != vir::Op::Iconst)
        return false;
    *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                              static_cast<uint64_t>(in->c) << 32);
    if (in->type == vir::Type::I32)
        *k = static_cast<int32_t>(in->b);
    return true;
}

/* the address p of load or store q is ptradd(ptradd(base, k), x), p of one use: the row
 * addition, else 0 */
uint32_t row_address(const vir::Function *f, const uint32_t *s, uint32_t q)
{
    const vir::Insn *in = &f->insns[q];
    int64_t k;

    if (in->op != vir::Op::Load && in->op != vir::Op::Store)
        return 0;
    uint32_t p = in->a;
    if (p < f->constant_count || p >= f->insn_count ||
        (s[p] & CLONE_COUNT) != 1 || f->insns[p].op != vir::Op::Ptradd)
        return 0;
    uint32_t row = f->insns[p].a, x = f->insns[p].b;
    if (row < f->constant_count || f->insns[row].op != vir::Op::Ptradd ||
        row_offset_constant(f, x, &k))
        return 0;
    if (f->insns[f->insns[row].a].op == vir::Op::Slotaddr ||
        !row_offset_constant(f, f->insns[row].b, &k) ||
        k != static_cast<int32_t>(k))
        return 0;
    return row;
}

} // namespace

bool address_clone_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *s = f->scratch;
    bool any = false;

    if (f->target != vir::Target::X8664linux)
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++)
        s[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            vir::OperandIterator it;
            const uint32_t *p;

            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count && (s[*p] & CLONE_COUNT) < CLONE_COUNT)
                    s[*p]++;
        }
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            if ((s[i] & CLONE_COUNT) >= 2 && clone_candidate(f, i))
                s[i] |= CLONE_QUALIFIES;
    }
    /* each cloned use leaves its addition one use fewer; the blocks of those uses rebuilt */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t t = vir::block_terminator(f, b);

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            uint32_t p = clone_address(f, s, i), row = row_address(f, s, i);

            if (row && t) {
                s[f->insns[i].a]--, s[row]--;
                s[f->insns[i].a] |= CLONE_ROW, s[row] |= CLONE_ROW;
                s[i] |= CLONE_ROW;
                s[t] |= CLONE_REBUILD;
                any = true;
                continue;
            }
            if (!p || !t)
                continue;
            s[p]--;
            s[t] |= CLONE_REBUILD;
            any = true;
        }
    }
    if (!any)
        return false;
    /* an addition left with no use goes: its block is rebuilt too */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t t = vir::block_terminator(f, b);

        for (uint32_t i = k->first; t && i < k->first + k->insn_count; i++)
            if ((s[i] & (CLONE_QUALIFIES | CLONE_ROW)) && !(s[i] & CLONE_COUNT))
                s[t] |= CLONE_REBUILD;
    }
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t first = f->blocks[b].first, n = f->blocks[b].insn_count,
                 t = vir::block_terminator(f, b);

        if (!t || !(s[t] & CLONE_REBUILD))
            continue;
        ed.block_restart(b);
        for (uint32_t i = first; i < first + n; i++) {
            uint32_t p = clone_address(f, s, i);

            if ((s[i] & (CLONE_QUALIFIES | CLONE_ROW)) &&
                !(s[i] & CLONE_COUNT) && f->insns[i].op == vir::Op::Ptradd)
                continue; /* (no use left) */
            if ((s[i] & CLONE_ROW) && f->insns[i].op != vir::Op::Ptradd) {
                const vir::Insn *a = &f->insns[f->insns[i].a];
                const vir::Insn *row = &f->insns[a->a];
                vir::Insn indexed = *a, offset = *row;

                indexed.a = row->a, indexed.b = a->b;
                uint32_t pi = ed.insert(indexed, i);
                offset.a = pi;
                uint32_t po = ed.insert(offset, i), q = ed.copy(i);
                if (q)
                    f->insns[q].a = po;
                continue;
            }
            if (!p) {
                ed.copy(i);
                continue;
            }
            uint32_t clone = ed.insert(f->insns[p], i), q = ed.copy(i);
            if (q)
                f->insns[q].a = clone;
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
