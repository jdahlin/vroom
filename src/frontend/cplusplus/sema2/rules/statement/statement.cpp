/*
 * statement.cpp: [stmt.pre] Preamble.
 *
 *     statement:
 *         labeled-statement
 *         attribute-specifier-seq_opt expression-statement
 *         attribute-specifier-seq_opt compound-statement
 *         attribute-specifier-seq_opt selection-statement
 *         attribute-specifier-seq_opt iteration-statement
 *         attribute-specifier-seq_opt jump-statement
 *         declaration-statement
 *         attribute-specifier-seq_opt try-block
 */
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

Analysed<Statement> StatementRules::statement(syntax::Statement written)
{
    using Result = Analysed<sema2::Statement>;
    return written.visit(Overloaded{
        [&](syntax::Statement s) -> Result {
            return context.not_yet(s, "stmt.pre", "this statement");
        },
        [&](CompoundStatement s) -> Result { return compound_statement(s); },
        [&](Jump s) -> Result { return jump_statement(s); },
        [&](AttributedStatement s) -> Result {
            return attributed_statement(s);
        },
        [&](LabeledStatement s) -> Result { return labeled_statement(s); },
        [&](ExpressionStatement s) -> Result {
            return expression_statement(s);
        },
        [&](SelectionStatement s) -> Result { return selection_statement(s); },
        [&](IterationStatement s) -> Result { return iteration_statement(s); },
        [&](CoroutineReturnStatement s) -> Result {
            return context.not_yet(s, "stmt.return.coroutine", "co_return");
        },
        [&](TryBlock s) -> Result {
            return context.not_yet(s, "except.pre", "a try-block");
        },
        /* [stmt.dcl]: declaration-statement */
        [&](SimpleDeclaration s) -> Result { return declaration_statement(s); },
        /* [stmt.dcl]/1: a static_assert-declaration declares nothing */
        [&](StaticAssertDeclaration s) -> Result {
            auto kept = DeclarationRules(context).static_assert_kept(s);
            if (!kept)
                return kept.failure();
            /* [temp.res]/8: a value-dependent one waits for each
               instantiation */
            if (*kept)
                return new (context) StaticAssertNode(
                    context.location(s), **kept, SyntaxRef(s).index().index());
            return new (context)
                ExpressionStatementNode(context.location(s), none_value);
        },
        [&](AliasDeclaration s) -> Result { return alias_statement(s); },
        /* [dcl.enum]/3 */
        [&](OpaqueEnumDeclaration s) -> Result {
            if (Checked checked =
                    DeclarationRules(context).opaque_enum_declaration(s);
                !checked)
                return checked.failure();
            ScratchFrame<Variable> none(context.scratch);
            return new (context) DeclarationNode(context.location(s), none);
        },
        [&](UsingEnumDeclaration s) -> Result {
            if (Checked checked =
                    DeclarationRules(context).using_enum_declaration(s);
                !checked)
                return checked.failure();
            ScratchFrame<Variable> none(context.scratch);
            return new (context) DeclarationNode(context.location(s), none);
        },
        [&](NamespaceAliasDefinition s) -> Result {
            return context.not_yet(s, "namespace.alias",
                                   "a namespace-alias-definition");
        },
        [&](UsingDirective s) -> Result {
            return context.not_yet(s, "namespace.udir", "a using-directive");
        },
        /* [stmt.dcl]/1: a block-declaration; [namespace.udecl]/1: its
           names introduced in the block */
        [&](UsingDeclaration s) -> Result {
            if (Checked checked =
                    DeclarationRules(context).using_declaration(s);
                !checked)
                return checked.failure();
            ScratchFrame<Variable> none(context.scratch);
            return new (context) DeclarationNode(context.location(s), none);
        },
        [&](AsmDeclaration s) -> Result {
            return context.not_yet(s, "dcl.asm", "an asm-declaration");
        },
        /* extensions */
        [&](GnuExtensionDeclaration s) -> Result {
            return context.not_yet(s, "ext:gnu_extension_keyword",
                                   "__extension__");
        },
        [&](GnuAsmStatement s) -> Result {
            return context.not_yet(s, "ext:gnu_asm", "an asm statement");
        },
        [&](GnuLocalLabelDeclaration s) -> Result {
            return context.not_yet(s, "ext:gnu_local_labels", "__label__");
        },
        [&](GnuComputedGoto s) -> Result {
            return context.not_yet(s, "ext:gnu_computed_goto",
                                   "a computed goto");
        },
        [&](MicrosoftSehTryStatement s) -> Result {
            return context.not_yet(s, "ext:microsoft_seh", "__try");
        },
        [&](MicrosoftSehLeaveStatement s) -> Result {
            return context.not_yet(s, "ext:microsoft_seh", "__leave");
        },
    });
}

} // namespace cplusplus::sema2
