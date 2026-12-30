/*
 * early-returns (from -O1): a jump to a block that only returns what the jump passes is a return itself.
 *
 *     b1:  br b3 (v1)                    b1:  ret v1
 *     b2:  v7 = call @slow (v0)     =>   b2:  v7 = call @slow (v0)
 *          br b3 (v7)                         ret v7
 *     b3:  v9 = bparam;  ret v9
 *
 * A way that is done at once then needs nothing of the function's frame: register allocation makes the frame where the
 * work begins (register-allocation/save-point.cpp), and a block that both sides jump to with a value kept it at the
 * entry.  CPython's PyType_GetModuleByDef pushed five registers to answer from its first two loads; clang gets there by
 * tail duplication.
 *
 * Behind merge-blocks, which wants equal ways to be one, and the passes that read a value where ways join.
 */
#include "../vir-internal.h"
#include "block-copy.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

bool only_returns(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];

    return b && !(k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)) &&
           k.insn_count == k.parameter_count + 1U && k.parameter_count &&
           k.insn_count <= vir::BLOCK_COPY_MAX &&
           f->insns[k.first + k.parameter_count].op == vir::Op::Ret;
}

/* the return that ends block `to`, in the open block instead of `jump` to it */
void return_make(vir::Editor &ed, uint32_t jump, uint32_t to)
{
    vir::Function *f = ed.f;
    vir::BlockCopy copy{.ed = &ed, .old = f->blocks[to]};
    std::array<uint32_t, vir::BLOCK_COPY_MAX> list = {};
    const uint32_t from = copy.old.first + copy.old.parameter_count;

    for (uint32_t i = 0; i < copy.old.parameter_count; i++)
        copy.value[i] = f->extra[f->insns[jump].c + i];
    copy.debug_values_make(from);
    vir::Insn in = f->insns[from];
    const uint32_t count = f->extra[in.c];
    list[0] = count;
    for (uint32_t i = 0; i < count; i++)
        list[i + 1] = copy.of(f->extra[in.c + 1 + i]);
    in.c = vir::extra_add(f, list.data(), count + 1);
    ed.insert(in, from);
}

/* one round: a block made a return here still has its old names, so a jump to it waits for the next */
bool returns_copy(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t blocks = f->block_count;
    bool found = false;

    for (uint32_t b = 0; b < blocks && !found; b++)
        found = only_returns(f, b);
    if (!found)
        return false;

    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t jump = vir::block_terminator(f, b);

        if (!jump || f->insns[jump].op != vir::Op::Br)
            continue;
        const uint32_t to = f->insns[jump].a;
        if (f->blocks[to].first >= ed.old_insn_count || !only_returns(f, to) ||
            f->extra[f->insns[f->blocks[to].first +
                              f->blocks[to].parameter_count]
                         .c] >= vir::BLOCK_COPY_MAX)
            continue;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < jump; v++)
            ed.copy(v);
        return_make(ed, jump, to);
    }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool early_returns_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    while (returns_copy(f, ctx))
        changed = true;
    return changed;
}

} // namespace vir
