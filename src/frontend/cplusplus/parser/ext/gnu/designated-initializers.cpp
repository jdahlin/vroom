/*
 * designated-initializers.cpp: [ext:gnu_designated_initializers] (GCC
 * manual 6.29, Designated Initializers): C99's designators (C17 6.7.9),
 * which GCC and clang take in C++ beyond C++20's designated-initializer-list
 * ([dcl.init]/1: a list of ". identifier" clauses only), with GNU's ranges
 * and its obsolete "fieldname:":
 *
 *     braced-init-list:
 *         { gnu-initializer-list ,_opt }
 *
 *     gnu-initializer-list:
 *         gnu-designation_opt initializer-clause
 *         gnu-initializer-list , gnu-designation_opt initializer-clause
 *
 *     gnu-designation:
 *         gnu-designator-list =
 *         gnu-designator-list
 *         identifier :
 *
 *     gnu-designator-list:
 *         designator
 *         gnu-designator-list designator
 *
 *     designator:
 *         [ constant-expression ]
 *         [ constant-expression ... constant-expression ]
 *
 * A gnu-designator-list without = only before a braced-init-list (C++20's
 * ".a{1}").  A braced-init-list is one of these when the standard's lists
 * cannot have it: a designator in an edition before C++20, a designator
 * other than ". identifier", more than one designator, or clauses with and
 * without one.  A '[' begins a designator when =, '.' or '[' follows its
 * group (otherwise a lambda-expression's lambda-introducer).
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* the designators of a clause at `ahead`: how many tokens they take (0: no
   designation), whether they are only C++20's ". identifier" */
static unsigned designation_length(Parser &p, unsigned ahead, bool &standard)
{
    standard = true;
    if (p.at_identifier(ahead) &&
        p.at(PreprocessingOpOrPunc::Colon, ahead + 1)) {
        standard = false;
        return 2;
    }
    unsigned k = ahead, count = 0;
    for (;;) {
        if (p.at(PreprocessingOpOrPunc::Dot, k) && p.at_identifier(k + 1)) {
            k += 2;
        } else if (p.at(PreprocessingOpOrPunc::LeftBracket, k)) {
            unsigned end = p.group_end(k);
            if (!count && !p.at(PreprocessingOpOrPunc::Equal, end) &&
                !p.at(PreprocessingOpOrPunc::Dot, end) &&
                !p.at(PreprocessingOpOrPunc::LeftBracket, end))
                return 0; /* a lambda-introducer */
            standard = false;
            k = end;
        } else {
            break;
        }
        count++;
    }
    if (count > 1)
        standard = false;
    return k - ahead;
}

/* at the first token after a braced-init-list's '{' */
bool Parser::gnu_initializer_list_needed()
{
    if (!tokens.files.behavior.has(Extension::GnuDesignatedInitializers))
        return false;
    bool designated = false, plain = false, standard_only = true;
    bool closed = false;
    for (unsigned k = 0; !closed;) {
        bool standard = true;
        unsigned length = designation_length(*this, k, standard);
        if (length) {
            designated = true;
            standard_only = standard_only && standard;
        } else {
            plain = true;
        }
        /* to the clause's end: a ',' or the '}' outside brackets */
        k += length;
        constexpr OperatorSet sought =
            TokenStream::brackets |
            operator_set({PreprocessingOpOrPunc::Comma});
        while (!closed) {
            k = tokens.next_of(position + k, sought).index() - position.index();
            if (at(PreprocessingOpOrPunc::Comma, k))
                break;
            if (peek(k).kind == TokenKind::EndOfFile ||
                at(PreprocessingOpOrPunc::RightBrace, k)) {
                closed = true;
            } else {
                unsigned end = group_end(k);
                if (end == k)
                    end++;
                k = end;
            }
        }
        k++;
        if (at(PreprocessingOpOrPunc::RightBrace, k))
            closed = true;
    }
    if (!designated)
        return false;
    return plain || !standard_only ||
           !tokens.files.behavior.has(LanguageFeature::DesignatedInitializers);
}

NodeIndex Parser::gnu_initializer_list()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    for (;;) {
        size_t designation_mark = begin_node();
        TokenIndex designation_first = position;
        bool designation = false;
        if (at_identifier() && at(PreprocessingOpOrPunc::Colon, 1)) {
            add_token();
            add_token();
            designation = true;
        } else {
            for (;;) {
                size_t designator_mark = begin_node();
                TokenIndex designator_first = position;
                if (at(PreprocessingOpOrPunc::Dot) && at_identifier(1)) {
                    add_token();
                    add_token();
                } else if (at(PreprocessingOpOrPunc::LeftBracket) &&
                           (designation ||
                            at(PreprocessingOpOrPunc::Equal, group_end(0)) ||
                            at(PreprocessingOpOrPunc::Dot, group_end(0)) ||
                            at(PreprocessingOpOrPunc::LeftBracket,
                               group_end(0)))) {
                    add_token();
                    constant_expression();
                    if (failed())
                        return 0;
                    if (accept(PreprocessingOpOrPunc::Ellipsis)) {
                        constant_expression();
                        if (failed())
                            return 0;
                    }
                    if (!accept(PreprocessingOpOrPunc::RightBracket))
                        return expected("']' to close the designator",
                                        "ext.gnu");
                } else {
                    break;
                }
                finish_node(SyntaxKind::Designator, designator_mark,
                            designator_first);
                designation = true;
            }
            if (designation) {
                if (!accept(PreprocessingOpOrPunc::Equal) &&
                    !at(PreprocessingOpOrPunc::LeftBrace))
                    return expected("'=' or a braced-init-list after the "
                                    "designator",
                                    "ext.gnu");
            }
        }
        if (designation)
            finish_node(SyntaxKind::GnuDesignation, designation_mark,
                        designation_first);
        initializer_clause();
        if (failed())
            return 0;
        if (!at(PreprocessingOpOrPunc::Comma) ||
            at(PreprocessingOpOrPunc::RightBrace, 1))
            break;
        add_token();
    }
    return finish_node(SyntaxKind::GnuInitializerList, mark, first);
}

} // namespace cplusplus

} // extern "C++"
