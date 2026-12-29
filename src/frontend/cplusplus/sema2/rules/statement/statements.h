/*
 * statements.h: the rules of [stmt] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class QualifiedRegion;

/* what a jump into or out of a scope does that it may not: where, and
   clang's words for it */
struct Obstacle {
    Location at;
    const char *what = "";
    /* a variable's initialization or destructor */
    bool initialization = false;
};

/* into `out`: what leaving the scopes from `from` up to `outer`, a scope
   around it, without running their ends would skip: the objects declared
   before `before` that are destroyed or cleaned up, try blocks and
   handlers (at `label`); of a computed goto, and of a tail call */
void collect_left(Scope from, Scope outer, DeclarationIndex before,
                  Location label, ScratchFrame<Obstacle> &out);

class StatementRules
{
  public:
    explicit StatementRules(Context &context) : context(context)
    {
    }
    /* [impl.clang] -Wunused-result, -Wunused-value and -Wunused-comparison
       (unused-result.cpp): of a discarded-value expression, before it is
       converted to one, a statement's or a comma's left operand; and the values
       of a function's body, from the `from`th on, at its end */
    void unused_result(Expression discarded, bool before_comma = false);
    void unused_values(uint32_t from);
    /* ... -Wunused-variable (unused-variable.cpp): of a function's variables,
       from the `from`th on, at the end of its body, when that has no error
       more than `errors` */
    void unused_variables(uint32_t from, uint32_t errors);
    /* [stmt.pre]/1 */
    Analysed<Statement> statement(syntax::Statement written);
    /* [stmt.block] */
    /* (`value`: of a statement expression, whose value its last
       statement is) */
    Analysed<Statement> compound_statement(syntax::CompoundStatement written,
                                           bool value = false,
                                           ScopeEntry entry = ScopeEntry::Free);
    /* [stmt.if]/2: a constexpr if's value, and the statement it is */
    Analysed<bool> constexpr_if_value(Expression condition);
    Statement constexpr_if_taken(Location at, Optional<Statement> init,
                                 Optional<Statement> taken);
    /* [ext:gnu_statement_expressions], [ext:gnu_labels_as_values] */
    Analysed<Expression> statement_expression(ParenthesizedOrThis written);
    /* ... of `block`, whose last statement is its value */
    /* (`dependent`: its statements are a pattern's, wherever it is made) */
    Expression block_expression(Location at, Statement block,
                                bool dependent = false);
    /* [ext:gnu_statement_expressions]: `last`, the operand of a statement
       expression's last statement, as its value */
    Analysed<Expression> block_value(Expression last);
    Analysed<Expression> label_address(GnuLabelAddress written);
    Expression address_of_label(Location at, Name name);
    /* what an instantiation makes again of its pattern's statements
       ([temp.inst]) */
    /* [stmt.switch]/2 */
    Analysed<Expression> switch_condition(Location at, Expression condition);
    Context::Nesting switch_nesting(Type type);
    /* (`place`: where the written expression begins, if it was written) */
    Analysed<Expression> case_constant(Expression written, Type type,
                                       Optional<Location> place = none_value);
    Analysed<Expression> case_label_value(SyntaxElement written, Type type);
    Checked distinct_values(const ScratchFrame<Statement> &labels, Type type);
    Checked distinct_cases(Statement body, Type type);
    Checked jump_into_scope(Location written);
    /* [stmt.label], [stmt.goto] (labels.cpp) */
    Label label_named(Name name, Location at, bool address);
    Analysed<Label> placed_label(Name name, Location at);
    Statement jump_to(Location at, Label to);
    /* [dcl.constexpr]/3: the function whose body is analysed when it is
       written constexpr.  A lambda's operator() that is not is no constexpr
       function: called where the body has what /3 excludes
       ([expr.prim.lambda.closure]/4) */
    Optional<Function> constexpr_function();
    void jumps_in_constexpr(Location at);
    /* ... a variable an instantiation made of its pattern's */
    void instantiated_in_lambda(Variable variable);
    Analysed<Statement> jump_through(Location at, Expression target);
    /* `complete`: every labeled statement was analysed */
    Checked check_jumps(bool complete);
    /* [ext:clang_later_edition_features] (attributed-statement.cpp): [[assume(operand)]]; */
    Analysed<Statement> assume(Location at, Expression operand, bool gnu);
    Analysed<Statement> assumption(Location at,
                                   const syntax::SyntaxAttribute &a);
    /* [ext:gnu_asm_statements] (assembly-statement.cpp): a statement of `written`, the
       operands as written or substituted */
    Analysed<Statement> assembly(Location at, const AssemblyForm &form,
                                 const ScratchFrame<AssemblyPart> &written);

    /* [except.pre]/1: the handlers of `handler_seq` for `body`, a
       try-block's or a function-try-block's */
    /* (`complete`: every statement of `body` was analysed, so the jumps of
       a function's are checked) */
    Analysed<Statement> guarded(Location at, Statement body,
                                SyntaxElement handler_seq,
                                bool complete = true);

    /* [except.handle]/1: what a handler catches (none: ...), a dependent
       type as written, and the variable it declares */
    struct Caught {
        Optional<Type> type;
        Optional<Variable> variable;
    };
    Analysed<Caught> caught(Location at, Type type, Optional<Name> name);

  private:
    Variable caught_variable(Location at, Name name, Type type);
    /* [except.pre] (rules/exception/try-block.cpp) */
    Analysed<Statement> try_block(TryBlock written);
    Analysed<Statement> handler(syntax::Handler written, bool last);
    Checked jump_allowed(const Context::PendingJump &jump, Label to);
    Analysed<Statement> identifier_label(LabeledStatement written,
                                         const syntax::LabelKind &parts);
    Analysed<Statement> goto_statement(syntax::Jump written);
    Analysed<Statement> assembly_statement(GnuAsmStatement written);
    /* before: the statement's operands in front of it */
    Analysed<Expression>
    assembly_operand(const AssemblyPart &part,
                     const ScratchFrame<AssemblyPart> &before);
    Analysed<Statement> computed_goto(GnuComputedGoto written);
    Analysed<Statement> local_labels(GnuLocalLabelDeclaration written);
    /* [stmt.jump] */
    Analysed<Statement> jump_statement(syntax::Jump written);
    /* [stmt.return] */
    Analysed<Statement> return_statement(syntax::Jump written);

  public:
    Analysed<Statement> returned(Location at, Optional<Expression> value,
                                 bool checked);
    /* [ext:clang_musttail]: the return statement `made`, its call a tail
       call (musttail.cpp) */
    Analysed<Statement> tail_return(Statement made);

  private:
    /* [stmt.select] */
    Analysed<Statement> selection_statement(SelectionStatement written);
    Analysed<Statement> substatement(SyntaxElement written,
                                     ScopeEntry entry = ScopeEntry::Free,
                                     BlockNumber number = BlockNumber::Next);
    Analysed<Statement> consteval_if(SelectionStatement written,
                                     const syntax::SelectionParts &parts);
    Analysed<Statement> switch_statement(SelectionStatement written,
                                         syntax::SelectionParts parts);
    Analysed<Statement> labeled_statement(LabeledStatement written);
    Analysed<Statement> labeled_by(LabeledStatement written);
    Checked nothing_left(Location at);
    /* [dcl.attr.grammar]/5: the attributes that appertain to a statement */
    Analysed<Statement> attributed_statement(AttributedStatement written);
    Checked fallthrough_precedes_label(Statement block, bool last);
    Checked fallthrough_not_last(Statement body);
    Failed fallthrough_misplaced(Statement fallthrough);
    Checked case_fits(Location at, Expression value, Type switch_type);
    /* [stmt.iter] */
    Analysed<Statement> iteration_statement(IterationStatement written);
    Analysed<Statement> loop_body(SyntaxElement written,
                                  BlockNumber number = BlockNumber::Next);
    Failed without_condition(SyntaxElement condition, SyntaxElement body,
                             Failed failed);
    Failed without_range(ForRangeDeclaration declaration, SyntaxElement body,
                         Failed failed);
    Analysed<Statement>
    range_for_statement(IterationStatement written,
                        const syntax::IterationParts &parts);
    Analysed<Statement> bound_range_for(Location at, Optional<Statement> init,
                                        ForRangeDeclaration declaration,
                                        const syntax::IterationParts &parts);
    /* [stmt.pre]/6 */
    Analysed<Expression> bool_condition(SyntaxElement written);
    struct Condition {
        /* of one that is a declaration, the variable's */
        Optional<Statement> declaration;
        Expression value;
    };
    Analysed<Condition> condition(SyntaxElement written);
    struct ConditionVariable {
        Statement declaration;
        /* its name, an lvalue */
        Expression named;
    };
    Analysed<ConditionVariable> condition_variable(SyntaxElement written);
    Statement after(Location at, Optional<Statement> init, Statement statement);
    Analysed<Statement> break_or_continue(syntax::Jump written, bool is_break);
    /* [stmt.expr] */
    Analysed<Statement> expression_statement(ExpressionStatement written);
    Analysed<Statement> discarded_value(Location at, Expression written,
                                        uint32_t binaries);
    Analysed<Expression> member_value(QualifiedRegion region,
                                      SyntaxElement identifier);
    Analysed<Optional<Statement>>
    comparison_statement(syntax::SimpleDeclaration written);
    Analysed<Statement> value_statement(ExpressionStatement written);
    /* [stmt.dcl] */
    Analysed<Statement>
    declaration_statement(syntax::SimpleDeclaration written);
    Analysed<Statement> alias_statement(syntax::AliasDeclaration written);
    Statement declares_no_variable(SyntaxElement written);

    Context &context;
};

} // namespace cplusplus::sema2
