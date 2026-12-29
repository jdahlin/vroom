/*
 * encodable.cpp: which types and expressions of a function template's
 * signature or constraint Mangler::type and Mangler::expression have a
 * production for ([abi:mangling-type], [abi:expressions]).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

static bool encodable_arguments(const Context &context,
                                SpecializationIndex written, uint32_t from = 0);

static bool encodable(const Context &context, TemplateArgument argument)
{
    if (argument.kind == TemplateArgumentKind::Pack)
        return encodable_arguments(context, argument.pack());
    if (argument.kind == TemplateArgumentKind::Template)
        return true;
    /* (written without its type) */
    if (argument.kind == TemplateArgumentKind::Expression)
        return encodable(context, context.expression(*argument.dependent));
    return encodable(context, context.bound_type(argument.type));
}

/* (`from`: the arguments before it are not written) */
static bool encodable_arguments(const Context &context,
                                SpecializationIndex written, uint32_t from)
{
    Specialization s = context.specialization(written);
    bool all = true;
    for (uint32_t i = from; i < s.argument_count(); i++)
        all = all && encodable(context, s.argument(i));
    return all;
}

bool encodable(const Context &context, Type type)
{
    if (!type.is_dependent())
        return true;
    if (auto pointer = type.as_pointer())
        return encodable(context, pointer->pointee());
    if (auto member = type.as_member_pointer())
        return encodable(context, member->class_type()) &&
               encodable(context, member->member_type());
    if (auto reference = type.as_reference())
        return encodable(context, reference->referred());
    if (auto array = type.as_array()) {
        /* (a value-dependent bound is written as its expression) */
        if (array->has_dependent_bound() &&
            !encodable(context, context.expression(array->dependent_bound())))
            return false;
        return encodable(context, array->element());
    }
    if (auto atomic = type.as_atomic())
        return encodable(context, atomic->value());
    if (type.is_dependent_bit_int())
        return encodable(context,
                         context.expression(type.bit_int_width_expression()));
    if (auto vector = type.as_vector()) {
        if (vector->has_dependent_size() &&
            !encodable(context, context.expression(vector->dependent_size())))
            return false;
        return encodable(context, vector->element());
    }
    if (auto function = type.as_function_type()) {
        bool all = encodable(context, function->return_type());
        for (Type parameter : function->parameter_types())
            all = all && encodable(context, parameter);
        return all;
    }
    Type unqualified = type.unqualified();
    /* (its first argument stands for the deduced type: not written) */
    if (auto constraint = unqualified.placeholder_constraint())
        return encodable_arguments(context, *constraint, 1);
    if (unqualified.as_template_parameter())
        return true;
    if (unqualified.as_deduced_class())
        return true;
    if (auto written = unqualified.as_dependent_specialization())
        return encodable_arguments(context, *written);
    if (auto name = unqualified.as_dependent_name())
        return encodable(context, name->qualifier);
    if (auto pattern = unqualified.as_pack_expansion())
        return encodable(context, *pattern);
    if (auto made = unqualified.as_transformation())
        return encodable(context, made->operand);
    if (auto pattern = unqualified.as_pack_indexed())
        return encodable(context, *pattern) &&
               encodable(context, context.expression(unqualified.pack_index()));
    if (auto operand = unqualified.as_dependent_decltype())
        return encodable(context, context.expression(*operand));
    return false;
}

/* a decltype-specifier and the members named of it, which are written as
   types are ([abi:mangling-type]) */
static bool starts_with_decltype(Type qualifier)
{
    Type innermost = qualifier.unqualified();
    while (auto name = innermost.as_dependent_name())
        innermost = name->qualifier.unqualified();
    return innermost.as_dependent_decltype().has_value();
}

static bool encodable_operands(const Context &context, Expression e)
{
    bool all = true;
    for (Expression operand : e.operands())
        all = all && encodable(context, operand);
    return all;
}

/* a <closure-type-name>'s <lambda-sig>: the parameter types (a constraint's
   and a default argument's are the template head's) */
static bool encodable_closure(const Context &context, Closure closure)
{
    if (!Context::closure_numbered(closure))
        return true;
    bool all = true;
    for (Parameter parameter : closure.call_function()->parameters())
        all = all && encodable(context, parameter.type);
    return all;
}

/* a DependentName's <base-unresolved-name>: an identifier, an operator's
   or a conversion function's name, its template arguments */
static bool encodable_dependent_name(const Context &context, Type named)
{
    auto parts = named.as_dependent_name();
    if (!parts->qualifier.is_placeholder() &&
        !encodable(context, parts->qualifier))
        return false;
    return !parts->arguments || encodable_arguments(context, *parts->arguments);
}

/* a name the mangler writes: an identifier or an operator's (a conversion
   function's and a literal operator's are written otherwise) */
static bool encodable_name(Name name)
{
    return name.is_identifier() || name.is_operator() || name.is_allocation();
}

bool written_by_list_alone(const Context &context, Expression e,
                           Expression list)
{
    if (e.kind() != ExpressionKind::Construct ||
        e.written_construction() == WrittenCast::Functional)
        return true;
    if (!e.argument_count() || !list.operand_count())
        return false;
    /* ([over.match.list]/1: the whole list is an initializer-list
       constructor's std::initializer_list, which nothing wrote) */
    Expression first = e.argument(0);
    return first.kind() == ExpressionKind::Aggregate &&
           !first.written_clauses() && !context.written_list(first) &&
           list.operand(0).kind() != ExpressionKind::BracedList;
}

/* `e` calls a constructor that has default arguments */
static bool takes_defaults(Expression e)
{
    if (e.kind() != ExpressionKind::Construct)
        return false;
    bool any = false;
    for (Parameter parameter : e.called().parameters())
        any = any || parameter.has_default;
    return any;
}

/* T{...} or T({...}), `list` as it was written: of a constructor's arguments
   the list has those it wrote, the default ones behind them are the call's */
static bool encodable_list(const Context &context, Expression e,
                           Expression list)
{
    if (!encodable(context, e.type()) || !encodable(context, list))
        return false;
    if (e.kind() != ExpressionKind::Construct)
        return true;
    /* (T({...}): the object's constructor or that of its argument, which the
       model does not say, may have been given default arguments) */
    if (e.written_construction() == WrittenCast::Functional)
        return !takes_defaults(e) &&
               (!e.argument_count() || !takes_defaults(e.argument(0)));
    if (written_by_list_alone(context, e, list))
        return true;
    bool all = true;
    for (uint32_t i = 0; i < e.argument_count(); i++) {
        Expression argument = e.argument(i);
        if (i >= list.operand_count())
            all = all && encodable(context, argument);
        else if (list.operand(i).kind() == ExpressionKind::BracedList)
            all = all && encodable_list(context, argument, list.operand(i));
    }
    return all;
}

Optional<Expression> new_list(const Context &context, Expression e)
{
    NewForm form = e.new_form();
    if (form.dependent || !form.initialized)
        return none_value;
    return context.written_list(e.operand(uint32_t{form.counted}));
}

static bool encodable_new(const Context &context, Expression e)
{
    NewForm form = e.new_form();
    auto pointer = e.type().as_pointer();
    if (!pointer || !encodable(context, e.type()) ||
        (!form.counted && pointer->pointee().as_array()))
        return false;
    /* (of one that depends on nothing, the initialized object: not the
       initializer as written, but for a list kept) */
    if (!form.dependent && form.written != NewInitializerForm::None &&
        !new_list(context, e))
        return false;
    bool all = true;
    for (uint32_t i = e.placement_start(); i < e.operand_count(); i++) {
        if (!form.dependent && i >= e.placement_start() + form.placement)
            break;
        all = all && encodable(context, e.operand(i));
    }
    if (auto list = new_list(context, e))
        all = all &&
              encodable_list(context, e.operand(uint32_t{form.counted}), *list);
    return all;
}

bool is_imaginary_literal(Expression e)
{
    return e.type().as_complex() && !e.written_clauses() &&
           e.argument_count() == 2 &&
           e.argument(0).kind() == ExpressionKind::Literal &&
           e.argument(1).kind() == ExpressionKind::Literal;
}

/* `f`, a function or a template of one, is a static member */
static bool names_static_member(Declaration f)
{
    auto function = f.as_function();
    if (auto of = f.as_template())
        if (auto pattern = of->pattern())
            function = pattern->as_function();
    return function && function->is_static_member();
}

/* a destructor's type, a template parameter's or a class's by its name */
static bool encodable_destroy(const Context &context, Expression e)
{
    Type destroyed = e.destroyed_type();
    if (!e.destroys_dependent() || !encodable(context, e.operand()))
        return false;
    if (destroyed.as_template_parameter())
        return true;
    /* (a qualified one is written with its qualifier, which is kept only as
       the type) */
    return e.destroys_virtually() && destroyed.as_class();
}

static bool encodable_requirement(const Context &context, Expression e)
{
    switch (e.requirement_kind()) {
    case RequirementKind::Type:
        return encodable(context, e.requirement_type());
    case RequirementKind::Nested:
    case RequirementKind::Simple:
    case RequirementKind::Compound:
        break;
    }
    if (!encodable(context, e.requirement_expression()))
        return false;
    /* (its first argument stands for decltype((E)): not written) */
    auto constraint = e.requirement_constraint();
    return !constraint ||
           encodable_arguments(context, constraint->written_variable(), 1);
}

bool encodable(const Context &context, Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::This:
    case ExpressionKind::Enumerator:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::MemberAddress:
    case ExpressionKind::Literal:
    /* (a local variable is a requires-expression's parameter: a function's
       own are not in scope before its body yet) */
    case ExpressionKind::Name:
        return true;
    /* (one of no numbered context by the unit's number for it) */
    case ExpressionKind::Lambda:
        return encodable_closure(context, *e.lambda_type().closure());
    case ExpressionKind::Conversion:
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Materialize:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Binary:
    case ExpressionKind::Unary:
    case ExpressionKind::Member:
    case ExpressionKind::IndirectCall:
    case ExpressionKind::Logical:
    /* ([ext:clang_vla]: a type's bounds, evaluated, are not written) */
    case ExpressionKind::VariableBound:
    case ExpressionKind::Comma:
    case ExpressionKind::Conditional:
    case ExpressionKind::ConstantProbe:
        return encodable_operands(context, e);
    case ExpressionKind::ValueInitialize:
        return encodable(context, e.type());
    case ExpressionKind::MemberPointerAccess: {
        Expression object = e.left();
        if (object.kind() == ExpressionKind::Conversion &&
            object.conversion() == ConversionKind::DerivedToBase &&
            object.written_cast() == WrittenCast::Implicit)
            object = object.operand();
        return encodable(context, object) && encodable(context, e.right());
    }
    case ExpressionKind::Noexcept:
    case ExpressionKind::BlockLiteral:
        return encodable(context, e.operand());
    case ExpressionKind::TypeTrait: {
        bool all = !e.trait_operand();
        for (Type argument : e.trait_arguments())
            all = all && encodable(context, argument);
        return all;
    }
    case ExpressionKind::SizeOf:
        if (auto captured = e.captured_pack())
            return encodable_arguments(context, *captured);
        if (auto operand = e.measured_operand();
            operand && e.is_value_dependent())
            return encodable(context, *operand);
        return encodable(context, e.measured_type());
    /* (an operator function's call may be written as the operator, a
       conversion function's or a constructor's as nothing: the model
       does not say which) */
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
        if (e.written_as_operator())
            return !e.from_rewritten_operator() &&
                   e.called().name().operator_token() !=
                       PreprocessingOpOrPunc::Arrow &&
                   encodable_operands(context, e);
        return (encodable_name(e.called().name()) ||
                e.called().name().is_literal_operator()) &&
               encodable_operands(context, e);
    case ExpressionKind::OverloadSet: {
        if (e.written_qualifier().levels == WrittenQualifier::Unnamed ||
            !encodable_name(e.overload(0).name()))
            return false;
        /* (a class member's name alone is this->name, unless each is
           static) */
        auto arguments = e.overload_arguments();
        if (!arguments) {
            bool all_static = true;
            for (uint32_t i = 0; i < e.overload_count(); i++)
                all_static = all_static && names_static_member(e.overload(i));
            return all_static ||
                   e.overload(0).scope().kind() != ScopeKind::Class;
        }
        return encodable_arguments(context, *arguments);
    }
    case ExpressionKind::VariableTemplateId:
        return e.written_qualifier().levels != WrittenQualifier::Unnamed &&
               encodable_arguments(context, e.written_variable());
    case ExpressionKind::UnresolvedName: {
        if (e.only_function())
            return true;
        if (!encodable_name(e.unresolved_name()) ||
            e.written_qualifier().levels == WrittenQualifier::Unnamed)
            return false;
        auto specified = e.type().as_dependent_specialization();
        return !specified || encodable_arguments(context, *specified);
    }
    case ExpressionKind::DependentScopeName:
        if (e.only_function())
            return true;
        if (auto alias = e.scoped_alias().template_id;
            alias && !encodable_arguments(context, *alias))
            return false;
        return (e.written_qualifier().levels != WrittenQualifier::Unnamed ||
                e.scoped_alias() ||
                starts_with_decltype(e.scoped_qualifier())) &&
               encodable(context, e.scoped_qualifier()) &&
               encodable_dependent_name(context, e.dependent_named());
    case ExpressionKind::DependentMember:
        return encodable(context, e.dependent_object()) &&
               encodable_dependent_name(context, e.dependent_named());
    case ExpressionKind::New:
        return encodable_new(context, e);
    case ExpressionKind::Delete:
        return encodable(context, e.operand());
    case ExpressionKind::Destroy:
        return encodable_destroy(context, e);
    case ExpressionKind::Throw:
        return !e.thrown() || encodable(context, *e.thrown());
    case ExpressionKind::TypeId:
        if (auto object = e.identified_object())
            return encodable(context, *object);
        return encodable(context, e.identified_type());
    case ExpressionKind::DynamicCast:
        return encodable(context, e.type()) && encodable(context, e.operand());
    case ExpressionKind::Constant:
        return e.operand().kind() == ExpressionKind::Requires &&
               encodable(context, e.operand());
    case ExpressionKind::Requires: {
        bool all = true;
        for (Parameter parameter :
             context.parameter_list(e.requirement_parameters()))
            all = all && encodable(context, parameter.type);
        for (Expression requirement : e.operands())
            all = all && encodable_requirement(context, requirement);
        return all;
    }
    /* (an array's designators are kept by their values, not as written) */
    case ExpressionKind::Designated:
        return !e.designator().array && encodable(context, e.operand());
    case ExpressionKind::BracedList:
        return encodable_operands(context, e);
    /* (one of a list with no type, and a list whose clauses are not the elements one for
       one: the model does not say how it is written) */
    case ExpressionKind::Construct:
        if (is_imaginary_literal(e))
            return true;
        if (e.is_implicit_construction())
            return encodable(context, e.argument(0));
        if (auto list = context.written_list(e))
            return encodable_list(context, e, *list);
        if (e.written_construction() == WrittenCast::Implicit ||
            !encodable(context, e.type()))
            return false;
        /* (a cast's default arguments are not written, a list's are) */
        if (e.written_construction() != WrittenCast::Braced &&
            e.written_of_one())
            return encodable(context, e.argument(0));
        return encodable_operands(context, e);
    case ExpressionKind::Aggregate: {
        if (is_imaginary_literal(e))
            return true;
        if (auto list = context.written_list(e))
            return encodable_list(context, e, *list);
        auto clauses = e.written_clauses();
        if (!clauses || *clauses > e.argument_count() ||
            !encodable(context, e.type()))
            return false;
        bool all = true;
        for (uint32_t i = 0; i < *clauses; i++)
            all = all && e.argument(i).kind() != ExpressionKind::Aggregate &&
                  encodable(context, e.argument(i));
        return all;
    }
    case ExpressionKind::Dependent:
        /* (Initialize is a statement's) */
        if (e.dependent_form() == DependentForm::Initialize ||
            e.dependent_form() == DependentForm::VaArg ||
            e.dependent_form() == DependentForm::Suspend ||
            e.dependent_form() == DependentForm::GenericSelection ||
            e.dependent_form() == DependentForm::GenericAssociation)
            return false;
        /* (C++23's several subscripts: clang's encoding not taken yet) */
        if (e.dependent_form() == DependentForm::Subscript &&
            e.operand_count() != 2)
            return false;
        if (e.dependent_form() == DependentForm::Cast &&
            static_cast<WrittenCast>(e.dependent_operator()) ==
                WrittenCast::ConvertVector)
            return false;
        if ((e.dependent_form() == DependentForm::Cast ||
             (e.dependent_form() == DependentForm::Construct &&
              !e.is_decay_copy())) &&
            !encodable(context, e.type()))
            return false;
        return encodable_operands(context, e);
    default:
        return false;
    }
}

} // namespace cplusplus::sema

} // extern "C++"
