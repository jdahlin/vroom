/*
 * equivalence.h: [temp.over.link]/5, [temp.type]/1: whether two dependent
 * types, expressions or template arguments are equivalent; of a
 * declaration matched to an earlier one (rules/template/equivalence.cpp),
 * and of a type a mangled name has written before (lower/mangling.cpp).
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

/* the two compared together */
Equivalence both(Equivalence a, Equivalence b);
Equivalence equivalent(const Context &context, Type a, Type b);
Equivalence equivalent(const Context &context, Expression a, Expression b);
Equivalence equivalent(const Context &context, TemplateArgument a,
                       TemplateArgument b);

/* the template parameter `argument` is by itself (`const T` is another
   type), a pack's the expansion of its name; none: it is anything else */
Optional<TemplateParameterPosition> bare_parameter(const Context &context,
                                                   TemplateArgument argument);

} // namespace cplusplus::sema2
