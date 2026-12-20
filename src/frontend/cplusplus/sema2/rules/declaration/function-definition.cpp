/*
 * function-definition.cpp: [dcl.fct.def.general] Function definitions.
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator requires-clause function-body
 *     function-body:
 *         ctor-initializer_opt compound-statement
 *         function-try-block
 *         = default ;
 *         = delete ;
 */
#include "declarations.h"
#include "../basic/main-function.h"
#include "../statement/statements.h"

namespace cplusplus::sema2
{

Analysed<Function>
DeclarationRules::function_definition(syntax::FunctionDefinition written)
{
    if (written.attribute_specifier_seq())
        return context.not_yet(written.attribute_specifier_seq(),
                               "dcl.attr.grammar", "an attribute");
    if (written.virt_specifier_seq())
        return context.not_yet(written.virt_specifier_seq(), "class.mem",
                               "a virt-specifier-seq");
    if (written.requires_clause())
        return context.not_yet(written.requires_clause(), "temp.pre",
                               "a requires-clause");
    if (!written.decl_specifier_seq())
        return context.not_yet(written, "class.ctor",
                               "a function definition without "
                               "decl-specifiers");

    auto return_type = decl_specifier_seq(written.decl_specifier_seq());
    auto declarator = function_declarator(written.declarator());
    if (!return_type || !declarator)
        return none_value;

    /* [basic.start.main] */
    MainFunction main(context);
    bool is_main = main.names(declarator->name);
    if (is_main && !main.check_return_type(declarator->name, *return_type))
        return none_value;

    auto body = function_body(written.function_body(), *return_type);
    if (!body)
        return none_value;
    return context.define_function(declarator->name, *return_type, *body,
                                   is_main);
}

Analysed<Statement>
DeclarationRules::function_body(syntax::FunctionBody written, Type return_type)
{
    if (written.defaulted())
        return context.not_yet(written, "dcl.fct.def.default",
                               "an explicitly-defaulted definition");
    if (written.deleted())
        return context.not_yet(written, "dcl.fct.def.delete",
                               "a deleted definition");
    if (written.unparsed())
        return context.not_yet(written, "class.mem",
                               "a member function's body");
    if (written.try_handlers())
        return context.not_yet(written, "except.pre", "a function-try-block");
    if (written.ctor_initializer())
        return context.not_yet(written.ctor_initializer(), "class.base.init",
                               "a ctor-initializer");

    /* [basic.scope.param]/1: the body is in the function parameter scope */
    FunctionScope scope(context, return_type);
    StatementRules statements(context);
    return statements.compound_statement(
        syntax::CompoundStatement(written.compound_statement()));
}

} // namespace cplusplus::sema2
