/*
 * operator-or-punctuator.h: [lex.operators]/1: preprocessing-op-or-punc, in the order of the grammar:
 *
 *     preprocessing-operator: one of
 *         '# ## %: %:%:'
 *     operator-or-punctuator: one of
 *         '{ } [ ] ( )'
 *         '<: :> <% %> ; : ...'
 *         '? :: . .* -> ->* ~'
 *         '! + - * / % ^ & |'
 *         '= += -= *= /= %= ^= &= |='
 *         '== != < > <= >= <=> && ||'
 *         '<< >> <<= >>= ++ -- ,'
 *         'and or xor not bitand bitor compl'
 *         'and_eq or_eq xor_eq not_eq'
 *
 * The alternative tokens spelled as identifiers (and, or, ...) are formed as
 * identifiers in phase 3 and become operators in phase 7 ([lex.key]/2), so
 * they are not here; lexer/keyword.h maps them.  The digraphs of [lex.digraph]
 * Table 1 name their primary token.  The last name is clang's (TokenKinds.def)
 * for comparisons with clang -dump-tokens.
 */
#pragma once

#include <array>
#include <cstdint>

#include "frontend/cplusplus/enum-array.h"

namespace cplusplus
{

/* a digraph of [lex.digraph] Table 1 is an entry of its own whose primary
   token the table records */
enum class PreprocessingOpOrPunc : uint8_t {
    Hash,
    HashHash,
    PercentColon,
    PercentColonPercentColon,
    LeftBrace,
    RightBrace,
    LeftBracket,
    RightBracket,
    LeftParenthesis,
    RightParenthesis,
    LessColon,
    ColonGreater,
    LessPercent,
    PercentGreater,
    Semicolon,
    Colon,
    Ellipsis,
    Question,
    ColonColon,
    Dot,
    DotStar,
    Arrow,
    ArrowStar,
    Tilde,
    Exclamation,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Caret,
    Ampersand,
    Bar,
    Equal,
    PlusEqual,
    MinusEqual,
    StarEqual,
    SlashEqual,
    PercentEqual,
    CaretEqual,
    AmpersandEqual,
    BarEqual,
    EqualEqual,
    ExclamationEqual,
    Less,
    Greater,
    LessEqual,
    GreaterEqual,
    Spaceship,
    AmpersandAmpersand,
    BarBar,
    LessLess,
    GreaterGreater,
    LessLessEqual,
    GreaterGreaterEqual,
    PlusPlus,
    MinusMinus,
    Comma,
    At,
    Count
};

struct OpOrPuncDescription {
    PreprocessingOpOrPunc op;
    const char *spelling;
    PreprocessingOpOrPunc primary;
    const char *clang_name;
};

// clang-format off
inline constexpr auto op_or_punc_descriptions = std::to_array<OpOrPuncDescription>({
    {.op = PreprocessingOpOrPunc::Hash, .spelling = "#", .primary = PreprocessingOpOrPunc::Hash, .clang_name = "hash"},
    {.op = PreprocessingOpOrPunc::HashHash, .spelling = "##", .primary = PreprocessingOpOrPunc::HashHash, .clang_name = "hashhash"},
    {.op = PreprocessingOpOrPunc::PercentColon, .spelling = "%:", .primary = PreprocessingOpOrPunc::Hash, .clang_name = "hash"},
    {.op = PreprocessingOpOrPunc::PercentColonPercentColon, .spelling = "%:%:", .primary = PreprocessingOpOrPunc::HashHash, .clang_name = "hashhash"},
    {.op = PreprocessingOpOrPunc::LeftBrace, .spelling = "{", .primary = PreprocessingOpOrPunc::LeftBrace, .clang_name = "l_brace"},
    {.op = PreprocessingOpOrPunc::RightBrace, .spelling = "}", .primary = PreprocessingOpOrPunc::RightBrace, .clang_name = "r_brace"},
    {.op = PreprocessingOpOrPunc::LeftBracket, .spelling = "[", .primary = PreprocessingOpOrPunc::LeftBracket, .clang_name = "l_square"},
    {.op = PreprocessingOpOrPunc::RightBracket, .spelling = "]", .primary = PreprocessingOpOrPunc::RightBracket, .clang_name = "r_square"},
    {.op = PreprocessingOpOrPunc::LeftParenthesis, .spelling = "(", .primary = PreprocessingOpOrPunc::LeftParenthesis, .clang_name = "l_paren"},
    {.op = PreprocessingOpOrPunc::RightParenthesis, .spelling = ")", .primary = PreprocessingOpOrPunc::RightParenthesis, .clang_name = "r_paren"},
    {.op = PreprocessingOpOrPunc::LessColon, .spelling = "<:", .primary = PreprocessingOpOrPunc::LeftBracket, .clang_name = "l_square"},
    {.op = PreprocessingOpOrPunc::ColonGreater, .spelling = ":>", .primary = PreprocessingOpOrPunc::RightBracket, .clang_name = "r_square"},
    {.op = PreprocessingOpOrPunc::LessPercent, .spelling = "<%", .primary = PreprocessingOpOrPunc::LeftBrace, .clang_name = "l_brace"},
    {.op = PreprocessingOpOrPunc::PercentGreater, .spelling = "%>", .primary = PreprocessingOpOrPunc::RightBrace, .clang_name = "r_brace"},
    {.op = PreprocessingOpOrPunc::Semicolon, .spelling = ";", .primary = PreprocessingOpOrPunc::Semicolon, .clang_name = "semi"},
    {.op = PreprocessingOpOrPunc::Colon, .spelling = ":", .primary = PreprocessingOpOrPunc::Colon, .clang_name = "colon"},
    {.op = PreprocessingOpOrPunc::Ellipsis, .spelling = "...", .primary = PreprocessingOpOrPunc::Ellipsis, .clang_name = "ellipsis"},
    {.op = PreprocessingOpOrPunc::Question, .spelling = "?", .primary = PreprocessingOpOrPunc::Question, .clang_name = "question"},
    {.op = PreprocessingOpOrPunc::ColonColon, .spelling = "::", .primary = PreprocessingOpOrPunc::ColonColon, .clang_name = "coloncolon"},
    {.op = PreprocessingOpOrPunc::Dot, .spelling = ".", .primary = PreprocessingOpOrPunc::Dot, .clang_name = "period"},
    {.op = PreprocessingOpOrPunc::DotStar, .spelling = ".*", .primary = PreprocessingOpOrPunc::DotStar, .clang_name = "periodstar"},
    {.op = PreprocessingOpOrPunc::Arrow, .spelling = "->", .primary = PreprocessingOpOrPunc::Arrow, .clang_name = "arrow"},
    {.op = PreprocessingOpOrPunc::ArrowStar, .spelling = "->*", .primary = PreprocessingOpOrPunc::ArrowStar, .clang_name = "arrowstar"},
    {.op = PreprocessingOpOrPunc::Tilde, .spelling = "~", .primary = PreprocessingOpOrPunc::Tilde, .clang_name = "tilde"},
    {.op = PreprocessingOpOrPunc::Exclamation, .spelling = "!", .primary = PreprocessingOpOrPunc::Exclamation, .clang_name = "exclaim"},
    {.op = PreprocessingOpOrPunc::Plus, .spelling = "+", .primary = PreprocessingOpOrPunc::Plus, .clang_name = "plus"},
    {.op = PreprocessingOpOrPunc::Minus, .spelling = "-", .primary = PreprocessingOpOrPunc::Minus, .clang_name = "minus"},
    {.op = PreprocessingOpOrPunc::Star, .spelling = "*", .primary = PreprocessingOpOrPunc::Star, .clang_name = "star"},
    {.op = PreprocessingOpOrPunc::Slash, .spelling = "/", .primary = PreprocessingOpOrPunc::Slash, .clang_name = "slash"},
    {.op = PreprocessingOpOrPunc::Percent, .spelling = "%", .primary = PreprocessingOpOrPunc::Percent, .clang_name = "percent"},
    {.op = PreprocessingOpOrPunc::Caret, .spelling = "^", .primary = PreprocessingOpOrPunc::Caret, .clang_name = "caret"},
    {.op = PreprocessingOpOrPunc::Ampersand, .spelling = "&", .primary = PreprocessingOpOrPunc::Ampersand, .clang_name = "amp"},
    {.op = PreprocessingOpOrPunc::Bar, .spelling = "|", .primary = PreprocessingOpOrPunc::Bar, .clang_name = "pipe"},
    {.op = PreprocessingOpOrPunc::Equal, .spelling = "=", .primary = PreprocessingOpOrPunc::Equal, .clang_name = "equal"},
    {.op = PreprocessingOpOrPunc::PlusEqual, .spelling = "+=", .primary = PreprocessingOpOrPunc::PlusEqual, .clang_name = "plusequal"},
    {.op = PreprocessingOpOrPunc::MinusEqual, .spelling = "-=", .primary = PreprocessingOpOrPunc::MinusEqual, .clang_name = "minusequal"},
    {.op = PreprocessingOpOrPunc::StarEqual, .spelling = "*=", .primary = PreprocessingOpOrPunc::StarEqual, .clang_name = "starequal"},
    {.op = PreprocessingOpOrPunc::SlashEqual, .spelling = "/=", .primary = PreprocessingOpOrPunc::SlashEqual, .clang_name = "slashequal"},
    {.op = PreprocessingOpOrPunc::PercentEqual, .spelling = "%=", .primary = PreprocessingOpOrPunc::PercentEqual, .clang_name = "percentequal"},
    {.op = PreprocessingOpOrPunc::CaretEqual, .spelling = "^=", .primary = PreprocessingOpOrPunc::CaretEqual, .clang_name = "caretequal"},
    {.op = PreprocessingOpOrPunc::AmpersandEqual, .spelling = "&=", .primary = PreprocessingOpOrPunc::AmpersandEqual, .clang_name = "ampequal"},
    {.op = PreprocessingOpOrPunc::BarEqual, .spelling = "|=", .primary = PreprocessingOpOrPunc::BarEqual, .clang_name = "pipeequal"},
    {.op = PreprocessingOpOrPunc::EqualEqual, .spelling = "==", .primary = PreprocessingOpOrPunc::EqualEqual, .clang_name = "equalequal"},
    {.op = PreprocessingOpOrPunc::ExclamationEqual, .spelling = "!=", .primary = PreprocessingOpOrPunc::ExclamationEqual, .clang_name = "exclaimequal"},
    {.op = PreprocessingOpOrPunc::Less, .spelling = "<", .primary = PreprocessingOpOrPunc::Less, .clang_name = "less"},
    {.op = PreprocessingOpOrPunc::Greater, .spelling = ">", .primary = PreprocessingOpOrPunc::Greater, .clang_name = "greater"},
    {.op = PreprocessingOpOrPunc::LessEqual, .spelling = "<=", .primary = PreprocessingOpOrPunc::LessEqual, .clang_name = "lessequal"},
    {.op = PreprocessingOpOrPunc::GreaterEqual, .spelling = ">=", .primary = PreprocessingOpOrPunc::GreaterEqual, .clang_name = "greaterequal"},
    {.op = PreprocessingOpOrPunc::Spaceship, .spelling = "<=>", .primary = PreprocessingOpOrPunc::Spaceship, .clang_name = "spaceship"},
    {.op = PreprocessingOpOrPunc::AmpersandAmpersand, .spelling = "&&", .primary = PreprocessingOpOrPunc::AmpersandAmpersand, .clang_name = "ampamp"},
    {.op = PreprocessingOpOrPunc::BarBar, .spelling = "||", .primary = PreprocessingOpOrPunc::BarBar, .clang_name = "pipepipe"},
    {.op = PreprocessingOpOrPunc::LessLess, .spelling = "<<", .primary = PreprocessingOpOrPunc::LessLess, .clang_name = "lessless"},
    {.op = PreprocessingOpOrPunc::GreaterGreater, .spelling = ">>", .primary = PreprocessingOpOrPunc::GreaterGreater, .clang_name = "greatergreater"},
    {.op = PreprocessingOpOrPunc::LessLessEqual, .spelling = "<<=", .primary = PreprocessingOpOrPunc::LessLessEqual, .clang_name = "lesslessequal"},
    {.op = PreprocessingOpOrPunc::GreaterGreaterEqual, .spelling = ">>=", .primary = PreprocessingOpOrPunc::GreaterGreaterEqual, .clang_name = "greatergreaterequal"},
    {.op = PreprocessingOpOrPunc::PlusPlus, .spelling = "++", .primary = PreprocessingOpOrPunc::PlusPlus, .clang_name = "plusplus"},
    {.op = PreprocessingOpOrPunc::MinusMinus, .spelling = "--", .primary = PreprocessingOpOrPunc::MinusMinus, .clang_name = "minusminus"},
    {.op = PreprocessingOpOrPunc::Comma, .spelling = ",", .primary = PreprocessingOpOrPunc::Comma, .clang_name = "comma"},
    /* clang extensions ([intro.compliance]/8): Objective-C's '@' as a token */
    {.op = PreprocessingOpOrPunc::At, .spelling = "@", .primary = PreprocessingOpOrPunc::At, .clang_name = "at"},
});
// clang-format on

static_assert(rows_follow_enumerators(op_or_punc_descriptions,
                                      &OpOrPuncDescription::op),
              "op_or_punc_descriptions has a row per PreprocessingOpOrPunc, "
              "in its order");

} // namespace cplusplus
