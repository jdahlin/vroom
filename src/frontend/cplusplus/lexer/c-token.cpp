/*
 * c-token.cpp: [lex.token] phase 7 of the C preprocessor's tokens
 * (frontend/pp/cxx.h).  The conversion is token.cpp's; this says what each
 * token is in this front end's terms.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* [lex.operators]: the lexer gives a digraph its primary's kind; Count: the
   kind is no operator's */
static constexpr PreprocessingOpOrPunc punctuator_of_kind(size_t kind)
{
    using P = PreprocessingOpOrPunc;

    switch (kind) {
    case lex::LexTokenLeftSquare:
        return P::LeftBracket;
    case lex::LexTokenRightSquare:
        return P::RightBracket;
    case lex::LexTokenLeftParen:
        return P::LeftParenthesis;
    case lex::LexTokenRightParen:
        return P::RightParenthesis;
    case lex::LexTokenLeftBrace:
        return P::LeftBrace;
    case lex::LexTokenRightBrace:
        return P::RightBrace;
    case lex::LexTokenPeriod:
        return P::Dot;
    case lex::LexTokenEllipsis:
        return P::Ellipsis;
    case lex::LexTokenAmpersand:
        return P::Ampersand;
    case lex::LexTokenAmpersandAmpersand:
        return P::AmpersandAmpersand;
    case lex::LexTokenAmpersandEqual:
        return P::AmpersandEqual;
    case lex::LexTokenStar:
        return P::Star;
    case lex::LexTokenStarEqual:
        return P::StarEqual;
    case lex::LexTokenPlus:
        return P::Plus;
    case lex::LexTokenPlusPlus:
        return P::PlusPlus;
    case lex::LexTokenPlusEqual:
        return P::PlusEqual;
    case lex::LexTokenMinus:
        return P::Minus;
    case lex::LexTokenArrow:
        return P::Arrow;
    case lex::LexTokenMinusMinus:
        return P::MinusMinus;
    case lex::LexTokenMinusEqual:
        return P::MinusEqual;
    case lex::LexTokenTilde:
        return P::Tilde;
    case lex::LexTokenExclamation:
        return P::Exclamation;
    case lex::LexTokenExclamationEqual:
        return P::ExclamationEqual;
    case lex::LexTokenSlash:
        return P::Slash;
    case lex::LexTokenSlashEqual:
        return P::SlashEqual;
    case lex::LexTokenPercent:
        return P::Percent;
    case lex::LexTokenPercentEqual:
        return P::PercentEqual;
    case lex::LexTokenLess:
        return P::Less;
    case lex::LexTokenLessLess:
        return P::LessLess;
    case lex::LexTokenLessEqual:
        return P::LessEqual;
    case lex::LexTokenLessLessEqual:
        return P::LessLessEqual;
    case lex::LexTokenGreater:
        return P::Greater;
    case lex::LexTokenGreaterGreater:
        return P::GreaterGreater;
    case lex::LexTokenGreaterEqual:
        return P::GreaterEqual;
    case lex::LexTokenGreaterGreaterEqual:
        return P::GreaterGreaterEqual;
    case lex::LexTokenCaret:
        return P::Caret;
    case lex::LexTokenCaretEqual:
        return P::CaretEqual;
    case lex::LexTokenPipe:
        return P::Bar;
    case lex::LexTokenPipePipe:
        return P::BarBar;
    case lex::LexTokenPipeEqual:
        return P::BarEqual;
    case lex::LexTokenQuestion:
        return P::Question;
    case lex::LexTokenColon:
        return P::Colon;
    case lex::LexTokenColonColon:
        return P::ColonColon;
    case lex::LexTokenSemicolon:
        return P::Semicolon;
    case lex::LexTokenEqual:
        return P::Equal;
    case lex::LexTokenEqualEqual:
        return P::EqualEqual;
    case lex::LexTokenComma:
        return P::Comma;
    case lex::LexTokenHash:
        return P::Hash;
    case lex::LexTokenHashHash:
        return P::HashHash;
    default:
        return P::Count;
    }
}

static constexpr auto punctuators = [] {
    std::array<PreprocessingOpOrPunc, lex::LexTokenKindCount> made{};
    for (size_t kind = 0; kind < made.size(); kind++)
        made[kind] = punctuator_of_kind(kind);
    return made;
}();

/* the tokens of punctuators, but for where they are */
static constexpr auto punctuator_tokens = [] {
    std::array<Token, lex::LexTokenKindCount> made{};
    for (size_t kind = 0; kind < made.size(); kind++) {
        if (punctuators[kind] == PreprocessingOpOrPunc::Count)
            continue;
        made[kind].preprocessing_kind =
            PreprocessingTokenKind::PreprocessingOpOrPunc;
        made[kind].kind = TokenKind::OperatorOrPunctuator;
        made[kind].op_or_punc = punctuators[kind];
    }
    return made;
}();

static PreprocessingOpOrPunc c_punctuator(const pp::CxxToken &c)
{
    using P = PreprocessingOpOrPunc;

    switch (c.punct) {
    case pp::CxxPunct::Spaceship:
        return P::Spaceship;
    case pp::CxxPunct::PeriodStar:
        return P::DotStar;
    case pp::CxxPunct::ArrowStar:
        return P::ArrowStar;
    case pp::CxxPunct::None:
        break;
    }
    if (c.token.kind < punctuators.size())
        return punctuators[c.token.kind];
    return P::Count;
}

static void c_token_fields(const pp::CxxToken &c, IdentifierTable &table,
                           PreprocessingToken &out)
{
    using K = PreprocessingTokenKind;
    const pp::Ptok &t = c.token;
    bool suffixed = c.suffix_length != 0;

    out.at_start_of_line = (t.flags & lex::LexTokenFlagLineStart) != 0;
    out.after_white_space = (t.flags & lex::LexTokenFlagSpaceBefore) != 0;
    out.spelling_differs = (t.flags & lex::LexTokenFlagSpliced) != 0;
    out.raw = (t.flags & lex::LexTokenFlagRawString) != 0;
    out.location = t.loc;
    out.extent = t.len;
    switch (t.kind) {
    case lex::LexTokenEof:
        out.kind = K::EndOfFile;
        return;
    case lex::LexTokenIdentifier: {
        OwnedArray<char> room;
        size_t length = 0;

        out.kind = K::Identifier;
        /* (phase 4's import-keyword is spelled as no identifier with its
           number is) */
        if (t.id && !out.spelling_differs &&
            pp::cxx_directive_keyword(c) == pp::CxxDirectiveKeyword::None) {
            out.identifier = table.intern_written(t.id, t.s, t.len) + 1;
            return;
        }
        /* (only a spliced spelling is made in the room) */
        if (out.spelling_differs)
            room.resize(t.len);
        const char *s = pp::cxx_token_spell(&c, room.data(), &length);
        out.identifier = table.intern_written(s, length) + 1;
        return;
    }
    case lex::LexTokenNumber:
        out.kind = K::PpNumber;
        return;
    case lex::LexTokenWideCharacter:
    case lex::LexTokenWideString:
        out.prefix = EncodingPrefix::L;
        break;
    case lex::LexTokenUtf8Character:
    case lex::LexTokenUtf8String:
        out.prefix = EncodingPrefix::U8;
        break;
    case lex::LexTokenUtf16Character:
    case lex::LexTokenUtf16String:
        out.prefix = EncodingPrefix::Utf16;
        break;
    case lex::LexTokenUtf32Character:
    case lex::LexTokenUtf32String:
        out.prefix = EncodingPrefix::U;
        break;
    default:
        break;
    }
    if (t.kind >= lex::LexTokenCharacter &&
        t.kind <= lex::LexTokenUtf32Character) {
        out.kind = K::CharacterLiteral;
        if (suffixed)
            out.kind = K::UserDefinedCharacterLiteral;
    } else if (t.kind >= lex::LexTokenString &&
               t.kind <= lex::LexTokenUtf32String) {
        out.kind = K::StringLiteral;
        if (suffixed)
            out.kind = K::UserDefinedStringLiteral;
    } else {
        out.op_or_punc = c_punctuator(c);
        out.kind = K::PreprocessingOpOrPunc;
        if (out.op_or_punc == PreprocessingOpOrPunc::Count)
            out.kind = K::OtherCharacter;
        return;
    }
    if (suffixed)
        out.ud_suffix_offset = t.len - c.suffix_length;
}

/* what convert_written and convert_plain answer for a token that is not theirs
   (`{}` is no Token to GCC 15) */
static constexpr Token not_converted;

/* OPTIMIZATION: nine tokens of ten are an operator, a punctuator or a name met
   before, whose conversion needs neither its spelling nor a
   PreprocessingToken in between.  t is a name with a number, or what its kind
   says */
inline Token Lexer::convert_written(const pp::Ptok &t, IdentifierTable &table)
{
    Token made;
    if (t.kind == lex::LexTokenIdentifier) {
        uint32_t number = table.intern_written(t.id, t.s, t.len);
        if (number >= keyword_by_identifier.size())
            return not_converted;
        /* (0 not asked yet, 1 no keyword) */
        int known = keyword_by_identifier[number];
        if (known < 1)
            return not_converted;
        made.preprocessing_kind = PreprocessingTokenKind::Identifier;
        if (known == 1) {
            made.kind = TokenKind::Identifier;
            made.identifier = number + 1;
        } else {
            int k = known - 2;
            PreprocessingOpOrPunc op{};
            if (k == true_keyword || k == false_keyword ||
                k == nullptr_keyword || k == microsoft_nullptr_keyword ||
                k == null_keyword ||
                keyword_is_alternative_representation(k, &op))
                return not_converted;
            made.kind = TokenKind::Keyword;
            made.keyword = static_cast<int16_t>(k);
        }
    } else if (t.kind == lex::LexTokenNumber) {
        /* [lex.icon]: a decimal-literal that every int holds */
        if (t.len > 9 || (t.s[0] == '0' && t.len > 1) ||
            static_cast<unsigned>(t.s[t.len - 1] - '0') > 9)
            return not_converted;
        uint32_t value = 0;
        for (uint32_t i = 0; i < t.len; i++) {
            auto digit = static_cast<unsigned>(t.s[i] - '0');
            if (digit > 9)
                return not_converted;
            value = value * 10 + digit;
        }
        made.preprocessing_kind = PreprocessingTokenKind::PpNumber;
        made.kind = TokenKind::Literal;
        made.literal = LiteralKind::IntegerLiteral;
        made.set_type(FundamentalType::Int);
        made.value_known = true;
        /* (a program's numbers are mostly the same few) */
        if (value < small_values.size()) {
            if (!small_values[value]) {
                add_value(made).value = value;
                small_values[value] = made.value_index;
            }
            made.value_index = small_values[value];
        } else {
            add_value(made).value = value;
        }
    } else {
        if (t.kind >= punctuator_tokens.size())
            return not_converted;
        made = punctuator_tokens[t.kind];
        if (made.op_or_punc == PreprocessingOpOrPunc::Count)
            return not_converted;
    }
    made.at_start_of_line = (t.flags & lex::LexTokenFlagLineStart) != 0;
    made.after_white_space = (t.flags & lex::LexTokenFlagSpaceBefore) != 0;
    made.location = t.loc;
    made.extent = t.len;
    return made;
}

Token Lexer::convert_plain(const pp::CxxToken &c, IdentifierTable &table)
{
    const pp::Ptok &t = c.token;
    if ((t.flags & lex::LexTokenFlagSpliced) || c.punct != pp::CxxPunct::None ||
        (t.kind == lex::LexTokenIdentifier &&
         (!t.id ||
          pp::cxx_directive_keyword(c) != pp::CxxDirectiveKeyword::None)))
        return not_converted;
    return convert_written(t, table);
}

Token Lexer::convert_plain(const pp::CxxFileToken &c, IdentifierTable &table)
{
    return convert_written({.s = c.spelling,
                            .len = c.token->len,
                            .id = c.token->id,
                            .loc = c.location,
                            .kind = c.token->kind,
                            .flags = c.token->flags,
                            .ctr = 0},
                           table);
}

Token Lexer::convert(const pp::CxxToken *pieces, size_t count,
                     IdentifierTable &table)
{
    if (count == 1) {
        Token plain = convert_plain(*pieces, table);
        if (plain.kind != TokenKind::EndOfFile)
            return plain;
    }
    Token out;
    convert_into(out, pieces, count, table);
    return out;
}

void Lexer::convert_into(Token &out, const pp::CxxToken *pieces, size_t count,
                         IdentifierTable &table)
{
    /* [over.literal]/1 ([impl.clang]): a suffix the implementation reserves
       is a token of its own, after an error */
    for (size_t i = 0; i < count; i++)
        if (pieces[i].reserved_suffix) [[unlikely]] {
            DiagnosticId reserved = DiagnosticId::ExtReservedUserDefinedLiteral;
            if (behavior.microsoft_extensions)
                reserved = DiagnosticId::ExtMsReservedUserDefinedLiteral;
            diagnostics.issue(reserved,
                              pieces[i].token.loc + pieces[i].token.len);
        }
    /* OPTIMIZATION: nearly every token is of one piece, and allocates
       nothing */
    if (count == 1) {
        PreprocessingToken only;
        c_token_fields(*pieces, table, only);
        convert_from_into(out, only, {.pieces = &only, .c_first = *pieces});
        /* [lex.pptoken]/1: phase 7 has no token kind for them, so they stay
           identifiers, told apart by what they were in phase 4 */
        switch (pp::cxx_directive_keyword(*pieces)) {
        case pp::CxxDirectiveKeyword::Module:
            out.preprocessing_kind = PreprocessingTokenKind::ModuleKeyword;
            break;
        case pp::CxxDirectiveKeyword::Import:
            out.preprocessing_kind = PreprocessingTokenKind::ImportKeyword;
            break;
        case pp::CxxDirectiveKeyword::None:
            break;
        }
        return;
    }
    // TODO: #2024 allocates for each token that is split
    OwnedArray<PreprocessingToken> fields;

    for (size_t k = 0; k < count; k++) {
        fields.append(PreprocessingToken());
        c_token_fields(pieces[k], table, fields.back());
    }
    out = concatenate({.pieces = fields.data(), .c_first = *pieces}, count);
}

Token Lexer::convert_embedded(const pp::Ptok &run)
{
    Token out;

    out.kind = TokenKind::Literal;
    out.literal = LiteralKind::StringLiteral;
    out.set_type(FundamentalType::UnsignedChar);
    out.preprocessing_kind = PreprocessingTokenKind::StringLiteral;
    out.after_white_space = true;
    out.extent = 1;
    out.location = run.loc;
    uint32_t first = add_code_units(run.s, run.len);
    LiteralValue &value = add_value(out);
    value.string_offset = first;
    value.string_length = run.len;
    return out;
}

} // namespace cplusplus

} // extern "C++"
