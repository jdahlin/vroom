/* Loop constants: what a loop computes each time round that costs instructions, made once in front of it (virbuild_loop_constants_pin). */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "vectorize.h"
#include "common/span.h"

/* The loop's constants that cost instructions each time round, made once in front of it (block
 * pre, which only the loop follows): a symbol's address, a float constant, a compare's bound
 * that is no immediate.  Only in a loop without calls (they would need callee-saved registers),
 * at most 6, and only as the operands named here: a call's callee and a block copy's size stay
 * constants.  This is the one place VIR hoists anything (PLAN-vir.md: no LICM in 1.0);
 * -fhoist-loop-constants, on at -O2 */
VPRIV void virbuild_loop_constants_pin(virbuild_vectorize_state *S,
                                       uint32_t pre)
{
    codegen_context *e = S->context;
    virbuild_context *V = e->vir_builder;
    uint32_t from[6], to[6], n = 0;

    for (auto loop_block : S->loop_blocks_range())
        for (uint32_t q = V->blocks[loop_block].first_insn; q;
             q = V->insns[q].next)
            if (!virbuild_vectorize_insn_is_skipped(V, q) &&
                vir::opcode_table[V->insns[q].insn.op].effects &
                    (vir::VIR_EFFECT_C | vir::VIR_EFFECT_A | vir::VIR_EFFECT_T))
                return;
    /* a vector splat of a constant (_mm256_set1_epi16(1)): made once in front of the loop,
       equal ones once (a vector constant costs a move, a transfer and a broadcast) */
    uint32_t splat_from[4], splat_to[4], splats = 0;

    for (auto loop_block : S->loop_blocks_range())
        for (uint32_t q = V->blocks[loop_block].first_insn; q;
             q = V->insns[q].next) {
            vir::Insn in = V->insns[q].insn;
            uint32_t m =
                0; /* the operands that may be pinned: bit 0 a, 1 b, 2 c */

            if (q >= S->value_count || virbuild_vectorize_insn_is_skipped(V, q))
                continue;
            if (in.op == vir::VIR_OP_VSPLAT &&
                V->insns[virbuild_value_resolve(V, in.a)].block ==
                    VIRBUILD_BLOCK_NONE) {
                uint32_t operand = virbuild_value_resolve(V, in.a), j = 0;
                for (; j < splats; j++)
                    if (splat_from[j] == operand &&
                        V->insns[splat_to[j]].insn.type == in.type)
                        break;
                if (j == splats) {
                    if (splats == 4)
                        continue;
                    splat_from[j] = operand;
                    splat_to[j] = virbuild_block_insn_append(
                        e, pre, vir::VIR_OP_VSPLAT, in.type, in.flags, operand,
                        in.b, in.c);
                    splats++;
                }
                V->forward[q] = splat_to[j];
                V->insns[q].insn = VCC_LITERAL(vir::Insn, vir::VIR_OP_NOP,
                                               vir::VIR_TYPE_VOID, 0, 0, 0, 0);
                continue;
            }
            switch (in.op) {
            case vir::VIR_OP_LOAD:
            case vir::VIR_OP_PTRADD:
                m = 1;
                break;
            case vir::VIR_OP_STORE: {
                if ((in.flags & vir::VIR_INSN_FLAG_VOL)) {
                    m = 0;
                } else {
                    m = 3;
                }
            } break;
            case vir::VIR_OP_FADD:
            case vir::VIR_OP_FSUB:
            case vir::VIR_OP_FMUL:
            case vir::VIR_OP_FDIV:
            case vir::VIR_OP_FCMP:
                m = 3;
                break;
            case vir::VIR_OP_FMA:
                m = 7;
                break;
            case vir::VIR_OP_SELECT: {
                if (V->insns[q].insn.type == vir::VIR_TYPE_F32 ||
                    V->insns[q].insn.type == vir::VIR_TYPE_F64) {
                    m = 6;
                } else {
                    m = 0;
                }
            } break;
            case vir::VIR_OP_ICMP:
                m = 2;
                break;
            default:
                break;
            }
            if (in.op == vir::VIR_OP_LOAD &&
                (in.flags & vir::VIR_INSN_FLAG_VOL))
                m = 0;
            for (int k = 0; k < 3; k++) {
                uint32_t *w = k == 0   ? &V->insns[q].insn.a
                              : k == 1 ? &V->insns[q].insn.b
                                       : &V->insns[q].insn.c,
                         v, x = 0, j;
                vir::Insn c;

                if (!(m >> k & 1))
                    continue;
                v = virbuild_value_resolve(V, *w);
                c = V->insns[v].insn;
                if (V->insns[v].block != VIRBUILD_BLOCK_NONE)
                    continue;
                if (c.op ==
                    vir::
                        VIR_OP_ICONST) { /* (a compare's bound: add and sub take 12 bits, or 12 shifted by 12) */
                    uint64_t u;
                    if (c.type == vir::VIR_TYPE_I32) {
                        u = static_cast<uint64_t>(
                            static_cast<int64_t>(static_cast<int32_t>(c.b)));
                    } else {
                        u = static_cast<uint64_t>(c.b) |
                            static_cast<uint64_t>(c.c) << 32;
                    }
                    uint64_t a;
                    if (static_cast<int64_t>(u) < 0) {
                        a = 0 - u;
                    } else {
                        a = u;
                    }

                    if (in.op != vir::VIR_OP_ICMP ||
                        c.type == vir::VIR_TYPE_PTR || !(a & ~0xfffull) ||
                        !(a & ~0xfff000ull))
                        continue;
                } else if (c.op == vir::VIR_OP_FCONST) {
                    if (!c.b && !c.c)
                        continue;
                } else if (c.op != vir::VIR_OP_SYMADDR) {
                    continue;
                }
                for (j = 0; j < n && from[j] != v; j++)
                    ;
                if (j == n) {
                    if (n == 6)
                        continue;
                    if (c.op == vir::VIR_OP_SYMADDR)
                        x = virbuild_block_insn_append(
                            e, pre, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, v,
                            virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0),
                            0);
                    else if (c.op == vir::VIR_OP_ICONST)
                        x = virbuild_block_insn_append(
                            e, pre, vir::VIR_OP_ADD, c.type, 0, v,
                            virbuild_constant_integer(e, c.type, 0), 0);
                    else if (c.type == vir::VIR_TYPE_F32)
                        x = virbuild_block_insn_append(
                            e, pre, vir::VIR_OP_BITCAST, vir::VIR_TYPE_F32, 0,
                            virbuild_constant_integer(
                                e, vir::VIR_TYPE_I32,
                                static_cast<int32_t>(c.b)),
                            0, 0);
                    else
                        x = virbuild_block_insn_append(
                            e, pre, vir::VIR_OP_BITCAST, vir::VIR_TYPE_F64, 0,
                            virbuild_constant_integer(
                                e, vir::VIR_TYPE_I64,
                                static_cast<int64_t>(
                                    static_cast<uint64_t>(c.b) |
                                    static_cast<uint64_t>(c.c) << 32)),
                            0, 0);
                    from[n] = v, to[n++] = x;
                }
                if (k == 0) {
                    w = &V->insns[q].insn.a;
                } else if (k == 1) {
                    w = &V->insns[q].insn.b;
                } else {
                    w = &V->insns[q].insn.c;
                } /* (V->p may have moved) */
                *w = to[j];
            }
        }
}
