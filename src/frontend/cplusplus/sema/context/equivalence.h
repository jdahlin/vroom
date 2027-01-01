/*
 * equivalence.h: [temp.over.link]/5, [temp.type]/1: whether two dependent
 * types, expressions or template arguments are equivalent; of a
 * declaration matched to an earlier one (rules/template/equivalence.cpp),
 * and of a type a mangled name has written before (lower/mangling.cpp).
 */
#pragma once

#include "context.h"
#include "restore.h"

namespace cplusplus::sema
{

/* the two compared together */
Equivalence both(Equivalence a, Equivalence b);
Equivalence equivalent(const Context &context, Type a, Type b);
Equivalence equivalent(const Context &context, Expression a, Expression b);
/* whether two arguments in the same place are values, or types that are not
   dependent, and differ: asked of each specialization of a template before
   anything that costs */
bool plainly_different(const Context &context, Specialization a,
                       CheckedSpan<const TemplateArgument> b);
Equivalence equivalent(const Context &context, TemplateArgument a,
                       TemplateArgument b);

/* while a template of depth `a` and one of depth `b` are compared, their
   parameters are alike at these depths ([temp.friend]/1: a friend declaration
   in a class template writes its parameters below that template's); of the
   same depth, the comparison around this one is as it was */
class ComparedDepths
{
  public:
    ComparedDepths(Context &context, uint16_t a, uint16_t b)
        : depths(context.equivalent_depths)
    {
        if (a != b)
            context.equivalent_depths = Context::Depths{.a = a, .b = b};
    }
    /* ... `earlier` and a template-head of `parameters` */
    ComparedDepths(Context &context, Template earlier,
                   const ScratchFrame<TemplateParameter> &parameters)
        : ComparedDepths(context, earlier.depth(),
                         written_depth(earlier, parameters))
    {
    }

  private:
    static uint16_t
    written_depth(Template earlier,
                  const ScratchFrame<TemplateParameter> &parameters)
    {
        if (parameters.empty())
            return earlier.depth();
        return parameters[0].position.depth;
    }

    Restore<Optional<Context::Depths>> depths;
};

/* the template parameter `argument` is by itself (`const T` is another
   type), a pack's the expansion of its name; none: it is anything else */
Optional<TemplateParameterPosition> bare_parameter(const Context &context,
                                                   TemplateArgument argument);

} // namespace cplusplus::sema
