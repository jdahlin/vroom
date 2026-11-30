/* Pack the complete 16-byte chunks of a short, fixed-trip unsigned byte OR.
 * The scalar loop handles the remaining bytes and carries the original seed. */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "vectorize.h"
#include "simplify.h"
#include "common/span.h"

VPRIV bool virbuild_byte_or_reduce(virbuild_vectorize_state *S)
{
    codegen_context *e = S->context;
    virbuild_context *V = e->vir_builder;
    uint32_t h = S->header, pre = S->predecessor;
    vir::Insn entry = V->insns[V->blocks[pre].terminator].insn;
    if (entry.op != vir::VIR_OP_BR || entry.a != h)
        return false;
    vir::Insn branch = V->insns[V->blocks[h].terminator].insn;
    uint32_t cond = virbuild_value_resolve(V, branch.a);
    vir::Insn cmp = V->insns[cond].insn;
    if (cmp.op != vir::VIR_OP_ICMP)
        return false;
    uint32_t index = virbuild_value_resolve(V, cmp.a);
    int64_t limit, initial;
    if (V->insns[index].insn.op != vir::VIR_OP_BPARAM ||
        V->insns[index].block != h ||
        !virbuild_value_integer_constant(V, virbuild_value_resolve(V, cmp.b),
                                         &limit))
        return false;
    /* Normalize the common i < count and i <= last forms. */
    unsigned cc = cmp.flags & 15;
    if (branch.b == S->exit) {
        static const unsigned inverse[] = {1, 0, 5, 4, 3, 2, 9, 8, 7, 6};
        cc = inverse[cc];
    }
    if ((cc != 2 && cc != 3 && cc != 6 && cc != 7) || limit < 0 || limit > 256)
        return false;
    unsigned count = static_cast<unsigned>(limit) + (cc == 3 || cc == 7);
    if (count < 16 || count > 256)
        return false;

    uint32_t acc = 0;
    for (uint32_t p = V->blocks[h].first_parameter; p; p = V->insns[p].next) {
        if (V->forward[p] != p || p == index)
            continue;
        if (acc || V->insns[p].insn.type != vir::VIR_TYPE_I32)
            return false;
        acc = p;
    }
    if (!acc)
        return false;
    uint32_t ie = V->insns[index].insn.b, ae = V->insns[acc].insn.b;
    if (!virbuild_value_integer_constant(
            V, virbuild_value_resolve(V, V->extra[ie + S->predecessor_index]),
            &initial) ||
        initial)
        return false;
    uint32_t step = virbuild_value_resolve(V, V->extra[ie + S->latch_index]);
    uint32_t update = virbuild_value_resolve(V, V->extra[ae + S->latch_index]);
    vir::Insn add = V->insns[step].insn, merge = V->insns[update].insn;
    if (add.op != vir::VIR_OP_ADD ||
        virbuild_value_resolve(V, add.a) != index ||
        !virbuild_value_integer_constant(V, virbuild_value_resolve(V, add.b),
                                         &initial) ||
        initial != 1 || merge.op != vir::VIR_OP_OR)
        return false;
    uint32_t left = virbuild_value_resolve(V, merge.a),
             right = virbuild_value_resolve(V, merge.b);
    uint32_t load;
    if (left == acc) {
        load = right;
    } else {
        load = left;
    }
    if ((left != acc && right != acc) ||
        V->insns[load].insn.op != vir::VIR_OP_LOAD ||
        (V->insns[load].insn.flags &
         (vir::VIR_INSN_FLAG_VOL | vir::VIR_INSN_FLAG_MS | 3)))
        return false;
    uint32_t addr = virbuild_value_resolve(V, V->insns[load].insn.a);
    vir::Insn ptr = V->insns[addr].insn;
    if (ptr.op != vir::VIR_OP_PTRADD ||
        virbuild_value_resolve(V, ptr.b) != index)
        return false;
    uint32_t base = virbuild_value_resolve(V, ptr.a);
    if (base >= S->value_count ||
        (V->insns[base].block != VIRBUILD_BLOCK_NONE &&
         S->in_loop[V->insns[base].block]))
        return false;
    /* Only the header test may execute on the final (empty) iteration.
	 * All loop-body operations must belong to the matched expression. */
    for (auto loop_block : S->loop_blocks_range()) {
        uint32_t b = loop_block;
        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next) {
            if (virbuild_vectorize_insn_is_skipped(V, q))
                continue;
            if (b == h ? q != cond
                       : (q != step && q != addr && q != load && q != update))
                return false;
        }
    }
    if (V->insns[load].block == VIRBUILD_BLOCK_NONE ||
        !S->in_loop[V->insns[load].block])
        return false;
    uint32_t packed = 0;
    for (unsigned off = 0; off + 16 <= count; off += 16) {
        uint32_t p = base;
        if (off)
            p = virbuild_block_insn_append(
                e, pre, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, base,
                virbuild_constant_integer(e, vir::VIR_TYPE_I64, off), 0);
        uint32_t pair = virbuild_block_insn_append(
            e, pre, vir::VIR_OP_LOAD, vir::VIR_TYPE_I64X2, 3, p, 0, 0);
        if (packed) {
            packed = virbuild_block_insn_append(e, pre, vir::VIR_OP_OR,
                                                vir::VIR_TYPE_I64X2, 0, packed,
                                                pair, 0);
        } else {
            packed = pair;
        }
    }
    uint32_t lo = virbuild_block_insn_append(
        e, pre, vir::VIR_OP_VEXTRACT, vir::VIR_TYPE_I64, 0, packed, 0, 0);
    uint32_t hi = virbuild_block_insn_append(
        e, pre, vir::VIR_OP_VEXTRACT, vir::VIR_TYPE_I64, 0, packed, 1, 0);
    uint32_t bits = virbuild_block_insn_append(e, pre, vir::VIR_OP_OR,
                                               vir::VIR_TYPE_I64, 0, lo, hi, 0);
    for (unsigned shift = 32; shift >= 8; shift /= 2) {
        uint32_t hi2 = virbuild_block_insn_append(
            e, pre, vir::VIR_OP_LSHR, vir::VIR_TYPE_I64, 0, bits,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, shift), 0);
        bits = virbuild_block_insn_append(e, pre, vir::VIR_OP_OR,
                                          vir::VIR_TYPE_I64, 0, bits, hi2, 0);
    }
    uint32_t byte = virbuild_block_insn_append(
        e, pre, vir::VIR_OP_EXT, vir::VIR_TYPE_I32, 0, bits, 0, 0);
    uint32_t seed = V->extra[ae + S->predecessor_index];
    V->extra[ae + S->predecessor_index] = virbuild_block_insn_append(
        e, pre, vir::VIR_OP_OR, vir::VIR_TYPE_I32, 0, seed, byte, 0);
    V->extra[ie + S->predecessor_index] =
        virbuild_constant_integer(e, V->insns[index].insn.type, count & ~15u);
    return true;
}
