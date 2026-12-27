/*
 * fused-chains: a sum that a loop carries is an addition again, not the addend of a fused
 * multiply-add, on a CPU whose addition is faster than that.
 *
 *     b1(v1:f64):                                       b1(v1:f64):
 *       v2:f64 = fma v3, v4, v1 contracted       =>       v5:f64 = fmul v3, v4
 *       br b1(v2)                                         v2:f64 = fadd v1, v5
 *                                                         br b1(v2)
 *
 * Every round waits for the sum of the round before.  An fma takes its addend when it starts, so
 * the round lasts as long as the fma; the product apart is computed ahead of the sum, and the round
 * lasts as long as the addition (Zen 5: 4 cycles and 2).  Where the loop carries a factor (a
 * polynomial by Horner's rule) the fma is the faster one, and stays.
 *
 * Only an fma made of a product and a sum of the source (`contracted`), which the language lets the
 * compiler round either way, never one that the program asked for.
 *
 * As GCC's -mtune-ctrl=avoid_fma_chains.
 */
#include <string.h>
#include <utility>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* values looked at for one parameter and one way into its block, on the way from what a loop carries to
   what it carried before; both terms of a sum may be sums */
constexpr uint32_t CHAIN_STEPS = 64;

/* v is a sum that `carried` is a term of: true, and f->scratch marks the fmas on the way.  *steps
   counts down */
bool chain_mark(const vir::Function *f, uint32_t v, uint32_t carried,
                uint32_t *steps)
{
    if (v == carried)
        return true;
    if (!*steps || v < f->constant_count)
        return false;
    --*steps;
    const vir::Insn &in = f->insns[v];
    if (in.op == vir::Op::Fadd || in.op == vir::Op::Fsub)
        return chain_mark(f, in.a, carried, steps) ||
               chain_mark(f, in.b, carried, steps);
    if (in.op != vir::Op::Fma || !chain_mark(f, in.c, carried, steps))
        return false;
    /* (both negated is no single addition) */
    constexpr uint32_t BOTH = vir::VirInsnFlagNegp | vir::VirInsnFlagNegc;
    if (in.flags & vir::VirInsnFlagContracted && (in.flags & BOTH) != BOTH)
        f->scratch[v] = 1;
    return true;
}

void block_mark(const vir::Function *f, const vir::Block &header)
{
    for (uint32_t t = header.first; t < header.first + header.insn_count &&
                                    f->insns[t].op == vir::Op::Bparam;
         t++) {
        for (uint32_t i = 0; i < header.predecessor_count; i++) {
            const vir::Block &from =
                f->blocks[f->extra[header.predecessor_first + i]];
            const vir::Insn &jump = f->insns[from.first + from.insn_count - 1];

            uint32_t steps = CHAIN_STEPS;

            if (jump.op == vir::Op::Br)
                chain_mark(f, f->extra[jump.c + t - header.first], t, &steps);
        }
    }
}

uint32_t apart(vir::Editor &ed, const vir::Insn &in, uint32_t at)
{
    const uint32_t product = ed.insert({.op = vir::Op::Fmul,
                                        .type = in.type,
                                        .a = ed.resolve(in.a),
                                        .b = ed.resolve(in.b)},
                                       at);
    vir::Insn sum = {.op = vir::Op::Fadd,
                     .type = in.type,
                     .a = ed.resolve(in.c),
                     .b = product};
    if (in.flags & vir::VirInsnFlagNegp) {
        sum.op = vir::Op::Fsub;
    } else if (in.flags & vir::VirInsnFlagNegc) {
        sum.op = vir::Op::Fsub;
        std::swap(sum.a, sum.b);
    }
    return ed.insert(sum, at);
}

} // namespace

bool fused_chains_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!ctx->fused_addend_waits)
        return false;
    uint32_t q = f->constant_count;
    while (q < f->insn_count && f->insns[q].op != vir::Op::Fma)
        q++;
    if (q == f->insn_count || !vir::cfg_build(f))
        return false;
    memset(f->scratch, 0, size_t{f->insn_count} * 4);
    const uint32_t block_count = f->block_count;
    for (uint32_t b = 0; b < block_count; b++)
        block_mark(f, f->blocks[b]);
    uint32_t made = 0;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;

        for (q = old.first; q < end && !f->scratch[q];)
            q++;
        if (q == end)
            continue;
        ed.block_restart(b);
        for (q = old.first; q < end; q++) {
            if (!f->scratch[q]) {
                ed.copy(q);
                continue;
            }
            ed.replace(q, apart(ed, f->insns[q], q));
            made++;
        }
    }
    if (!made)
        return false;
    ctx->changes += made;
    return ed.finish();
}

} // namespace vir
