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
    /* a chain is as long as the replacements made into one another, at most one link per
       value; a longer walk is a cycle, a pass's bug */
    for (uint32_t step = 0; map[v] != v; step++) {
        if (step > f->insn_count)
            VBUG("vir::Editor::resolve: a cycle of replacements");
        v = map[v];
    }
    return v;
}

/* a failure leaves f partly rebuilt: the build fails the function (the adapter
   reads vir::is_failed), so no later pass or lowering sees it */
bool Editor::finish()
{
    if (failed) {
        vir::context_get()->fail = true;
        return false;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];

        for (uint32_t i = kb->first; i < kb->first + kb->insn_count; i++) {
            vir::OperandIterator it;
            uint32_t *p;

            if (f->insns[i].op == vir::Op::Nop)
                continue;
            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count)
                    *p = resolve(*p);
        }
    }
    vir::analyses_invalidate(f);
    if (!vir::canon(f)) {
        vir::context_get()->fail = true;
        return false;
    }
    return true;
}

} // namespace vir
