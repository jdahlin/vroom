/* Reading the generated instruction forms (arch/a64/isa.h): the form of an
 * op that a base word belongs to, and where an operand goes in it. */
#pragma once

#include "arch/a64/isa.h"

/* the form of `op` whose fixed bits `word` has, the most specific one;
 * nullptr when there is none */
inline const a64_form *a64_find_form(a64_op op, uint32_t word)
{
    const a64_form *best = nullptr;
    size_t index = static_cast<size_t>(op);
    for (size_t i = a64_form_first[index]; i < a64_form_first[index + 1]; ++i) {
        const a64_form &f = a64_forms[i];
        if ((word & f.mask) != f.value)
            continue;
        if (!best ||
            __builtin_popcount(f.mask) > __builtin_popcount(best->mask))
            best = &f;
    }
    return best;
}

/* the bits of `value` that operand `which` supplies, in place (0 when the form
 * has no such operand) */
constexpr uint32_t a64_put(const a64_form &form, a64_operand which,
                           uint32_t value)
{
    uint32_t word = 0;
    for (uint32_t i = 0; i < form.field_count; ++i) {
        const a64_field &f = a64_fields[form.first_field + i];
        if (f.operand != which)
            continue;
        uint32_t bits = (value >> f.shift) & ((1u << f.width) - 1);
        word |= bits << f.lsb;
    }
    return word;
}
