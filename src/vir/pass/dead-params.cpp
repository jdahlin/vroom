/*
 * dead-params (doc/PLAN-vir-passes.md P3, the port of codegen/vir/block-parameters.cpp's
 * virbuild_parameters_dead_remove): a block parameter is live when an instruction other than a
 * br reads it, or when a br passes it to a live parameter; the others go, with the arguments
 * every br passes to them.  As on the pre-IR, an instruction counts as a reader whether or not
 * its own value is used.
 *
 * On the editing layer (vir/edit.h): each block that loses a parameter, and each block whose br
 * passes arguments to one, is rebuilt once.
 *
 * Scratch: f->scratch, a word per value and per block at once: bit 0 a value is live, bit 1
 * block b is rebuilt.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t DEAD_PARAMS_LIVE = 1, DEAD_PARAMS_REBUILT = 2;

/* the br that ends b, or 0 */
uint32_t dead_params_br(const vir::Function *f, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);

    if (!t || f->insns[t].op != vir::Op::Br)
        return 0;
    return t;
}

/* bit 0 of f->scratch: the readers', then a fixed point over the br arguments of live
   parameters, in at most budget rounds (SPEC-vir 10.4); false if it did not settle */
bool dead_params_liveness(vir::Function *f, uint32_t budget)
{
    uint32_t *s = f->scratch;

    for (uint32_t v = 0; v < f->insn_count; v++)
        s[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            vir::OperandIterator it;
            const uint32_t *p = nullptr;

            if (f->insns[i].op == vir::Op::Br)
                continue;
            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count)
                    s[*p] |= DEAD_PARAMS_LIVE;
        }
    }
    for (bool more = true; more; budget--) {
        if (!budget)
            return false;
        more = false;
        /* (backwards: a br's target is mostly later, so one round settles code without loops) */
        for (uint32_t b = f->block_count; b-- > 0;) {
            uint32_t br = dead_params_br(f, b);

            if (!br)
                continue;
            const vir::Block *t = &f->blocks[f->insns[br].a];

            for (uint32_t j = 0; j < t->parameter_count; j++) {
                uint32_t arg = f->extra[f->insns[br].c + j];

                if (!(s[t->first + j] & DEAD_PARAMS_LIVE) ||
                    (s[arg] & DEAD_PARAMS_LIVE))
                    continue;
                s[arg] |= DEAD_PARAMS_LIVE;
                more = true;
            }
        }
    }
    return true;
}

/* whether block t has a parameter nothing reads */
bool dead_params_has_dead(const vir::Function *f, uint32_t t)
{
    const vir::Block *k = &f->blocks[t];

    for (uint32_t j = 0; j < k->parameter_count; j++)
        if (!(f->scratch[k->first + j] & DEAD_PARAMS_LIVE))
            return true;
    return false;
}

} // namespace

bool dead_params_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *s = f->scratch;
    bool any = false, parameters = false;

    for (uint32_t b = 1; b < f->block_count; b++)
        parameters = parameters || f->blocks[b].parameter_count;
    if (!parameters)
        return false;
    /* (an unsettled liveness may call a live parameter dead: no edit then) */
    if (!dead_params_liveness(f, ctx->budget))
        return false;
    /* bit 1: the blocks that lose a parameter and those whose br passes to one */
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t br = dead_params_br(f, b);

        if (dead_params_has_dead(f, b)) {
            s[b] |= DEAD_PARAMS_REBUILT;
            any = true;
        }
        if (br && dead_params_has_dead(f, f->insns[br].a))
            s[b] |= DEAD_PARAMS_REBUILT;
    }
    if (!any)
        return false;
    /* each br to such a block passes only the live parameters' arguments: a new list, made
       while every block keeps its old range (the copies below take the br as it is then) */
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t br = dead_params_br(f, b);

        if (!br || !(s[f->insns[br].a] & DEAD_PARAMS_REBUILT))
            continue;
        const vir::Block *t = &f->blocks[f->insns[br].a];
        uint32_t old = f->insns[br].c, list = 0, kept = 0;

        for (uint32_t j = 0; j < t->parameter_count; j++) {
            if (!(s[t->first + j] & DEAD_PARAMS_LIVE))
                continue;
            uint32_t arg = f->extra[old + j], at = vir::extra_add(f, &arg, 1);

            if (!kept)
                list = at;
            kept++;
        }
        f->insns[br].c = list;
    }
    vir::Editor ed(f);
    uint32_t removed = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        if (!(s[b] & DEAD_PARAMS_REBUILT))
            continue;
        uint32_t first = f->blocks[b].first, n = f->blocks[b].insn_count,
                 np = f->blocks[b].parameter_count;

        ed.block_restart(b);
        for (uint32_t i = first; i < first + n; i++) {
            if (i < first + np && !(s[i] & DEAD_PARAMS_LIVE)) {
                removed++;
                continue;
            }
            ed.copy(i);
        }
    }
    ctx->changes += removed;
    if (!ed.finish())
        return false;
    /* (the advances that fed the parameters now unread) */
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
