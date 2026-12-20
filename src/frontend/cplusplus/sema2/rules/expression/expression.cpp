/*
 * expression.cpp: [expr.pre] the expressions by their form.
 */
#include "expressions.h"

namespace cplusplus::sema2
{

Analysed<Expression> ExpressionRules::expression(SyntaxElement written)
{
    using Result = Analysed<sema2::Expression>;
    if (written.is_token())
        return primary_token(written);
    return syntax::Expression(written).visit(Overloaded{
        [&](syntax::Expression e) -> Result {
            return context.not_yet(e, "expr.pre", "this expression");
        },
        /* [expr.prim] */
        [&](ParenthesizedOrThis e) -> Result {
            return context.not_yet(e, "expr.prim.paren",
                                   "a parenthesized expression");
        },
        [&](QualifiedId e) -> Result {
            return context.not_yet(e, "expr.prim.id.qual", "a qualified-id");
        },
        [&](DestructorTypeId e) -> Result {
            return context.not_yet(e, "expr.prim.id.unqual",
                                   "an unqualified-id");
        },
        [&](OperatorFunctionId e) -> Result {
            return context.not_yet(e, "over.oper", "an operator-function-id");
        },
        [&](LiteralOperatorId e) -> Result {
            return context.not_yet(e, "over.literal", "a literal-operator-id");
        },
        [&](ConversionFunctionId e) -> Result {
            return context.not_yet(e, "class.conv.fct",
                                   "a conversion-function-id");
        },
        [&](SimpleTemplateId e) -> Result {
            return context.not_yet(e, "temp.names", "a template-id");
        },
        [&](OperatorTemplateId e) -> Result {
            return context.not_yet(e, "temp.names", "a template-id");
        },
        [&](LambdaExpression e) -> Result {
            return context.not_yet(e, "expr.prim.lambda", "a lambda");
        },
        [&](FoldExpression e) -> Result {
            return context.not_yet(e, "expr.prim.fold", "a fold-expression");
        },
        [&](RequiresExpression e) -> Result {
            return context.not_yet(e, "expr.prim.req", "a requires-expression");
        },
        /* [expr.compound] */
        [&](PostfixOperation e) -> Result { return postfix_operation(e); },
        [&](UnaryOperation e) -> Result {
            return context.not_yet(e, "expr.unary", "a unary-expression");
        },
        [&](NoexceptExpression e) -> Result {
            return context.not_yet(e, "expr.unary.noexcept", "noexcept");
        },
        [&](AwaitExpression e) -> Result {
            return context.not_yet(e, "expr.await", "co_await");
        },
        [&](NewExpression e) -> Result {
            return context.not_yet(e, "expr.new", "a new-expression");
        },
        [&](DeleteExpression e) -> Result {
            return context.not_yet(e, "expr.delete", "a delete-expression");
        },
        [&](CastNotation e) -> Result {
            return context.not_yet(e, "expr.cast", "a cast");
        },
        [&](PointerToMemberOperation e) -> Result {
            return context.not_yet(e, "expr.mptr.oper",
                                   "a pointer-to-member operator");
        },
        [&](MultiplicativeOperation e) -> Result {
            return context.not_yet(e, "expr.mul", "a multiplicative operator");
        },
        [&](AdditiveOperation e) -> Result {
            return context.not_yet(e, "expr.add", "an additive operator");
        },
        [&](ShiftOperation e) -> Result {
            return context.not_yet(e, "expr.shift", "a shift operator");
        },
        [&](ThreeWayComparison e) -> Result {
            return context.not_yet(e, "expr.spaceship", "<=>");
        },
        [&](RelationalOperation e) -> Result {
            return context.not_yet(e, "expr.rel", "a relational operator");
        },
        [&](EqualityOperation e) -> Result {
            return context.not_yet(e, "expr.eq", "an equality operator");
        },
        [&](AndOperation e) -> Result {
            return context.not_yet(e, "expr.bit.and", "&");
        },
        [&](ExclusiveOrOperation e) -> Result {
            return context.not_yet(e, "expr.xor", "^");
        },
        [&](InclusiveOrOperation e) -> Result {
            return context.not_yet(e, "expr.or", "|");
        },
        [&](LogicalAndOperation e) -> Result {
            return context.not_yet(e, "expr.log.and", "&&");
        },
        [&](LogicalOrOperation e) -> Result {
            return context.not_yet(e, "expr.log.or", "||");
        },
        [&](ConditionalOperation e) -> Result {
            return context.not_yet(e, "expr.cond", "?:");
        },
        [&](YieldExpression e) -> Result {
            return context.not_yet(e, "expr.yield", "co_yield");
        },
        [&](ThrowExpression e) -> Result {
            return context.not_yet(e, "expr.throw", "a throw-expression");
        },
        [&](Assignment e) -> Result {
            return context.not_yet(e, "expr.ass", "an assignment");
        },
        [&](CommaExpression e) -> Result {
            return context.not_yet(e, "expr.comma", "a comma operator");
        },
        /* extensions */
        [&](GnuExtensionExpression e) -> Result {
            return context.not_yet(e, "ext:gnu_extension_keyword",
                                   "__extension__");
        },
        [&](GnuCompoundLiteral e) -> Result {
            return context.not_yet(e, "ext:gnu_compound_literal",
                                   "a compound literal");
        },
        [&](GnuLabelAddress e) -> Result {
            return context.not_yet(e, "ext:gnu_label_address", "&&label");
        },
        [&](GnuOffsetofExpression e) -> Result {
            return context.not_yet(e, "ext:gnu_offsetof", "__builtin_offsetof");
        },
        [&](GnuVaArgExpression e) -> Result {
            return context.not_yet(e, "ext:gnu_va_arg", "__builtin_va_arg");
        },
        [&](ClangTypeTraitExpression e) -> Result {
            return context.not_yet(e, "ext:clang_type_traits", "a type trait");
        },
        [&](ClangBitCastExpression e) -> Result {
            return context.not_yet(e, "ext:clang_bit_cast",
                                   "__builtin_bit_cast");
        },
        [&](ClangConvertvectorExpression e) -> Result {
            return context.not_yet(e, "ext:clang_convertvector",
                                   "__builtin_convertvector");
        },
        [&](ClangSourceLocationExpression e) -> Result {
            return context.not_yet(e, "ext:clang_source_location",
                                   "a source location builtin");
        },
        [&](ClangPackIndexExpression e) -> Result {
            return context.not_yet(e, "ext:clang_pack_index", "pack indexing");
        },
        [&](ClangBlockLiteral e) -> Result {
            return context.not_yet(e, "ext:clang_blocks", "a block literal");
        },
    });
}

/* [expr.prim]: the primary-expressions the parser leaves as one token */
/* [expr.prim.id.unqual]/2: "The result is the entity denoted by the
   unqualified-id ([basic.lookup.unqual])", "an lvalue if the entity is a
   function, variable, structured binding, data member, or template
   parameter object" */
Analysed<Expression> ExpressionRules::id_expression(SyntaxElement identifier)
{
    Name name = context.name(identifier);
    auto found = context.unqualified_lookup(name).first();
    /* [basic.lookup]/1: the name is declared before its use (clang:
       "use of undeclared identifier"); [lex.name]/3: a reserved one is
       the implementation's, a builtin sema2 declares none of yet */
    if (!found && context.is_reserved(name))
        return context.not_yet(identifier, "lex.name",
                               "a builtin of the implementation");
    if (!found)
        return context.ill_formed(identifier, "basic.lookup.unqual",
                                  "a name that is not declared");
    auto variable = found->as_variable();
    if (!variable)
        return context.not_yet(identifier, "expr.prim.id.unqual",
                               "a name of anything but a variable");
    return context.name_expression(context.location(identifier), *variable);
}

Analysed<Expression> ExpressionRules::primary_token(SyntaxElement token)
{
    if (token.is_identifier())
        return id_expression(token);
    switch (token.keyword()) {
    case StandardKeyword::This:
        return context.not_yet(token, "expr.prim.this", "this");
    /* [lex.nullptr]/1: "The pointer-literal is the keyword nullptr.  It is
       a prvalue of type std::nullptr_t" */
    case StandardKeyword::Nullptr:
        return context.prvalue_literal(
            context.location(token),
            Type::fundamental(FundamentalType::StdNullptrT), 0);
    case StandardKeyword::None:
        return literal(token);
    default:
        return context.not_yet(token, "expr.prim", "this primary-expression");
    }
}

} // namespace cplusplus::sema2
