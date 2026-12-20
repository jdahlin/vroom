/*
 * qualified-lookup.h: [basic.lookup.qual] Qualified name lookup: the
 * entity a nested-name-specifier nominates, and a name looked up in it.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* [basic.lookup.qual]/1: what a nested-name-specifier nominates: a
   namespace's or class's region, or an enumeration */
struct QualifiedRegion {
    Optional<Scope> scope;
    Optional<Enumeration> enumeration;
    /* the namespace or class whose region it is (none: the global
       namespace's) */
    Optional<Declaration> owner;
};

/* [basic.lookup.qual]/1: "If a name, template-id, or decltype-specifier
   is followed by a ::, it shall designate a namespace, class, enumeration,
   or dependent type" */
Analysed<QualifiedRegion> nested_name_specifier(Context &context,
                                                NestedNameSpecifier written);

/* [basic.lookup.qual]/1: the declaration of `name` in the region, if one
   is: [namespace.qual], [class.qual], an enumerator of an enumeration
   ([dcl.enum]/11) */
Optional<Declaration> qualified_lookup(QualifiedRegion region, Name name);

/* clang: "no member named 'x' in 'S'" (`what`: member or type), "... in
   namespace 'N'", "... in the global namespace" */
[[gnu::cold, gnu::noinline]] Failed not_found_in(Context &context,
                                                 SyntaxElement id,
                                                 QualifiedRegion region,
                                                 const char *what);

} // namespace cplusplus::sema2
