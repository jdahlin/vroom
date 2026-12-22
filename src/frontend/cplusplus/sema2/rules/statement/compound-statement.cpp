/*
 * compound-statement.cpp: [stmt.block] Compound statement or block.
 *
 *     compound-statement:
 *         { statement-seq_opt }
 */
#include "../../context/statement-nodes.h"
#include "statements.h"

namespace cplusplus::sema2
{

/* (after an ill-formed statement of these the ones after it are analysed
   for their errors: a name a declaration did not declare is refused.  Once
   a statement is refused, every kind is: the block fails whatever follows,
   and the diagnosed errors after a refusal are not trusted
   (doc/PLAN-sema2-recovery.md, SR1)) */
static bool keeps_going(syntax::Statement s)
{
    return ExpressionStatement::accepts(s.kind()) ||
           SimpleDeclaration::accepts(s.kind()) ||
           LabeledStatement::accepts(s.kind()) ||
           IterationStatement::accepts(s.kind()) ||
           SelectionStatement::accepts(s.kind()) ||
           syntax::CompoundStatement::accepts(s.kind()) ||
           TryBlock::accepts(s.kind());
}

/* the block-declarations that declare names, which a failed one did not
   (static_assert and using-directive declare none; the enumerators a
   using-enum-declaration brings in are not recorded) */
static bool declares_names(syntax::Statement s)
{
    while (GnuExtensionDeclaration::accepts(s.kind()))
        s = syntax::Statement(syntax::extended(GnuExtensionDeclaration(s)));
    return SimpleDeclaration::accepts(s.kind()) ||
           AliasDeclaration::accepts(s.kind()) ||
           OpaqueEnumDeclaration::accepts(s.kind()) ||
           UsingDeclaration::accepts(s.kind()) ||
           NamespaceAliasDefinition::accepts(s.kind());
}

/* [stmt.block]/1: "A compound statement (also known as a block) groups a
   sequence of statements"; [basic.scope.block]/1: it is a block scope */
Analysed<Statement>
StatementRules::compound_statement(syntax::CompoundStatement written,
                                   bool value, ScopeEntry entry)
{
    /* (a template's body the parse did not finish) */
    if (SyntaxElement kept = syntax::unparsed_statements(written))
        return context.not_yet(kept, "stmt.block",
                               "statements the parser kept as tokens");
    BlockScope block(context);
    context.restrict_entry(entry);
    ScratchFrame<sema2::Statement> statements(context.scratch);
    uint32_t operators = context.binary_count();
    Optional<Failed> failed;
    Optional<sema2::Statement> previous;
    Optional<ExpressionStatement> last;
    if (value)
        last = syntax::last_expression_statement(written);
    for (syntax::Statement s : written.statement_seq().statements()) {
        if (last && s == *last)
            break;
        auto analysed = statement(s);
        if (!analysed) {
            /* (a refusal is never hidden behind a diagnosed error) */
            if (!failed || analysed.unsupported())
                failed = analysed.failure();
            previous = none_value;
            if (failed->why == Failure::Diagnosed && !keeps_going(s))
                break;
            if (declares_names(s))
                context.names_refused(s);
            continue;
        }
        statements.append(*analysed);
        previous = *analysed;
    }
    bool of_function =
        context.scope().enclosing()->kind() == ScopeKind::FunctionParameters;
    if (failed) {
        /* (a statement expression's value, for its own refusals) */
        if (last && failed->why == Failure::Unsupported)
            (void)value_statement(*last);
        /* (a refused statement's labels and fallthroughs are not all
           known: these checks would report what is not wrong) */
        if (failed->why == Failure::Unsupported)
            return *failed;
        /* (for the errors of the jumps to the labels it has) */
        if (of_function)
            (void)check_jumps(false);
        /* (a switch's body, whose end the switch does not check now) */
        Optional<Scope> outer = context.scope().enclosing();
        if (previous && outer && context.nesting.switch_outer &&
            outer->enclosing() == context.nesting.switch_outer)
            (void)fallthrough_not_last(*previous);
        return *failed;
    }
    if (context.binary_count() != operators)
        unused_values(statements);
    if (last) {
        auto analysed = value_statement(*last);
        if (!analysed)
            return analysed.failure();
        statements.append(*analysed);
    }
    Statement compound =
        new (context) CompoundNode(context.location(written), statements);
    if (Checked checked = fallthrough_precedes_label(compound, false); !checked)
        return checked.failure();
    /* (the function's body, directly in its parameters' scope) */
    if (of_function)
        if (Checked checked = check_jumps(true); !checked)
            return checked.failure();
    return compound;
}

} // namespace cplusplus::sema2
