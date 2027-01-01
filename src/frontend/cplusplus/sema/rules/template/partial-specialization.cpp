/*
 * sema: [temp.class.spec] partial specializations of class and variable
 * templates ([temp.pre]/8: of either): their declarations, and which one a specialization is instantiated from
 * ([temp.class.spec.match], [temp.class.order]).
 *
 * A partial specialization is a template of its own ([temp.class.spec]/2)
 * that no lookup finds: its arguments are kept as the primary template's
 * template-id, dependent on its parameters.  It matches a specialization's
 * arguments when its parameters are deduced from them and substituting
 * them into that template-id gives the specialization again.
 */
module;

#include <ranges>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_template;
import :rules_basic;
import :rules_class;
import :rules_declaration;
import :context;
import :rules_overload;

extern "C++" {

namespace cplusplus::sema
{

/* (an array's elements in place: read before it grows) */
static CheckedSpan<const TemplateArgument>
arguments_of(const OwnedArray<TemplateArgument> &a)
{
    if (a.empty())
        return {};
    return {a.data(), a.size()};
}

/* [temp.deduct.type]/8: the parameters of `depth` that a type or template
   argument names in a deduced context, marked in `used` (a DependentName's
   qualifier is a non-deduced context, /5.1) */
static void deducible(const Context &context, const TemplateArgument &argument,
                      uint16_t depth, OwnedArray<bool> &used);

/* [temp.deduct.type]/9: "If the template argument list of P contains a pack
   expansion that is not the last template argument, the entire template
   argument list is a non-deduced context." */
static bool expands_before_the_last(const Context &context,
                                    Specialization written)
{
    bool expanded = false;
    for (TemplateArgument argument : written.arguments()) {
        if (expanded)
            return true;
        if (argument.kind != TemplateArgumentKind::Pack) {
            expanded = argument.expansion;
            continue;
        }
        for (TemplateArgument element :
             context.elements(argument).arguments()) {
            if (expanded)
                return true;
            expanded = element.expansion;
        }
    }
    return false;
}

static void deducible(TemplateParameterPosition position, uint16_t depth,
                      OwnedArray<bool> &used)
{
    if (position.depth == depth && position.index < used.size())
        used[position.index] = true;
}

static void deducible(const Context &context, Type type, uint16_t depth,
                      OwnedArray<bool> &used)
{
    if (auto pattern = type.as_pack_expansion()) {
        deducible(context, *pattern, depth, used);
        return;
    }
    if (auto function = type.as_function_type()) {
        deducible(context, function->return_type(), depth, used);
        if (function->qualifiers().dependent_noexcept) {
            Expression of = context.expression(function->dependent_exception());
            if (of.is_parameter_alone())
                deducible(of.template_parameter(), depth, used);
        }
        /* [temp.deduct.type]/5.7: a function parameter pack that is not the
           last is a non-deduced context */
        Optional<Type> expansion;
        for (Type parameter : function->parameter_types()) {
            expansion = none_value;
            if (parameter.as_pack_expansion())
                expansion = parameter;
            else
                deducible(context, parameter, depth, used);
        }
        if (expansion)
            deducible(context, *expansion, depth, used);
        return;
    }
    if (auto array = type.as_array()) {
        deducible(context, array->element(), depth, used);
        if (!array->has_dependent_bound())
            return;
        Expression bound = context.expression(array->dependent_bound());
        /* [temp.deduct.type]/14: "The type of N in the type T[N] is
           std::size_t", which the parameter's type is deduced from */
        if (bound.is_parameter_alone()) {
            deducible(bound.template_parameter(), depth, used);
            deducible(context, bound.type(), depth, used);
        }
        return;
    }
    /* [ext:clang_ext_vector_type]: T and N of an extended vector's; of
       vector_size T alone ([impl.clang]) */
    if (type.is_dependent_bit_int()) {
        Expression width = context.expression(type.bit_int_width_expression());
        if (width.is_parameter_alone())
            deducible(width.template_parameter(), depth, used);
        return;
    }
    if (auto vector = type.as_vector()) {
        deducible(context, vector->element(), depth, used);
        if (!vector->has_dependent_size() || !vector->is_extended())
            return;
        Expression lanes = context.expression(vector->dependent_size());
        if (lanes.is_parameter_alone() &&
            lanes.template_parameter().depth == depth &&
            lanes.template_parameter().index < used.size())
            used[lanes.template_parameter().index] = true;
        return;
    }
    if (auto position = type.as_template_parameter()) {
        deducible(*position, depth, used);
        return;
    }
    if (auto member = type.as_member_pointer()) {
        deducible(context, member->class_type(), depth, used);
        deducible(context, member->member_type(), depth, used);
        return;
    }
    if (auto pointer = type.as_pointer()) {
        deducible(context, pointer->pointee(), depth, used);
        return;
    }
    if (auto reference = type.as_reference()) {
        deducible(context, reference->referred(), depth, used);
        return;
    }
    if (auto written = type.as_dependent_specialization()) {
        Specialization s = context.specialization(*written);
        if (auto position = s.of().parameter_position())
            deducible(*position, depth, used);
        if (expands_before_the_last(context, s))
            return;
        for (TemplateArgument argument : s.arguments())
            deducible(context, argument, depth, used);
    }
}

static void deducible(const Context &context, const TemplateArgument &argument,
                      uint16_t depth, OwnedArray<bool> &used)
{
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        deducible(context, context.bound_type(argument.type), depth, used);
        return;
    case TemplateArgumentKind::Value:
        return;
    case TemplateArgumentKind::Expression: {
        /* ([temp.deduct.type]/13: the parameter's own type too) */
        Expression e = context.expression(*argument.dependent);
        if (!e.is_parameter_alone())
            return;
        deducible(e.template_parameter(), depth, used);
        deducible(context, e.type(), depth, used);
        return;
    }
    /* [temp.deduct.type]/5: non-deduced */
    case TemplateArgumentKind::DependentTemplate:
        return;
    case TemplateArgumentKind::Template:
        if (auto position =
                context.named_template(argument).parameter_position())
            deducible(*position, depth, used);
        return;
    case TemplateArgumentKind::Pack:
        for (TemplateArgument element : context.elements(argument).arguments())
            deducible(context, element, depth, used);
        return;
    }
}

/* a template-argument that is the identifier of a non-type parameter, or a
   type or template */
static bool names_parameter(const Context &context,
                            const TemplateArgument &argument)
{
    if (argument.kind == TemplateArgumentKind::Value)
        return false;
    if (argument.kind != TemplateArgumentKind::Expression)
        return true;
    return context.expression(*argument.dependent)
               .without_conversions()
               .kind() == ExpressionKind::TemplateParameterValue;
}

/* the placeholder types of the two template-heads' non-type parameters are
   the same: `auto *` is not `auto **` */
static bool same_placeholders(const Context &context, Template earlier,
                              CheckedSpan<const TemplateParameter> parameters)
{
    if (earlier.parameter_count() != parameters.size())
        return true;
    for (uint32_t i = 0; i < parameters.size(); i++) {
        TemplateParameter parameter = earlier.parameter(i);
        if (parameter.kind != TemplateParameterKind::NonType ||
            parameters[i].kind != TemplateParameterKind::NonType)
            continue;
        Type before = context.bound_type(parameter.type);
        Type now = context.bound_type(parameters[i].type);
        if (before.has_placeholder() && now.has_placeholder() &&
            !(before == now))
            return false;
    }
    return true;
}

bool TemplateRules::own_arguments(
    uint16_t of_depth, uint32_t count,
    CheckedSpan<const TemplateArgument> arguments) const
{
    if (arguments.size() != count)
        return false;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        auto named = bare_parameter(context, arguments[i]);
        TemplateParameterPosition own{.depth = of_depth,
                                      .index = static_cast<uint16_t>(i),
                                      .pack = arguments[i].kind ==
                                              TemplateArgumentKind::Pack};
        if (!named || !(*named == own))
            return false;
    }
    return true;
}

/* whether each of `arguments`, `of`'s, is one of `parameters` by itself, no
   two the same, a non-type one of the type `of` declares: then the primary
   template's own arguments match them */
static bool
distinct_parameters(Context &context, Template of,
                    const ScratchFrame<TemplateParameter> &parameters,
                    CheckedSpan<const TemplateArgument> arguments)
{
    if (parameters.empty() || arguments.size() != of.parameter_count())
        return false;
    OwnedArray<bool> seen;
    for (uint32_t i = 0; i < parameters.size(); i++)
        seen.append(false);
    uint32_t next = 0;
    for (TemplateArgument argument : arguments) {
        TemplateParameter declared = of.parameter(next++);
        auto named = bare_parameter(context, argument);
        if (!named || named->depth != parameters[0].position.depth ||
            seen[named->index])
            return false;
        if (declared.kind == TemplateParameterKind::NonType &&
            TemplateRules(context).equivalent(
                context.bound_type(declared.type),
                context.bound_type(parameters[named->index].type)) !=
                Equivalence::Same)
            return false;
        seen[named->index] = true;
    }
    return true;
}

/*
 * [temp.class.spec]/1: "A template declaration in which the class
 * template name is a simple-template-id is a partial specialization of
 * the class template named in the simple-template-id"; its definition is
 * the class its instantiations are made from.
 */
Checked SpecializationRules::partial_class_specialization(
    syntax::ClassSpecifier written, SimpleTemplateId id,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, SyntaxElement among)
{
    auto of = specialized_template(id, DeclarationKind::Class);
    if (!of)
        return of.failure();
    if (Checked checked = may_specialize(id, *of); !checked)
        return checked;
    auto key = class_key(syntax::class_key(written.class_head()));
    if (!key)
        return context.not_yet(written, "class.pre", "this class-head");
    auto declared = partial_specialization(*of, id, parameters, constraints);
    if (!declared)
        return declared.failure();
    /* [temp.class.spec]/2: a distinct template, defined by the
       class-specifier, in the parameters' region */
    Class pattern = context.declare_hidden_class(
        context.scope(), context.location(id), of->name(), *key);
    declared->set_pattern(context, pattern);
    AttributeEffects effects;
    if (Checked checked =
            ClassRules(rules, place)
                .class_attributes(written, effects, *declared, among);
        !checked)
        return checked;
    pattern.add_symbol_attributes(context, effects.symbol);
    auto defined = ClassRules(rules, place).class_body(written, pattern);
    if (!defined)
        return defined.failure();
    return done;
}

/* the template `id` names, whose specializations are of `kind` */
Analysed<Template>
SpecializationRules::specialized_template(SimpleTemplateId id,
                                          DeclarationKind kind)
{
    SyntaxElement name_written = id.template_id().name();
    Name name = context.name(name_written);
    auto found = NameLookup(context).unqualified(name, name_written);
    if (!found)
        return found.failure();
    Optional<Template> of;
    for (Declaration d : *found)
        if (!of)
            of = d.as_template();
    if (of && of->templated() == kind && !of->is_concept())
        return *of;
    if (kind == DeclarationKind::Variable)
        return context.ill_formed(name_written, "temp.names",
                                  "'{}' is not a variable template", name);
    return context.ill_formed(name_written, "temp.names",
                              "'{}' is not a class template", name);
}

/* [temp.class.spec]/9: "The template parameter list of a
   specialization shall not contain default template argument
   values." */
static Checked
no_default_arguments(Context &context,
                     const ScratchFrame<TemplateParameter> &parameters,
                     const char *kind)
{
    Failures defaulted;
    for (TemplateParameter parameter : parameters) {
        if (parameter.default_argument)
            defaulted.add(context.ill_formed(
                *parameter.default_argument, "temp.class.spec",
                "default template argument in a {} template partial "
                "specialization",
                kind));
    }
    if (defaulted)
        return defaulted.failed();
    return done;
}

/* [temp.class.spec]/9.1: "The type of a template parameter corresponding to
   a specialized non-type argument shall not be dependent on a parameter of
   the specialization." (clang: nor the argument's own) */
static Checked
nontypes_independent(Context &context, SimpleTemplateId id,
                     CheckedSpan<const TemplateArgument> arguments)
{
    for (TemplateArgument argument : arguments) {
        if (argument.kind != TemplateArgumentKind::Expression)
            continue;
        Expression e = context.expression(*argument.dependent);
        while (e.kind() == ExpressionKind::Conversion)
            e = e.operand();
        if (e.kind() != ExpressionKind::TemplateParameterValue &&
            e.is_type_dependent())
            return context.ill_formed(
                id, "temp.class.spec",
                "type of specialized non-type template argument depends on a "
                "template parameter of the partial specialization");
    }
    return done;
}

/* [temp.class.spec]/8: ... nor a value where the type of the parameter is
   dependent still */
static Checked no_dependent_type(Context &context, SimpleTemplateId id,
                                 Template of,
                                 const ScratchFrame<SyntaxElement> &items,
                                 CheckedSpan<const TemplateArgument> arguments)
{
    for (uint32_t i = 0; i < arguments.size() && i < of.parameter_count();
         i++) {
        TemplateParameter parameter = of.parameter(i);
        Type declared = context.bound_type(parameter.type);
        if (parameter.kind != TemplateParameterKind::NonType ||
            parameter.pack || declared.has_placeholder() ||
            !declared.is_dependent() || names_parameter(context, arguments[i]))
            continue;
        auto type = TemplateRules(context).parameter_type(of, i, arguments,
                                                          context.location(id));
        if (!type)
            return type.failure();
        if (!*type || !(*type)->is_dependent())
            continue;
        Failed failed = context.ill_formed(
            items[i], "temp.class.spec",
            "non-type template argument specializes a template parameter with "
            "dependent type '{}'",
            declared);
        context.note(parameter.where, "template parameter is declared here");
        return failed;
    }
    return done;
}

/* [impl.clang]: clang 23 has template <bool &v> struct X<bool &, v> no
   more specialized than template <class T, T v> struct X, later ones
   do */
static bool
names_reference_parameter(const Context &context, Template of,
                          CheckedSpan<const TemplateArgument> arguments)
{
    uint32_t next = 0;
    for (TemplateArgument argument : arguments) {
        /* (more than the parameters: one of them is an expansion) */
        if (next == of.parameter_count())
            break;
        TemplateParameter parameter = of.parameter(next++);
        if (argument.kind == TemplateArgumentKind::Pack &&
            context.elements(argument).argument_count())
            argument = context.elements(argument).argument(0);
        if (parameter.kind == TemplateParameterKind::NonType &&
            context.bound_type(parameter.type).is_dependent() &&
            argument.kind == TemplateArgumentKind::Expression &&
            context.expression(*argument.dependent).names_reference_parameter())
            return true;
    }
    return false;
}

/* [temp.class.spec.match]/3: "If the template arguments of a partial
   specialization cannot be deduced because of the structure of its
   template-parameter-list and the template-id, the program is
   ill-formed" */
static Checked parameters_deducible(
    Context &context, SimpleTemplateId id, Template of, Type specialized,
    const ScratchFrame<TemplateParameter> &parameters, const char *kind)
{
    uint16_t depth = 0;
    if (!parameters.empty())
        depth = parameters[0].position.depth;
    OwnedArray<bool> used;
    for (uint32_t i = 0; i < parameters.size(); i++)
        used.append(false);
    deducible(context, specialized, depth, used);
    /* [temp.deduct.type]/13: from the type of an argument deduced for a
       parameter declared auto (*P)(U), U too */
    for (uint32_t i = 0; i < parameters.size(); i++)
        if (used[i] && parameters[i].kind == TemplateParameterKind::NonType &&
            context.bound_type(parameters[i].type).has_placeholder())
            deducible(context, context.bound_type(parameters[i].type), depth,
                      used);
    bool dependent = false;
    for (TemplateArgument argument :
         context.specialization(*specialized.as_dependent_specialization())
             .arguments())
        dependent = dependent || context.is_dependent(argument);
    if (!dependent && !parameters.empty())
        return context.ill_formed(id.template_id().name(),
                                  "temp.class.spec.match",
                                  "partial specialization of '{}' does not "
                                  "use any of its template parameters",
                                  of.name());
    for (uint32_t i = 0; i < used.size(); i++) {
        if (used[i])
            continue;
        Failed failed = context.ill_formed(
            id, "temp.class.spec.match",
            "{} template partial specialization contains a template "
            "parameter that cannot be deduced; this partial specialization "
            "will never be used",
            kind);
        if (parameters[i].name)
            context.note(parameters[i].where,
                         "non-deducible template parameter '{}'",
                         *parameters[i].name);
        return failed;
    }
    return done;
}

/* [basic.def.odr]/1: one definition of each partial specialization
   (its template-id the same: its parameters are named by position); one
   that does not define it declares the earlier one again */
static Analysed<Optional<Template>>
earlier_partial(Context &context, SimpleTemplateId id, Template of,
                Type specialized, CheckedSpan<const TemplateArgument> arguments,
                const ScratchFrame<TemplateParameter> &parameters,
                const TemplateConstraints &constraints, bool defines)
{
    for (Optional<Template> earlier = of.first_partial(); earlier;
         earlier = earlier->next_partial())
        if (!plainly_different(
                context,
                context.specialization(
                    *earlier->partial_of()->as_dependent_specialization()),
                arguments) &&
            TemplateRules(context).equivalent(
                *earlier->partial_of(), specialized) == Equivalence::Same) {
            /* ([temp.over.link]/6: other constraints, another template) */
            Equivalence same = TemplateRules(context).equivalent(
                earlier->constraints(), constraints);
            if (same == Equivalence::Different)
                continue;
            if (same == Equivalence::Unknown)
                return context.not_yet(id, "temp.over.link",
                                       "comparing these constraints");
            /* (template <auto *p> and template <auto **p>: the arguments
               name each a parameter of no type yet) */
            if (!same_placeholders(context, *earlier, parameters.span()))
                continue;
            if (!defines || !earlier->pattern() ||
                !earlier->pattern()->as_class())
                return earlier;
            Failed failed = context.ill_formed(
                id, "basic.def.odr", "redefinition of '{}'", specialized);
            context.note(earlier->where(), "previous definition is here");
            return failed;
        }
    return Optional<Template>();
}

/* the partial specialization `id` of `of`, declared; the first
   declaration of one declared again with the same meaning (a class
   template's is defined with each: [basic.def.odr]/1) */
Analysed<Template> SpecializationRules::partial_specialization(
    Template of, SimpleTemplateId id,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool defines)
{
    SyntaxElement name_written = id.template_id().name();
    const char *kind = "class";
    if (of.templated() == DeclarationKind::Variable)
        kind = "variable";
    /* (one a class template keeps is checked as an explicit one) */
    if (of.scope().kind() == ScopeKind::Class && !parameters.empty())
        if (Checked checked = specialized_in_scope(of, name_written,
                                                   "partial specialization");
            !checked)
            return checked.failure();
    if (Checked none = no_default_arguments(context, parameters, kind); !none)
        return none.failure();
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.template_id().arguments(), &items);
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    {
        Restore<bool> collecting(context.collecting_obligations, true);
        context.obligations.clear();
        /* [temp.class.spec]/10: "The usual access checking rules do not apply
           to non-dependent names used to specify template arguments of the
           simple-template-id of the partial specialization." ([impl.clang]:
           of a variable template's they do) */
        DeferredAccessCheck access(context);
        Checked checked = TemplateArgumentRules(rules).template_arguments(
            of, items, id, &arguments);
        if (of.templated() == DeclarationKind::Class)
            access.waived();
        if (!checked)
            return checked.failure();
    }
    for (TemplateArgument argument : arguments)
        if (Checked checked = expanded(context, argument, context.location(id),
                                       "partial specialization");
            !checked)
            return checked.failure();
    /* [temp.class.spec]/8.3 (C++20's /9 bullet 3 as clang words it): the
       primary template's own arguments in order specialize nothing */
    uint16_t depth = 0;
    if (!parameters.empty())
        depth = parameters[0].position.depth;
    bool general =
        distinct_parameters(context, of, parameters, arguments.span());
    bool own = general && parameters.size() == of.parameter_count() &&
               TemplateRules(context).own_arguments(depth, parameters.size(),
                                                    arguments.span());
    if (own && !constraints.joined && of.constraint() &&
        of.templated() == DeclarationKind::Class)
        context.ill_formed(parameters[0].where, "temp.over.link",
                           "requires clause differs in template "
                           "redeclaration");
    if (own && !constraints.joined)
        return context.ill_formed(id, "temp.class.spec",
                                  "{} template partial specialization "
                                  "does not specialize any template "
                                  "argument; to define the primary "
                                  "template, remove the template argument "
                                  "list",
                                  kind);
    if (Checked typed = nontypes_independent(context, id, arguments.span());
        !typed)
        return typed.failure();
    if (Checked typed =
            no_dependent_type(context, id, of, items, arguments.span());
        !typed)
        return typed.failure();
    general =
        general || names_reference_parameter(context, of, arguments.span());
    Type specialized = Specializations(context).written(of, arguments.span());
    if (Checked deduced = parameters_deducible(context, id, of, specialized,
                                               parameters, kind);
        !deduced)
        return deduced.failure();
    auto earlier =
        earlier_partial(context, id, of, specialized, arguments.span(),
                        parameters, constraints, defines);
    if (!earlier)
        return earlier.failure();
    if (*earlier)
        return **earlier;
    Template partial = context.declare_partial_specialization(
        of, context.location(id), specialized, parameters);
    /* [temp.constr.decl]/3: its own template-head's constraints, which a
       match satisfies ([temp.class.spec.match]/2) */
    partial.constrain(context, constraints);
    context.set_obligations(partial);
    /* [temp.class.spec]/9.2: "The specialization shall be more specialized
       than the primary template": of the primary's own arguments, by its
       constraints alone, and in their order ([temp.func.order]/6: the
       parameters of the same types) */
    auto matches = TemplateRules(context).general_as_primary(of, partial);
    if (!matches)
        return matches.failure();
    /* (an expansion where the primary has no pack: more than its parameter
       may be deduced from, so not even as specialized) */
    bool spread = false;
    for (TemplateArgument argument : arguments.span())
        spread = spread || argument.expansion;
    if ((general || *matches || spread) &&
        (!own || !ConstraintOrder(context).more_constrained(partial, of))) {
        /* (it is one all the same) */
        context.ill_formed(id, "temp.class.spec",
                           "{} template partial specialization is not more "
                           "specialized than the primary template",
                           kind);
        context.note(of.where(), "template is declared here");
    }
    return partial;
}

bool TemplateRules::names_undeduced(Type p,
                                    const ScratchFrame<Deduced> &deduced) const
{
    bool specified = false;
    for (Deduced d : deduced)
        specified = specified || d.explicit_;
    if (!specified)
        return names_parameter(p, deduced.size());
    OwnedArray<bool> used;
    for (uint32_t i = 0; i < deduced.size(); i++)
        used.append(false);
    deducible(context, p, depth, used);
    bool undeduced = false;
    for (uint32_t i = 0; i < used.size(); i++) {
        /* (a specified pack may be extended, [temp.arg.explicit]/9) */
        bool known = deduced[i].explicit_ &&
                     deduced[i].argument.kind != TemplateArgumentKind::Pack;
        undeduced = undeduced || (used[i] && !known);
    }
    return undeduced;
}

/* ... of any, none of `count` being specified */
bool TemplateRules::names_parameter(Type p, uint32_t count) const
{
    StoredType stored = p.stored();
    Context::DeducedContext &known =
        context.deduced_contexts[stored.hashed() %
                                 context.deduced_contexts.size()];
    if (known.names_parameter && known.type == stored && known.depth == depth &&
        known.count == count)
        return *known.names_parameter;
    OwnedArray<bool> used;
    for (uint32_t i = 0; i < count; i++)
        used.append(false);
    deducible(context, p, depth, used);
    bool any = false;
    for (bool parameter : used)
        any = any || parameter;
    known = {.type = stored,
             .depth = depth,
             .count = static_cast<uint16_t>(count),
             .names_parameter = any};
    return any;
}

/* `const T &` of T = int & is no int's: such a parameter is not deduced
   from */
bool TemplateRules::names_specified_alone(
    const TemplateArgument &parameter,
    const ScratchFrame<Deduced> &deduced) const
{
    if (parameter.kind != TemplateArgumentKind::Type)
        return false;
    OwnedArray<bool> used;
    for (uint32_t i = 0; i < deduced.size(); i++)
        used.append(false);
    Type type = context.bound_type(parameter.type);
    deducible(context, type, depth, used);
    bool specified = false;
    for (uint32_t i = 0; i < used.size(); i++)
        specified = specified || (used[i] && deduced[i].explicit_);
    return specified && !names_undeduced(type, deduced);
}

/* the type of `named`, an argument of the partial specialization whose order
   is asked: of a parameter declared with a placeholder type, that type (the
   expression has none yet) */
Type TemplateRules::ordered_type(Expression named) const
{
    if (!ordered || named.kind() != ExpressionKind::TemplateParameterValue)
        return named.type();
    TemplateParameterPosition position = named.template_parameter();
    if (position.depth != ordered->depth() ||
        position.index >= ordered->parameter_count())
        return named.type();
    Type declared = context.bound_type(ordered->parameter(position.index).type);
    if (!declared.has_placeholder())
        return named.type();
    return declared;
}

/* [temp.deduct.type]/13: "the template parameters in the type of P are deduced
   from the type of the value": of a parameter declared auto (*P)(U), whose
   type the expression naming it has not, U */
bool TemplateRules::deduce_through_placeholders(Template partial,
                                                ScratchFrame<Deduced> &found)
{
    for (uint32_t i = 0; i < partial.parameter_count(); i++) {
        TemplateParameter parameter = partial.parameter(i);
        if (parameter.kind != TemplateParameterKind::NonType ||
            parameter.pack || !found[i].found)
            continue;
        Type declared = context.bound_type(parameter.type);
        if (!declared.has_placeholder() || !declared.is_dependent() ||
            declared.as_deduced_class())
            continue;
        TemplateArgument value = found[i].argument;
        Type given = context.bound_type(value.type);
        if (value.kind == TemplateArgumentKind::Expression)
            given = ordered_type(context.expression(*value.dependent));
        if (!deduce_type(declared, given, found))
            return false;
    }
    return true;
}

/* a value deduced for a parameter whose type depends on others, those of the
   templates around it too, once their arguments are in it: converted to that
   type as a template argument is ([temp.arg.nontype]/2, [impl.clang]; the
   standard has deduction fail where the types differ, but for an array's
   bound, [temp.deduct.type]/17) */
Analysed<bool> TemplateRules::values_of_declared_types(
    Template partial, Substitution &substitution,
    const ScratchFrame<Deduced> &found, OwnedArray<TemplateArgument> &deduced)
{
    for (uint32_t i = 0; i < partial.parameter_count(); i++) {
        TemplateParameter parameter = partial.parameter(i);
        if (parameter.kind != TemplateParameterKind::NonType ||
            parameter.pack || !found[i].found ||
            found[i].argument.kind != TemplateArgumentKind::Value)
            continue;
        Type declared = context.bound_type(parameter.type);
        if (!declared.is_dependent() || declared.as_deduced_class())
            continue;
        auto made = substitution.type(declared);
        if (!made)
            return made.failure();
        if (!*made)
            return false;
        /* (ordering: no value has a type only the other's parameter names; an
           enclosing template's is any) */
        if (ordering && (*made)->is_dependent()) {
            OwnedArray<bool> own;
            for (uint32_t j = 0; j < partial.parameter_count(); j++)
                own.append(false);
            deducible(context, declared, depth, own);
            for (bool named : own)
                if (named)
                    return false;
            continue;
        }
        Type wanted = **made;
        if (wanted.has_placeholder()) {
            auto part = placeholder_part(
                context, wanted, context.bound_type(found[i].argument.type));
            if (!part)
                return false;
            wanted = with_placeholder(context, partial.where(), wanted, *part);
        }
        auto converted =
            converted_argument(found[i].argument, wanted, partial.where());
        if (!converted)
            return converted.failure();
        if (!*converted)
            return false;
        deduced[i] = **converted;
    }
    return true;
}

/*
 * [temp.class.spec.match]/2: "A partial specialization matches a given
 * actual template argument list if the template arguments of the partial
 * specialization can be deduced from the actual template argument list";
 * deduced, they are substituted into its template-id, whose arguments must
 * then be `actual` ([temp.deduct.type]/1: "make P ... compatible with A").  The
 * deduced arguments in `deduced` (false: no match).
 */
Analysed<bool>
TemplateRules::partial_matches(Template of, Template partial,
                               CheckedSpan<const TemplateArgument> actual,
                               OwnedArray<TemplateArgument> &deduced)
{
    SpecializationIndex written =
        *partial.partial_of()->as_dependent_specialization();
    Specialization pattern = context.specialization(written);
    if (plainly_different(context, pattern, actual))
        return false;
    Restore<uint16_t> of_partial(depth, partial.depth());
    /* ([temp.deduct]/8: access is part of the answer) */
    ImmediateAccess immediate(context);
    ScratchFrame<Deduced> found(context.scratch);
    for (uint32_t i = 0; i < partial.parameter_count(); i++)
        found.append({});
    /* (a list one of whose expansions stands where the primary has no
       pack is matched as written) */
    bool as_written = true;
    for (TemplateArgument p : pattern.arguments())
        as_written = as_written && !p.expansion;
    ScratchFrame<TemplateArgument> ps(context.scratch);
    if (as_written)
        for (TemplateArgument p : pattern.arguments())
            ps.append(p);
    else
        flatten(pattern, ps);
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (TemplateArgument a : actual) {
        if (as_written || a.kind != TemplateArgumentKind::Pack)
            given.append(a);
        else
            flatten(context.elements(a), given);
    }
    Restore<bool> partials(matching_partial, true);
    Restore<bool> defaults(took_defaults, false);
    if (!deduce_list(ps.span(), given.span(), found) ||
        !deduce_through_placeholders(partial, found))
        return false;
    /* [temp.class.spec.match]/3: a parameter left undeduced matches
       nothing (ill-formed when no list could deduce it: not checked) */
    for (uint32_t i = 0; i < partial.parameter_count(); i++) {
        auto declared = pack_declaration_valid(
            partial, i, arguments_of(deduced), partial.where());
        if (!declared || !*declared)
            return declared;
        if (partial.parameter(i).pack && !found[i].found) {
            /* (none written for it: it expanded nothing) */
            deduced.append(Specializations(context).pack({}));
            continue;
        }
        if (!found[i].found)
            return false;
        TemplateParameter parameter = partial.parameter(i);
        /* (ordering: `auto *` from another parameter's `auto`) */
        if (ordering &&
            found[i].argument.kind == TemplateArgumentKind::Expression &&
            context.bound_type(parameter.type).has_placeholder()) {
            Type declared_type = context.bound_type(parameter.type);
            Type given_type =
                ordered_type(context.expression(*found[i].argument.dependent));
            bool stands = declared_type.as_deduced_class() &&
                          stands_for_class(declared_type.unqualified(),
                                           given_type.unqualified());
            auto u = placeholder_part(context, declared_type, given_type);
            if (!stands && !u)
                return false;
            /* (what is around the placeholder is the other's: `auto (*)(int)`
               is not deduced from `auto (*)(U)`) */
            if (!stands && !declared_type.is_dependent() &&
                !(with_placeholder(context, partial.where(), declared_type, *u)
                      .unqualified() == given_type.unqualified()))
                return false;
        }
        if (found[i].argument.kind == TemplateArgumentKind::Value &&
            context.bound_type(parameter.type).has_placeholder()) {
            /* [temp.arg.nontype]/1: a value the declared type can be
               deduced from */
            auto matched =
                matched_argument(partial, i, found[i].argument,
                                 arguments_of(deduced), partial.where());
            if (!matched)
                return matched.failure();
            if (!*matched)
                return false;
            deduced.append(**matched);
            continue;
        }
        deduced.append(found[i].argument);
    }
    /* [temp.class.spec.match]: what its arguments name is accessible where it
       is declared, or not */
    OutsideFunction outside(context);
    EnteredScope declared_in(context, partial.scope());
    Substitution substitution(context, partial.where(), partial.depth(),
                              arguments_of(deduced));
    (void)enclose(of, substitution);
    auto typed =
        values_of_declared_types(partial, substitution, found, deduced);
    if (!typed || !*typed)
        return typed;
    /* (with defaults of A's own the template-id cannot be written: L<T, U>
       names no specialization of the L<T, U, V> deduced) */
    if (!took_defaults) {
        ScratchFrame<TemplateArgument> made(context.scratch);
        auto valid = substitution.substituted_complete_arguments(written, made);
        if (!valid || !*valid)
            return valid;
        if (made.size() != actual.size())
            return false;
        for (auto [mine, theirs] : std::views::zip(made, actual))
            if (equivalent(mine, theirs) != Equivalence::Same)
                return false;
    }
    /* (ordering: "without considering ... constraints", and the arguments
       are the other's parameters, which decide nothing) */
    if (ordering)
        return true;
    for (uint32_t i = 0; i < partial.obligation_count(); i++) {
        auto valid = substitution.obligation_valid(partial.obligation(i));
        if (!valid)
            return valid.failure();
        if (!*valid)
            return false;
    }
    /* [temp.class.spec.match]/2: "and the deduced template arguments
       satisfy the associated constraints of the partial specialization,
       if any" */
    Optional<Expression> constraint = partial.constraint();
    if (!constraint)
        return true;
    /* ([class.friend]/2: a constraint names what the template's
       specializations may) */
    Restore<Context::UsedBy> used_by(context.used_by, substituted_use(of));
    /* (/1: a class may befriend this specialization alone) */
    if (auto made = Specializations(context).find(of, actual))
        context.used_by.entity = made->declaration();
    auto satisfied = constraint_satisfied(
        *constraint, partial, arguments_of(deduced), partial.where(), of);
    if (!satisfied)
        return satisfied.failure();
    return holds(*satisfied);
}

/* [temp.class.spec]/9.2, [temp.func.order]: whether the primary template's
   own template-id, its parameters as unique types, matches `partial` */
Analysed<bool> TemplateRules::general_as_primary(Template of, Template partial)
{
    ScratchFrame<TemplateArgument> own(context.scratch);
    for (TemplateParameter parameter : of.parameters())
        own.append(Specializations(context).naming(parameter));
    OwnedArray<TemplateArgument> deduced;
    Restore<bool> partials(ordering, true);
    return partial_matches(partial, partial, own.span(), deduced);
}

/* [temp.class.order]/1's order over the matching partial
   specializations: one is better when it is more specialized and the
   other is not */
struct PartialOrder {
    TemplateRules &rules;
    const OwnedArray<Template> &matched;
    bool candidate(uint32_t) const
    {
        return true;
    }
    Analysed<bool> better(uint32_t a, uint32_t b)
    {
        rules.ignored_expansion = false;
        auto more = rules.more_specialized(matched[a], matched[b]);
        bool a_ignored = rules.ignored_expansion;
        if (!more)
            return more;
        rules.ignored_expansion = false;
        auto less = rules.more_specialized(matched[b], matched[a]);
        bool b_ignored = rules.ignored_expansion;
        if (!less)
            return less;
        if (*more != *less)
            return *more;
        if (a_ignored != b_ignored)
            return *more && b_ignored;
        /* [temp.class.order]/1: as function templates of the two
           specializations, so by their constraints when neither or both
           deduce ([temp.func.order]/2) */
        return *more &&
               rules.equivalent_parameters(matched[a], matched[b]) ==
                   Equivalence::Same &&
               ConstraintOrder(rules.context)
                   .more_constrained(matched[a], matched[b]);
    }
};

static bool same_arguments(const Context &context, Template a, Template b)
{
    Specialization x =
        context.specialization(*a.partial_of()->as_dependent_specialization());
    Specialization y =
        context.specialization(*b.partial_of()->as_dependent_specialization());
    if (x.argument_count() != y.argument_count())
        return false;
    for (uint32_t i = 0; i < x.argument_count(); i++)
        if (!(x.argument(i) == y.argument(i)))
            return false;
    return true;
}

/* [temp.class.spec.mfunc]/2: those of the member template as declared
   in the class template, and those declared for this specialization of it,
   each in place of one of the former of its arguments; "If the primary
   member template is explicitly specialized for a given (implicit)
   specialization of the enclosing class template, the partial
   specializations of the member template are ignored for this
   specialization" */
void TemplateRules::partial_specializations(Template of,
                                            ScratchFrame<Template> &found)
{
    Template from = origin(of);
    context.lacks(
        {.kind = PrefixSearched::Kind::Partial, .of = from.index().hashed()});
    if (!(from == of))
        for (Optional<Template> partial = of.first_partial(); partial;
             partial = partial->next_partial())
            found.append(*partial);
    if (!(from == of) && of.pattern() && !(of.pattern() == from.pattern()))
        return;
    uint32_t own = found.size();
    for (Optional<Template> partial = from.first_partial(); partial;
         partial = partial->next_partial()) {
        /* (/2: "as part of creating the members of the class template
           specialization": not one declared after that) */
        if (!(from == of) && !partial->index().precedes(of.index()))
            continue;
        bool replaced = false;
        for (uint32_t i = 0; i < own; i++)
            replaced = replaced || same_arguments(context, found[i], *partial);
        if (!replaced)
            found.append(*partial);
    }
}

/*
 * [temp.class.spec.match]/1: which template `of`'s specialization for
 * `arguments` is instantiated from: the one matching partial
 * specialization, the most specialized of several ([temp.class.order]),
 * or the primary template (none) when none matches.  The partial
 * specialization's deduced arguments in `deduced`.
 */
Analysed<Optional<Template>> TemplateRules::instantiated_from(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at,
    OwnedArray<TemplateArgument> &deduced)
{
    /* (the matches' deduced arguments, one after another) */
    OwnedArray<Template> matched;
    OwnedArray<TemplateArgument> all;
    OwnedArray<uint32_t> counts;
    Optional<Failed> failed;
    ScratchFrame<Template> candidates(context.scratch);
    {
        Context::Searching searching;
        if (context.watch()) {
            Context::SearchedWith given;
            for (TemplateArgument argument : arguments)
                context.searched_argument(argument, given);
            searching = context.searching_with(given);
        }
        Restore<Context::Searching> searched(context.searching, searching);
        partial_specializations(of, candidates);
    }
    for (Template partial : candidates) {
        OwnedArray<TemplateArgument> mine;
        auto matches = partial_matches(of, partial, arguments, mine);
        /* (ill-formed: the others are still looked at, as clang does) */
        if (!matches && matches.failure().why == Failure::Diagnosed) {
            failed = matches.failure();
            continue;
        }
        if (!matches)
            return matches.failure();
        if (!*matches)
            continue;
        /* [temp.expl.spec]/3: an explicit specialization in the class
           template, of the very arguments */
        if (!partial.parameter_count())
            return Optional<Template>(partial);
        matched.append(partial);
        counts.append(mine.size());
        for (TemplateArgument argument : mine)
            all.append(argument);
    }
    if (failed)
        return *failed;
    PartialOrder order{.rules = *this, .matched = matched};
    auto choice = best_choice(order, matched.size());
    if (!choice)
        return choice.failure();
    if (!choice->best)
        return Optional<Template>();
    /* [temp.class.spec.match]/1: "If none of the specializations is more
       specialized than all of the other matching specializations, then
       the use of the class template is ambiguous and the program is
       ill-formed" */
    if (!choice->unique)
        return context.ill_formed(
            needed_at.value_or(at), "temp.class.spec.match",
            "ambiguous partial specializations of '{}'",
            Specializations(context).written(of, arguments));
    uint32_t first = 0;
    for (uint32_t i = 0; i < *choice->best; i++)
        first += counts[i];
    Template chosen = matched[*choice->best];
    for (uint32_t i = 0; i < counts[*choice->best]; i++)
        deduced.append(all[first + i]);
    return Optional<Template>(chosen);
}

/* whether `a` is as long as `b`, which has no pack expansion, but for a
   last argument that is one */
bool TemplateRules::ends_beyond(Specialization a, Specialization b)
{
    ScratchFrame<TemplateArgument> longer(context.scratch);
    flatten(a, longer);
    ScratchFrame<TemplateArgument> shorter(context.scratch);
    flatten(b, shorter);
    bool expands = false;
    for (TemplateArgument argument : shorter)
        expands = expands || argument.expansion;
    return !expands && longer.size() == shorter.size() + 1 &&
           longer[longer.size() - 1].expansion;
}

/*
 * [temp.class.order]/1: `a` is more specialized than `b` when `b` matches
 * `a`'s template-id ([temp.func.order]: deduction from a's arguments,
 * its parameters as unique types).
 */
Analysed<bool> TemplateRules::more_specialized(Template a, Template b)
{
    Type written = *a.partial_of();
    Specialization arguments =
        context.specialization(*written.as_dependent_specialization());
    OwnedArray<TemplateArgument> mine;
    for (TemplateArgument argument : arguments.arguments())
        mine.append(argument);
    /* [temp.deduct.type]/9: "During partial ordering, if Ai was originally a
       pack expansion: if P does not contain a template argument corresponding
       to Ai then Ai is ignored" */
    if (ends_beyond(arguments,
                    context.specialization(
                        *b.partial_of()->as_dependent_specialization()))) {
        ignored_expansion = true;
        TemplateArgument last = mine[mine.size() - 1];
        mine.truncate(mine.size() - 1);
        if (last.kind == TemplateArgumentKind::Pack) {
            Specialization elements = context.elements(last);
            OwnedArray<TemplateArgument> kept;
            for (uint32_t i = 0; i + 1 < elements.argument_count(); i++)
                kept.append(elements.argument(i));
            mine.append(Specializations(context).pack(arguments_of(kept)));
        }
    }
    OwnedArray<TemplateArgument> deduced;
    Restore<bool> partial(ordering, true);
    Restore<Optional<Template>> named(ordered, a);
    return partial_matches(b, b, arguments_of(mine), deduced);
}

void TemplateRules::deducible(const Context &context, Type type, uint16_t depth,
                              OwnedArray<bool> &used)
{
    sema::deducible(context, type, depth, used);
}

} // namespace cplusplus::sema

} // extern "C++"
