/*
 * try-block.cpp: [except.pre] Exception handling: the try-block and its
 * handlers.
 *
 *     try-block:
 *         try compound-statement handler-seq
 *
 *     function-try-block:
 *         try ctor-initializer_opt compound-statement handler-seq
 *
 *     handler-seq:
 *         handler handler-seq_opt
 *
 *     handler:
 *         catch ( exception-declaration ) compound-statement
 *
 *     exception-declaration:
 *         attribute-specifier-seq_opt type-specifier-seq declarator
 *         attribute-specifier-seq_opt type-specifier-seq abstract-declarator_opt
 *         ...
 *
 * [stmt.pre]/1 makes the try-block a statement; the function-try-block is
 * a function-body's (function-definition.cpp).  [basic.scope.block]/1:
 * "Each ... handler ... introduces a block scope that includes that
 * statement or handler", so the exception-declaration's name is declared
 * in a scope around the handler's compound-statement.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::try_block()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* try */
    if (!at(PreprocessingOpOrPunc::LeftBrace))
        return expected("'{' to begin the try-block's compound-statement",
                        "except.pre");
    compound_statement();
    if (failed())
        return 0;
    handler_seq();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::TryBlock, mark, first);
}

/* one handler or more; one alone passes through */
NodeIndex Parser::handler_seq()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (!at(StandardKeyword::Catch))
        return expected("a handler (catch) after the compound-statement",
                        "except.pre");
    unsigned count = 0;
    while (at(StandardKeyword::Catch)) {
        handler();
        if (failed())
            return 0;
        count++;
    }
    if (count == 1)
        return 0;
    return finish_node(SyntaxKind::HandlerSeq, mark, first);
}

NodeIndex Parser::handler()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* catch */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after catch", "except.pre");
    DeclarativeRegion scope(names, ScopeKind::Block);
    exception_declaration();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to close the exception-declaration", "except.pre");
    if (!at(PreprocessingOpOrPunc::LeftBrace))
        return expected("'{' to begin the handler's compound-statement",
                        "except.pre");
    compound_statement();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::Handler, mark, first);
}

/*
 * A type-specifier-seq, so no storage class or other decl-specifier
 * ([dcl.type]/1), then a declarator or an abstract-declarator: whether it
 * declares a name is the declarator's to say ([dcl.name]/1: an
 * abstract-declarator is a declarator without the declarator-id).
 */
NodeIndex Parser::exception_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (accept(PreprocessingOpOrPunc::Ellipsis))
        return finish_node(SyntaxKind::ExceptionDeclaration, mark, first);
    attribute_specifier_seq();
    if (failed())
        return 0;
    DeclSpecifierFacts specifiers;
    specifiers.type_specifier_seq = true;
    specifiers.definitions_parsed = true;
    specifiers.only_type = true;
    /* (the list of [temp.res]/5 has no exception-declaration) */
    specifiers.implicit_typename = !names.within_template();
    decl_specifier_seq(specifiers, true);
    if (failed())
        return 0;
    if (!specifiers.node)
        return expected("a type-specifier-seq", "except.pre");
    if (!at(PreprocessingOpOrPunc::RightParenthesis)) {
        DeclaratorFacts facts;
        declarator(DeclaratorForm::Either, facts);
        if (failed())
            return 0;
        if (facts.name && !facts.qualified_id)
            names.declare(facts.name, NameKind::Other);
    }
    return finish_node(SyntaxKind::ExceptionDeclaration, mark, first);
}

} // namespace cplusplus

} // extern "C++"
