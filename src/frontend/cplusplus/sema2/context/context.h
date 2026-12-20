/*
 * context.h: what a rule of sema2 may ask (doc/PLAN-sema2.md): the
 * translation unit's diagnostics, its tokens as the lexer classified them,
 * the model it builds, and where in the program analysis is.  A rule sees
 * this and the syntax, never storage.
 */
#pragma once

#include "../model/class.h"
#include "../model/function.h"
#include "../model/namespace.h"
#include "../model/scope.h"
#include "../model/variable.h"
#include "../storage/storage.h"
#include "measurement.h"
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
    Context(TokenStream &tokens, int errfd);

    /* ---- diagnostics ---- */

    /* sema2 has no rule yet for `what`, of [subclause] */
    NoneT not_yet(SyntaxRef at, const char *subclause, const char *what);
    NoneT not_yet(SyntaxElement at, const char *subclause, const char *what);
    NoneT not_yet(Location at, const char *subclause, const char *what);
    /* the program violates [rule]: `message` */
    NoneT ill_formed(SyntaxElement at, const char *rule, const char *message);
    NoneT ill_formed(Location at, const char *rule, const char *message);
    uint32_t errors() const
    {
        return error_count;
    }
    /* -fcxx-sema2-statistics: the model's sizes, the records made and
       analysis's interval, to fd (storage/statistics.cpp) */
    void print_statistics(int fd, const Measurement &analysis) const;

    /* ---- from syntax to the model: the only place tokens are read ---- */

    /* where the syntax was written (a node: its first token) */
    Location location(SyntaxElement written);
    /* the token after a node: where an omitted part after it would be */
    Location location_after(SyntaxRef written);
    /* [basic.pre]/4: the name an identifier is a use of */
    Name name(SyntaxElement identifier);
    /* the name's identifier as written, NUL terminated, and its length */
    const char *spelling(Name name, size_t *length) const;
    /* the identifier is spelled `text` */
    bool spells(SyntaxElement identifier, const char *text);
    /* [lex.literal.kinds]: the literal token's kind, and of an integer
       literal its type ([lex.icon]/3) and value, as the lexer found them */
    LiteralKind literal_kind(SyntaxElement literal);
    Type integer_literal_type(SyntaxElement literal);
    uint64_t integer_literal_value(SyntaxElement literal);

    /* ---- the model ---- */

    /* [expr.prim.literal]/1: a literal of type `type`, a prvalue */
    Expression prvalue_literal(Location at, Type type, uint64_t value);
    /* [expr.prim.id.unqual]/2: an id-expression naming the variable, an
       lvalue of its type */
    Expression name_expression(Location at, Variable variable);
    /* [conv.lval]/1: the prvalue of a glvalue's value */
    Expression lvalue_to_rvalue(Expression glvalue);
    /* [dcl.init]: the variable's initializer, analysed after its point of
       declaration */
    void initialize_variable(Variable variable, Expression initializer);
    /* [stmt.return] */
    Statement return_statement(Location at, Optional<Expression> operand);
    /* [stmt.expr] */
    Statement expression_statement(Location at, Optional<Expression> operand);
    /* [expr.call]: a call of function, its arguments converted */
    Expression call(Location at, Function function,
                    const OwnedArray<Expression> &arguments);
    /* how many declarations were made so far: a later one's index is
       this or more */
    /* the index the next declaration will have: those made from here on
       compare greater or equal */
    DeclarationIndex next_declaration() const;
    /* [stmt.dcl]: a declaration-statement of these variables */
    Statement declaration_statement(Location at,
                                    const OwnedArray<Variable> &declared);
    /* [stmt.block] */
    Statement compound_statement(Location at,
                                 const OwnedArray<Statement> &statements);
    /* [dcl.fct]: a new function, declared (not defined) in the current
       scope */
    Function declare_function(Location at, Name name, Type returns,
                              FunctionParameters parameters, bool main,
                              ConstexprKind constexpr_kind, bool internal);
    /* [dcl.fct]/3: the parameters a declarator gives are added after the
       list's last, then kept by a function's declaration or dropped (a
       redeclaration's) back to `first` */
    FunctionParameters parameters_start() const;
    void add_parameter(FunctionParameters &list, Parameter parameter);
    void drop_parameters(FunctionParameters list);
    ParameterList parameter_list(FunctionParameters list) const
    {
        return {storage, list};
    }
    /* [dcl.fct.def.general]: the function's definition gives it its body */
    void define_function(Function function, Statement body,
                         FunctionParameters parameters, Scope parameter_scope);
    /* [basic.pre]/6: a new variable, declared in the current scope */
    Variable declare_variable(Location at, Name name, Type type,
                              VariableSpecifics specifics);
    /* [dcl.pre]/11: a variable declared before (extern), defined */
    void define_variable(Variable variable);
    /* [namespace.def]: a new namespace, a member of the current scope, and
       its declarative region */
    Namespace declare_namespace(Location at, Name name, bool inline_);
    /* [temp.local]/6: the region of a template-declaration's parameters,
       in the current scope, its named parameters declared in it */
    Scope
    template_parameter_scope(const OwnedArray<TemplateParameter> &parameters);
    /* [temp.pre]: a new template of the templated kind, with these
       parameters: analysis is in its parameters' region, the template a
       member of the scope enclosing that */
    Template declare_template(Location at, Name name, DeclarationKind templated,
                              const OwnedArray<TemplateParameter> &parameters);
    /* [temp.param]/13: a redeclaration's default template-arguments merged
       into the template's; [basic.def]: a definition of it */
    void redeclare_template(Template declared,
                            const OwnedArray<TemplateParameter> &parameters,
                            bool definition);
    /* [class.pre]: a class declared, not yet defined, a member of the
       current scope, with its region */
    Class declare_class(Location at, Name name, ClassKey key);
    /* [class.mem]: a non-static data member of the current class */
    DataMember declare_data_member(Location at, Name name, Type type);
    /* [dcl.typedef]/1: a typedef-name for `type`, a member of the current
       scope */
    void declare_type_alias(Location at, Name name, Type type);
    /* [class.mem]/7: the class is complete at the closing } */
    void define_class(Class defined);
    /* [basic.lookup.unqual]/1: the declaration of this name in the
       current scope or, outward, the scopes enclosing it */
    Optional<Declaration> lookup(Name name) const;
    /* [basic.lookup]/1: the scope where that lookup stops, whose
       declarations of the name are all it finds (a function's overloads
       among them, [over.load]) */
    Optional<Scope> lookup_scope(Name name) const;
    /* [basic.scope.namespace]/4: the global namespace's region */
    Scope global_scope() const
    {
        return global;
    }
    /* [basic.scope.declarative]: the declarative region analysis is in */
    Scope scope() const
    {
        return current;
    }

    /* ---- where analysis is ---- */

    /* [dcl.fct.def.general]: the function whose body is being analysed */
    Optional<Type> enclosing_return_type() const
    {
        return return_type;
    }

  private:
    friend class FunctionScope;
    friend class BlockScope;
    friend class EnteredScope;
    /* a new entity's record, a member of the current scope */
    /* what a new declaration's record says beyond its kind, name and place */
    /* (no default: a Declared is made with its detail) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    struct Declared {
        DeclarationDetail detail;
        bool defined = false;
        bool internal = false;
    };
    DeclarationIndex declare(Name name, Location at, Declared declared);
    /* a new declarative region, in the current scope (none: the global
       namespace's) */
    ScopeIndex region(Optional<DeclarationIndex> owner, ScopeKind kind);
    /* [basic.scope.param]: a function's parameter scope, entered */
    void enter_function(Type returns, ParameterList parameters);
    /* [basic.scope.block]: a new block scope, entered */
    void enter_block();
    TokenStream &tokens;
    int errfd;
    uint32_t error_count = 0;
    Storage storage;
    Scope current;
    /* [basic.scope.namespace]/4: the first region made */
    Scope global;
    Optional<Type> return_type;
};

/* [namespace.def]/1, [class.mem]/1: while it lives, analysis is in the
   namespace's body or the class's member-specification, whose
   declarations declare its members */
class EnteredScope
{
  public:
    EnteredScope(Context &context, Scope entered)
        : context(context), saved(context.current)
    {
        context.current = entered;
    }
    ~EnteredScope()
    {
        context.current = saved;
    }
    EnteredScope(const EnteredScope &) = delete;
    EnteredScope &operator=(const EnteredScope &) = delete;

  private:
    Context &context;
    Scope saved;
};

/* [basic.scope.param], [dcl.fct.def.general]: while it lives, analysis is
   in the body of a function returning `return_type`, its parameters
   declared in the function parameter scope */
class FunctionScope
{
  public:
    FunctionScope(Context &context, Type return_type, ParameterList parameters)
        : context(context), saved(context.return_type),
          saved_scope(context.current)
    {
        context.enter_function(return_type, parameters);
    }
    ~FunctionScope()
    {
        context.return_type = saved;
        context.current = saved_scope;
    }
    FunctionScope(const FunctionScope &) = delete;
    FunctionScope &operator=(const FunctionScope &) = delete;

  private:
    Context &context;
    Optional<Type> saved;
    Scope saved_scope;
};

/* [basic.scope.block]/1: while it lives, analysis is in a new block scope */
class BlockScope
{
  public:
    explicit BlockScope(Context &context)
        : context(context), saved(context.current)
    {
        context.enter_block();
    }
    ~BlockScope()
    {
        context.current = saved;
    }
    BlockScope(const BlockScope &) = delete;
    BlockScope &operator=(const BlockScope &) = delete;

  private:
    Context &context;
    Scope saved;
};

} // namespace cplusplus::sema2
