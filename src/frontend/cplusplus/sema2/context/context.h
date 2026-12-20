/*
 * context.h: what a rule of sema2 may ask (doc/PLAN-sema2.md): the
 * translation unit's diagnostics, its tokens as the lexer classified them,
 * the model it builds, and where in the program analysis is.  A rule sees
 * this and the syntax, never storage.
 */
#pragma once

#include "../model/function.h"
#include "../storage/storage.h"
#include "frontend/cplusplus/syntax.h"

namespace cplusplus::sema2
{

/* what a rule returns: the analysed entity, or none after a diagnostic.
   An interim design: the first rules that speculate or recover decide the
   real one (doc/PLAN-sema2.md, "Error handling") */
template <class T> using Analysed = Optional<T>;

class Context
{
  public:
    Context(TokenStream &tokens, int errfd) : tokens(tokens), errfd(errfd)
    {
    }

    /* ---- diagnostics ---- */

    /* sema2 has no rule yet for `what`, of [subclause] */
    NoneT not_yet(SyntaxRef at, const char *subclause, const char *what);
    NoneT not_yet(SyntaxElement at, const char *subclause, const char *what);
    NoneT not_yet(TokenIndex at, const char *subclause, const char *what);
    /* the program violates [rule]: `message` */
    NoneT ill_formed(TokenIndex at, const char *rule, const char *message);
    uint32_t errors() const
    {
        return error_count;
    }

    /* ---- tokens ([lex]) ---- */

    /* the identifier token is spelled `text` */
    bool spells(TokenIndex identifier, const char *text);
    /* [lex.literal.kinds]: the literal token's kind, and of an integer
       literal its type ([lex.icon]/3) and value, as the lexer found them */
    LiteralKind literal_kind(TokenIndex literal);
    Type integer_literal_type(TokenIndex literal);
    uint64_t integer_literal_value(TokenIndex literal);

    /* ---- the model ---- */

    /* [expr.prim.literal]/1: a literal of type `type`, a prvalue */
    Expression prvalue_literal(TokenIndex at, Type type, uint64_t value);
    /* [stmt.return] */
    Statement return_statement(TokenIndex at, Optional<Expression> operand);
    /* [stmt.block] */
    Statement compound_statement(TokenIndex at,
                                 const OwnedArray<Statement> &statements);
    /* [dcl.fct.def.general]: the definition of the function named `name` */
    Function define_function(TokenIndex name, Type returns, Statement body,
                             bool main);

    /* ---- where analysis is ---- */

    /* [dcl.fct.def.general]: the function whose body is being analysed */
    Optional<Type> enclosing_return_type() const
    {
        return return_type;
    }

  private:
    friend class FunctionScope;
    TokenStream &tokens;
    int errfd;
    uint32_t error_count = 0;
    Storage storage;
    Optional<Type> return_type;
};

/* [basic.scope.param], [dcl.fct.def.general]: while it lives, analysis is
   in the body of a function returning `return_type` */
class FunctionScope
{
  public:
    FunctionScope(Context &context, Type return_type)
        : context(context), saved(context.return_type)
    {
        context.return_type = return_type;
    }
    ~FunctionScope()
    {
        context.return_type = saved;
    }
    FunctionScope(const FunctionScope &) = delete;
    FunctionScope &operator=(const FunctionScope &) = delete;

  private:
    Context &context;
    Optional<Type> saved;
};

} // namespace cplusplus::sema2
