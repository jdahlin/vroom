/*
 * object-elements.cpp: see object-elements.h.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

void ObjectElements::walk(Type type, uint32_t &next)
{
    if (auto array = type.as_array()) {
        for (uint64_t i = 0; i < array->bound(); i++)
            element(array->element(), next, none_value);
        return;
    }
    if (auto vector = type.as_vector()) {
        for (uint32_t i = 0; i < vector->lanes(); i++)
            element(vector->element(), next, none_value);
        return;
    }
    if (auto complex = type.as_complex()) {
        element(complex->part(), next, none_value);
        element(complex->part(), next, none_value);
        return;
    }
    Class c = *type.as_class();
    Optional<uint64_t> active;
    if (c.key() == ClassKey::Union)
        active = values.argument(next++).kept();
    for (BaseClass base : c.bases())
        element(Type::of_class(base.base), next, none_value, true);
    uint64_t position = 0;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        position++;
        if (!active)
            element(member->type(), next, none_value);
        else if (*active == position)
            element(member->type(), next, member->name());
    }
}

void ObjectElements::element(Type type, uint32_t &next,
                             Optional<Name> designated, bool base)
{
    uint32_t first = next;
    bool zero = is_zero(type, next);
    elements.append({.type = type,
                     .first = first,
                     .zero = zero,
                     .base = base,
                     .designated = designated});
}

bool ObjectElements::is_zero(Type type, uint32_t &next)
{
    if (!is_object_value(type) && !type.as_array())
        return values.argument_value(next++) == ConstantValue{};
    bool zero = true;
    if (auto c = type.as_class(); c && c->key() == ClassKey::Union)
        zero = values.argument(next).kept() == 1;
    OwnedArray<ObjectElement> inner;
    ObjectElements(values, inner).walk(type, next);
    for (const ObjectElement &e : inner)
        zero = zero && e.zero;
    return zero;
}

} // namespace cplusplus::sema2

} // extern "C++"
