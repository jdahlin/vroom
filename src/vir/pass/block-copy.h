/*
 * A block's instructions made once more by a pass that duplicates it: which value of the copy
 * stands for which of the block, and the variables' values with them.
 */
#ifndef VCC_VIR_PASS_BLOCK_COPY_H
#define VCC_VIR_PASS_BLOCK_COPY_H

#include <array>
#include "../vir-internal.h"
#include "vir/edit.h"

namespace vir
{

constexpr uint32_t BLOCK_COPY_MAX = 32;

struct BlockCopy {
    vir::Editor *ed;
    const vir::Block
        old; /* the block as it was: at most BLOCK_COPY_MAX instructions */
    std::array<uint32_t, BLOCK_COPY_MAX> value = {}; /* by their place in it */

    bool holds(uint32_t v) const
    {
        return v >= old.first && v < old.first + old.insn_count;
    }

    uint32_t of(uint32_t v) const
    {
        if (holds(v))
            return value[v - old.first];
        return v;
    }

    /* instruction v with the copy's operands */
    vir::Insn renamed(uint32_t v) const
    {
        vir::Insn in = ed->f->insns[v];

        vir::OperandIterator it = vir::operand_iterator(ed->f, &in, false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = of(*o);
        return in;
    }

    /* the block's debug values in front of v, for the instruction made next */
    void debug_values_make(uint32_t v) const
    {
        const vir::Function *f = ed->f;

        for (uint32_t i = ed->debug_value_from(v);
             i < ed->old_debug_value_count && f->debug_values[i].before == v;
             i++)
            debug_value_make(f->debug_values[i], of(f->debug_values[i].value));
    }

    /* the block's instructions from `from` on but its last, which the caller makes, in the open block */
    void body_make(uint32_t from)
    {
        const uint32_t last = old.first + old.insn_count - 1;

        for (uint32_t v = from; v < last; v++) {
            debug_values_make(v);
            value[v - old.first] = ed->insert(renamed(v), v);
        }
        debug_values_make(last);
    }

    void debug_value_make(vir::DebugValue d, uint32_t v) const
    {
        vir::Function *f = ed->f;

        if (d.value) {
            ed->debug_value_add(d.variable, v);
        } else {
            d.before = f->insn_count;
            vir::debug_value_push(f, d);
        }
    }
};

} // namespace vir
#endif
