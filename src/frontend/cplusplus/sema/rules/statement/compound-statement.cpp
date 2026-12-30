/*
 * compound-statement.cpp: [stmt.block] Compound statement or block.
 *
 *     compound-statement:
 *         { statement-seq_opt }
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :context;
import :rules_basic;
import :rules_expression;
import :rules_template;
import :rules_statement;

extern "C++" {

namespace cplusplus::sema
{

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

/* (the statements after a failed one are analysed for their own errors and
   refusals: a name a declaration did not declare is refused) */

/* [stmt.block]/1: "A compound statement (also known as a block) groups a
   sequence of statements"; [basic.scope.block]/1: it is a block scope */
Analysed<Statement>
StatementRules::compound_statement(syntax::CompoundStatement written,
                                   bool value, ScopeEntry entry)
{
    /* (a template's body the parse did not finish) */
    if (SyntaxElement kept = syntax::unparsed_statements(written)) {
        if (Checked checked = QualifiedNameRules(context).kept_names(kept);
            !checked)
            return checked.failure();
        return context.not_yet(kept, "stmt.block",
                               "statements the parser kept as tokens");
    }
    DeprecatedUses at_once(context, false);
    BlockScope block(context);
    context.restrict_entry(entry);
    ScratchFrame<sema::Statement> statements(context.scratch);
    uint32_t unused = context.unused_values.size();
    uint32_t locals = context.local_variables.size();
    uint32_t errors = context.errors();
    uint32_t fallthroughs = context.fallthroughs;
    Failures failed;
    Optional<sema::Statement> previous;
    Optional<ExpressionStatement> last;
    if (value)
        last = syntax::last_expression_statement(written);
    const bool templated = context.scope().is_templated();
    for (syntax::Statement s : written.statement_seq().statements()) {
        if (last && s == *last)
            break;
        /* [temp.names]/7: checked where this statement is instantiated */
        Restore<bool> saves(context.saves_checks,
                            !context.collecting_obligations && templated);
        ImpliedChecks checks(context, context.saved_checks);
        uint32_t asserted = context.statement_assertions.size();
        auto analysed = statement(s);
        if (!context.addressed_immediates.empty())
            (void)ConstantExpressionRules(context).check_invocations(
                context.enclosing_function());
        for (uint32_t i = asserted; i < context.statement_assertions.size();
             i++) {
            const Context::StatementAssertion &kept =
                context.statement_assertions[i];
            statements.append(new (context) StaticAssertNode(
                kept.at, kept.condition, kept.written));
        }
        context.statement_assertions.truncate(asserted);
        checks.take_redeclared(context.location(s), statements);
        if (!checks.empty()) {
            Location at = context.location(s);
            Expression held = checks.requires_expression(at);
            statements.append(new (context) StaticAssertNode(at, held, 0));
        }
        /* [impl.clang]: a template's definition is without its ill-formed
           expression statements, and instantiated so (a constexpr
           function's is in no constant expression) */
        Optional<Function> enclosing;
        if (!analysed)
            enclosing = context.enclosing_function();
        if (!analysed && analysed.failure().why == Failure::Diagnosed &&
            templated && !context.is_trapping() &&
            !(enclosing &&
              enclosing->constexpr_kind() != ConstexprKind::None) &&
            ExpressionStatement::accepts(s.kind())) {
            previous = none_value;
            continue;
        }
        if (!analysed) {
            /* (a refusal is never hidden behind a diagnosed error) */
            failed.add(analysed);
            previous = none_value;
            if (syntax::in_error(s) || declares_names(s))
                context.names_refused(s, {.why = analysed.failure().why});
            continue;
        }
        statements.append(*analysed);
        previous = *analysed;
    }
    bool of_function =
        context.scope().enclosing()->kind() == ScopeKind::FunctionParameters;
    if (of_function)
        unused_values(unused);
    if (of_function)
        unused_variables(locals, errors);
    if (of_function)
        (void)ConstantExpressionRules(context).check_addressed(
            context.enclosing_function());
    if (failed) {
        /* (a statement expression's value, for its own refusals) */
        if (last && failed.failed().why == Failure::Unsupported)
            (void)value_statement(*last);
        /* (a refused statement's labels and fallthroughs are not all
           known: these checks would report what is not wrong) */
        if (failed.failed().why == Failure::Unsupported)
            return failed.failed();
        /* (for the errors of the jumps to the labels it has) */
        if (of_function)
            (void)check_jumps(false);
        /* (a switch's body, whose end the switch does not check now) */
        Optional<Scope> outer = context.scope().enclosing();
        if (previous && outer && context.nesting.switch_outer &&
            outer->enclosing() == context.nesting.switch_outer)
            (void)fallthrough_not_last(*previous);
        return failed.failed();
    }
    if (last) {
        auto analysed = value_statement(*last);
        if (!analysed)
            return analysed.failure();
        statements.append(*analysed);
    }
    Statement compound = new (context) CompoundNode(
        context.location(written), statements, context.last_token(written));
    if (context.fallthroughs != fallthroughs)
        if (Checked checked = fallthrough_precedes_label(compound, false);
            !checked)
            return checked.failure();
    /* (the function's body, directly in its parameters' scope) */
    if (of_function)
        if (Checked checked = check_jumps(true); !checked)
            return checked.failure();
    return compound;
}

} // namespace cplusplus::sema

} // extern "C++"
