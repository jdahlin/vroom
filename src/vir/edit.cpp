/*
 * The editing layer (include/vir/edit.h): rebuilt blocks appended at the end of the instruction
 * array, a replacement map, then vir::canon.
 */
#include "vir-internal.h"
#include "vir/edit.h"

namespace vir
{

constexpr auto EDIT_NO_LOCATION = 0xffffffffu;

Editor::Editor(vir::Function *function)
    : f(function), map(vir::context_get()->auxiliary)
{
    for (uint32_t v = 0; v < f->insn_count; v++)
        map[v] = v;
}

void Editor::block_restart(uint32_t b)
{
    f->blocks[b].first = f->insn_count;
    f->blocks[b].insn_count = 0;
    f->blocks[b].parameter_count = 0;
    open = b;
}

uint32_t Editor::block_add(uint16_t fl)
{
    uint32_t b = vir::block_add(f, fl);

    if (b == VIR_BLOCK_NONE) {
        failed = true;
        return b;
    }
    open = b;
    return b;
}

/* the source location of value v (the run that holds it) */
uint32_t Editor::location_of(uint32_t v) const
{
    uint32_t lo = 0, hi = f->location_count;

    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;

        if (f->locations[m].first <= v) {
            lo = m + 1;
        } else {
            hi = m;
        }
    }
    if (!lo)
        return EDIT_NO_LOCATION;
    return f->locations[lo - 1].SourceLocation;
}

uint32_t Editor::append(vir::Insn y, uint32_t location)
{
    vir::Block *k;
    uint32_t v = f->insn_count;

    if (open == VIR_BLOCK_NONE || v >= VIR_MAX_INS) {
        failed = true;
        return 0;
    }
    k = &f->blocks[open];
    if (y.op == vir::Op::Bparam && k->parameter_count == VIR_MAX_BPARAM) {
        failed = true;
        return 0;
    }
    f->insns[v] = y;
    map[v] = v;
    f->insn_count = v + 1;
    if (y.op == vir::Op::Bparam && k->parameter_count == k->insn_count)
        k->parameter_count++;
    k->insn_count++;
    if (location != EDIT_NO_LOCATION &&
        (!f->location_count ||
         f->locations[f->location_count - 1].SourceLocation != location)) {
        if (f->location_count >= VIR_MAX_LOC) {
            failed = true;
            return v;
        }
        f->locations[f->location_count].first = v;
        f->locations[f->location_count].SourceLocation = location;
        f->location_count++;
    }
    changes++;
    return v;
}

uint32_t Editor::copy(uint32_t old)
{
    uint32_t v = append(f->insns[old], location_of(old));

    if (v)
        map[old] = v;
    return v;
}

uint32_t Editor::insert(vir::Insn y, uint32_t at)
{
    return append(y, location_of(at));
}

void Editor::replace(uint32_t old, uint32_t v)
{
    map[old] = v;
    changes++;
}

uint32_t Editor::resolve(uint32_t v) const
{
    /* a chain is as long as the replacements made into one another, so it is followed to its
       end; a cycle is a pass's bug, which the bound stops */
    for (uint32_t step = 0; step < f->insn_count && map[v] != v; step++)
        v = map[v];
    return v;
}

/* a failure leaves f partly rebuilt: the build fails the function (the adapter
   reads vir::is_failed), so no later pass or lowering sees it */
bool Editor::finish()
{
    /* only the blocks the entry reaches are renamed: one the edit cut off may branch to a
       block whose parameters changed, and its argument list is then not as long as they are */
    /* a switch's targets are read at its scrutinee's type: a scrutinee the pass replaced (and
       made a nop) would hide them from the CFG, so it is renamed before the CFG is built */
    for (uint32_t i = 0; !failed && i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Switch && f->insns[i].a < f->insn_count)
            f->insns[i].a = resolve(f->insns[i].a);
    vir::analyses_invalidate(f);
    if (failed || !vir::dominators_build(f)) {
        vir::context_get()->fail = true;
        return false;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];

        if (kb->immediate_dominator == VIR_BLOCK_NONE)
            continue;

        for (uint32_t i = kb->first; i < kb->first + kb->insn_count; i++) {
            vir::OperandIterator it;
            uint32_t *p;

            if (f->insns[i].op == vir::Op::Nop)
                continue;
            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count) {
                    /* no replacement comes after this: the entry takes the chain's end, so
                       that a long chain is walked once */
                    uint32_t end = resolve(*p);

                    map[*p] = end;
                    *p = end;
                }
        }
    }
    /* the renaming changed operands only: the dominators built above still hold, and their
       reverse postorder is still in the scratch canon orders the blocks by */
    if (!vir::canon_dominated(f)) {
        vir::context_get()->fail = true;
        return false;
    }
    return true;
}

} // namespace vir
