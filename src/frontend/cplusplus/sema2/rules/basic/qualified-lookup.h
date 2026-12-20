/*
 * qualified-lookup.h: [basic.lookup.qual] Qualified name lookup: the
 * entity a nested-name-specifier nominates, and a name looked up in it.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

#include <type_traits>

namespace cplusplus::sema2
{

/* [basic.lookup.qual]/1: what a nested-name-specifier nominates: the
   global namespace, a namespace, a class or an enumeration, one of them,
   made only by its constructor (no empty region: before the first name
   the search is unqualified, an Optional's none) */
class QualifiedRegion
{
    template <typename T> friend class cplusplus::Optional;
    QualifiedRegion() = default;

  public:
    enum class Kind : uint8_t { Global, Namespace, Class, Enumeration };
    static QualifiedRegion global(Scope global)
    {
        return {Kind::Global, global, none_value};
    }
    static QualifiedRegion of_namespace(Namespace n)
    {
        return {Kind::Namespace, n.members(), n};
    }
    static QualifiedRegion of_class(Class c)
    {
        return {Kind::Class, c.members(), c};
    }
    static QualifiedRegion of_enumeration(Enumeration e)
    {
        return {Kind::Enumeration, e.members(), e};
    }
    Kind kind() const
    {
        return kind_;
    }
    /* the namespace, class or enumeration (none: the global namespace) */
    Optional<Declaration> owner() const
    {
        return owner_;
    }
    /* [basic.lookup.qual]/1: the declaration of `name` in the region, if
       one is: [namespace.qual], [class.qual], an enumerator of an
       enumeration ([dcl.enum]/11) */
    Optional<Declaration> lookup(Name name) const;

  private:
    QualifiedRegion(Kind kind, Scope scope, Optional<Declaration> owner)
        : kind_(kind), scope(scope), owner_(owner)
    {
    }
    Kind kind_{};
    /* (always set: an Optional only for the empty state Optional makes) */
    Optional<Scope> scope;
    Optional<Declaration> owner_;
};
static_assert(!std::is_default_constructible_v<QualifiedRegion>);

/* [basic.lookup.qual]/1: "If a name, template-id, or decltype-specifier
   is followed by a ::, it shall designate a namespace, class, enumeration,
   or dependent type" */
Analysed<QualifiedRegion> nested_name_specifier(Context &context,
                                                NestedNameSpecifier written);

/* clang: "no member named 'x' in 'S'" (`what`: member or type), "... in
   namespace 'N'", "... in the global namespace" */
[[gnu::cold, gnu::noinline]] Failed not_found_in(Context &context,
                                                 SyntaxElement id,
                                                 QualifiedRegion region,
                                                 const char *what);

} // namespace cplusplus::sema2
