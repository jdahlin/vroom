/*
 * template-template.cpp: template template-parameters ([temp.param]/1) and
 * their arguments ([temp.arg.template]).
 *
 * A template template-parameter is a class template of its own parameters
 * with no pattern, known by its position; its template-ids are dependent
 * types.  Substituted, they are its argument's template-ids, their
 * arguments arranged among that template's parameters (its defaults and
 * packs, [temp.arg.template]/3).
 */
#include "../../syntax/packs.h"
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../declaration/declarations.h"
#include "../../context/specializations.h"
#include "../../context/unexpanded.h"
#include "constraint-expressions.h"
#include "constraint-order.h"
#include "template-arguments.h"
#include "template-parameters.h"
#include "templates.h"

namespace cplusplus::sema2
{

static Failed no_class_template(Context &context, SyntaxElement written)
{
    return context.ill_formed(written, "temp.arg.template",
                              "template argument for template template "
                              "parameter must be a class template or type "
                              "alias template");
}

/* [temp.arg.template]/1: "A template-argument for a template
   template-parameter shall be the name of a class template or an alias
   template, expressed as id-expression." */
Analysed<TemplateArgument>
TemplateArgumentRules::template_template_argument(SyntaxElement written)
{
    SyntaxElement name = syntax::id_expression_in(written);
    Optional<Declaration> found;
    if (name.is_identifier()) {
        auto looked_up =
            NameLookup(context).unqualified(context.name(name), name);
        if (!looked_up)
            return looked_up.failure();
        found = looked_up->first();
        if (!found && context.builtin_template(context.name(name),
                                               context.location(name)))
            return context.not_yet(name, "lex.name",
                                   "a builtin template of the "
                                   "implementation");
    } else if (!name.is_token() && !SimpleTemplateId::accepts(name.kind())) {
        auto [nested, identifier, template_id] = syntax::qualified_name(name);
        /* (N::A<int> names a class, N::operator+ functions) */
        if (!nested || !identifier)
            return no_class_template(context, written);
        auto region = qualifier(context, NestedNameSpecifier(nested));
        if (!region)
            return region.failure();
        /* [temp.dep]: what it names is known at instantiation;
           [temp.names]/4: only with template does it name a template */
        if (region->dependent &&
            !syntax::template_keyword_before(name, identifier))
            return no_class_template(context, written);
        if (region->dependent)
            return TemplateArgument::of_dependent_template(
                context.dependent_name_type(*region->dependent,
                                            context.name(identifier)));
        auto looked_up = QualifiedNameRules(context).lookup(
            *region->region, context.name(identifier), identifier);
        if (!looked_up)
            return looked_up.failure();
        if (looked_up->empty())
            return not_found_in(context, identifier, *region->region, "member");
        found = looked_up->first();
        bool template_ = syntax::template_keyword_before(name, identifier);
        if (Checked checked = rules.no_constructor_name(
                identifier, *region->region, *looked_up,
                {.template_name = template_, .template_ = template_});
            !checked)
            return checked.failure();
    }
    Optional<Template> of;
    if (found)
        of = injected_template(*found);
    if (!of || of->is_concept() ||
        (of->templated() != DeclarationKind::Class &&
         of->templated() != DeclarationKind::TypeAlias))
        return no_class_template(context, written);
    return TemplateArgument::of_template(of->index());
}

Analysed<Template> Substitution::parameter_template(Template written)
{
    ScratchFrame<TemplateParameter> own(context.scratch);
    bool changed = false;
    for (TemplateParameter parameter : written.parameters()) {
        TemplateParameter before = parameter;
        if (parameter.kind == TemplateParameterKind::NonType) {
            auto made = type(context.bound_type(parameter.type));
            if (!made)
                return made.failure();
            if (*made)
                parameter.type = (*made)->stored();
        }
        if (parameter.kind == TemplateParameterKind::Template &&
            !parameter.pack) {
            auto made =
                parameter_template(context.parameter_template(parameter));
            if (!made)
                return made.failure();
            parameter.template_ = made->index();
        }
        changed = changed || parameter.type != before.type ||
                  parameter.template_ != before.template_;
        own.append(parameter);
    }
    if (!changed)
        return written;
    Declaration as(written);
    Template made = context.declare_template_parameter(
        as.where(), as.name(), own, *written.parameter_position());
    made.constrain(context, written.constraints());
    return made;
}

Checked Substitution::instantiate_head(TemplateParameter &parameter)
{
    if (parameter.kind == TemplateParameterKind::Type)
        return done;
    bool of_type = parameter.kind == TemplateParameterKind::NonType;
    UnexpandedPacks named;
    Type pattern = Type::fundamental(FundamentalType::Void);
    if (of_type) {
        auto expansion = context.bound_type(parameter.type).as_pack_expansion();
        if (!expansion)
            return done;
        pattern = *expansion;
        unexpanded_packs(context, pattern, named);
    } else {
        if (parameter.pack)
            unexpanded_in_head(context, context.parameter_template(parameter),
                               named);
        if (named.empty()) {
            auto made =
                parameter_template(context.parameter_template(parameter));
            if (!made)
                return made.failure();
            parameter.template_ = made->index();
            return done;
        }
    }
    auto expanding = expansion(named);
    if (!expanding)
        return expanding.failure();
    if (expanding->state != Expansion::State::Made)
        return done;
    OwnedArray<TemplateArgument> elements;
    for (uint32_t i = 0; i < expanding->count; i++) {
        Restore<Optional<uint32_t>> at(element, i);
        if (of_type) {
            auto made = type(pattern);
            if (!made)
                return made.failure();
            if (!*made)
                return done;
            elements.append(TemplateArgument::of_type(**made));
            continue;
        }
        auto made = parameter_template(context.parameter_template(parameter));
        if (!made)
            return made.failure();
        elements.append(TemplateArgument::of_template(made->index()));
    }
    parameter.expanded = Specializations(context)
                             .pack({elements.data(), elements.size()})
                             .pack();
    return done;
}

/* the type of `outer`'s template template-parameter's own parameter
   `parameter` with the arguments given before it (none: invalid with them) */
Substituted<Type>
TemplateRules::matched_type(const TemplateParameter &parameter,
                            const ParameterOuter &outer, Location at)
{
    Type type = context.bound_type(parameter.type);
    if (!outer.of || !type.is_dependent())
        return Optional<Type>(type);
    Substitution substitution(context, at, outer.of->depth(), outer.earlier);
    (void)enclose(*outer.of, substitution);
    Restore<Optional<uint32_t>> element(substitution.element, outer.element);
    return substitution.type(type);
}

/* [temp.arg.template]/4: the template-argument that names `mine`, a
   parameter of a template template-parameter, of type `type` */
TemplateArgument TemplateRules::named_parameter(const TemplateParameter &mine,
                                                Type type)
{
    if (mine.kind == TemplateParameterKind::Template)
        return TemplateArgument::of_template(
            context.parameter_template(mine).index());
    if (mine.kind == TemplateParameterKind::Type)
        return TemplateArgument::of_type(
            context.template_parameter_type(mine.position));
    if (type.has_placeholder())
        type = context.dependent_type();
    Expression named =
        new (context) TemplateParameterValueNode(mine.where, mine, type);
    return TemplateArgument::of_expression(named.type(), named.index());
}

/* [impl.clang]: whether `type` is a pointer to a placeholder (auto *) */
static bool points_to_placeholder(Type type)
{
    return type.as_pointer() && type.has_placeholder();
}

/* [temp.arg.template]/4: `mine`, of a template template-parameter, is an
   argument for `theirs`, the non-type parameter `i` of `a`; the argument */
Analysed<TemplateArgument>
TemplateRules::matched_non_type(const TemplateParameter &mine, Template a,
                                uint32_t i, const MatchedArguments &matched,
                                Location at)
{
    Location where = mine.where;
    auto from = matched_type(mine, matched.of_parameter, at);
    if (!from)
        return from.failure();
    auto to = parameter_type(a, i, matched.given.span(), at, matched.element);
    if (!to)
        return to.failure();
    if (*to && (*to)->is_dependent()) {
        TemplateParameter theirs = a.parameter(i);
        theirs.type = (*to)->stored();
        to = matched_type(theirs, matched.of_argument, at);
        if (!to)
            return to.failure();
    }
    if (!*from || !*to)
        return context.ill_formed(where, "temp.arg.template",
                                  "a template parameter's type invalid with "
                                  "the arguments before it");
    TemplateArgument argument = named_parameter(mine, **from);
    Type stripped = context.unqualified(**from);
    if (auto reference = stripped.as_reference())
        stripped = reference->referred();
    if (stripped.has_placeholder()) {
        if (points_to_placeholder(**to) && !stripped.as_pointer())
            return context.ill_formed(
                where, "temp.arg.template",
                "non-type template parameter with type '{}' has incompatible "
                "initializer of type '{}'",
                **to, stripped);
        return argument;
    }
    if (stripped.is_dependent())
        return argument;
    /* [dcl.init.list]/7: "from an integer type ... to an integer type that
       cannot represent all the values of the original type" */
    if (stripped.is_integral() && (*to)->is_integral() &&
        !context.represents_all((*to)->fundamental_type(),
                                stripped.fundamental_type(),
                                context.width(stripped.fundamental_type())))
        return context.ill_formed(where, "temp.arg.template",
                                  "non-type parameter of template template "
                                  "parameter cannot be narrowed from type "
                                  "'{}' to '{}'",
                                  stripped, **to);
    return non_type_argument(**to, argument_expression(argument, where), where);
}

/* (clang's words) */
static Failed other_kind(Context &context, Location at,
                         const TemplateParameter &mine,
                         TemplateParameterKind theirs)
{
    switch (theirs) {
    case TemplateParameterKind::Type:
        if (mine.kind == TemplateParameterKind::Template)
            return context.ill_formed(at, "temp.arg.template",
                                      "use of a template template parameter "
                                      "requires template arguments");
        return context.ill_formed(at, "temp.arg.template",
                                  "template argument for template type "
                                  "parameter must be a type");
    case TemplateParameterKind::NonType:
        return context.ill_formed(at, "temp.arg.template",
                                  "template argument for non-type template "
                                  "parameter must be an expression");
    case TemplateParameterKind::Template:
        break;
    }
    return context.ill_formed(at, "temp.arg.template",
                              "template argument for template template "
                              "parameter must be a class template or type "
                              "alias template");
}

static Failed argument_count(Context &context, Location at, Template a,
                             const char *how)
{
    return context.ill_formed(at, "temp.arg.template",
                              "too {} template arguments for class template "
                              "'{}'",
                              how, Declaration(a).name());
}

/* [temp.arg.template]/3: "A template-argument matches a template
   template-parameter P when P is at least as specialized as the
   template-argument A": the parameters of P are arguments A can be given
   (/4), position by position */
Checked TemplateRules::template_matches(Template p, Template a, Location at,
                                        ParameterOuter of_parameter,
                                        ParameterOuter of_argument)
{
    if (Declaration(p) == Declaration(a))
        return done;
    /* /3: "In this comparison, if P is unconstrained, the constraints on A
       are not considered" */
    if (p.constraint() &&
        !ConstraintOrder(context).at_least_as_constrained(p, origin(a))) {
        for (TemplateParameter parameter : p.parameters())
            if (parameter.pack)
                return context.not_yet(at, "temp.arg.template",
                                       "a constrained template "
                                       "template-argument for a parameter "
                                       "with a pack");
        return context.ill_formed(at, "temp.arg.template",
                                  "template template argument '{}' is more "
                                  "constrained than template template "
                                  "parameter '{}'",
                                  Declaration(a).name(), Declaration(p).name());
    }
    MatchedArguments matched(context.scratch, of_parameter, of_argument);
    uint32_t i = 0;
    for (TemplateParameter parameter : p.parameters()) {
        bool more = true;
        while (more) {
            /* "When P's template-parameter-list contains a template
               parameter pack, the template parameter pack will match zero
               or more template parameters or template parameter packs in
               the template-parameter-list of A with the same type and
               form" */
            if (i >= a.parameter_count()) {
                if (!parameter.pack)
                    return argument_count(context, at, a, "many");
                break;
            }
            TemplateParameter theirs = a.parameter(i);
            if (theirs.kind != parameter.kind)
                return other_kind(context, parameter.where, parameter,
                                  theirs.kind);
            TemplateArgument argument = named_parameter(
                parameter, Type::fundamental(FundamentalType::Void));
            if (theirs.kind == TemplateParameterKind::NonType) {
                auto made = matched_non_type(parameter, a, i, matched, at);
                if (!made)
                    return made.failure();
                argument = *made;
            }
            if (theirs.kind == TemplateParameterKind::Template)
                if (Checked inner = template_matches(
                        context.parameter_template(theirs),
                        context.parameter_template(parameter), parameter.where,
                        {.of = a, .earlier = matched.given.span()},
                        of_parameter);
                    !inner)
                    return inner;
            /* (a pack of A's takes every argument from here on) */
            if (theirs.pack) {
                matched.element = matched.element.value_or(0) + 1;
                break;
            }
            matched.given.append(argument);
            i++;
            more = parameter.pack;
        }
    }
    /* /3's example: the rest of A's parameters have default arguments */
    for (; i < a.parameter_count(); i++) {
        TemplateParameter parameter = a.parameter(i);
        if (!parameter.pack && !parameter.default_argument)
            return argument_count(context, at, a, "few");
        context.uses_default(parameter);
    }
    return done;
}

/* [temp.param]/1:
 *
 *     type-parameter:
 *         template-head type-parameter-key '...'_opt identifier_opt
 *         template-head type-parameter-key identifier_opt '=' id-expression
 */
Checked TemplateParameterRules::template_template_parameter(
    syntax::TypeParameter written, TemplateParameter parameter,
    ScratchFrame<TemplateParameter> *parameters)
{
    Name name(0);
    if (parameter.name)
        name = *parameter.name;
    Scope around = context.scope();
    /* [temp.local]/6, [temp.param]/8: its own parameters, one level in */
    EnteredScope earlier(context,
                         context.template_parameter_scope(*parameters));
    {
        ScratchFrame<TemplateParameter> own(context.scratch);
        Restore<bool> expanded(context.within.in_expanded_head,
                               context.within.in_expanded_head ||
                                   parameter.pack);
        if (Checked head = template_head(written.template_head(), &own); !head)
            return head;
        /* [temp.param]/14 (of "a primary class template") */
        uint32_t last = own.size();
        for (uint32_t i = 0; i + 1 < last; i++)
            if (own[i].pack)
                return context.ill_formed(own[i].where, "temp.param",
                                          "a template parameter pack that is "
                                          "not the last template parameter");
        EnteredScope inner(context, context.template_parameter_scope(own));
        if (Checked defaults = default_arguments(
                written.template_head().template_parameter_list(), &own);
            !defaults)
            return defaults;
        TemplateConstraints constraints;
        if (Checked constrained = ConstraintRules(rules).head_constraints(
                written.template_head(), own, constraints);
            !constrained)
            return constrained;
        EnteredScope outside(context, around);
        Template made = context.declare_template_parameter(
            parameter.where, name, own, parameter.position);
        made.constrain(context, constraints);
        parameter.template_ = made.index();
    }
    parameters->append(parameter);
    return done;
}

} // namespace cplusplus::sema2
