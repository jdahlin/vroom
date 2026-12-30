/*
 * statement.cpp: [stmt.pre] Statements: preamble.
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
 *
 *     init-statement:
 *         expression-statement
 *         simple-declaration
 *
 *     condition:
 *         expression
 *         attribute-specifier-seq_opt decl-specifier-seq declarator brace-or-equal-initializer
 *
 * [stmt.pre]/1: "The optional attribute-specifier-seq appertains to the
 * respective statement": with one, the statement is a statement node of
 * the attributes and the alternative; without, the alternative passes
 * through.  try-block is try-block.cpp's.
 */
module;

#include <stddef.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {
#include "ambiguity-resolution.h"

namespace cplusplus
{
namespace
{

/* [impl.clang]: whether the attributes in tokens [first, end) are all of how
   the calls in a statement are inlined, which any statement takes */
bool only_of_calls(const Parser &p, TokenIndex first, TokenIndex end)
{
    for (TokenIndex i = first; i < end; i++) {
        if (p.tokens[i].kind != TokenKind::Identifier)
            continue;
        OwnedBuffer spelling;
        p.tokens.spelling(i, spelling.get());
        std::string_view name(spelling.data(), spelling.size());
        if (name.size() > 4 && name.starts_with("__") && name.ends_with("__")) {
            name.remove_prefix(2);
            name.remove_suffix(2);
        }
        if (name != "clang" && name != "gnu" && name != "noinline" &&
            name != "always_inline" && name != "nomerge")
            return false;
    }
    return true;
}

/* attribute-specifier-seq_opt and the alternative parse() parses: a
   statement node when there are attributes */
template <class Alternative>
NodeIndex with_attributes(Parser &p, Alternative parse)
{
    size_t mark = p.begin_node();
    TokenIndex first = p.position;
    NodeIndex attributes = p.attribute_specifier_seq();
    if (p.failed())
        return {};
    /* [ext.gnu] clang takes GCC's attributes before a declaration, a label,
       an expression statement, a null statement or a loop (code_align);
       before another statement with substatements the attribute does not
       apply to it ("'code_align' attribute only applies to ..."), an
       error whichever the attribute but those of the calls in it */
    if (attributes && has_gnu_attribute(p.tree, attributes) &&
        !only_of_calls(p, first, p.position) &&
        (p.at(PreprocessingOpOrPunc::LeftBrace) || p.at(StandardKeyword::If) ||
         p.at(StandardKeyword::Switch) || p.at(StandardKeyword::Try)))
        return p.violates("GCC's attributes only before a declaration, a "
                          "label, a loop, or an expression or null statement",
                          "ext.gnu", first);
    NodeIndex n = parse();
    if (p.failed())
        return {};
    if (!attributes)
        return n;
    return p.finish_node(SyntaxKind::Statement, mark, first);
}

/* whether the decl-specifiers in tokens [first, end) are type-specifiers
   or constexpr; *other is where the first that is not one is.  The tokens
   of a class-specifier's or enum-specifier's braces are not
   decl-specifiers of the sequence. */
bool type_specifiers_or_constexpr(Parser &p, TokenIndex first, TokenIndex end,
                                  TokenIndex *other)
{
    unsigned depth = 0;
    for (TokenIndex i = first; i < end; i++) {
        const Token &t = p.tokens[i];
        if (closing_bracket(t) != PreprocessingOpOrPunc::Count) {
            depth++;
            continue;
        }
        if (is_closing_bracket(t)) {
            depth--;
            continue;
        }
        if (depth)
            continue;
        switch (p.keyword_of(t)) {
        case StandardKeyword::Static:
        case StandardKeyword::ThreadLocal:
        case StandardKeyword::Extern:
        case StandardKeyword::Mutable:
        case StandardKeyword::Typedef:
        case StandardKeyword::Consteval:
        case StandardKeyword::Constinit:
        case StandardKeyword::Inline:
        case StandardKeyword::Friend:
        case StandardKeyword::Virtual:
        case StandardKeyword::Explicit:
        case StandardKeyword::Register:
            *other = i;
            return false;
        default:
            break;
        }
    }
    return true;
}
} // namespace

ParenthesizedParts scan_parenthesized(Parser &p)
{
    ParenthesizedParts parts;
    unsigned depth = 0, conditionals = 0;
    constexpr OperatorSet outside =
        TokenStream::brackets | operator_set({PreprocessingOpOrPunc::Semicolon,
                                              PreprocessingOpOrPunc::Question,
                                              PreprocessingOpOrPunc::Colon});
    for (TokenIndex i = p.position;; i++) {
        OperatorSet sought = outside;
        if (depth)
            sought = TokenStream::brackets;
        i = p.tokens.next_of(i, sought);
        const Token &t = p.tokens[i];
        if (t.kind == TokenKind::EndOfFile)
            break;
        if (closing_bracket(t) != PreprocessingOpOrPunc::Count) {
            depth++;
        } else if (is_closing_bracket(t)) {
            if (!depth)
                break;
            depth--;
        } else if (is_operator(t, PreprocessingOpOrPunc::Semicolon)) {
            parts.semicolons++;
            parts.range_colon = false;
            conditionals = 0;
        } else if (is_operator(t, PreprocessingOpOrPunc::Question)) {
            conditionals++;
        } else if (is_operator(t, PreprocessingOpOrPunc::Colon)) {
            if (conditionals)
                conditionals--;
            else
                parts.range_colon = true;
        }
    }
    return parts;
}

/*
 * Which alternative a statement is follows from its first token after an
 * attribute-specifier-seq, except for expression-statement and
 * declaration-statement: [stmt.ambig] (ambiguity-resolution.h).  The attributes
 * of a declaration-statement are its block-declaration's, which parses them.
 */
NodeIndex Parser::statement_alternative()
{
    NestingLevel level(*this);
    if (!nesting_within_limit("a statement nested no deeper than this "
                              "implementation's limit"))
        return {};
    unsigned after = attribute_specifier_seq_end(0);
    StandardKeyword k = keyword_of(peek(after));
    if ((at_identifier(after) && at(PreprocessingOpOrPunc::Colon, after + 1)) ||
        k == StandardKeyword::Case ||
        (k == StandardKeyword::Default &&
         at(PreprocessingOpOrPunc::Colon, after + 1)))
        return labeled_statement();
    /* [ext:gnu_asm_statements] a statement; elsewhere the standard's
       asm-declaration (a block-declaration) */
    if (k == StandardKeyword::Asm && !after && has(Extension::GnuAsmStatements))
        return gnu_asm_statement();
    /* [ext:gnu_local_labels] */
    if (!after && at(ExtensionKeyword::LocalLabel))
        return gnu_local_label_declaration();
    /* [ext:microsoft_seh] */
    if (!after && at(ExtensionKeyword::SehTry))
        return microsoft_seh_try_statement();
    if (!after && at(ExtensionKeyword::SehLeave))
        return microsoft_seh_leave_statement();
    switch (k) {
    case StandardKeyword::If:
    case StandardKeyword::Switch:
        return with_attributes(*this, [&] { return selection_statement(); });
    case StandardKeyword::While:
    case StandardKeyword::Do:
    case StandardKeyword::For:
        return with_attributes(*this, [&] { return iteration_statement(); });
    case StandardKeyword::Break:
    case StandardKeyword::Continue:
    case StandardKeyword::Return:
    case StandardKeyword::Goto:
        return with_attributes(*this, [&] { return jump_statement(); });
    case StandardKeyword::Try:
        return with_attributes(*this, [&] { return try_block(); });
    /* coroutine-return-statement ([stmt.return.coroutine]) */
    case StandardKeyword::CoReturn:
        return with_attributes(*this,
                               [&] { return coroutine_return_statement(); });
    default:
        break;
    }
    if (at(PreprocessingOpOrPunc::LeftBrace, after))
        return with_attributes(*this, [&] { return compound_statement(); });
    if (at(PreprocessingOpOrPunc::Semicolon, after))
        return with_attributes(*this, [&] { return expression_statement(); });
    /* (a name alone that is no known type: the analysis says what it is) */
    Reading reading = reading_at(after);
    if (reading == Reading::Unknown && name_alone(after))
        reading = Reading::Expression;
    return declaration_or_expression(
        reading, [&] { return block_declaration(); },
        [&] {
            return with_attributes(*this,
                                   [&] { return expression_statement(); });
        });
}

/* a statement at `position`, or how it does not parse and whether that is for
   a name the parser cannot classify */
Optional<NodeIndex> Parser::statement_attempt(FailureState &failed_with)
{
    unsigned level = recovery_level;
    TentativeParse attempt(*this);
    recovery_level = speculation;
    NodeIndex n = statement_alternative();
    recovery_level = level;
    if (!failed()) {
        attempt.commit();
        return n;
    }
    failed_with = failure;
    return none_value;
}

/*
 * [intro.compliance]/2.2: a statement that does not parse gets "at least
 * one diagnostic message", and the statements after it are parsed as if it
 * had parsed (the recovery of doc/PLAN-cxx-parse.md: skipping to the ';' or
 * the matching '}' at that nesting depth).  A statement that uses grammar
 * a later step writes, or names something the parser cannot classify, is
 * kept as its tokens without a diagnostic.
 *
 * Recovery is for the statements of a declaration or statement being
 * parsed for what it is; inside another tentative parse (a reading of an
 * ambiguous construct) a statement's failure is the reading's.
 */
NodeIndex Parser::statement()
{
    if (speculation != recovery_level)
        return statement_alternative();
    TokenIndex first = position;
    FailureState failed_with;
    if (auto n = statement_attempt(failed_with))
        return *n;
    /* ([impl.clang]: a ';' missing before the block's } is reported after the
       expression, which is analysed) */
    if (!nesting_limit_exceeded && !failed_with.beyond_step &&
        failed_with.at > first && !strcmp(failed_with.subclause, "stmt.expr") &&
        is_operator(tokens[failed_with.at],
                    PreprocessingOpOrPunc::RightBrace)) {
        FailureState again;
        without_semicolon = failed_with.at;
        auto n = statement_attempt(again);
        without_semicolon = 0;
        if (n) {
            diagnostics.issue(failed_with.id,
                              tokens.location(failed_with.at - 1))
                << failed_with.expected << failed_with.subclause;
            return *n;
        }
    }
    if (nesting_limit_exceeded) {
        /* [implimits]: the declaration's diagnostic (simple-declaration.cpp) */
        failure = failed_with;
        return {};
    }
    report_fallback(first, failed_with);
    bool ended = false;
    NodeIndex n = unparsed_statement(&ended);
    /* every statement ends with its ';' or the '}' of a compound-statement
       (its own or its last substatement's): one that stops at the '}' of
       the enclosing block, or at the end of the translation unit, is
       erroneous whatever its names are (a label there is P2324R2's) */
    bool unterminated = !ended && !(position > first &&
                                    is_operator(tokens[position - 1],
                                                PreprocessingOpOrPunc::Colon));
    /* (a rule the tokens break whatever the names are is the statement's
       error even when it names something the parser does not know, as for
       a declaration) */
    if (!unterminated && !failed_with.whatever_the_names &&
        failed_with.beyond_step) {
        counters.beyond_step++;
        return n;
    }
    pending.resize(pending.size() - 1);
    tree.truncate(n.index());
    n = tree.make(SyntaxKind::Erroneous, {}, first, position);
    add(n);
    if (failed_with.beyond_step || failed_with.at > position) {
        diagnostics.issue(DiagnosticId::ParseExpected,
                          tokens.location(position))
            << "';' or '}' to end the statement" << "stmt.pre";
        return n;
    }
    diagnostics.issue(failed_with.id, tokens.location(failed_with.at))
        << failed_with.expected << failed_with.subclause;
    return n;
}

/*
 * Where a statement that did not parse ends, found without parsing it:
 * brackets balanced, at its ';' outside them, or at the '}' of a
 * compound-statement that ends it (the substatement of a selection or
 * iteration statement, a compound-statement itself), unless else, catch or
 * the while of a do statement follow.  A '}' outside all brackets is the
 * enclosing compound-statement's.
 */
/* [stmt.pre] */
NodeIndex Parser::unparsed_statement(bool *ended)
{
    *ended = false;
    TokenIndex first = position;
    OwnedArray<PreprocessingOpOrPunc> closers;
    /* a lambda-expression's compound-statement does not end the statement
       ([](){ ... }();) */
    bool lambda = at(PreprocessingOpOrPunc::LeftBracket) &&
                  !at(PreprocessingOpOrPunc::LeftBracket, 1);
    bool do_pending = at(StandardKeyword::Do);
    bool statement_brace = false;
    while (!at_end()) {
        const Token &t = peek();
        bool outside = closers.empty();
        if (outside && is_operator(t, PreprocessingOpOrPunc::RightBrace))
            break;
        if (outside && is_operator(t, PreprocessingOpOrPunc::Semicolon)) {
            consume();
            *ended = true;
            if (at(StandardKeyword::Else) || at(StandardKeyword::Catch))
                continue;
            if (do_pending && at(StandardKeyword::While)) {
                do_pending = false;
                continue;
            }
            break;
        }
        PreprocessingOpOrPunc closing = closing_bracket(t);
        if (closing != PreprocessingOpOrPunc::Count) {
            if (outside && is_operator(t, PreprocessingOpOrPunc::LeftBrace)) {
                const Token &before = tokens[position - 1];
                StandardKeyword k = keyword_of(before);
                statement_brace =
                    position == first ||
                    (is_operator(before,
                                 PreprocessingOpOrPunc::RightParenthesis) &&
                     !lambda) ||
                    k == StandardKeyword::Else || k == StandardKeyword::Do ||
                    k == StandardKeyword::Try ||
                    k == StandardKeyword::Consteval ||
                    is_operator(before, PreprocessingOpOrPunc::Colon) ||
                    (is_operator(before, PreprocessingOpOrPunc::RightBracket) &&
                     position >= first + 2 &&
                     is_operator(tokens[position - 2],
                                 PreprocessingOpOrPunc::RightBracket));
            }
            closers.append(closing);
            consume();
            continue;
        }
        if (is_closing_bracket(t)) {
            PreprocessingOpOrPunc kind =
                preprocessing_op_or_punc_primary(t.op_or_punc);
            size_t i = closers.size();
            while (i > 0 && closers[i - 1] != kind)
                i--;
            consume();
            if (i == 0)
                continue; /* closes nothing: skipped */
            closers.resize(i - 1);
            if (closers.empty() && kind == PreprocessingOpOrPunc::RightBrace &&
                statement_brace) {
                *ended = true;
                if (at(StandardKeyword::Else) || at(StandardKeyword::Catch))
                    continue;
                if (do_pending && at(StandardKeyword::While)) {
                    do_pending = false;
                    continue;
                }
                break;
            }
            continue;
        }
        consume();
    }
    NodeIndex n = tree.make(SyntaxKind::Unparsed, {}, first, position);
    add(n);
    return n;
}

/*
 * init-statement: [stmt.ambig] holds for it as for a statement.  An
 * attribute-specifier-seq can only begin its simple-declaration.
 * (P2360R0, C++23, adds alias-declaration.)
 */
NodeIndex Parser::init_statement()
{
    unsigned after = attribute_specifier_seq_end(0);
    Reading r = Reading::Declaration;
    if (!after) {
        if (at(PreprocessingOpOrPunc::Semicolon))
            return expression_statement();
        r = reading_at(0);
    }
    if (at(StandardKeyword::Using, after)) {
        /* P2360R0's alias-declaration; before C++23 clang's extension,
           [ext:clang_later_edition_features] */
        if (after || !at_identifier(1) || !at(PreprocessingOpOrPunc::Equal, 2))
            return beyond_this_step();
        FlagSet block(block_scope, true);
        return alias_declaration();
    }
    return declaration_or_expression(
        r,
        [&] {
            FlagSet block(block_scope, true);
            return block_or_function_declaration();
        },
        [&] { return expression_statement(); });
}

/*
 * condition: [stmt.pre]/7: "If a condition can be syntactically resolved
 * as either an expression or the declaration of a block-scope name, it is
 * interpreted as a declaration."  The declaration's name is declared in
 * the statement's scope ([basic.scope.block]/3).  /4's "The declarator
 * shall not specify a function or an array" and /8's rule on the
 * decl-specifiers are semantic.
 */
NodeIndex Parser::condition(PreprocessingOpOrPunc closing)
{
    unsigned after = attribute_specifier_seq_end(0);
    Reading r = Reading::Declaration;
    if (!after)
        r = reading_at(0);
    const char *what = "')' after the condition";
    if (closing == PreprocessingOpOrPunc::Semicolon)
        what = "';' after the condition";
    return declaration_or_expression(
        r,
        [&]() -> NodeIndex {
            size_t mark = begin_node();
            TokenIndex first = position;
            attribute_specifier_seq();
            if (failed())
                return {};
            DeclSpecifierFacts specifiers;
            TokenIndex specifiers_first = position;
            decl_specifier_seq(specifiers, false);
            if (failed())
                return {};
            if (!specifiers.node)
                return expected("a decl-specifier-seq", "stmt.pre");
            /* [stmt.pre]/8: "In the decl-specifier-seq of a condition,
               each decl-specifier shall be either a type-specifier or
               constexpr." */
            TokenIndex other = 0;
            if (!type_specifiers_or_constexpr(*this, specifiers_first, position,
                                              &other))
                return violates("only type-specifiers and constexpr in the "
                                "decl-specifier-seq of a condition",
                                "stmt.pre", other);
            DeclaratorFacts facts;
            declarator(DeclaratorForm::Concrete, facts);
            if (failed())
                return {};
            if (facts.name && !facts.qualified_id)
                names.declare(facts.name, NameKind::Other);
            if (at(PreprocessingOpOrPunc::Equal)) {
                size_t initializer_mark = begin_node();
                TokenIndex initializer_first = position;
                add_token();
                initializer_clause();
                if (failed())
                    return {};
                finish_node(SyntaxKind::BraceOrEqualInitializer,
                            initializer_mark, initializer_first);
            } else if (at(PreprocessingOpOrPunc::LeftBrace)) {
                if (list_initialization_missing())
                    return {};
                braced_init_list();
                if (failed())
                    return {};
            } else {
                return expected("a brace-or-equal-initializer", "stmt.pre");
            }
            if (!at(closing))
                return expected(what, "stmt.pre");
            return finish_node(SyntaxKind::Condition, mark, first);
        },
        [&]() -> NodeIndex {
            NodeIndex n = expression();
            if (failed())
                return {};
            if (!at(closing))
                return expected(what, "stmt.pre");
            return n;
        });
}

/*
 * [stmt.select]/2: "The substatement in a selection-statement (each
 * substatement, in the else form of the if statement) implicitly defines a
 * block scope"; [stmt.iter]/2 the same for an iteration-statement's.
 */
NodeIndex Parser::substatement()
{
    DeclarativeRegion block(names, ScopeKind::Block);
    return statement();
}

} // namespace cplusplus

} // extern "C++"
