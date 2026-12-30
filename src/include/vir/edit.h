/*
 * VIR's editing layer (doc/PLAN-vir-passes.md P3):
 * what a pass that inserts instructions or changes blocks and edges uses, on a canonical function.
 *
 * vir::canon rebuilds a function from its block ranges wherever they lie in the instruction array:
 * it drops nops and unreachable blocks, moves constants made inside a block to the constant
 * region (merging duplicates), orders blocks and renumbers every operand.  So an edit only
 * appends:
 *
 *   - a block is rebuilt by giving it a new, empty range at the end of the array and appending
 *     to it: copies of existing instructions (a copy gets a new index; the replacement map
 *     sends the old index to it) and new instructions (constants too: canon moves them);
 *   - a new block is a new range at the end;
 *   - a value is replaced by another (the map again);
 *   - a block is removed by no longer branching to it.
 *
 * The old ranges stay where they were, unreferenced.  Operands of new and copied instructions
 * may name any value, old or new; editor_finish renames every operand of every block through the
 * map (followed to its end) and runs vir::canon.  Source locations: a
 * copy keeps its original's, a new instruction takes the one of the instruction it names.
 * Debug values (PLAN-debuginfo D5a) go with their instruction's copy; one whose instruction was
 * dropped goes before the next one copied from its block, and a replaced value is renamed.
 *
 * Analyses: finish keeps the dominators when no edge changed.  It sees
 * the edges of the blocks the edit adds and rebuilds; a pass that writes the targets of a branch
 * in place calls vir::analyses_invalidate, as anything else that changes an edge does.
 * That includes the target list of a switch, invoke, asm goto or indirect branch: finish
 * compares where the list is, not what is in it, and a release build does not notice.
 * -fvir-passes=verify compares what is kept with a fresh computation.
 *
 * Scratch: the map is the context's auxiliary array (a uint32_t per value); f->scratch, the
 * blocks' scratch and the analyses are the pass's until editor_finish, which uses them all.
 * Only one block is appended to at a time: the last one begun.
 */
#ifndef VCC_VIR_EDIT_H
#define VCC_VIR_EDIT_H

#include "vir/vir.h"

namespace vir
{

/* Editor::location_of: the function has none for the value */
inline constexpr uint32_t EDIT_NO_LOCATION = UINT32_MAX;

class Editor
{
  public:
    vir::Function *f;
    uint32_t *map; /* value -> the value that replaces it (itself if none) */
    uint32_t open = vir::BLOCK_NONE; /* the block being appended to, if any */
    uint32_t changes = 0; /* instructions copied, inserted or replaced */
    /* a limit was reached: editor_finish leaves f as canon cannot run */
    bool failed = false;
    /* the instructions and debug values before the edit (D5a: what the anchor maps cover) */
    uint32_t old_insn_count, old_debug_value_count;

    explicit Editor(vir::Function *function);

    /* block b's instructions start again, empty, at the end of the array */
    void block_restart(uint32_t b);
    /* a new empty block (flags fl), appended to from now on; its id */
    uint32_t block_add(uint16_t fl);
    /* a copy of instruction old at the end of the open block; old's uses then read the copy */
    uint32_t copy(uint32_t old);
    /* a new instruction at the end of the open block, at the source location of value at */
    uint32_t insert(vir::Insn y, uint32_t at);
    /* ... at a source location of its own (location_of's, or a new one) */
    uint32_t append(vir::Insn y, uint32_t location);
    /* the source location of value v */
    uint32_t location_of(uint32_t v) const;
    /* every use of old reads v instead */
    void replace(uint32_t old, uint32_t v);
    /* D5b: variable takes value v (0: none) from the next instruction of the open block on */
    void debug_value_add(uint32_t variable, uint32_t v);
    /* the first of the old debug values that is before v or an instruction behind it (they are
       sorted): old_debug_value_count when there is none */
    uint32_t debug_value_from(uint32_t v) const;
    /* D5b: each variable that block b (as it was) gives a value has none from the next
       instruction of the open block on: b's code was speculated or bypassed there.  speculated:
       b's own records become none too (copies of its instructions then carry none, not a value
       taken on the other path) */
    void debug_values_none(uint32_t b, bool speculated);
    /* v through the map */
    uint32_t resolve(uint32_t v) const;
    /* the operands renamed, then vir::canon; false if a limit stopped it (f is then not canonical) */
    bool finish();
    /* only the renaming of finish: f is left as the edit made it, not canonical; the next
       Editor (a block rebuilt again) or vir::canon takes it from there */
    bool rename();

  private:
    void debug_values_move();
    bool dominators_kept() const;

    /* the terminator that the open block had before it was restarted, until it gets one again
       (0: none awaited) */
    uint32_t old_terminator = 0;
    /* a rebuilt block goes elsewhere than it did */
    bool edges_changed = false;
};

/* the address k bytes past base, made at the end of ed's open block at the source location of
   value at: a slot's as a slotaddr, else a ptradd */
uint32_t address_past(vir::Editor &ed, uint32_t base, int64_t k, uint32_t at);

} // namespace vir
#endif
