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
 * ([temp.arg.nontype]/2).  A template parameter pack's arguments are one
 * Pack of them ([temp.variadic]/3), so a specialization's arguments are one
 * for each parameter.
 */
#include "implied-checks.h"
#include "../../syntax/packs.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "template-arguments.h"
#include "templates.h"
#include "../../context/unexpanded.h"
#include "../../context/expression-nodes.h"
#include "../../context/specializations.h"
#include "../declaration/placeholder-deduction.h"
#include "../class/conversion-functions.h"
#include "../basic/available.h"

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

/* (a function template's name is an expression, a set of overloads) */
static bool names_class_template(Declaration d)
{
    auto template_ = d.as_template();
    return template_ &&
           !(template_->pattern() && template_->pattern()->as_function());
}

/* [temp.arg.template]/1: whether the type-id `argument` is the name of a
   class or alias template alone (its injected-class-name is a type's) */
static Analysed<bool> names_template(Context &context, SyntaxElement argument)
{
    SyntaxElement name = syntax::id_expression_in(argument);
    if (name.is_identifier()) {
        auto found = NameLookup(context).unqualified(context.name(name), name);
        if (!found)
            return found.failure();
        auto first = found->first();
        if (!first)
            return false;
        if (auto parameter = first->as_template_parameter())
            return *parameter == TemplateParameterKind::Template;
        return names_class_template(*first);
    }
    if (!name || name.is_token() || SimpleTemplateId::accepts(name.kind()))
        return false;
    auto [nested, identifier, template_id] = syntax::qualified_name(name);
    if (!nested || !identifier)
        return false;
    auto region = qualifier(context, NestedNameSpecifier(nested));
    if (!region)
        return region.failure();
    if (region->dependent)
        return false;
    auto found = QualifiedNameRules(context).lookup(
        *region->region, context.name(identifier), identifier);
    if (!found)
        return found.failure();
    auto first = found->first();
    return first && first->as_template();
}

/* [temp.arg]/2: `argument`, read as an expression where the grammar alone
   does not say what X::Y is (a member of a base class that is a template's
   argument), is a qualified-id of a type */
static Analysed<bool> names_member_type(Context &context,
                                        SyntaxElement argument)
{
    SyntaxElement name = syntax::id_expression_in(argument);
    if (!name || name.is_token() || !QualifiedId::accepts(name.kind()))
        return false;
    auto [nested, identifier, template_id] = syntax::qualified_name(name);
    if (template_id)
        identifier = template_id.template_id().name();
    if (!nested || !identifier.is_identifier())
        return false;
    auto region = qualifier(context, NestedNameSpecifier(nested));
    if (!region)
        return region.failure();
    if (region->dependent)
        return false;
    auto found = QualifiedNameRules(context).lookup(
        *region->region, context.name(identifier), identifier);
    if (!found)
        return found.failure();
    auto first = found->first();
    /* [dcl.type.simple]/1: a simple-template-id of a class or alias template
       is a type's */
    if (template_id) {
        Optional<Template> of;
        if (first)
            of = injected_template(*first);
        return of && !of->is_concept() &&
               (of->templated() == DeclarationKind::Class ||
                of->templated() == DeclarationKind::TypeAlias);
    }
    return first && (first->as_class() || first->as_enumeration() ||
                     first->as_type_alias());
}

/* [temp.arg]/1: the form a template-argument is written in, for one whose
   parameter is not known: an expansion's before it, or a dependent name's */
static Analysed<TemplateParameterKind> written_form(Context &context,
                                                    SyntaxElement argument)
{
    if (!argument.is_token() && !cplusplus::TypeId::accepts(argument.kind())) {
        /* [temp.names]/4: `H::template M` is a template's name */
        SyntaxElement id = syntax::id_expression_in(argument);
        if (!id.is_token() && QualifiedId::accepts(id.kind()))
            if (auto [nested, identifier, template_id] =
                    syntax::qualified_name(id);
                nested && identifier &&
                syntax::template_keyword_before(id, identifier))
                return TemplateParameterKind::Template;
        SyntaxElement name = syntax::called_without_arguments(argument);
        if (!name)
            name = argument;
        auto type = names_member_type(context, name);
        if (!type)
            return type.failure();
        if (*type)
            return TemplateParameterKind::Type;
        return TemplateParameterKind::NonType;
    }
    /* (a token: a type's keyword, or a literal) */
    if (argument.is_token() && !argument.is_identifier()) {
        SimpleTypeKeywords keywords;
        if (keywords.add(argument.keyword()) && keywords.type())
            return TemplateParameterKind::Type;
        return TemplateParameterKind::NonType;
    }
    if (!argument.is_identifier()) {
        auto template_ = names_template(context, argument);
        if (!template_)
            return template_.failure();
        if (*template_)
            return TemplateParameterKind::Template;
        return TemplateParameterKind::Type;
    }
    auto found =
        NameLookup(context).unqualified(context.name(argument), argument);
    if (!found)
        return found.failure();
    auto first = found->first();
    if (!first)
        return TemplateParameterKind::NonType;
    if (auto parameter = first->as_template_parameter())
        return *parameter;
    if (names_class_template(*first))
        return TemplateParameterKind::Template;
    if (first->as_class() || first->as_enumeration() || first->as_type_alias())
        return TemplateParameterKind::Type;
    return TemplateParameterKind::NonType;
}

/* [temp.arg.nontype]/1: the type of `of`'s non-type parameter `i` with the
   arguments before it substituted (template <class T, T v>) (none:
   invalid with them) */
Substituted<Type>
TemplateRules::parameter_type(Template of, uint32_t i,
                              CheckedSpan<const TemplateArgument> earlier,
                              Location at, Optional<uint32_t> element)
{
    Type type = context.bound_type(of.parameter(i).type);
    Optional<Type> pattern = type.as_pack_expansion();
    if (pattern) {
        if (!element)
            return context.not_yet(at, "temp.param",
                                   "deducing a template-parameter whose type "
                                   "expands an enclosing pack");
        type = *pattern;
    }
    /* (a member template's of an instantiation: the pattern's classes in
       it are the instantiation's, dependent or not) */
    Substitution substitution(context, at, of.depth(), earlier);
    bool within = enclose(of, substitution);
    if (!within && !type.is_dependent())
        return Optional<Type>(type);
    Restore<Optional<uint32_t>> at_element(substitution.element);
    if (pattern)
        substitution.element = element;
    auto made = substitution.type(type);
    if (!made || !*made)
        return made;
    /* ([temp.deduct]/8: "Attempting to create a function type or
       template-parameter type that is not allowed" is invalid) */
    Diagnostics::Trap trap(context);
    Checked allowed = structural(**made, at);
    if (!allowed && allowed.failure().why == Failure::Diagnosed &&
        trap.sprung()) {
        context.invalidity =
            Invalidity{.cause = Invalidity::Cause::NotStructural,
                       .type = (**made).stored()};
        return Optional<Type>();
    }
    if (!allowed)
        return allowed.failure();
    return made;
}

Analysed<Optional<uint32_t>>
TemplateRules::expanded_length(Template of, uint32_t i, Location at,
                               CheckedSpan<const TemplateArgument> earlier)
{
    TemplateParameter parameter = of.parameter(i);
    if (!parameter.pack || parameter.kind == TemplateParameterKind::Type)
        return Optional<uint32_t>();
    UnexpandedPacks named;
    if (parameter.kind == TemplateParameterKind::Template)
        unexpanded_in_head(context, context.parameter_template(parameter),
                           named);
    else if (auto pattern =
                 context.bound_type(parameter.type).as_pack_expansion())
        unexpanded_packs(context, *pattern, named);
    if (named.empty())
        return Optional<uint32_t>();
    Substitution substitution(context, at, of.depth(), earlier);
    (void)enclose(of, substitution);
    auto expanding = substitution.expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state != Substitution::Expansion::State::Made)
        return Optional<uint32_t>();
    return Optional<uint32_t>(expanding->count);
}

Analysed<uint32_t> TemplateRules::parameter_of_argument(Template of, uint32_t i,
                                                        Location at)
{
    Optional<uint32_t> pack = of.first_pack();
    if (!pack || i <= *pack)
        return i;
    auto length = expanded_length(of, *pack, at);
    if (!length)
        return length.failure();
    if (!*length || i < *pack + **length)
        return *pack;
    return i - **length + 1;
}

/* [temp.arg]/1: `argument`, analysed before its parameter was known, for
   `of`'s parameter `i` (none: it does not match) */
Substituted<TemplateArgument>
TemplateRules::matched_argument(Template of, uint32_t i,
                                TemplateArgument argument,
                                CheckedSpan<const TemplateArgument> earlier,
                                Location at, Optional<uint32_t> element)
{
    using Result = Optional<TemplateArgument>;
    switch (of.parameter(i).kind) {
    case TemplateParameterKind::Type:
        if (argument.kind != TemplateArgumentKind::Type)
            return Result();
        return Result(argument);
    case TemplateParameterKind::Template: {
        /* (what it names is checked at instantiation) */
        if (argument.kind == TemplateArgumentKind::DependentTemplate)
            return Result(argument);
        if (argument.kind != TemplateArgumentKind::Template)
            return Result();
        Template parameter = context.parameter_template(of.parameter(i));
        Diagnostics::Trap trap(context);
        Checked matches = template_matches(
            parameter, context.named_template(argument), at,
            {.of = of, .earlier = earlier, .element = element}, {});
        if (!matches && matches.failure().why == Failure::Diagnosed &&
            trap.sprung())
            return Result();
        if (!matches)
            return matches.failure();
        return Result(argument);
    }
    case TemplateParameterKind::NonType:
        break;
    }
    if (argument.kind != TemplateArgumentKind::Value &&
        argument.kind != TemplateArgumentKind::Expression)
        return Result();
    auto type = parameter_type(of, i, earlier, at, element);
    if (!type)
        return type.failure();
    if (!*type)
        return Result();
    return converted_argument(argument, **type, at);
}

Substituted<TemplateArgument>
TemplateRules::converted_argument(TemplateArgument argument, Type type,
                                  Location at)
{
    using Result = Optional<TemplateArgument>;
    /* [temp.param]/10: an array or function type the instantiation gave */
    type = context.adjusted_parameter(type);
    /* (an argument's own type is the one decltype(auto) had deduced) */
    if (argument.kind == TemplateArgumentKind::Value &&
        (type.unqualified() == context.bound_type(argument.type) ||
         type.is_decltype_auto()))
        return Result(argument);
    Diagnostics::Trap trap(context);
    auto converted =
        non_type_argument(type, argument_expression(argument, at), at);
    if (!converted && converted.failure().why == Failure::Diagnosed &&
        trap.sprung())
        return Result();
    if (!converted)
        return converted.failure();
    TemplateArgument made = *converted;
    made.expansion = argument.expansion;
    return Result(made);
}

Analysed<bool> TemplateRules::matched_leading(
    Template of, CheckedSpan<const TemplateArgument> given,
    ScratchFrame<TemplateArgument> &made, Location at)
{
    made.truncate(0);
    Optional<uint32_t> pack = of.first_pack();
    for (uint32_t i = 0; i < given.size(); i++) {
        auto taking = parameter_of_argument(of, i, at);
        if (!taking)
            return taking.failure();
        uint32_t parameter = *taking;
        Optional<uint32_t> element;
        if (pack && parameter == *pack)
            element = i - *pack;
        if (parameter >= of.parameter_count())
            return false;
        /* (an expansion's parameters are known when it is made) */
        if (given[i].expansion) {
            made.append(given[i]);
            continue;
        }
        auto one =
            matched_argument(of, parameter, given[i], made.span(), at, element);
        if (!one)
            return one.failure();
        if (!*one)
            return false;
        made.append(**one);
    }
    return true;
}

/* the list `made` arranged among `of`'s parameters ([temp.arg]/1): a pack
   parameter takes the rest as its Pack ([temp.variadic]/1), each missing
   one its default ([temp.param]/12); one with an expansion where a
   parameter that is no pack is stays as written, dependent (false: it
   does not match them) */
Analysed<bool> TemplateRules::arranged(Template of,
                                       ScratchFrame<TemplateArgument> &made,
                                       Location at)
{
    OwnedArray<TemplateArgument> flat;
    for (TemplateArgument argument : made) {
        if (argument.kind != TemplateArgumentKind::Pack) {
            flat.append(argument);
            continue;
        }
        for (TemplateArgument element : context.elements(argument).arguments())
            flat.append(element);
    }
    uint32_t count = of.parameter_count();
    Optional<uint32_t> pack = of.first_pack();
    uint32_t fixed = pack.value_or(count);
    bool unknown = false;
    uint32_t known = 0;
    for (uint32_t i = 0; i < flat.size(); i++) {
        if (flat[i].expansion)
            unknown = unknown || i < fixed || !pack;
        else
            known++;
    }
    made.truncate(0);
    if (!pack && known > count)
        return false;
    if (unknown) {
        for (TemplateArgument argument : flat)
            made.append(argument);
        return true;
    }
    for (uint32_t i = 0; i < fixed && i < flat.size(); i++) {
        auto one = matched_argument(of, i, flat[i], made.span(), at);
        if (!one)
            return one.failure();
        if (!*one)
            return false;
        made.append(**one);
    }
    if (pack && flat.size() >= fixed) {
        uint32_t end = flat.size();
        auto length = expanded_length(of, *pack, at);
        if (!length)
            return length.failure();
        if (*length) {
            if (flat.size() < fixed + **length)
                return false;
            end = fixed + **length;
        }
        OwnedArray<TemplateArgument> elements;
        for (uint32_t i = fixed; i < end; i++) {
            auto one = matched_argument(of, *pack, flat[i], made.span(), at,
                                        Optional<uint32_t>(i - fixed));
            if (!one)
                return one.failure();
            if (!*one)
                return false;
            elements.append(**one);
        }
        made.append(
            Specializations(context).pack({elements.data(), elements.size()}));
        for (uint32_t i = end; i < flat.size(); i++) {
            if (*pack + 1 + (i - end) >= count)
                return false;
            auto one = matched_argument(of, *pack + 1 + (i - end), flat[i],
                                        made.span(), at);
            if (!one)
                return one.failure();
            if (!*one)
                return false;
            made.append(**one);
        }
    }
    return defaulted(of, made);
}

/* [temp.arg]/4, [temp.param]/12: the arguments after `made`'s from their
   defaults, each with the arguments before it, an empty pack a pack's
   ([temp.arg.explicit]/3) (false: one has none) */
Analysed<bool> TemplateRules::defaulted(Template of,
                                        ScratchFrame<TemplateArgument> &made)
{
    /* [class.access]/1, [temp.deduct]/8: what a default argument names is
       checked as the template's declaration does, a member template's as a
       member of its class */
    EnteredScope declared_in(context, of.scope());
    for (uint32_t i = made.size(); i < of.parameter_count(); i++) {
        if (of.parameter(i).pack) {
            made.append(Specializations(context).pack({}));
            continue;
        }
        auto given = default_argument(of, i, made.span());
        if (!given)
            return given.failure();
        if (!*given)
            return false;
        made.append(**given);
    }
    return true;
}

/* how many of `of`'s parameters `written`, after `first` others, leaves to
   their default arguments (0: not known, of an expansion) */
uint16_t TemplateArgumentRules::defaulted_arguments(
    Template of, const ScratchFrame<SyntaxElement> &written, uint32_t first)
{
    for (SyntaxElement argument : written)
        if (argument.is(PreprocessingOpOrPunc::Ellipsis) ||
            syntax::expanded_type_id(argument).ellipsis)
            return 0;
    uint32_t given = first + written.size();
    if (given >= of.parameter_count())
        return 0;
    return static_cast<uint16_t>(of.parameter_count() - given);
}

/* [temp.arg]: the arguments `written` for `of`'s parameters, in order */
Checked TemplateArgumentRules::template_arguments(
    Template of, const ScratchFrame<SyntaxElement> &written, SyntaxElement at,
    ScratchFrame<TemplateArgument> *out, bool leading, uint32_t first)
{
    /* [temp.arg]/1: "The type and form of each template-argument
       specified in a template-id shall match the type and form specified
       for the corresponding parameter declared by the template in its
       template-parameter-list" */
    /* (the first `first` parameters' arguments are the last of `out`: a
       type-constraint's, [temp.param]/4) */
    TemplateRules templates(context);
    check_element(out->size() == first);
    uint32_t count = of.parameter_count();
    Optional<uint32_t> pack = of.first_pack();
    uint32_t i = first;
    /* an expansion was written where a parameter that is no pack is:
       which parameters the others match is known when it is expanded */
    bool unknown = false;
    uint32_t known = first;
    SyntaxElement expanded_at;
    ExpansionChecks checks(context);
    for (SyntaxElement argument : written) {
        SyntaxElement ellipsis;
        if (argument.is(PreprocessingOpOrPunc::Ellipsis)) {
            ellipsis = argument;
        } else {
            checks.begin();
            uint32_t at_parameter = i++;
            known++;
            if (pack && at_parameter > *pack) {
                auto taking = templates.parameter_of_argument(
                    of, at_parameter, context.location(argument));
                if (!taking)
                    return taking.failure();
                at_parameter = *taking;
            }
            if (!unknown && at_parameter >= count)
                return context.ill_formed(at, "temp.arg",
                                          "too many template arguments for "
                                          "template '{}'",
                                          of.name());
            if (Checked analysed = template_argument(of, at_parameter, argument,
                                                     unknown, *out);
                !analysed)
                return analysed;
            ellipsis = syntax::expanded_type_id(argument).ellipsis;
        }
        if (!ellipsis)
            continue;
        /* [temp.variadic]/5: an expansion, of the argument before the
           ellipsis */
        TemplateArgument expanded = out->back();
        if (!has_unexpanded_pack(context, expanded))
            return context.ill_formed(ellipsis, "temp.variadic",
                                      "pack expansion does not contain any "
                                      "unexpanded parameter packs");
        /* [ext:clang_builtin_templates]: a dedup pack of known types is
           its elements, matched to the parameters one by one */
        if (expanded.kind == TemplateArgumentKind::Type)
            if (auto dedup =
                    context.dedup_pack_of(context.bound_type(expanded.type))) {
                OwnedArray<TemplateArgument> elements;
                if (templates.dedup_elements(*dedup, elements)) {
                    out->truncate(out->size() - 1);
                    for (const TemplateArgument &one : elements)
                        out->append(one);
                    i += elements.size() - 1;
                    known += elements.size() - 1;
                    continue;
                }
            }
        checks.expanded(ellipsis, expanded);
        expanded.expansion = true;
        out->set(out->size() - 1, expanded);
        expanded_at = ellipsis;
        known--;
        unknown = unknown || !pack || i - 1 < *pack;
    }
    if (leading)
        return done;
    if (unknown) {
        /* ([impl.clang], CWG1430: these need to know) */
        if (of.is_concept())
            return context.ill_formed(expanded_at, "temp.arg",
                                      "pack expansion used as argument for "
                                      "non-pack parameter of concept");
        if (of.templated() == DeclarationKind::TypeAlias)
            return context.ill_formed(expanded_at, "temp.arg",
                                      "pack expansion used as argument for "
                                      "non-pack parameter of alias template");
        if (!pack && known > count)
            return context.ill_formed(at, "temp.arg",
                                      "too many template arguments for "
                                      "template '{}'",
                                      of.name());
        return done;
    }
    /* [temp.variadic]/3: the pack's elements, together */
    if (pack && out->size() >= *pack) {
        uint32_t end = out->size();
        auto length =
            templates.expanded_length(of, *pack, context.location(at));
        if (!length)
            return length.failure();
        if (*length) {
            if (out->size() < *pack + **length)
                return context.ill_formed(at, "temp.arg",
                                          "too few template arguments for "
                                          "template '{}'",
                                          of.name());
            end = *pack + **length;
        }
        OwnedArray<TemplateArgument> elements;
        for (uint32_t k = *pack; k < end; k++)
            elements.append((*out)[k]);
        OwnedArray<TemplateArgument> after;
        for (uint32_t k = end; k < out->size(); k++)
            after.append((*out)[k]);
        out->truncate(*pack);
        out->append(
            Specializations(context).pack({elements.data(), elements.size()}));
        for (const TemplateArgument &one : after)
            out->append(one);
    }
    /* [temp.arg]/4: "When default template-arguments are used, a
       template-argument list can be empty" */
    uint32_t errors = context.errors();
    auto complete = templates.defaulted(of, *out);
    if (context.errors() != errors)
        context.note(context.location(at),
                     "in instantiation of default argument for '{}' required "
                     "here",
                     of.name());
    if (!complete)
        return complete.failure();
    if (!*complete)
        return context.ill_formed(at, "temp.arg",
                                  "too few template arguments for "
                                  "template '{}'",
                                  of.name());
    return done;
}

Checked TemplateArgumentRules::after_template_keyword(Context &context,
                                                      SyntaxElement name)
{
    if (syntax::follows_template_keyword(name))
        return done;
    return context.ill_formed(name, "temp.names",
                              "use 'template' keyword to treat '{}' as a "
                              "dependent template name",
                              context.name(name));
}

Analysed<Type>
TemplateArgumentRules::written_member_name(Type qualifier,
                                           syntax::UnqualifiedName written)
{
    SyntaxElement id = written.name;
    /* [class.conv.fct]/1: a conversion-function-id's name is its type,
       kept as the name's one argument */
    if (!id.is_token() && ConversionFunctionId::accepts(id.kind())) {
        auto type = ConversionFunctionRules(rules).conversion_type(
            ConversionFunctionId(id));
        if (!type)
            return type.failure();
        std::array converted{TemplateArgument::of_type(*type)};
        TemplateArgument list =
            Specializations(context).pack({converted.data(), converted.size()});
        return context.dependent_name_type(qualifier,
                                           Name::conversion_function(),
                                           context.elements(list).index());
    }
    if (!id.is_identifier() &&
        !(!id.is_token() && OperatorFunctionId::accepts(id.kind()) &&
          ExpressionRules(context).names_function(id)))
        return context.not_yet(id, "expr.prim.id",
                               "a member named by this unqualified-id");
    Optional<SpecializationIndex> arguments;
    if (written.template_id) {
        auto given = dependent_arguments(written.arguments);
        if (!given)
            return given.failure();
        arguments = *given;
    }
    return context.dependent_name_type(qualifier, context.name(id), arguments);
}

Analysed<SpecializationIndex>
TemplateArgumentRules::dependent_arguments(SyntaxElement list,
                                           Optional<Template> of)
{
    ScratchFrame<SyntaxElement> written(context.scratch);
    template_argument_items(list, &written);
    ScratchFrame<TemplateArgument> analysed(context.scratch);
    ExpansionChecks checks(context);
    for (SyntaxElement argument : written) {
        SyntaxElement ellipsis;
        if (argument.is(PreprocessingOpOrPunc::Ellipsis)) {
            ellipsis = argument;
        } else {
            checks.begin();
            Optional<TemplateParameterKind> form;
            if (of) {
                auto i = TemplateRules(context).parameter_of_argument(
                    *of, analysed.size(), context.location(argument));
                if (!i)
                    return i.failure();
                if (*i < of->parameter_count())
                    form = of->parameter(*i).kind;
                /* (a value for a type parameter fails the instantiation's
                   deduction) */
                if (form == TemplateParameterKind::Type &&
                    argument.is_identifier()) {
                    auto as_written = written_form(context, argument);
                    if (as_written &&
                        *as_written == TemplateParameterKind::NonType)
                        form = as_written.value();
                }
            }
            if (Checked checked = template_argument(none_value, 0, argument,
                                                    true, analysed, form);
                !checked)
                return checked.failure();
            ellipsis = syntax::expanded_type_id(argument).ellipsis;
        }
        if (!ellipsis)
            continue;
        /* [temp.variadic]/5: an expansion, of the argument before the
           ellipsis */
        TemplateArgument expanded = analysed.back();
        if (!has_unexpanded_pack(context, expanded))
            return context.ill_formed(ellipsis, "temp.variadic",
                                      "pack expansion does not contain any "
                                      "unexpanded parameter packs");
        checks.expanded(ellipsis, expanded);
        expanded.expansion = true;
        analysed.set(analysed.size() - 1, expanded);
    }
    TemplateArgument made = Specializations(context).pack(analysed.span());
    return context.elements(made).index();
}

/* [ext:clang_later_edition_features] CWG2450: a braced-init-list initializes
   a non-type template-parameter of a type known here */
Checked TemplateArgumentRules::braced_template_argument(
    Optional<Template> of, uint32_t i, BracedInitList argument, bool unknown,
    ScratchFrame<TemplateArgument> &out)
{
    TemplateRules templates(context);
    Location where = context.location(argument);
    if (unknown)
        return context.not_yet(argument, "temp.arg.nontype",
                               "a braced-init-list as the argument of an "
                               "unknown template");
    Optional<uint32_t> element;
    if (of->parameter(i).pack)
        element = out.size() - i;
    auto type = templates.parameter_type(*of, i, out.span(), where, element);
    if (!type)
        return type.failure();
    if (!*type)
        return invalid_type(context, context.location(argument),
                            "temp.arg.nontype",
                            "a non-type template parameter's type "
                            "invalid with the arguments before it");
    Type to = **type;
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Temporary, .written = argument});
    /* [temp.arg.nontype]/1: "the type deduced for the variable x in the
       invented declaration T x = template-argument;" */
    bool deduced = static_cast<bool>(to.as_deduced_class());
    if (to.has_placeholder() && !deduced) {
        auto list = initialization.braced_list(argument);
        if (!list)
            return list.failure();
        auto found = PlaceholderRules(context).deduced_type(
            where, of->parameter(i).name.value_or(Name(0)), to, *list);
        if (!found)
            return found.failure();
        to = found->completed;
    }
    if (!deduced && to.is_dependent())
        return context.not_yet(argument, "temp.arg.nontype",
                               "a braced-init-list as the argument of a "
                               "parameter of a dependent type");
    auto value = initialization.list_initialize(to, argument, deduced);
    if (!value)
        return value.failure();
    if (deduced) {
        to = context.unqualified(value->type());
        if (to.is_dependent() || to.as_deduced_class())
            return context.not_yet(argument, "temp.arg.nontype",
                                   "a dependent braced-init-list as the "
                                   "argument of a class template's "
                                   "placeholder");
    }
    value = initialization.of_type(*value, to);
    if (!value)
        return value.failure();
    auto made = templates.non_type_argument(to, *value, where);
    if (!made)
        return made.failure();
    out.append(*made);
    return done;
}

Analysed<Optional<Type>>
TemplateArgumentRules::member_type_named(SyntaxElement written)
{
    auto named = names_member_type(context, written);
    if (!named)
        return named.failure();
    if (!*named)
        return Optional<Type>();
    auto [nested, identifier, template_id] =
        syntax::qualified_name(syntax::id_expression_in(written));
    if (template_id)
        identifier = template_id.template_id().name();
    auto type = rules.type_named_in(NestedNameSpecifier(nested), identifier,
                                    template_id, {});
    if (!type)
        return type.failure();
    return Optional<Type>(*type);
}

/* one template-argument, for `of`'s parameter `i` (`unknown`: for one not
   known yet, of no template perhaps), added to `out`, the ones before it */
Checked TemplateArgumentRules::template_argument(
    Optional<Template> of, uint32_t i, SyntaxElement argument, bool unknown,
    ScratchFrame<TemplateArgument> &out, Optional<TemplateParameterKind> as)
{
    TemplateParameterKind form{};
    if (as) {
        form = *as;
    } else if (unknown) {
        auto written = written_form(context, argument);
        if (!written)
            return written.failure();
        form = *written;
    } else {
        form = of->parameter(i).kind;
    }
    TemplateRules templates(context);
    /* [temp.arg]/2: X::T() is the type-id of a function type where X::T, which
       the grammar alone does not tell, is a type */
    Optional<Type> returned;
    if (auto called = syntax::called_without_arguments(argument)) {
        auto named = member_type_named(called);
        if (!named)
            return named.failure();
        returned = *named;
    }
    switch (form) {
    case TemplateParameterKind::Type: {
        /* [temp.arg]/2: "In a template-argument, an ambiguity between a
           type-id and an expression is resolved to a type-id" */
        /* (a keyword that is an expression by itself is one too) */
        bool literal =
            argument.is_token() &&
            (syntax_ambient->tokens[argument.token()].kind ==
                 TokenKind::Literal ||
             argument.is(StandardKeyword::True, StandardKeyword::False,
                         StandardKeyword::Nullptr, StandardKeyword::This));
        /* (a simple-template-id that is no type-id is a variable's, a
           function's or a concept's) */
        bool expression =
            literal || (!argument.is_token() &&
                        !cplusplus::TypeId::accepts(argument.kind()) &&
                        (SimpleTemplateId::accepts(argument.kind()) ||
                         !SimpleTypeSpecifier::accepts(argument.kind())));
        Optional<Type> member;
        if (returned) {
            if (Checked checked =
                    templates.returnable(context.location(argument), *returned);
                !checked)
                return checked.failure();
            member =
                context.function_type(*returned, context.parameters_start());
        } else if (expression && !literal) {
            auto named = member_type_named(argument);
            if (!named)
                return named.failure();
            member = *named;
        }
        if (expression && !member)
            return context.ill_formed(argument, "temp.arg.type",
                                      "template argument for template type "
                                      "parameter must be a type");
        Analysed<Type> type = Failed{Failure::Diagnosed};
        /* [ext:clang_vla]: clang's error for a variably modified one */
        BoundsCollector bounds(context);
        if (member)
            type = *member;
        else if (argument.is_token()) {
            Restore<Optional<Location>> whole(context.within.type_argument,
                                              context.location(argument));
            type = rules.simple_type_specifier(argument);
        } else
            type = rules.type_id(argument);
        if (!type)
            return type.failure();
        if (type->is_variably_modified())
            return context.ill_formed(argument, "ext:clang_vla",
                                      "variably modified type '{}' cannot be "
                                      "used as a template argument",
                                      *type);
        out.append(TemplateArgument::of_type(*type));
        return done;
    }
    case TemplateParameterKind::NonType: {
        /* [temp.arg]/2: "a type-id" wherever it may be one */
        if (returned || (!argument.is_token() &&
                         cplusplus::TypeId::accepts(argument.kind())))
            return context.ill_formed(argument, "temp.arg.nontype",
                                      "template argument for non-type "
                                      "template parameter must be an "
                                      "expression");
        if (argument.is(SyntaxKind::BracedInitList))
            return braced_template_argument(of, i, BracedInitList(argument),
                                            unknown, out);
        /* ([over.over]/1.8: "a non-type template-parameter" is a target) */
        auto value = ExpressionRules(context).operand_of_target(argument);
        if (!value)
            return value.failure();
        if (unknown) {
            out.append(
                TemplateArgument::of_expression(value->type(), value->index()));
            return done;
        }
        Location where = context.location(argument);
        Optional<uint32_t> element;
        if (of->parameter(i).pack)
            element = out.size() - i;
        auto type =
            templates.parameter_type(*of, i, out.span(), where, element);
        if (!type)
            return type.failure();
        if (!*type)
            return invalid_type(context, context.location(argument),
                                "temp.arg.nontype",
                                "a non-type template parameter's type "
                                "invalid with the arguments before it");
        auto made = templates.non_type_argument(**type, *value, where);
        if (!made)
            return made.failure();
        if (of->is_concept() && !element &&
            made->kind == TemplateArgumentKind::Value)
            context.written_values.append(
                {.position = i, .value = value->index()});
        out.append(*made);
        return done;
    }
    case TemplateParameterKind::Template:
        break;
    }
    auto named = template_template_argument(argument);
    if (!named)
        return named.failure();
    if (!unknown && named->kind == TemplateArgumentKind::Template) {
        Template parameter = context.parameter_template(of->parameter(i));
        TemplateRules::ParameterOuter outer{.of = *of, .earlier = out.span()};
        if (of->parameter(i).pack)
            outer.element = out.size() - i;
        Location where = context.location(argument);
        /* [temp.deduct]/8: a function template's is no candidate */
        if (of->templated() == DeclarationKind::Function) {
            auto matched = templates.matched_argument(
                *of, i, *named, outer.earlier, where, outer.element);
            if (!matched)
                return matched.failure();
            if (!*matched)
                return context.ill_formed(argument, "over.match",
                                          "no matching function for call to "
                                          "'{}'",
                                          of->name());
        } else if (Checked matches = templates.template_matches(
                       parameter, context.named_template(*named), where, outer,
                       {});
                   !matches) {
            return matches;
        }
    }
    out.append(*named);
    return done;
}

/* [temp.local]/1: "the injected-class-name can be used as a template-name
   or a type-name.  When it is used ... as the template-name in a
   template-id, it refers to the class template itself" */
Optional<Template> injected_template(Declaration found)
{
    if (auto of = found.as_template())
        return of;
    auto class_ = found.as_class();
    if (!class_)
        return none_value;
    /* (a specialization's, found as a member of it or of a class derived
       from it) */
    if (auto made = class_->specialization())
        return made->of();
    return class_->class_template();
}

/* [temp.names]/1: a simple-template-id whose template-name names a class
   template is a class: its specialization for the arguments
   ([temp.spec]/4), instantiated ([temp.inst]/2: when it is required to be
   complete; here when named) */
Analysed<Type>
TemplateArgumentRules::template_id_type(SimpleTemplateId written,
                                        Optional<AliasAlignment &> alias)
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
        return builtin_template_id(written);
    if (!found)
        return context.ill_formed(name, "temp.names", "no template named '{}'",
                                  context.name(name));
    if (!of)
        return context.ill_formed(name, "temp.names", "'{}' is not a template",
                                  context.name(name));
    if (Checked checked =
            AccessRules(context).accessible_found(name, *looked_up);
        !checked)
        return checked.failure();
    return template_id_type(written, *of, alias);
}

/* [temp.alias]/3: an alias template's pack argument's types, to hold
   valid (an expansion as the type of a function parameter pack) */
static void oblige_elements(Context &context, const TemplateArgument &pack)
{
    for (TemplateArgument element : context.elements(pack).arguments()) {
        if (element.kind != TemplateArgumentKind::Type)
            continue;
        Type type = context.bound_type(element.type);
        if (!type.is_dependent() || type.as_template_parameter())
            continue;
        if (element.expansion)
            type = context.pack_expansion(type);
        context.obligations.append({.type = type, .default_of = {}});
    }
}

Substituted<Type> TemplateRules::aliased_type(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at,
    Optional<AliasAlignment &> alias, Optional<Specialization> of_class)
{
    Optional<Declaration> pattern = of.pattern();
    if (!pattern)
        return context.not_yet(at, "temp.alias",
                               "an alias template used in its own "
                               "declaration");
    auto valid = alias_obligations_hold(of, arguments, at);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return Optional<Type>();
    Substitution substitution(context, at, of.depth(), arguments);
    substitution.empty_arrays = !context.is_trapping();
    substitution.alias_place = Declaration(of).where();
    (void)enclose(of, substitution);
    if (of_class)
        substitution.enclosing(static_cast<uint16_t>(of.depth() - 1),
                               *of_class);
    /* [impl.clang]: a closure type written in a member's is of the class, one
       in a namespace's of the function that names the alias */
    Scope in = context.scope();
    if (of.scope().kind() == ScopeKind::Class) {
        in = of.scope();
        substitution.member_alias = of;
    }
    EnteredScope around(context, in);
    /* [temp.alias]/2: "equivalent to the associated type obtained by
       substitution": of a member alias template whose expansion has a pack
       of its class too, known with the class's arguments; its template-id
       stands for it until then */
    substitution.partial = true;
    auto kept = [&](Substituted<Type> made) -> Substituted<Type> {
        if (!substitution.mixed)
            return made;
        return Optional<Type>(Specializations(context).written(of, arguments));
    };
    if (!alias)
        return kept(substitution.type(*pattern->as_type_alias()));
    auto made =
        kept(substitution.type_keeping(*pattern->as_type_alias(), *alias));
    if (made && !*alias)
        *alias = pattern->symbol_attributes().alias();
    return made;
}

bool TemplateRules::is_dependent(
    Template of, const ScratchFrame<TemplateArgument> &arguments) const
{
    bool dependent = of.scope().is_templated();
    for (TemplateArgument argument : arguments)
        dependent = dependent || context.is_dependent(argument);
    return dependent;
}

/* [ext:clang_builtin_templates]: a template-id of a builtin template, its
   arguments read by their written forms (__make_integer_seq's first is a
   template's name) */
Analysed<Type>
TemplateArgumentRules::builtin_template_id(SimpleTemplateId written)
{
    SimpleTemplateIdTemplateId id = written.template_id();
    SyntaxElement name = id.name();
    auto builtin =
        context.builtin_template(context.name(name), context.location(name));
    if (!builtin)
        return context.ill_formed(name, "temp.names", "no template named '{}'",
                                  context.name(name));
    BuiltinTemplate which = *context.builtin_template_of(*builtin);
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.arguments(), &items);
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (SyntaxElement argument : items) {
        SyntaxElement ellipsis;
        if (argument.is(PreprocessingOpOrPunc::Ellipsis)) {
            ellipsis = argument;
        } else if ((given.empty() &&
                    which == BuiltinTemplate::MakeIntegerSeq) ||
                   (given.size() < 2 && which == BuiltinTemplate::CommonType)) {
            auto named = template_template_argument(argument);
            if (!named)
                return named.failure();
            given.append(*named);
        } else {
            if (Checked checked =
                    template_argument(none_value, 0, argument, true, given);
                !checked)
                return checked.failure();
            ellipsis = syntax::expanded_type_id(argument).ellipsis;
        }
        if (!ellipsis)
            continue;
        TemplateArgument expanded = given.back();
        if (!has_unexpanded_pack(context, expanded))
            return context.ill_formed(ellipsis, "temp.variadic",
                                      "pack expansion does not contain any "
                                      "unexpanded parameter packs");
        expanded.expansion = true;
        given.set(given.size() - 1, expanded);
    }
    return TemplateRules(context).builtin_template_type(
        which, *builtin, given, context.location(written));
}

Analysed<Type> TemplateArgumentRules::template_id_type(
    SimpleTemplateId written, Template of, Optional<AliasAlignment &> alias,
    Optional<Optional<SpecializationIndex> &> written_as)
{
    uint32_t aligned_before = context.aligned_names;
    SimpleTemplateIdTemplateId id = written.template_id();
    if (of.templated() != DeclarationKind::Class &&
        of.templated() != DeclarationKind::TypeAlias)
        return context.ill_formed(
            written, "temp.names",
            "template name refers to non-type template '{}'", Declaration(of));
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
           is replaced, and [temp.alias]/2: what its own defining-type-id
           requires.  Dependent ones (on the arguments, or of a member of a
           template on the enclosing one's) are kept, as the specialization
           written, with the obligations of a declaration that keeps them,
           or for the instantiation of a member or a statement */
        bool constrained = TemplateRules::origin(of).constraint().has_value();
        if (constrained || TemplateRules::origin(of).obligation_count() != 0) {
            bool dependent = TemplateRules(context).is_dependent(of, analysed);
            bool saved = context.saves_checks && !context.constraint_observable;
            if (dependent && (context.collecting_obligations || saved)) {
                Context::Obliged asked{.type = Specializations(context).written(
                                           of, analysed.span()),
                                       .default_of = {}};
                if (context.collecting_obligations)
                    context.obligations.append(asked);
                else
                    context.saved_checks.append(asked);
            } else if (dependent && constrained) {
                return context.not_yet(written, "temp.names",
                                       "a constrained alias template with "
                                       "dependent arguments here");
            } else if (constrained) {
                if (Checked checked = TemplateRules(context).constraints_hold(
                        of, analysed.span(), context.location(written));
                    !checked)
                    return checked.failure();
            }
        }
        /* [temp.alias]/3: the arguments the type does not keep are still
           substituted into when deducing ([temp.deduct]/8) */
        if (context.collecting_obligations)
            for (TemplateArgument argument : analysed) {
                if (!context.is_dependent(argument))
                    continue;
                /* (a pack's elements alone, or an expansion of the
                   parameters: always valid) */
                if (argument.kind == TemplateArgumentKind::Pack) {
                    oblige_elements(context, argument);
                    continue;
                }
                /* (a value's expression, as its decltype: a default argument's
                   may be invalid) */
                if (argument.kind == TemplateArgumentKind::Expression) {
                    Expression value = context.expression(*argument.dependent);
                    if (value.kind() != ExpressionKind::TemplateParameterValue)
                        context.obligations.append(
                            {.type = context.dependent_decltype(value),
                             .default_of = {}});
                    continue;
                }
                if (argument.kind != TemplateArgumentKind::Type)
                    continue;
                Type type = context.bound_type(argument.type);
                if (type.as_template_parameter())
                    continue;
                context.obligations.append({.type = type, .default_of = {}});
            }
        /* ([temp.alias]/2: clang's keeps an argument's typedef-name, the
           arguments here canonical) */
        if (context.aligned_names != aligned_before)
            return context.not_yet(written, "temp.alias",
                                   "an alias template's argument of a "
                                   "typedef-name of another alignment");
        if (Checked usable =
                available(context, context.location(written), *pattern);
            !usable)
            return usable.failure();
        AliasAlignment named;
        auto aliased = TemplateRules(context).aliased_type(
            of, analysed.span(), context.location(written), named);
        if (alias)
            *alias = named;
        if (!aliased)
            return aliased.failure();
        /* (clang's place: the type-id that is invalid) */
        if (!*aliased) {
            DiagnosticText otherwise;
            context.format(otherwise,
                           "'{}' invalid with these template arguments",
                           of.name());
            Failed failed = invalid_type(context, Declaration(of).where(),
                                         "temp.alias", otherwise.text());
            context.note(context.location(written),
                         "in instantiation of template type alias '{}' "
                         "requested here",
                         of.name());
            return failed;
        }
        if (TemplateRules(context).loses_pack(**aliased, analysed.span()))
            return Specializations(context).written(of, analysed.span());
        if (!(*aliased)->is_dependent())
            for (TemplateArgument argument : analysed)
                context.alias_folded =
                    context.alias_folded || context.is_dependent(argument);
        if (context.keeps_aliases && context.alias_folded &&
            !(*aliased)->is_dependent() &&
            TemplateRules(context).is_dependent(of, analysed))
            return context.type_transformation(
                TypeTransformation::AliasNamed,
                Specializations(context).written(of, analysed.span()));
        if (written_as && (*aliased)->is_dependent())
            *written_as = Specializations(context)
                              .written(of, analysed.span())
                              .as_dependent_specialization();
        context.alias_named = of.index();
        return **aliased;
    }
    context.alias_named = none_value;
    /* [temp.arg.template]: a template template-parameter's, dependent */
    if (of.parameter_position()) {
        if (Checked checked = TemplateRules(context).parameter_constraints_hold(
                of, analysed, context.location(written));
            !checked)
            return checked.failure();
        return Specializations(context).written(of, analysed.span());
    }
    uint16_t left_out = defaulted_arguments(of, items);
    if (TemplateRules(context).is_dependent(of, analysed)) {
        Type named =
            TemplateRules(context).dependent_class(of, analysed.span());
        Specializations(context).left_out(named, left_out);
        return named;
    }
    auto made = TemplateRules(context).class_specialization(
        of, analysed.span(), context.location(written));
    if (!made)
        return made.failure();
    if (Checked usable = available(context, context.location(written), *made);
        !usable)
        return usable.failure();
    Specializations(context).left_out(Type::of_class(*made), left_out);
    return Type::of_class(*made);
}

/* [temp.alias]/2, [temp.variadic]/5: an alias template's type that names
   none of the packs its arguments do is kept as the specialization written,
   what expands it finding them there */
bool TemplateRules::loses_pack(Type aliased,
                               CheckedSpan<const TemplateArgument> arguments)
{
    if (has_unexpanded_pack(context, aliased))
        return false;
    uint32_t expanded = 0;
    for (TemplateArgument argument : arguments)
        expanded +=
            static_cast<uint32_t>(has_unexpanded_pack(context, argument));
    return expanded != 0;
}

} // namespace cplusplus::sema2
