/*
 * unexpanded.h: [temp.variadic]/5, the packs a pattern names that no
 * pack expansion inside it expands.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

/* one of them: a template parameter pack, by its position, or a function
   parameter pack, the variable it declares in the pattern */
struct UnexpandedPack {
    Optional<TemplateParameterPosition> parameter;
    Optional<Declaration> variable;
    /* the type or the value that names it (none: a template
       template-parameter's, a function parameter pack) */
    Optional<Type> type = none_value;
    Optional<Expression> value = none_value;
};

/* those found by a walk; with `every`, instead each template parameter
   named, a pack or not, within an expansion too */
struct UnexpandedPacks : OwnedArray<UnexpandedPack> {
    bool every = false;
    /* ... and those of each expression's type */
    bool types = false;
    /* (with `every`: set where a class template's own pattern is named, as
       its injected-class-name names it, [temp.local]/1) */
    bool current_instantiation = false;
};

/* the unexpanded packs of `pattern`, each once, added to `packs` */
void unexpanded_packs(const Context &context, Type pattern,
                      UnexpandedPacks &packs);
void unexpanded_packs(const Context &context, Expression pattern,
                      UnexpandedPacks &packs);
void unexpanded_packs(const Context &context, const TemplateArgument &pattern,
                      UnexpandedPacks &packs);

void unexpanded_packs(const Context &context, Statement pattern,
                      UnexpandedPacks &packs);

/* those a generic lambda's or a template template-parameter's template-head
   and requires-clauses name, but for the head's own */
void unexpanded_in_head(const Context &context, Template of,
                        UnexpandedPacks &packs);

/* whether `named` is a function parameter pack, or a closure type's member
   that captures one */
bool names_pack(Declaration named);

/* [ext:clang_builtin_templates]: a __builtin_dedup_pack<T...> is a pack
   itself */
bool is_dedup_pack(const Context &context, Type pattern);
bool is_dedup_pack(const Context &context, const TemplateArgument &pattern);
template <class Pattern> bool is_dedup_pack(const Context &, const Pattern &)
{
    return false;
}

/* [temp.variadic]/8: whether there is one */
template <class Pattern>
bool has_unexpanded_pack(const Context &context, Pattern pattern)
{
    UnexpandedPacks packs;
    unexpanded_packs(context, pattern, packs);
    return !packs.empty() || is_dedup_pack(context, pattern);
}

} // namespace cplusplus::sema2
