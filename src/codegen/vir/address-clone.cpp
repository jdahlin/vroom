/*
 * Address cloning (x86-64): a pointer plus a constant that several loads and stores use
 * becomes one pointer addition in front of each of them.
 *
 *     p = ptradd b, 776            p1 = ptradd b, 776;  load p1
 *     load p; ...; store p, x  =>  ...;  p2 = ptradd b, 776;  store p2, x
 *
 * A pointer addition with a single use, the next instruction's address, is its displacement
 * (the lowering folds it, arch/x64/vir/folds.cpp); with two or more uses it is a register of
 * its own and an lea.  The clones are single-use, so each folds, and `p` lives no longer: the
 * base does instead, which is live anyway where it is used again, and several offsets of one
 * base share it.  What keeps `p` (a call argument, a stored pointer) is left as it was.
 *
 * An indexed address whose base adds a constant, an element of a row of a table
 * (zlib's crc32 braid: crc_braid_table[k][byte]), is rewritten so the constant comes last:
 *
 *     r = ptradd b, 1024                      p1 = ptradd b, x
 *     p = ptradd r, x;  load p        =>      p2 = ptradd p1, 1024;  load p2
 *
 * which the lowering makes one operand, 1024(b,x,4) with x's scale (folds.cpp,
 * x64::vir_memory_offset_fold), instead of an lea of the row and an access through it.
 *
 * Only for x86-64 (displacements reach +-2 GiB; arm64's scaled and unscaled immediates are
 * a few KiB and what the lowering folds there is decided by its own range), and not for the
 * addresses of frame slots, which the slot passes handle.  -fno-address-clone leaves it out.
 */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "simplify.h"

namespace codegen
{

/* load or store q (after prev in block b) at p = ptradd(ptradd(base, k), x), p of one use:
 * its address becomes ptradd(ptradd(base, x), k), the two right before q; the old additions
 * lose a use each (left), and go when none is left */
static bool virbuild_address_row_reorder(CodegenContext *e, uint32_t b,
                                         uint32_t prev, uint32_t q, uint32_t p,
                                         const uint32_t *cnt, uint32_t *left)
{
    VirbuildContext *V = e->vir_builder;
    uint64_t ncnt = static_cast<uint64_t>(V->insn_count) + 1;
    int64_t k;

    if (p >= ncnt - 1 || cnt[p] != 1 ||
        V->insns[p].insn.op != vir::Op::Ptradd ||
        V->insns[p].block == VIRBUILD_BLOCK_NONE)
        return false;
    uint32_t row = virbuild_value_resolve(V, V->insns[p].insn.a),
             x = virbuild_value_resolve(V, V->insns[p].insn.b);
    if (row >= ncnt - 1 || V->insns[row].insn.op != vir::Op::Ptradd ||
        V->insns[row].block == VIRBUILD_BLOCK_NONE ||
        virbuild_value_integer_constant(V, x, &k))
        return false;
    uint32_t base = virbuild_value_resolve(V, V->insns[row].insn.a),
             off = virbuild_value_resolve(V, V->insns[row].insn.b);
    if (V->insns[base].insn.op == vir::Op::Slotaddr ||
        !virbuild_value_integer_constant(V, off, &k) ||
        k != static_cast<int32_t>(k))
        return false;
    uint32_t indexed =
                 virbuild_preir_insn_add(e, vir::Op::Ptradd, vir::Type::Ptr,
                                         V->insns[p].insn.flags, base, x, 0, b),
             offset = virbuild_preir_insn_add(
                 e, vir::Op::Ptradd, vir::Type::Ptr, V->insns[row].insn.flags,
                 indexed, off, 0, b);
    V->insns[indexed].next = offset;
    V->insns[offset].next = q;
    if (prev)
        V->insns[prev].next = indexed;
    else
        V->blocks[b].first_insn = indexed;
    V->insns[q].insn.a = offset;
    left[p]--;
    left[row]--;
    return true;
}

} // namespace codegen

VPRIV bool virbuild_addresses_clone(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    uint64_t ncnt = static_cast<uint64_t>(V->insn_count) + 1;
    uint32_t *cnt, *left;
    bool any = false;

    if (!CODEGEN_IS_X64(e->compile_context) ||
        !e->unit->options->optimize.address_clone)
        return false;
    cnt = static_cast<uint32_t *>(
        virbuild_pass_scratch_get(e, 2 * ncnt * sizeof *cnt));
    left = cnt + ncnt;
    memset(cnt, 0, static_cast<size_t>(2 * ncnt) * sizeof *cnt);
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];

        for (uint32_t p = V->blocks[b].first_parameter; p; p = V->insns[p].next)
            if (V->forward[p] == p)
                VIRBUILD_FOR_EACH_OPERAND(V, p, o,
                                          cnt[virbuild_value_resolve(V, *o)]++);
        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next)
            if (virbuild_value_resolve(V, q) == q &&
                !virbuild_promote_store_is_dead(V, q))
                VIRBUILD_FOR_EACH_OPERAND(V, q, o,
                                          cnt[virbuild_value_resolve(V, *o)]++);
        if (V->blocks[b].terminator)
            VIRBUILD_FOR_EACH_OPERAND(V, V->blocks[b].terminator, o,
                                      cnt[virbuild_value_resolve(V, *o)]++);
    }
    memcpy(left, cnt,
           static_cast<size_t>(ncnt) *
               sizeof *cnt); /* the uses a pointer addition has left */
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i], prev = 0, q, next;

        for (q = V->blocks[b].first_insn; q; prev = q, q = next) {
            vir::Op op = V->insns[q].insn.op;
            uint32_t p, base, off, clone;
            int64_t k;

            next = V->insns[q].next;
            if ((op != vir::Op::Load && op != vir::Op::Store) ||
                virbuild_value_resolve(V, q) != q ||
                virbuild_promote_store_is_dead(V, q))
                continue;
            p = virbuild_value_resolve(V, V->insns[q].insn.a);
            if (codegen::virbuild_address_row_reorder(e, b, prev, q, p, cnt,
                                                      left)) {
                prev = V->insns[q].insn.a; /* (the instruction before q now) */
                any = true;
                continue;
            }
            if (p >= ncnt - 1 || cnt[p] < 2 ||
                V->insns[p].insn.op != vir::Op::Ptradd ||
                V->insns[p].block == VIRBUILD_BLOCK_NONE)
                continue;
            base = virbuild_value_resolve(V, V->insns[p].insn.a);
            off = virbuild_value_resolve(V, V->insns[p].insn.b);
            if (V->insns[base].insn.op == vir::Op::Slotaddr ||
                !virbuild_value_integer_constant(V, off, &k) ||
                k != static_cast<int32_t>(k))
                continue;
            clone = virbuild_preir_insn_add(e, vir::Op::Ptradd, vir::Type::Ptr,
                                            V->insns[p].insn.flags, base, off,
                                            0, b);
            V->insns[clone].next = q;
            if (prev)
                V->insns[prev].next = clone;
            else
                V->blocks[b].first_insn = clone;
            V->insns[q].insn.a = clone;
            left[p]--;
            prev = clone;
            any = true;
        }
    }
    /* a pointer addition all of whose uses were cloned has none: out of its block */
    for (uint32_t i = 0; any && i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i], prev = 0, q, next;

        for (q = V->blocks[b].first_insn; q; q = next) {
            next = V->insns[q].next;
            if (q < ncnt - 1 && cnt[q] >= 1 && left[q] == 0 &&
                V->insns[q].insn.op == vir::Op::Ptradd) {
                if (prev)
                    V->insns[prev].next = next;
                else
                    V->blocks[b].first_insn = next;
                if (V->blocks[b].last_insn == q)
                    V->blocks[b].last_insn = prev;
            } else {
                prev = q;
            }
        }
    }
    return any;
}
