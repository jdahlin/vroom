/*
 * mangling-expression.cpp: [abi:expressions]: the expressions of a
 * function template's signature and constraints, those that
 * context/encodable.h accepts.
 *
 * What the analysis put in and no one wrote (an implicit conversion, a
 * temporary object) is not encoded, nor are parentheses: "the encoding is
 * of the expression as it appears in the source".
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema
{

itanium::OperatorName operator_of(BinaryOperator op)
{
    static constexpr auto names = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::MlMultiply,
        itanium::OperatorName::DvDivide,
        itanium::OperatorName::RmRemainder,
        itanium::OperatorName::PlPlus,
        itanium::OperatorName::MiMinus,
        itanium::OperatorName::LsLeftShift,
        itanium::OperatorName::RsRightShift,
        itanium::OperatorName::LtLess,
        itanium::OperatorName::GtGreater,
        itanium::OperatorName::LeLessEqual,
        itanium::OperatorName::GeGreaterEqual,
        itanium::OperatorName::EqEqual,
        itanium::OperatorName::NeNotEqual,
        itanium::OperatorName::AnBitwiseAnd,
        itanium::OperatorName::EoExclusiveOr,
        itanium::OperatorName::OrBitwiseOr,
        itanium::OperatorName::SsThreeWayCompare,
    });
    static_assert(names.size() ==
                  static_cast<size_t>(BinaryOperator::ThreeWay) + 1);
    return names[static_cast<uint32_t>(op)];
}

itanium::OperatorName operator_of(UnaryOperator op)
{
    static constexpr auto names = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::PsUnaryPlus,
        itanium::OperatorName::NgNegate,
        itanium::OperatorName::NtLogicalNot,
        itanium::OperatorName::CoComplement,
    });
    return names[static_cast<uint32_t>(op)];
}

/* a compound assignment's, of its BinaryOperator */
static itanium::OperatorName assignment_of(uint8_t op)
{
    static constexpr auto names = std::to_array<itanium::OperatorName>({
        itanium::OperatorName::MLMultiplyAssign,
        itanium::OperatorName::DVDivideAssign,
        itanium::OperatorName::RMRemainderAssign,
        itanium::OperatorName::PLPlusAssign,
        itanium::OperatorName::MIMinusAssign,
        itanium::OperatorName::LSLeftShiftAssign,
        itanium::OperatorName::RSRightShiftAssign,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::None,
        itanium::OperatorName::ANAndAssign,
        itanium::OperatorName::EOExclusiveOrAssign,
        itanium::OperatorName::OROrAssign,
    });
    return names[op];
}

static itanium::OperatorName logical_of(bool is_and)
{
    if (is_and)
        return itanium::OperatorName::AaLogicalAnd;
    return itanium::OperatorName::OoLogicalOr;
}

void Mangler::operands(Expression e)
{
    for (Expression operand : e.operands())
        expression(operand);
}

/*
 * [abi:expressions]:
 *
 *     <expr-primary> ::= L <type> <value number> E
 *                    ::= L <type> <value float> E
 *                    ::= L <string type> E
 *                    ::= L <nullptr type> E
 *
 * "Floating-point literals are encoded using a fixed-length lowercase
 * hexadecimal string corresponding to the internal representation"
 */
void Mangler::literal(Expression e)
{
    if (e.literal_category() == LiteralCategory::Floating) {
        floating(e.type().unqualified(), e.value());
        return;
    }
    /* "::= cv <type> _ <expression>* E  # type (expr-list), conversion with
       other than one argument" */
    if (e.literal_category() == LiteralCategory::Initialized) {
        writer.write(itanium::Terminal::CvCast);
        type(e.type());
        writer.write(itanium::Terminal::Underscore);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    if (e.literal_category() == LiteralCategory::Pointer) {
        writer.write(itanium::Terminal::LExprPrimary);
        writer.write(itanium::Builtin::StdNullptrT);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    expr_primary(e.type(), e.value());
}

void Mangler::floating(Type of, ConstantValue value)
{
    writer.write(itanium::Terminal::LExprPrimary);
    type(of);
    floating_digits(of, value);
    writer.write(itanium::Terminal::EEnd);
}

/* "L <type> <real-part float> _ <imag-part float> E  # complex floating point
   literal (C99)"; [impl.clang]: an integer's parts are numbers */
void Mangler::imaginary_literal(Expression e)
{
    writer.write(itanium::Terminal::LExprPrimary);
    type(e.type());
    Expression part = e.argument(1);
    if (part.literal_category() == LiteralCategory::Floating) {
        floating_digits(part.type().unqualified(), e.argument(0).value());
        writer.write(itanium::Terminal::Underscore);
        floating_digits(part.type().unqualified(), part.value());
    } else {
        writer.number(0);
        writer.write(itanium::Terminal::Underscore);
        writer.number(part.value().low);
    }
    writer.write(itanium::Terminal::EEnd);
}

/* "tl <type> <braced-expression>* E" of T{...}, "cv <type> il
   <braced-expression>* E" of T({...}) */
void Mangler::written_as_list(Expression e, Expression list)
{
    if (!e.written_clauses()) {
        written_cast(WrittenCast::Functional, e.type());
        expression(list);
        return;
    }
    writer.write(itanium::Terminal::TlBracedCast);
    type(e.type());
    listed(e, list);
    writer.write(itanium::Terminal::EEnd);
}

/* ... the elements of `list`, and a constructor's default arguments */
void Mangler::listed(Expression made, Expression list)
{
    if (written_by_list_alone(context, made, list)) {
        operands(list);
        return;
    }
    for (uint32_t i = 0; i < made.argument_count(); i++) {
        Expression argument = made.argument(i);
        if (i >= list.operand_count()) {
            expression(argument);
            continue;
        }
        Expression clause = list.operand(i);
        /* (and those of the object a nested list makes) */
        if (clause.kind() == ExpressionKind::BracedList &&
            argument.kind() == ExpressionKind::Construct) {
            writer.write(itanium::Terminal::IlBracedList);
            listed(argument, clause);
            writer.write(itanium::Terminal::EEnd);
            continue;
        }
        expression(clause);
    }
}

void Mangler::floating_digits(Type of, ConstantValue value)
{
    FundamentalType which = of.fundamental_type();
    /* (the model keeps a float as the double of its value) */
    if (which == FundamentalType::Float) {
        writer.hexadecimal(common::float_of_kept(value.low), 8);
    } else if (which == FundamentalType::Double) {
        writer.hexadecimal(value.low, 16);
    } else {
        /* the bytes of the target's format, the most significant first */
        std::array<uint8_t, 16> bytes{};
        context.write_floating(value, which, bytes.data());
        uint64_t low = 0, high = 0;
        memcpy(&low, bytes.data(), sizeof low);
        memcpy(&high, bytes.data() + 8, sizeof high);
        switch (context.float_format(which)) {
        case common::FloatFormat::Binary16:
        case common::FloatFormat::BFloat16:
            writer.hexadecimal(low, 4);
            break;
        case common::FloatFormat::X87Extended:
            writer.hexadecimal(high, 4);
            writer.hexadecimal(low, 16);
            break;
        case common::FloatFormat::Binary64:
            writer.hexadecimal(low, 16);
            break;
        default:
            writer.hexadecimal(high, 16);
            writer.hexadecimal(low, 16);
            break;
        }
    }
}

/* [abi:expressions]: "<expr-primary> ::= L <mangled-name> E", an external
   name; a requires-expression's parameter is its <function-param> */
void Mangler::entity_reference(Declaration named)
{
    if (auto variable = named.as_variable()) {
        if (requirement_parameter(*variable))
            return;
        if (variable->scope().kind() == ScopeKind::FunctionParameters) {
            function_parameter(*variable);
            return;
        }
    }
    writer.write(itanium::Terminal::LZExternalName);
    /* (a built-in function's too, whatever declares it) */
    auto function = named.as_function();
    if (named.has_c_symbol() ||
        (function && function->builtin() != BuiltinId::None))
        source_name(named.name());
    else
        encoding(named);
    writer.write(itanium::Terminal::EEnd);
}

bool Mangler::member_template_call(Expression e)
{
    auto specialization = e.called().specialization();
    if (!specialization || !clause_class)
        return false;
    /* (of the class, or of the template's it is a specialization of) */
    auto owner = specialization->of().scope().owner();
    if (!owner || !owner->as_class() ||
        !(*owner->as_class() == *clause_class ||
          clause_class->instantiation_pattern() == owner->as_class()))
        return false;
    if (e.is_qualified_call()) {
        writer.write(itanium::Terminal::SrUnresolvedScope);
        source_name(Declaration(*clause_class).name());
        writer.write(itanium::Terminal::EEnd);
    }
    source_name(e.called().name());
    /* (as written: a pack's elements, each its own) */
    writer.write(itanium::Terminal::ITemplateArgs);
    for (TemplateArgument argument : specialization->arguments())
        if (argument.kind == TemplateArgumentKind::Pack)
            for (TemplateArgument element :
                 context.elements(argument).arguments())
                template_arg(element, false);
        else
            template_arg(argument, false);
    writer.write(itanium::Terminal::EEnd);
    return true;
}

/*
 * [abi:mangle.function-param]:
 *
 *     <function-param> ::= fp <top-level CV-qualifiers> _
 *                      ::= fp <top-level CV-qualifiers> <parameter-2 non-negative number> _
 *                      ::= fL <L-1 non-negative number> p <top-level CV-qualifiers> _
 *
 * (after the last one's, <parameter-2 non-negative number> _ of a second or
 * later parameter)
 *
 * [impl.clang]: L counts from the function's own prototype scope: a
 * requires-expression's in a template-head, before the function's type,
 * is fL0p, in a trailing requires-clause fp
 */
bool Mangler::requirement_parameter(Variable variable)
{
    uint32_t outwards = 0;
    for (uint32_t i = requirements.size(); i > 0; i--, outwards++) {
        Expression requires_ = requirements[i - 1];
        if (!(variable.scope() == requires_.requirement_scope()))
            continue;
        uint32_t position = 0;
        for (Parameter parameter :
             context.parameter_list(requires_.requirement_parameters())) {
            position++;
            if (!parameter.name || !(*parameter.name == variable.name()))
                continue;
            uint32_t level = outwards;
            /* ... and so is one that is not written in a function's
               parameters or after them: an alias template's, a default
               template-argument's, a leading return type's */
            bool outside = !requirements[0].requirement_in_signature() &&
                           signature_of && !in_constraint;
            if (in_template_head || outside)
                level++;
            /* (in a function type, as a parameter of the signature) */
            if (prototypes > 0)
                level += prototypes + static_cast<uint32_t>(in_parameters);
            parameter_number(level, position - 1, parameter.type);
            return true;
        }
    }
    return false;
}

/* a parameter of the function template whose signature is written, by its
   name there (an instantiated member template's expressions name its
   class template's parameters); [impl.clang]: L is one in the type of
   another parameter, and counts the requires-expressions and function
   types around */
void Mangler::function_parameter(Variable variable)
{
    /* (a function type's parameters are a level of their own, its return
       type is not) */
    uint32_t level = requirements.size() + prototypes;
    if (in_parameters && (prototypes > 0 || requirements.empty()))
        level++;
    uint32_t position = 0;
    if (signature_of)
        for (Parameter parameter : signature_of->parameters()) {
            if (parameter.name && *parameter.name == variable.name()) {
                parameter_number(level, position, parameter.type);
                return;
            }
            position++;
        }
    /* [impl.clang]: a function's around the lambda-expression whose
       constraint names it, as if of the same level */
    if (auto around = variable.scope().function()) {
        position = 0;
        for (Parameter parameter : around->parameters()) {
            if (parameter.name && *parameter.name == variable.name()) {
                parameter_number(0, position, parameter.type);
                return;
            }
            position++;
        }
    }
    /* a parameter of the function type written, which its own return type
       (level 0) or another of its parameters names */
    if (prototypes == 1 && !variable.scope().function()) {
        position = 0;
        for (Declaration declared : variable.scope()) {
            if (declared == variable) {
                parameter_number(requirements.size() +
                                     static_cast<uint32_t>(in_parameters),
                                 position, variable.type());
                return;
            }
            position++;
        }
    }
    context.not_yet(variable.where(), "abi:mangle.function-param",
                    "a parameter of a function type in a signature");
}

void Mangler::parameter_number(uint32_t level, uint32_t position, Type type)
{
    if (level == 0) {
        writer.write(itanium::Terminal::FpFunctionParam);
    } else {
        writer.write(itanium::Terminal::FLOuterFunctionParam);
        writer.number(level - 1);
        writer.write(itanium::Terminal::PParameterOfLevel);
    }
    cv_qualifiers(type.qualifiers());
    writer.ordinal_underscore(position);
}

/*
 * [abi:expressions]:
 *
 *     <unresolved-name> ::= [gs] <base-unresolved-name>
 *                       ::= sr <unresolved-type> <base-unresolved-name>
 *                       ::= srN <unresolved-type> <unresolved-qualifier-level>+ E <base-unresolved-name>
 *                       ::= [gs] sr <unresolved-qualifier-level>+ E <base-unresolved-name>
 *     <unresolved-type> ::= <template-param> [ <template-args> ]
 *                       ::= <decltype>
 *                       ::= <substitution>
 *     <unresolved-qualifier-level> ::= <simple-id>
 */
void Mangler::unresolved_scope(Type qualifier, WrittenQualifier before,
                               WrittenAlias alias)
{
    /* the innermost type, then the names of its members */
    OwnedArray<Type> members;
    Type innermost = qualifier.unqualified();
    while (auto name = innermost.as_dependent_name()) {
        if (alias.template_id && members.size() == alias.members)
            break;
        members.append(innermost);
        innermost = name->qualifier.unqualified();
    }
    if (before.global)
        writer.write(itanium::Terminal::GsGlobalScope);
    writer.write(itanium::Terminal::SrUnresolvedScope);
    bool levels = true;
    /* (a template template-parameter's is an <unresolved-type>) */
    Optional<Specialization> specialization;
    if (alias.template_id)
        specialization = context.specialization(*alias.template_id);
    else if (auto written = innermost.as_dependent_specialization())
        specialization = context.specialization(*written);
    /* (a template-id that substitution made a class, as written) */
    else if (auto c = innermost.as_class();
             c && before.arguments != 0xff && members.empty() &&
             !is_signature_class(c->members(), before))
        specialization = c->specialization();
    if (specialization && !specialization->of().parameter_position()) {
        qualifier_levels(specialization->of().scope(), before.levels);
        source_name(specialization->of().name());
        written_args(*specialization, 0, before.arguments);
    } else if (auto class_ = innermost.as_class(); class_ && before.levels) {
        qualifier_levels(class_->members(), before.levels,
                         is_signature_class(class_->members(), before));
    } else {
        levels = !members.empty();
        if (levels)
            writer.write(itanium::Terminal::NNestedName);
        type(innermost);
    }
    for (uint32_t i = members.size(); i > 0; i--)
        dependent_unqualified(*members[i - 1].as_dependent_name());
    if (levels)
        writer.write(itanium::Terminal::EEnd);
}

/* the last `count` names of `qualifier`, each a dependent type's member, a
   class or a member template's specialization, of which `arguments` were
   written */
void Mangler::written_members(Type qualifier, uint32_t count,
                              uint32_t arguments)
{
    if (!count)
        return;
    if (auto name = qualifier.unqualified().as_dependent_name()) {
        written_members(name->qualifier, count - 1);
        dependent_unqualified(*name);
        return;
    }
    Optional<Declaration> named;
    Optional<Specialization> specialization;
    if (auto written = qualifier.unqualified().as_dependent_specialization()) {
        specialization = context.specialization(*written);
        named = specialization->of();
    } else if (auto c = qualifier.unqualified().as_class()) {
        specialization = c->specialization();
        named = *c;
    }
    if (!named)
        return;
    if (auto owner = named->scope().owner(); owner && owner->as_class())
        written_members(Type::of_class(*owner->as_class()), count - 1);
    source_name(named->name());
    if (specialization)
        written_args(*specialization, 0, arguments);
}

/* the unresolved name of a namespace's member: `region` its scope, the
   levels of it that were written */
void Mangler::written_scope(Scope region, WrittenQualifier written)
{
    if (written.global)
        writer.write(itanium::Terminal::GsGlobalScope);
    if (written.levels == 0)
        return;
    writer.write(itanium::Terminal::SrUnresolvedScope);
    qualifier_levels(region, written.levels,
                     is_signature_class(region, written));
    writer.write(itanium::Terminal::EEnd);
}

/* [impl.clang]: a concept-id written with a nested-name-specifier,
   [gs] sr <unresolved-qualifier-level>+ E: the `levels` namespaces around
   the concept that were written, outermost first; `injected`: the last is
   an injected-class-name, written without arguments */
void Mangler::qualifier_levels(Scope region, uint8_t levels, bool injected)
{
    if (levels == 0 || region.is_global())
        return;
    Declaration owner = *region.owner();
    /* (an inline namespace may be left out: written unless fewer levels
       were than would name all the others) */
    if (auto n = owner.as_namespace(); n && n->is_inline()) {
        uint32_t others = 0;
        for (Scope around = owner.scope(); !around.is_global();
             around = around.owner()->scope())
            others++;
        if (levels <= others) {
            qualifier_levels(owner.scope(), levels, injected);
            return;
        }
    }
    qualifier_levels(owner.scope(), static_cast<uint8_t>(levels - 1));
    source_name(owner.name());
    /* (a class template's specialization: "<simple-id> ::= <source-name>
       [ <template-args> ]") */
    if (auto class_ = owner.as_class(); class_ && !injected)
        if (auto specialization = class_->specialization())
            template_args(*specialization);
}

/* [impl.clang]: whether `region` is that of the class template's
   specialization, no member of a class itself, of which the encoded function
   is a member template: its signature names it as the injected-class-name,
   unless `written` with :: before it */
bool Mangler::is_signature_class(Scope region, WrittenQualifier written) const
{
    if (written.global || !signature_template ||
        !(signature_template->scope() == region))
        return false;
    auto owner = region.owner();
    if (!owner || !owner->as_class())
        return false;
    auto around = owner->scope().owner();
    return !around || !around->as_class();
}

/* "<expression> ::= dt <expression> <unresolved-name>  # expr.name" and
   pt, expr->name; [impl.clang]: of an implicit (*this), dtdefpT */
void Mangler::member_access(Expression object, Name name, bool arrow)
{
    /* (the object of an arrow is what its pointer points to) */
    if (arrow && object.kind() == ExpressionKind::Indirection)
        object = object.operand();
    member_object(object, arrow);
    base_unresolved_name(name);
}

/* [expr.prim.lambda.capture]/6: "An init-capture ... behaves as if it
   declares and explicitly captures a variable": named in the head of its
   lambda-expression, that variable of the function around it, numbered as
   its local entities are; whether `member` names one */
bool Mangler::init_capture(Expression member)
{
    if (member.object().kind() != ExpressionKind::Indirection ||
        member.object().operand().kind() != ExpressionKind::This)
        return false;
    DataMember named = member.accessed_member();
    auto owner = Declaration(named).scope().owner();
    if (!owner || !owner->as_class() || !owner->as_class()->is_closure())
        return false;
    Closure closure = *owner->as_class()->closure();
    writer.write(itanium::Terminal::LZExternalName);
    auto around = closure.context();
    bool local = around && around->as_function();
    if (local)
        closure_scope(closure);
    source_name(Declaration(named).name());
    uint32_t earlier = 0;
    for (auto other = closure.previous(); local && other;
         other = other->previous())
        for (auto c = other->first_capture(); c; c = other->next_capture(*c)) {
            Capture capture = other->capture(*c);
            if (capture.kind.declared &&
                Declaration(capture.member).name() == Declaration(named).name())
                earlier++;
        }
    if (earlier)
        writer.discriminator(earlier - 1);
    writer.write(itanium::Terminal::EEnd);
    return true;
}

void Mangler::dependent_member_access(Expression member)
{
    Type named = member.dependent_named();
    member_object(member.dependent_object(), member.is_dependent_arrow());
    Type qualifier = named.as_dependent_name()->qualifier;
    if (!qualifier.is_placeholder() && !parameter_qualifier(qualifier))
        unresolved_scope(qualifier, member.written_qualifier());
    dependent_base_name(named);
}

/* [impl.clang]: a member access qualified by the name of one of the
   signature's type parameters writes it as that name,
   sr <source-name> E, no <template-param> */
bool Mangler::parameter_qualifier(Type qualifier)
{
    auto position = qualifier.as_template_parameter();
    if (!position || !signature_template ||
        position->depth != signature_template->depth() ||
        position->index >= signature_template->parameter_count())
        return false;
    TemplateParameter parameter =
        signature_template->parameter(position->index);
    if (!parameter.name)
        return false;
    writer.write(itanium::Terminal::SrUnresolvedScope);
    source_name(*parameter.name);
    writer.write(itanium::Terminal::EEnd);
    return true;
}

void Mangler::dependent_base_name(Type named)
{
    auto parts = named.as_dependent_name();
    auto arguments = named.dependent_name_arguments();
    if (parts->name.is_conversion()) {
        /* "on <operator-name>", "<operator-name> ::= cv <type>" */
        writer.write(itanium::Terminal::OnOperatorFunctionId);
        writer.write(itanium::Terminal::CvCast);
        type(arguments->argument_type(0));
        return;
    }
    base_unresolved_name(parts->name);
    if (arguments)
        written_args(*arguments);
}

/* [abi:expressions]: "dt <expression> <unresolved-name>", pt of an arrow,
   the name apart */
void Mangler::member_object(Expression object, bool arrow)
{
    if (arrow)
        writer.write(itanium::OperatorName::PtArrow);
    else
        writer.write(itanium::Terminal::DtMemberAccess);
    uint32_t arguments = callee_arguments;
    callee_arguments = 0;
    expression(object);
    callee_arguments = arguments;
}

/* [abi:expressions]: "<base-unresolved-name> ::= <simple-id>",
   "::= on <operator-name>"; [impl.clang]: the unary operator's name of a
   call with one argument, a member's too, else the binary one's */
void Mangler::base_unresolved_name(Name name)
{
    if (name.is_allocation()) {
        writer.write(itanium::Terminal::OnOperatorFunctionId);
        writer.write(allocation_name(name));
        return;
    }
    if (!name.is_operator()) {
        source_name(name);
        return;
    }
    uint32_t operands = 2;
    if (callee_arguments == 1)
        operands = 1;
    writer.write(itanium::Terminal::OnOperatorFunctionId);
    writer.write(operator_name(name, operands));
}

/*
 * "<expression> ::= <binary operator-name> ...", a dependent operation;
 *
 *     <expression> ::= pp_ <expression>      # prefix ++
 *                  ::= mm_ <expression>      # prefix --
 *                  ::= cl <expression>+ E    # call
 *                  ::= cv <type> <expression>
 *                  ::= cv <type> _ <expression>* E
 *                  ::= tl <type> <braced-expression>* E
 *                  ::= sc <type> <expression>
 *                  ::= rc <type> <expression>
 */
void Mangler::dependent(Expression e)
{
    uint8_t op = e.dependent_operator();
    /* (the conjunct no one wrote) */
    if (e.dependent_form() == DependentForm::Logical &&
        e.operand(0).is_implied_requirement()) {
        expression(e.operand(1));
        return;
    }
    switch (e.dependent_form()) {
    case DependentForm::Binary:
        writer.write(operator_of(static_cast<BinaryOperator>(op)));
        break;
    case DependentForm::Unary:
        if (!names_part(static_cast<UnaryOperator>(op)))
            writer.write(operator_of(static_cast<UnaryOperator>(op)));
        break;
    case DependentForm::AddressOf:
        writer.write(itanium::OperatorName::AdAddressOf);
        break;
    case DependentForm::Indirection:
        writer.write(itanium::OperatorName::DeDereference);
        break;
    case DependentForm::Assignment:
        if (op == 0)
            writer.write(itanium::OperatorName::ASAssign);
        else
            writer.write(assignment_of(static_cast<uint8_t>(op - 1)));
        break;
    case DependentForm::Increment:
        if (op & 1)
            writer.write(itanium::OperatorName::MmDecrement);
        else
            writer.write(itanium::OperatorName::PpIncrement);
        /* ([impl.clang]: a prefix one as a postfix one, without the _) */
        break;
    case DependentForm::Logical:
        writer.write(logical_of(op == 1));
        break;
    case DependentForm::Comma:
        writer.write(itanium::OperatorName::CmComma);
        break;
    case DependentForm::MemberPointer:
        if (op == 1)
            writer.write(itanium::OperatorName::PmPointerToMember);
        else
            writer.write(itanium::OperatorName::DsDotStar);
        break;
    case DependentForm::Conditional:
        writer.write(itanium::OperatorName::QuConditional);
        break;
    case DependentForm::Subscript:
        writer.write(itanium::OperatorName::IxSubscript);
        break;
    case DependentForm::Cast:
        /* (a parameter's argument converted to its type: the argument) */
        if (static_cast<WrittenCast>(op) != WrittenCast::Implicit)
            written_cast(static_cast<WrittenCast>(op), e.type());
        break;
    /* [abi:expressions]: "cp <base-unresolved-name> <expression>* E  #
       (name) (expr-list), call that would use argument-dependent lookup but
       for the parentheses" */
    case DependentForm::Call:
        if (static_cast<DependentCallee>(op) ==
            DependentCallee::ParenthesizedName)
            writer.write(itanium::Terminal::CpParenthesizedCall);
        else
            writer.write(itanium::OperatorName::ClCall);
        callee_arguments = e.operand_count() - 1;
        for (Expression operand : e.operands()) {
            expression(operand);
            callee_arguments = 0;
        }
        writer.write(itanium::Terminal::EEnd);
        return;
    case DependentForm::Construct: {
        /* (auto(x) and auto{x}, clang's: of the type Da) */
        if (op == static_cast<uint8_t>(DependentConstruct::DecayCopy)) {
            writer.write(itanium::Terminal::CvCast);
            type(Type::placeholder());
            operands(e);
            return;
        }
        if (op == static_cast<uint8_t>(DependentConstruct::BracedDecayCopy)) {
            writer.write(itanium::Terminal::TlBracedCast);
            type(Type::placeholder());
            operands(e);
            writer.write(itanium::Terminal::EEnd);
            return;
        }
        bool braced =
            op == static_cast<uint8_t>(DependentConstruct::Braced) ||
            op == static_cast<uint8_t>(DependentConstruct::BracedSubobject);
        if (braced) {
            writer.write(itanium::Terminal::TlBracedCast);
            type(e.type());
        } else {
            writer.write(itanium::Terminal::CvCast);
            type(e.type());
            /* "::= cv <type> <expression>  # type (expression), conversion
               with one argument" */
            if (e.operand_count() == 1) {
                operands(e);
                return;
            }
            writer.write(itanium::Terminal::Underscore);
        }
        if (braced)
            operands(e.operand(0));
        else
            operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    /* "<expression> ::= sp <expression>  # expression...", a pack
       expansion */
    case DependentForm::Expansion:
        writer.write(itanium::Terminal::SpPackExpansionExpression);
        break;
    /* [ext:clang_pack_indexing], clang's: "sy <expression> <expression>" */
    case DependentForm::PackIndex:
        writer.write(itanium::Terminal::SyPackIndexing);
        break;
    case DependentForm::Fold:
        fold(e);
        return;
    /* (its operand's, "[gs] nw <expression>* _ <type> ...") */
    case DependentForm::DeducedNew:
        break;
    case DependentForm::VaArg:
    case DependentForm::Suspend:
    case DependentForm::GenericSelection:
    case DependentForm::GenericAssociation:
    case DependentForm::Initialize:
        VBUG("an initialization in a signature");
    }
    operands(e);
}

/*
 *     <expression> ::= fl <binary operator-name> <expression>   # (... operator expression), unary left fold
 *                  ::= fr <binary operator-name> <expression>   # (expression operator ...), unary right fold
 *                  ::= fL <binary operator-name> <expression> <expression>   # (expression operator ... operator expression), binary left fold
 *                  ::= fR <binary operator-name> <expression> <expression>
 */
void Mangler::fold(Expression e)
{
    FoldOperator operation = FoldOperator::unpacked(e.dependent_operator());
    bool binary = e.operand_count() > 1;
    if (binary && operation.left)
        writer.write(itanium::Terminal::FLBinaryLeftFold);
    else if (binary)
        writer.write(itanium::Terminal::FRBinaryRightFold);
    else if (operation.left)
        writer.write(itanium::Terminal::FlLeftFold);
    else
        writer.write(itanium::Terminal::FrRightFold);
    if (operation.form == DependentForm::Logical)
        writer.write(logical_of(operation.op == 1));
    else if (operation.form == DependentForm::Comma)
        writer.write(itanium::OperatorName::CmComma);
    else if (operation.form == DependentForm::MemberPointer &&
             operation.op == 0)
        writer.write(itanium::OperatorName::DsDotStar);
    else if (operation.form == DependentForm::MemberPointer)
        writer.write(itanium::OperatorName::PmPointerToMember);
    else if (operation.form == DependentForm::Binary)
        writer.write(operator_of(static_cast<BinaryOperator>(operation.op)));
    else if (operation.op == 0)
        writer.write(itanium::OperatorName::ASAssign);
    else
        writer.write(assignment_of(static_cast<uint8_t>(operation.op - 1)));
    /* (as written: a binary left fold's other operand first) */
    if (binary && operation.left)
        expression(e.operand(1));
    expression(e.operand(0));
    if (binary && !operation.left)
        expression(e.operand(1));
}

void Mangler::written_cast(WrittenCast written, Type to)
{
    if (written == WrittenCast::Static)
        writer.write(itanium::Terminal::ScStaticCast);
    else if (written == WrittenCast::Reinterpret)
        writer.write(itanium::Terminal::RcReinterpretCast);
    else if (written == WrittenCast::Const)
        writer.write(itanium::Terminal::CcConstCast);
    else if (written == WrittenCast::Dynamic)
        writer.write(itanium::Terminal::DcDynamicCast);
    else
        writer.write(itanium::Terminal::CvCast);
    /* ([impl.clang]: the type of the expression, no reference) */
    if (auto reference = to.as_reference())
        type(reference->referred());
    else
        type(to);
}

/*
 * [impl.clang]: a requires-expression, which the ABI's grammar does not
 * have yet: rq, or rQ with its parameters' types and _, then each
 * requirement and E.  A requirement is X, its expression, N of a noexcept
 * one and R with its type-constraint; T with its type; or Q with its
 * constraint-expression.
 */
void Mangler::requires_expression(Expression e)
{
    ParameterList parameters =
        context.parameter_list(e.requirement_parameters());
    if (parameters.empty()) {
        writer.write(itanium::Terminal::RqRequiresExpression);
    } else {
        writer.write(itanium::Terminal::RQRequiresParameters);
        for (Parameter parameter : parameters)
            type(parameter.type.unqualified());
        writer.write(itanium::Terminal::Underscore);
    }
    /* [impl.clang]: only one with parameters is a prototype scope */
    if (!parameters.empty())
        requirements.append(e);
    for (Expression requirement : e.operands()) {
        /* (no one wrote it: no term, and no substitution candidate) */
        if (requirement.requirement_implied())
            continue;
        if (requirement.requirement_kind() == RequirementKind::Type) {
            writer.write(itanium::Terminal::TTypeRequirement);
            type(requirement.requirement_type());
            continue;
        }
        if (requirement.requirement_kind() == RequirementKind::Nested) {
            writer.write(itanium::Terminal::QRequiresClause);
            expression(requirement.requirement_expression());
            continue;
        }
        writer.write(itanium::Terminal::XRequirement);
        expression(requirement.requirement_expression());
        if (requirement.requirement_noexcept())
            writer.write(itanium::Terminal::NNoexceptRequirement);
        if (auto constraint = requirement.requirement_constraint()) {
            writer.write(itanium::Terminal::RReturnTypeRequirement);
            concept_name(*constraint);
        }
    }
    if (!parameters.empty())
        requirements.truncate(requirements.size() - 1);
    writer.write(itanium::Terminal::EEnd);
}

/* [impl.clang]: __alignof__ and __uuidof, vendor extended expressions: u
   <source-name>, the operand (a type, or X <expression> E), E */
void Mangler::vendor_operator(const char *name, Optional<Expression> operand,
                              Type of)
{
    writer.write(itanium::Terminal::UVendorType);
    writer.source_name(name);
    if (operand) {
        writer.write(itanium::Terminal::XTemplateArgExpression);
        expression(*operand);
        writer.write(itanium::Terminal::EEnd);
    } else {
        type(of);
    }
    writer.write(itanium::Terminal::EEnd);
}

/* "<expression> ::= sz <expression>  # sizeof (expression)", st <type>
   of a type-id, az and at alignof's; [impl.clang]: one that depends on
   nothing is its value, a <expr-primary> */
void Mangler::measured(Expression e)
{
    if (!e.is_value_dependent() && !e.counts_pack()) {
        expr_primary(e.type(), e.value());
        return;
    }
    auto operand = e.measured_operand();
    /* "::= sZ <template-param>  # sizeof...(T), size of a template
       parameter pack", "::= sZ <function-param>" */
    if (auto captured = e.captured_pack()) {
        /* "::= sP <template-arg>* E  # sizeof...(T), size of a captured
           template parameter pack from an alias template" */
        writer.write(itanium::Terminal::SPSizeofCapturedPack);
        Specialization elements = context.specialization(*captured);
        for (TemplateArgument element : elements.arguments())
            template_arg(element, false);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    if (e.counts_pack()) {
        writer.write(itanium::Terminal::SZSizeofPack);
        /* (the <template-param> itself, no substitution candidate) */
        if (operand)
            expression(*operand);
        else if (auto position = e.measured_type().as_template_parameter())
            write_parameter(*position);
        else
            type(e.measured_type());
        return;
    }
    if (e.spelled_vendor_alignof()) {
        vendor_operator("__alignof__", operand, e.measured_type());
        return;
    }
    if (operand) {
        if (e.measures_alignment())
            writer.write(itanium::Terminal::AzAlignofExpression);
        else
            writer.write(itanium::Terminal::SzSizeofExpression);
        expression(*operand);
        return;
    }
    if (e.measures_alignment())
        writer.write(itanium::Terminal::AtAlignofType);
    else
        writer.write(itanium::Terminal::StSizeofType);
    type(e.measured_type());
}

void Mangler::expression(Expression e)
{
    if (!is_encodable && !encodable(context, e)) {
        context.not_yet(e.where(), "abi:expressions",
                        "this expression in a mangled name");
        return;
    }
    Restore<bool> parts(is_encodable, true);
    switch (e.kind()) {
    case ExpressionKind::Literal:
        literal(e);
        return;
    case ExpressionKind::StringLiteral:
        writer.write(itanium::Terminal::LExprPrimary);
        type(e.type());
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::Enumerator:
        expr_primary(e.type(), e.value());
        return;
    /* ([ext:clang_blocks]: no ABI encodes one) */
    case ExpressionKind::BlockLiteral:
        expression(e.operand());
        return;
    /* [impl.clang]: an <expr-primary> of its closure type alone */
    case ExpressionKind::Lambda:
        writer.write(itanium::Terminal::LExprPrimary);
        type(Type::of_class(e.lambda_type()));
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::TemplateParameterValue:
        write_parameter(e.template_parameter());
        return;
    case ExpressionKind::Name:
        entity_reference(e.named());
        return;
    case ExpressionKind::This:
        writer.write(itanium::Terminal::FpTThisParameter);
        return;
    /* (implicit: not written) */
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Materialize:
        expression(e.operand());
        return;
    case ExpressionKind::Conversion:
        if (e.written_cast() == WrittenCast::Braced) {
            writer.write(itanium::Terminal::TlBracedCast);
            type(e.type());
            /* (T{}: no <braced-expression>) */
            bool empty =
                e.operand().kind() == ExpressionKind::Literal &&
                e.operand().literal_category() == LiteralCategory::Initialized;
            if (!empty)
                expression(e.operand());
            writer.write(itanium::Terminal::EEnd);
            return;
        }
        if (e.is_explicit())
            written_cast(e.written_cast(), e.type());
        expression(e.operand());
        return;
    case ExpressionKind::AddressOf:
        writer.write(itanium::OperatorName::AdAddressOf);
        expression(e.operand());
        return;
    case ExpressionKind::MemberAddress:
        writer.write(itanium::OperatorName::AdAddressOf);
        entity_reference(*e.declaration());
        return;
    case ExpressionKind::Indirection:
        writer.write(itanium::OperatorName::DeDereference);
        expression(e.operand());
        return;
    case ExpressionKind::Binary:
        writer.write(operator_of(e.binary_operator()));
        operands(e);
        return;
    case ExpressionKind::Unary:
        /* [ext:gnu_complex], [impl.clang]: __real__ and __imag__ are not
           mangled */
        if (!names_part(e.unary_operator()))
            writer.write(operator_of(e.unary_operator()));
        operands(e);
        return;
    case ExpressionKind::Logical:
        /* (the conjunct no one wrote) */
        if (e.left().is_implied_requirement()) {
            expression(e.right());
            return;
        }
        writer.write(logical_of(e.is_logical_and()));
        operands(e);
        return;
    case ExpressionKind::Comma:
        /* ([ext:clang_vla]: a type's bounds evaluated are not written) */
        if (e.left().kind() == ExpressionKind::VariableBound) {
            expression(e.right());
            return;
        }
        writer.write(itanium::OperatorName::CmComma);
        operands(e);
        return;
    case ExpressionKind::Conditional:
        writer.write(itanium::OperatorName::QuConditional);
        operands(e);
        return;
    /* T() of a type without a user-provided default constructor:
       "cv <type> _ <expression>* E" of no expression */
    case ExpressionKind::ValueInitialize:
        writer.write(itanium::Terminal::CvCast);
        type(e.type());
        writer.write(itanium::Terminal::Underscore);
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::Noexcept:
        writer.write(itanium::Terminal::NxNoexcept);
        expression(e.operand());
        return;
    case ExpressionKind::SizeOf:
        measured(e);
        return;
    /* "<expression> ::= u <source-name> <template-arg>* E  # vendor
       extended expression" */
    case ExpressionKind::TypeTrait:
        writer.write(itanium::Terminal::UVendorType);
        writer.source_name(trait_row(e.trait()).name);
        for (Type argument : e.trait_arguments())
            type(argument);
        writer.write(itanium::Terminal::EEnd);
        return;
    /* (a requires-expression of no template argument, as written) */
    case ExpressionKind::Constant:
        expression(e.operand());
        return;
    case ExpressionKind::Member:
        if (init_capture(e))
            return;
        member_access(e.object(), e.accessed_member().name(),
                      e.through_arrow());
        return;
    case ExpressionKind::MemberPointerAccess: {
        /* (the conversion to the pointer's class is not written) */
        Expression object = e.left();
        if (object.kind() == ExpressionKind::Conversion &&
            object.conversion() == ConversionKind::DerivedToBase &&
            object.written_cast() == WrittenCast::Implicit)
            object = object.operand();
        if (e.through_arrow()) {
            writer.write(itanium::OperatorName::PmPointerToMember);
            object = object.operand();
        } else {
            writer.write(itanium::OperatorName::DsDotStar);
        }
        expression(object);
        expression(e.right());
        return;
    }
    case ExpressionKind::DependentMember:
        dependent_member_access(e);
        return;
    case ExpressionKind::Call:
        if (e.written_as_operator()) {
            operator_expression(e);
            return;
        }
        writer.write(itanium::OperatorName::ClCall);
        if (!member_template_call(e))
            entity_reference(e.called());
        operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    /* (a call of the builtin function clang declares) */
    case ExpressionKind::ConstantProbe:
        writer.write(itanium::OperatorName::ClCall);
        writer.write(itanium::Terminal::LZExternalName);
        writer.source_name("__builtin_constant_p", 20);
        writer.write(itanium::Terminal::EEnd);
        expression(e.operand());
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::IndirectCall:
        writer.write(itanium::OperatorName::ClCall);
        operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::MemberCall: {
        if (e.written_as_operator()) {
            operator_expression(e);
            return;
        }
        writer.write(itanium::OperatorName::ClCall);
        /* (the object's address: E1 of E1.f, the pointer of E1->f) */
        Expression pointer = e.object_pointer();
        bool arrow = true;
        if (pointer.kind() == ExpressionKind::AddressOf) {
            pointer = pointer.operand();
            arrow = pointer.kind() == ExpressionKind::Indirection &&
                    pointer.parentheses() == 0;
        }
        /* ([impl.clang]: a unary operator's name of one argument) */
        uint32_t outer = callee_arguments;
        callee_arguments = e.argument_count();
        member_access(pointer, e.called().name(), arrow);
        callee_arguments = outer;
        for (Expression argument : e.arguments())
            expression(argument);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    case ExpressionKind::UnresolvedName: {
        if (builtin_reference(e) || single_function_reference(e))
            return;
        Scope region = e.unresolved_scope();
        written_scope(region, e.written_qualifier());
        base_unresolved_name(e.unresolved_name());
        if (auto specified = e.type().as_dependent_specialization())
            written_args(context.specialization(*specified));
        else if (auto arguments = e.type().dependent_name_arguments())
            written_args(*arguments);
        return;
    }
    case ExpressionKind::DependentScopeName:
        if (single_function_reference(e))
            return;
        if (!(e.scoped_alias().name == Name(0))) {
            writer.write(itanium::Terminal::SrUnresolvedScope);
            source_name(e.scoped_alias().name);
            written_members(e.scoped_qualifier(), e.scoped_alias().members,
                            e.written_qualifier().arguments);
            writer.write(itanium::Terminal::EEnd);
        } else {
            unresolved_scope(e.scoped_qualifier(), e.written_qualifier(),
                             e.scoped_alias());
        }
        dependent_base_name(e.dependent_named());
        return;
    /* (a template-id of function templates, with the & before it) */
    case ExpressionKind::OverloadSet:
        if (e.overload_address())
            writer.write(itanium::OperatorName::AdAddressOf);
        written_scope(e.overload(0).scope(), e.written_qualifier());
        base_unresolved_name(e.overload(0).name());
        if (auto arguments = e.overload_arguments())
            written_args(context.specialization(*arguments));
        return;
    case ExpressionKind::VariableTemplateId: {
        Specialization written = context.specialization(e.written_variable());
        written_scope(written.of().scope(), e.written_qualifier());
        source_name(written.of().name());
        written_args(written, 0, UINT32_MAX, e);
        return;
    }
    case ExpressionKind::Requires:
        requires_expression(e);
        return;
    case ExpressionKind::New:
        new_operation(e);
        return;
    case ExpressionKind::Delete:
        delete_operation(e);
        return;
    case ExpressionKind::Destroy:
        destroy_operation(e);
        return;
    /* "<expression> ::= tw <expression>  # throw expression", "::= tr  #
       throw with no operand" */
    case ExpressionKind::Throw: {
        auto thrown = e.thrown();
        if (!thrown) {
            writer.write(itanium::Terminal::TrRethrow);
            return;
        }
        writer.write(itanium::Terminal::TwThrow);
        expression(*thrown);
        return;
    }
    /* "<expression> ::= ti <type>  # typeid (type)", "::= te <expression>" */
    case ExpressionKind::TypeId:
        if (e.identifies_guid()) {
            vendor_operator("__uuidof", e.identified_object(),
                            e.identified_type());
            return;
        }
        if (auto object = e.identified_object()) {
            writer.write(itanium::Terminal::TeTypeidExpression);
            expression(*object);
            return;
        }
        writer.write(itanium::Terminal::TiTypeidType);
        type(e.identified_type());
        return;
    /* "<expression> ::= dc <type> <expression>" */
    case ExpressionKind::DynamicCast:
        written_cast(WrittenCast::Dynamic, e.type());
        expression(e.operand());
        return;
    /* "<braced-expression> ::= di <field source-name> <braced-expression>
       #  .name = expr" */
    case ExpressionKind::Designated:
        writer.write(itanium::Terminal::DiDesignatedMember);
        source_name(e.designator().member);
        expression(e.operand());
        return;
    /* "<expression> ::= il <braced-expression>* E" */
    case ExpressionKind::BracedList:
        writer.write(itanium::Terminal::IlBracedList);
        operands(e);
        writer.write(itanium::Terminal::EEnd);
        return;
    /* "<expression> ::= tl <type> <braced-expression>* E" (a constructor's
       default arguments too, [impl.clang]) */
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate: {
        if (is_imaginary_literal(e)) {
            imaginary_literal(e);
            return;
        }
        if (e.type().as_complex()) {
            context.not_yet(e.where(), "abi:mangle.expr-primary",
                            "mangling a complex constant");
            return;
        }
        /* (an implicit conversion is not written) */
        if (e.is_implicit_construction()) {
            expression(e.argument(0));
            return;
        }
        if (auto list = context.written_list(e)) {
            written_as_list(e, *list);
            return;
        }
        uint32_t count = e.argument_count();
        /* "::= cv <type> <expression>" of one, "::= cv <type> _
           <expression>* E" of any other number, and the other casts */
        if (e.kind() == ExpressionKind::Construct && !e.written_clauses()) {
            written_cast(e.written_construction(), e.type());
            /* ([impl.clang]: default arguments after the one written, no part
               of a cast's operand) */
            if (e.written_of_one())
                count = 1;
            if (count != 1)
                writer.write(itanium::Terminal::Underscore);
            for (uint32_t i = 0; i < count; i++)
                expression(e.argument(i));
            if (count != 1)
                writer.write(itanium::Terminal::EEnd);
            return;
        }
        writer.write(itanium::Terminal::TlBracedCast);
        type(e.type());
        if (e.kind() == ExpressionKind::Aggregate)
            count = *e.written_clauses();
        for (uint32_t i = 0; i < count; i++)
            expression(e.argument(i));
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    case ExpressionKind::Dependent:
        dependent(e);
        return;
    default:
        VBUG("an expression the analysis lets into a signature has no "
             "production");
    }
}

/*
 * [abi:mangle.decltype]:
 *
 *     <decltype> ::= Dt <expression> E  # decltype of an id-expression or class member access (C++11)
 *                ::= DT <expression> E  # decltype of an expression (C++11)
 */
void Mangler::decltype_type(Expression operand)
{
    /* (what a signature's expression names does not give the function
       internal linkage: that is its own name's and its arguments') */
    Restore<bool> named_before(names_unit_local, names_unit_local);
    bool entity = operand.kind() == ExpressionKind::Name ||
                  operand.kind() == ExpressionKind::Member ||
                  operand.kind() == ExpressionKind::DependentMember ||
                  operand.kind() == ExpressionKind::DependentScopeName ||
                  operand.kind() == ExpressionKind::UnresolvedName ||
                  operand.kind() == ExpressionKind::VariableTemplateId ||
                  (operand.kind() == ExpressionKind::OverloadSet &&
                   !operand.overload_address()) ||
                  operand.kind() == ExpressionKind::TemplateParameterValue;
    if (entity && operand.parentheses() == 0)
        writer.write(itanium::Terminal::DtDecltypeEntity);
    else
        writer.write(itanium::Terminal::DTDecltypeExpression);
    expression(operand);
    writer.write(itanium::Terminal::EEnd);
}

} // namespace cplusplus::sema

} // extern "C++"
