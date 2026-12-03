/*
 * The loop vectorizer (RESEARCH-vectors.md 6; SPEC-vir.md 7.5), codegen/vir/vectorize.cpp; it works
 * on the pre-IR, after if-conversion and before the edges are split, where blocks and
 * instructions can still be added.
 *
 * A loop it takes: innermost; the header H has two predecessors (P outside, the latch) and ends
 * in `brif icmp(u, n)` with u linear in the iteration and n invariant; the body is a chain of
 * blocks with one way in and one way out.  Every parameter of H is an induction (p + K each
 * iteration), a sum, a shifted value or an ordered reduction.  The instructions are pure, loads or stores; a load or store of 4
 * or 8 bytes has a constant element-aligned stride. Indexed reads require proven separation
 * from every written object; invariant reads must be unreachable by the loop's stores.
 *
 * What it builds, in front of the loop, which stays as it is and runs what is left:
 *
 *   P:    ...  br VPRE
 *   VPRE: d = the iterations' span (n - u at entry), in 64 bits
 *         brif d >= 4*|step|, VPH, J
 *   VPH:  nv = trip count & ~3; the invariants' splats
 *   VB(cnt, the inductions, the sums' lanes):
 *         the body on four lanes; cnt -= 4; brif cnt != 0, VB, VX
 *   VX:   the sums folded;  br J
 *   J(the values of H's parameters after 0 or nv iterations):  br H
 *
 * The vector body executes the loads and stores of whole iterations of the scalar loop, in the
 * scalar loop's order within an iteration, so it reads and writes nothing the program would not
 * (4.1, 4.2).  Two accesses of one symbol at a distance of 1-3 iterations are allowed only when
 * the earlier iteration's one is not a store read back, and comes first in the body (6.3).
 * Nothing is reassociated: float reductions consume extracted lanes in scalar order (4.5).
 *
 * A value of the loop is one of: invariant (INV), linear in the iteration (LIN: an induction and
 * what add, sub, mul by a constant and ext make of it), different in each lane (VEC), a
 * comparison (MASK), a sum's parameter (RED) or its update (REDUPD).  `exact` says the linear
 * form holds as integers (an i32 operation without nsw may wrap): addresses and the trip count
 * need it, lanes do not.
 */

#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "vectorize.h"
#include "common/span.h"

static bool virbuild_vectorize_reject(virbuild_vectorize_state *S,
                                      const char *why)
{
    if (!S->why)
        S->why = why;
    return false;
}

static virbuild_vectorize_info *
virbuild_vectorize_info_touch(virbuild_vectorize_state *S, uint32_t v)
{
    codegen_context *e = S->context;

    VIRBUILD_ARRAY_GROW(S->touched, S->touched_count, S->touched_capacity, 1);
    S->touched[S->touched_count++] = v;
    return &S->infos[v];
}

/* v's record; a value from outside the loop gets one on first sight */
static virbuild_vectorize_info *
virbuild_vectorize_info_get(virbuild_vectorize_state *S, uint32_t v)
{
    virbuild_context *V = S->context->vir_builder;
    static _Thread_local virbuild_vectorize_info bad;
    virbuild_vectorize_info *x;
    const virbuild_preir_insn *q;

    if (v >= S->value_count) {
        bad = VCC_LITERAL(virbuild_vectorize_info,
                          .kind = VIRBUILD_VECTORIZE_KIND_BAD);
        return &bad;
    }
    x = &S->infos[v];
    if (x->kind)
        return x;
    q = &V->insns[v];
    if (q->block != VIRBUILD_BLOCK_NONE &&
        S->in_loop
            [q->block]) { /* (used before it was classified: not in the chain's order) */
        bad = VCC_LITERAL(virbuild_vectorize_info,
                          .kind = VIRBUILD_VECTORIZE_KIND_BAD);
        return &bad;
    }
    virbuild_vectorize_info_touch(S, v);
    *x = VCC_LITERAL(virbuild_vectorize_info,
                     .kind = VIRBUILD_VECTORIZE_KIND_INV, .is_exact = 1);
    if (q->block == VIRBUILD_BLOCK_NONE && q->insn.op == vir::VIR_OP_ICONST) {
        if (q->insn.type == vir::VIR_TYPE_I32) {
            x->constant = static_cast<int64_t>(static_cast<int32_t>(q->insn.b));
        } else {
            x->constant =
                static_cast<int64_t>(static_cast<uint64_t>(q->insn.b) |
                                     static_cast<uint64_t>(q->insn.c) << 32);
        }
    } else if (q->block == VIRBUILD_BLOCK_NONE &&
               q->insn.op == vir::VIR_OP_SYMADDR) {
        x->has_object = VIRBUILD_VECTORIZE_OBJECT_SYM,
        x->object_value = q->insn.a;
        x->constant =
            static_cast<int64_t>(static_cast<uint64_t>(q->insn.b) |
                                 static_cast<uint64_t>(q->insn.c) << 32);
    } else if (q->insn.type == vir::VIR_TYPE_PTR) {
        x->has_object = VIRBUILD_VECTORIZE_OBJECT_PTR, x->object_value = v;
    } else {
        x->term_value = v, x->term_factor = 1;
    }
    return x;
}

static bool
virbuild_vectorize_info_is_constant(const virbuild_vectorize_info *x)
{
    return x->kind == VIRBUILD_VECTORIZE_KIND_INV && x->is_exact &&
           !x->term_value && !x->has_object;
} /* a constant */
static bool virbuild_vectorize_info_is_linear(const virbuild_vectorize_info *x)
{
    return x->kind == VIRBUILD_VECTORIZE_KIND_INV ||
           x->kind == VIRBUILD_VECTORIZE_KIND_LIN;
}
static bool virbuild_vectorize_info_is_lane(const virbuild_vectorize_info *x)
{
    return x->kind == VIRBUILD_VECTORIZE_KIND_INV ||
           x->kind == VIRBUILD_VECTORIZE_KIND_LIN ||
           x->kind == VIRBUILD_VECTORIZE_KIND_VEC ||
           x->kind == VIRBUILD_VECTORIZE_KIND_CARRY;
}

/* r = a + s*b as linear forms; false when it has no such form (two objects, two invariant terms) */
static bool virbuild_vectorize_info_combine(virbuild_vectorize_info *r,
                                            const virbuild_vectorize_info *a,
                                            const virbuild_vectorize_info *b,
                                            int s)
{
    r->step = static_cast<int64_t>(static_cast<uint64_t>(a->step) +
                                   static_cast<uint64_t>(s) *
                                       static_cast<uint64_t>(b->step));
    r->constant = static_cast<int64_t>(static_cast<uint64_t>(a->constant) +
                                       static_cast<uint64_t>(s) *
                                           static_cast<uint64_t>(b->constant));
    if (b->has_object && (a->has_object || s < 0))
        return false;
    r->has_object = a->has_object ? a->has_object : b->has_object,
    r->object_value = a->has_object ? a->object_value : b->object_value;
    if (!a->term_value) {
        r->term_value = b->term_value, r->term_factor = s * b->term_factor;
    } else if (!b->term_value) {
        r->term_value = a->term_value, r->term_factor = a->term_factor;
    } else if (a->term_value == b->term_value) {
        r->term_value = a->term_value,
        r->term_factor = a->term_factor + s * b->term_factor;
        if (!r->term_factor)
            r->term_value = 0;
    } else {
        return false;
    }
    return true;
}

/* q is an invariant with no form of its own: itself as the term (a pointer keeps its object) */
static void virbuild_vectorize_info_opaque_set(virbuild_vectorize_state *S,
                                               uint32_t q,
                                               virbuild_vectorize_info *r)
{
    uint8_t ok = r->has_object;
    uint32_t ov = r->object_value;

    *r = VCC_LITERAL(virbuild_vectorize_info,
                     .kind = VIRBUILD_VECTORIZE_KIND_INV, .is_exact = 1,
                     .use_count = r->use_count, .term_value = q,
                     .term_factor = 1);
    if (S->context->vir_builder->insns[q].insn.type == vir::VIR_TYPE_PTR) {
        r->has_object = ok ? ok : VIRBUILD_VECTORIZE_OBJECT_PTR,
        r->object_value = ok ? ov : q;
        if (!ok)
            r->term_value = 0, r->term_factor = 0;
    }
}

VPRIV bool virbuild_vectorize_insn_is_skipped(virbuild_context *V, uint32_t q)
{
    return virbuild_value_resolve(V, q) != q ||
           virbuild_promote_store_is_dead(V, q) ||
           (V->insns[q].insn.op == vir::VIR_OP_MEMSET &&
            (V->insns[q].insn.flags & VIRBUILD_MEMSET_LIFETIME_FLAG));
}

/* instruction q of the loop: its kind.  false: the loop is not vectorized */
/* whether ty is the type of a scalar that the loop's integer lanes hold */
static bool
virbuild_vectorize_is_integer_lane(const virbuild_vectorize_state *S,
                                   uint32_t ty)
{
    if (S->lg == 1) /* (16-bit lanes: the low half of either width) */
        return ty == vir::VIR_TYPE_I32 || ty == vir::VIR_TYPE_I64;
    return ty == S->ity;
}

static bool virbuild_vectorize_insn_classify(virbuild_vectorize_state *S,
                                             uint32_t q)
{
    virbuild_context *V = S->context->vir_builder;
    vir::Insn in = V->insns[q].insn;
    const vir::OpcodeInfo *oi = &vir::opcode_table[in.op];
    uint32_t w[3] = {in.a, in.b, in.c};
    virbuild_vectorize_info *o[3] = {nullptr, nullptr, nullptr}, r = {0};
    bool allinv = true;
    uint32_t no = 0;

    for (int k = 0; k < 3; k++)
        if (virbuild_operand_kind_is_value(oi->operand_kinds[k])) {
            w[k] = virbuild_value_resolve(V, w[k]);
            o[k] = virbuild_vectorize_info_get(S, w[k]);
            if (w[k] < S->value_count && o[k]->use_count < 0xffff)
                o[k]->use_count++;
            allinv &= o[k]->kind == VIRBUILD_VECTORIZE_KIND_INV;
            no++;
        }
    for (auto entry : common::vspan(o, no))
        if (entry->kind == VIRBUILD_VECTORIZE_KIND_FOLD) {
            if (!(vir::opcode_table[in.op].effects & vir::VIR_EFFECT_P))
                return virbuild_vectorize_reject(
                    S, "an ordered reduction used by an effect");
            r.kind = VIRBUILD_VECTORIZE_KIND_FOLD;
            goto done;
        }
    for (uint32_t i = 0; i < S->reduction_count; i++)
        if (S->reductions[i].update == q) {
            virbuild_vectorize_info *x = virbuild_vectorize_info_get(
                S, virbuild_value_resolve(V, S->reductions[i].operand));

            if (!virbuild_vectorize_info_is_lane(x))
                return virbuild_vectorize_reject(S,
                                                 "a sum of what is not a lane");
            r.kind = VIRBUILD_VECTORIZE_KIND_REDUPD;
            goto done;
        }
    switch (in.op) {
    case vir::VIR_OP_ADD:
    case vir::VIR_OP_SUB:
    case vir::VIR_OP_PTRADD:
        if (virbuild_vectorize_info_is_linear(o[0]) &&
            virbuild_vectorize_info_is_linear(o[1])) {
            int selected;
            if (in.op == vir::VIR_OP_SUB) {
                selected = -1;
            } else {
                selected = 1;
            }
            bool rep =
                virbuild_vectorize_info_combine(&r, o[0], o[1], selected);
            bool ex = rep && o[0]->is_exact && o[1]->is_exact &&
                      (in.type != vir::VIR_TYPE_I32 ||
                       ((in.flags & vir::VIR_INSN_FLAG_NSW) &&
                        !o[0]->is_unsigned && !o[1]->is_unsigned));

            r.kind = allinv ? VIRBUILD_VECTORIZE_KIND_INV
                            : VIRBUILD_VECTORIZE_KIND_LIN,
            r.is_exact = ex;
            if (allinv && !ex)
                virbuild_vectorize_info_opaque_set(S, q, &r);
            else if (!ex && in.type != vir::VIR_TYPE_I32)
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
        } else {
            if (virbuild_vectorize_is_integer_lane(S, in.type) &&
                virbuild_vectorize_info_is_lane(o[0]) &&
                virbuild_vectorize_info_is_lane(o[1])) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_MUL:
    case vir::VIR_OP_SHL: {
        int kc;
        if (virbuild_vectorize_info_is_constant(o[1])) {
            kc = 1;
        } else if (in.op == vir::VIR_OP_MUL &&
                   virbuild_vectorize_info_is_constant(o[0])) {
            kc = 0;
        } else {
            kc = -1;
        }

        if (kc >= 0 && virbuild_vectorize_info_is_linear(o[1 - kc]) &&
            !o[1 - kc]->has_object &&
            (in.op == vir::VIR_OP_MUL ||
             (o[1]->constant >= 0 &&
              o[1]->constant <
                  (in.type == vir::VIR_TYPE_I64
                       ? 63
                       : 31)))) { /* (an i32 shift has no nsw: linear lanes, no exact form) */
            const virbuild_vectorize_info *x = o[1 - kc];
            uint64_t K;
            if (in.op == vir::VIR_OP_MUL) {
                K = static_cast<uint64_t>(o[kc]->constant);
            } else {
                K = 1ull << o[1]->constant;
            }

            r = VCC_LITERAL(
                virbuild_vectorize_info,
                .kind = (uint8_t)(allinv ? VIRBUILD_VECTORIZE_KIND_INV
                                         : VIRBUILD_VECTORIZE_KIND_LIN),
                .step = (int64_t)((uint64_t)x->step * K),
                .term_value = x->term_value,
                .term_factor = (int64_t)((uint64_t)x->term_factor * K),
                .constant = (int64_t)((uint64_t)x->constant * K));
            r.is_exact =
                x->is_exact &&
                (in.type != vir::VIR_TYPE_I32 ||
                 ((in.flags & vir::VIR_INSN_FLAG_NSW) && !x->is_unsigned));
            if (!r.term_factor)
                r.term_value = 0;
            if (allinv && !r.is_exact)
                virbuild_vectorize_info_opaque_set(S, q, &r);
            else if (!r.is_exact && in.type != vir::VIR_TYPE_I32)
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
        } else if (allinv) {
            virbuild_vectorize_info_opaque_set(S, q, &r);
        } else {
            if (in.op == vir::VIR_OP_MUL && in.type == vir::VIR_TYPE_I32 &&
                S->ity == vir::VIR_TYPE_I32 &&
                virbuild_vectorize_info_is_lane(o[0]) &&
                virbuild_vectorize_info_is_lane(o[1])) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            } /* (no multiply on 64-bit lanes) */
        }
        break;
    }
    case vir::VIR_OP_AND:
    case vir::VIR_OP_OR:
    case vir::VIR_OP_XOR:
    case vir::VIR_OP_NEG:
    case vir::VIR_OP_NOT:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else {
            if (virbuild_vectorize_is_integer_lane(S, in.type) &&
                virbuild_vectorize_info_is_lane(o[0]) &&
                (no < 2 || virbuild_vectorize_info_is_lane(o[1]))) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_EXT:
        if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2 &&
            in.type == vir::VIR_TYPE_I64 &&
            V->insns[w[0]].insn.type == vir::VIR_TYPE_I32 &&
            virbuild_vectorize_info_is_linear(o[0]) && o[0]->is_exact &&
            ((in.flags & vir::VIR_INSN_FLAG_MS)
                 ? !o[0]->is_unsigned
                 : o[0]->is_unsigned)) { /* (the extension that keeps its form's value) */
            r = *o[0];
            r.use_count = 0,
            r.entry_value = r.body_value = r.first_lane_value = r.lanes = 0,
            r.is_unsigned = 0;
        } else if (allinv) {
            virbuild_vectorize_info_opaque_set(S, q, &r);
        } else if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2 &&
                   !(in.flags & vir::VIR_INSN_FLAG_MS) &&
                   in.type == vir::VIR_TYPE_I64 &&
                   V->insns[w[0]].insn.type == vir::VIR_TYPE_I32 &&
                   o[0]->kind == VIRBUILD_VECTORIZE_KIND_LIN &&
                   o[0]->step > 0 && o[0]->step <= (1 << 20) && S->nwrap < 8) {
            /* p[off + i] with unsigned off or i: linear while off + i stays below 2^32, which
               is tested before the vector loop.  Its term is itself, so that no other access
               is taken to be at a known distance */
            S->wrap[S->nwrap].value = w[0];
            S->wrap[S->nwrap++].step = o[0]->step;
            r = VCC_LITERAL(virbuild_vectorize_info,
                            .kind = VIRBUILD_VECTORIZE_KIND_LIN, .is_exact = 1,
                            .step = o[0]->step, .term_value = q,
                            .term_factor = 1);
        } else if (S->lg == 1 && VIR_INSN_FLAG_WIDTH_LOG2(in.flags) >= 1 &&
                   virbuild_vectorize_info_is_lane(o[0])) {
            r.kind = VIRBUILD_VECTORIZE_KIND_VEC; /* (the low half is kept) */
        } else { /* (the walker selects int values as i64 and truncates) */
            r.kind = VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2 &&
                             in.type == vir::VIR_TYPE_I64 &&
                             V->insns[w[0]].insn.type == vir::VIR_TYPE_I32 &&
                             S->ity == vir::VIR_TYPE_I32 &&
                             virbuild_vectorize_info_is_lane(o[0])
                         ? VIRBUILD_VECTORIZE_KIND_W32
                         : VIRBUILD_VECTORIZE_KIND_BAD;
        }
        break;
    case vir::
        VIR_OP_I2P: /* an address computed as an integer: its invariant term is the object */
        if (virbuild_vectorize_info_is_linear(o[0]) && o[0]->is_exact &&
            (o[0]->has_object ||
             (o[0]->term_value && o[0]->term_factor == 1))) {
            r = *o[0];
            r.use_count = 0,
            r.entry_value = r.body_value = r.first_lane_value = r.lanes = 0;
            if (!r.has_object)
                r.has_object = VIRBUILD_VECTORIZE_OBJECT_PTR,
                r.object_value = r.term_value, r.term_value = 0,
                r.term_factor = 0;
        } else if (allinv) {
            virbuild_vectorize_info_opaque_set(S, q, &r);
        } else {
            r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
        }
        break;
    case vir::VIR_OP_TRUNC:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else if (S->lg == 1 && o[0]->kind == VIRBUILD_VECTORIZE_KIND_VEC)
            r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
        else if (o[0]->kind == VIRBUILD_VECTORIZE_KIND_LIN)
            r = VCC_LITERAL(virbuild_vectorize_info,
                            .kind = VIRBUILD_VECTORIZE_KIND_LIN,
                            .step = (int32_t)o[0]->step);
        else {
            if (o[0]->kind == VIRBUILD_VECTORIZE_KIND_W32) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_ICMP:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else {
            /* (x86-64's lowering compares 4-byte lanes only: SSE2 has no
               pcmpeqq or pcmpgtq) */
            bool x64_wide_lanes = CODEGEN_IS_X64(S->context->compile_context) &&
                                  S->ity == vir::VIR_TYPE_I64;
            if (V->insns[w[0]].insn.type == S->ity && !x64_wide_lanes &&
                virbuild_vectorize_info_is_lane(o[0]) &&
                virbuild_vectorize_info_is_lane(o[1])) {
                r.kind = VIRBUILD_VECTORIZE_KIND_MASK;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_FCMP:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else {
            if (V->insns[w[0]].insn.type == S->fty &&
                virbuild_vectorize_info_is_lane(o[0]) &&
                virbuild_vectorize_info_is_lane(o[1])) {
                r.kind = VIRBUILD_VECTORIZE_KIND_MASK;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_SELECT:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else {
            if (o[0]->kind == VIRBUILD_VECTORIZE_KIND_MASK &&
                (in.type == S->ity || in.type == S->fty) &&
                virbuild_vectorize_info_is_lane(o[1]) &&
                virbuild_vectorize_info_is_lane(o[2])) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else if (o[0]->kind == VIRBUILD_VECTORIZE_KIND_MASK &&
                       in.type == vir::VIR_TYPE_I64 &&
                       S->ity == vir::VIR_TYPE_I32 &&
                       (o[1]->kind == VIRBUILD_VECTORIZE_KIND_W32 ||
                        virbuild_vectorize_info_is_constant(o[1])) &&
                       (o[2]->kind == VIRBUILD_VECTORIZE_KIND_W32 ||
                        virbuild_vectorize_info_is_constant(o[2]))) {
                r.kind = VIRBUILD_VECTORIZE_KIND_W32;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_FADD:
    case vir::VIR_OP_FSUB:
    case vir::VIR_OP_FMUL:
    case vir::VIR_OP_FDIV:
    case vir::VIR_OP_FNEG:
    case vir::VIR_OP_FABS:
    case vir::VIR_OP_FSQRT:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else {
            if (in.type == S->fty && virbuild_vectorize_info_is_lane(o[0]) &&
                (no < 2 || virbuild_vectorize_info_is_lane(o[1]))) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_FMA:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else {
            if (in.type == S->fty && virbuild_vectorize_info_is_lane(o[0]) &&
                virbuild_vectorize_info_is_lane(o[1]) &&
                virbuild_vectorize_info_is_lane(o[2])) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_S2F:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else {
            if (in.type == S->fty && V->insns[w[0]].insn.type == S->ity &&
                virbuild_vectorize_info_is_lane(o[0])) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else if (in.type == vir::VIR_TYPE_F64 &&
                       S->fty == vir::VIR_TYPE_F64 &&
                       V->insns[w[0]].insn.type == vir::VIR_TYPE_I32 &&
                       o[0]->kind == VIRBUILD_VECTORIZE_KIND_LIN &&
                       o[0]->is_exact && !o[0]->is_unsigned) {
                r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
            } else {
                r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
            }
        }
        break;
    case vir::VIR_OP_SDIV:
    case vir::VIR_OP_UDIV:
    case vir::VIR_OP_SREM:
    case vir::VIR_OP_UREM:
    case vir::VIR_OP_LSHR:
    case vir::VIR_OP_ASHR:
    case vir::VIR_OP_UMULHI:
    case vir::VIR_OP_SMULHI:
    case vir::VIR_OP_CLZ:
    case vir::VIR_OP_CTZ:
    case vir::VIR_OP_POPCNT:
    case vir::VIR_OP_BSWAP:
    case vir::VIR_OP_U2F:
    case vir::VIR_OP_F2S:
    case vir::VIR_OP_F2U:
    case vir::VIR_OP_FEXT:
    case vir::VIR_OP_FTRUNC:
    case vir::VIR_OP_BITCAST:
    case vir::VIR_OP_PSUB:
    case vir::VIR_OP_P2I:
        if (allinv)
            virbuild_vectorize_info_opaque_set(S, q, &r);
        else
            r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
        break;
    case vir::VIR_OP_LOAD:
        if (vir::type_is_vector(in.type))
            return virbuild_vectorize_reject(S, "a vector load");
        if (in.flags & vir::VIR_INSN_FLAG_VOL)
            return virbuild_vectorize_reject(S, "a volatile load");
        if (!virbuild_vectorize_info_is_linear(o[0]) || !o[0]->is_exact ||
            !o[0]->has_object) {
            r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
        } else if (o[0]->kind == VIRBUILD_VECTORIZE_KIND_INV) {
            if (S->invariant_load_count == 64)
                return virbuild_vectorize_reject(S, "too many invariant loads");
            S->invariant_loads[S->invariant_load_count++] = q;
            virbuild_vectorize_info_opaque_set(S, q, &r);
        } else if (S->lg == 2 && VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2 &&
                   in.type == vir::VIR_TYPE_I64 &&
                   (o[0]->step == 4 || o[0]->step == -4)) {
            if (S->access_count == 64)
                return virbuild_vectorize_reject(S, "too many accesses");
            S->accesses[S->access_count++] =
                VCC_LITERAL(virbuild_vectorize_access, q, S->pos, false);
            r.kind = VIRBUILD_VECTORIZE_KIND_W32;
        } else if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == S->lg &&
                   (in.type == S->fty ||
                    virbuild_vectorize_is_integer_lane(S, in.type)) &&
                   (o[0]->step && o[0]->step % S->esz == 0 &&
                    o[0]->step >= -(1 << 20) && o[0]->step <= (1 << 20))) {
            if (S->access_count == 64)
                return virbuild_vectorize_reject(S, "too many accesses");
            S->accesses[S->access_count++] =
                VCC_LITERAL(virbuild_vectorize_access, q, S->pos, false);
            r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
        } else {
            r.kind = VIRBUILD_VECTORIZE_KIND_BAD;
        }
        break;
    case vir::VIR_OP_STORE: {
        uint32_t vt = V->insns[w[1]].insn.type;

        if (vir::type_is_vector(vt))
            return virbuild_vectorize_reject(S, "a vector store");

        if (in.flags & vir::VIR_INSN_FLAG_VOL)
            return virbuild_vectorize_reject(S, "a volatile store");
        if (!virbuild_vectorize_info_is_linear(o[0]) || !o[0]->is_exact ||
            !o[0]->has_object)
            return virbuild_vectorize_reject(
                S, "a store whose address is not base + linear");
        if (!o[0]->step || o[0]->step % S->esz || o[0]->step < -(1 << 20) ||
            o[0]->step > (1 << 20)) {
            const char *selected_2;
            if (o[0]->step) {
                selected_2 = "a store with a stride other than its size";
            } else {
                selected_2 = "a store to one address";
            }
            return virbuild_vectorize_reject(S, selected_2);
        }
        if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) != S->lg ||
            (vt != S->fty && !virbuild_vectorize_is_integer_lane(S, vt)))
            return virbuild_vectorize_reject(
                S, "a store of another width than the loop's lanes");
        if (!virbuild_vectorize_info_is_lane(o[1]))
            return virbuild_vectorize_reject(
                S, "a stored value that cannot be vectorized");
        if (S->access_count == 64)
            return virbuild_vectorize_reject(S, "too many accesses");
        S->accesses[S->access_count++] =
            VCC_LITERAL(virbuild_vectorize_access, q, S->pos, true);
        r.kind = VIRBUILD_VECTORIZE_KIND_BAD; /* (no value) */
        break;
    }
    default:
        return virbuild_vectorize_reject(
            S, "an instruction with effects (a call, a block copy, an atomic)");
    }
    /* Expand pure address arithmetic lane by lane when it has no packed form. */
    if (r.kind == VIRBUILD_VECTORIZE_KIND_BAD &&
        (in.op == vir::VIR_OP_ADD || in.op == vir::VIR_OP_SUB ||
         in.op == vir::VIR_OP_MUL || in.op == vir::VIR_OP_SHL ||
         in.op == vir::VIR_OP_LSHR || in.op == vir::VIR_OP_ASHR ||
         in.op == vir::VIR_OP_EXT || in.op == vir::VIR_OP_TRUNC ||
         in.op == vir::VIR_OP_I2P || in.op == vir::VIR_OP_P2I ||
         in.op == vir::VIR_OP_PTRADD || in.op == vir::VIR_OP_AND ||
         in.op == vir::VIR_OP_OR || in.op == vir::VIR_OP_XOR)) {
        bool ok = true;
        for (auto entry : common::vspan(o, no))
            ok &= virbuild_vectorize_info_is_lane(entry) ||
                  entry->kind == VIRBUILD_VECTORIZE_KIND_W32 ||
                  entry->kind == VIRBUILD_VECTORIZE_KIND_SCALAR;
        if (ok) {
            r.kind = VIRBUILD_VECTORIZE_KIND_SCALAR;
            if (in.op == vir::VIR_OP_ADD || in.op == vir::VIR_OP_PTRADD ||
                in.op == vir::VIR_OP_SUB) {
                if (o[0]->has_object && !o[1]->has_object)
                    r.has_object = o[0]->has_object,
                    r.object_value = o[0]->object_value;
                else if (in.op != vir::VIR_OP_SUB && o[1]->has_object &&
                         !o[0]->has_object)
                    r.has_object = o[1]->has_object,
                    r.object_value = o[1]->object_value;
            } else if (in.op == vir::VIR_OP_I2P || in.op == vir::VIR_OP_P2I)
                r.has_object = o[0]->has_object,
                r.object_value = o[0]->object_value;
        }
    }
    if (in.op == vir::VIR_OP_LOAD && r.kind == VIRBUILD_VECTORIZE_KIND_BAD &&
        o[0]->kind == VIRBUILD_VECTORIZE_KIND_SCALAR && o[0]->has_object &&
        VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == S->lg &&
        (in.type == S->fty || in.type == S->ity)) {
        if (S->gather_count == 64)
            return virbuild_vectorize_reject(S, "too many indexed reads");
        S->gathers[S->gather_count++] = q;
        r.kind = VIRBUILD_VECTORIZE_KIND_VEC;
    }
done:
    {
        virbuild_vectorize_info *x = virbuild_vectorize_info_touch(S, q);
        uint16_t nu = x->use_count;

        *x = r;
        x->use_count = nu;
    }
    S->pos++;
    return true;
}

/* the ranges of x and y must be checked apart when the loop is entered (at most 8 pairs, as LLVM) */
static bool virbuild_vectorize_range_pair_add(virbuild_vectorize_state *S,
                                              uint32_t x, uint32_t y)
{
    for (const auto &entry : common::vspan(S->chk, S->nchk))
        if (entry.a == x && entry.b == y)
            return true;
    if (S->nchk == 8)
        return virbuild_vectorize_reject(
            S, "more than 8 pairs of accesses to tell apart at run time");
    S->chk[S->nchk].a = x, S->chk[S->nchk++].b = y;
    return true;
}

/* 6.3: every store against every other access.  Two different symbols never meet; one object
 * (a symbol, or one pointer value) is decided here by the distance; anything else by a range
 * check when the loop is entered */
static bool virbuild_vectorize_dependences_check(virbuild_vectorize_state *S)
{
    virbuild_context *V = S->context->vir_builder;

    /* An indexed read is safe only when every written object is a distinct symbol. */
    for (uint32_t i = 0; i < S->gather_count; i++) {
        const virbuild_vectorize_info *a = virbuild_vectorize_info_get(
            S, virbuild_value_resolve(V, V->insns[S->gathers[i]].insn.a));
        for (uint32_t j = 0; j < S->access_count; j++) {
            const virbuild_vectorize_info *b = virbuild_vectorize_info_get(
                S, virbuild_value_resolve(
                       V, V->insns[S->accesses[j].insn].insn.a));
            if (S->accesses[j].store &&
                !(a->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM &&
                  b->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM &&
                  a->object_value != b->object_value))
                return virbuild_vectorize_reject(
                    S, "an indexed read that may alias a store");
        }
    }
    for (uint32_t i = 0; i < S->invariant_load_count; i++) {
        const virbuild_vectorize_info *a = virbuild_vectorize_info_get(
            S,
            virbuild_value_resolve(V, V->insns[S->invariant_loads[i]].insn.a));

        for (uint32_t j = 0; j < S->access_count; j++) {
            const virbuild_vectorize_info *s = virbuild_vectorize_info_get(
                S, virbuild_value_resolve(
                       V, V->insns[S->accesses[j].insn].insn.a));

            if (!S->accesses[j].store ||
                (a->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM &&
                 s->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM &&
                 s->object_value != a->object_value))
                continue;
            if (!virbuild_vectorize_range_pair_add(S, j, 64 + i))
                return false;
        }
    }
    for (uint32_t i = 0; i < S->access_count; i++) {
        const virbuild_vectorize_info *s = virbuild_vectorize_info_get(
            S, virbuild_value_resolve(V, V->insns[S->accesses[i].insn].insn.a));

        if (!S->accesses[i].store)
            continue;
        for (uint32_t j = 0; j < S->access_count; j++) {
            const virbuild_vectorize_info *a = virbuild_vectorize_info_get(
                S, virbuild_value_resolve(
                       V, V->insns[S->accesses[j].insn].insn.a));
            int64_t d, g;
            const virbuild_vectorize_access *E, *Lt;

            if (j == i || (S->accesses[j].store && j < i))
                continue;
            if (a->has_object != s->has_object ||
                a->object_value != s->object_value) {
                if (a->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM &&
                    s->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM)
                    continue;
                if (!virbuild_vectorize_range_pair_add(S, i, j))
                    return false;
                continue;
            }
            if (a->step != s->step || a->term_value != s->term_value ||
                (a->term_value &&
                 a->term_factor !=
                     s->term_factor)) { /* no constant distance: their ranges */
                if (!virbuild_vectorize_range_pair_add(S, i, j))
                    return false;
                continue;
            }
            if ((s->constant - a->constant) % static_cast<int64_t>(S->esz))
                return virbuild_vectorize_reject(
                    S, "two accesses of one array that overlap in part");
            if ((s->constant - a->constant) % s->step)
                continue; /* aligned elements in different residue classes of the stride */
            d = (s->constant - a->constant) /
                s->step; /* a touches the store's element d iterations later */
            if (d < 0) {
                g = -d;
            } else {
                g = d;
            }
            if (!d || g >= static_cast<int64_t>(S->vf))
                continue;
            E = d > 0 ? &S->accesses[i] : &S->accesses[j],
            Lt = d > 0 ? &S->accesses[j] : &S->accesses[i];
            if (E->store && !Lt->store)
                return virbuild_vectorize_reject(
                    S, "a value stored and read back 1-3 iterations later");
            if (E->position > Lt->position)
                return virbuild_vectorize_reject(
                    S, "an access of a later iteration that comes first in the "
                       "body");
        }
    }
    return true;
}

/* ---- building ---- */

static uint32_t virbuild_vectorize_insn_append(virbuild_vectorize_state *S,
                                               uint32_t b, uint32_t op,
                                               uint32_t ty, uint32_t fl,
                                               uint32_t a, uint32_t bb,
                                               uint32_t c)
{
    return virbuild_block_insn_append(S->context, b, op, ty, fl, a, bb, c);
}

static uint32_t virbuild_vectorize_scalar_make(virbuild_vectorize_state *S,
                                               uint32_t v, int mode);

/* a copy of pure instruction or load v in block b, its operands through virbuild_vectorize_scalar_make */
static uint32_t virbuild_vectorize_insn_clone(virbuild_vectorize_state *S,
                                              uint32_t v, uint32_t b, int mode)
{
    virbuild_context *V = S->context->vir_builder;
    vir::Insn in = V->insns[v].insn;
    const vir::OpcodeInfo *oi = &vir::opcode_table[in.op];
    uint32_t w[3] = {in.a, in.b, in.c};

    for (int k = 0; k < 3; k++)
        if (virbuild_operand_kind_is_value(oi->operand_kinds[k]) &&
            !(w[k] = virbuild_vectorize_scalar_make(S, w[k], mode)))
            return 0;
    return virbuild_vectorize_insn_append(S, b, in.op, in.type, in.flags, w[0],
                                          w[1], w[2]);
}

/* v as a scalar.  VIRBUILD_VECTORIZE_MODE_ENTRY: at the loop's entry, in VPRE (only what the header computes: VPRE
 * runs whatever the trip count).  VIRBUILD_VECTORIZE_MODE_BODY: in the vector body, for its first lane.  VIRBUILD_VECTORIZE_MODE_T0: in
 * VPH, at the first iteration.  An invariant of the loop is made once, in VPH */
static uint32_t virbuild_vectorize_scalar_make(virbuild_vectorize_state *S,
                                               uint32_t v, int mode)
{
    virbuild_context *V = S->context->vir_builder;
    virbuild_vectorize_info *x;
    uint32_t r;

    v = virbuild_value_resolve(V, v);
    x = virbuild_vectorize_info_get(S, v);
    if (v >= S->value_count || !virbuild_vectorize_info_is_linear(x)) {
        virbuild_vectorize_reject(
            S, "a value that is neither invariant nor linear, as a scalar");
        return 0;
    }
    if (V->insns[v].block == VIRBUILD_BLOCK_NONE ||
        !S->in_loop[V->insns[v].block])
        return v;
    if (x->entry_value)
        return x->entry_value; /* (VPRE dominates the rest) */
    if (mode != VIRBUILD_VECTORIZE_MODE_ENTRY && x->body_value &&
        (mode == VIRBUILD_VECTORIZE_MODE_BODY ||
         x->kind == VIRBUILD_VECTORIZE_KIND_INV))
        return x->body_value;
    if (mode == VIRBUILD_VECTORIZE_MODE_T0 && x->first_lane_value)
        return x->first_lane_value;
    if (V->insns[v].insn.op == vir::VIR_OP_BPARAM) { /* an induction */
        for (uint32_t i = 0; i < S->nind; i++)
            if (S->ind[i] == v) {
                if (mode == VIRBUILD_VECTORIZE_MODE_BODY) {
                    return S->indb[i];
                } else {
                    return virbuild_value_resolve(
                        V, V->extra[V->insns[v].insn.b + S->predecessor_index]);
                }
            }
        virbuild_vectorize_reject(S, "a parameter that is not an induction");
        return 0;
    }
    if (mode == VIRBUILD_VECTORIZE_MODE_ENTRY &&
        V->insns[v].block != S->header) {
        virbuild_vectorize_reject(S,
                                  "the trip count needs a value of the body");
        return 0;
    }
    uint32_t selected;
    if (mode == VIRBUILD_VECTORIZE_MODE_ENTRY) {
        selected = S->preheader_block;
    } else if (x->kind == VIRBUILD_VECTORIZE_KIND_INV ||
               mode == VIRBUILD_VECTORIZE_MODE_T0) {
        selected = S->vector_header_block;
    } else {
        selected = S->vector_body_block;
    }
    r = virbuild_vectorize_insn_clone(S, v, selected, mode);
    x = &S->infos[v];
    if (mode == VIRBUILD_VECTORIZE_MODE_ENTRY)
        x->entry_value = r;
    else if (x->kind == VIRBUILD_VECTORIZE_KIND_INV ||
             mode == VIRBUILD_VECTORIZE_MODE_BODY)
        x->body_value = r;
    else
        x->first_lane_value = r;
    return r;
}

/* the vector of the loop's lanes for scalar type ty; 0 when ty is not a lane type of this loop */
static uint32_t
virbuild_vectorize_vector_type(const virbuild_vectorize_state *S, uint32_t ty)
{
    if (S->lg == 1) { /* 16-bit lanes: the low halves of i32 and i64 values */
        if (ty == vir::VIR_TYPE_I32 || ty == vir::VIR_TYPE_I64)
            return vir::VIR_TYPE_I16X8;
        return 0;
    }
    if (ty != S->ity && ty != S->fty)
        return 0;
    if (ty == vir::VIR_TYPE_F32) {
        return vir::VIR_TYPE_F32X4;
    } else if (ty == vir::VIR_TYPE_I32) {
        return vir::VIR_TYPE_I32X4;
    } else if (ty == vir::VIR_TYPE_F64) {
        return vir::VIR_TYPE_F64X2;
    } else {
        return vir::VIR_TYPE_I64X2;
    }
}

/* lanes 0, c, 2c, 3c */
static uint32_t virbuild_vectorize_step_vector(virbuild_vectorize_state *S,
                                               int64_t c)
{
    uint32_t s, k;

    for (uint32_t i = 0; i < S->nstep; i++)
        if (S->stepc[i] == c)
            return S->stepv[i];
    s = virbuild_vectorize_insn_append(
        S, S->vector_header_block, vir::VIR_OP_VSERIES,
        virbuild_vectorize_vector_type(S, S->ity), 0, 0, 0, 0);
    if (S->ity == vir::VIR_TYPE_I64 &&
        c != 1) { /* (two lanes, no multiply: 0 and c are c & (0, -1)) */
        k = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_VSPLAT, vir::VIR_TYPE_I64X2,
            0, virbuild_constant_integer(S->context, vir::VIR_TYPE_I64, c), 0,
            0);
        s = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_AND, vir::VIR_TYPE_I64X2, 0,
            k,
            virbuild_vectorize_insn_append(S, S->vector_header_block,
                                           vir::VIR_OP_NEG, vir::VIR_TYPE_I64X2,
                                           0, s, 0, 0),
            0);
    } else if (static_cast<int32_t>(c) != 1) {
        k = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_VSPLAT, vir::VIR_TYPE_I32X4,
            0,
            virbuild_constant_integer(S->context, vir::VIR_TYPE_I32,
                                      static_cast<int32_t>(c)),
            0, 0);
        s = virbuild_vectorize_insn_append(S, S->vector_header_block,
                                           vir::VIR_OP_MUL, vir::VIR_TYPE_I32X4,
                                           0, s, k, 0);
    }
    if (S->nstep < 4)
        S->stepc[S->nstep] = c, S->stepv[S->nstep++] = s;
    return s;
}

static uint32_t virbuild_vectorize_address_make(virbuild_vectorize_state *S,
                                                uint32_t q, bool *rev);
static uint32_t virbuild_vectorize_vector_make(virbuild_vectorize_state *S,
                                               uint32_t v);
static uint32_t virbuild_vectorize_mask_make(virbuild_vectorize_state *S,
                                             uint32_t v);

static uint32_t virbuild_vectorize_mask_make(virbuild_vectorize_state *S,
                                             uint32_t v)
{
    virbuild_context *V = S->context->vir_builder;
    vir::Insn in;
    uint32_t a, b, r;
    virbuild_vectorize_info *x;

    v = virbuild_value_resolve(V, v);
    x = virbuild_vectorize_info_get(S, v);
    if (x->kind != VIRBUILD_VECTORIZE_KIND_MASK) {
        virbuild_vectorize_reject(
            S, "a condition that is not a comparison of lanes");
        return 0;
    }
    if (x->lanes)
        return x->lanes;
    in = V->insns[v].insn;
    if (!(a = virbuild_vectorize_vector_make(S, in.a)) ||
        !(b = virbuild_vectorize_vector_make(S, in.b)))
        return 0;
    r = virbuild_vectorize_insn_append(
        S, S->vector_body_block,
        in.op == vir::VIR_OP_ICMP ? vir::VIR_OP_VICMP : vir::VIR_OP_VFCMP,
        virbuild_vectorize_vector_type(S, S->ity), in.flags & 15, a, b, 0);
    S->infos[v].lanes = r;
    return r;
}

/* the i32 lanes of a widened value (VIRBUILD_VECTORIZE_KIND_W32, or a constant): what its trunc is */
static uint32_t virbuild_vectorize_lanes_narrow(virbuild_vectorize_state *S,
                                                uint32_t v)
{
    virbuild_context *V = S->context->vir_builder;
    virbuild_vectorize_info *x;
    vir::Insn in;
    uint32_t a, b, c, r;

    v = virbuild_value_resolve(V, v);
    x = virbuild_vectorize_info_get(S, v);
    if (v < S->value_count && x->lanes)
        return x->lanes;
    in = V->insns[v].insn;
    if (virbuild_vectorize_info_is_constant(x)) {
        r = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_VSPLAT, vir::VIR_TYPE_I32X4,
            0,
            virbuild_constant_integer(S->context, vir::VIR_TYPE_I32,
                                      static_cast<int32_t>(x->constant)),
            0, 0);
    } else if (x->kind == VIRBUILD_VECTORIZE_KIND_W32 &&
               in.op == vir::VIR_OP_EXT) {
        return virbuild_vectorize_vector_make(S, in.a);
    } else if (x->kind == VIRBUILD_VECTORIZE_KIND_W32 &&
               in.op == vir::VIR_OP_SELECT) {
        if (!(a = virbuild_vectorize_mask_make(S, in.a)) ||
            !(b = virbuild_vectorize_lanes_narrow(S, in.b)) ||
            !(c = virbuild_vectorize_lanes_narrow(S, in.c)))
            return 0;
        r = virbuild_vectorize_insn_append(S, S->vector_body_block,
                                           vir::VIR_OP_VBITSEL,
                                           vir::VIR_TYPE_I32X4, 0, a, b, c);
    } else {
        return virbuild_vectorize_reject(S,
                                         "a value that cannot be vectorized"),
               0;
    }
    if (v < S->value_count)
        S->infos[v].lanes = r;
    return r;
}

/* Reconstruct a scalar address or integer expression for one active lane. */
static uint32_t virbuild_vectorize_lane_expression_rebuild(
    virbuild_vectorize_state *S, uint32_t v, uint32_t lane, uint32_t *budget)
{
    if (!*budget)
        return virbuild_vectorize_reject(
                   S, "an indexed expression beyond the budget"),
               0;
    --*budget;
    virbuild_context *V = S->context->vir_builder;
    v = virbuild_value_resolve(V, v);
    virbuild_vectorize_info *x = virbuild_vectorize_info_get(S, v);
    vir::Insn in = V->insns[v].insn;
    if (x->kind == VIRBUILD_VECTORIZE_KIND_INV)
        return virbuild_vectorize_scalar_make(S, v,
                                              VIRBUILD_VECTORIZE_MODE_BODY);
    if (x->kind == VIRBUILD_VECTORIZE_KIND_LIN) {
        uint32_t a =
            virbuild_vectorize_scalar_make(S, v, VIRBUILD_VECTORIZE_MODE_BODY);
        if (!a || !lane)
            return a;
        uint32_t selected;
        if (in.type == vir::VIR_TYPE_I32) {
            selected = vir::VIR_TYPE_I32;
        } else {
            selected = vir::VIR_TYPE_I64;
        }
        return virbuild_vectorize_insn_append(
            S, S->vector_body_block,
            in.type == vir::VIR_TYPE_PTR ? vir::VIR_OP_PTRADD : vir::VIR_OP_ADD,
            in.type, 0, a,
            virbuild_constant_integer(S->context, selected, lane * x->step), 0);
    }
    if (x->kind == VIRBUILD_VECTORIZE_KIND_MASK) {
        uint32_t a = virbuild_vectorize_mask_make(S, v);
        if (!a)
            return 0;
        uint32_t r = virbuild_vectorize_insn_append(S, S->vector_body_block,
                                                    vir::VIR_OP_VEXTRACT,
                                                    S->ity, 0, a, lane, 0);
        if (S->ity == vir::VIR_TYPE_I32) {
            return r;
        } else {
            return virbuild_vectorize_insn_append(
                S, S->vector_body_block, vir::VIR_OP_TRUNC, vir::VIR_TYPE_I32,
                0, r, 0, 0);
        }
    }
    if (x->kind == VIRBUILD_VECTORIZE_KIND_VEC ||
        x->kind == VIRBUILD_VECTORIZE_KIND_CARRY) {
        uint32_t a = virbuild_vectorize_vector_make(S, v);
        if (a) {
            return virbuild_vectorize_insn_append(S, S->vector_body_block,
                                                  vir::VIR_OP_VEXTRACT, in.type,
                                                  0, a, lane, 0);
        } else {
            return 0;
        }
    }
    if (x->kind == VIRBUILD_VECTORIZE_KIND_W32 && in.op == vir::VIR_OP_LOAD) {
        if (!x->lanes)
            return virbuild_vectorize_reject(
                       S, "an indexed operand used before its load"),
                   0;
        uint32_t a = virbuild_vectorize_insn_append(
            S, S->vector_body_block, vir::VIR_OP_VEXTRACT, vir::VIR_TYPE_I32, 0,
            x->lanes, lane, 0);
        return virbuild_vectorize_insn_append(
            S, S->vector_body_block, vir::VIR_OP_EXT, vir::VIR_TYPE_I64,
            2 | (in.flags & vir::VIR_INSN_FLAG_MS), a, 0, 0);
    }
    if (x->kind == VIRBUILD_VECTORIZE_KIND_SCALAR ||
        x->kind == VIRBUILD_VECTORIZE_KIND_W32) {
        uint32_t w[3] = {in.a, in.b, in.c};
        for (int k = 0; k < 3; k++)
            if (virbuild_operand_kind_is_value(
                    vir::opcode_table[in.op].operand_kinds[k]) &&
                !(w[k] = virbuild_vectorize_lane_expression_rebuild(
                      S, w[k], lane, budget)))
                return 0;
        return virbuild_vectorize_insn_append(S, S->vector_body_block, in.op,
                                              in.type, in.flags, w[0], w[1],
                                              w[2]);
    }
    return virbuild_vectorize_reject(
               S, "an address operand that cannot be expanded"),
           0;
}

/* Clone only the recurrence expression; independent work stays packed. */
static uint32_t virbuild_vectorize_lane_recurrence_rebuild(
    virbuild_vectorize_state *S, uint32_t v, uint32_t lane, uint32_t *budget)
{
    virbuild_context *V = S->context->vir_builder;
    v = virbuild_value_resolve(V, v);
    for (const auto &entry : S->fold_range())
        if (v == entry.p)
            return entry.cur;
    if (virbuild_vectorize_info_get(S, v)->kind != VIRBUILD_VECTORIZE_KIND_FOLD)
        return virbuild_vectorize_lane_expression_rebuild(S, v, lane, budget);
    if (!*budget || V->insns[v].insn.op == vir::VIR_OP_BPARAM)
        return virbuild_vectorize_reject(
                   S, "an ordered reduction expression beyond the budget"),
               0;
    --*budget;
    vir::Insn in = V->insns[v].insn;
    uint32_t w[3] = {in.a, in.b, in.c};
    for (int k = 0; k < 3; k++)
        if (virbuild_operand_kind_is_value(
                vir::opcode_table[in.op].operand_kinds[k]))
            if (!(w[k] = virbuild_vectorize_lane_recurrence_rebuild(
                      S, w[k], lane, budget)))
                return 0;
    return virbuild_vectorize_insn_append(S, S->vector_body_block, in.op,
                                          in.type, in.flags, w[0], w[1], w[2]);
}

/* v's lanes */
static uint32_t virbuild_vectorize_vector_make(virbuild_vectorize_state *S,
                                               uint32_t v)
{
    virbuild_context *V = S->context->vir_builder;
    virbuild_vectorize_info *x;
    vir::Insn in;
    uint32_t ty, vt, r = 0, a, b, c;

    v = virbuild_value_resolve(V, v);
    x = virbuild_vectorize_info_get(S, v);
    if (v < S->value_count && x->lanes)
        return x->lanes;
    ty = V->insns[v].insn.type, vt = virbuild_vectorize_vector_type(S, ty);
    if (!vt || v >= S->value_count) {
        virbuild_vectorize_reject(
            S, "a value of another width than the loop's lanes");
        return 0;
    }
    in = V->insns[v].insn;
    switch (x->kind) {
    case VIRBUILD_VECTORIZE_KIND_INV:
        if (!(a = virbuild_vectorize_scalar_make(S, v,
                                                 VIRBUILD_VECTORIZE_MODE_BODY)))
            return 0;
        if (S->lg == 1 && ty == vir::VIR_TYPE_I64) /* (vsplat takes an i32) */
            a = virbuild_vectorize_insn_append(S, S->vector_header_block,
                                               vir::VIR_OP_TRUNC,
                                               vir::VIR_TYPE_I32, 0, a, 0, 0);
        r = virbuild_vectorize_insn_append(S, S->vector_header_block,
                                           vir::VIR_OP_VSPLAT, vt, 0, a, 0, 0);
        break;
    case VIRBUILD_VECTORIZE_KIND_LIN: {
        int64_t cc = x->step;

        if (ty != S->ity || !(a = virbuild_vectorize_scalar_make(
                                  S, v, VIRBUILD_VECTORIZE_MODE_BODY)))
            return virbuild_vectorize_reject(
                       S, "a linear value of another width than the lanes"),
                   0;
        a = virbuild_vectorize_insn_append(S, S->vector_body_block,
                                           vir::VIR_OP_VSPLAT, vt, 0, a, 0, 0);
        r = virbuild_vectorize_insn_append(
            S, S->vector_body_block, vir::VIR_OP_ADD, vt, 0, a,
            virbuild_vectorize_step_vector(S, cc), 0);
        break;
    }
    case VIRBUILD_VECTORIZE_KIND_CARRY:
        for (uint32_t i = 0; i < S->ncarry; i++)
            if (S->carry[i].p == v) {
                if (S->carry[i].busy)
                    return virbuild_vectorize_reject(
                               S, "a cyclic carried expression"),
                           0;
                S->carry[i].busy = true;
                if (!(a = virbuild_vectorize_vector_make(S, S->carry[i].next)))
                    return 0;
                r = virbuild_vectorize_insn_append(S, S->vector_body_block,
                                                   vir::VIR_OP_VSPLAT, vt, 0,
                                                   S->carry[i].par, 0, 0);
                for (uint32_t lane = 1; lane < S->vf; lane++) {
                    b = virbuild_vectorize_insn_append(S, S->vector_body_block,
                                                       vir::VIR_OP_VEXTRACT, ty,
                                                       0, a, lane - 1, 0);
                    r = virbuild_vectorize_insn_append(S, S->vector_body_block,
                                                       vir::VIR_OP_VINSERT, vt,
                                                       0, r, b, lane);
                }
                S->carry[i].last = virbuild_vectorize_insn_append(
                    S, S->vector_body_block, vir::VIR_OP_VEXTRACT, ty, 0, a,
                    S->vf - 1, 0);
                S->carry[i].busy = false;
                break;
            }
        break;
    case VIRBUILD_VECTORIZE_KIND_VEC:
        if (S->lg == 1 &&
            (in.op == vir::VIR_OP_EXT || in.op == vir::VIR_OP_TRUNC)) {
            r = virbuild_vectorize_vector_make(S, in.a); /* the same lanes */
            if (!r)
                return 0;
            break;
        }
        switch (in.op) {
        case vir::VIR_OP_ADD:
        case vir::VIR_OP_SUB:
        case vir::VIR_OP_MUL:
        case vir::VIR_OP_AND:
        case vir::VIR_OP_OR:
        case vir::VIR_OP_XOR:
        case vir::VIR_OP_FADD:
        case vir::VIR_OP_FSUB:
        case vir::VIR_OP_FMUL:
        case vir::VIR_OP_FDIV:
            if (!(a = virbuild_vectorize_vector_make(S, in.a)) ||
                !(b = virbuild_vectorize_vector_make(S, in.b)))
                return 0;
            r = virbuild_vectorize_insn_append(S, S->vector_body_block, in.op,
                                               vt, 0, a, b, 0);
            break;
        case vir::VIR_OP_FMA: {
            uint32_t c2;

            if (!(a = virbuild_vectorize_vector_make(S, in.a)) ||
                !(b = virbuild_vectorize_vector_make(S, in.b)) ||
                !(c2 = virbuild_vectorize_vector_make(S, in.c)))
                return 0;
            r = virbuild_vectorize_insn_append(S, S->vector_body_block,
                                               vir::VIR_OP_FMA, vt, in.flags, a,
                                               b, c2);
            break;
        }
        case vir::VIR_OP_NEG:
        case vir::VIR_OP_NOT:
        case vir::VIR_OP_FNEG:
        case vir::VIR_OP_FABS:
        case vir::VIR_OP_FSQRT:
            if (!(a = virbuild_vectorize_vector_make(S, in.a)))
                return 0;
            r = virbuild_vectorize_insn_append(S, S->vector_body_block, in.op,
                                               vt, 0, a, 0, 0);
            break;
        case vir::VIR_OP_TRUNC:
            if (!(r = virbuild_vectorize_lanes_narrow(S, in.a)))
                return 0;
            break;
        case vir::VIR_OP_S2F:
            if (V->insns[virbuild_value_resolve(V, in.a)].insn.type !=
                S->ity) { /* (an exact i32 index into 64-bit lanes) */
                int64_t cc = virbuild_vectorize_info_get(
                                 S, virbuild_value_resolve(V, in.a))
                                 ->step;

                if (!(a = virbuild_vectorize_scalar_make(
                          S, in.a, VIRBUILD_VECTORIZE_MODE_BODY)))
                    return 0;
                a = virbuild_vectorize_insn_append(
                    S, S->vector_body_block, vir::VIR_OP_EXT, vir::VIR_TYPE_I64,
                    2 | vir::VIR_INSN_FLAG_MS, a, 0, 0);
                a = virbuild_vectorize_insn_append(
                    S, S->vector_body_block, vir::VIR_OP_VSPLAT,
                    vir::VIR_TYPE_I64X2, 0, a, 0, 0);
                a = virbuild_vectorize_insn_append(
                    S, S->vector_body_block, vir::VIR_OP_ADD,
                    vir::VIR_TYPE_I64X2, 0, a,
                    virbuild_vectorize_step_vector(S, cc), 0);
            } else if (!(a = virbuild_vectorize_vector_make(S, in.a)))
                return 0;
            r = virbuild_vectorize_insn_append(
                S, S->vector_body_block, vir::VIR_OP_VS2F, vt, 0, a, 0, 0);
            break;
        case vir::VIR_OP_SELECT:
            if (!(a = virbuild_vectorize_mask_make(S, in.a)) ||
                !(b = virbuild_vectorize_vector_make(S, in.b)) ||
                !(c = virbuild_vectorize_vector_make(S, in.c)))
                return 0;
            r = virbuild_vectorize_insn_append(
                S, S->vector_body_block, vir::VIR_OP_VBITSEL, vt, 0, a, b, c);
            break;
        case vir::VIR_OP_LOAD: {
            /* A recurrence can need a later load. Move it only past stores to other symbols. */
            const virbuild_vectorize_info *addr =
                virbuild_vectorize_info_get(S, virbuild_value_resolve(V, in.a));
            uint32_t pos = UINT32_MAX;
            for (const auto &entry :
                 common::vspan(S->accesses, S->access_count))
                if (entry.insn == v)
                    pos = entry.position;
            if (pos == UINT32_MAX ||
                (addr->step != static_cast<int64_t>(S->esz) &&
                 addr->step != -static_cast<int64_t>(S->esz)))
                return virbuild_vectorize_reject(S,
                                                 "an indexed recurrence load"),
                       0;
            for (uint32_t k = 0; k < S->access_count; k++)
                if (S->accesses[k].store && S->accesses[k].position < pos) {
                    const virbuild_vectorize_info *st =
                        virbuild_vectorize_info_get(
                            S, virbuild_value_resolve(
                                   V, V->insns[S->accesses[k].insn].insn.a));
                    if (!(addr->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM &&
                          st->has_object == VIRBUILD_VECTORIZE_OBJECT_SYM &&
                          addr->object_value != st->object_value))
                        return virbuild_vectorize_reject(
                                   S,
                                   "a recurrence load that may cross a store"),
                               0;
                }
            bool rev;
            if (!(a = virbuild_vectorize_address_make(S, v, &rev)))
                return 0;
            r = virbuild_vectorize_insn_append(
                S, S->vector_body_block, vir::VIR_OP_LOAD, vt,
                in.flags & ~static_cast<uint32_t>(vir::VIR_INSN_FLAG_MS), a,
                in.b, 0);
            if (rev)
                r = virbuild_vectorize_insn_append(
                    S, S->vector_body_block, vir::VIR_OP_VREV, vt, 0, r, 0, 0);
            break;
        }
        default: /* (a load: made where the scalar loop has it) */
            return virbuild_vectorize_reject(S,
                                             "a lane used before it is made"),
                   0;
        }
        break;
    default:
        return virbuild_vectorize_reject(
                   S, x->kind == VIRBUILD_VECTORIZE_KIND_RED ||
                              x->kind == VIRBUILD_VECTORIZE_KIND_REDUPD
                          ? "a sum used inside the loop"
                          : "a value that cannot be vectorized"),
               0;
    }
    S->infos[v].lanes = r;
    return r;
}

static uint32_t virbuild_vectorize_parameter_new(virbuild_vectorize_state *S,
                                                 uint32_t b, uint32_t ty,
                                                 uint32_t x0, uint32_t x1,
                                                 uint32_t x2);

/* the address of the four elements load or store q touches in one go, and whether they are
 * reversed: a pointer of the vector body that steps vf * stride (contiguous reversed accesses use the lowest address) */
static uint32_t virbuild_vectorize_address_make(virbuild_vectorize_state *S,
                                                uint32_t q, bool *rev)
{
    virbuild_context *V = S->context->vir_builder;
    uint32_t a = virbuild_value_resolve(V, V->insns[q].insn.a), s;

    *rev = virbuild_vectorize_info_get(S, a)->step ==
           -static_cast<int64_t>(S->esz);
    for (const auto &entry : common::vspan(S->pin, S->npin))
        if (entry.a == a)
            return entry.par;
    if (S->npin == 32)
        return virbuild_vectorize_reject(S, "too many addresses"), 0;
    if (!(s = virbuild_vectorize_scalar_make(S, a, VIRBUILD_VECTORIZE_MODE_T0)))
        return 0;
    if (*rev)
        s = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0,
            s,
            virbuild_constant_integer(S->context, vir::VIR_TYPE_I64,
                                      -static_cast<int64_t>(16 - S->esz)),
            0);
    S->pin[S->npin].a = a, S->pin[S->npin].rev = *rev;
    return S->pin[S->npin++].par = virbuild_vectorize_parameter_new(
               S, S->vector_body_block, vir::VIR_TYPE_PTR, s, 0, 0);
}

/*
 * Whether the u32 index v, which goes up by step, passes 2^32 - 1 within the vector
 * iterations (nv of them, from v's value at the first); 0 when v cannot be made there.
 */
static uint32_t virbuild_vectorize_index_wraps(virbuild_vectorize_state *S,
                                               uint32_t v, int64_t step,
                                               uint32_t nv)
{
    codegen_context *e = S->context;
    uint32_t first =
        virbuild_vectorize_scalar_make(S, v, VIRBUILD_VECTORIZE_MODE_T0);

    if (!first)
        return 0;
    uint32_t block = S->vector_header_block;
    uint32_t base = virbuild_vectorize_insn_append(
        S, block, vir::VIR_OP_EXT, vir::VIR_TYPE_I64, 2, first, 0, 0);
    uint32_t reach = virbuild_vectorize_insn_append(
        S, block, vir::VIR_OP_MUL, vir::VIR_TYPE_I64, 0, nv,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, step), 0);
    uint32_t last = virbuild_vectorize_insn_append(
        S, block, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0, base, reach, 0);
    /* (more iterations than indexes: the product itself could wrap) */
    uint32_t many = virbuild_vectorize_insn_append(
        S, block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32, 8, nv,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0xffffffffll), 0);
    uint32_t past = virbuild_vectorize_insn_append(
        S, block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32, 8, last,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0x100000000ll), 0);

    return virbuild_vectorize_insn_append(S, block, vir::VIR_OP_OR,
                                          vir::VIR_TYPE_I32, 0, many, past, 0);
}

/* [lo, hi): the bytes access x (virbuild_vectorize_range_pair_add's index) touches in the vector iterations; span = 4 * nv */
static bool virbuild_vectorize_range_compute(virbuild_vectorize_state *S,
                                             uint32_t x, uint32_t span,
                                             uint32_t *lo, uint32_t *hi)
{
    virbuild_context *V = S->context->vir_builder;
    uint32_t q = x >= 64 ? S->invariant_loads[x - 64] : S->accesses[x].insn,
             a = virbuild_value_resolve(V, V->insns[q].insn.a),
             s = virbuild_vectorize_scalar_make(S, a,
                                                VIRBUILD_VECTORIZE_MODE_T0);

    if (!s)
        return false;
    int64_t stride = virbuild_vectorize_info_get(S, a)->step,
            mag = stride < 0 ? -stride : stride;
    if (x < 64 && mag != S->esz) {
        /* Cover the first through last touched element, including gaps. */
        span = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_LSHR, vir::VIR_TYPE_I64, 0,
            span,
            virbuild_constant_integer(S->context, vir::VIR_TYPE_I64, S->lg), 0);
        span = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_SUB, vir::VIR_TYPE_I64, 0,
            span, virbuild_constant_integer(S->context, vir::VIR_TYPE_I64, 1),
            0);
        span = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_MUL, vir::VIR_TYPE_I64, 0,
            span, virbuild_constant_integer(S->context, vir::VIR_TYPE_I64, mag),
            0);
        span = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0,
            span,
            virbuild_constant_integer(S->context, vir::VIR_TYPE_I64, S->esz),
            0);
    }
    if (x >= 64) {
        *lo = s, *hi = virbuild_vectorize_insn_append(
                     S, S->vector_header_block, vir::VIR_OP_PTRADD,
                     vir::VIR_TYPE_PTR, 0, s,
                     virbuild_constant_integer(
                         S->context, vir::VIR_TYPE_I64,
                         1 << VIR_INSN_FLAG_WIDTH_LOG2(V->insns[q].insn.flags)),
                     0);
    } else if (virbuild_vectorize_info_get(S, a)->step > 0) {
        *lo = s, *hi = virbuild_vectorize_insn_append(
                     S, S->vector_header_block, vir::VIR_OP_PTRADD,
                     vir::VIR_TYPE_PTR, 0, s, span, 0);
    } else {
        *hi = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0,
            s, virbuild_constant_integer(S->context, vir::VIR_TYPE_I64, S->esz),
            0);
        *lo = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0,
            *hi,
            virbuild_vectorize_insn_append(S, S->vector_header_block,
                                           vir::VIR_OP_NEG, vir::VIR_TYPE_I64,
                                           0, span, 0, 0),
            0);
    }
    return true;
}

/* a parameter of b with its operands per predecessor (b's first two or three) */
static uint32_t virbuild_vectorize_parameter_new(virbuild_vectorize_state *S,
                                                 uint32_t b, uint32_t ty,
                                                 uint32_t x0, uint32_t x1,
                                                 uint32_t x2)
{
    uint32_t p = virbuild_parameter_new(S->context, b, 0, ty),
             w[3] = {x0, x1, x2};

    S->context->vir_builder->insns[p].insn.b =
        virbuild_extra_append(S->context, w, 3);
    return p;
}

static uint32_t virbuild_vectorize_block_new(virbuild_vectorize_state *S,
                                             uint32_t p0, uint32_t p1)
{
    codegen_context *e = S->context;
    virbuild_context *V = e->vir_builder;
    uint32_t b = virbuild_block_new(e),
             n = (p0 != VIRBUILD_BLOCK_NONE) + (p1 != VIRBUILD_BLOCK_NONE);

    VIRBUILD_ARRAY_GROW(V->predecessors, V->predecessor_count,
                        V->predecessor_capacity, 2);
    V->blocks[b].predecessor_first = V->predecessor_count,
    V->blocks[b].predecessor_count = n;
    if (p0 != VIRBUILD_BLOCK_NONE)
        V->predecessors[V->predecessor_count++] = p0;
    if (p1 != VIRBUILD_BLOCK_NONE)
        V->predecessors[V->predecessor_count++] = p1;
    return b;
}

static void virbuild_vectorize_block_terminate(virbuild_vectorize_state *S,
                                               uint32_t b, uint32_t op,
                                               uint32_t x, uint32_t y,
                                               uint32_t z)
{
    uint32_t t = virbuild_preir_insn_add(S->context, op, vir::VIR_TYPE_VOID, 0,
                                         x, y, z, b);

    S->context->vir_builder->blocks[b].terminator = t;
}

/* nx = p + *K: adds and subtracts of constants on the way from parameter p to its next value.
 * A step that is a value from outside the loop counts as 1 and is noted in S->one */
static bool virbuild_vectorize_step_chain_find(virbuild_vectorize_state *S,
                                               uint32_t p, uint32_t nx,
                                               int64_t *K, bool *nsw)
{
    virbuild_context *V = S->context->vir_builder;
    uint32_t v = nx, none0 = S->none;

    *K = 0, *nsw = true;
    for (int n = 0; v != p; n++) {
        vir::Insn N;
        uint32_t a, b;
        int64_t k;

        if (n == 8 || v >= S->value_count ||
            V->insns[v].block == VIRBUILD_BLOCK_NONE ||
            !S->in_loop[V->insns[v].block])
            goto no;
        N = V->insns[v].insn;
        if (N.op != vir::VIR_OP_ADD && N.op != vir::VIR_OP_SUB &&
            N.op != vir::VIR_OP_PTRADD)
            goto no;
        a = virbuild_value_resolve(V, N.a), b = virbuild_value_resolve(V, N.b);
        if (virbuild_value_integer_constant(V, b, &k)) {
            if (N.op == vir::VIR_OP_SUB) {
                *K += -k;
            } else {
                *K += k;
            }
        } else if (N.op == vir::VIR_OP_ADD && b < S->value_count &&
                   V->insns[b].insn.op != vir::VIR_OP_ICONST &&
                   (V->insns[b].block == VIRBUILD_BLOCK_NONE ||
                    !S->in_loop[V->insns[b].block]) &&
                   S->none < 8) {
            S->one[S->none++] = b;
            *K += 1;
        } else {
            goto no;
        }
        if (N.type == vir::VIR_TYPE_I32 && !(N.flags & vir::VIR_INSN_FLAG_NSW))
            *nsw = false;
        v = a;
    }
    if (*K)
        return true;
no:
    S->none = none0;
    return false;
}

/* the loop goes on while parameter p is below an invariant, unsigned, or not equal to it: the
 * header's test (stepping 1 from below, p reaches the bound before it could wrap; the vector loop
 * is entered only when it starts below: the span's test) */
static bool
virbuild_vectorize_loop_test_is_unsigned_less(virbuild_vectorize_state *S,
                                              uint32_t p)
{
    static const uint32_t inverse_condition[] = {1, 0, 5, 4, 3, 2, 9, 8, 7, 6};
    virbuild_context *V = S->context->vir_builder;
    uint32_t t = V->blocks[S->header].terminator,
             c = virbuild_value_resolve(V, V->insns[t].insn.a), cc;

    if (c >= S->value_count || V->insns[c].insn.op != vir::VIR_OP_ICMP ||
        V->insns[c].block != S->header)
        return false;
    cc = V->insns[c].insn.flags & 15;
    if (V->insns[t].insn.b == S->exit)
        cc = inverse_condition[cc];
    return ((cc == 6 || cc == 1) &&
            virbuild_value_resolve(V, V->insns[c].insn.a) == p) ||
           ((cc == 8 || cc == 1) &&
            virbuild_value_resolve(V, V->insns[c].insn.b) == p);
}

/* the loop headed by H (S->lb, P, L, X set): analysed and, when it can be, vectorized */
/* Does the update depend on this carried parameter, without following another phi? */
static bool virbuild_vectorize_update_depends_on_parameter(virbuild_context *V,
                                                           uint32_t v,
                                                           uint32_t p,
                                                           uint32_t *budget)
{
    v = virbuild_value_resolve(V, v);
    if (v == p)
        return true;
    if (!*budget)
        return true;
    --*budget;
    vir::Insn in = V->insns[v].insn;
    if (V->insns[v].block == VIRBUILD_BLOCK_NONE || in.op == vir::VIR_OP_BPARAM)
        return false;
    uint32_t w[3] = {in.a, in.b, in.c};
    for (int k = 0; k < 3; k++)
        if (virbuild_operand_kind_is_value(
                vir::opcode_table[in.op].operand_kinds[k]) &&
            virbuild_vectorize_update_depends_on_parameter(V, w[k], p, budget))
            return true;
    return false;
}

static bool virbuild_vectorize_require_infos(virbuild_vectorize_state *S)
{
    if (!S->infos) {
        S->infos = static_cast<virbuild_vectorize_info *>(
            calloc(static_cast<size_t>(S->value_count) + 1, sizeof *S->infos));
        S->out_of_memory = !S->infos;
    }
    return S->infos != nullptr;
}

/*
 * Whether the low 16 bits of v are made of the low 16 bits of loads and invariants alone, by
 * operations a 16-bit lane has.
 */
static bool virbuild_vectorize_half_value(virbuild_vectorize_state *S,
                                          uint32_t v, uint32_t *budget)
{
    virbuild_context *V = S->context->vir_builder;

    v = virbuild_value_resolve(V, v);
    const virbuild_vectorize_info *x = virbuild_vectorize_info_get(S, v);
    vir::Insn in = V->insns[v].insn;

    if (!*budget || !virbuild_vectorize_is_integer_lane(S, in.type))
        return false;
    (*budget)--;
    if (x->kind == VIRBUILD_VECTORIZE_KIND_INV)
        return true;
    if (x->kind != VIRBUILD_VECTORIZE_KIND_VEC)
        return false;
    switch (in.op) {
    case vir::VIR_OP_LOAD:
        return VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 1;
    case vir::VIR_OP_EXT:
    case vir::VIR_OP_TRUNC:
        return virbuild_vectorize_half_value(S, in.a, budget);
    case vir::VIR_OP_ADD:
    case vir::VIR_OP_SUB:
    case vir::VIR_OP_AND:
    case vir::VIR_OP_OR:
    case vir::VIR_OP_XOR:
        return virbuild_vectorize_half_value(S, in.a, budget) &&
               virbuild_vectorize_half_value(S, in.b, budget);
    default:
        return false;
    }
}

/*
 * A loop of 16-bit lanes does less than the others: forward unit strides, and stored values of
 * virbuild_vectorize_half_value; no sums, recurrences, indexed reads or reversals.
 */
static bool virbuild_vectorize_halves_check(virbuild_vectorize_state *S)
{
    virbuild_context *V = S->context->vir_builder;

    if (S->reduction_count || S->nfold || S->ncarry || S->gather_count)
        return virbuild_vectorize_reject(
            S, "16-bit lanes: a sum, a recurrence or an indexed read");
    for (uint32_t i = 0; i < S->access_count; i++) {
        vir::Insn in = V->insns[S->accesses[i].insn].insn;
        uint32_t budget = 64;

        if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) != 1 ||
            virbuild_vectorize_info_get(S, virbuild_value_resolve(V, in.a))
                    ->step != 2)
            return virbuild_vectorize_reject(
                S, "16-bit lanes: an access that is not the next 2 bytes");
        if (S->accesses[i].store &&
            !virbuild_vectorize_half_value(S, in.b, &budget))
            return virbuild_vectorize_reject(
                S, "16-bit lanes: a stored value needs more than add, "
                   "subtract and bit operations");
    }
    return true;
}

static bool virbuild_vectorize_loop(virbuild_vectorize_state *S)
{
    codegen_context *e = S->context;
    virbuild_context *V = e->vir_builder;
    uint32_t H = S->header, t = V->blocks[H].terminator,
             cond = virbuild_value_resolve(V, V->insns[t].insn.a), u, n, cc, d,
             cnt, cntn, nv, guard, z = 0;
    bool incl;
    int64_t c, ac;
    virbuild_vectorize_info *ui, *ni;
    uint32_t jp[40],
        njp = 0; /* J's parameter per live parameter of H, in H's order */

    S->nfold = S->ncarry = S->gather_count = S->access_count =
        S->invariant_load_count = S->reduction_count = S->nind = S->nstep =
            S->nchk = S->nwrap = S->npin = S->none = 0,
    S->pos = 0, S->why = nullptr;
    /* the lanes: the width of the loop's first store (of its first load when it stores nothing) */
    S->lg = 0;
    for (int st = 1; st >= 0 && !S->lg; st--)
        for (uint32_t i = 0; i < S->loop_block_count && !S->lg; i++)
            for (uint32_t q = V->blocks[S->loop_blocks[i]].first_insn;
                 q && !S->lg; q = V->insns[q].next)
                if (!virbuild_vectorize_insn_is_skipped(V, q) &&
                    V->insns[q].insn.op ==
                        (st ? vir::VIR_OP_STORE : vir::VIR_OP_LOAD)) {
                    uint32_t w =
                        VIR_INSN_FLAG_WIDTH_LOG2(V->insns[q].insn.flags);

                    if (st && w != 1 && w != 2 && w != 3)
                        return virbuild_vectorize_reject(
                            S, "a store that is not 2, 4 or 8 bytes");
                    if ((st && w == 1) || w == 2 || w == 3)
                        S->lg = w;
                }
    if (!S->lg)
        S->lg = 2;
    S->esz = 1u << S->lg, S->vf = 16 / S->esz;
    S->ity = S->lg == 3 ? vir::VIR_TYPE_I64 : vir::VIR_TYPE_I32,
    S->fty = S->lg == 3   ? vir::VIR_TYPE_F64
             : S->lg == 2 ? vir::VIR_TYPE_F32
                          : vir::VIR_TYPE_VOID;
    /* H's parameters */
    for (uint32_t p = V->blocks[H].first_parameter; p; p = V->insns[p].next) {
        uint32_t init, nx, ty = V->insns[p].insn.type, budget = 256;
        vir::Insn N;
        virbuild_vectorize_info *x, r = {0};
        int64_t K = 0;
        bool kb;

        if (V->forward[p] != p)
            continue;
        init = virbuild_value_resolve(
            V, V->extra[V->insns[p].insn.b + S->predecessor_index]),
        nx = virbuild_value_resolve(
            V, V->extra[V->insns[p].insn.b + S->latch_index]);
        if (init >= S->value_count || nx >= S->value_count ||
            V->insns[nx].block == VIRBUILD_BLOCK_NONE ||
            !S->in_loop[V->insns[nx].block])
            return virbuild_vectorize_reject(
                S, "a value carried around the loop that is neither an "
                   "induction nor a sum");
        if (V->insns[init].block != VIRBUILD_BLOCK_NONE &&
            S->in_loop[V->insns[init].block])
            return virbuild_vectorize_reject(
                S, "an initial value from inside the loop");
        N = V->insns[nx].insn;
        if (virbuild_vectorize_step_chain_find(S, p, nx, &K, &kb)) {
            r.kind = VIRBUILD_VECTORIZE_KIND_LIN;
        } else if ((ty == S->fty &&
                    (((N.op == vir::VIR_OP_FADD || N.op == vir::VIR_OP_FMUL) &&
                      (virbuild_value_resolve(V, N.a) == p ||
                       virbuild_value_resolve(V, N.b) == p)) ||
                     ((N.op == vir::VIR_OP_FSUB || N.op == vir::VIR_OP_FDIV) &&
                      virbuild_value_resolve(V, N.a) == p))) ||
                   (ty == S->ity && ((N.op == vir::VIR_OP_ADD &&
                                      (virbuild_value_resolve(V, N.a) == p ||
                                       virbuild_value_resolve(V, N.b) == p)) ||
                                     (N.op == vir::VIR_OP_SUB &&
                                      virbuild_value_resolve(V, N.a) == p)))) {
            if (S->reduction_count == 8)
                return virbuild_vectorize_reject(S, "too many sums");
            S->reductions[S->reduction_count++] = VCC_LITERAL(
                virbuild_vectorize_reduction, p, nx,
                virbuild_value_resolve(V, N.a) == p ? N.b : N.a, 0, 0);
            r.kind = VIRBUILD_VECTORIZE_KIND_RED;
        } else if ((ty == S->fty ||
                    (ty == S->ity && N.op == vir::VIR_OP_SELECT)) &&
                   S->nfold < 8 &&
                   virbuild_vectorize_update_depends_on_parameter(V, nx, p,
                                                                  &budget) &&
                   (N.op == vir::VIR_OP_SELECT || N.op == vir::VIR_OP_FADD ||
                    N.op == vir::VIR_OP_FSUB || N.op == vir::VIR_OP_FMUL ||
                    N.op == vir::VIR_OP_FDIV)) {
            S->fold[S->nfold].p = p;
            S->fold[S->nfold++].next = nx;
            r.kind = VIRBUILD_VECTORIZE_KIND_FOLD;
        } else if ((ty == S->fty || ty == S->ity) && S->ncarry < 8 &&
                   (N.op == vir::VIR_OP_LOAD || N.op == vir::VIR_OP_FMUL ||
                    N.op == vir::VIR_OP_FADD || N.op == vir::VIR_OP_FSUB ||
                    N.op == vir::VIR_OP_BPARAM)) {
            S->carry[S->ncarry].p = p;
            S->carry[S->ncarry].next = nx;
            S->carry[S->ncarry++].busy = false;
            r.kind = VIRBUILD_VECTORIZE_KIND_CARRY;
        } else {
            const char *selected;
            if (ty == vir::VIR_TYPE_F32 || ty == vir::VIR_TYPE_F64) {
                selected = "a float carried around the loop (a reduction or a "
                           "recurrence: order matters)";
            } else {
                selected = "a value carried around the loop that is neither an "
                           "induction nor a sum";
            }
            return virbuild_vectorize_reject(S, selected);
        }
        if (!virbuild_vectorize_require_infos(S))
            return false;
        if (r.kind == VIRBUILD_VECTORIZE_KIND_LIN) {
            virbuild_vectorize_info *ii = virbuild_vectorize_info_get(S, init),
                                    kk = {.kind = VIRBUILD_VECTORIZE_KIND_INV,
                                          .is_exact = 1,
                                          .step = K};
            bool rep = virbuild_vectorize_info_combine(&r, ii, &kk, 1);

            if (S->nind == 32)
                return virbuild_vectorize_reject(S, "too many inductions");
            r.is_exact = rep && ii->is_exact && (ty != vir::VIR_TYPE_I32 || kb);
            if (!r.is_exact && rep && ii->is_exact && K == 1 &&
                virbuild_vectorize_loop_test_is_unsigned_less(S, p) &&
                (!virbuild_vectorize_info_is_constant(ii) || ii->constant >= 0))
                r.is_exact = r.is_unsigned =
                    1; /* (below an unsigned bound, stepping 1: it cannot wrap) */
            if (!r.is_exact && ty != vir::VIR_TYPE_I32)
                return virbuild_vectorize_reject(
                    S, "an induction without a linear form");
            S->indk[S->nind] = K;
            S->ind[S->nind++] = p;
        }
        x = virbuild_vectorize_info_touch(S, p);
        *x = r;
    }
    /* Loops without live header parameters first need records here. */
    if (!virbuild_vectorize_require_infos(S))
        return false;
    /* the instructions, in the order they run */
    for (uint32_t i = 0; i < S->loop_block_count; i++) {
        uint32_t b = S->loop_blocks[i], tt = V->blocks[b].terminator;

        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next)
            if (!virbuild_vectorize_insn_is_skipped(V, q) &&
                !virbuild_vectorize_insn_classify(S, q))
                return false;
        if (V->insns[tt].insn.op == vir::VIR_OP_BRIF) {
            virbuild_vectorize_info *x = virbuild_vectorize_info_get(
                S, virbuild_value_resolve(V, V->insns[tt].insn.a));

            if (x->use_count < 0xffff)
                x->use_count++;
        }
    }
    if (!S->access_count && !S->reduction_count && !S->nfold)
        return virbuild_vectorize_reject(
            S, "nothing to vectorize: no store and no sum");
    {
        bool st = S->reduction_count != 0, fold = S->nfold != 0;

        for (const auto &entry : common::vspan(S->accesses, S->access_count))
            st |= entry.store;
        if (!st && !fold)
            return virbuild_vectorize_reject(
                S, "nothing to vectorize: no store and no sum");
        /* An ordered reduction takes its lanes out one by one, in order: by itself it is the
		 * scalar loop with a vector load in front.  Measured on arm64 (TSVC s314, s316: a
		 * maximum by compare and select, nine times slower than the scalar loop); x86-64 is
		 * left as its lowering was written. */
        if (!st && !CODEGEN_IS_X64(S->context->compile_context))
            return virbuild_vectorize_reject(
                S, "only an ordered reduction: nothing to pack");
    }
    for (uint32_t i = 0; i < S->reduction_count; i++)
        if (virbuild_vectorize_info_get(S, S->reductions[i].parameter)
                    ->use_count != 1 ||
            virbuild_vectorize_info_get(S, S->reductions[i].update)
                    ->use_count != 0)
            return virbuild_vectorize_reject(S, "a sum used inside the loop");
    if (S->lg == 1 && !virbuild_vectorize_halves_check(S))
        return false;
    if (!virbuild_vectorize_dependences_check(S))
        return false;
    /* the exit test: continue while u cc n */
    if (cond >= S->value_count || V->insns[cond].insn.op != vir::VIR_OP_ICMP ||
        V->insns[cond].block != H)
        return virbuild_vectorize_reject(
            S, "an exit test that is not a comparison in the header");
    u = virbuild_value_resolve(V, V->insns[cond].insn.a),
    n = virbuild_value_resolve(V, V->insns[cond].insn.b),
    cc = V->insns[cond].insn.flags & 15;
    {
        static const uint8_t inv[10] = {1, 0, 5, 4, 3, 2, 9, 8, 7, 6},
                             sw[10] = {0, 1, 4, 5, 2, 3, 8, 9, 6, 7};

        if (V->insns[t].insn.b == S->exit)
            cc = inv[cc]; /* (the loop goes on when the test fails) */
        if (virbuild_vectorize_info_get(S, u)->kind ==
            VIRBUILD_VECTORIZE_KIND_INV) {
            uint32_t x = u;

            u = n, n = x, cc = sw[cc];
        }
    }
    ui = virbuild_vectorize_info_get(S, u),
    ni = virbuild_vectorize_info_get(S, n);
    if (ui->kind != VIRBUILD_VECTORIZE_KIND_LIN || !ui->is_exact ||
        ni->kind != VIRBUILD_VECTORIZE_KIND_INV ||
        (V->insns[u].insn.type != vir::VIR_TYPE_I32 &&
         V->insns[u].insn.type != vir::VIR_TYPE_I64 &&
         V->insns[u].insn.type != vir::VIR_TYPE_PTR))
        return virbuild_vectorize_reject(
            S, "an exit test that is not linear against invariant");
    c = ui->step;
    if (c > 0 && (cc == 2 || cc == 3) && !ui->is_unsigned)
        incl = cc == 3;
    else if (c < 0 && (cc == 4 || cc == 5) && !ui->is_unsigned)
        incl = cc == 5;
    else if (c > 0 && cc == 6 &&
             (ui->is_unsigned || V->insns[u].insn.type != vir::VIR_TYPE_I32))
        incl = false;
    else if (c < 0 && cc == 8 && V->insns[u].insn.type != vir::VIR_TYPE_I32)
        incl = false;
    else if (cc == 1 && !((c < 0 ? -c : c) & ((c < 0 ? -c : c) - 1)) &&
             (c > 0 || !ui->is_unsigned))
        incl = false; /* != : the span must also be a multiple of the step */
    else
        return virbuild_vectorize_reject(S,
                                         "an exit test that is not <, <=, >, "
                                         ">=, != in the direction of the step");
    if (V->insns[u].insn.type == vir::VIR_TYPE_PTR && cc >= 2 && cc <= 5)
        return virbuild_vectorize_reject(S,
                                         "an exit test that is not <, <=, >, "
                                         ">=, != in the direction of the step");
    if (c < 0) {
        ac = -c;
    } else {
        ac = c;
    }
    if (ac > (1 << 20))
        return virbuild_vectorize_reject(S, "a step too large");

    /* ---- build ---- */
    e->current_location = V->insns[t].location;
    S->preheader_block =
        virbuild_vectorize_block_new(S, S->predecessor, VIRBUILD_BLOCK_NONE);
    S->vector_header_block = virbuild_vectorize_block_new(S, S->preheader_block,
                                                          VIRBUILD_BLOCK_NONE);
    S->vector_body_block = virbuild_vectorize_block_new(
        S, S->vector_header_block, VIRBUILD_BLOCK_NONE);
    V->predecessors[V->blocks[S->vector_body_block].predecessor_first +
                    1] = S->vector_body_block,
                    V->blocks[S->vector_body_block].predecessor_count = 2,
                    V->predecessor_count =
                        V->blocks[S->vector_body_block].predecessor_first + 2;
    VIRBUILD_ARRAY_GROW(V->predecessors, V->predecessor_count,
                        V->predecessor_capacity, 1);
    S->vector_exit_block = virbuild_vectorize_block_new(S, S->vector_body_block,
                                                        VIRBUILD_BLOCK_NONE);
    S->join_block = virbuild_vectorize_block_new(S, S->preheader_block,
                                                 S->vector_exit_block);
    if (S->nchk || S->nwrap) { /* (J's predecessors are the last in V->pr) */
        VIRBUILD_ARRAY_GROW(V->predecessors, V->predecessor_count,
                            V->predecessor_capacity, 1);
        V->predecessors[V->predecessor_count++] = S->vector_header_block,
        V->blocks[S->join_block].predecessor_count = 3;
    }
    /* VPRE: the span */
    {
        uint32_t u0 = virbuild_vectorize_scalar_make(
                     S, u, VIRBUILD_VECTORIZE_MODE_ENTRY),
                 n0 = virbuild_vectorize_scalar_make(
                     S, n, VIRBUILD_VECTORIZE_MODE_ENTRY);

        if (!u0 || !n0)
            return false;
        uint32_t more = 0;

        bool ptr = V->insns[u].insn.type == vir::VIR_TYPE_PTR;

        if (V->insns[u].insn.type == vir::VIR_TYPE_I32) {
            u0 = virbuild_vectorize_insn_append(
                S, S->preheader_block, vir::VIR_OP_EXT, vir::VIR_TYPE_I64,
                2 | (ui->is_unsigned ? 0 : vir::VIR_INSN_FLAG_MS), u0, 0, 0);
            n0 = virbuild_vectorize_insn_append(
                S, S->preheader_block, vir::VIR_OP_EXT, vir::VIR_TYPE_I64,
                2 | (ui->is_unsigned ? 0 : vir::VIR_INSN_FLAG_MS), n0, 0, 0);
        } else if (
            cc == 6 ||
            cc ==
                8) { /* (64 bits, unsigned: the span is the difference only when it is not negative) */
            if (cc == 6) {
                more = virbuild_vectorize_insn_append(
                    S, S->preheader_block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32,
                    7, u0, n0, 0);
            } else {
                more = virbuild_vectorize_insn_append(
                    S, S->preheader_block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32,
                    7, n0, u0, 0);
            }
        }
        for (uint32_t i = 0; i < S->none; i++) { /* a step that is a value: 1 */
            uint32_t o = S->one[i], ot = V->insns[o].insn.type;
            uint32_t selected_2;
            if (ot == vir::VIR_TYPE_I32) {
                selected_2 = vir::VIR_TYPE_I32;
            } else {
                selected_2 = vir::VIR_TYPE_I64;
            }
            uint32_t m = virbuild_vectorize_insn_append(
                S, S->preheader_block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32, 0,
                o, virbuild_constant_integer(e, selected_2, 1), 0);

            if (more) {
                more = virbuild_vectorize_insn_append(
                    S, S->preheader_block, vir::VIR_OP_AND, vir::VIR_TYPE_I32,
                    0, more, m, 0);
            } else {
                more = m;
            }
        }
        if (c > 0) {
            d = virbuild_vectorize_insn_append(
                S, S->preheader_block, ptr ? vir::VIR_OP_PSUB : vir::VIR_OP_SUB,
                vir::VIR_TYPE_I64, 0, n0, u0, 0);
        } else {
            d = virbuild_vectorize_insn_append(
                S, S->preheader_block, ptr ? vir::VIR_OP_PSUB : vir::VIR_OP_SUB,
                vir::VIR_TYPE_I64, 0, u0, n0, 0);
        }
        if (cc == 1 && ac > 1) {
            uint32_t m = virbuild_vectorize_insn_append(
                S, S->preheader_block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32, 0,
                virbuild_vectorize_insn_append(
                    S, S->preheader_block, vir::VIR_OP_AND, vir::VIR_TYPE_I64,
                    0, d,
                    virbuild_constant_integer(e, vir::VIR_TYPE_I64, ac - 1), 0),
                virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0), 0);

            if (more) {
                more = virbuild_vectorize_insn_append(
                    S, S->preheader_block, vir::VIR_OP_AND, vir::VIR_TYPE_I32,
                    0, more, m, 0);
            } else {
                more = m;
            }
        }
        if (incl)
            d = virbuild_vectorize_insn_append(
                S, S->preheader_block, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0, d,
                virbuild_constant_integer(e, vir::VIR_TYPE_I64, 1), 0);
        guard = virbuild_vectorize_insn_append(
            S, S->preheader_block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32, 5, d,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                      static_cast<int64_t>(S->vf) * ac),
            0);
        if (more)
            guard = virbuild_vectorize_insn_append(
                S, S->preheader_block, vir::VIR_OP_AND, vir::VIR_TYPE_I32, 0,
                guard, more, 0);
        virbuild_vectorize_block_terminate(
            S, S->preheader_block, vir::VIR_OP_BRIF, guard,
            S->vector_header_block, S->join_block);
    }
    /* VPH: the iterations done on lanes */
    nv = d;
    if (ac != 1) {
        nv = virbuild_vectorize_insn_append(
            S, S->vector_header_block, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0,
            nv, virbuild_constant_integer(e, vir::VIR_TYPE_I64, ac - 1), 0);
        if (!(ac & (ac - 1))) {
            uint32_t shift = 0;
            for (int64_t v = ac; v > 1; v >>= 1)
                shift++;
            nv = virbuild_vectorize_insn_append(
                S, S->vector_header_block, vir::VIR_OP_LSHR, vir::VIR_TYPE_I64,
                0, nv, virbuild_constant_integer(e, vir::VIR_TYPE_I64, shift),
                0);
        } else
            nv = virbuild_vectorize_insn_append(
                S, S->vector_header_block, vir::VIR_OP_UDIV, vir::VIR_TYPE_I64,
                0, nv, virbuild_constant_integer(e, vir::VIR_TYPE_I64, ac), 0);
    }
    nv = virbuild_vectorize_insn_append(
        S, S->vector_header_block, vir::VIR_OP_AND, vir::VIR_TYPE_I64, 0, nv,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                  -static_cast<int64_t>(S->vf)),
        0);
    /* VB's parameters: operand 0 from VPH, 1 from VB (filled at the end) */
    cnt = virbuild_vectorize_parameter_new(S, S->vector_body_block,
                                           vir::VIR_TYPE_I64, nv, 0, 0);
    for (uint32_t i = 0; i < S->nind; i++) {
        uint32_t p = S->ind[i];

        S->indb[i] = virbuild_vectorize_parameter_new(
            S, S->vector_body_block, V->insns[p].insn.type,
            virbuild_value_resolve(
                V, V->extra[V->insns[p].insn.b + S->predecessor_index]),
            0, 0);
    }
    for (uint32_t i = 0; i < S->reduction_count; i++) {
        if (V->insns[S->reductions[i].parameter].insn.type == S->fty) {
            uint32_t p = S->reductions[i].parameter;
            S->reductions[i].accumulator = virbuild_vectorize_parameter_new(
                S, S->vector_body_block, S->fty,
                virbuild_value_resolve(
                    V, V->extra[V->insns[p].insn.b + S->predecessor_index]),
                0, 0);
            continue;
        }
        if (!z)
            z = virbuild_vectorize_insn_append(
                S, S->vector_header_block, vir::VIR_OP_VSPLAT,
                virbuild_vectorize_vector_type(S, S->ity), 0,
                virbuild_constant_integer(e, S->ity, 0), 0, 0);
        S->reductions[i].accumulator = virbuild_vectorize_parameter_new(
            S, S->vector_body_block, virbuild_vectorize_vector_type(S, S->ity),
            z, 0, 0);
    }
    for (uint32_t i = 0; i < S->nfold; i++) {
        uint32_t p = S->fold[i].p;
        S->fold[i].acc = virbuild_vectorize_parameter_new(
            S, S->vector_body_block, V->insns[p].insn.type,
            virbuild_value_resolve(
                V, V->extra[V->insns[p].insn.b + S->predecessor_index]),
            0, 0);
    }
    for (uint32_t i = 0; i < S->ncarry; i++) {
        uint32_t p = S->carry[i].p;
        S->carry[i].par = virbuild_vectorize_parameter_new(
            S, S->vector_body_block, V->insns[p].insn.type,
            virbuild_value_resolve(
                V, V->extra[V->insns[p].insn.b + S->predecessor_index]),
            0, 0);
    }
    /* the body */
    for (uint32_t i = 0; i < S->loop_block_count && !S->why; i++)
        for (uint32_t q = V->blocks[S->loop_blocks[i]].first_insn; q && !S->why;
             q = V->insns[q].next) {
            vir::Insn in;
            bool rev;
            uint32_t a, x;

            if (q >= S->value_count || virbuild_vectorize_insn_is_skipped(V, q))
                continue;
            in = V->insns[q].insn;
            if (in.op == vir::VIR_OP_LOAD && S->infos[q].lanes)
                continue;
            if (in.op == vir::VIR_OP_LOAD &&
                S->infos[q].kind == VIRBUILD_VECTORIZE_KIND_W32) {
                if (!(a = virbuild_vectorize_address_make(S, q, &rev)))
                    break;
                x = virbuild_vectorize_insn_append(
                    S, S->vector_body_block, vir::VIR_OP_LOAD,
                    vir::VIR_TYPE_I32X4,
                    in.flags & ~static_cast<uint32_t>(vir::VIR_INSN_FLAG_MS), a,
                    in.b, 0);
                if (rev)
                    x = virbuild_vectorize_insn_append(
                        S, S->vector_body_block, vir::VIR_OP_VREV,
                        vir::VIR_TYPE_I32X4, 0, x, 0, 0);
                S->infos[q].lanes = x;
            } else if (in.op == vir::VIR_OP_LOAD &&
                       S->infos[q].kind == VIRBUILD_VECTORIZE_KIND_VEC) {
                if (virbuild_vectorize_info_get(S,
                                                virbuild_value_resolve(V, in.a))
                        ->kind == VIRBUILD_VECTORIZE_KIND_SCALAR) {
                    x = 0;
                    for (uint32_t lane = 0; lane < S->vf; lane++) {
                        uint32_t budget = 256;
                        if (!(a = virbuild_vectorize_lane_expression_rebuild(
                                  S, in.a, lane, &budget)))
                            break;
                        uint32_t val = virbuild_vectorize_insn_append(
                            S, S->vector_body_block, vir::VIR_OP_LOAD, in.type,
                            in.flags, a, in.b, 0);
                        if (lane) {
                            x = virbuild_vectorize_insn_append(
                                S, S->vector_body_block, vir::VIR_OP_VINSERT,
                                virbuild_vectorize_vector_type(S, in.type), 0,
                                x, val, lane);
                        } else {
                            x = virbuild_vectorize_insn_append(
                                S, S->vector_body_block, vir::VIR_OP_VSPLAT,
                                virbuild_vectorize_vector_type(S, in.type), 0,
                                val, 0, 0);
                        }
                    }
                    S->infos[q].lanes = x;
                    continue;
                }
                if (!(a = virbuild_vectorize_address_make(S, q, &rev)))
                    break;
                int64_t stride = virbuild_vectorize_info_get(
                                     S, virbuild_value_resolve(V, in.a))
                                     ->step;
                if (stride != static_cast<int64_t>(S->esz) &&
                    stride != -static_cast<int64_t>(S->esz)) {
                    x = 0;
                    for (uint32_t lane = 0; lane < S->vf; lane++) {
                        uint32_t addr;
                        if (lane) {
                            addr = virbuild_vectorize_insn_append(
                                S, S->vector_body_block, vir::VIR_OP_PTRADD,
                                vir::VIR_TYPE_PTR, 0, a,
                                virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                                          lane * stride),
                                0);
                        } else {
                            addr = a;
                        }
                        uint32_t val = virbuild_vectorize_insn_append(
                            S, S->vector_body_block, vir::VIR_OP_LOAD, in.type,
                            in.flags, addr, in.b, 0);
                        if (lane) {
                            x = virbuild_vectorize_insn_append(
                                S, S->vector_body_block, vir::VIR_OP_VINSERT,
                                virbuild_vectorize_vector_type(S, in.type), 0,
                                x, val, lane);
                        } else {
                            x = virbuild_vectorize_insn_append(
                                S, S->vector_body_block, vir::VIR_OP_VSPLAT,
                                virbuild_vectorize_vector_type(S, in.type), 0,
                                val, 0, 0);
                        }
                    }
                } else
                    x = virbuild_vectorize_insn_append(
                        S, S->vector_body_block, vir::VIR_OP_LOAD,
                        virbuild_vectorize_vector_type(S, in.type),
                        in.flags &
                            ~static_cast<uint32_t>(vir::VIR_INSN_FLAG_MS),
                        a, in.b, 0);
                if (rev)
                    x = virbuild_vectorize_insn_append(
                        S, S->vector_body_block, vir::VIR_OP_VREV,
                        virbuild_vectorize_vector_type(S, in.type), 0, x, 0, 0);
                S->infos[q].lanes = x;
            } else if (in.op == vir::VIR_OP_STORE) {
                if (!(x = virbuild_vectorize_vector_make(S, in.b)) ||
                    !(a = virbuild_vectorize_address_make(S, q, &rev)))
                    break;
                if (rev)
                    x = virbuild_vectorize_insn_append(
                        S, S->vector_body_block, vir::VIR_OP_VREV,
                        V->insns[x].insn.type, 0, x, 0, 0);
                int64_t stride = virbuild_vectorize_info_get(
                                     S, virbuild_value_resolve(V, in.a))
                                     ->step;
                if (stride != static_cast<int64_t>(S->esz) &&
                    stride != -static_cast<int64_t>(S->esz)) {
                    for (uint32_t lane = 0; lane < S->vf; lane++) {
                        uint32_t addr;
                        if (lane) {
                            addr = virbuild_vectorize_insn_append(
                                S, S->vector_body_block, vir::VIR_OP_PTRADD,
                                vir::VIR_TYPE_PTR, 0, a,
                                virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                                          lane * stride),
                                0);
                        } else {
                            addr = a;
                        }
                        uint32_t val = virbuild_vectorize_insn_append(
                            S, S->vector_body_block, vir::VIR_OP_VEXTRACT,
                            V->insns[in.b].insn.type, 0, x, lane, 0);
                        virbuild_vectorize_insn_append(
                            S, S->vector_body_block, vir::VIR_OP_STORE,
                            vir::VIR_TYPE_VOID, in.flags, addr, val, 0);
                    }
                } else
                    virbuild_vectorize_insn_append(
                        S, S->vector_body_block, vir::VIR_OP_STORE,
                        vir::VIR_TYPE_VOID, in.flags, a, x, 0);
            } else if (S->infos[q].kind == VIRBUILD_VECTORIZE_KIND_REDUPD) {
                for (uint32_t k = 0; k < S->reduction_count; k++)
                    if (S->reductions[k].update == q) {
                        if (!(x = virbuild_vectorize_vector_make(
                                  S, S->reductions[k].operand)))
                            break;
                        if (V->insns[S->reductions[k].parameter].insn.type ==
                            S->fty) {
                            /* Preserve the scalar recurrence, including rounding at every step. */
                            uint32_t acc = S->reductions[k].accumulator;
                            bool left = virbuild_value_resolve(V, in.a) ==
                                        S->reductions[k].parameter;
                            for (uint32_t lane = 0; lane < S->vf; lane++) {
                                uint32_t val = virbuild_vectorize_insn_append(
                                    S, S->vector_body_block,
                                    vir::VIR_OP_VEXTRACT, S->fty, 0, x, lane,
                                    0);
                                uint32_t selected_3;
                                if (left) {
                                    selected_3 = acc;
                                } else {
                                    selected_3 = val;
                                }
                                uint32_t selected_4;
                                if (left) {
                                    selected_4 = val;
                                } else {
                                    selected_4 = acc;
                                }
                                acc = virbuild_vectorize_insn_append(
                                    S, S->vector_body_block, in.op, S->fty,
                                    in.flags, selected_3, selected_4, 0);
                            }
                            S->reductions[k].accumulator_next = acc;
                        } else
                            S->reductions[k].accumulator_next =
                                virbuild_vectorize_insn_append(
                                    S, S->vector_body_block, in.op,
                                    virbuild_vectorize_vector_type(S, S->ity),
                                    0, S->reductions[k].accumulator, x, 0);
                    }
            }
        }
    if (S->why)
        return false;
    for (uint32_t i = 0; i < S->ncarry; i++) {
        if (!S->carry[i].last &&
            !virbuild_vectorize_vector_make(S, S->carry[i].p))
            return false;
        V->extra[V->insns[S->carry[i].par].insn.b + 1] = S->carry[i].last;
    }
    for (auto &entry : S->fold_range())
        entry.cur = entry.acc;
    for (uint32_t lane = 0; lane < S->vf; lane++) {
        uint32_t nx[8];
        for (uint32_t i = 0; i < S->nfold; i++) {
            uint32_t budget = 256;
            nx[i] = virbuild_vectorize_lane_recurrence_rebuild(
                S, S->fold[i].next, lane, &budget);
            if (!nx[i])
                return false;
        }
        for (uint32_t i = 0; i < S->nfold; i++)
            S->fold[i].cur = nx[i];
    }
    for (auto &entry : S->fold_range()) {
        entry.last = entry.cur;
        V->extra[V->insns[entry.acc].insn.b + 1] = entry.last;
    }
    /* the inductions step four iterations; the counter */
    for (uint32_t i = 0; i < S->nind; i++) {
        uint32_t p = S->ind[i], ty = V->insns[p].insn.type;

        uint32_t selected_5;
        if (ty == vir::VIR_TYPE_I32) {
            selected_5 = vir::VIR_TYPE_I32;
        } else {
            selected_5 = vir::VIR_TYPE_I64;
        }
        S->indn[i] = virbuild_vectorize_insn_append(
            S, S->vector_body_block,
            ty == vir::VIR_TYPE_PTR ? vir::VIR_OP_PTRADD : vir::VIR_OP_ADD, ty,
            0, S->indb[i],
            virbuild_constant_integer(
                e, selected_5,
                static_cast<int64_t>(static_cast<uint64_t>(S->indk[i]) *
                                     S->vf)),
            0);
        V->extra[V->insns[S->indb[i]].insn.b + 1] = S->indn[i];
    }
    for (const auto &reduction :
         common::vspan(S->reductions, S->reduction_count))
        V->extra[V->insns[reduction.accumulator].insn.b + 1] =
            reduction.accumulator_next;
    for (uint32_t i = 0; i < S->npin; i++)
        V->extra[V->insns[S->pin[i].par].insn.b + 1] =
            virbuild_vectorize_insn_append(
                S, S->vector_body_block, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR,
                0, S->pin[i].par,
                virbuild_constant_integer(
                    e, vir::VIR_TYPE_I64,
                    virbuild_vectorize_info_get(S, S->pin[i].a)->step * S->vf),
                0);
    cntn = virbuild_vectorize_insn_append(
        S, S->vector_body_block, vir::VIR_OP_ADD, vir::VIR_TYPE_I64, 0, cnt,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                  -static_cast<int64_t>(S->vf)),
        0);
    V->extra[V->insns[cnt].insn.b + 1] = cntn;
    guard = virbuild_vectorize_insn_append(
        S, S->vector_body_block, vir::VIR_OP_ICMP, vir::VIR_TYPE_I32, 1, cntn,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0), 0);
    virbuild_vectorize_block_terminate(
        S, S->vector_body_block, vir::VIR_OP_BRIF, guard, S->vector_body_block,
        S->vector_exit_block);
    /* VX and J: H's parameters after the vector iterations (operand 0: none were run) */
    for (uint32_t p = V->blocks[H].first_parameter; p; p = V->insns[p].next) {
        uint32_t init, fin = 0;

        if (V->forward[p] != p)
            continue;
        init = virbuild_value_resolve(
            V, V->extra[V->insns[p].insn.b + S->predecessor_index]);
        for (uint32_t i = 0; i < S->nind; i++)
            if (S->ind[i] == p)
                fin = S->indn[i];
        for (uint32_t i = 0; i < S->reduction_count; i++)
            if (S->reductions[i].parameter == p) {
                if (V->insns[p].insn.type == S->fty) {
                    fin = S->reductions[i].accumulator_next;
                    break;
                }
                fin = virbuild_vectorize_insn_append(
                    S, S->vector_exit_block, vir::VIR_OP_VREDUCE, S->ity, 0,
                    S->reductions[i].accumulator_next, 0, 0);
                fin = virbuild_vectorize_insn_append(S, S->vector_exit_block,
                                                     vir::VIR_OP_ADD, S->ity, 0,
                                                     init, fin, 0);
            }
        for (const auto &entry : common::vspan(S->carry, S->ncarry))
            if (entry.p == p)
                fin = entry.last;
        for (const auto &entry : S->fold_range())
            if (entry.p == p)
                fin = entry.last;
        if (!fin || njp == 40)
            return virbuild_vectorize_reject(
                S, "a parameter without a final value");
        jp[njp++] = virbuild_vectorize_parameter_new(
            S, S->join_block, V->insns[p].insn.type, init, fin, init);
    }
    virbuild_vectorize_block_terminate(S, S->vector_exit_block, vir::VIR_OP_BR,
                                       S->join_block, 0, 0);
    virbuild_vectorize_block_terminate(S, S->join_block, vir::VIR_OP_BR, H, 0,
                                       0);
    if (S->nchk ||
        S->nwrap) { /* an index that would wrap, or a pair of ranges that meet: the loop stays scalar */
        uint32_t span = 0, any = 0;

        for (uint32_t i = 0; i < S->nwrap; i++) {
            uint32_t m = virbuild_vectorize_index_wraps(S, S->wrap[i].value,
                                                        S->wrap[i].step, nv);

            if (!m)
                return false;
            if (any) {
                any = virbuild_vectorize_insn_append(
                    S, S->vector_header_block, vir::VIR_OP_OR,
                    vir::VIR_TYPE_I32, 0, any, m, 0);
            } else {
                any = m;
            }
        }
        if (S->nchk)
            span = virbuild_vectorize_insn_append(
                S, S->vector_header_block, vir::VIR_OP_SHL, vir::VIR_TYPE_I64,
                0, nv, virbuild_constant_integer(e, vir::VIR_TYPE_I64, S->lg),
                0);

        for (uint32_t i = 0; i < S->nchk; i++) {
            uint32_t l0, h0, l1, h1, m;

            if (!virbuild_vectorize_range_compute(S, S->chk[i].a, span, &l0,
                                                  &h0) ||
                !virbuild_vectorize_range_compute(S, S->chk[i].b, span, &l1,
                                                  &h1))
                return false;
            m = virbuild_vectorize_insn_append(
                S, S->vector_header_block, vir::VIR_OP_AND, vir::VIR_TYPE_I32,
                0,
                virbuild_vectorize_insn_append(S, S->vector_header_block,
                                               vir::VIR_OP_ICMP,
                                               vir::VIR_TYPE_I32, 6, l0, h1, 0),
                virbuild_vectorize_insn_append(S, S->vector_header_block,
                                               vir::VIR_OP_ICMP,
                                               vir::VIR_TYPE_I32, 6, l1, h0, 0),
                0);
            if (any) {
                any = virbuild_vectorize_insn_append(
                    S, S->vector_header_block, vir::VIR_OP_OR,
                    vir::VIR_TYPE_I32, 0, any, m, 0);
            } else {
                any = m;
            }
        }
        virbuild_vectorize_block_terminate(S, S->vector_header_block,
                                           vir::VIR_OP_BRIF, any, S->join_block,
                                           S->vector_body_block);
    } else {
        virbuild_vectorize_block_terminate(S, S->vector_header_block,
                                           vir::VIR_OP_BR, S->vector_body_block,
                                           0, 0);
    }
    /* commit: P enters at VPRE; H's entry is J */
    {
        uint32_t ns = virbuild_block_successor_count(V, S->predecessor), k = 0;

        for (uint32_t i = 0; i < ns; i++)
            if (*virbuild_block_successor_pointer(V, S->predecessor, i) == H)
                *virbuild_block_successor_pointer(V, S->predecessor, i) =
                    S->preheader_block;
        for (uint32_t p = V->blocks[H].first_parameter; p; p = V->insns[p].next)
            if (V->forward[p] == p)
                V->extra[V->insns[p].insn.b + S->predecessor_index] = jp[k++];
        V->predecessors[V->blocks[H].predecessor_first + S->predecessor_index] =
            S->join_block;
    }
    return true;
}

/* the new blocks into the layout, in front of H */
static void virbuild_vectorize_blocks_place(virbuild_vectorize_state *S)
{
    codegen_context *e = S->context;
    virbuild_context *V = e->vir_builder;
    const uint32_t nb[5] = {S->preheader_block, S->vector_header_block,
                            S->vector_body_block, S->vector_exit_block,
                            S->join_block};
    uint32_t at = 0;

    VIRBUILD_ARRAY_GROW(V->block_order, V->block_order_count,
                        V->block_order_capacity, 5);
    while (at < V->block_order_count && V->block_order[at] != S->header)
        at++;
    memmove(&V->block_order[at + 5], &V->block_order[at],
            static_cast<size_t>(V->block_order_count - at) *
                sizeof *V->block_order);
    for (int i = 0; i < 5; i++) {
        V->block_order[at + static_cast<uint32_t>(i)] = nb[i];
        V->blocks[nb[i]].is_reachable = 1;
    }
    V->block_order_count += 5;
}

VPRIV void virbuild_function_vectorize(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    virbuild_vectorize_state S = {.context = e, .value_count = V->insn_count};
    uint32_t n0 = V->block_order_count, *hs, nh = 0, loc = e->current_location;
    char nm[100];

    const cc::Optimizations *on = &e->unit->options->optimize;

    /* the innermost loops: -fvectorize makes them vector loops, -fhoist-loop-constants makes
	   their constants in front of them; neither with -mgeneral-regs-only (VIRBUILD_PASS_FLAG_VECTOR_GATE) */
    if ((!on->vectorize && !on->hoist_loop_constants) ||
        e->unit->options->general_regs_only)
        return;
    hs = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(n0) + 1) * sizeof *hs));
    if (!hs)
        return;
    for (auto entry : common::vspan(
             V->block_order,
             n0)) /* (the candidates first: vectorizing adds blocks) */
        if (V->blocks[entry].predecessor_count == 2 &&
            V->blocks[entry].terminator &&
            V->insns[V->blocks[entry].terminator].insn.op == vir::VIR_OP_BRIF)
            hs[nh++] = entry;
    for (auto entry : common::vspan(hs, nh)) {
        uint32_t H = entry, t = V->blocks[H].terminator;
        bool found = false, done;

        for (int arm = 0; arm < 2 && !found; arm++) {
            uint32_t cur = arm ? V->insns[t].insn.c : V->insns[t].insn.b,
                     prev = H, n = 1;

            S.loop_blocks[0] = H;
            while (
                cur != H && n < 64 && V->blocks[cur].predecessor_count == 1 &&
                V->predecessors[V->blocks[cur].predecessor_first] == prev &&
                V->blocks[cur].terminator &&
                V->insns[V->blocks[cur].terminator].insn.op == vir::VIR_OP_BR) {
                bool live = false;

                for (uint32_t p = V->blocks[cur].first_parameter; p;
                     p = V->insns[p].next)
                    live |= V->forward[p] == p;
                if (live)
                    break;
                S.loop_blocks[n++] = cur;
                prev = cur, cur = V->insns[V->blocks[cur].terminator].insn.a;
            }
            if (cur == H && n > 1) {
                found = true;
                S.loop_block_count = n, S.latch = prev,
                S.exit = arm ? V->insns[t].insn.b : V->insns[t].insn.c;
            }
        }
        if (!found || S.exit == H)
            continue;
        S.header = H;
        S.latch_index = virbuild_block_predecessor_index(V, H, S.latch),
        S.predecessor_index = 1 - S.latch_index;
        if (S.latch_index > 1)
            continue;
        S.predecessor = V->predecessors[V->blocks[H].predecessor_first +
                                        S.predecessor_index];
        if (S.predecessor == S.latch)
            continue;
        if (!S.in_loop) {
            S.in_loop = static_cast<uint8_t *>(
                calloc(static_cast<size_t>(V->block_count) + 1, 1));
            if (!S.in_loop)
                break;
        }
        for (auto loop_block : S.loop_blocks_range())
            S.in_loop[loop_block] = 1;
        if (on->vectorize && virbuild_byte_or_reduce(&S)) {
            if (e->unit->options->vir_aid.vectorize_report) {
                const common::vident *id =
                    &common::intern_ents
                        [e->compile_context
                             ->syms[e->walk_state->function_symbol]
                             .name];
                fprintf(stderr, "vec: %.*s: loop b%u: vectorized byte OR\n",
                        static_cast<int>(id->len), id->s, H);
            }
            for (auto loop_block : S.loop_blocks_range())
                S.in_loop[loop_block] = 0;
            continue;
        }
        done = on->vectorize && virbuild_vectorize_loop(&S);
        if (S.out_of_memory)
            break;
        if (done)
            virbuild_vectorize_blocks_place(&S);
        if (on->hoist_loop_constants) {
            if (done)
                virbuild_loop_constants_pin(&S, S.join_block);
            else if (V->insns[V->blocks[S.predecessor].terminator].insn.op ==
                         vir::VIR_OP_BR &&
                     V->insns[V->blocks[S.predecessor].terminator].insn.a == H)
                virbuild_loop_constants_pin(&S, S.predecessor);
        }
        if (on->vectorize && e->unit->options->vir_aid.vectorize_report) {
            const common::vident *id =
                &common::intern_ents[e->compile_context
                                         ->syms[e->walk_state->function_symbol]
                                         .name];

            snprintf(nm, sizeof nm, "%.*s", static_cast<int>(id->len), id->s);
            const char *selected;
            if (done) {
                selected = "vectorized";
            } else {
                selected = "no: ";
            }
            const char *selected_2;
            if (done) {
                selected_2 = "";
            } else if (S.why) {
                selected_2 = S.why;
            } else {
                selected_2 = "?";
            }
            fprintf(stderr, "vec: %s: loop b%u: %s%s\n", nm, H, selected,
                    selected_2);
        }
        for (auto loop_block : S.loop_blocks_range())
            S.in_loop[loop_block] = 0;
        for (uint32_t k = 0; k < S.touched_count; k++)
            S.infos[S.touched[k]] = VCC_LITERAL(virbuild_vectorize_info, 0);
        S.touched_count = 0;
    }
    free(hs), free(S.infos), free(S.in_loop), free(S.touched);
    e->current_location = loc;
}
