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
};

/* the unexpanded packs of `pattern`, each once, added to `packs` */
void unexpanded_packs(const Context &context, Type pattern,
                      OwnedArray<UnexpandedPack> &packs);
void unexpanded_packs(const Context &context, Expression pattern,
                      OwnedArray<UnexpandedPack> &packs);
void unexpanded_packs(const Context &context, const TemplateArgument &pattern,
                      OwnedArray<UnexpandedPack> &packs);

void unexpanded_packs(const Context &context, Statement pattern,
                      OwnedArray<UnexpandedPack> &packs);

/* whether `named` is a function parameter pack, or a closure type's member
   that captures one */
bool names_pack(Declaration named);

/* [temp.variadic]/8: whether there is one */
template <class Pattern>
bool has_unexpanded_pack(const Context &context, Pattern pattern)
{
    OwnedArray<UnexpandedPack> packs;
    unexpanded_packs(context, pattern, packs);
    return !packs.empty();
}

} // namespace cplusplus::sema2
