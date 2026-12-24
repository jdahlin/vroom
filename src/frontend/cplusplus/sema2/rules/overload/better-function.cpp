/*
 * better-function.cpp: [over.match.best]/2, see better-function.h.
 */
#include "better-function.h"
#include "../template/constraint-order.h"
#include "../template/templates.h"
#include "enable-if.h"

namespace cplusplus::sema2
{

void BetterFunction::argument(const ConversionSequence &first,
                              const ConversionSequence &second)
{
    int order = ranking.compare(first, second);
    first_better = first_better || order < 0;
    second_better = second_better || order > 0;
    first_writes = first_writes || first.conversion.writable_string;
    second_writes = second_writes || second.conversion.writable_string;
}

/* the function template `f` is a specialization of, if it is one */
Optional<Template> BetterFunction::template_of(Function f)
{
    /* (an inherited constructor is its base's) */
    if (f.is_constructor())
        f = f.original_constructor();
    auto specialization = f.specialization();
    if (!specialization ||
        specialization->of().templated() != DeclarationKind::Function)
        return none_value;
    return specialization->of();
}

/* /2.7: "F1 is a constructor for a class D, F2 is a constructor for a base
   class B of D, and for all arguments the corresponding parameters of F1 and
   F2 have the same type": 1; F2 of F1: -1; 0: neither */
int BetterFunction::inherited_order(Function f1, Function f2) const
{
    if (!f1.is_constructor() || !f2.is_constructor())
        return 0;
    f1 = f1.original_constructor();
    f2 = f2.original_constructor();
    Class d = *f1.object_class();
    Class b = *f2.object_class();
    int order = 0;
    if (d.derives_from(b))
        order = 1;
    else if (b.derives_from(d))
        order = -1;
    ParameterList parameters = f2.parameters();
    auto other = parameters.begin();
    uint32_t argument = 0;
    for (Parameter parameter : f1.parameters()) {
        if (argument == given || argument == parameters.size())
            break;
        if (!(parameter.type == (*other).type))
            return 0;
        ++other;
        argument++;
    }
    return order;
}

/* /2.5: "F1 and F2 are function template specializations, and the function
   template for F1 is more specialized than the template for F2 according to
   the partial ordering rules described in [temp.func.order]": 1; F2: -1 */
int BetterFunction::template_order(const Candidate &first,
                                   const Candidate &second)
{
    Template a = *template_of(first.function);
    Template b = *template_of(second.function);
    /* (a constructor's parameter and a conversion function's return type are
       not ordered) */
    if (first.function.is_constructor() != second.function.is_constructor())
        return 0;
    TemplateRules templates(context);
    if (first.function.name().is_conversion())
        return static_cast<int>(templates.more_specialized_conversion(a, b)) -
               static_cast<int>(templates.more_specialized_conversion(b, a));
    uint32_t count = given;
    if (of_object && first.function.has_explicit_object())
        count++;
    bool reversed = first.reversed != second.reversed;
    if (templates.more_specialized(a, b, count, reversed))
        return 1;
    return -static_cast<int>(templates.more_specialized(b, a, count, reversed));
}

/* /2: "a viable function F1 is defined to be a better
   function than another viable function F2 if for all arguments i,
   ICSi(F1) is not a worse conversion sequence than ICSi(F2), and then
   (2.1) for some argument j, ICSj(F1) is a better conversion sequence
   than ICSj(F2)" */
bool BetterFunction::better(const Candidate &first, const Candidate &second)
{
    /* [impl.clang]: since C++11 a function that converts a string literal
       to char * is worse than any viable one that does not, whatever the
       other arguments */
    if (first_writes != second_writes)
        return second_writes;
    /* [impl.clang]: an operator function and one of the same parameters
       reversed, ambiguous by /2.1, are ordered by /2.8 and /2.9, with a
       warning (warn_ambiguous_reversed) */
    if (second_better && (first.reversed == second.reversed ||
                          !same_parameters(first.function, second.function)))
        return false;
    if (first_better && !second_better)
        return true;
    if (result_order)
        return result_order < 0;
    /* /2.4: "F1 is not a function template specialization and F2 is a
       function template specialization" */
    bool of_template = template_of(first.function).has_value();
    if (of_template != template_of(second.function).has_value())
        return !of_template;
    /* /2.6: "F1 and F2 are non-template functions with the same
       parameter-type-lists, and F1 is more constrained than F2 according to
       the partial ordering of constraints described in
       [temp.constr.order]" */
    int order = 0;
    if (of_template)
        order = template_order(first, second);
    else
        order =
            -ConstraintOrder(context).compare(first.function, second.function);
    if (order)
        return order > 0;
    if (int c = inherited_order(first.function, second.function))
        return c > 0;
    /* /2.8: "F2 is a rewritten candidate ([over.match.oper]) and F1 is
       not"; /2.9: "F1 and F2 are rewritten candidates, and F2 is a
       synthesized candidate with reversed order of parameters and F1 is
       not" */
    if (first.rewritten != second.rewritten)
        return second.rewritten;
    /* /2.10: "F1 is generated from a deduction-guide
       ([over.match.class.deduct]) and F2 is not"; /2.11: "F1 is the copy
       deduction candidate ([over.match.class.deduct]) and F2 is not";
       /2.12: "F1 is generated from a non-template constructor and F2 is
       generated from a constructor template" */
    if (first.guide != second.guide)
        return first.guide > second.guide;
    if (first.reversed != second.reversed)
        return second.reversed;
    return EnableIfRules(context).order(first.function, second.function) > 0;
}

/* the same function, or two of the same parameter types, the object
   parameter's too */
bool BetterFunction::same_parameters(Function a, Function b)
{
    if (a == b)
        return true;
    /* ([impl.clang]: two specializations of one template too, or of one
       member template of two specializations of its class) */
    Optional<Template> t = template_of(a);
    if (Optional<Template> u = template_of(b);
        t && u && t->origin() == u->origin())
        return true;
    auto of_a = a.object_class();
    auto of_b = b.object_class();
    if (static_cast<bool>(of_a) != static_cast<bool>(of_b))
        return false;
    if (of_a && !(*of_a == *of_b))
        return false;
    if (of_a && !(a.object_qualifiers() == b.object_qualifiers()))
        return false;
    ParameterList pa = a.parameters();
    ParameterList pb = b.parameters();
    if (pa.size() != pb.size())
        return false;
    bool same = true;
    auto other = pb.begin();
    for (Parameter parameter : pa) {
        same = same && parameter.type == (*other).type;
        ++other;
    }
    return same;
}

} // namespace cplusplus::sema2
