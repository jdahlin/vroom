/*
 * builtin-templates.cpp: [ext:clang_builtin_templates] the templates the
 * implementation declares.  Each is a hidden alias template of no
 * parameters: its arguments are read by their written forms, a
 * template-id with a dependent one is kept as written, and substituting
 * into that applies the builtin.
 */
#include "../../context/specializations.h"
#include "../initialization/initialization.h"
#include "templates.h"

namespace cplusplus::sema2
{

Analysed<Type>
TemplateRules::builtin_template_type(BuiltinTemplate which, Template of,
                                     ScratchFrame<TemplateArgument> &given,
                                     Location at)
{
    bool dependent = false;
    for (TemplateArgument argument : given) {
        if (argument.expansion)
            dependent = true;
        else if (argument.kind == TemplateArgumentKind::Expression)
            dependent = dependent || context.awaits_instantiation(argument);
        else
            dependent = dependent || context.is_dependent(argument);
    }
    if (dependent)
        return Specializations(context).written(of, given.span());

    /* __type_pack_element<N, T...>: the N-th of the types */
    if (which == BuiltinTemplate::TypePackElement) {
        if (given.empty())
            return context.ill_formed(at, "temp.arg",
                                      "too few template arguments");
        auto index =
            builtin_count(Type::fundamental(context.size_type()), given[0], at);
        if (!index)
            return index.failure();
        if (*index >= given.size() - 1)
            return context.ill_formed(at, "temp.arg",
                                      "a pack element of an index out of "
                                      "range");
        TemplateArgument element = given[static_cast<uint32_t>(*index) + 1];
        if (element.kind != TemplateArgumentKind::Type)
            return context.ill_formed(at, "temp.arg.type",
                                      "template argument for template type "
                                      "parameter must be a type");
        return context.bound_type(element.type);
    }

    /* __make_integer_seq<B, T, N>: B<T, 0, 1, ..., N - 1> */
    if (given.size() != 3 || given[0].kind != TemplateArgumentKind::Template ||
        given[1].kind != TemplateArgumentKind::Type)
        return context.ill_formed(at, "temp.arg",
                                  "__make_integer_seq takes a template, a "
                                  "type and a length");
    Template sequence = context.named_template(given[0]);
    Type element = context.bound_type(given[1].type);
    if (!element.is_integral() && !element.is_enumeration())
        return context.ill_formed(at, "temp.arg.nontype",
                                  "the elements of an integer sequence are "
                                  "of an integral type");
    auto count = builtin_count(element, given[2], at);
    if (!count)
        return count.failure();
    /* (clang's limit of an expansion) */
    if (*count > 1u << 20)
        return context.not_yet(at, "temp.names",
                               "an integer sequence of this length");
    ScratchFrame<TemplateArgument> made(context.scratch);
    made.append(TemplateArgument::of_type(element));
    for (uint64_t i = 0; i < *count; i++)
        made.append(context.value_argument(element.unqualified(),
                                           ConstantValue::of(i)));
    auto valid = arranged(sequence, made, at);
    if (!valid)
        return valid.failure();
    /* (refused, not diagnosed: clang recovers so that what uses the
       class is not diagnosed again, which sema2 does not yet) */
    if (!*valid)
        return context.not_yet(at, "temp.arg",
                               "an integer sequence its template does not "
                               "take");
    if (sequence.templated() == DeclarationKind::TypeAlias) {
        auto aliased = aliased_type(sequence, made.span(), at);
        if (!aliased)
            return aliased.failure();
        if (!*aliased)
            return context.ill_formed(at, "temp.alias",
                                      "an integer sequence its template does "
                                      "not take");
        return **aliased;
    }
    if (sequence.parameter_position() || is_dependent(sequence, made))
        return dependent_class(sequence, made.span());
    auto specialized = class_specialization(sequence, made.span(), at);
    if (!specialized)
        return specialized.failure();
    return Type::of_class(*specialized);
}

/* a constant argument of a builtin template, converted to `type`: not
   negative */
Analysed<uint64_t>
TemplateRules::builtin_count(Type type, TemplateArgument argument, Location at)
{
    if (argument.kind == TemplateArgumentKind::Expression) {
        auto made = non_type_argument(
            type, context.expression(*argument.dependent), at);
        if (!made)
            return made.failure();
        argument = *made;
    }
    if (argument.kind != TemplateArgumentKind::Value)
        return context.ill_formed(at, "temp.arg.nontype",
                                  "template argument for non-type template "
                                  "parameter must be an expression");
    uint64_t value = context.value_of(argument).low;
    if (static_cast<int64_t>(value) < 0)
        return context.ill_formed(at, "temp.arg.nontype",
                                  "a negative length or index");
    return value;
}

} // namespace cplusplus::sema2
