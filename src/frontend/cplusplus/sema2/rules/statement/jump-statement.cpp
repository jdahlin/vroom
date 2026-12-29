/*
 * jump-statement.cpp: [stmt.jump] Jump statements.
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 */
#include "../initialization/dangling.h"
#include "../template/unexpanded-packs.h"
#include "../overload/overloaded-address.h"
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../declaration/placeholder-deduction.h"

namespace cplusplus::sema2
{

Analysed<Statement> StatementRules::jump_statement(syntax::Jump written)
{
    switch (syntax::jump_keyword(written)) {
    case StandardKeyword::Return: {
        auto made = return_statement(written);
        context.return_refused = context.return_refused || !made;
        /* ([impl.clang]: one of an undeclared name alone is none, another
           with an error in its operand is kept) */
        SyntaxElement operand = syntax::return_operand(written);
        bool none = made.diagnosed() && operand && context.undeclared &&
                    syntax::is_one_token(operand) &&
                    *context.undeclared == context.location(operand);
        context.return_accepted = context.return_accepted || !none;
        return made;
    }
    case StandardKeyword::Break:
        return break_or_continue(written, true);
    case StandardKeyword::Continue:
        return break_or_continue(written, false);
    case StandardKeyword::Goto:
        return goto_statement(written);
    default:
        return context.not_yet(written, "stmt.jump", "this jump statement");
    }
}

static Analysed<Expression> returned_operand(Context &context,
                                             SyntaxElement operand)
{
    /* [ext:microsoft_calling_convention]: a cast to a __ptr32 pointer may be
       returned, as <basetsd.h> does in PtrToPtr32 */
    auto returns = context.enclosing_return_type();
    if (returns && returns->is_narrow_pointer()) {
        SyntaxElement cast = operand;
        while (!cast.is_token() && ParenthesizedOrThis::accepts(cast.kind()) &&
               ParenthesizedOrThis(cast).parenthesized())
            cast = ParenthesizedOrThis(cast).parenthesized().expression();
        if (!cast.is_token() && CastNotation::accepts(cast.kind()))
            return ExpressionRules(context).unconverted_operand(operand);
    }
    return InitializationRules(context).clause(operand);
}

/* [stmt.return]/2: "The expr-or-braced-init-list of a return statement is
   called its operand." */
Analysed<Statement> StatementRules::return_statement(syntax::Jump written)
{
    SyntaxElement operand = syntax::return_operand(written);
    /* [except.handle]/13 */
    if (context.nesting.constructor_handler)
        return context.ill_formed(written, "except.handle",
                                  "return in the catch of a function try "
                                  "block of a constructor is illegal");
    /* (reported once the body is known to be a coroutine's or not,
       CoroutineRules::finish) */
    if (!context.coroutine.returns)
        context.coroutine.returns = context.location(written);
    uint32_t binaries = context.binary_count();
    Optional<Expression> value;
    if (operand) {
        auto analysed = returned_operand(context, operand);
        if (!analysed)
            return analysed.failure();
        if (Checked checked =
                expanded(context, *analysed, analysed->where(), "expression");
            !checked)
            return checked.failure();
        value = *analysed;
    }
    return returned(context.location(written), value,
                    context.binary_count() != binaries);
}

/* the return statement of `value`, its operand analysed: written, or
   instantiated from a template's (whose return type was a placeholder) */
Analysed<Statement>
StatementRules::returned(Location at, Optional<Expression> value, bool checked)
{
    Type returns = *context.enclosing_return_type();
    auto f = context.enclosing_function();
    if (f && f->deduces_return()) {
        /* ([over.over]: no target chooses of a set) */
        if (value) {
            auto one = OverloadedAddress(context).settled(*value);
            if (!one)
                return one.failure();
            value = *one;
        }
        /* [dcl.spec.auto]/12: "Return type deduction for a templated entity
           that is a function or function template with a placeholder in its
           declared type occurs when the definition is instantiated even if
           the function body contains a return statement with a
           non-type-dependent operand." */
        /* (a friend defined in a class template is one too, [temp.pre]/8,
           by where it is written) */
        if (f->is_templated() || context.scope().is_templated() ||
            context.nesting.discarded) {
            if (value && value->kind() == ExpressionKind::BracedList)
                return context.ill_formed(value->where(),
                                          "dcl.type.auto.deduct",
                                          "cannot deduce return type from "
                                          "initializer list");
            return new (context) ReturnNode(at, value);
        }
        auto deduced = PlaceholderRules(context).deduce_return(*f, at, value);
        if (!deduced)
            return deduced.failure();
        returns = *deduced;
        /* (a friend defined in a class template is no member of a template
           by its scope: its dependent operand says it) */
        if (value && value->is_type_dependent() && returns.is_dependent())
            return new (context) ReturnNode(at, *value);
    }
    /* "A return statement with no operand shall be used only in a function
       whose return type is cv void, a constructor, or a destructor." */
    if (!value && returns.is_void())
        return new (context) ReturnNode(at, none_value);
    /* [temp.res]: a dependent return type may be void; the instantiation
       asks again, of the type made */
    if (returns.is_dependent() &&
        (!value || (value->type().is_void() &&
                    value->kind() != ExpressionKind::BracedList)))
        return new (context) ReturnNode(at, value);
    if (auto within = context.enclosing_function();
        !value && within && within->constexpr_kind() != ConstexprKind::None)
        Function(*within).mark_diagnosed_body(context);
    if (!value)
        return context.ill_formed(at, "stmt.return",
                                  "a return statement without an operand "
                                  "in a function that does not return void");
    if (value->kind() == ExpressionKind::BracedList && returns.is_void())
        return context.ill_formed(at, "stmt.return",
                                  "void function must not return a value");
    /* "A return statement with an operand of type void shall be used only
       in a function whose return type is cv void." */
    if (value->type().is_void() &&
        value->kind() != ExpressionKind::BracedList) {
        if (returns.is_void())
            return new (context) ReturnNode(at, *value);
        return context.ill_formed(value->where(), "stmt.return",
                                  "a return statement with an operand of "
                                  "type void in a function that does not "
                                  "return void");
    }
    /* [temp.res]: a type-dependent operand's type may be void */
    if (returns.is_void() && value->is_type_dependent())
        return new (context) ReturnNode(at, *value);
    /* "A return statement with any other operand shall be used only in a
       function whose return type is not cv void" */
    if (returns.is_void())
        return context.ill_formed(at, "stmt.return",
                                  "a return statement with an operand in a "
                                  "function that returns void");
    /* "the return statement initializes the returned object by
       copy-initialization ([dcl.init]) from the operand." */
    InitializationRules initialization(context,
                                       {.kind = InitializedEntity::Kind::Return,
                                        .written = {},
                                        .returned = returns.as_class()});
    auto result = initialization.returned_value(returns, *value);
    if (!result)
        return result.failure();
    if (checked)
        initialization.check_full_expression(*result);
    if (Checked outlives = DanglingRules(context).returned(returns, *result);
        !outlives)
        return outlives.failure();
    return new (context) ReturnNode(at, *result);
}

} // namespace cplusplus::sema2
