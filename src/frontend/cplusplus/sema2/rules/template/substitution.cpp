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
#include "../expression/lambda.h"
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../statement/statements.h"

namespace cplusplus::sema2
{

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
    if (!pattern.is_dependent() && currents.empty())
        return made(pattern);
    if (pattern.form() == TypeForm::Fundamental ||
        pattern.form() == TypeForm::Enumeration)
        return made(pattern);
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
        auto element = type(array->element());
        if (!element)
            return element.failure();
        if (!*element || (*element)->as_reference() || (*element)->is_void() ||
            (*element)->as_function_type())
            return invalid();
        if (array->has_dependent_bound()) {
            auto bound =
                expression(context.expression(array->dependent_bound()));
            if (!bound)
                return bound.failure();
            auto value = InitializationRules(context).constant_value(*bound);
            if (!value)
                return value.failure();
            /* [dcl.array]/1: "its value shall be greater than zero" */
            if (!*value || **value == 0 || **value > UINT32_MAX)
                return invalid();
            return made(
                context.array_of(**element, static_cast<uint32_t>(**value)));
        }
        if (array->has_bound())
            return made(context.array_of(**element, array->bound()));
        return made(context.array_of(**element, none_value));
    }
    CvQualifiers cv = pattern.qualifiers();
    Type unqualified = pattern.unqualified();
    if (unqualified.is_undeduced())
        return context.not_yet(point, "temp.inst",
                               "the type of a dependent expression "
                               "substituted");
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
    return context.not_yet(point, "temp.inst",
                           "this dependent type substituted");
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
        Checked checked = AccessRules(context).accessible(point, *first, *c);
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

/* [temp.dep.type]/9.6: a dependent simple-template-id's arguments,
   substituted (none: one invalid, [temp.deduct]/8) */
Analysed<bool>
Substitution::substituted_arguments(SpecializationIndex written,
                                    ScratchFrame<TemplateArgument> &made,
                                    uint32_t from)
{
    /* (each read by position: a specialization made below appends to
       their table) */
    uint32_t i = 0;
    for (TemplateArgument argument :
         context.specialization(written).arguments()) {
        if (i++ < from)
            continue;
        /* [temp.variadic]/7: an expansion, one argument for each of the
           pack's */
        if (argument.expansion) {
            auto pattern = context.bound_type(argument.type);
            if (expand(*pattern.as_template_parameter(), made))
                continue;
        }
        if (argument.kind == TemplateArgumentKind::Value) {
            made.append(argument);
            continue;
        }
        auto substituted = type(context.bound_type(argument.type));
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return false;
        if (argument.kind == TemplateArgumentKind::Type) {
            made.append(TemplateArgument::of_type(**substituted));
            continue;
        }
        auto valid = trapped(context.expression(*argument.dependent));
        if (!valid)
            return valid.failure();
        if (!*valid)
            return false;
        Optional<Expression> value = *valid;
        if (value->is_type_dependent() || value->is_value_dependent() ||
            (*substituted)->is_dependent()) {
            made.append(
                TemplateArgument::of_expression(**substituted, value->index()));
            continue;
        }
        auto constant = InitializationRules(context).converted_constant(
            **substituted, *value, "non-type template argument");
        if (!constant)
            return constant.failure();
        if (!*constant)
            return false;
        made.append(TemplateArgument::of_value(**substituted, **constant));
    }
    return true;
}

Substituted<Type> Substitution::specialization_type(SpecializationIndex written)
{
    /* [temp.mem]/1: a member template of the current instantiation is the
       instance's */
    Template of = context.specialization(written).of();
    if (auto mapped = declaration(of))
        if (auto t = mapped->as_template())
            of = *t;
    ScratchFrame<TemplateArgument> given(context.scratch);
    auto valid = substituted_arguments(written, given);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return invalid();
    /* (an argument of a parameter this substitution leaves: still
       dependent, [temp.dep.type]/9.6) */
    for (TemplateArgument argument : given)
        if (context.is_dependent(argument))
            return made(Specializations(context).written(of, given.span()));
    auto instance = TemplateRules(context).class_specialization(
        of, given.span(), of.where());
    if (!instance)
        return instance.failure();
    return made(Type::of_class(*instance));
}

Substituted<FunctionParameters> Substitution::parameters(Function pattern)
{
    FunctionParameters declared = pattern.declared_parameters();
    FunctionParameters made = context.parameters_start();
    made.variadic = declared.variadic;
    made.non_throwing = declared.non_throwing;
    made.object_cv = declared.object_cv;
    for (Parameter parameter : pattern.parameters()) {
        auto substituted = parameter_type(parameter.type);
        if (!substituted || !*substituted) {
            context.drop_parameters(made);
            if (!substituted)
                return substituted.failure();
            return Optional<FunctionParameters>();
        }
        context.add_parameter(made,
                              {.type = **substituted,
                               .where = parameter.where,
                               .name = parameter.name,
                               .has_default = parameter.has_default,
                               .default_argument = parameter.default_argument});
    }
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
        auto substituted = parameter_type(parameter);
        if (!substituted || !*substituted)
            return substituted;
        parameters.append(**substituted);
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
        /* [temp.param]/8: a non-type parameter names its argument's
           value, a prvalue */
        TemplateParameterPosition position = pattern.template_parameter();
        Optional<TemplateArgument> found = argument(position);
        if (!found)
            return pattern;
        const TemplateArgument &argument = *found;
        /* (still value-dependent: an enclosing template's expression) */
        if (argument.kind == TemplateArgumentKind::Expression)
            return context.expression(*argument.dependent);
        if (argument.kind != TemplateArgumentKind::Value)
            return context.ill_formed(at, "temp.arg.nontype",
                                      "a type for a non-type parameter");
        Type value_type = context.bound_type(argument.type);
        LiteralCategory category = LiteralCategory::Integer;
        if (value_type.fundamental_type() == FundamentalType::Bool)
            category = LiteralCategory::Boolean;
        return new (context)
            LiteralExpression(at, value_type, argument.value(), category);
    }
    case ExpressionKind::DependentScopeName:
        return scoped_name(pattern);
    case ExpressionKind::Lambda:
        return LambdaRules(context).instantiated(
            at, *pattern.lambda_type().closure(), *this);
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
    /* [expr.unary.noexcept]/3: asked again of the substituted operand */
    case ExpressionKind::Noexcept: {
        if (!pattern.is_value_dependent())
            break;
        Restore<uint32_t> unevaluated(context.unevaluated,
                                      context.unevaluated + 1);
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        return new (context)
            NoexceptResult(at, pattern.type(), *made,

                           !ExpressionRules::potentially_throwing(*made));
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
        if (currents.empty())
            return pattern;
        break;
    }
    /* (a closure type's: of the type the instantiation's capture has) */
    case ExpressionKind::Member: {
        auto bound = renamed(pattern.accessed_member());
        if (!bound)
            break;
        auto object = expression(pattern.object());
        if (!object)
            return object.failure();
        return ExpressionRules(context).data_member_access(
            at, *object, *bound->as_data_member(), false);
    }
    case ExpressionKind::UnresolvedName:
        return context.not_yet(at, "temp.dep.candidate",
                               "a dependent name outside a call");
    case ExpressionKind::New:
        if (pattern.new_form().dependent)
            return dependent_new(pattern);
        break;
    /* (each analysed again of the substituted operand) */
    case ExpressionKind::Delete: {
        if (!pattern.delete_form().dependent)
            break;
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        return ExpressionRules(context).delete_value(
            at, pattern.delete_form().global, pattern.delete_form().array,
            *made);
    }
    case ExpressionKind::Destroy: {
        if (!pattern.destroys_dependent())
            break;
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        auto named = type(pattern.destroyed_type());
        if (!named)
            return named.failure();
        if (!*named)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        return ExpressionRules(context).destructor_values(
            at, *made, **named, !pattern.destroys_virtually());
    }
    case ExpressionKind::Throw: {
        auto thrown = pattern.thrown();
        if (!thrown || !thrown->is_type_dependent())
            break;
        auto made = expression(*thrown);
        if (!made)
            return made.failure();
        return ExpressionRules(context).throw_value(at, *made);
    }
    case ExpressionKind::TypeId: {
        auto object = pattern.identified_object();
        if (!pattern.identified_type().is_dependent() &&
            !(object && object->is_type_dependent()))
            break;
        if (object) {
            auto made = expression(*object);
            if (!made)
                return made.failure();
            return ExpressionRules(context).typeid_value(at, made->type(),
                                                         *made);
        }
        auto identified = type(pattern.identified_type());
        if (!identified)
            return identified.failure();
        if (!*identified)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        return ExpressionRules(context).typeid_value(at, **identified,
                                                     none_value);
    }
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
            if (Checked defined = TemplateRules(context).define(*function);
                !defined)
                return defined.failure();
    if (!changed && same_declaration && *made_type == pattern.type())
        return pattern;
    return context.rebuilt(pattern, substituted.span(), *made_type, renamed);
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
        return new (context) DependentScopeNameNode(at, **enclosing, name);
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
    return none_value;
}

Optional<Class> Substitution::instance_of(Declaration pattern) const
{
    for (const Current &current : currents)
        if (pattern == Declaration(current.from))
            return current.to;
    return none_value;
}

Optional<Declaration> Substitution::declaration(Declaration from)
{
    if (auto bound = renamed(from))
        return bound;
    auto owner = from.scope().owner();
    if (!owner)
        return from;
    Optional<Class> instance = instance_of(*owner);
    if (!instance)
        return from;
    for (Declaration member : instance->members())
        if (auto origin = member.instantiated_from())
            if (*origin == from)
                return member;
    return from;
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
    uint8_t op = pattern.dependent_operator();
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
        if (pattern.dependent_operator() != 0)
            return context.not_yet(at, "temp.inst", "T{args} instantiated");
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable, .place = at});
        ScratchFrame<Expression> given(context.scratch);
        for (Expression operand : operands)
            given.append(operand);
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
                functions = functions && (d.as_function() || d.as_template());
            if (!functions) {
                auto target = expressions.member_expression(*member);
                if (!target)
                    return target.failure();
                return expressions.value_call(SyntaxElement(), at, *target,
                                              call_arguments, written, at, at);
            }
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
            return expressions.value_call(SyntaxElement(), at, callee,
                                          call_arguments, written, at, at);
        }
        Name name = callee.unresolved_name();
        LookupResult found;
        {
            EnteredScope definition(context, callee.unresolved_scope());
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
        /* [temp.dep.type]/1: a member of the current instantiation is the
           specialization's */
        if (auto first = found.first())
            if (auto owner = first->scope().owner(); owner)
                if (auto instance = instance_of(*owner)) {
                    auto members = QualifiedNameRules(context).lookup(
                        QualifiedRegion::of_class(*instance), name,
                        SyntaxElement());
                    if (!members)
                        return members.failure();
                    found = *members;
                }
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
            auto valid = substituted_arguments(*explicit_, specified);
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
        if (!found.empty() && ExpressionRules::names_non_static_member(found)) {
            if (explicit_)
                return context.not_yet(at, "temp.arg.explicit",
                                       "a member function template called "
                                       "with explicit arguments in an "
                                       "instantiation");
            auto object = expressions.implicit_object(at, *found.first());
            if (!object)
                return object.failure();
            return expressions.member_function_call(
                SyntaxElement(), at, name, *object, found, call_arguments,
                written, at);
        }
        Optional<CheckedSpan<const TemplateArgument>> given;
        if (explicit_)
            given = CheckedSpan<const TemplateArgument>(specified.span());
        return expressions.named_call(SyntaxElement(), at, name, found,
                                      !explicit_, call_arguments, written,
                                      none_value, given);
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

/* [expr.new]: a dependent one, analysed again of the substituted type,
   bound, new-placement and clauses */
Analysed<Expression> Substitution::dependent_new(Expression pattern)
{
    Location at = pattern.where();
    NewForm form = pattern.new_form();
    auto allocated = type(pattern.type().as_pointer()->pointee());
    if (!allocated)
        return allocated.failure();
    if (!*allocated)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    NewParts parts{.written = {},
                   .at = at,
                   .global = form.global,
                   .allocated = **allocated,
                   .count = none_value,
                   .form = form.written,
                   .braced = {}};
    if (auto count = pattern.element_count()) {
        auto made = expression(*count);
        if (!made)
            return made.failure();
        parts.count = *made;
    }
    /* (a frame is filled while it is the top one: the clauses, then the
       new-placement's arguments before them) */
    uint32_t start = pattern.placement_start();
    ScratchFrame<Expression> clauses(context.scratch);
    uint32_t position = 0;
    for (Expression operand : pattern.operands())
        if (position++ >= start + form.placement) {
            auto made = expression(operand);
            if (!made)
                return made.failure();
            clauses.append(*made);
        }
    ScratchFrame<Expression> placement(context.scratch);
    position = 0;
    for (Expression operand : pattern.operands()) {
        if (position >= start && position < start + form.placement) {
            auto made = expression(operand);
            if (!made)
                return made.failure();
            placement.append(*made);
        }
        position++;
    }
    return ExpressionRules(context).new_values(parts, placement, clauses);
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
        /* [dcl.spec.auto]/13: the specialization's return type is deduced */
        if (pattern.kind() == StatementKind::Return &&
            context.placeholder_return_type()) {
            StatementRules statements(context);
            if (*operand)
                return statements.return_value(at, **operand);
            if (Checked checked = statements.deduce_void_return(at); !checked)
                return checked.failure();
        }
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
    /* [except.pre] */
    case StatementKind::Try: {
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        ScratchFrame<Statement> handlers(context.scratch);
        for (Statement one : pattern.handlers()) {
            auto made = statement(one);
            if (!made)
                return made.failure();
            handlers.append(*made);
        }
        return new (context) TryNode(at, *body, handlers);
    }
    case StatementKind::Handler: {
        BlockScope block(context);
        Optional<Variable> variable;
        /* (its type as written, decided now) */
        if (auto written = pattern.caught_type();
            written && written->is_dependent()) {
            auto type_made = type(*written);
            if (!type_made)
                return type_made.failure();
            if (!*type_made)
                return context.ill_formed(at, "except.handle",
                                          "a handler's type invalid with the "
                                          "template's arguments");
            Location place = at;
            Optional<Name> name;
            auto declared = pattern.caught_variable();
            if (declared) {
                place = declared->where();
                name = declared->name();
            }
            auto caught =
                StatementRules(context).caught(place, **type_made, name);
            if (!caught)
                return caught.failure();
            if (declared && caught->variable)
                rename(*declared, *caught->variable);
            auto body = statement(pattern.body());
            if (!body)
                return body.failure();
            return new (context)
                HandlerNode(at, caught->type, caught->variable, *body);
        }
        if (auto declared = pattern.caught_variable()) {
            Variable instance = context.declare_variable(
                declared->where(), declared->name(), declared->type(),
                {.duration = StorageDuration::Automatic,
                 .constexpr_ = false,
                 .internal = false,
                 .defined = true,
                 .inline_ = false});
            context.initialize_variable(instance, *declared->initializer());
            rename(*declared, instance);
            variable = instance;
        }
        auto body = statement(pattern.body());
        if (!body)
            return body.failure();
        return new (context)
            HandlerNode(at, pattern.caught_type(), variable, *body);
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

/* [dcl.type.auto.deduct]: a variable whose placeholder the pattern's
   type-dependent initializer left undeduced: deduced from the substituted
   one, which then initializes it */
Analysed<Variable> Substitution::deduced_variable(Variable pattern)
{
    Location at = pattern.where();
    auto initial = expression(*pattern.initializer());
    if (!initial)
        return initial.failure();
    auto type = DeclarationRules(context).deduced_again(
        at, pattern.name(), pattern.type(), *initial);
    if (!type)
        return type.failure();
    if (Checked complete = TemplateRules(context).complete(*type); !complete)
        return complete.failure();
    Variable instance =
        context.declare_variable(at, pattern.name(), *type,
                                 {.duration = pattern.storage_duration(),
                                  .constexpr_ = pattern.is_constexpr(),
                                  .internal = false,
                                  .defined = true});
    rename(pattern, instance);
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto value = initialization.copy_initialize(*type, *initial);
    if (!value)
        return value.failure();
    if (pattern.is_constexpr()) {
        auto constant = initialization.is_constant(*value);
        if (!constant)
            return constant.failure();
        if (!*constant)
            return context.ill_formed(at, "dcl.constexpr",
                                      "constexpr variable '{}' must be "
                                      "initialized by a constant expression",
                                      pattern.name());
    }
    context.initialize_variable(instance, *value);
    return instance;
}

/* [stmt.dcl]: the pattern's variables declared again, of their
   substituted types, with their substituted initializers */
Analysed<Statement> Substitution::declaration_statement(Statement pattern)
{
    ScratchFrame<Variable> made(context.scratch);
    for (Variable variable : pattern.variables()) {
        if (variable.type().contains_undeduced()) {
            auto instance = deduced_variable(variable);
            if (!instance)
                return instance.failure();
            made.append(*instance);
            continue;
        }
        auto declared_substituted = type(variable.type());
        if (!declared_substituted)
            return declared_substituted.failure();
        Optional<Type> declared = *declared_substituted;
        if (!declared)
            return context.ill_formed(variable.where(), "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        Variable instance = context.declare_variable(
            variable.where(), variable.name(), *declared,
            {.duration = variable.storage_duration(),
             .constexpr_ = variable.is_constexpr(),
             .internal = false,
             .defined = true});
        rename(variable, instance);
        if (auto initializer = variable.initializer()) {
            auto value = expression(*initializer);
            if (!value)
                return value.failure();
            context.initialize_variable(instance, *value);
        } else if (declared->as_class() && variable.type().is_dependent()) {
            /* [dcl.init]/7: default-initialized by its class's default
               constructor, chosen now */
            InitializationRules initialization(
                context, {.kind = InitializedEntity::Kind::Variable,
                          .place = variable.where()});
            auto constructed = initialization.default_initialize(
                SyntaxElement(), variable.where(), *declared->as_class());
            if (!constructed)
                return constructed.failure();
            if (*constructed)
                context.initialize_variable(instance, **constructed);
        }
        made.append(instance);
    }
    return new (context) DeclarationNode(pattern.where(), made);
}

} // namespace cplusplus::sema2
