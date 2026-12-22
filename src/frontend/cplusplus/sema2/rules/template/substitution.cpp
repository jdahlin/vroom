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
#include "../declaration/type-transformation.h"
#include "../class/abstract-classes.h"
#include "../../context/statement-nodes.h"
#include "../../context/specializations.h"
#include "templates.h"
#include "../expression/lambda.h"
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../conversion/standard-conversions.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "../class/member-lookup.h"
#include "../declaration/declarations.h"
#include "../expression/constant-expression.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/overloaded-address.h"
#include "../statement/range-for.h"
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

/* [dcl.fct]/6: a function type with a cv-qualifier-seq or a ref-qualifier,
   which no pointer or reference is to */
static bool of_object_function(Type t)
{
    auto function = t.as_function_type();
    return function && function->qualifiers().of_object();
}

/* [temp.inst]/1, [temp.deduct]/8: a type with the arguments in place;
   none for one the arguments make invalid (/11.1-/11.11: a pointer to a
   reference, a reference to void, an array of them or of functions); a
   failure, reported, of what substituting it instantiated */
Substituted<Type> Substitution::type(Type pattern)
{
    if (!pattern.is_instantiation_dependent() && currents.empty() &&
        bindings.empty())
        return made(pattern);
    if (pattern.form() == TypeForm::Fundamental)
        return made(pattern);
    if (auto enumeration = pattern.as_enumeration()) {
        if (auto instance = instance_of(*enumeration))
            return made(Type::of_enumeration(*instance->as_enumeration())
                            .qualified(pattern.qualifiers()));
        return made(pattern);
    }
    if (pattern.form() == TypeForm::Class) {
        if (Checked found = member_specialization(*pattern.as_class()); !found)
            return found.failure();
        /* [temp.dep.type]/1: the current instantiation */
        if (auto instance = instance_of(*pattern.as_class()))
            return made(Type::of_class(*instance->as_class())
                            .qualified(pattern.qualifiers()));
        return made(pattern);
    }
    if (auto function = pattern.as_function_type()) {
        if (!pattern.is_instantiation_dependent())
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
            (*element)->as_function_type() || abstract_class(**element))
            return invalid();
        if (array->has_dependent_bound()) {
            auto bound =
                expression(context.expression(array->dependent_bound()));
            if (!bound)
                return bound.failure();
            InitializationRules initialization(context);
            auto read = initialization.pointer_value(
                ConversionRules(context).promote_enumeration(*bound));
            if (!read)
                return read.failure();
            auto value = initialization.constant_value(*read);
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
    if (unqualified.is_decltype_auto())
        return made(pattern);
    if (auto pointer = unqualified.as_pointer()) {
        auto pointee = type(pointer->pointee());
        if (!pointee)
            return pointee.failure();
        if (!*pointee || (*pointee)->as_reference() ||
            of_object_function(**pointee))
            return invalid();
        return made(context.pointer_to(**pointee).qualified(cv));
    }
    if (auto vector = unqualified.as_vector())
        return vector_type(*vector, cv);
    if (auto pointer = unqualified.as_member_pointer()) {
        auto of = type(pointer->class_type());
        if (!of)
            return of.failure();
        auto member = type(pointer->member_type());
        if (!member)
            return member.failure();
        /* [temp.deduct]/11: a "pointer to member of T" of a T that is no
           class type is invalid; [dcl.mptr]/3: nor to a member of
           reference type or cv void */
        if (!*of || !*member ||
            (!(*of)->as_class() && !(*of)->is_dependent()) ||
            (*member)->as_reference() || (*member)->is_void())
            return invalid();
        return made(context.member_pointer_to((*of)->unqualified(), **member)
                        .qualified(cv));
    }
    if (auto reference = pattern.as_reference()) {
        auto referred = type(reference->referred());
        if (!referred)
            return referred.failure();
        if (!*referred || (*referred)->is_void() ||
            of_object_function(**referred))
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
    /* [ext:clang_type_traits]: a transformation, of the substituted type */
    if (auto transformation = unqualified.as_transformation()) {
        auto operand = type(transformation->operand);
        if (!operand)
            return operand.failure();
        if (!*operand)
            return invalid();
        Diagnostics::Trap trap(context);
        auto transformed = TypeTransformationRules(context).transformed(
            point, transformation->which, **operand);
        if (!transformed && trap.sprung())
            return invalid();
        if (!transformed)
            return transformed.failure();
        if (transformed->as_reference() || transformed->as_function_type())
            return made(*transformed);
        return made(context.qualified(*transformed, cv));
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
        /* [temp.deduct]/8: an expression of a type, "If a substitution
           results in an invalid type or expression, type deduction
           fails" */
        Diagnostics::Trap trap(context);
        auto value = expression(context.expression(*argument.dependent));
        if (trap.sprung())
            return false;
        if (!value)
            return value.failure();
        if (value->is_type_dependent() || value->is_value_dependent() ||
            (*substituted)->is_dependent()) {
            made.append(
                TemplateArgument::of_expression(**substituted, value->index()));
            continue;
        }
        auto constant = InitializationRules(context).converted_constant(
            **substituted, *value, "non-type template argument");
        if (trap.sprung())
            return false;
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
    made.qualify_as(declared);
    made.scope = none_value;
    /* [temp.inst]/15: "The noexcept-specifier of a function template
       specialization is not instantiated along with the function
       declaration; it is instantiated when needed ([except.spec])." */
    if (pattern.parameters().exception_state() == ExceptionState::Known) {
        made.exception = none_value;
        made.non_throwing = pattern.parameters().non_throwing();
    } else {
        made.exception = context.exception_specification(
            {.state = ExceptionState::Uninstantiated});
    }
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
    list.set_qualifiers(pattern.qualifiers());
    for (Type parameter : parameters)
        context.add_parameter(
            list, {.type = parameter, .where = point, .name = none_value});
    Type built = context.function_type(**returns, list);
    context.drop_parameters(list);
    return made(built);
}

Substituted<Type> Substitution::vector_type(VectorType pattern, CvQualifiers cv)
{
    auto element = type(pattern.element());
    if (!element)
        return element.failure();
    if (!*element)
        return invalid();
    Type of = context.unqualified(**element);
    bool extended = pattern.is_extended();
    uint64_t size = pattern.lanes();
    if (pattern.has_dependent_size()) {
        auto written = expression(context.expression(pattern.dependent_size()));
        if (!written)
            return written.failure();
        /* (a member template's own parameters) */
        if (written->is_value_dependent() || (of.is_dependent() && !extended))
            return made(context.dependent_vector_of(of, *written, extended)
                            .qualified(cv));
        InitializationRules initialization(context);
        auto read = initialization.pointer_value(
            ConversionRules(context).promote_enumeration(*written));
        if (!read)
            return read.failure();
        auto value = initialization.constant_value(*read);
        if (!value)
            return value.failure();
        if (!*value)
            return invalid();
        size = **value;
    }
    if (!of.is_dependent() && !is_lane_type(of, extended))
        return invalid();
    if (!pattern.has_dependent_size())
        return made(
            context.vector_of(of, pattern.lanes(), extended).qualified(cv));
    Diagnostics::Trap trap(context);
    auto lanes = vector_lanes(context, point, of, size, extended);
    if (!lanes && trap.sprung())
        return invalid();
    if (!lanes)
        return lanes.failure();
    return made(context.vector_of(of, *lanes, extended).qualified(cv));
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

/* [temp.inst]/7: the specialization of the substituted arguments */
Analysed<Expression> Substitution::variable_template_id(Expression pattern)
{
    Location at = pattern.where();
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
        return new (context) LiteralExpression(at, pattern.type(), *satisfied,
                                               LiteralCategory::Boolean);
    }
    auto variable =
        TemplateRules(context).variable_specialization(of, made.span(), at);
    if (!variable)
        return variable.failure();
    return new (context) VariableName(at, *variable);
}

/* [temp.dep.constexpr]: asked again of the substituted types */
Analysed<Expression> Substitution::type_trait(Expression pattern)
{
    Location at = pattern.where();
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
    return ExpressionRules(context).trait_value(at, pattern.trait(),
                                                {types.data(), types.size()});
}

/* [temp.dep.constexpr]/3: measured again, of the substituted type or
   operand */
Analysed<Expression> Substitution::size_of(Expression pattern)
{
    Location at = pattern.where();
    /* [temp.dep.constexpr]/3: measured again, of the substituted type
       or operand */
    if (!pattern.is_value_dependent())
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

/* [ext:gnu_statement_expressions]: its statements substituted */
Analysed<Expression> Substitution::statement_expression(Expression pattern)
{
    Location at = pattern.where();
    if (!pattern.is_value_dependent())
        return pattern;
    StatementRules statements(context);
    BlockScope whole(context);
    context.restrict_entry(ScopeEntry::StatementExpression);
    BlockScope block(context);
    ScratchFrame<Statement> made(context.scratch);
    Optional<Statement> last;
    for (Statement s : pattern.body().statements()) {
        if (last)
            made.append(*last);
        auto one = statement(s);
        if (!one)
            return one.failure();
        last = *one;
    }
    if (last && last->kind() == StatementKind::Expression && last->operand()) {
        auto value = statements.block_value(*last->operand());
        if (!value)
            return value.failure();
        last = Statement(new (context)
                             ExpressionStatementNode(last->where(), *value));
    }
    if (last)
        made.append(*last);
    return statements.block_expression(
        at, new (context) CompoundNode(pattern.body().where(), made));
}

/* [expr.typeid]: identified again */
Analysed<Expression> Substitution::type_identity(Expression pattern)
{
    Location at = pattern.where();
    auto object = pattern.identified_object();
    if (object) {
        /* [expr.typeid]/3: unevaluated until its type is known to be a
           polymorphic class, as in type_identification() */
        {
            Restore<uint32_t> unevaluated(context.unevaluated,
                                          context.unevaluated + 1);
            auto made = expression(*object);
            if (!made)
                return made.failure();
            auto identity =
                ExpressionRules(context).typeid_value(at, made->type(), *made);
            if (!identity || !identity->identifies_dynamic_type())
                return identity;
        }
        auto made = expression(*object);
        if (!made)
            return made.failure();
        return ExpressionRules(context).typeid_value(at, made->type(), *made);
    }
    auto identified = type(pattern.identified_type());
    if (!identified)
        return identified.failure();
    if (!*identified)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    return ExpressionRules(context).typeid_value(at, **identified, none_value);
}

Analysed<Expression> Substitution::expression(Expression pattern)
{
    Location at = pattern.where();
    if (shared && shared->from == pattern)
        return shared->to;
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
    /* [expr.unary.op]/3: &T::m, a pointer to member when T has a
       non-static m (/4: not in parentheses) */
    case ExpressionKind::Dependent:
        if (pattern.dependent_form() == DependentForm::AddressOf) {
            Expression named = pattern.operand(0);
            if (named.kind() == ExpressionKind::DependentScopeName &&
                named.parentheses() == 0) {
                auto member = scoped_member_address(at, named);
                if (!member)
                    return member.failure();
                if (*member)
                    return **member;
            }
        }
        break;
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
    /* [over.over]: the functions are as they were named; the explicit
       arguments substituted, a template-id may name one function now */
    case ExpressionKind::OverloadSet: {
        if (!currents.empty())
            for (uint32_t i = 0; i < pattern.overload_count(); i++)
                if (pattern.overload(i).scope().kind() == ScopeKind::Class)
                    return context.not_yet(at, "over.over",
                                           "an overload set of the current "
                                           "instantiation's members");
        auto written = pattern.overload_arguments();
        if (!written || !pattern.is_type_dependent())
            return pattern;
        ScratchFrame<Declaration> candidates(context.scratch);
        for (uint32_t i = 0; i < pattern.overload_count(); i++)
            candidates.append(pattern.overload(i));
        ScratchFrame<TemplateArgument> made(context.scratch);
        auto valid = substituted_arguments(*written, made);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return context.ill_formed(at, "temp.deduct",
                                      "an explicit template argument invalid "
                                      "with the template's arguments");
        bool dependent = false;
        for (TemplateArgument argument : made)
            dependent = dependent || context.is_dependent(argument);
        Expression set = new (context) OverloadSetNode(
            at, candidates.span(),
            Specializations(context).written(
                context.specialization(*written).of(), made.span()),
            pattern.overload_address(), dependent);
        if (dependent)
            return set;
        return OverloadedAddress(context).alone(set);
    }
    case ExpressionKind::VariableTemplateId:
        return variable_template_id(pattern);
    case ExpressionKind::TypeTrait:
        return type_trait(pattern);
    case ExpressionKind::SizeOf:
        return size_of(pattern);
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
    case ExpressionKind::StatementExpression:
        return statement_expression(pattern);
    case ExpressionKind::LabelAddress:
        return StatementRules(context).address_of_label(at,
                                                        pattern.label().name());
    /* [impl.clang]: probed again of the substituted operand */
    case ExpressionKind::ConstantProbe: {
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        if (*made == pattern.operand() && !pattern.is_value_dependent())
            return pattern;
        return ExpressionRules(context).constant_probe(at, *made);
    }
    /* [expr.unary.noexcept]/3: of the substituted operand, unevaluated */
    case ExpressionKind::Noexcept: {
        Restore<uint32_t> operand_of(context.unevaluated,
                                     context.unevaluated + 1);
        auto made = expression(pattern.operand());
        if (!made)
            return made.failure();
        return ExpressionRules(context).noexcept_of(at, *made);
    }
    case ExpressionKind::Name: {
        /* the pattern's parameter or local variable is the
           instantiation's */
        Declaration named = pattern.named();
        if (auto bound = renamed(named))
            if (auto variable = bound->as_variable())
                return new (context) VariableName(at, *variable);
        /* (a default argument's of a local class, used after the body that
           has the variable was made) */
        if (named.scope().is_block() && named.scope().function() &&
            named.is_pattern())
            return context.not_yet(at, "temp.inst",
                                   "a variable of a template's body named "
                                   "outside it");
        if (Checked found = member_specialization(named); !found)
            return found.failure();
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
    /* (its type is the instantiation's enumeration, or its value's before
       that is complete) */
    case ExpressionKind::Enumerator: {
        if (Checked found = member_specialization(pattern.named()); !found)
            return found.failure();
        auto instance = declaration(pattern.named());
        if (*instance == pattern.named())
            return pattern;
        return new (context) EnumeratorName(at, *instance->as_enumerator());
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
        return type_identity(pattern);
    }
    default:
        break;
    }
    ScratchFrame<Expression> substituted(context.scratch);
    Restore<Optional<SharedOperand>> operand(shared, shared);
    bool assignment = pattern.kind() == ExpressionKind::Assignment;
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
        if (assignment && child == pattern.assigned_operand())
            shared = SharedOperand{.from = child, .to = *made};
    }
    if (pattern.kind() == ExpressionKind::Dependent ||
        pattern.kind() == ExpressionKind::DependentMember)
        return dependent(pattern, substituted);
    /* [dcl.init.list]: a braced-init-list has no type, a designated clause
       its initializer's */
    if (pattern.kind() == ExpressionKind::BracedList ||
        pattern.kind() == ExpressionKind::Designated) {
        if (!changed)
            return pattern;
        Type none = Type::fundamental(FundamentalType::Void);
        if (pattern.kind() == ExpressionKind::Designated)
            none = substituted[0].type();
        return context.rebuilt(pattern, substituted.span(), none, none_value);
    }
    /* (a node of the current instantiation: its type and the member it
       names are the specialization's) */
    Optional<Declaration> named = pattern.declaration();
    Optional<Declaration> renamed;
    if (named) {
        if (Checked found = member_specialization(*named); !found)
            return found.failure();
        renamed = declaration(*named);
    }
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
    if (!same_declaration) {
        if (auto function = renamed->as_function();
            function && (!function->is_pure() || pattern.is_qualified_call()))
            if (Checked defined =
                    TemplateRules(context).function_named(*function);
                !defined)
                return defined.failure();
        if (auto variable = renamed->as_variable()) {
            if (Checked defined =
                    TemplateRules(context).variable_named(*variable);
                !defined)
                return defined.failure();
            /* (the bound its definition gave it) */
            if (made_type->as_array())
                made_type = variable->type();
        }
    }
    if (!changed && same_declaration && *made_type == pattern.type())
        return pattern;
    /* [expr.ref]/6.1, [expr.prim.id.unqual]/2: a member or variable of a
       reference type the arguments gave: an lvalue of what it refers to */
    if (auto reference = made_type->as_reference(); reference && renamed) {
        auto member = renamed->as_data_member();
        if (member && pattern.kind() == ExpressionKind::Member)
            return new (context) DataMemberAccess(
                at, substituted[0], *member, reference->referred(),
                ValueCategory::Lvalue, pattern.through_arrow());
        auto variable = renamed->as_variable();
        if (variable && pattern.kind() == ExpressionKind::Name)
            return new (context) VariableName(at, *variable);
    }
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
    for (Declaration d : *found)
        if (!d.as_function() && !d.as_template())
            return context.not_yet(at, "class.qual",
                                   "a qualified call of a member other than "
                                   "a function");
    ScratchFrame<Expression> call_arguments(context.scratch);
    for (uint32_t i = 1; i < operands.size(); i++)
        call_arguments.append(operands[i]);
    ScratchFrame<SyntaxElement> written(context.scratch);
    ExpressionRules expressions(context);
    if (names_non_static_member(*found) &&
        expressions.implies_object(*found->first())) {
        auto object = expressions.implicit_object(at, *found->first());
        if (!object)
            return object.failure();
        auto target = expressions.member_lookup(at, SyntaxElement(), at,
                                                *object, name, false, *c);
        if (!target)
            return target.failure();
        return expressions.member_function_call(
            SyntaxElement(), at, name, target->object, target->found,
            call_arguments, written, at, none_value, none_value, true);
    }
    return expressions.named_call(SyntaxElement(), at, name, *found, false,
                                  call_arguments, written);
}

/* [over.call.func]/3: an unqualified call that names members of the
   pattern's class, or of a base class: the specialization's own ones
   ([temp.dep.type]/1), of the object expression (*this) when one is a
   non-static member function */
Analysed<Expression>
Substitution::member_call(Expression callee, Class pattern,
                          const ScratchFrame<Expression> &operands)
{
    Location at = callee.where();
    Name name = callee.unresolved_name();
    if (callee.type().as_dependent_specialization())
        return context.not_yet(at, "temp.arg.explicit",
                               "a dependent call of a member template-id");
    Class members = pattern;
    if (auto instance = instance_of(pattern))
        members = *instance->as_class();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(members), name, SyntaxElement());
    if (!found)
        return found.failure();
    for (Declaration d : *found)
        if (!d.as_function() && !d.as_template())
            return context.not_yet(at, "temp.dep.candidate",
                                   "a dependent call through an object");
    ScratchFrame<Expression> given(context.scratch);
    for (uint32_t i = 1; i < operands.size(); i++)
        given.append(operands[i]);
    ScratchFrame<SyntaxElement> written(context.scratch);
    ExpressionRules expressions(context);
    if (!found->has_non_static_member_function())
        return expressions.named_call(SyntaxElement(), at, name, *found, false,
                                      given, written);
    auto object = expressions.implicit_object(at, *found->first());
    if (!object)
        return object.failure();
    return expressions.member_function_call(SyntaxElement(), at, name, *object,
                                            *found, given, written, at);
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

Analysed<Optional<Expression>>
Substitution::scoped_member_address(Location at, Expression named)
{
    auto enclosing = type(named.scoped_qualifier());
    if (!enclosing)
        return enclosing.failure();
    if (!*enclosing || (*enclosing)->is_dependent())
        return Optional<Expression>();
    auto c = (*enclosing)->as_class();
    if (!c)
        return Optional<Expression>();
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    auto found = QualifiedNameRules(context).lookup(
        QualifiedRegion::of_class(*c), named.unresolved_name(),
        SyntaxElement());
    if (!found)
        return found.failure();
    return ExpressionRules(context).member_address(at, named.where(), *found,
                                                   *c);
}

Optional<Declaration> Substitution::renamed(Declaration from) const
{
    for (uint32_t i = bindings.size(); i > 0; i--)
        if (bindings[i - 1].from == from)
            return bindings[i - 1].to;
    return none_value;
}

/* `member` of an instance is the pattern's `from`: made from it, or both
   from one member of a member template's own pattern */
static bool same_member(Declaration member, Declaration from)
{
    auto origin = member.instantiated_from();
    if (!origin)
        return false;
    if (*origin == from)
        return true;
    auto shared = from.instantiated_from();
    return shared && *shared == *origin;
}

Optional<Declaration> Substitution::instance_of(Declaration pattern) const
{
    for (Current current : currents)
        if (pattern == Declaration(current.from))
            return Declaration(current.to);
    if (auto local = renamed(pattern))
        return local;
    auto owner = pattern.scope().owner();
    if (!owner || !owner->as_class())
        return none_value;
    auto around = instance_of(*owner);
    if (!around)
        return none_value;
    for (Declaration member : around->as_class()->members())
        if (same_member(member, pattern))
            return member;
    return none_value;
}

Checked Substitution::member_specialization(Declaration named)
{
    /* [class.local]: a class of the body, or a member of one */
    if (auto local = named.local_type(); local && local->as_class() &&
                                         !instance_of(*local) &&
                                         local->is_pattern())
        if (auto made =
                TemplateRules(context).local_class(*this, *local->as_class());
            !made)
            return made.failure();
    if (currents.empty())
        return done;
    if (instance_of(named))
        return done;
    Optional<Class> c = named.as_class();
    Optional<Specialization> specialization;
    if (c)
        specialization = c->specialization();
    else if (auto function = named.as_function())
        specialization = function->specialization();
    if (!specialization) {
        auto owner = named.scope().owner();
        if (!owner || !owner->as_class())
            return done;
        return member_specialization(*owner);
    }
    Template of = specialization->of();
    if (Checked found = member_specialization(of); !found)
        return found;
    Optional<Template> mapped = declaration(of)->as_template();
    if (!mapped || *mapped == of)
        return done;
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (TemplateArgument argument : specialization->arguments())
        given.append(argument);
    if (!c) {
        auto made = TemplateRules(context).function_specialization(
            *mapped, given.span());
        if (!made)
            return made.failure();
        if (!*made)
            return context.not_yet(point, "temp.inst",
                                   "a member function template's "
                                   "specialization invalid with the class's "
                                   "arguments");
        rename(named, **made);
        return done;
    }
    auto instance = TemplateRules(context).class_specialization(
        *mapped, given.span(), point);
    if (!instance)
        return instance.failure();
    if (Checked complete = TemplateRules(context).complete(*instance);
        !complete)
        return complete;
    current_instantiation(*c, *instance);
    return done;
}

Optional<Declaration> Substitution::declaration(Declaration from)
{
    if (auto bound = renamed(from))
        return bound;
    /* [temp.friend], [temp.inst]/3: a friend a definition in the class
       template first declares: the one its specialization has */
    if (from.as_function() && from.is_hidden())
        for (Current current : currents)
            for (Optional<FriendIndex> f = current.to.first_friend(); f;) {
                Declaration made = context.next_friend(f);
                if (made.instantiated_from() == Optional<Declaration>(from))
                    return made;
            }
    auto owner = from.scope().owner();
    if (!owner)
        return from;
    /* (an unscoped enumeration's enumerator is a member of the class, a
       scoped one's of the enumeration) */
    auto instance = instance_of(*owner);
    if (!instance)
        return from;
    Scope members = from.scope();
    if (auto c = instance->as_class())
        members = c->members();
    else if (auto enumeration = instance->as_enumeration())
        members = enumeration->members();
    for (Declaration member : members)
        if (same_member(member, from))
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
    case DependentForm::MemberPointer:
        return expressions.member_pointer_values(at, op != 0, operands[0],
                                                 operands[1]);
    case DependentForm::Conditional:
        return expressions.conditional_values(at, at, operands[0], operands[1],
                                              operands[2]);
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
        auto written = static_cast<WrittenCast>(pattern.dependent_operator());
        if (written == WrittenCast::ConvertVector)
            return expressions.convert_vector(at, *to, operands[0]);
        /* [expr.type.conv]/2: T(e) of a class type direct-initializes */
        if (written == WrittenCast::Functional && to->as_class()) {
            InitializationRules initialization(
                context,
                {.kind = InitializedEntity::Kind::Variable, .place = at});
            ScratchFrame<Expression> given(context.scratch);
            given.append(operands[0]);
            return initialization.of_type(
                initialization.direct_initialize(*to, at, given), *to);
        }
        return expressions.explicit_conversion(at, *to, operands[0], written);
    }
    case DependentForm::Construct: {
        /* [dcl.init]/17.6.2, /16.3: T(args) direct-initialized */
        auto written =
            static_cast<DependentConstruct>(pattern.dependent_operator());
        auto destination_substituted = type(pattern.type());
        if (!destination_substituted)
            return destination_substituted.failure();
        Optional<Type> destination = *destination_substituted;
        if (!destination)
            return context.ill_formed(at, "temp.inst",
                                      "a type invalid with the template's "
                                      "arguments");
        InitializedEntity::Kind kind = InitializedEntity::Kind::Variable;
        if (written == DependentConstruct::Subobject)
            kind = InitializedEntity::Kind::Base;
        InitializationRules initialization(context,
                                           {.kind = kind, .place = at});
        /* [dcl.init.list]/3: T{args} */
        if (written == DependentConstruct::Braced)
            return initialization.of_type(initialization.list_initialize(
                                              *destination, operands[0], false),
                                          *destination);
        ScratchFrame<Expression> given(context.scratch);
        for (Expression operand : operands)
            given.append(operand);
        return initialization.of_type(
            initialization.direct_initialize(*destination, at, given),
            *destination);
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
        if (kind == InitializedEntity::Kind::Return)
            return initialization.returned_value(*destination, operands[0]);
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
                return expressions.called_value(
                    {.callee = {}, .at = at, .parenthesis = at, .closing = at},
                    *target, call_arguments, written);
            }
            return expressions.member_function_call(
                SyntaxElement(), at, member->name, member->object,
                member->found, call_arguments, written, at);
        }
        if (callee.kind() == ExpressionKind::DependentScopeName)
            return scoped_call(callee, at, operands);
        /* (a callee of any other form is substituted already) */
        if (callee.kind() != ExpressionKind::UnresolvedName) {
            ScratchFrame<Expression> call_arguments(context.scratch);
            for (uint32_t i = 1; i < operands.size(); i++)
                call_arguments.append(operands[i]);
            ScratchFrame<SyntaxElement> written(context.scratch);
            return expressions.called_value(
                {.callee = {}, .at = at, .parenthesis = at, .closing = at},
                callee, call_arguments, written);
        }
        Name name = callee.unresolved_name();
        LookupResult found;
        bool qualified = pattern.dependent_operator() == 1;
        {
            Scope in = callee.unresolved_scope();
            EnteredScope definition(context, in);
            QualifiedRegion region = QualifiedRegion::global(in);
            if (auto owner = in.owner(); owner && owner->as_namespace())
                region = QualifiedRegion::of_namespace(*owner->as_namespace());
            Analysed<LookupResult> looked_up = LookupResult();
            if (qualified)
                looked_up = QualifiedNameRules(context).lookup(region, name,
                                                               SyntaxElement());
            else
                looked_up = NameLookup(context).unqualified(name, at);
            if (!looked_up)
                return looked_up.failure();
            if (auto first = looked_up->first())
                if (auto owner = first->scope().owner())
                    if (auto c = owner->as_class())
                        return member_call(callee, *c, operands);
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
        /* [temp.dep.type]/5: a member of the current instantiation: the
           specialization's */
        if (auto first = found.first())
            if (auto owner = first->scope().owner())
                if (auto instance = instance_of(*owner);
                    instance && instance->as_class()) {
                    auto members = MemberLookupRules(context).lookup(
                        *instance->as_class(), name, at);
                    if (!members)
                        return members.failure();
                    found = members->found;
                }
        for (Declaration d : found)
            if (!d.as_function() && !d.as_template())
                return context.not_yet(at, "temp.dep.candidate",
                                       "a dependent call through an object");
        if (found.empty() && !qualified) {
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
        /* [over.call.func]/3: "the implied object argument is (*this)" */
        if (found.has_non_static_member_function() &&
            expressions.implies_object(*found.first())) {
            if (explicit_)
                return context.not_yet(at, "temp.arg.explicit",
                                       "a member function template's "
                                       "explicit arguments instantiated");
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
                                      !explicit_ && !qualified, call_arguments,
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

/* [dcl.spec.auto]/12: the return type of the function instantiated is
   deduced from the return statements made */
bool Substitution::deduces_return() const
{
    auto f = context.enclosing_function();
    return f && f->declared_return_type().has_placeholder();
}

/* [dcl.spec.auto]/1: a variable whose placeholder type this instantiation
   deduces: its type, and its initializer converted to it */
Analysed<Substitution::Deduced> Substitution::deduced(Variable pattern)
{
    Location at = pattern.where();
    auto written = type(pattern.declared_type());
    if (!written)
        return written.failure();
    if (!*written)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    auto value = expression(*pattern.initializer());
    if (!value)
        return value.failure();
    auto found = DeclarationRules(context).deduced_type(at, pattern.name(),
                                                        **written, *value);
    if (!found)
        return found.failure();
    /* ([temp.mem]: within an enclosing template still) */
    if (found->completed.is_dependent())
        return context.not_yet(at, "temp.inst",
                               "a placeholder type still dependent once "
                               "instantiated");
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto converted = initialization.copy_initialize(found->completed, *value);
    if (!converted)
        return converted.failure();
    return Deduced{.type = found->completed, .initializer = *converted};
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
        Statement compound = new (context) CompoundNode(at, made);
        /* ([stmt.goto], [stmt.dcl]/3: the function's body) */
        if (context.scope().enclosing()->kind() ==
            ScopeKind::FunctionParameters)
            if (Checked checked = StatementRules(context).check_jumps(true);
                !checked)
                return checked.failure();
        return compound;
    }
    case StatementKind::Return:
    case StatementKind::Expression: {
        auto operand = optional(pattern.operand());
        if (!operand)
            return operand.failure();
        if (pattern.kind() == StatementKind::Return && deduces_return())
            return StatementRules(context).returned(at, *operand, false);
        if (pattern.kind() == StatementKind::Return)
            return new (context) ReturnNode(at, *operand);
        return new (context) ExpressionStatementNode(at, *operand);
    }
    case StatementKind::Declaration:
        return declaration_statement(pattern);
    case StatementKind::If: {
        BlockScope block(context);
        ScopeEntry entry = ScopeEntry::Free;
        if (pattern.is_constexpr_if())
            entry = ScopeEntry::ConstexprIf;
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
            auto taken = substatement(written, entry);
            if (!taken)
                return taken.failure();
            return statements.constexpr_if_taken(at, *init, *taken);
        }
        auto then = substatement(pattern.then_statement(), entry);
        if (!then)
            return then.failure();
        auto otherwise = substatement(pattern.else_statement(), entry);
        if (!otherwise)
            return otherwise.failure();
        return new (context) IfNode(at, *init, *condition_made, **then,
                                    *otherwise, pattern.is_constexpr_if());
    }
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto declared = optional(pattern.condition_declaration());
        if (!declared)
            return declared.failure();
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
        auto body = substatement(pattern.body(), ScopeEntry::Free);
        if (!body)
            return body.failure();
        if (*declared)
            return new (context)
                ConditionLoopNode(pattern.kind(), at, **declared,
                                  *loop_condition, *increment, **body);
        return new (context) LoopNode(pattern.kind(), at, *init, loop_condition,
                                      *increment, **body);
    }
    case StatementKind::Switch: {
        BlockScope block(context);
        auto init = optional(pattern.init_statement());
        if (!init)
            return init.failure();
        auto given = expression(*pattern.loop_condition());
        if (!given)
            return given.failure();
        StatementRules statements(context);
        Expression switched = *given;
        if (pattern.loop_condition()->is_type_dependent()) {
            auto promoted = statements.switch_condition(at, switched);
            if (!promoted)
                return promoted.failure();
            switched = *promoted;
        }
        Type switch_type = switched.type().unqualified();
        Restore<Context::Nesting> nesting(
            context.nesting, statements.switch_nesting(switch_type));
        auto body = substatement(pattern.body(), ScopeEntry::Free);
        if (!body)
            return body.failure();
        if (Checked distinct = statements.distinct_cases(**body, switch_type);
            !distinct)
            return distinct.failure();
        return new (context) LoopNode(StatementKind::Switch, at, *init,
                                      switched, none_value, **body);
    }
    case StatementKind::Case: {
        StatementRules statements(context);
        if (Checked checked = statements.jump_into_scope(at); !checked)
            return checked.failure();
        auto value = case_constant(pattern.case_expression());
        if (!value)
            return value.failure();
        auto last = case_constant(pattern.case_last_expression());
        if (!last)
            return last.failure();
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context) CaseNode(at, *value, *last, *labeled);
    }
    /* [except.pre] */
    case StatementKind::Try: {
        auto body = substatement(pattern.body(), ScopeEntry::Try);
        if (!body)
            return body.failure();
        ScratchFrame<Statement> handlers(context.scratch);
        for (Statement one : pattern.handlers()) {
            auto made = statement(one);
            if (!made)
                return made.failure();
            handlers.append(*made);
        }
        if (context.scope().kind() == ScopeKind::FunctionParameters)
            if (Checked checked = StatementRules(context).check_jumps(true);
                !checked)
                return checked.failure();
        return new (context) TryNode(at, **body, handlers);
    }
    case StatementKind::Handler: {
        BlockScope block(context);
        context.restrict_entry(ScopeEntry::Handler);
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
    /* [stmt.label]: the instantiation's own labels, of the same names */
    case StatementKind::Label: {
        auto placed =
            StatementRules(context).placed_label(pattern.label().name(), at);
        if (!placed)
            return placed.failure();
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context)
            LabelNode(StatementKind::Label, at, *placed, *labeled);
    }
    case StatementKind::LocalLabel: {
        Label made = context.make_label(pattern.label().name(), at, true);
        auto labeled = statement(pattern.labeled());
        if (!labeled)
            return labeled.failure();
        return new (context)
            LabelNode(StatementKind::LocalLabel, at, made, *labeled);
    }
    case StatementKind::Goto: {
        StatementRules statements(context);
        return statements.jump_to(
            at, statements.label_named(pattern.label().name(), at, false));
    }
    case StatementKind::Assume: {
        auto operand = expression(*pattern.operand());
        if (!operand)
            return operand.failure();
        return StatementRules(context).assume(at, *operand, false);
    }
    case StatementKind::Assembly: {
        StatementRules statements(context);
        Assembly assembly = pattern.assembly();
        ScratchFrame<AssemblyPart> parts(context.scratch);
        for (AssemblyPart part : assembly.parts()) {
            if (part.operand) {
                auto operand = expression(*part.operand);
                if (!operand)
                    return operand.failure();
                part.operand = *operand;
            }
            if (part.label)
                part.label =
                    statements.label_named(part.label->name(), at, false);
            parts.append(part);
        }
        return statements.assembly(at, assembly.form(), parts);
    }
    case StatementKind::ComputedGoto: {
        auto target = expression(*pattern.operand());
        if (!target)
            return target.failure();
        return StatementRules(context).jump_through(at, *target);
    }
    case StatementKind::RangeFor:
        return range_for(pattern);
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

/* [stmt.select]/2, [stmt.iter]/2: a substatement, a block scope */
Analysed<Optional<Statement>>
Substitution::substatement(Optional<Statement> pattern, ScopeEntry entry)
{
    BlockScope block(context);
    context.restrict_entry(entry);
    return optional(pattern);
}

/* [stmt.switch]/2: a case's constant of the instantiation's switch */
Analysed<Optional<Expression>>
Substitution::case_constant(Optional<Expression> pattern)
{
    if (!pattern)
        return Optional<Expression>();
    auto made = expression(*pattern);
    if (!made)
        return made.failure();
    auto constant = StatementRules(context).case_constant(
        *made, *context.nesting.switch_type);
    if (!constant)
        return constant.failure();
    return Optional<Expression>(*constant);
}

/* [dcl.spec.auto]/1: of the types a placeholder is deduced for */
static bool has_placeholder(Type type)
{
    if (auto reference = type.as_reference())
        return has_placeholder(reference->referred());
    if (auto pointer = type.as_pointer())
        return has_placeholder(pointer->pointee());
    return type.is_placeholder();
}

/* [stmt.ranged]: what the statement is equivalent to, of the range the
   arguments make */
Analysed<Statement> Substitution::range_for(Statement pattern)
{
    Location at = pattern.where();
    BlockScope block(context);
    auto range = expression(pattern.range());
    if (!range)
        return range.failure();
    Variable variable = pattern.range_variable();
    auto declared = type(pattern.range_declared_type());
    if (!declared)
        return declared.failure();
    if (!*declared)
        return context.ill_formed(at, "temp.inst",
                                  "a type invalid with the template's "
                                  "arguments");
    NamedDeclaration again{.at = variable.where(),
                           .id = {},
                           .name = variable.name(),
                           .type = **declared,
                           .placeholder = has_placeholder(**declared),
                           .constexpr_ = variable.is_constexpr()};
    if (range->is_type_dependent())
        return context.not_yet(at, "temp.inst",
                               "a range-based for instantiated with a "
                               "dependent range");
    RangeForRules loop(context, range->where());
    if (Checked begun = loop.begin(*range); !begun)
        return begun.failure();
    BlockScope iteration(context);
    /* [dcl.struct.bind]: the bindings follow their variable */
    ScratchFrame<Variable> bound(context.scratch);
    bool following = true;
    for (Declaration d : variable.scope().members_after(variable)) {
        auto binding = d.as_variable();
        following = following && binding && binding->binding();
        if (following)
            bound.append(*binding);
    }
    ScratchFrame<DeclarationRules::BoundName> names(context.scratch);
    for (Variable binding : bound)
        names.append({.name = binding.name(), .where = binding.where()});
    if (names.empty()) {
        auto element = loop.element(again);
        if (!element)
            return element.failure();
        rename(variable, *element);
    } else {
        if (Checked made = loop.bindings(variable.where(), **declared, names);
            !made)
            return made.failure();
        uint32_t next = 0;
        for (Declaration d : context.scope().members_after(none_value))
            if (auto instance = d.as_variable();
                instance && instance->binding())
                rename(bound[next++], *instance);
    }
    auto body = substatement(pattern.body(), ScopeEntry::Free);
    if (!body)
        return body.failure();
    return loop.statement(at, none_value, **body);
}

/* [stmt.dcl]: the pattern's variables declared again, of their
   substituted types, with their substituted initializers */
/* `e` is the variable of a structured binding declaration: its bindings
   follow it */
bool Substitution::is_bound(Statement pattern, Variable e) const
{
    bool after = false;
    for (Variable variable : pattern.variables()) {
        if (after)
            return static_cast<bool>(variable.binding());
        after = variable == e;
    }
    return false;
}

/* [dcl.struct.bind]: the declaration of `e` and its bindings instantiated */
Checked Substitution::bind(Statement pattern, Variable e)
{
    auto declared = type(e.declared_type());
    if (!declared)
        return declared.failure();
    auto initial = expression(*e.initializer());
    if (!initial)
        return initial.failure();
    ScratchFrame<DeclarationRules::BoundName> names(context.scratch);
    bool after = false;
    for (Variable variable : pattern.variables()) {
        if (after && !variable.binding())
            break;
        if (after)
            names.append({.name = variable.name(), .where = variable.where()});
        after = after || variable == e;
    }
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    if (Checked bound =
            DeclarationRules(context).bind(e.where(), **declared, *initial,
                                           {.duration = e.storage_duration(),
                                            .constexpr_ = false,
                                            .internal = false,
                                            .defined = true},
                                           names);
        !bound)
        return bound.failure();
    /* (the pattern's binding of each new one, by its name) */
    after = false;
    ScratchFrame<Variable> instances(context.scratch);
    for (Declaration d : block.members_after(before))
        if (auto variable = d.as_variable())
            instances.append(*variable);
    uint32_t next = 0;
    for (Variable variable : pattern.variables()) {
        if (after && !variable.binding())
            break;
        if (after) {
            while (!instances[next].binding())
                next++;
            rename(variable, instances[next++]);
        }
        after = after || variable == e;
    }
    return done;
}

/* [dcl.constexpr]/10, [dcl.constinit]/2: a local variable's initializer,
   checked once the arguments are known */
Checked Substitution::initialized(Variable instance, Expression value)
{
    Location at = instance.where();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (Checked checked = initialization.check_constexpr(at, instance, value);
        !checked)
        return checked;
    if (Checked checked = initialization.check_constinit(at, instance, value);
        !checked)
        return checked;
    context.initialize_variable(instance, value);
    return done;
}

Analysed<Statement> Substitution::declaration_statement(Statement pattern)
{
    Scope block = context.scope();
    Optional<Declaration> before = block.last();
    for (Variable variable : pattern.variables()) {
        /* [dcl.struct.bind]: made with the variable they are of */
        if (variable.binding())
            continue;
        if (is_bound(pattern, variable)) {
            if (Checked bound = bind(pattern, variable); !bound)
                return bound.failure();
            continue;
        }
        if (variable.declared_type().has_placeholder()) {
            auto found = deduced(variable);
            if (!found)
                return found.failure();
            Variable instance = context.declare_variable(
                variable.where(), variable.name(), found->type,
                {.duration = variable.storage_duration(),
                 .constexpr_ = variable.is_constexpr(),
                 .internal = false,
                 .defined = true,
                 .constinit_ = variable.is_constinit(),
                 .thread_ = variable.is_thread_local()});
            rename(variable, instance);
            if (Checked aligned = TemplateRules(context).instantiate_alignment(
                    *this, variable, instance, found->type);
                !aligned)
                return aligned.failure();
            if (Checked made = initialized(instance, found->initializer); !made)
                return made.failure();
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
        if (Checked made = TemplateRules(context).complete(*declared); !made)
            return made.failure();
        /* [basic.def]/5 */
        if (declared->as_class() && !declared->is_dependent() &&
            !declared->is_complete())
            return context.ill_formed(variable.where(), "basic.def",
                                      "variable has incomplete type '{}'",
                                      *declared);
        Variable instance = context.declare_variable(
            variable.where(), variable.name(), *declared,
            {.duration = variable.storage_duration(),
             .constexpr_ = variable.is_constexpr(),
             .internal = false,
             .defined = true,
             .constinit_ = variable.is_constinit(),
             .thread_ = variable.is_thread_local()});
        rename(variable, instance);
        if (Checked aligned = TemplateRules(context).instantiate_alignment(
                *this, variable, instance, *declared);
            !aligned)
            return aligned.failure();
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .place = variable.where()});
        if (auto initializer = variable.initializer()) {
            auto value = expression(*initializer);
            if (!value)
                return value.failure();
            /* [dcl.init.aggr]/6: an array of unknown bound has as many
               elements as its initializer */
            if (auto array = declared->as_array();
                array && !array->has_bound() && value->type().as_array())
                context.complete_variable_type(instance, value->type());
            if (Checked made = initialized(instance, *value); !made)
                return made.failure();
        } else if (variable.type().is_instantiation_dependent()) {
            /* [dcl.init]/7: default-initialized by its class's default
               constructor, chosen now */
            auto constructed = initialization.default_initialize(
                SyntaxElement(), variable.where(), *declared);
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
    }
    ScratchFrame<Variable> made(context.scratch);
    for (Declaration d : block.members_after(before))
        if (auto variable = d.as_variable())
            made.append(*variable);
    return new (context) DeclarationNode(pattern.where(), made);
}

} // namespace cplusplus::sema2
