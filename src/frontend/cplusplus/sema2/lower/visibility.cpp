/*
 * visibility.cpp: [impl.clang] symbol visibility, see visibility.h.
 * Ported from emit/symbol-visibility.cpp.
 */
#include "visibility.h"
#include "../model/enumeration.h"
#include "../model/scope.h"
#include "../model/template.h"
#include "../model/variable.h"

namespace cplusplus::sema2
{

static uint32_t rank(SymbolVisibility v)
{
    if (v == SymbolVisibility::Hidden)
        return 2;
    if (v == SymbolVisibility::Protected)
        return 1;
    return 0;
}

static SymbolVisibility more_restrictive(SymbolVisibility a, SymbolVisibility b)
{
    if (rank(b) > rank(a))
        return b;
    return a;
}

/* what a declaration asks; a class template specialization's class, else
   the class its definition is instantiated from, else its template's */
static SymbolAttributes asked_of(Declaration entity)
{
    SymbolAttributes asked;
    auto c = entity.as_class();
    if (!c)
        return entity.symbol_attributes();
    if (auto made = c->specialization())
        if (auto pattern = made->of().pattern())
            asked = pattern->symbol_attributes();
    if (auto pattern = c->instantiation_pattern())
        asked.merge(pattern->symbol_attributes());
    asked.merge(entity.symbol_attributes());
    return asked;
}

/* the attribute of the innermost entity around that has one (a namespace
   alone without `classes`) */
SymbolVisibility SymbolVisibilities::attributed(Optional<Declaration> around,
                                                bool classes) const
{
    for (; around; around = around->scope().owner()) {
        if (!classes && around->as_class())
            continue;
        if (auto v = asked_of(*around).visibility;
            v != SymbolVisibility::Unsaid)
            return v;
    }
    return SymbolVisibility::Unsaid;
}

/* `found` or, when more restrictive, the visibility of a type that is a
   template argument of `entity` or of what is around it */
SymbolVisibility SymbolVisibilities::narrowed(SymbolVisibility found,
                                              Declaration entity,
                                              uint32_t depth) const
{
    for (Optional<Declaration> each = entity; each;
         each = each->scope().owner())
        found = more_restrictive(found, arguments_visibility(*each, depth));
    return found;
}

SymbolVisibility SymbolVisibilities::type_visibility(Type type,
                                                     uint32_t depth) const
{
    /* (a bound on the types inside template arguments of types) */
    if (depth > 8)
        return SymbolVisibility::Default;
    if (auto array = type.as_array())
        return type_visibility(array->element(), depth + 1);
    if (auto pointer = type.as_pointer())
        return type_visibility(pointer->pointee(), depth + 1);
    if (auto reference = type.as_reference())
        return type_visibility(reference->referred(), depth + 1);
    if (auto member = type.as_member_pointer())
        return more_restrictive(
            type_visibility(member->member_type(), depth + 1),
            type_visibility(member->class_type(), depth + 1));
    Optional<Declaration> named;
    if (auto c = type.as_class())
        named = *c;
    if (auto e = type.as_enumeration())
        named = *e;
    if (!named)
        return SymbolVisibility::Default;
    SymbolVisibility found = attributed(named, true);
    /* (type_visibility: of a type or, libc++'s namespace std, of all the
       types in a namespace) */
    for (Optional<Declaration> each = named;
         each && found == SymbolVisibility::Unsaid;
         each = each->scope().owner())
        found = asked_of(*each).type_visibility;
    if (found == SymbolVisibility::Unsaid)
        found = otherwise;
    return narrowed(found, *named, depth + 1);
}

/* an explicitly instantiated or specialized class with a visibility takes
   none from its template arguments (libc++'s extern template class
   _LIBCPP_EXTERN_TEMPLATE_TYPE_VIS basic_filebuf<char>) */
SymbolVisibility SymbolVisibilities::arguments_visibility(Declaration entity,
                                                          uint32_t depth) const
{
    Optional<Specialization> made;
    if (auto c = entity.as_class()) {
        made = c->specialization();
        if (c->explicitly() != Explicitly::No) {
            SymbolAttributes asked = asked_of(entity);
            if (asked.visibility != SymbolVisibility::Unsaid ||
                asked.type_visibility != SymbolVisibility::Unsaid)
                return SymbolVisibility::Default;
        }
    }
    if (auto f = entity.as_function())
        made = f->specialization();
    if (auto v = entity.as_variable())
        made = v->specialization();
    SymbolVisibility found = SymbolVisibility::Default;
    if (!made)
        return found;
    for (uint32_t i = 0; i < made->argument_count(); i++)
        if (made->argument(i).kind == TemplateArgumentKind::Type)
            found = more_restrictive(
                found, type_visibility(made->argument_type(i), depth));
    return found;
}

SymbolVisibility
SymbolVisibilities::of_entity(Declaration entity,
                              const SymbolAttributes &asked) const
{
    if (asked.visibility != SymbolVisibility::Unsaid)
        return asked.visibility;
    auto around = entity.scope().owner();
    auto f = entity.as_function();
    bool member = around && around->as_class();
    /* a member of an explicitly instantiated class with a visibility keeps
       it, inline or not (not a member template's specialization, which is
       not the class's to instantiate, [temp.explicit]/10) */
    bool by_class =
        member && !(f && f->specialization()) &&
        around->as_class()->explicitly() != Explicitly::No &&
        around->as_class()->explicitly() != Explicitly::Specialized &&
        attributed(around, true) != SymbolVisibility::Unsaid;
    bool is_inline =
        f && (f->is_inline() || f->constexpr_kind() != ConstexprKind::None);
    SymbolVisibility found = SymbolVisibility::Unsaid;
    if (inlines_hidden && is_inline && !by_class && !asked.gnu_inline) {
        /* hidden whatever its class says; at namespace scope, unless its
           namespace has a visibility */
        if (!member)
            found = attributed(around, false);
        if (found == SymbolVisibility::Unsaid)
            found = SymbolVisibility::Hidden;
    } else {
        found = attributed(around, true);
    }
    if (found != SymbolVisibility::Unsaid)
        return narrowed(found, entity, 0);
    SymbolVisibility least = narrowed(otherwise, entity, 0);
    if (least != otherwise)
        return least;
    return SymbolVisibility::Unsaid;
}

SymbolVisibility SymbolVisibilities::of_implicit_member(Class c) const
{
    if (inlines_hidden)
        return SymbolVisibility::Hidden;
    SymbolVisibility found = attributed(Declaration(c), true);
    if (found == SymbolVisibility::Unsaid)
        found = otherwise;
    return narrowed(found, c, 0);
}

SymbolVisibility SymbolVisibilities::of_type(Type type) const
{
    return type_visibility(type, 0);
}

} // namespace cplusplus::sema2
