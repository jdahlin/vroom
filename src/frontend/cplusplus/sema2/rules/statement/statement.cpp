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
#include "../declaration/coroutine-definition.h"
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../declaration/declarations.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../template/unexpanded-packs.h"
#include "../declaration/enumerations.h"
#include "../declaration/static-assert.h"
#include "../declaration/using-declaration.h"

namespace cplusplus::sema2
{

Analysed<Statement> StatementRules::statement(syntax::Statement written)
{
    using Result = Analysed<sema2::Statement>;
    PackNames own(context);
    return written.visit(Overloaded{
        [&](syntax::Statement s) -> Result {
            if (auto untyped = syntax::untyped_declaration(s); untyped.first) {
                /* [temp.res]/5 (clang's words) */
                auto found = NameLookup(context).unqualified(
                    context.name(untyped.first), untyped.first);
                if (!found)
                    return found.failure();
                Optional<Declaration> of = found->first();
                if (of &&
                    of->as_template_parameter() == TemplateParameterKind::Type)
                    return context.ill_formed(
                        untyped.first, "temp.res",
                        "missing 'typename' prior to dependent type name "
                        "'{}::{}'",
                        context.name(untyped.first),
                        context.name(untyped.name));
            }
            /* [temp.names]/2: "name lookup finds ... one or more functions":
               the name is a template's, and the `<` begins its arguments */
            if (SyntaxElement name = syntax::name_before_less(s)) {
                auto found =
                    NameLookup(context).unqualified(context.name(name), name);
                if (!found)
                    return found.failure();
                if (found->first() && found->first()->as_function())
                    return context.ill_formed(s, "temp.names", "expected '>'");
            }
            /* (the parser's error) */
            if (context.after_syntax_errors && syntax::in_error(s))
                return Failed{Failure::Diagnosed};
            if (Checked checked = QualifiedNameRules(context).kept_names(s);
                !checked)
                return checked.failure();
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
        /* ([basic.scope.block]/3: what its init-statement or condition
           declares is in a scope of its own, not in the outermost block of
           the statement it is controlled by) */
        [&](SelectionStatement s) -> Result {
            Restore<Optional<Scope>> apart(context.nesting.controlled,
                                           none_value);
            return selection_statement(s);
        },
        [&](IterationStatement s) -> Result {
            Restore<Optional<Scope>> apart(context.nesting.controlled,
                                           none_value);
            return iteration_statement(s);
        },
        [&](CoroutineReturnStatement s) -> Result {
            return CoroutineRules(context, s).returned(s);
        },
        [&](TryBlock s) -> Result { return try_block(s); },
        /* [stmt.dcl]: declaration-statement */
        [&](SimpleDeclaration s) -> Result { return declaration_statement(s); },
        /* [stmt.dcl]/1: a static_assert-declaration declares nothing */
        [&](StaticAssertDeclaration s) -> Result {
            auto kept = StaticAssertRules(context).static_assert_kept(s);
            /* (one that failed changes nothing of what the function computes:
               it is defined for the constant expressions that call it) */
            if (!kept && (kept.failure().why != Failure::Diagnosed ||
                          context.is_trapping()))
                return kept.failure();
            /* [temp.res]/8: a value-dependent one waits for each
               instantiation */
            if (kept && *kept)
                return new (context)
                    StaticAssertNode(context.location(s), **kept,
                                     context.kept_syntax(s).index().index());
            ScratchFrame<Variable> none(context.scratch);
            return new (context) DeclarationNode(context.location(s), none);
        },
        [&](AliasDeclaration s) -> Result { return alias_statement(s); },
        /* [dcl.enum]/3 */
        [&](OpaqueEnumDeclaration s) -> Result {
            DeclarationRules declarations(context);
            if (Checked checked =
                    EnumerationRules(declarations).opaque_enum_declaration(s);
                !checked)
                return checked.failure();
            return declares_no_variable(s);
        },
        [&](UsingEnumDeclaration s) -> Result {
            DeclarationRules declarations(context);
            if (Checked checked =
                    EnumerationRules(declarations).using_enum_declaration(s);
                !checked)
                return checked.failure();
            return declares_no_variable(s);
        },
        [&](NamespaceAliasDefinition s) -> Result {
            if (Checked checked =
                    UsingRules(context).namespace_alias_definition(s);
                !checked)
                return checked.failure();
            return declares_no_variable(s);
        },
        [&](UsingDirective s) -> Result {
            if (Checked checked = UsingRules(context).using_directive(s);
                !checked)
                return checked.failure();
            return declares_no_variable(s);
        },
        /* [stmt.dcl]/1: a block-declaration; [namespace.udecl]/1: its
           names introduced in the block */
        [&](UsingDeclaration s) -> Result {
            if (Checked checked = UsingRules(context).using_declaration(s);
                !checked)
                return checked.failure();
            return declares_no_variable(s);
        },
        [&](AsmDeclaration s) -> Result {
            ScratchFrame<AssemblyPart> none(context.scratch);
            return assembly(
                context.location(s),
                {.text = context.string_literal_units(s.string_literal())},
                none);
        },
        /* extensions */
        [&](GnuExtensionDeclaration s) -> Result {
            return statement(syntax::Statement(syntax::extended(s)));
        },
        [&](GnuAsmStatement s) -> Result { return assembly_statement(s); },
        [&](GnuLocalLabelDeclaration s) -> Result { return local_labels(s); },
        [&](GnuComputedGoto s) -> Result { return computed_goto(s); },
        [&](MicrosoftSehTryStatement s) -> Result {
            /* (Windows' exception handling) */
            if (!context.is_windows())
                return context.ill_formed(
                    s, "ext:microsoft_seh",
                    "SEH '__try' is not supported on this target");
            return context.not_yet(s, "ext:microsoft_seh", "__try");
        },
        [&](MicrosoftSehLeaveStatement s) -> Result {
            return context.not_yet(s, "ext:microsoft_seh", "__leave");
        },
    });
}

} // namespace cplusplus::sema2
