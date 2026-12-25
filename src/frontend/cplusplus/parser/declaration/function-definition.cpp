/*
 * function-definition.cpp: [dcl.fct.def.general] Function definitions: the
 * function-body.  The function-definition itself is parsed with the
 * simple-declaration it shares its beginning with (simple-declaration.cpp).
 *
 *     function-body:
 *         ctor-initializer_opt compound-statement
 *         function-try-block
 *         = default ;
 *         = delete ;
 *
 * [basic.scope.param]/1: the parameters' potential scope goes on through
 * the compound-statement ("If the nearest enclosing function declarator is
 * not the declarator of a function definition, the potential scope ends at
 * the end of that function declarator"), the ctor-initializer's included
 * ([class.base.init]), and into a function-try-block's handlers.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "common/span.h"

namespace cplusplus
{

/*
 * [dcl.fct.def.default]/1: "A function that is explicitly defaulted shall
 * (1.1) be a special member function or a comparison operator function
 * ([over.binary]), and (1.2) not have default arguments."  What the
 * declarator-id alone shows: a special member function is a constructor
 * (the class's name, [class.ctor]/1), a destructor (~), a copy or move
 * assignment operator (operator=); a comparison operator function is
 * operator==, !=, <, >, <=, >= or <=> (C++20's P0515R3 and P0905R1; in an
 * earlier edition a later edition's).  Any other identifier, operator or
 * conversion function cannot be defaulted.  Whether a constructor or
 * operator= is a special member function depends on its parameters'
 * types: a semantic rule.
 */
void Parser::defaultable_declarator(const DeclaratorFacts &declarator,
                                    bool member)
{
    /* (sema2 says it of the function, which is declared all the same) */
    if (!declarator.has_id || declarator.qualified_id ||
        tokens.files.behavior.sema2)
        return;
    TokenIndex at_id = declarator.id_first;
    if (declarator.name) {
        if (member && declarator.name == member_class_name)
            return;
        violates("only a special member function or a comparison operator "
                 "function is explicitly defaulted",
                 "dcl.fct.def.default", at_id);
        return;
    }
    if (keyword_of(tokens[at_id]) != StandardKeyword::Operator)
        return; /* ~ class-name: a destructor */
    static const auto comparisons = std::to_array<const PreprocessingOpOrPunc>(
        {PreprocessingOpOrPunc::EqualEqual,
         PreprocessingOpOrPunc::ExclamationEqual, PreprocessingOpOrPunc::Less,
         PreprocessingOpOrPunc::Greater, PreprocessingOpOrPunc::LessEqual,
         PreprocessingOpOrPunc::GreaterEqual,
         PreprocessingOpOrPunc::Spaceship});
    const Token &op = tokens[at_id + 1];
    if (is_operator(op, PreprocessingOpOrPunc::Equal) ||
        /* (++ and --: analysis's to reject, keeping the function) */
        is_operator(op, PreprocessingOpOrPunc::PlusPlus) ||
        is_operator(op, PreprocessingOpOrPunc::MinusMinus))
        return;
    for (PreprocessingOpOrPunc c : comparisons) {
        if (!is_operator(op, c))
            continue;
        if (!tokens.files.behavior.has(
                LanguageFeature::ThreeWayComparisonOperator))
            beyond_this_step();
        return;
    }
    violates("only a special member function or a comparison operator "
             "function is explicitly defaulted",
             "dcl.fct.def.default", at_id);
}

/*
 * [dcl.fct.def.general]/1's function-body, and before C++26
 * [ext:clang_deleted_function_message]:
 *
 *     function-body:
 *         = delete ( string-literal ) ;
 */
NodeIndex Parser::function_body(const DeclaratorFacts &declarator, bool member)
{
    /* [temp.res]/4: a member-declaration's parameters assume
       typename, not those of a declaration in its body (in a block,
       E e(UP::f()); is a variable: UP::f no type without typename) */
    FlagSet implicit(parameters_implicit_typename, false);
    size_t mark = begin_node();
    TokenIndex first = position;
    bool function_try = at(StandardKeyword::Try);
    if (member && collecting_members &&
        (at(PreprocessingOpOrPunc::LeftBrace) ||
         at(PreprocessingOpOrPunc::Colon) || function_try)) {
        /* a complete-class context: the first pass over the
           member-specification (member-declaration.cpp) keeps it as its tokens,
           a ctor-initializer's up to the compound-statement, which follows a
           mem-initializer's ')' or '}' (or its '...'), and a
           function-try-block's handlers */
        if (function_try)
            consume();
        if (at(PreprocessingOpOrPunc::Colon)) {
            consume();
            while (!at_end() && !at(PreprocessingOpOrPunc::Semicolon)) {
                bool after_group =
                    is_operator(tokens[position - 1],
                                PreprocessingOpOrPunc::RightParenthesis) ||
                    is_operator(tokens[position - 1],
                                PreprocessingOpOrPunc::RightBrace) ||
                    is_operator(tokens[position - 1],
                                PreprocessingOpOrPunc::Ellipsis);
                if (at(PreprocessingOpOrPunc::LeftBrace) && after_group)
                    break;
                if (at(PreprocessingOpOrPunc::RightBrace) ||
                    at(PreprocessingOpOrPunc::RightParenthesis))
                    break;
                unsigned end = group_end(0);
                if (end)
                    position += end;
                else
                    consume();
            }
        }
        if (at(PreprocessingOpOrPunc::LeftBrace))
            position += group_end(0);
        while (function_try && at(StandardKeyword::Catch)) {
            consume();
            if (at(PreprocessingOpOrPunc::LeftParenthesis))
                position += group_end(0);
            if (at(PreprocessingOpOrPunc::LeftBrace))
                position += group_end(0);
        }
        add(tree.make(SyntaxKind::Unparsed, {}, first, position));
        NodeIndex n = finish_node(SyntaxKind::FunctionBody, mark, first);
        if (deferring)
            defer(DeferredKind::FunctionBody, n, first,
                  declarator.has_parameters, declarator.parameters);
        return n;
    }
    if (at(PreprocessingOpOrPunc::LeftBrace) ||
        at(PreprocessingOpOrPunc::Colon) || function_try) {
        /* in a class, a complete-class context ([class.mem]/6) */
        unsigned contexts = names.complete_contexts;
        if (member)
            names.complete_contexts++;
        ScopeIndex enclosing = names.current();
        if (declarator.has_parameters)
            names.reenter(declarator.parameters);
        if (function_try)
            add_token(); /* try */
        if (at(PreprocessingOpOrPunc::Colon))
            ctor_initializer();
        if (!failed()) {
            if (at(PreprocessingOpOrPunc::LeftBrace))
                compound_statement();
            else
                expected("'{' to begin the function-body",
                         "dcl.fct.def.general");
        }
        /* [except.handle]/11: "The scope and lifetime of the parameters
           of a function or constructor extend into the handlers of a
           function-try-block." */
        if (function_try && !failed())
            handler_seq();
        names.reenter(enclosing);
        names.complete_contexts = contexts;
        if (failed())
            return 0;
        /* function-body: function-try-block passes it through */
        if (function_try)
            return finish_node(SyntaxKind::FunctionTryBlock, mark, first);
    } else {
        if (at(StandardKeyword::Default, 1)) {
            defaultable_declarator(declarator, member);
            if (failed())
                return 0;
        }
        add_token(); /* = */
        bool deleted = at(StandardKeyword::Delete);
        add_token(); /* default or delete */
        /* C++26's
               = delete deleted-function-message_opt ;   (P2573R2)
           with deleted-function-message: ( string-literal ); in an earlier
           edition [ext:clang_deleted_function_message] (above) */
        const ImplementationDefinedBehavior &b = tokens.files.behavior;
        if (deleted && at(PreprocessingOpOrPunc::LeftParenthesis) &&
            (b.has(LanguageFeature::DeletedFunctionMessage) ||
             b.has(Extension::ClangDeletedFunctionMessage))) {
            add_token();
            if (peek().literal != LiteralKind::StringLiteral)
                return expected("a string-literal", "dcl.fct.def.delete");
            add_token();
            if (!accept(PreprocessingOpOrPunc::RightParenthesis))
                return expected("')'", "dcl.fct.def.delete");
        }
        if (!accept(PreprocessingOpOrPunc::Semicolon))
            return expected("';' after the function-body",
                            "dcl.fct.def.general");
    }
    return finish_node(SyntaxKind::FunctionBody, mark, first);
}

} // namespace cplusplus
