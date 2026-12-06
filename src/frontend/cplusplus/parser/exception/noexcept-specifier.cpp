/*
 * noexcept-specifier.cpp: [except.spec] Exception specifications, as far as a
 * declarator needs them.
 *
 *     noexcept-specifier:
 *         noexcept ( constant-expression )
 *         noexcept
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{

node_index parser::noexcept_specifier()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    flag_set greater(greater_is_operator, true);
    size_t mark = begin_node();
    token_index first = position;
    add_token();
    if (accept(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
        constant_expression();
        if (failed())
            return 0;
        if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
            return expected("')' to close the noexcept-specifier",
                            "except.spec");
    }
    return finish_node(syntax_kind::noexcept_specifier, mark, first);
}

/*
 * C++14's [except.spec]/1:
 *
 *     dynamic-exception-specification:
 *         throw ( type-id-list_opt )
 *
 *     type-id-list:
 *         type-id ..._opt
 *         type-id-list , type-id ..._opt
 *
 * [diff.cpp14.except]/1: C++17 removed it, keeping throw ( ) as a
 * noexcept-specifier ("Remove dynamic exception specifications", P0003R5), and
 * [diff.cpp17.except]/1: C++20 removed that too ("Remove throw()
 * exception specification"), which clang still accepts in every edition,
 * without a diagnostic.  Other dynamic-exception-specifications are
 * parsed in every edition; the analysis diagnoses them as clang does
 * (semantic_analysis::dynamic_exception_types); throw ( ... ) is
 * Microsoft's in every edition.  C++03 has no pack expansion: the
 * ... after a type-id is C++11's (variadic templates, P7's). [impl.clang]
 */
node_index parser::dynamic_exception_specification()
{
    size_t mark = begin_node();
    token_index first = position;
    const implementation_defined_behavior &b = tokens.files.behavior;
    bool empty = at(preprocessing_op_or_punc::LEFT_PARENTHESIS, 1) &&
                 at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, 2);
    /* throw ( ... ): Microsoft's, which clang parses in every edition and
       the analysis treats as any other dynamic specification */
    bool any = at(preprocessing_op_or_punc::LEFT_PARENTHESIS, 1) &&
               at(preprocessing_op_or_punc::ELLIPSIS, 2) &&
               at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, 3);
    if (!b.has(language_feature::dynamic_exception_specifications) && empty) {
        /* [diff.cpp17.except]/1: throw ( ) still means noexcept(true) */
        add_token(); /* throw */
        add_token(); /* ( */
        add_token(); /* ) */
        return finish_node(syntax_kind::noexcept_specifier, mark, first);
    }
    add_token(); /* throw */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after throw", "except.spec");
    if (any)
        add_token(); /* ... */
    else if (collecting_members &&
             !at(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        /* [class.mem]/6 (C++14's /2 names the exception-specification): a
           complete-class context, so a type-id may name a member a later
           declaration makes; the first pass over the member-specification
           only skips it, the second reads it with the class complete */
        static const preprocessing_op_or_punc none[] = {
            preprocessing_op_or_punc::RIGHT_PARENTHESIS};
        unparsed_until(none, 1);
    } else if (!at(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        /* ... in the second pass the class is complete */
        struct complete_when_member {
            declared_names &names;
            unsigned count;
            ~complete_when_member()
            {
                names.complete_contexts -= count;
            }
        } complete{.names = names, .count = 0};
        if (member_declarator_context) {
            complete.count = 1;
            names.complete_contexts++;
        }
        size_t list_mark = begin_node();
        token_index list_first = position;
        unsigned count = 0;
        for (;;) {
            type_id();
            if (failed())
                return 0;
            if (at(preprocessing_op_or_punc::ELLIPSIS))
                return beyond_this_step(); /* a pack expansion: P7 */
            count++;
            if (!accept(preprocessing_op_or_punc::COMMA))
                break;
        }
        if (count > 1)
            finish_node(syntax_kind::type_id_list, list_mark, list_first);
    }
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to close the dynamic-exception-specification",
                        "except.spec");
    return finish_node(syntax_kind::dynamic_exception_specification, mark,
                       first);
}

} // namespace cplusplus
