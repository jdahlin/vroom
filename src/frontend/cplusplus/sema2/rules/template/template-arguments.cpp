/*
 * template-arguments.cpp: [temp.names] template-ids and [temp.arg]
 * their template-arguments; [temp.class] the class a class template's
 * template-id names, instantiated from its pattern ([temp.inst]).
 *
 *     simple-template-id:
 *         template-name < template-argument-list_opt >
 *     template-argument:
 *         constant-expression
 *         type-id
 *         id-expression
 *
 * sema1's knowledge (sema/template/template-argument.cpp): a
 * template-argument is read as its parameter's kind asks ([temp.arg]/2:
 * "In a template-argument, an ambiguity between a type-id and an
 * expression is resolved to a type-id"); a non-type argument is a
 * converted constant expression of the parameter's type
 * ([temp.arg.nontype]/2).  Not yet: default template-arguments, packs, a
 * template template-argument, an argument that depends on an enclosing
 * template's parameters.
 */
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../basic/name-lookup.h"
#include "templates.h"

namespace cplusplus::sema2
{

/* the template-arguments of a template-argument-list, in order */
void template_argument_items(SyntaxElement list,
                             ScratchFrame<SyntaxElement> *written)
{
    if (!list)
        return;
    if (!list.is_token() && TemplateArguments::accepts(list.kind()))
        syntax::list_items(SyntaxRef(list), written);
    else
        written->append(list);
}

/* [temp.arg]: the arguments `written` for `of`'s parameters, in order */
Checked DeclarationRules::template_arguments(
    Template of, const ScratchFrame<SyntaxElement> &written, SyntaxElement at,
    ScratchFrame<TemplateArgument> *out)
{
    for (TemplateParameter parameter : of.parameters())
        if (parameter.pack)
            return context.not_yet(at, "temp.variadic",
                                   "a template-id of a variadic template");
    /* [temp.arg]/1: "The type and form of each template-argument
       specified in a template-id shall match the type and form specified
       for the corresponding parameter declared by the template in its
       template-parameter-list" */
    if (written.size() > of.parameter_count())
        return context.ill_formed(at, "temp.arg",
                                  "too many template arguments for "
                                  "template '{}'",
                                  of.name());
    if (written.size() < of.parameter_count())
        return context.not_yet(at, "temp.arg", "a default template-argument");
    uint32_t i = 0;
    for (SyntaxElement argument : written) {
        TemplateParameter parameter = of.parameter(i++);
        if (argument.is(PreprocessingOpOrPunc::Ellipsis))
            return context.not_yet(argument, "temp.variadic",
                                   "a pack expansion");
        switch (parameter.kind) {
        case TemplateParameterKind::Type: {
            Analysed<Type> type = type_id(argument);
            if (argument.is_token())
                type = simple_type_specifier(argument);
            if (!type)
                return type.failure();
            if (type->is_dependent())
                return context.not_yet(argument, "temp.dep.type",
                                       "a template-id of a dependent "
                                       "argument");
            out->append(TemplateArgument::of_type(*type));
            break;
        }
        case TemplateParameterKind::NonType: {
            auto value = ExpressionRules(context).expression(argument);
            if (!value)
                return value.failure();
            if (value->is_type_dependent() || value->is_value_dependent())
                return context.not_yet(argument, "temp.dep.type",
                                       "a template-id of a dependent "
                                       "argument");
            Type type = context.bound_type(parameter.type);
            if (type.is_dependent())
                return context.not_yet(argument, "temp.arg.nontype",
                                       "a non-type parameter of a "
                                       "dependent type");
            /* [temp.arg.nontype]/2: "A template-argument for a non-type
               template-parameter shall be a converted constant
               expression ([expr.const]) of the type of the
               template-parameter" */
            InitializationRules initialization(context);
            auto converted = initialization.copy_initialize(type, *value);
            if (!converted)
                return converted.failure();
            auto constant = initialization.constant_value(*converted);
            if (!constant)
                return constant.failure();
            if (!*constant)
                return context.ill_formed(argument, "temp.arg.nontype",
                                          "non-type template argument is "
                                          "not a constant expression");
            out->append(TemplateArgument::of_value(type, **constant));
            break;
        }
        case TemplateParameterKind::Template:
            return context.not_yet(argument, "temp.arg.template",
                                   "a template template-argument");
        }
    }
    return done;
}

/* [temp.names]/1: a simple-template-id whose template-name names a class
   template is a class: its specialization for the arguments
   ([temp.spec]/4), instantiated ([temp.inst]/2: when it is required to be
   complete; here when named) */
Analysed<Type> DeclarationRules::template_id_type(SimpleTemplateId written)
{
    SimpleTemplateIdTemplateId id = written.template_id();
    SyntaxElement name = id.name();
    if (!name.is_identifier())
        return context.not_yet(written, "temp.names", "this template-id");
    auto looked_up = NameLookup(context).unqualified(context.name(name), name);
    if (!looked_up)
        return looked_up.failure();
    Optional<Declaration> found = looked_up->first();
    Optional<Template> of;
    if (found)
        of = found->as_template();
    if (!of)
        return context.ill_formed(name, "temp.names", "'{}' is not a template",
                                  context.name(name));
    return template_id_type(written, *of);
}

Analysed<Type> DeclarationRules::template_id_type(SimpleTemplateId written,
                                                  Template of)
{
    SimpleTemplateIdTemplateId id = written.template_id();
    if (of.templated() != DeclarationKind::Class)
        return context.not_yet(written, "temp.names",
                               "a template-id of an alias or variable "
                               "template");
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.arguments(), &items);
    ScratchFrame<TemplateArgument> analysed(context.scratch);
    if (Checked checked = template_arguments(of, items, written, &analysed);
        !checked)
        return checked.failure();
    auto made = TemplateRules(context).class_specialization(
        of, analysed.span(), context.location(written));
    if (!made)
        return made.failure();
    return Type::of_class(*made);
}

} // namespace cplusplus::sema2
