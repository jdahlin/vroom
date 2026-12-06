/*
 * known-values.c: the walker's slots for constant array elements: `a[K]` of a local integer array
 * used only with constant indices (codegen_array_element_slot).
 *
 * The walker tracks the value of such an element as it does a variable, so reads after a store fold.
 * codegen_array_element_slot maps (array, index) to a numbered slot (CODEGEN_KNOWN_VALUE_MAX of them per function), creating it on request,
 * and refuses every array whose address escapes (CODEGEN_SYMBOL_ARRAY_ESCAPES), that has cleanup, volatile or atomic
 * elements, VLAs and wide types, and any index out of range.  The slots are valid only in straight-line
 * code: a label or loop header clears them (walk_label_place), so nothing is guessed across a join.
 */
#include "codegen-internal.h"
#include "common/span.h"

/* the kv slot of a[CONST] (create: allocate one), or -1 */
VPRIV int codegen_array_element_slot(CodegenContext *e, uint32_t n, bool create)
{
    cc::Context *c = e->compile_context;
    uint32_t s, idx;
    const cc::Sym *y;
    const cc::Ctype *at;
    cc::AstQualifiedType et;

    if (!codegen_expression_is_constant_index(c, n))
        return -1;
    s = N(N(N(n)->a)->a)->a, y = &c->syms[s];
    if (!codegen_symbol_is_local_variable(c, s) ||
        y->sc == cc::AstStorageStatic ||
        (e->unit->symbol_flags[s] & CodegenSymbolArrayEscapes) ||
        codegen_symbol_attributes(c, s)->cleanup)
        return -1;
    at = T(c, y->ty), et = at->base;
    if (at->kind != cc::AstTypeArray ||
        (at->flags & (cc::AstTypeFlagVla | cc::AstTypeFlagIncomplete)) ||
        !codegen_type_is_integer(c, et) || codegen_type_is_wide(c, et) ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(et) & cc::AstQualifierVolatile) ||
        (T(c, et)->flags & cc::AstTypeFlagAtomic) ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) & cc::AstQualifierVolatile))
        return -1;
    idx = codegen_expression_constant_index(c, n);
    if (idx >= at->n)
        return -1;
    for (const auto &array_element :
         common::vspan(e->array_elements, e->array_element_count))
        if (array_element.symbol == s && array_element.index == idx)
            return array_element.known_value_index;
    if (!create || e->known_value_count == CODEGEN_KNOWN_VALUE_MAX ||
        e->array_element_count == CODEGEN_KNOWN_VALUE_MAX)
        return -1;
    e->array_elements[e->array_element_count].symbol = s,
    e->array_elements[e->array_element_count].index = idx,
    e->array_elements[e->array_element_count].known_value_index =
        e->known_value_count;
    e->array_element_count++;
    e->known_values_valid &=
        static_cast<uint16_t>(~(1u << e->known_value_count));
    return e->known_value_count++;
}
