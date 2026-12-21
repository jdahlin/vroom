/*
 * c-token.cpp: [lex.token] phase 7 of the C preprocessor's tokens
 * (frontend/pp/cxx.h).  The conversion is token.cpp's; this says what each
 * token is in this front end's terms.
 */
#include <array>
#include "../cplusplus-internal.h"
#include "frontend/pp/cxx.h"

namespace cplusplus
{

/* [lex.operators]: the lexer gives a digraph its primary's kind */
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
    switch (c.token.kind) {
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
        out.kind = K::Identifier;
        /* (an identifier the preprocessor interned is spelled and hashed
           once per translation unit) */
        if (t.id) {
            uint32_t known = table.known_preprocessed(t.id);
            if (known) {
                out.identifier = known;
                return;
            }
        }
        /* (a heap buffer only for a long spelling) */
        std::array<char, 256> stack{};
        char *room = stack.data();
        OwnedArray<char> heap;
        size_t length = 0;
        if (t.len > stack.size()) {
            heap.resize(t.len);
            room = heap.data();
        }
        const char *s = pp::cxx_token_spell(&c, room, &length);
        uint32_t number = table.intern_written(s, length);
        if (t.id)
            table.remember_preprocessed(t.id, number);
        out.identifier = number + 1;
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

Token Lexer::convert(const pp::CxxToken *pieces, size_t count,
                     IdentifierTable &table)
{
    Token out;
    convert_into(out, pieces, count, table);
    return out;
}

void Lexer::convert_into(Token &out, const pp::CxxToken *pieces, size_t count,
                         IdentifierTable &table)
{
    /* (a heap array only for a long run of string pieces: this runs per
       token) */
    std::array<PreprocessingToken, 4> stack{};
    PreprocessingToken *fields = stack.data();
    OwnedArray<PreprocessingToken> heap;
    if (count > stack.size()) {
        heap.resize(count);
        fields = heap.data();
    }
    for (size_t k = 0; k < count; k++) {
        fields[k] = PreprocessingToken();
        c_token_fields(pieces[k], table, fields[k]);
    }
    SpellingSource source = {.pieces = fields, .c_first = *pieces};

    if (count > 1)
        out = concatenate(source, count);
    else
        convert_from_into(out, fields[0], source);
}

} // namespace cplusplus
