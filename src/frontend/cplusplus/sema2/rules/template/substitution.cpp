/*
 * substitution.cpp: [temp.inst] the substitution of a specialization's
 * template arguments into its pattern's types, expressions and
 * statements.
 *
 * A dependent node ([temp.dep]) is rebuilt by the rule that built it, on
 * the substituted operands: [temp.res]/1's two phases, the names that do
 * not depend bound where the template is defined, the others where it is
 * instantiated.  A node that does not depend is kept, or copied with the
 * children that changed (a pattern's variable is the instantiation's).
 * sema1 analysed the syntax again under a binding (sema/instantiation.cpp);
 * only its order and limits are kept (instantiation.cpp here).
 */
#include "../../context/statement-nodes.h"
#include "../../context/specializations.h"
#include "templates.h"
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "../declaration/declarations.h"
#include "../expression/decltype-type.h"
#include "../expression/constant-expression.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../statement/statements.h"

namespace cplusplus::sema2
{

/* [temp.inst]/3: the member of the class template specialization `of`
   instantiated from the pattern's member `from` */
static Optional<Declaration> member_instance(const Context &context, Class of,
                                             Declaration from)
{
    /* (an enumeration and its enumerators, a member typedef, keep no
       record of what they are instantiated from: they are where it is) */
    bool by_place =
        from.as_enumeration() || from.as_enumerator() || from.as_type_alias();
    if (!(from.name() == Name(0))) {
        for (Declaration member : context.lookup_in(of.members(), from.name()))
            if ((by_place && member.kind() == from.kind()) ||
                member.instantiated_from() == from)
                return member;
        return none_value;
    }
    for (Declaration member : of.members())
        if (member.instantiated_from() == from ||
            (by_place && member.kind() == from.kind() &&
             member.where() == from.where()))
            return member;
    return none_value;
}

/* a substituted type: `t` */
static Substituted<Type> made(Type t)
{
    return Optional<Type>(t);
}

/* [temp.deduct]/8: none, the arguments make the type invalid (nothing
   is reported) */
static Substituted<Type> invalid()
{
    return Optional<Type>();
}

/* [temp.inst]/1, [temp.deduct]/8: a type with the arguments in place;
   none for one the arguments make invalid (/11.1-/11.11: a pointer to a
   reference, a reference to void, an array of them or of functions); a
   failure, reported, of what substituting it instantiated */
Substituted<Type> Substitution::type(Type pattern)
{
    if (!pattern.is_dependent() && instances.empty())
        return made(pattern);
    if (pattern.form() == TypeForm::Fundamental)
        return made(pattern);
    /* (a member enumeration of the current instantiation) */
    if (pattern.form() == TypeForm::Enumeration) {
        Declaration enumeration = *pattern.as_enumeration();
        if (auto mine = declaration(enumeration)->as_enumeration())
            return made(
                Type::of_enumeration(*mine).qualified(pattern.qualifiers()));
        return made(pattern);
    }
    if (pattern.form() == TypeForm::Class) {
        /* [temp.dep.type]/1: the current instantiation */
        if (auto instance = instance_of(*pattern.as_class()))
            return made(
                Type::of_class(*instance).qualified(pattern.qualifiers()));
        return made(pattern);
    }
    if (auto function = pattern.as_function_type()) {
        if (!pattern.is_dependent())
            return made(pattern);
        if (pattern.qualifiers() != CvQualifiers{})
            return context.not_yet(point, "temp.inst",
                                   "a qualified dependent function type "
                                   "substituted");
        return function_type(*function);
    }
    if (auto array = pattern.as_array()) {
        auto item = type(array->element());
        if (!item)
            return item.failure();
        if (!*item || (*item)->as_reference() || (*item)->is_void() ||
            (*item)->as_function_type())
            return invalid();
        if (array->has_dependent_bound()) {
            auto bound = trapped(context.expression(array->dependent_bound()));
            if (!bound)
                return bound.failure();
            if (!*bound)
                return invalid();
            if ((*bound)->is_value_dependent())
                return made(context.dependent_array_of(**item, **bound));
            /* [dcl.array]/1: "a converted constant expression of type
               std::size_t" */
            Diagnostics::Trap trap(context);
            auto value = InitializationRules(context).converted_constant(
                Type::fundamental(context.size_type()), **bound, "array size");
            if (!value && value.failure().why == Failure::Diagnosed &&
                trap.sprung())
                return invalid();
            if (!value)
                return value.failure();
            /* [dcl.array]/1: "its value shall be greater than zero" */
            if (!*value || **value == 0 || **value > UINT32_MAX)
                return invalid();
            return made(
                context.array_of(**item, static_cast<uint32_t>(**value)));
        }
        if (array->has_bound())
            return made(context.array_of(**item, array->bound()));
        return made(context.array_of(**item, none_value));
    }
    CvQualifiers cv = pattern.qualifiers();
    Type unqualified = pattern.unqualified();
    if (auto position = unqualified.as_template_parameter()) {
        Optional<TemplateArgument> found = argument(*position);
        if (!found)
            return made(pattern);
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Type)
            return invalid();
        Type argument_type = context.bound_type(argument.type);
        /* [dcl.ref]/1: "Cv-qualified references are ill-formed except
           when the cv-qualifiers are introduced through the use of a
           typedef-name ([dcl.typedef], [temp.param]) or decltype-specifier
           ([dcl.type.decltype]), in which case the cv-qualifiers are
           ignored"; [dcl.fct]/7 a function type's likewise */
        if (argument_type.as_reference() || argument_type.as_function_type())
            return made(argument_type);
        /* (of an array, its elements', [basic.type.qualifier]/3) */
        return made(context.qualified(argument_type, cv));
    }
    if (auto pointer = unqualified.as_pointer()) {
        auto pointee = type(pointer->pointee());
        if (!pointee)
            return pointee.failure();
        if (!*pointee || (*pointee)->as_reference())
            return invalid();
        return made(context.pointer_to(**pointee).qualified(cv));
    }
    if (auto reference = pattern.as_reference()) {
        auto referred = type(reference->referred());
        if (!referred)
            return referred.failure();
        if (!*referred || (*referred)->is_void())
            return invalid();
        /* [dcl.ref]/6: reference collapsing */
        return made(context.reference_to(**referred, reference->is_lvalue()));
    }
    if (auto specialization = unqualified.as_dependent_specialization()) {
        auto instance = specialization_type(*specialization);
        if (!instance)
            return instance.failure();
        if (!*instance)
            return invalid();
        return made((*instance)->qualified(cv));
    }
    if (auto dependent = unqualified.as_dependent_name()) {
        auto named = member_type(dependent->qualifier, dependent->name);
        if (!named)
            return named.failure();
        if (!*named)
            return invalid();
        /* (cv-qualifiers on a reference or function type named through a
           typedef-name are ignored: [dcl.ref]/1, [dcl.fct]/7) */
        if ((*named)->as_reference() || (*named)->as_function_type())
            return made(**named);
        return made(context.qualified(**named, cv));
    }
    if (auto operand = unqualified.as_dependent_decltype())
        return decltype_type(context.expression(*operand), cv);
    return context.not_yet(point, "temp.inst",
                           "this dependent type substituted");
}

/* [dcl.type.decltype]/1: of the substituted operand, "an unevaluated
   operand"; invalid when the operand is ([temp.deduct]/8) */
Substituted<Type> Substitution::decltype_type(Expression operand,
                                              CvQualifiers cv)
{
    Restore<uint32_t> unevaluated(context.unevaluated, context.unevaluated + 1);
    auto e = trapped(operand);
    if (!e)
        return e.failure();
    if (!*e)
        return invalid();
    if ((*e)->is_type_dependent() || (*e)->is_value_dependent()) {
        if (operand.parentheses() != 0 && (*e)->parentheses() == 0)
            context.parenthesized(**e);
        return made(context.dependent_decltype(**e).qualified(cv));
    }
    Type named = decltype_of_operand(context, **e, operand.parentheses() != 0);
    if (named.as_reference() || named.as_function_type())
        return made(named);
    return made(context.qualified(named, cv));
}

/* [temp.res]/5, [temp.deduct]/8: the type `name` names in the class
   `qualifier` substitutes to (none: no class, or no type of that name in
   it: invalid with these arguments) */
Substituted<Type> Substitution::member_type(Type qualifier, Name name)
{
    auto enclosing = type(qualifier);
    if (!enclosing)
        return enclosing.failure();
    if (!*enclosing)
        return invalid();
    if ((*enclosing)->is_dependent())
        return made(context.dependent_name_type(**enclosing, name));
    auto c = (*enclosing)->as_class();
    if (!c)
        return invalid();
    /* [temp.inst]/2: its members are needed */
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*c), name, SyntaxElement());
    if (!found)
        return found.failure();
    Optional<Declaration> first = found->first();
    if (!first)
        return invalid();
    /* [temp.deduct]/8: "Access checking is done as part of the
       substitution process.": a member the substitution's context may not
       name makes the type invalid (reported by none of this; the trap
       keeps the access rule's message out) */
    {
        Diagnostics::Trap trap(context);
        Checked checked = AccessRules(context).accessible_found(point, *found);
        if (!checked && trap.sprung())
            return invalid();
        if (!checked)
            return checked.failure();
    }
    if (auto member = first->as_class())
        return made(Type::of_class(*member));
    if (auto enumeration = first->as_enumeration())
        return made(Type::of_enumeration(*enumeration));
    if (auto aliased = first->as_type_alias())
        return made(*aliased);
    return invalid();
}

/* [temp.arg]: one template-argument substituted (none: invalid,
   [temp.deduct]/8) */
Substituted<TemplateArgument>
Substitution::substituted_argument(TemplateArgument written)
{
    using Result = Optional<TemplateArgument>;
    switch (written.kind) {
    case TemplateArgumentKind::Value: {
        /* (of the current instantiation's enumeration) */
        auto of = type(context.bound_type(written.type));
        if (!of)
            return of.failure();
        if (!*of)
            return Result();
        return Result(TemplateArgument::of_value(**of, written.value()));
    }
    case TemplateArgumentKind::Type: {
        auto substituted = type(context.bound_type(written.type));
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return Result();
        return Result(TemplateArgument::of_type(**substituted));
    }
    case TemplateArgumentKind::Template: {
        Template named = context.named_template(written);
        if (auto position = named.parameter_position()) {
            auto found = argument(*position);
            if (!found)
                return Result(written);
            if (found->kind != TemplateArgumentKind::Template)
                return Result();
            TemplateArgument alone = *found;
            alone.expansion = false;
            return Result(alone);
        }
        return Result(TemplateArgument::of_template(
            declaration(named)->as_template()->index()));
    }
    case TemplateArgumentKind::Pack: {
        ScratchFrame<TemplateArgument> elements(context.scratch);
        for (TemplateArgument one : context.elements(written).arguments()) {
            if (one.expansion) {
                auto valid = expand(one, elements);
                if (!valid)
                    return valid.failure();
                if (!*valid)
                    return Result();
                continue;
            }
            auto substituted = substituted_argument(one);
            if (!substituted)
                return substituted.failure();
            if (!*substituted)
                return Result();
            elements.append(**substituted);
        }
        return Result(Specializations(context).pack(elements.span()));
    }
    case TemplateArgumentKind::Expression:
        break;
    }
    auto substituted = type(context.bound_type(written.type));
    if (!substituted)
        return substituted.failure();
    if (!*substituted)
        return Result();
    Diagnostics::Trap trap(context);
    auto value = expression(context.expression(*written.dependent));
    if (!value && value.failure().why == Failure::Diagnosed && trap.sprung())
        return Result();
    if (!value)
        return value.failure();
    if (value->is_type_dependent() || value->is_value_dependent() ||
        (*substituted)->is_dependent())
        return Result(
            TemplateArgument::of_expression(**substituted, value->index()));
    auto constant = TemplateRules(context).non_type_argument(
        **substituted, *value, value->where());
    if (!constant && constant.failure().why == Failure::Diagnosed &&
        trap.sprung())
        return Result();
    if (!constant)
        return constant.failure();
    return Result(*constant);
}

/* [temp.dep.type]/9.6: a dependent simple-template-id's arguments,
   substituted (none: one invalid, [temp.deduct]/8) */
Analysed<bool> Substitution::substituted_arguments(
    SpecializationIndex written, ScratchFrame<TemplateArgument> &made,
    uint32_t from, bool leading, Optional<Template> named)
{
    /* (each read by position: a specialization made below appends to
       their table) */
    Specialization of = context.specialization(written);
    bool expanded = false;
    for (uint32_t i = from; i < of.argument_count(); i++) {
        TemplateArgument argument = of.argument(i);
        if (argument.expansion) {
            expanded = true;
            auto valid = expand(argument, made);
            if (!valid || !*valid)
                return valid;
            continue;
        }
        auto substituted = substituted_argument(argument);
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return false;
        made.append(**substituted);
    }
    if (leading || (!expanded && !named))
        return true;
    return TemplateRules(context).arranged(named.value_or(of.of()), made,
                                           point);
}

Substituted<Type> Substitution::specialization_type(SpecializationIndex written)
{
    /* [temp.mem]/1: a member template of the current instantiation is the
       instance's */
    Template of =
        *declaration(context.specialization(written).of())->as_template();
    /* [temp.arg.template]: a template template-parameter's argument */
    Optional<Template> named;
    if (auto position = of.parameter_position()) {
        auto found = argument(*position);
        if (found && found->kind != TemplateArgumentKind::Template)
            return invalid();
        if (found) {
            of = context.named_template(*found);
            named = of;
        }
    }
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substituted_arguments(written, given, 0, false, named);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return invalid();
    if (of.parameter_position())
        return made(Specializations(context).written(of, given.span()));
    /* [temp.arg.template]/1: an alias template as the argument: the type
       its template-id is ([temp.alias]/2) */
    if (of.templated() == DeclarationKind::TypeAlias)
        return TemplateRules(context).aliased_type(of, given.span(), point);
    /* (an argument of a parameter this substitution leaves: still
       dependent, [temp.dep.type]/9.6) */
    if (TemplateRules(context).is_dependent(of, given))
        return made(TemplateRules(context).dependent_class(of, given.span()));
    auto instance = TemplateRules(context).class_specialization(
        of, given.span(), of.where());
    if (!instance)
        return instance.failure();
    return made(Type::of_class(*instance));
}

Substituted<FunctionParameters> Substitution::parameters(Function pattern)
{
    FunctionParameters declared = pattern.declared_parameters();
    OwnedArray<Type> parameter_types;
    /* (added when all are made: what substituting one instantiates adds
       parameters of its own) */
    ScratchFrame<Parameter> parameters(context.scratch);
    for (Parameter parameter : pattern.parameters()) {
        uint32_t of_this = 0;
        {
            ScratchFrame<Type> types(context.scratch);
            auto valid = expand_parameter(parameter.type, types);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return Optional<FunctionParameters>();
            for (Type type : types) {
                parameter_types.append(type);
                of_this++;
            }
        }
        for (uint32_t i = parameter_types.size() - of_this;
             i < parameter_types.size(); i++) {
            Parameter one = parameter;
            one.type = parameter_types[i];
            parameters.append(one);
        }
    }
    FunctionParameters made = context.parameters_start();
    made.variadic = declared.variadic;
    made.non_throwing = declared.non_throwing;
    made.object_cv = declared.object_cv;
    for (Parameter parameter : parameters)
        context.add_parameter(made, parameter);
    return Optional<FunctionParameters>(made);
}

/* [temp.deduct]/11: a function type of the substituted return and
   parameter types (invalid: "a function type with a function or array
   return type", or a parameter of type void) */
Substituted<Type> Substitution::function_type(FunctionType pattern)
{
    auto returns = type(pattern.return_type());
    if (!returns || !*returns)
        return returns;
    if ((*returns)->as_array() || (*returns)->as_function_type())
        return invalid();
    ScratchFrame<Type> parameters(context.scratch);
    for (Type parameter : pattern.parameter_types()) {
        auto valid = expand_parameter(parameter, parameters);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return invalid();
    }
    FunctionParameters list = context.parameters_start();
    list.variadic = pattern.is_variadic();
    list.non_throwing = pattern.is_noexcept();
    for (Type parameter : parameters)
        context.add_parameter(
            list, {.type = parameter, .where = point, .name = none_value});
    Type built = context.function_type(**returns, list);
    context.drop_parameters(list);
    return made(built);
}

Substituted<Type> Substitution::parameter_type(Type pattern)
{
    auto substituted = type(pattern);
    if (!substituted || !*substituted)
        return substituted;
    /* [temp.deduct]/11: "Attempting to create a function type in which a
       parameter has a type of void" */
    if ((*substituted)->is_void())
        return invalid();
    /* [dcl.fct]/5: an argument's array or function type, adjusted */
    return made(context.adjusted_parameter(**substituted));
}

Analysed<Expression> Substitution::expression(Expression pattern)
{
    Location at = pattern.where();
    switch (pattern.kind()) {
    case ExpressionKind::TemplateParameterValue: {
        /* [temp.param]/8: what the parameter names with its argument */
        TemplateParameterPosition position = pattern.template_parameter();
        Optional<TemplateArgument> found = argument(position);
        if (!found)
            return pattern;
        const TemplateArgument &argument = *found;
        if (argument.kind != TemplateArgumentKind::Value &&
            argument.kind != TemplateArgumentKind::Expression)
            return context.ill_formed(at, "temp.arg.nontype",
                                      "a type for a non-type parameter");
        return TemplateRules(context).argument_expression(argument, at);
    }
    case ExpressionKind::DependentScopeName:
        return scoped_name(pattern);
    /* [expr.prim.req]/6: its value, the requirements substituted */
    case ExpressionKind::Requires: {
        auto held = requirements(pattern);
        if (!held)
            return held.failure();
        return new (context)
            LiteralExpression(at, Type::fundamental(FundamentalType::Bool),
                              *held, LiteralCategory::Boolean);
    }
    case ExpressionKind::Requirement:
        VBUG("a requirement substituted apart from its requires-expression");
    /* [temp.inst]/7: the specialization of the substituted arguments */
    case ExpressionKind::VariableTemplateId: {
        ScratchFrame<TemplateArgument> made(context.scratch);
        auto valid = substituted_arguments(pattern.written_variable(), made);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return context.not_yet(at, "temp.inst",
                                   "a variable template-id invalid with the "
                                   "template's arguments");
        Template of = context.specialization(pattern.written_variable()).of();
        bool dependent = false;
        for (TemplateArgument argument : made)
            dependent = dependent || context.is_dependent(argument);
        if (dependent)
            return new (context) VariableTemplateIdNode(
                at, pattern.type(),
                Specializations(context).written(of, made.span()),
                pattern.category(), pattern.written_qualifier());
        if (of.is_concept()) {
            auto satisfied =
                TemplateRules(context).concept_satisfied(of, made.span(), at);
            if (!satisfied)
                return satisfied.failure();
            return new (context) LiteralExpression(
                at, pattern.type(), *satisfied, LiteralCategory::Boolean);
        }
        auto variable =
            TemplateRules(context).variable_specialization(of, made.span(), at);
        if (!variable)
            return variable.failure();
        return new (context) VariableName(at, *variable);
    }
    /* [temp.dep.constexpr]: asked again of the substituted types */
    case ExpressionKind::TypeTrait: {
        if (!pattern.is_value_dependent())
            return pattern;
        OwnedArray<Type> types;
        for (uint32_t i = 0; i < pattern.trait_arity(); i++) {
            auto made = type(pattern.trait_argument(i));
            if (!made)
                return made.failure();
            if (!*made)
                return context.not_yet(at, "temp.inst",
                                       "a type trait of a type invalid with "
                                       "the template's arguments");
            types.append(**made);
        }
        return ExpressionRules(context).trait_value(
            at, pattern.trait(), {types.data(), types.size()});
    }
    case ExpressionKind::SizeOf: {
        if (pattern.counts_pack())
            return pack_count(pattern);
        /* [temp.dep.constexpr]/3: measured again, of the substituted type
           or operand */
        if (!pattern.measured_type().is_dependent())
            return pattern;
        Optional<Expression> measured;
        Optional<Type> operand;
        if (auto e = pattern.measured_operand()) {
            auto made = expression(*e);
            if (!made)
                return made.failure();
            measured = *made;
            operand = made->type();
        } else {
            auto measured_type = type(pattern.measured_type());
            if (!measured_type)
                return measured_type.failure();
            operand = *measured_type;
        }
        if (!operand)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        return ExpressionRules(context).measure(
            at, at, pattern.measures_alignment(), *operand, measured);
    }
    /* [ext:clang_bit_cast], [ext:gnu_offsetof]: made again */
    case ExpressionKind::BitCast: {
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        auto to = type(pattern.type());
        if (!to)
            return to.failure();
        if (!*to)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        if (*made == pattern.operand() && **to == pattern.type())
            return pattern;
        return ExpressionRules(context).bit_cast(at, **to, *made);
    }
    case ExpressionKind::OffsetOf: {
        if (!pattern.is_value_dependent())
            return pattern;
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        return ExpressionRules(context).offset_of(at, *made);
    }
    case ExpressionKind::Assigned: {
        if (!pattern.type().is_dependent())
            return pattern;
        auto declared = type(pattern.type());
        if (!declared)
            return declared.failure();
        if (!*declared)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        return new (context) DeclaredValue(at, **declared, pattern.category());
    }
    /* [impl.clang]: probed again of the substituted operand */
    case ExpressionKind::ConstantProbe: {
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        if (*made == pattern.operand() && !pattern.is_value_dependent())
            return pattern;
        return ExpressionRules(context).constant_probe(at, *made);
    }
    case ExpressionKind::Name: {
        /* the pattern's parameter or local variable is the
           instantiation's */
        Declaration named = pattern.named();
        if (auto bound = renamed(named))
            if (auto variable = bound->as_variable())
                return new (context) VariableName(at, *variable);
        if (instances.empty())
            return pattern;
        break;
    }
    case ExpressionKind::UnresolvedName:
        return context.not_yet(at, "temp.dep.candidate",
                               "a dependent name outside a call");
    case ExpressionKind::Dependent:
        if (pattern.dependent_form() == DependentForm::Fold)
            return fold(pattern);
        break;
    default:
        break;
    }
    ScratchFrame<Expression> substituted(context.scratch);
    bool changed = false;
    /* (a call's callee, unresolved or a dependent member access, is
       looked up by the call) */
    bool call = pattern.kind() == ExpressionKind::Dependent &&
                pattern.dependent_form() == DependentForm::Call;
    for (Expression child : pattern.operands()) {
        if (child.kind() == ExpressionKind::UnresolvedName ||
            ((child.kind() == ExpressionKind::DependentMember ||
              child.kind() == ExpressionKind::DependentScopeName) &&
             call && substituted.empty())) {
            substituted.append(child);
            continue;
        }
        if (child.kind() == ExpressionKind::Dependent &&
            child.dependent_form() == DependentForm::Expansion) {
            if (Checked expanded = expand(child, substituted); !expanded)
                return expanded.failure();
            changed = true;
            continue;
        }
        auto made = expression(child);
        if (!made)
            return made.failure();
        changed = changed || !(*made == child);
        substituted.append(*made);
    }
    if (pattern.kind() == ExpressionKind::Dependent ||
        pattern.kind() == ExpressionKind::DependentMember)
        return dependent(pattern, substituted);
    /* (a node of the current instantiation: its type and the member it
       names are the specialization's) */
    Optional<Declaration> named = pattern.declaration();
    Optional<Declaration> renamed;
    if (named)
        renamed = declaration(*named);
    auto substituted_type = type(pattern.type());
    if (!substituted_type)
        return substituted_type.failure();
    Optional<Type> made_type = *substituted_type;
    if (!made_type)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    bool same_declaration = !named || *renamed == *named;
    /* [temp.inst]/4: a member function of the specialization the pattern
       calls is used, its definition instantiated */
    if (!same_declaration)
        if (auto function = renamed->as_function())
            if (Checked defined = TemplateRules(context).use(*function);
                !defined)
                return defined.failure();
    if (!changed && same_declaration && *made_type == pattern.type())
        return pattern;
    Expression made =
        context.rebuilt(pattern, substituted.span(), *made_type, renamed);
    /* [expr.const]/13: an immediate invocation no longer value-dependent */
    if (made.kind() == ExpressionKind::Call ||
        made.kind() == ExpressionKind::MemberCall ||
        made.kind() == ExpressionKind::Construct)
        if (Function called = made.called();
            called.constexpr_kind() == ConstexprKind::Consteval)
            return ConstantExpressionRules(context).immediate(at, made, called);
    return made;
}

/* [temp.dep.expr]/3: Q::name with Q substituted: the static data member
   or enumerator the class Q names (a member function not yet) */
/* [temp.dep.expr]/3: a call of a member of a dependent qualifier: the
   static member functions the substituted class has by the name */
Analysed<Expression>
Substitution::scoped_call(Expression callee, Location at,
                          const ScratchFrame<Expression> &operands)
{
    Name name = callee.unresolved_name();
    auto enclosing = type(callee.scoped_qualifier());
    if (!enclosing)
        return enclosing.failure();
    if (!*enclosing)
        return context.ill_formed(at, "temp.inst",
                                  "a nested-name-specifier invalid with the "
                                  "template's arguments");
    auto c = (*enclosing)->as_class();
    if (!c)
        return context.not_yet(at, "temp.dep.expr",
                               "a call of a dependent callee");
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*c), name, SyntaxElement());
    if (!found)
        return found.failure();
    if (found->empty())
        return context.ill_formed(at, "basic.lookup.qual",
                                  "no member named '{}' in '{}'", name,
                                  Declaration(*c));
    for (Declaration d : *found) {
        auto f = d.as_function();
        if (!f || f->object_class())
            return context.not_yet(at, "class.qual",
                                   "a qualified call of a non-static "
                                   "member of a class");
    }
    ScratchFrame<Expression> call_arguments(context.scratch);
    for (uint32_t i = 1; i < operands.size(); i++)
        call_arguments.append(operands[i]);
    ScratchFrame<SyntaxElement> written(context.scratch);
    return ExpressionRules(context).named_call(
        SyntaxElement(), at, name, *found, false, call_arguments, written);
}

Analysed<Expression> Substitution::scoped_name(Expression pattern)
{
    Location at = pattern.where();
    Name name = pattern.unresolved_name();
    auto enclosing = type(pattern.scoped_qualifier());
    if (!enclosing)
        return enclosing.failure();
    if (!*enclosing)
        return context.ill_formed(at, "temp.inst",
                                  "a nested-name-specifier invalid with the "
                                  "template's arguments");
    if ((*enclosing)->is_dependent())
        return new (context) DependentScopeNameNode(
            at, **enclosing, name, pattern.written_qualifier());
    auto c = (*enclosing)->as_class();
    if (!c)
        return context.ill_formed(at, "basic.lookup.qual",
                                  "'{}' is not a class, namespace, or "
                                  "enumeration",
                                  **enclosing);
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*c), name, SyntaxElement());
    if (!found)
        return found.failure();
    Optional<Declaration> first = found->first();
    if (!first)
        return context.ill_formed(at, "basic.lookup.qual",
                                  "no member named '{}' in '{}'", name,
                                  Declaration(*c));
    if (auto variable = first->as_variable())
        return new (context) VariableName(at, *variable);
    if (auto enumerator = first->as_enumerator())
        return new (context) EnumeratorName(at, *enumerator);
    return context.not_yet(at, "temp.dep.expr",
                           "a dependent qualified-id naming other than a "
                           "static data member or enumerator");
}

Optional<Declaration> Substitution::renamed(Declaration from) const
{
    for (uint32_t i = bindings.size(); i > 0; i--)
        if (bindings[i - 1].from == from)
            return bindings[i - 1].to;
    if (!element)
        return none_value;
    /* [temp.variadic]/3: a function parameter pack's element */
    auto pack = variables_of(from);
    if (!pack || *element >= pack->count)
        return none_value;
    return pack_variables[pack->first + *element];
}

Optional<Class> Substitution::instance_of(Declaration pattern) const
{
    for (const Instance &i : instances)
        if (pattern == Declaration(i.pattern))
            return i.instance;
    /* [temp.mem.class]: a member class of one */
    auto owner = pattern.scope().owner();
    if (!owner || !owner->as_class())
        return none_value;
    auto outer = instance_of(*owner);
    if (!outer)
        return none_value;
    auto member = member_instance(context, *outer, pattern);
    if (!member)
        return none_value;
    return member->as_class();
}

Optional<Declaration> Substitution::declaration(Declaration from)
{
    if (auto bound = renamed(from))
        return bound;
    auto owner = from.scope().owner();
    if (!owner)
        return from;
    /* (a scoped enumeration's enumerator) */
    if (auto enumeration = owner->as_enumeration()) {
        Declaration mine = *declaration(*owner);
        if (mine == *owner)
            return from;
        if (auto member =
                context.lookup_in(mine.as_enumeration()->members(), from.name())
                    .first())
            return member;
        return from;
    }
    if (!owner->as_class())
        return from;
    Optional<Class> instance = instance_of(*owner);
    if (!instance)
        return from;
    if (auto member = member_instance(context, *instance, from))
        return member;
    return from;
}

/* the callee of a dependent call with what it depends on substituted, the
   name still to be looked up */
Analysed<Expression> Substitution::callee(Expression pattern)
{
    Location at = pattern.where();
    if (pattern.kind() == ExpressionKind::DependentMember) {
        auto object = expression(pattern.dependent_object());
        if (!object)
            return object.failure();
        return new (context)
            DependentMemberNode(at, *object, pattern.unresolved_name(),
                                pattern.is_dependent_arrow());
    }
    if (pattern.kind() == ExpressionKind::DependentScopeName) {
        auto qualifier = type(pattern.scoped_qualifier());
        if (!qualifier)
            return qualifier.failure();
        if (!*qualifier)
            return invalid_arguments(at);
        return new (context)
            DependentScopeNameNode(at, **qualifier, pattern.unresolved_name(),
                                   pattern.written_qualifier());
    }
    if (pattern.kind() != ExpressionKind::UnresolvedName)
        return pattern;
    auto specified = pattern.type().as_dependent_specialization();
    if (!specified)
        return pattern;
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substituted_arguments(*specified, given, 0, true);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return context.ill_formed(at, "temp.deduct",
                                  "an explicit template argument invalid "
                                  "with the template's arguments");
    return new (context) UnresolvedNameNode(
        at, pattern.unresolved_name(), pattern.unresolved_scope(),
        pattern.unresolved_before(),
        Specializations(context).written(
            context.specialization(*specified).of(), given.span()),
        pattern.written_qualifier());
}

Failed Substitution::invalid_arguments(Location at)
{
    return context.ill_formed(at, "temp.inst",
                              "a type invalid with the template's arguments");
}

/* [temp.mem], [temp.alias]/2: an operation whose operands still depend
   on a template's parameters this substitution leaves, or on the
   template's the arguments came from: made again as it is, on the
   substituted operands (none: nothing does) */
Analysed<Optional<Expression>>
Substitution::still_dependent(Expression pattern,
                              const ScratchFrame<Expression> &operands)
{
    bool call = pattern.dependent_form() == DependentForm::Call;
    bool dependent = false;
    ScratchFrame<Expression> made(context.scratch);
    for (Expression operand : operands) {
        if (!call || !made.empty()) {
            dependent = dependent || operand.is_type_dependent();
            made.append(operand);
            continue;
        }
        auto target = callee(operand);
        if (!target)
            return target.failure();
        made.append(*target);
        if (target->kind() == ExpressionKind::DependentMember)
            dependent = target->dependent_object().is_type_dependent();
        else if (target->kind() == ExpressionKind::DependentScopeName)
            dependent = target->scoped_qualifier().is_dependent();
        else if (auto specified = target->type().as_dependent_specialization())
            for (TemplateArgument argument :
                 context.specialization(*specified).arguments())
                dependent = dependent || context.is_dependent(argument);
        else if (target->kind() != ExpressionKind::UnresolvedName)
            dependent = target->is_type_dependent();
    }
    Type result = pattern.type();
    if (pattern.dependent_form() == DependentForm::Cast ||
        pattern.dependent_form() == DependentForm::Construct ||
        pattern.dependent_form() == DependentForm::Initialize) {
        auto to = type(result);
        if (!to)
            return to.failure();
        if (!*to)
            return invalid_arguments(pattern.where());
        result = **to;
        dependent = dependent || result.is_dependent();
    }
    if (!dependent)
        return Optional<Expression>();
    return Optional<Expression>(
        context.rebuilt(pattern, made.span(), result, none_value));
}

/* [temp.dep.expr]: the operation of a dependent node, analysed on its
   substituted operands by its own rule */
Analysed<Expression>
Substitution::dependent(Expression pattern,
                        const ScratchFrame<Expression> &operands)
{
    Location at = pattern.where();
    ExpressionRules expressions(context);
    if (pattern.kind() == ExpressionKind::DependentMember) {
        auto member = dependent_member(pattern);
        if (!member)
            return member.failure();
        return expressions.member_expression(*member);
    }
    auto kept = still_dependent(pattern, operands);
    if (!kept)
        return kept.failure();
    if (*kept)
        return **kept;
    uint8_t op = pattern.dependent_operator();
    /* [over.match.oper]/2 */
    bool classes = false;
    for (Expression operand : operands)
        classes = classes || ExpressionRules::may_overload(operand);
    if (classes) {
        auto called = expressions.instantiated_operator(
            at, pattern.dependent_form(), op, operands, definition);
        if (!called)
            return called.failure();
        if (*called)
            return **called;
    }
    switch (pattern.dependent_form()) {
    case DependentForm::Binary:
        return expressions.binary_values(at, static_cast<BinaryOperator>(op),
                                         operands[0], operands[1]);
    case DependentForm::Unary:
        if (operands[0].type().as_class())
            return context.not_yet(at, "over.match.oper",
                                   "an operator of a class operand in an "
                                   "instantiation");
        return expressions.unary_values(at, static_cast<UnaryOperator>(op),
                                        operands[0]);
    case DependentForm::Assignment: {
        Optional<BinaryOperator> compound;
        if (op != 0)
            compound = static_cast<BinaryOperator>(op - 1);
        return expressions.assignment_values(at, compound, operands[0],
                                             operands[1]);
    }
    case DependentForm::Increment:
        return expressions.increment_values(at, op, operands[0]);
    case DependentForm::Logical:
        return expressions.logical_values(at, op != 0, operands[0],
                                          operands[1]);
    case DependentForm::Comma:
        return expressions.comma_values(at, operands[0], operands[1]);
    case DependentForm::Subscript:
        return expressions.subscript_values(at, operands[0], operands[1]);
    case DependentForm::AddressOf:
    case DependentForm::Indirection:
        return expressions.address_or_indirection(
            at, pattern.dependent_form() == DependentForm::Indirection,
            operands[0]);
    case DependentForm::Cast: {
        /* [expr.cast], [expr.type.conv]/2, the named casts: the cast
           written, to the substituted type */
        auto to_substituted = type(pattern.type());
        if (!to_substituted)
            return to_substituted.failure();
        Optional<Type> to = *to_substituted;
        if (!to)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        return expressions.explicit_conversion(
            at, *to, operands[0],
            static_cast<WrittenCast>(pattern.dependent_operator()));
    }
    case DependentForm::Construct: {
        /* [dcl.init]/17.6.2, /16.3: T(args) direct-initialized */
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        /* [expr.type.conv]/2: an object of the type: a complete one */
        if (Checked made = TemplateRules(context).complete(*destination, at);
            !made)
            return made.failure();
        if (destination->as_class() && !destination->is_complete())
            return context.ill_formed(at, "expr.type.conv",
                                      "'{}' is an incomplete type",
                                      *destination);
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable, .place = at});
        ScratchFrame<Expression> given(context.scratch);
        for (Expression operand : operands)
            given.append(operand);
        if (pattern.dependent_operator() != 0)
            return initialization.list_values(*destination, at, given);
        if (auto c = destination->as_class())
            return initialization.construct(SyntaxElement(), at, *c, given);
        if (given.empty())
            return initialization.value_initialize(*destination, at);
        if (given.size() != 1)
            return context.ill_formed(at, "dcl.init",
                                      "excess elements in scalar "
                                      "initializer");
        return initialization.copy_initialize(*destination, given[0]);
    }
    case DependentForm::Initialize: {
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
        if (static_cast<InitializedEntity::Kind>(
                pattern.dependent_operator()) ==
            InitializedEntity::Kind::Return)
            kind = InitializedEntity::Kind::Return;
        InitializationRules initialization(context,
                                           {.kind = kind, .place = at});
        return initialization.copy_initialize(*destination, operands[0]);
    }
    case DependentForm::Call: {
        /* [temp.dep.candidate]: "the usual lookup rules ... from the
           template definition context" and argument-dependent lookup from
           both contexts (the instantiation's: the functions declared
           before the end of the translation unit, [temp.point]/7) */
        Expression callee = operands[0];
        if (callee.kind() == ExpressionKind::DependentMember) {
            auto member = dependent_member(callee);
            if (!member)
                return member.failure();
            ScratchFrame<Expression> call_arguments(context.scratch);
            for (uint32_t i = 1; i < operands.size(); i++)
                call_arguments.append(operands[i]);
            ScratchFrame<SyntaxElement> written(context.scratch);
            bool functions = !member->found.empty();
            for (Declaration d : member->found)
                functions = functions && d.as_function();
            if (!functions)
                return context.not_yet(at, "temp.dep.expr",
                                       "a dependent call of a member other "
                                       "than a function");
            return expressions.member_function_call(
                SyntaxElement(), at, member->name, member->object,
                member->found, call_arguments, written, at);
        }
        if (callee.kind() == ExpressionKind::DependentScopeName)
            return scoped_call(callee, at, operands);
        if (callee.kind() != ExpressionKind::UnresolvedName) {
            ScratchFrame<Expression> call_arguments(context.scratch);
            for (uint32_t i = 1; i < operands.size(); i++)
                call_arguments.append(operands[i]);
            ScratchFrame<SyntaxElement> written(context.scratch);
            return expressions.call_value(SyntaxElement(), at, callee,
                                          call_arguments, written);
        }
        Name name = callee.unresolved_name();
        LookupResult found;
        {
            EnteredScope defined_in(context, callee.unresolved_scope());
            auto looked_up = NameLookup(context).unqualified(name, at);
            if (!looked_up)
                return looked_up.failure();
            /* [temp.dep.candidate]/1: "the candidate functions are found
               using the usual lookup rules from the template definition
               context": the declarations made before it (argument-
               dependent lookup adds those of the instantiation context,
               Note 1); a scope that gained its only declarations of the
               name after the definition hid an outer one then: not
               modelled, refused */
            found = looked_up->declared_before(callee.unresolved_before());
            if (found.empty() && !looked_up->empty())
                return context.not_yet(at, "temp.dep.candidate",
                                       "a name declared after the "
                                       "template's definition in a "
                                       "nearer scope");
        }
        /* (members of the current instantiation: the instance's) */
        if (auto first = found.first())
            if (auto owner = first->scope().owner(); owner && owner->as_class())
                if (auto instance = instance_of(*owner))
                    found = context.lookup_in(instance->members(), name);
        for (Declaration d : found)
            if (!d.as_function() && !d.as_template())
                return context.not_yet(at, "temp.dep.candidate",
                                       "a dependent call through an object");
        if (found.empty()) {
            ScratchFrame<Expression> builtin_arguments(context.scratch);
            for (uint32_t i = 1; i < operands.size(); i++)
                builtin_arguments.append(operands[i]);
            ScratchFrame<SyntaxElement> unwritten(context.scratch);
            auto builtin = expressions.builtin_call(
                SyntaxElement(), at, name, builtin_arguments, unwritten);
            if (!builtin)
                return builtin.failure();
            if (*builtin)
                return **builtin;
        }
        /* [temp.arg.explicit]: a template-id's explicit arguments,
           substituted */
        ScratchFrame<TemplateArgument> specified(context.scratch);
        auto explicit_ = callee.type().as_dependent_specialization();
        if (explicit_) {
            auto valid = substituted_arguments(*explicit_, specified, 0, true);
            if (!valid)
                return valid.failure();
            if (!*valid)
                return context.ill_formed(at, "temp.deduct",
                                          "an explicit template argument "
                                          "invalid with the template's "
                                          "arguments");
        }
        ScratchFrame<Expression> call_arguments(context.scratch);
        for (uint32_t i = 1; i < operands.size(); i++)
            call_arguments.append(operands[i]);
        ScratchFrame<SyntaxElement> written(context.scratch);
        Optional<CheckedSpan<const TemplateArgument>> given;
        if (explicit_)
            given = CheckedSpan<const TemplateArgument>(specified.span());
        /* [class.mfct.non-static]/3: a member of the instance */
        auto object = expressions.implied_object(at, found);
        if (!object)
            return object.failure();
        if (*object)
            return expressions.member_function_call(
                SyntaxElement(), at, name, **object, found, call_arguments,
                written, at, none_value, given);
        /* ([basic.lookup.argdep]/1: an unqualified name's alone) */
        WrittenQualifier qualifier = callee.written_qualifier();
        bool unqualified = qualifier.levels == 0 && !qualifier.global;
        return expressions.named_call(SyntaxElement(), at, name, found,
                                      !explicit_ && unqualified, call_arguments,
                                      written, none_value, given);
    }
    default:
        return context.not_yet(at, "temp.inst",
                               "this dependent expression instantiated");
    }
}

/* [temp.dep.expr]/5: E1.name, E1 substituted, the name looked up in its
   class */
Analysed<MemberLookup> Substitution::dependent_member(Expression pattern)
{
    auto object = expression(pattern.dependent_object());
    if (!object)
        return object.failure();
    return ExpressionRules(context).member_lookup(
        pattern.where(), SyntaxElement(), pattern.where(), *object,
        pattern.unresolved_name(), pattern.is_dependent_arrow());
}

/* [stmt.pre]/4: a condition contextually converted to bool, which the
   pattern left unconverted when it was dependent */
Analysed<Expression> Substitution::condition(Expression pattern)
{
    auto made = expression(pattern);
    if (!made)
        return made.failure();
    if (!pattern.is_type_dependent())
        return *made;
    auto converted =
        ExpressionRules(context).contextually_converted(pattern.where(), *made);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return context.ill_formed(pattern.where(), "conv",
                                  "value of type '{}' is not contextually "
                                  "convertible to 'bool'",
                                  made->type());
    return **converted;
}

Analysed<Optional<Statement>>
Substitution::optional(Optional<Statement> pattern)
{
    if (!pattern)
        return Optional<Statement>();
    auto made = statement(*pattern);
    if (!made)
        return made.failure();
    return Optional<Statement>(*made);
}

Analysed<Optional<Expression>>
Substitution::optional(Optional<Expression> pattern)
{
    if (!pattern)
        return Optional<Expression>();
    auto made = expression(*pattern);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

Analysed<Statement> Substitution::statement(Statement pattern)
{
    Location at = pattern.where();
    switch (pattern.kind()) {
    case StatementKind::Compound: {
        /* [basic.scope.block]: its own block scope */
        BlockScope block(context);
        ScratchFrame<Statement> made(context.scratch);
        for (Statement s : pattern.statements()) {
            auto one = statement(s);
            if (!one)
                return one.failure();
            made.append(*one);
        }
        return new (context) CompoundNode(at, made);
    }
    case StatementKind::Return:
    case StatementKind::Expression: {
        auto operand = optional(pattern.operand());
        if (!operand)
            return operand.failure();
        if (pattern.kind() == StatementKind::Return)
            return new (context) ReturnNode(at, *operand);
        return new (context) ExpressionStatementNode(at, *operand);
    }
    case StatementKind::Declaration:
        return declaration_statement(pattern);
    case StatementKind::If: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto condition_made = condition(pattern.condition());
        if (!condition_made)
            return condition_made.failure();
        /* [temp.inst]/1, [stmt.if]/2: the discarded substatement is not
           instantiated */
        if (pattern.is_constexpr_if() &&
            !condition_made->is_value_dependent()) {
            StatementRules statements(context);
            auto held = statements.constexpr_if_value(*condition_made);
            if (!held)
                return held.failure();
            Optional<Statement> written = pattern.else_statement();
            if (*held)
                written = pattern.then_statement();
            auto taken = optional(written);
            if (!taken)
                return taken.failure();
            return statements.constexpr_if_taken(at, *init, *taken);
        }
        auto then = statement(pattern.then_statement());
        if (!then)
            return then.failure();
        auto otherwise = optional(pattern.else_statement());
        if (!otherwise)
            return otherwise.failure();
        return new (context) IfNode(at, *init, *condition_made, *then,
                                    *otherwise, pattern.is_constexpr_if());
    }
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        Optional<Expression> loop_condition;
        if (auto written = pattern.loop_condition()) {
            auto made = condition(*written);
            if (!made)
                return made.failure();
            loop_condition = *made;
        }
        auto increment = optional(pattern.increment());
        if (!increment)
            return increment.failure();
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        return new (context) LoopNode(pattern.kind(), at, *init, loop_condition,
                                      *increment, *body);
    }
    case StatementKind::Switch: {
        if (pattern.loop_condition()->is_type_dependent())
            return context.not_yet(at, "temp.inst",
                                   "a switch on a dependent condition");
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto switched = expression(*pattern.loop_condition());
        if (!switched)
            return switched.failure();
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        return new (context) LoopNode(StatementKind::Switch, at, *init,
                                      *switched, none_value, *body);
    }
    case StatementKind::Case: {
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context) CaseNode(at, pattern.case_value(), *labeled);
    }
    case StatementKind::Fallthrough:
    case StatementKind::Break:
    case StatementKind::Continue:
        return new (context) JumpNode(pattern.kind(), at);
    /* [temp.res]/8: evaluated with this instantiation's arguments */
    case StatementKind::StaticAssert: {
        auto condition = expression(pattern.assertion());
        if (!condition)
            return condition.failure();
        StaticAssertDeclaration written(
            SyntaxRef(NodeIndex(pattern.assertion_written())));
        if (Checked held = DeclarationRules(context).static_assert_holds(
                written, *condition);
            !held)
            return held.failure();
        return new (context) ExpressionStatementNode(at, none_value);
    }
    }
    return context.not_yet(at, "temp.inst", "this statement instantiated");
}

/* [stmt.dcl]: the pattern's variables declared again, of their
   substituted types, with their substituted initializers */
Analysed<Statement> Substitution::declaration_statement(Statement pattern)
{
    ScratchFrame<Variable> made(context.scratch);
    for (Variable variable : pattern.variables()) {
        auto declared_substituted = type(variable.type());
        if (!declared_substituted)
            return declared_substituted.failure();
        Optional<Type> declared = *declared_substituted;
        if (!declared)
            return context.ill_formed(variable.where(), "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        /* [temp.inst]/2: an object is defined */
        if (Checked complete = TemplateRules(context).complete(*declared);
            !complete)
            return complete.failure();
        Variable instance = context.declare_variable(
            variable.where(), variable.name(), *declared,
            {.duration = variable.storage_duration(),
             .constexpr_ = variable.is_constexpr(),
             .internal = false,
             .defined = true,
             .constinit_ = variable.is_constinit()});
        rename(variable, instance);
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .place = variable.where()});
        if (auto initializer = variable.initializer()) {
            auto value = expression(*initializer);
            if (!value)
                return value.failure();
            if (Checked checked = initialization.check_constexpr(
                    variable.where(), instance, *value);
                !checked)
                return checked.failure();
            if (Checked checked = initialization.check_constinit(
                    variable.where(), instance, *value);
                !checked)
                return checked.failure();
            context.initialize_variable(instance, *value);
        } else if (declared->as_class() && variable.type().is_dependent()) {
            /* [dcl.init]/7: default-initialized by its class's default
               constructor, chosen now */
            auto constructed = initialization.default_initialize(
                SyntaxElement(), variable.where(), *declared->as_class());
            if (!constructed)
                return constructed.failure();
            Optional<Expression> value = *constructed;
            if (!value && instance.is_constexpr())
                value = Expression(new (context) ValueInitialized(
                    variable.where(), *declared));
            if (value) {
                if (Checked checked = initialization.check_constexpr(
                        variable.where(), instance, *value);
                    !checked)
                    return checked.failure();
                context.initialize_variable(instance, *value);
            }
        }
        made.append(instance);
    }
    return new (context) DeclarationNode(pattern.where(), made);
}

} // namespace cplusplus::sema2
