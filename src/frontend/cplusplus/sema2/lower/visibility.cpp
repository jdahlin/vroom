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

/* a visibility and the narrower of the two: an attribute's when either is and
   they are the same */
SymbolVisibilities::Found SymbolVisibilities::more_restrictive_found(Found a,
                                                                     Found b)
{
    if (a.visibility == b.visibility)
        return {.visibility = a.visibility,
                .by_attribute = a.by_attribute || b.by_attribute};
    if (more_restrictive(a.visibility, b.visibility) == b.visibility)
        return b;
    return a;
}

/* what a declaration asks; a class template specialization's class, else
   the class its definition is instantiated from, else its template's; a
   function template specialization's, its template's */
static SymbolAttributes asked_of(Declaration entity)
{
    SymbolAttributes asked;
    auto c = entity.as_class();
    if (!c) {
        if (auto from = entity.instantiated_from())
            asked = asked_of(Declaration(*from));
        if (auto f = entity.as_function())
            if (auto made = f->specialization())
                if (auto pattern = made->of().pattern())
                    asked.merge(asked_of(*pattern));
        asked.merge(entity.symbol_attributes());
        return asked;
    }
    if (auto made = c->specialization()) {
        /* (the template's own: #pragma GCC visibility where it is declared) */
        asked.visibility = made->of().symbol_attributes().visibility;
        if (auto pattern = made->of().pattern())
            asked.merge(pattern->symbol_attributes());
    }
    if (auto pattern = c->instantiation_pattern())
        asked.merge(pattern->symbol_attributes());
    asked.merge(entity.symbol_attributes());
    return asked;
}

/* what `entity` is in: a static local variable or a local class, its
   function (a block has no owner) */
static Optional<Declaration> around_it(Declaration entity)
{
    if (auto inside = entity.scope().function())
        return Declaration(*inside);
    return entity.scope().owner();
}

/* the outermost function `entity` is in */
static Optional<Declaration> outermost_function(Declaration entity)
{
    Optional<Declaration> found;
    for (auto each = around_it(entity); each; each = around_it(*each))
        if (each->as_function())
            found = each;
    return found;
}

/* the attribute of the innermost entity around that has one (a namespace
   alone without `classes`) */
SymbolVisibility SymbolVisibilities::attributed(Optional<Declaration> around,
                                                bool classes) const
{
    for (; around; around = around_it(*around)) {
        if (!classes && around->as_class())
            continue;
        /* [impl.clang]: a local class has its outermost function's */
        if (around->as_class())
            if (auto f = outermost_function(*around))
                around = f;
        if (auto v = asked_of(*around).visibility;
            v != SymbolVisibility::Unsaid)
            return v;
    }
    return SymbolVisibility::Unsaid;
}

/* `found` or, when more restrictive, the visibility of a type that is a
   template argument of `entity` or of what is around it */
SymbolVisibilities::Found SymbolVisibilities::narrowed(Found found,
                                                       Declaration entity,
                                                       uint32_t depth) const
{
    for (Optional<Declaration> each = entity; each; each = around_it(*each))
        found =
            more_restrictive_found(found, arguments_visibility(*each, depth));
    return found;
}

SymbolVisibilities::Found
SymbolVisibilities::type_visibility(Type type, uint32_t depth) const
{
    /* (a bound on the types inside template arguments of types) */
    if (depth > 8)
        return {};
    if (auto array = type.as_array())
        return type_visibility(array->element(), depth + 1);
    if (auto pointer = type.as_pointer())
        return type_visibility(pointer->pointee(), depth + 1);
    if (auto reference = type.as_reference())
        return type_visibility(reference->referred(), depth + 1);
    if (auto member = type.as_member_pointer())
        return more_restrictive_found(
            type_visibility(member->member_type(), depth + 1),
            type_visibility(member->class_type(), depth + 1));
    Optional<Declaration> named;
    if (auto c = type.as_class())
        named = *c;
    if (auto e = type.as_enumeration())
        named = *e;
    if (!named)
        return {};
    /* (its own type_visibility is over its visibility) */
    SymbolVisibility found = asked_of(*named).type_visibility;
    if (found == SymbolVisibility::Unsaid)
        found = attributed(named, true);
    /* (type_visibility: of a type or, libc++'s namespace std, of all the
       types in a namespace) */
    for (Optional<Declaration> each = named;
         each && found == SymbolVisibility::Unsaid; each = around_it(*each))
        found = asked_of(*each).type_visibility;
    if (found == SymbolVisibility::Unsaid)
        return narrowed({.visibility = otherwise}, *named, depth + 1);
    return narrowed({.visibility = found, .by_attribute = true}, *named,
                    depth + 1);
}

/* an explicitly instantiated or specialized class with a visibility takes
   none from its template arguments (libc++'s extern template class
   _LIBCPP_EXTERN_TEMPLATE_TYPE_VIS basic_filebuf<char>) */
SymbolVisibilities::Found
SymbolVisibilities::arguments_visibility(Declaration entity,
                                         uint32_t depth) const
{
    Optional<Specialization> made;
    if (auto c = entity.as_class()) {
        made = c->specialization();
        if (c->explicitly() != Explicitly::No) {
            SymbolAttributes asked = asked_of(entity);
            if (asked.visibility != SymbolVisibility::Unsaid ||
                asked.type_visibility != SymbolVisibility::Unsaid)
                return {};
        }
    }
    if (auto f = entity.as_function())
        made = f->specialization();
    if (auto v = entity.as_variable())
        made = v->specialization();
    Found found;
    if (!made)
        return found;
    for (uint32_t i = 0; i < made->argument_count(); i++)
        if (made->argument(i).kind == TemplateArgumentKind::Type)
            found = more_restrictive_found(
                found, type_visibility(made->argument_type(i), depth));
    return found;
}

/* the function's own definition is inline (a class template's member is
   marked so, made where it is used, whatever its pattern is) */
static bool defined_inline(Function f)
{
    if (f.constexpr_kind() != ConstexprKind::None)
        return true;
    for (;;) {
        auto from = f.instantiated_from();
        if (auto made = f.specialization(); made && !from)
            if (auto pattern = made->of().pattern())
                from = pattern;
        if (!from || !from->as_function() || f == *from->as_function())
            return f.is_inline();
        f = *from->as_function();
    }
}

SymbolVisibility
SymbolVisibilities::of_entity(Declaration entity,
                              const SymbolAttributes &asked) const
{
    auto around = around_it(entity);
    /* [impl.clang]: a static local variable has its outermost function's,
       whatever its own attribute or a pragma says: every module that has the
       function is to use one object */
    Optional<Declaration> function;
    if (auto v = entity.as_variable();
        v && v->is_defined() &&
        v->storage_duration() == StorageDuration::Static)
        function = outermost_function(entity);
    if (function)
        around = function;
    else if (asked.visibility != SymbolVisibility::Unsaid)
        return asked.visibility;
    if (auto variable = entity.as_variable())
        if (auto made = variable->specialization())
            if (auto v = made->of().symbol_attributes().visibility;
                v != SymbolVisibility::Unsaid)
                return v;
    auto f = entity.as_function();
    /* [impl.clang]: the implicitly declared allocation functions are of
       default visibility: a program's replace the library's */
    if (f && f->is_implicitly_declared_allocation())
        return SymbolVisibility::Default;
    bool member = around && around->as_class();
    /* -fvisibility-inlines-hidden: the inline functions defined here, but an
       explicitly instantiated one's definition is for other units too */
    bool hides = inlines_hidden && f && f->is_defined() && !asked.gnu_inline &&
                 defined_inline(*f) &&
                 (f->explicitly() == Explicitly::No ||
                  f->explicitly() == Explicitly::Specialized);
    SymbolVisibility found = SymbolVisibility::Unsaid;
    if (hides) {
        /* hidden whatever its class says; at namespace scope, unless its
           namespace has a visibility */
        if (!member)
            found = attributed(around, false);
        if (found == SymbolVisibility::Unsaid)
            found = SymbolVisibility::Hidden;
    } else {
        found = attributed(around, true);
    }
    Found least{.visibility = otherwise};
    if (found != SymbolVisibility::Unsaid)
        least = {.visibility = found, .by_attribute = true};
    least = narrowed(least, entity, 0);
    /* (-fvisibility='s is of definitions alone, also when it is an
       argument's type that has it) */
    if (!least.by_attribute)
        return SymbolVisibility::Unsaid;
    return least.visibility;
}

SymbolVisibility SymbolVisibilities::of_implicit_member(Class c) const
{
    if (inlines_hidden)
        return SymbolVisibility::Hidden;
    SymbolVisibility found = attributed(Declaration(c), true);
    if (found == SymbolVisibility::Unsaid)
        found = otherwise;
    return narrowed({.visibility = found}, c, 0).visibility;
}

SymbolVisibility SymbolVisibilities::of_type(Type type) const
{
    return type_visibility(type, 0).visibility;
}

} // namespace cplusplus::sema2
