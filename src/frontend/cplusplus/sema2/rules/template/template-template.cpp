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
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../declaration/declarations.h"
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
        if (!found && context.is_reserved(context.name(name)))
            return context.not_yet(name, "lex.name",
                                   "a builtin template of the "
                                   "implementation");
    } else if (!name.is_token() && !SimpleTemplateId::accepts(name.kind())) {
        auto [nested, identifier] = syntax::qualified_name(name);
        if (!nested)
            return no_class_template(context, written);
        if (!identifier)
            return context.not_yet(written, "temp.arg.template",
                                   "this template template-argument");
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

/* [temp.arg.template]/3: "A template-argument matches a template
   template-parameter P when P is at least as specialized as the
   template-argument A": whether the arguments P's parameters are can be
   A's (/4), position by position */
Analysed<bool> TemplateRules::template_matches(Template p, Template a,
                                               Location at)
{
    if (Declaration(p) == Declaration(a))
        return true;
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
        return false;
    }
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
                    return false;
                break;
            }
            TemplateParameter theirs = a.parameter(i);
            if (theirs.kind != parameter.kind)
                return parameter.pack && theirs.default_argument.has_value();
            if (theirs.kind == TemplateParameterKind::NonType) {
                Type mine = context.bound_type(parameter.type);
                Type other = context.bound_type(theirs.type);
                /* (a placeholder is any type's, matched when the template
                   is given its arguments, [temp.arg.template]/4) */
                bool placeholder =
                    mine.has_placeholder() || other.has_placeholder();
                if (!placeholder && !mine.is_dependent() &&
                    !other.is_dependent() &&
                    !(mine.unqualified() == other.unqualified()))
                    return false;
                if (!placeholder &&
                    mine.is_dependent() != other.is_dependent() &&
                    !other.unqualified().as_template_parameter())
                    return context.not_yet(at, "temp.arg.template",
                                           "a non-type parameter of this "
                                           "dependent type compared");
            }
            if (theirs.kind == TemplateParameterKind::Template) {
                auto inner =
                    template_matches(context.parameter_template(theirs),
                                     context.parameter_template(parameter), at);
                if (!inner || !*inner)
                    return inner;
            }
            /* (a pack of A's takes every argument from here on) */
            if (theirs.pack)
                break;
            i++;
            more = parameter.pack;
        }
    }
    /* /3's example: the rest of A's parameters have default arguments */
    for (; i < a.parameter_count(); i++)
        if (!a.parameter(i).pack && !a.parameter(i).default_argument)
            return false;
    return true;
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
        if (Checked head = template_head(written.template_head(), &own); !head)
            return head;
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
