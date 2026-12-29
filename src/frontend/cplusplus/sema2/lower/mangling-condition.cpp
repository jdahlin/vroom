/*
 * mangling-condition.cpp: [impl.clang]: the enable_if conditions of a
 * function ([ext:gnu_attributes]) in its name.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :lower;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* [impl.clang]: <type-qualifier> ::= U <source-name> <template-args>: a
   function's enable_if conditions as they are written, each a
   <template-arg>, between its <name> and its <bare-function-type> */
void Mangler::enable_if_qualifier(Function f)
{
    Optional<EnableIfIndex> at = f.declared_parameters().conditions;
    if (!at)
        return;
    /* (a condition names functions, which may have their own) */
    Restore<Optional<Function>> outer(condition_of, f);
    /* ([impl.clang]: what one names does not give the function internal
       linkage) */
    Restore<bool> named_before(names_unit_local, names_unit_local);
    writer.write(itanium::Terminal::UVendorQualifier);
    writer.write(itanium::Terminal::A9enableIfAttribute);
    writer.write(itanium::Terminal::ITemplateArgs);
    for (; at; at = context.enable_if(*at).next) {
        const EnableIf &one = context.enable_if(*at);
        if (one.dependent) {
            context.not_yet(f.where(), "abi:mangle.expression",
                            "a dependent enable_if condition in a mangled "
                            "name");
            return;
        }
        Expression e = context.expression(one.condition);
        if (is_condition_primary(e)) {
            condition(e);
            continue;
        }
        writer.write(itanium::Terminal::XTemplateArgExpression);
        condition(e);
        writer.write(itanium::Terminal::EEnd);
    }
    writer.write(itanium::Terminal::EEnd);
}

/* what the source wrote, without the implicit conversions around it */
static Expression as_written(Expression e)
{
    while (true) {
        if (e.kind() == ExpressionKind::Construct &&
            e.is_implicit_construction())
            e = e.argument(0);
        else if (e.kind() == ExpressionKind::LvalueToRvalue ||
                 e.kind() == ExpressionKind::Materialize ||
                 (e.kind() == ExpressionKind::Conversion &&
                  e.written_cast() == WrittenCast::Implicit))
            e = e.operand();
        else
            return e;
    }
}

/* an <expr-primary>, which needs no X ... E around it */
bool Mangler::is_condition_primary(Expression e)
{
    e = as_written(e);
    switch (e.kind()) {
    case ExpressionKind::Literal:
        return e.literal_category() != LiteralCategory::Initialized;
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
        return true;
    case ExpressionKind::Name:
        return e.named().scope().kind() != ScopeKind::FunctionParameters;
    default:
        return false;
    }
}

void Mangler::sizeof_value(Expression e, Type type)
{
    uint64_t value = e.value().low;
    if (type.representation() == FundamentalType::Bool)
        value = static_cast<uint64_t>(value != 0);
    expr_primary(type, value);
}

/* [impl.clang]: an expression of no dependent type, as clang writes it:
   sizeof as its value, of the type an implicit conversion gives it; a
   parameter as one of the outer level ([abi:mangle.function-param]) */
void Mangler::condition(Expression converted)
{
    Expression e = as_written(converted);
    switch (e.kind()) {
    case ExpressionKind::Literal:
        if (e.literal_category() == LiteralCategory::Pointer) {
            writer.write(itanium::Terminal::LExprPrimary);
            writer.write(itanium::Builtin::StdNullptrT);
            writer.write(itanium::Terminal::EEnd);
            return;
        }
        /* T(): "::= cv <type> _ <expression>* E" */
        if (e.literal_category() == LiteralCategory::Initialized) {
            writer.write(itanium::Terminal::CvCast);
            type(e.type());
            writer.write(itanium::Terminal::Underscore);
            writer.write(itanium::Terminal::EEnd);
            return;
        }
        if (!encodable(context, e))
            break;
        expr_primary(e.type(), e.value());
        return;
    case ExpressionKind::Enumerator:
        expr_primary(e.type(), e.value());
        return;
    /* [abi:expressions]: a cast, cv of the notations without a name */
    case ExpressionKind::Conversion: {
        if (e.written_cast() == WrittenCast::Braced) {
            writer.write(itanium::Terminal::TlBracedCast);
            type(e.type());
            /* (T{}: no <braced-expression>) */
            Expression clause = as_written(e.operand());
            if (clause.kind() != ExpressionKind::Literal ||
                clause.literal_category() != LiteralCategory::Initialized)
                condition(clause);
            writer.write(itanium::Terminal::EEnd);
            return;
        }
        itanium::Terminal cast = itanium::Terminal::CvCast;
        if (e.written_cast() == WrittenCast::Static)
            cast = itanium::Terminal::ScStaticCast;
        else if (e.written_cast() != WrittenCast::Notation &&
                 e.written_cast() != WrittenCast::Functional)
            break;
        writer.write(cast);
        type(e.type());
        /* (a sizeof in it is converted by it) */
        if (Expression inner = as_written(e.operand());
            inner.kind() == ExpressionKind::SizeOf) {
            sizeof_value(inner, e.type());
            return;
        }
        condition(e.operand());
        return;
    }
    /* (. alone: sema2 has no -> left) */
    case ExpressionKind::Member:
        if (as_written(e.object()).kind() == ExpressionKind::Indirection)
            break;
        writer.write(itanium::Terminal::DtMemberAccess);
        condition(e.object());
        source_name(e.accessed_member().name());
        return;
    case ExpressionKind::SizeOf: {
        /* (the innermost conversion's) */
        Type type = e.type();
        for (Expression at = converted; !(at == e); at = at.operand())
            type = at.type();
        sizeof_value(e, type);
        return;
    }
    case ExpressionKind::Name:
        if (e.named().scope().kind() == ScopeKind::FunctionParameters) {
            parameter(*e.named().as_variable());
            return;
        }
        writer.write(itanium::Terminal::LExprPrimary);
        mangled_name(e.named());
        writer.write(itanium::Terminal::EEnd);
        return;
    case ExpressionKind::Binary:
        writer.write(operator_of(e.binary_operator()));
        condition(e.left());
        condition(e.right());
        return;
    case ExpressionKind::Unary:
        if (!names_part(e.unary_operator()))
            writer.write(operator_of(e.unary_operator()));
        condition(e.operand());
        return;
    case ExpressionKind::Logical:
        if (e.is_logical_and())
            writer.write(itanium::OperatorName::AaLogicalAnd);
        else
            writer.write(itanium::OperatorName::OoLogicalOr);
        condition(e.left());
        condition(e.right());
        return;
    case ExpressionKind::Conditional:
        writer.write(itanium::OperatorName::QuConditional);
        for (Expression operand : e.operands())
            condition(operand);
        return;
    case ExpressionKind::Comma:
        writer.write(itanium::OperatorName::CmComma);
        condition(e.left());
        condition(e.right());
        return;
    case ExpressionKind::Indirection:
        if (e.is_subscript()) {
            Expression sum = as_written(e.operand());
            writer.write(itanium::OperatorName::IxSubscript);
            condition(sum.left());
            condition(sum.right());
            return;
        }
        if (as_written(e.operand()).kind() == ExpressionKind::Binary)
            break;
        writer.write(itanium::OperatorName::DeDereference);
        condition(e.operand());
        return;
    case ExpressionKind::Call:
        /* (a member's callee: other forms; a defaulted argument is none
           written) */
        if (e.called().member_of() ||
            e.arguments().size() != e.called().parameters().size() ||
            e.called().parameters().required() != e.arguments().size())
            break;
        writer.write(itanium::OperatorName::ClCall);
        writer.write(itanium::Terminal::LExprPrimary);
        /* (a function of C language linkage, as a built-in one, has no
           parameter types) */
        if (e.called().builtin() != BuiltinId::None ||
            e.called().has_c_symbol()) {
            writer.write(itanium::Terminal::UnderscoreZMangledName);
            source_name(e.called().name());
        } else {
            mangled_name(e.called());
        }
        writer.write(itanium::Terminal::EEnd);
        for (Expression argument : e.arguments())
            condition(argument);
        writer.write(itanium::Terminal::EEnd);
        return;
    /* [abi:expressions]: T(), "cv <type> _ <expression>* E" of none */
    case ExpressionKind::ValueInitialize:
        writer.write(itanium::Terminal::CvCast);
        type(e.type());
        writer.write(itanium::Terminal::Underscore);
        writer.write(itanium::Terminal::EEnd);
        return;
    /* (a call of a built-in function as another) */
    case ExpressionKind::ConstantProbe:
        writer.write(itanium::OperatorName::ClCall);
        writer.write(itanium::Terminal::LZExternalName);
        writer.source_name("__builtin_constant_p");
        writer.write(itanium::Terminal::EEnd);
        condition(e.operand());
        writer.write(itanium::Terminal::EEnd);
        return;
    default:
        break;
    }
    context.not_yet(e.where(), "abi:mangle.expression",
                    "this enable_if condition in a mangled name");
}

/* [abi:mangle.function-param]: fL <L-1> p <top-level CV-qualifiers>
   [<parameter-2 number>] _ */
void Mangler::parameter(Variable of)
{
    uint32_t position = 0;
    for (Parameter each : condition_of->parameters()) {
        if (each.name && *each.name == of.name())
            break;
        position++;
    }
    writer.write(itanium::Terminal::FLOuterFunctionParam);
    writer.number(0);
    writer.write(itanium::Terminal::PParameterOfLevel);
    cv_qualifiers(of.type().qualifiers());
    if (position > 0)
        writer.number(position - 1);
    writer.write(itanium::Terminal::Underscore);
}

} // namespace cplusplus::sema2

} // extern "C++"
