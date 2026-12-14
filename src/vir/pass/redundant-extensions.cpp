/*
 * redundant-extensions (doc/quality/DESIGN-vir-optimizer.md 6, doc/PLAN-vir-passes.md P2): an
 * extension or a mask whose operand already fits is its operand.  On the known bits of
 * vir::known_bits_compute, one forward sweep with a replacement map in the context's auxiliary
 * array (rep[v] is written when v is visited, so nothing is cleared):
 *
 *   R1  ext.Wu of the same type whose operand has z <= 8*2^W;
 *   R2  ext.Ws of the same type whose operand has s <= 8*2^W, or z < 8*2^W;
 *   R3  and a, k (k an iconst, either operand) with every bit of k below z(a) set.
 *
 * Every operand is first renamed through rep (the lists of br, call, ret and asm included);
 * then the instruction, if a rule holds, becomes a nop and rep names its operand.  The rules
 * only remove pure instructions of the same value, so blocks, edges and terminators stay; the
 * nops and constants only they used go in vir::function_compact.  R4 of the design (a narrow
 * zero extension to i64 rewritten as ext.4u) is left out: no lowering rule profits from it yet.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

bool redundant_extensions_integer(vir::Type t)
{
    return t == vir::Type::I32 || t == vir::Type::I64;
}

/* the value of iconst v, or false */
bool redundant_extensions_constant(const vir::Function *f, uint32_t v,
                                   uint64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = c->b | static_cast<uint64_t>(c->c) << 32;
    return true;
}

/* whether y may be removed: an ext of the same integer type, or an and with a constant */
bool redundant_extensions_candidate(const vir::Function *f, const vir::Insn *y)
{
    uint64_t k = 0;

    if (!redundant_extensions_integer(y->type))
        return false;
    if (y->op == vir::Op::Ext)
        return f->insns[y->a].type == y->type;
    if (y->op == vir::Op::And)
        return redundant_extensions_constant(f, y->a, &k) ||
               redundant_extensions_constant(f, y->b, &k);
    return false;
}

/* the operand y equals, given the known bits, or 0 */
uint32_t redundant_extensions_rule(const vir::Function *f, const vir::Insn *y,
                                   const uint32_t *known)
{
    auto z = [&](uint32_t v) { return known[v] & 0xff; };
    auto s = [&](uint32_t v) { return known[v] >> 8; };

    if (y->op == vir::Op::Ext) {
        uint32_t n = 8u << (y->flags & 3);

        if (y->flags & vir::VirInsnFlagMs) {
            if (s(y->a) <= n || z(y->a) < n) /* R2 */
                return y->a;
        } else if (z(y->a) <= n) { /* R1 */
            return y->a;
        }
        return 0;
    }
    /* R3 */
    uint64_t k = 0;
    uint32_t a = y->a;

    if (!redundant_extensions_constant(f, y->b, &k)) {
        if (!redundant_extensions_constant(f, y->a, &k))
            return 0;
        a = y->b;
    }
    uint32_t bits = z(a);
    uint64_t mask = ~0ull;

    if (bits < 64)
        mask = (1ull << bits) - 1;
    if (y->type == vir::Type::I32)
        mask &= 0xffffffffu;
    if ((k & mask) == mask)
        return a;
    return 0;
}

} // namespace

bool redundant_extensions_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *known = f->scratch, *rep = vir::context_get()->auxiliary;
    uint64_t changes = 0;
    bool any = false;

    for (uint32_t i = f->constant_count; i < f->insn_count && !any; i++)
        any = redundant_extensions_candidate(f, &f->insns[i]);
    if (!any || !vir::known_bits_compute(f, ctx, known))
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++)
        rep[v] = v;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];

        for (uint32_t i = kb->first; i < kb->first + kb->insn_count; i++) {
            vir::Insn *y = &f->insns[i];
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            if (y->op == vir::Op::Nop)
                continue;
            vir::operand_iterator_init(&it, f, y, false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < i)
                    *p = rep[*p];
            if (!redundant_extensions_candidate(f, y))
                continue;
            uint32_t a = redundant_extensions_rule(f, y, known);

            if (!a)
                continue;
            rep[i] = a;
            *y = vir::Insn{.op = vir::Op::Nop,
                           .type = vir::Type::Void,
                           .flags = 0,
                           .a = 0,
                           .b = 0,
                           .c = 0};
            changes++;
        }
    }
    if (!changes)
        return false;
    ctx->changes += vir::function_compact(f); /* the nops and the masks */
    return true;
}

} // namespace vir
