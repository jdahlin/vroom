/*
 * type-identification.cpp: [expr.typeid] Type identification.
 *
 *     postfix-expression:
 *         typeid ( expression )
 *         typeid ( type-id )
 *
 * Ported from the old analysis's type_identification
 * (sema/expression/postfix-expression.cpp).
 */
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"
#include "../declaration/declarations.h"
#include "../template/template-arguments.h"
#include "../template/templates.h"
#include "expressions.h"

namespace cplusplus::sema2
{

Analysed<Expression>
ExpressionRules::type_identification(PostfixOperationTypeidOperation written)
{
    Location at = context.location(SyntaxElement(written.node));
    SyntaxElement operand = written.operand();
    if (!operand.is_token() && TypeId::accepts(operand.kind())) {
        auto type = DeclarationRules(context).type_id(operand);
        if (!type)
            return type.failure();
        return typeid_value(at, *type, none_value);
    }
    /* (the name of a type, which the parser may not know of a member) */
    DeclarationRules declarations(context);
    auto named = TemplateArgumentRules(declarations).member_type_named(operand);
    if (!named)
        return named.failure();
    if (*named)
        return typeid_value(at, **named, none_value);
    /* /3: "The expression is an unevaluated operand", unless its type is
       found to be a polymorphic class: analysed again then, for what it
       uses */
    {
        Deeper unevaluated(context.within.unevaluated);
        auto value = expression(operand);
        if (!value)
            return value.failure();
        auto made = typeid_value(at, value->type(), *value);
        if (!made || !made->identifies_dynamic_type())
            return made;
    }
    auto value = expression(operand);
    if (!value)
        return value.failure();
    return typeid_value(at, value->type(), *value);
}

/* /1: "The result of a typeid expression is an lvalue of static type const
   std::type_info"; /6: "If the header <typeinfo> ([type.info]) is not
   imported or included prior to a use of typeid, the program is
   ill-formed." */
Analysed<Expression> ExpressionRules::typeid_value(Location at, Type type,
                                                   Optional<Expression> operand)
{
    Optional<Class> information;
    {
        ReachableNames reachable(context);
        if (auto library =
                context
                    .lookup_in(context.global_scope(), context.name_of("std"))
                    .first())
            if (auto std_ = library->as_namespace())
                if (auto found = context
                                     .lookup_in(std_->members(),
                                                context.name_of("type_info"))
                                     .first())
                    information = found->as_class();
    }
    if (!information)
        return context.ill_formed(at, "expr.typeid",
                                  "you need to include <typeinfo> before "
                                  "using the 'typeid' operator");
    Type result = Type::of_class(*information).qualified({.const_ = true});
    if (type.is_dependent() || (operand && operand->is_type_dependent()))
        return new (context) TypeIdentity(at, result, type, operand, false);
    /* /4, /5: the referenced type, cv-unqualified */
    type = type.without_reference();
    type = context.unqualified(type);
    if (Checked made = TemplateRules(context).complete(type); !made)
        return made.failure();
    auto c = type.as_class();
    if (c && !type.is_complete())
        return context.ill_formed(at, "expr.typeid",
                                  "'typeid' of incomplete type '{}'", type);
    /* /2: the dynamic type of a glvalue of polymorphic class type */
    bool dynamic =
        operand && c && c->is_polymorphic() && !operand->is_prvalue();
    /* (kept when not: a symbol writes the operand, [abi:expressions]) */
    return new (context) TypeIdentity(at, result, type, operand, dynamic);
}

} // namespace cplusplus::sema2
