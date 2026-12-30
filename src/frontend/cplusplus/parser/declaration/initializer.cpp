/*
 * initializer.cpp: [dcl.init] Initializers.
 *
 *     initializer:
 *         brace-or-equal-initializer
 *         ( expression-list )
 *
 *     brace-or-equal-initializer:
 *         = initializer-clause
 *         braced-init-list
 *
 * [dcl.init]/1: "The process of initialization described in this subclause
 * applies to all initializations regardless of syntactic context,
 * including the initialization of a function parameter, the initialization
 * of a return value, or when an initializer follows a declarator."
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * initializer_opt: nothing (0, no failure) when no initializer starts
 * here.  A braced-init-list passes through as its own node.
 */
NodeIndex Parser::initializer()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(PreprocessingOpOrPunc::Equal)) {
        add_token();
        initializer_clause();
        if (failed())
            return 0;
        return finish_node(SyntaxKind::BraceOrEqualInitializer, mark, first);
    }
    if (at(PreprocessingOpOrPunc::LeftBrace)) {
        if (list_initialization_missing())
            return 0;
        return braced_init_list();
    }
    if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
        add_token();
        if (at(PreprocessingOpOrPunc::RightParenthesis))
            return expected("an expression-list in the initializer",
                            "dcl.init");
        expression_list();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' to close the initializer", "dcl.init");
        return finish_node(SyntaxKind::Initializer, mark, first);
    }
    return 0;
}

/*
 * N2672: list-initialization is C++11's.  Before it a braced list is only
 * the initializer-clause of an aggregate's initializer (= { ... }, and the
 * lists nested in one); anywhere else (T x{...}, T{...}, new T{...}, an
 * argument, a default argument, the right operand of an assignment) it is
 * a syntax error, as clang's ("expected expression", "expected '(' for
 * function-style cast or type construction"; [impl.clang] only return
 * {...} and a for-range-initializer it reads as C++11's, the first with a
 * warning).
 */
bool Parser::list_initialization_missing()
{
    if (!at(PreprocessingOpOrPunc::LeftBrace) ||
        tokens.files.behavior.has(LanguageFeature::ListInitialization))
        return false;
    violates("a braced-init-list only as the initializer-clause of = before "
             "C++11",
             "dcl.init", position);
    return true;
}

/*
 *     initializer-clause:
 *         assignment-expression
 *         braced-init-list
 *
 *     expr-or-braced-init-list:
 *         expression
 *         braced-init-list
 *
 * Both alternatives pass their operand on.
 */
NodeIndex Parser::initializer_clause()
{
    if (at(PreprocessingOpOrPunc::LeftBrace))
        return braced_init_list();
    return assignment_expression();
}

/*
 *     braced-init-list:
 *         { initializer-list ,_opt }
 *         { designated-initializer-list ,_opt }
 *         { }
 *
 * [dcl.init.list]/1: "List-initialization is initialization of an object
 * or reference from a braced-init-list. ... An initializer list may be
 * empty."  A '.' begins a designator, and nothing else in an
 * initializer-clause does, so the first token says which list it is.
 */
NodeIndex Parser::braced_init_list()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    NestingLevel level(*this);
    if (!nesting_within_limit("an initializer nested no deeper than this "
                              "implementation's limit"))
        return 0;
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* { */
    if (!at(PreprocessingOpOrPunc::RightBrace)) {
        if (gnu_initializer_list_needed()) {
            /* [ext:gnu_designated_initializers] */
            gnu_initializer_list();
        } else if (at(PreprocessingOpOrPunc::Dot)) {
            /* P0329R4 (C++20); before it [ext.clang] C99's designators,
               clang's extension: P9 */
            if (!tokens.files.behavior.has(
                    LanguageFeature::DesignatedInitializers))
                return beyond_this_step();
            designated_initializer_list();
        } else {
            initializer_list(true);
        }
        if (failed())
            return 0;
        accept(PreprocessingOpOrPunc::Comma);
    }
    if (!accept(PreprocessingOpOrPunc::RightBrace)) {
        if (!failed())
            failure.unclosed_list = at(PreprocessingOpOrPunc::Semicolon);
        return expected("'}' to close the braced-init-list", "dcl.init");
    }
    return finish_node(SyntaxKind::BracedInitList, mark, first);
}

/*
 *     initializer-list:
 *         initializer-clause ..._opt
 *         initializer-list , initializer-clause ..._opt
 *
 * The clauses of the list are one node's children; a list of one clause
 * passes it on.  In braces, a ',' before the '}' is the braced-init-list's.
 * The ... of a pack expansion ([temp.variadic]) is P7's.
 */
NodeIndex Parser::initializer_list(bool in_braces)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    unsigned count = 0;
    NodeIndex n = 0;
    bool expansion = false;
    for (;;) {
        /* [ext.clang] C99's designators in C++: an initializer-list that
           mixes clauses with designators, the array designator [n] = (a
           '[' whose group no '=' follows begins a lambda-expression): P9 */
        if (in_braces && (at(PreprocessingOpOrPunc::Dot) ||
                          (at(PreprocessingOpOrPunc::LeftBracket) &&
                           at(PreprocessingOpOrPunc::Equal, group_end(0)))))
            return beyond_this_step();
        if (!in_braces && list_initialization_missing())
            return 0;
        n = initializer_clause();
        if (failed())
            return 0;
        /* [temp.variadic]/5: a pack expansion, the ... the list's child
           after its clause */
        if (accept(PreprocessingOpOrPunc::Ellipsis))
            expansion = true;
        count++;
        if (!at(PreprocessingOpOrPunc::Comma))
            break;
        if (in_braces && at(PreprocessingOpOrPunc::RightBrace, 1))
            break;
        add_token();
    }
    if (count < 2 && !expansion)
        return n;
    return finish_node(SyntaxKind::InitializerList, mark, first);
}

/*
 *     designated-initializer-list:
 *         designated-initializer-clause
 *         designated-initializer-list , designated-initializer-clause
 *
 *     designated-initializer-clause:
 *         designator brace-or-equal-initializer
 *
 *     designator:
 *         . identifier
 *
 * As for initializer-list, a list of one clause passes it on and the ','
 * before the '}' is the braced-init-list's.
 */
NodeIndex Parser::designated_initializer_list()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    unsigned count = 0;
    NodeIndex n = 0;
    for (;;) {
        size_t clause_mark = begin_node();
        TokenIndex clause_first = position;
        if (!at(PreprocessingOpOrPunc::Dot))
            /* [ext.clang] a clause without a designator after one with
               (C99's mixture, which clang accepts with a warning), or its
               array designator [n] =: the grammar has no such list.  P9 */
            return beyond_this_step();
        add_token();
        if (!at_identifier())
            return expected("an identifier after '.'", "dcl.init");
        add_token();
        finish_node(SyntaxKind::Designator, clause_mark, clause_first);
        if (at(PreprocessingOpOrPunc::Dot) ||
            at(PreprocessingOpOrPunc::LeftBracket))
            /* [ext.clang] C99's nested designator .a.b = and .a[n] =: P9 */
            return beyond_this_step();
        if (at(PreprocessingOpOrPunc::Equal)) {
            size_t initializer_mark = begin_node();
            TokenIndex initializer_first = position;
            add_token();
            initializer_clause();
            if (failed())
                return 0;
            finish_node(SyntaxKind::BraceOrEqualInitializer, initializer_mark,
                        initializer_first);
        } else if (at(PreprocessingOpOrPunc::LeftBrace)) {
            braced_init_list();
            if (failed())
                return 0;
        } else {
            return expected("a brace-or-equal-initializer after the "
                            "designator",
                            "dcl.init");
        }
        n = finish_node(SyntaxKind::DesignatedInitializerClause, clause_mark,
                        clause_first);
        count++;
        if (!at(PreprocessingOpOrPunc::Comma) ||
            at(PreprocessingOpOrPunc::RightBrace, 1))
            break;
        add_token();
    }
    if (count < 2)
        return n;
    return finish_node(SyntaxKind::DesignatedInitializerList, mark, first);
}

} // namespace cplusplus

} // extern "C++"
