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
#include "../class/access.h"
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

/* an alias template whose type uses no pack of its parameters: a type
   that depends on none, or a parameter before the pack (void_t,
   first_t) */
static bool pack_left_out(Template of)
{
    if (of.templated() != DeclarationKind::TypeAlias || !of.trailing_pack())
        return false;
    Optional<Declaration> pattern = of.pattern();
    if (!pattern || !pattern->as_type_alias())
        return false;
    Type aliased = *pattern->as_type_alias();
    if (!aliased.is_dependent())
        return true;
    auto position = aliased.as_template_parameter();
    return position && position->index < *of.trailing_pack();
}

/* [temp.arg]: the arguments `written` for `of`'s parameters, in order */
Checked DeclarationRules::template_arguments(
    Template of, const ScratchFrame<SyntaxElement> &written, SyntaxElement at,
    ScratchFrame<TemplateArgument> *out, bool leading, uint32_t first)
{
    /* [temp.param]/14: a primary class template's pack is its last
       parameter; one elsewhere (a function template's) waits */
    Optional<uint32_t> pack = of.trailing_pack();
    uint32_t position = 0;
    bool class_like =
        of.templated() == DeclarationKind::Class || pack_left_out(of);
    for (TemplateParameter parameter : of.parameters()) {
        if (parameter.pack && (!pack || position != *pack || !class_like))
            return context.not_yet(at, "temp.variadic",
                                   "a template-id of this variadic template");
        position++;
    }
    /* [temp.arg]/1: "The type and form of each template-argument
       specified in a template-id shall match the type and form specified
       for the corresponding parameter declared by the template in its
       template-parameter-list" */
    /* (the first `first` parameters' arguments are the last of `out`: a
       type-constraint's, [temp.param]/4) */
    uint32_t i = first;
    if (!pack && written.size() + i > of.parameter_count())
        return context.ill_formed(at, "temp.arg",
                                  "too many template arguments for "
                                  "template '{}'",
                                  of.name());
    /* [temp.arg]/4: "When default template-arguments are used, a
       template-argument list can be empty" (each one missing taken from
       its default, after the written ones: below) */
    Optional<SyntaxElement> previous;
    for (SyntaxElement argument : written) {
        if (argument.is(PreprocessingOpOrPunc::Ellipsis)) {
            if (Checked expanded = pack_expansion(argument, previous, *out);
                !expanded)
                return expanded.failure();
            continue;
        }
        syntax::ExpandedTypeId expansion = syntax::expanded_type_id(argument);
        previous = argument;
        uint32_t at_parameter = i++;
        if (pack && at_parameter > *pack)
            at_parameter = *pack;
        TemplateParameter parameter = of.parameter(at_parameter);
        switch (parameter.kind) {
        case TemplateParameterKind::Type: {
            Analysed<Type> type = type_id(argument);
            if (argument.is_token())
                type = simple_type_specifier(argument);
            if (!type)
                return type.failure();
            out->append(TemplateArgument::of_type(*type));
            if (!expansion.ellipsis)
                break;
            if (Checked expanded =
                    pack_expansion(expansion.ellipsis, expansion.name, *out);
                !expanded)
                return expanded.failure();
            break;
        }
        case TemplateParameterKind::NonType: {
            auto value = ExpressionRules(context).operand_of_target(argument);
            if (!value)
                return value.failure();
            Type type = context.bound_type(parameter.type);
            /* [temp.arg.nontype]/1: the parameter's type with the
               arguments before it substituted (template <class T, T v>) */
            bool expanded = false;
            for (TemplateArgument earlier : *out)
                expanded = expanded || earlier.expansion;
            if (type.is_dependent() && !expanded) {
                Substitution substitution(context, context.location(argument),
                                          of.depth(), out->span());
                auto substituted = substitution.type(type);
                if (!substituted)
                    return substituted.failure();
                if (!*substituted)
                    return context.ill_formed(argument, "temp.arg.nontype",
                                              "a non-type template "
                                              "parameter's type invalid with "
                                              "the arguments before it");
                type = **substituted;
                /* (a value of integral or enumeration type alone is an
                   argument sema2 keeps) */
                if (!type.is_dependent() && !type.is_integral() &&
                    !type.is_enumeration())
                    return context.not_yet(argument, "temp.arg.nontype",
                                           "a non-type template argument "
                                           "of other than integral or "
                                           "enumeration type");
            }
            /* [temp.dep.constexpr]: converted when the template-id is
               instantiated */
            if (value->is_type_dependent() || value->is_value_dependent() ||
                type.is_dependent()) {
                out->append(
                    TemplateArgument::of_expression(type, value->index()));
                break;
            }
            /* [temp.arg.nontype]/2: "A template-argument for a non-type
               template-parameter shall be a converted constant
               expression ([expr.const]) of the type of the
               template-parameter" */
            if (type.as_class())
                return context.not_yet(argument, "temp.arg.nontype",
                                       "a template argument of class type");
            InitializationRules conversion(
                context, {.kind = InitializedEntity::Kind::Variable,
                          .written = argument});
            auto constant = conversion.converted_constant(
                type, *value, "non-type template argument");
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
    if (leading)
        return done;
    /* [temp.arg]/4, [temp.param]/12: the rest from their defaults, each
       with the arguments before it */
    for (uint32_t rest = i; rest < of.parameter_count(); rest++) {
        /* (an empty pack) */
        if (pack && rest == *pack)
            continue;
        auto given =
            TemplateRules(context).default_argument(of, rest, out->span());
        if (!given)
            return given.failure();
        if (!*given)
            return context.ill_formed(at, "temp.arg",
                                      "too few template arguments for "
                                      "template '{}'",
                                      of.name());
        out->append(**given);
    }
    return done;
}

/* [temp.variadic]/5: `...` after `pattern`, the last argument of `out`: of
   a pattern that is a template parameter pack's name alone, yet */
Checked DeclarationRules::pack_expansion(SyntaxElement ellipsis,
                                         Optional<SyntaxElement> pattern,
                                         ScratchFrame<TemplateArgument> &out)
{
    Optional<Declaration> named;
    if (pattern && pattern->is_identifier()) {
        auto found =
            NameLookup(context).unqualified(context.name(*pattern), *pattern);
        if (!found)
            return found.failure();
        named = found->first();
    }
    if (!named ||
        named->as_template_parameter() != TemplateParameterKind::Type ||
        !named->template_parameter().pack || out.empty())
        return context.not_yet(ellipsis, "temp.variadic",
                               "a pack expansion of this pattern");
    TemplateArgument expanded = out.back();
    expanded.expansion = true;
    out.set(out.size() - 1, expanded);
    return done;
}

/* [temp.local]/1: "the injected-class-name can be used as a template-name
   or a type-name.  When it is used ... as the template-name in a
   template-id, it refers to the class template itself": the pattern class
   is declared in its template's parameter scope, the template in the
   scope around that */
Optional<Template> injected_template(Declaration found)
{
    if (auto of = found.as_template())
        return of;
    if (!found.as_class())
        return none_value;
    /* (a specialization's, found in a class derived from it) */
    if (auto made = found.as_class()->specialization())
        return made->of();
    Optional<Scope> around = found.scope().enclosing();
    if (!around)
        return none_value;
    Optional<Declaration> named = around->find(found.name());
    if (!named)
        return none_value;
    return named->as_template();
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
        of = injected_template(*found);
    /* [lex.name]/3: a reserved name no declaration has is the
       implementation's (clang's builtin templates, __make_integer_seq) */
    if (!found && context.is_reserved(context.name(name)))
        return context.not_yet(name, "lex.name",
                               "a builtin template of the implementation");
    if (!of)
        return context.ill_formed(name, "temp.names", "'{}' is not a template",
                                  context.name(name));
    if (Checked checked =
            AccessRules(context).accessible_found(name, *looked_up);
        !checked)
        return checked.failure();
    return template_id_type(written, *of);
}

Analysed<Type> DeclarationRules::template_id_type(SimpleTemplateId written,
                                                  Template of)
{
    SimpleTemplateIdTemplateId id = written.template_id();
    if (of.templated() != DeclarationKind::Class &&
        of.templated() != DeclarationKind::TypeAlias)
        return context.not_yet(written, "temp.names",
                               "a template-id of a variable template");
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.arguments(), &items);
    ScratchFrame<TemplateArgument> analysed(context.scratch);
    if (Checked checked = template_arguments(of, items, written, &analysed);
        !checked)
        return checked.failure();
    /* [temp.alias]/2: "When a template-id refers to the specialization of
       an alias template, it is equivalent to the associated type obtained
       by substitution of its template-arguments for the
       template-parameters in the defining-type-id of the alias template"
       (dependent arguments too: a dependent type) */
    if (of.templated() == DeclarationKind::TypeAlias) {
        Optional<Declaration> pattern = of.pattern();
        if (!pattern)
            return context.not_yet(written, "temp.alias",
                                   "an alias template used in its own "
                                   "declaration");
        /* [temp.names]/7: its constraints hold, checked before the alias
           is replaced (a dependent one's obligation is not kept yet) */
        if (of.constraint()) {
            for (TemplateArgument argument : analysed)
                if (context.is_dependent(argument))
                    return context.not_yet(written, "temp.names",
                                           "a constrained alias template "
                                           "with dependent arguments");
            if (Checked checked = TemplateRules(context).constraints_hold(
                    of, analysed.span(), context.location(written));
                !checked)
                return checked.failure();
        }
        /* [temp.alias]/3: the arguments the type does not keep are still
           substituted into when deducing ([temp.deduct]/8) */
        if (context.collecting_obligations)
            for (TemplateArgument argument : analysed) {
                if (argument.kind != TemplateArgumentKind::Type ||
                    !context.is_dependent(argument))
                    continue;
                Type type = context.bound_type(argument.type);
                if (type.as_template_parameter())
                    continue;
                if (argument.expansion)
                    return context.not_yet(written, "temp.variadic",
                                           "a pack expansion an alias "
                                           "template leaves out");
                context.obligations.append({.type = type, .default_of = {}});
            }
        Substitution substitution(context, context.location(written),
                                  of.depth(), analysed.span());
        (void)TemplateRules(context).enclose(of, substitution);
        auto aliased = substitution.type(*pattern->as_type_alias());
        if (!aliased)
            return aliased.failure();
        if (!*aliased)
            return context.ill_formed(written, "temp.alias",
                                      "'{}' invalid with these template "
                                      "arguments",
                                      of.name());
        return **aliased;
    }
    bool dependent = false;
    for (TemplateArgument argument : analysed)
        dependent = dependent || context.is_dependent(argument);
    if (dependent)
        return TemplateRules(context).dependent_class(of, analysed.span());
    auto made = TemplateRules(context).class_specialization(
        of, analysed.span(), context.location(written));
    if (!made)
        return made.failure();
    return Type::of_class(*made);
}

} // namespace cplusplus::sema2
