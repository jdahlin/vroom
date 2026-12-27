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
    : f(function), map(vir::context_get()->auxiliary),
      old_insn_count(function->insn_count),
      old_debug_value_count(function->debug_value_count)
{
    for (uint32_t v = 0; v < f->insn_count; v++)
        map[v] = v;
    if (f->debug_value_count) {
        vir::Context *c = vir::context_get();

        memset(c->debug_anchor, 0xff, static_cast<size_t>(f->insn_count) * 4);
        memset(c->debug_restart, 0,
               static_cast<size_t>(f->debug_value_count) * 12);
    }
}

uint32_t Editor::debug_value_from(uint32_t v) const
{
    uint32_t low = 0, high = old_debug_value_count;

    while (low < high) {
        const uint32_t middle = (low + high) / 2;

        if (f->debug_values[middle].before < v)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

/* the terminators x and y go to the same blocks, in the same order */
static bool same_edges(const vir::Insn &x, const vir::Insn &y)
{
    if (x.op != y.op)
        return false;
    switch (x.op) {
    case vir::Op::Ret:
    case vir::Op::Trap:
    case vir::Op::Resume:
        return true;
    case vir::Op::Br:
        return x.a == y.a;
    case vir::Op::Brif:
        return x.b == y.b && x.c == y.c;
    case vir::Op::Switch:
    case vir::Op::Ibr:
    case vir::Op::Asmgoto:
    case vir::Op::Invoke: /* (a list of targets: the same one) */
        return x.b == y.b && x.c == y.c;
    default:
        return false;
    }
}

void Editor::block_restart(uint32_t b)
{
    if (old_terminator)
        edges_changed = true; /* (the block before it was left without one) */
    old_terminator = vir::block_terminator(f, b);
    if (!old_terminator)
        edges_changed = true;
    /* (D5a: the debug values in the old range remember it and the block, for finish) */
    if (f->debug_value_count) {
        vir::Context *c = vir::context_get();
        uint32_t end = f->blocks[b].first + f->blocks[b].insn_count;

        for (uint32_t i = debug_value_from(f->blocks[b].first);
             i < old_debug_value_count && f->debug_values[i].before < end;
             i++) {
            c->debug_restart[3 * i] = f->blocks[b].first;
            c->debug_restart[3 * i + 1] = end;
            c->debug_restart[3 * i + 2] = b;
        }
    }
    f->blocks[b].first = f->insn_count;
    f->blocks[b].insn_count = 0;
    f->blocks[b].parameter_count = 0;
    open = b;
}

uint32_t Editor::block_add(uint16_t fl)
{
    edges_changed = true;
    old_terminator = 0;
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
    return f->locations[lo - 1].source_location;
}

uint32_t Editor::append(vir::Insn y, uint32_t location)
{
    vir::Block *k = nullptr;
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
    if (old_terminator && vir::opcode_is_terminator(y.op)) {
        if (!same_edges(f->insns[old_terminator], y))
            edges_changed = true;
        old_terminator = 0;
    }
    f->insns[v] = y;
    map[v] = v;
    f->insn_count = v + 1;
    if (y.op == vir::Op::Bparam && k->parameter_count == k->insn_count)
        k->parameter_count++;
    k->insn_count++;
    if (location != EDIT_NO_LOCATION &&
        (!f->location_count ||
         f->locations[f->location_count - 1].source_location != location)) {
        if (f->location_count >= VIR_MAX_LOC) {
            failed = true;
            return v;
        }
        f->locations[f->location_count].first = v;
        f->locations[f->location_count].source_location = location;
        f->location_count++;
    }
    changes++;
    return v;
}

uint32_t Editor::copy(uint32_t old)
{
    uint32_t v = append(f->insns[old], location_of(old));

    if (v) {
        map[old] = v;
        if (f->debug_value_count && old < old_insn_count)
            vir::context_get()->debug_anchor[old] = v;
    }
    return v;
}

/* the address k bytes past base, made at the end of the open block */
uint32_t address_past(vir::Editor &ed, uint32_t base, int64_t k, uint32_t at)
{
    const vir::Insn x = ed.f->insns[base];

    if (!k)
        return base;
    if (x.op == vir::Op::Slotaddr) {
        uint64_t offset =
            (static_cast<uint64_t>(x.c) << 32 | x.b) + static_cast<uint64_t>(k);
        return ed.insert(vir::Insn{.op = vir::Op::Slotaddr,
                                   .type = vir::Type::Ptr,
                                   .a = x.a,
                                   .b = static_cast<uint32_t>(offset),
                                   .c = static_cast<uint32_t>(offset >> 32)},
                         at);
    }
    uint32_t displacement = ed.insert(
        vir::Insn{.op = vir::Op::Iconst,
                  .type = vir::Type::I64,
                  .b = static_cast<uint32_t>(k),
                  .c = static_cast<uint32_t>(static_cast<uint64_t>(k) >> 32)},
        at);
    return ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                               .type = vir::Type::Ptr,
                               .a = base,
                               .b = displacement},
                     at);
}

uint32_t Editor::insert(vir::Insn y, uint32_t at)
{
    return append(y, location_of(at));
}

void Editor::debug_value_add(uint32_t variable, uint32_t v)
{
    vir::debug_value_add(f, variable,
                         v); /* (before f->insn_count: the next one appended) */
}

void Editor::debug_values_none(uint32_t b, bool speculated)
{
    if (b >= f->block_count ||
        f->blocks[b].first + f->blocks[b].insn_count > old_insn_count)
        return; /* (a block the edit made or rebuilt: its records are not b's) */
    const vir::Block &k = f->blocks[b];

    for (uint32_t i = 0; i < old_debug_value_count; i++) {
        vir::DebugValue &d = f->debug_values[i];

        if (d.before < k.first || d.before >= k.first + k.insn_count)
            continue;
        vir::debug_value_add(f, d.variable, 0);
        if (speculated) {
            d.value = 0;
            d.constant = vir::Insn{};
        }
    }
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

/* the dominators f has are those of the edited function, and its blocks are in an order that
   canon keeps (else it needs the reverse postorder that dominators_build leaves) */
bool Editor::dominators_kept() const
{
    if (edges_changed || old_terminator || !(f->valid & vir::VirValidDom))
        return false;
    for (uint32_t b = 1; b < f->block_count; b++)
        if (f->blocks[b].immediate_dominator != VIR_BLOCK_NONE &&
            f->blocks[b].immediate_dominator > b)
            return false;
    return true;
}

/* a failure leaves f partly rebuilt: the build fails the function (the adapter
   reads vir::is_failed), so no later pass or lowering sees it */
bool Editor::finish()
{
    /* (a limit of the function's, reached past the editor: extra_add) */
    failed = failed || vir::is_failed();
    /* only the blocks the entry reaches are renamed: one the edit cut off may branch to a
       block whose parameters changed, and its argument list is then not as long as they are */
    /* a switch's targets are read at its scrutinee's type: a scrutinee the pass replaced (and
       made a nop) would hide them from the CFG, so it is renamed before the CFG is built */
    for (uint32_t i = 0; !failed && i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Switch && f->insns[i].a < f->insn_count)
            f->insns[i].a = resolve(f->insns[i].a);
    bool kept = !failed && dominators_kept();

    if (kept && vir::context_get()->check_analyses)
        if (const char *stale = vir::analyses_stale(f, f->valid)) {
            vir::context_get()->stale_analysis = stale;
            kept = false;
        }
    if (!kept)
        vir::analyses_invalidate(f);
    if (failed || (!kept && !vir::dominators_build(f))) {
        vir::context_get()->fail = true;
        return false;
    }
    /* every entry takes its chain's end, so that canon renames an operand with one read; from
       the last value down, as a replacement is mostly a later value, whose entry is then final */
    for (uint32_t v = f->insn_count; v-- > 0;)
        map[v] = resolve(map[v]);
    debug_values_move();
    /* canon renames the operands through the map as it renumbers them: the dominators still
       hold, and the reverse postorder of those built above is still in the scratch canon orders
       the blocks by (kept ones need none) */
    if (!vir::canon_dominated(f, map)) {
        vir::context_get()->fail = true;
        return false;
    }
    return true;
}

/* the operands of the blocks renamed through the map and nothing more: f stays as the edit left
   it (dead ranges, constants made inside blocks), for a later Editor over it or vir::canon.
   Debug values move and are renamed with them: with -g and without, the next reader sees the
   same function.  No block may be one the edit cut off (its branches would not match the
   parameters of the blocks it renamed) */
bool Editor::rename()
{
    failed = failed || vir::is_failed();
    for (uint32_t i = 0; !failed && i < f->insn_count; i++)
        if (f->insns[i].op == vir::Op::Switch && f->insns[i].a < f->insn_count)
            f->insns[i].a = resolve(f->insns[i].a);
    vir::analyses_invalidate(f);
    if (failed) {
        vir::context_get()->fail = true;
        return false;
    }
    for (uint32_t v = f->insn_count; v-- > 0;)
        map[v] = resolve(map[v]);
    for (const vir::Block &block : f->blocks_range())
        for (uint32_t q = block.first; q < block.first + block.insn_count;
             q++) {
            vir::Insn &y = f->insns[q];
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            if (y.op == vir::Op::Nop || vir::opcode_is_constant(y.op))
                continue;
            vir::operand_iterator_init(&it, f, &y, false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count)
                    *p = map[*p];
        }
    debug_values_move();
    for (vir::DebugValue &d :
         common::vspan(f->debug_values, f->debug_value_count))
        d.value = map[d.value];
    return true;
}

/* D5a: a debug value in a restarted block goes before the copy of its instruction in that block.
   One whose instruction was dropped, or copied to another block (hoisted, cloned), goes right
   after the copy of the last instruction before it in the old range that was copied there, else
   before the copy of the next one, else before the block's terminator: the variable still takes
   its value where the source says, never earlier.  One in a block not rebuilt stays, and a copy
   of its instruction elsewhere gets a copy of it.  Its value is canon's or rename's to rename (through the map). */
void Editor::debug_values_move()
{
    if (!f->debug_value_count)
        return;
    vir::Context *c = vir::context_get();
    const uint32_t *anchor = c->debug_anchor;

    for (uint32_t i = 0; i < old_debug_value_count; i++) {
        vir::DebugValue &d = f->debug_values[i];
        const uint32_t *restart = &c->debug_restart[3 * i];
        uint32_t q = d.before, start = restart[0], end = restart[1];

        if (!end) {
            /* (a copy elsewhere carries a copy: cloned code assigns the variable too, and the
               original's block may go) */
            if (q < old_insn_count && anchor[q] != VIR_BLOCK_NONE) {
                vir::DebugValue copy = d;

                copy.before = anchor[q];
                vir::debug_value_push(f, copy);
            }
            continue;
        }
        const vir::Block &k = f->blocks[restart[2]];
        uint32_t k_end = k.first + k.insn_count;
        auto here = [&](uint32_t x) {
            return anchor[x] != VIR_BLOCK_NONE && anchor[x] >= k.first &&
                   anchor[x] < k_end;
        };

        if (here(q)) {
            d.before = anchor[q];
            continue;
        }
        uint32_t back = q;

        while (back > start && !here(back - 1))
            back--;
        if (back > start && anchor[back - 1] + 1 < k_end) {
            d.before = anchor[back - 1] + 1;
            continue;
        }
        while (q < end && !here(q))
            q++;
        if (q < end) {
            d.before = anchor[q];
        } else {
            d.before = k_end - 1;
        }
    }
    vir::debug_values_sort(f);
}

} // namespace vir
