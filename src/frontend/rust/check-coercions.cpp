/*
 * check-coercions.cpp: what CoerceUnsized and DispatchFromDyn may be
 * implemented for.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* the same with what is not known the same (types that have it are not kept
   once) */
static bool are_alike(Type *a, Type *b)
{
    a = TypeTable::known(a);
    b = TypeTable::known(b);
    if (a == b)
        return true;
    if (!a->has_unknown || !b->has_unknown || a->kind != b->kind ||
        a->adt != b->adt || a->is_mutable != b->is_mutable ||
        a->function != b->function || a->trait != b->trait ||
        a->length != b->length || a->arguments.count != b->arguments.count ||
        a->is(Type::Kind::Unknown))
        return false;
    if (a->element && (!b->element || !are_alike(a->element, b->element)))
        return false;
    for (uint32_t i = 0; i < a->arguments.count; i++)
        if (!are_alike(a->arguments[i], b->arguments[i]))
            return false;
    return true;
}

/* the source is `self`, and the trait's argument what it becomes */
bool Checker::check_coercion(const Impl &i, Type *self, const TraitRef &from)
{
    const bool is_dispatch = i.trait == program.lang_trait("dispatch_from_dyn");
    if ((!is_dispatch && i.trait != program.coerce_trait) ||
        i.module->in_core || from.arguments.count < 2)
        return true;
    const char *name = "CoerceUnsized";
    if (is_dispatch)
        name = "DispatchFromDyn";
    Type *to = TypeTable::known(from.arguments[1]);
    if (self->is(Type::Kind::Reference) || self->is(Type::Kind::Pointer))
        return true;
    if (!self->is(Type::Kind::Adt) || !to->is(Type::Kind::Adt) ||
        self->adt->is_enum || self->adt->is_union || self->adt != to->adt) {
        unit.error(i.at, "E0377",
                   "the trait `%s` may only be implemented for a coercion "
                   "between structures",
                   name);
        return false;
    }
    const Adt &a = *self->adt;
    if (is_dispatch && (a.representation.is_c || a.representation.packed)) {
        unit.error(i.at, "E0378",
                   "structs implementing `DispatchFromDyn` may not have "
                   "`#[repr(packed)]` or `#[repr(C)]`");
        return false;
    }
    uint32_t changed = 0;
    for (const Variant &v : a.variants)
        for (uint32_t n = 0; n < v.fields.count; n++) {
            Type *own = program.field_type(self, v, n);
            Type *other = program.field_type(to, v, n);
            if (own->is(Type::Kind::Adt) &&
                (own->adt->is_phantom || program.is_lang(*own, "phantom_data")))
                continue;
            if (!are_alike(own, other)) {
                changed++;
                continue;
            }
            if (!is_dispatch)
                continue;
            if (!own->has_unknown) {
                const Layout layout = program.layout_of(own);
                if (!layout.size && layout.align <= 1)
                    continue;
            }
            unit.error(i.at, "E0378",
                       "the trait `DispatchFromDyn` may only be implemented "
                       "for structs containing the field being coerced, ZST "
                       "fields with 1 byte alignment that don't mention "
                       "type/const generics, and nothing else");
            return false;
        }
    if (!changed)
        unit.error(i.at, "E0374",
                   "implementing `%s` requires a field to be coerced", name);
    else if (changed > 1)
        unit.error(i.at, "E0375",
                   "implementing `%s` does not allow multiple fields to be "
                   "coerced",
                   name);
    return changed == 1;
}

} // namespace rust

} // extern "C++"
