/*
 * wide-products: the two halves of one 128-bit product come from one instruction (x86-64's mul).
 *
 *     l = mul a, b                         w = umulwide a, b
 *     ...                          =>      l = proj w, 0
 *     h = umulhi b, a                      h = proj w, 1
 *                                          ...
 *
 * (`(unsigned __int128)a * b`, both halves read: every step of wyhash, and of a modular
 * reduction.)  The product goes where the first of the two was, whose operands it has; both have
 * no effect, so the second may be computed early.  The two are in one block: from another the
 * low half is an imul, cheaper than keeping a register over the edge.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the low half of the product that v, a umulhi of block k, is the high half of; 0: none */
uint32_t low_half(const vir::Function *f, const vir::Block &k, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    for (uint32_t u = k.first + k.parameter_count; u < k.first + k.insn_count;
         u++) {
        const vir::Insn &other = f->insns[u];

        if (other.op == vir::Op::Mul && other.type == vir::Type::I64 &&
            ((other.a == in.a && other.b == in.b) ||
             (other.a == in.b && other.b == in.a)))
            return u;
    }
    return 0;
}

} // namespace

bool wide_products_run(vir::Function *f, vir::PassContext *ctx)
{
    /* f->scratch: of both halves the other one, 0 of any other value */
    uint32_t *half = f->scratch;
    bool found = false;
    const uint32_t blocks = f->block_count;

    for (uint32_t v = 0; v < f->insn_count; v++)
        half[v] = 0;
    for (const vir::Block &k : common::vspan(f->blocks, blocks))
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            if (f->insns[v].op != vir::Op::Umulhi ||
                f->insns[v].type != vir::Type::I64)
                continue;
            const uint32_t low = low_half(f, k, v);
            if (!low || half[low])
                continue;
            half[low] = v;
            half[v] = low;
            found = true;
        }
    if (!found)
        return false;

    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block k = f->blocks[b];
        bool has = false;

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            has = has || half[v];
        if (!has)
            continue;
        ed.block_restart(b);
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            const uint32_t other = half[v];

            if (!other) {
                ed.copy(v);
                continue;
            }
            if (other < v) /* (made with the first) */
                continue;
            const vir::Insn in = f->insns[v];
            const uint32_t wide = ed.insert({.op = vir::Op::Umulwide,
                                             .type = vir::Type::Multi,
                                             .a = in.a,
                                             .b = in.b},
                                            v);
            uint32_t low = v, high = other;
            if (in.op == vir::Op::Umulhi) {
                low = other;
                high = v;
            }
            ed.replace(low, ed.insert({.op = vir::Op::Proj,
                                       .type = vir::Type::I64,
                                       .a = wide,
                                       .b = 0},
                                      v));
            ed.replace(high, ed.insert({.op = vir::Op::Proj,
                                        .type = vir::Type::I64,
                                        .a = wide,
                                        .b = 1},
                                       v));
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
