/*
 * token.cpp: [lex.token] Tokens: translation phase 7's conversion of a
 * preprocessing token to a token.
 *
 *     token:
 *         identifier
 *         keyword
 *         literal
 *         operator-or-punctuator
 *
 * [lex.phases]/1.7: "Each preprocessing token is converted into a token."
 * [lex.pptoken]/1: "Each preprocessing token that is converted to a token
 * shall have the lexical form of a keyword, an identifier, a literal, or an
 * operator or punctuator."
 *
 * Phases 5 and 6 (the execution character set, concatenating string
 * literals) are not done yet: a character or string literal keeps no value.
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

LiteralValue &Lexer::add_value(Token &out)
{
    LiteralValue &v = values.append(LiteralValue());
    out.value_index = values.size();
    return v;
}

LiteralValue &Lexer::own_value(Token &out)
{
    if (out.value_index)
        return values[out.value_index - 1];
    return add_value(out);
}

Token Lexer::convert(const PreprocessingToken &pp)
{
    return convert_from(pp, {.pieces = &pp, .c_first = {}});
}

void Lexer::spelled(const SpellingSource &source, size_t k,
                    common::Buffer *out) const
{
    if (!source.c_first) {
        spelling(source.pieces[k], out);
        return;
    }
    const pp::CxxToken &c = (&*source.c_first)[k];
    OwnedArray<char> room;
    size_t length = 0;

    /* (a spelling without line splices is read where it is written) */
    if (c.token.flags & lex::LexTokenFlagSpliced)
        room.resize(c.token.len);
    const char *s = pp::cxx_token_spell(&c, room.data(), &length);
    common::buffer_append(out, s, length);
}

Token Lexer::convert_from(const PreprocessingToken &pp,
                          const SpellingSource &source)
{
    Token out;
    convert_from_into(out, pp, source);
    return out;
}

/* whether an identifier's spelling has a character outside ASCII, itself or
   as a universal-character-name */
static bool has_extended_character(const char *s, size_t n)
{
    bool found = false;
    for (size_t i = 0; i < n; i++)
        found =
            found || s[i] == '\\' || static_cast<unsigned char>(s[i]) >= 0x80;
    return found;
}

/* OPTIMIZATION: written in place, in the caller's slot, and its bit-fields
   together: they share a word, and one set after another in memory each
   waits for the store before it, as does whoever reads the token next */
void Lexer::convert_from_into(Token &out, const PreprocessingToken &pp,
                              const SpellingSource &source)
{
    Token made;
    made.take(pp);
    if (pp.kind == PreprocessingTokenKind::PreprocessingOpOrPunc) {
        /* [lex.operators]/1: "Each operator-or-punctuator is converted to a
           single token in translation phase 7"; a preprocessing-operator
           (# ##) outside a directive has no token form */
        made.kind = TokenKind::OperatorOrPunctuator;
        made.op_or_punc = preprocessing_op_or_punc_primary(pp.op_or_punc);
        out = made;
        return;
    }
    if (pp.kind != PreprocessingTokenKind::Identifier)
        out = made;
    OwnedBuffer spelling_buffer;
    switch (pp.kind) {
    case PreprocessingTokenKind::Identifier: {
        /* [lex.key]/1: an identifier of Table 5 is a keyword; [lex.key]/2:
           one of Table 6 is the operator it represents ([lex.digraph]/2).
           (Once per identifier: its number keys the answer; `extended` is
           that of an identifier with characters beyond the basic ones.) */
        static constexpr int extended = -3;
        int k = -2;
        if (pp.identifier) {
            uint32_t id = pp.identifier - 1;
            while (keyword_by_identifier.size() <= id)
                keyword_by_identifier.append(0);
            if (keyword_by_identifier[id])
                k = keyword_by_identifier[id] - 2;
        }
        if (k == -2) {
            spelled(source, 0, spelling_buffer.get());
            k = lookup_keyword(behavior, spelling_buffer.data(),
                               spelling_buffer.size());
            if (k < 0 && has_extended_character(spelling_buffer.data(),
                                                spelling_buffer.size()))
                k = extended;
            if (pp.identifier)
                keyword_by_identifier[pp.identifier - 1] =
                    static_cast<int16_t>(k + 2);
        }
        PreprocessingOpOrPunc op{};
        if (k >= 0 && keyword_is_alternative_representation(k, &op)) {
            made.kind = TokenKind::OperatorOrPunctuator;
            made.op_or_punc = op;
            out = made;
        } else if (k >= 0) {
            made.kind = TokenKind::Keyword;
            made.keyword = static_cast<int16_t>(k);
            out = made;
            /* [lex.bool]/1: "The Boolean literals are the keywords false and
               true." */
            /* [lex.nullptr]/1: the pointer literal is the keyword */
            if (k == true_keyword)
                out.literal = LiteralKind::BooleanLiteral,
                out.set_type(FundamentalType::Bool), add_value(out).value = 1,
                out.value_known = true;
            else if (k == false_keyword)
                /* its value is 0, as value_of() gives without an entry */
                out.literal = LiteralKind::BooleanLiteral,
                out.set_type(FundamentalType::Bool), out.value_known = true;
            else if (k == nullptr_keyword || k == microsoft_nullptr_keyword)
                out.literal = LiteralKind::PointerLiteral,
                out.set_type(FundamentalType::StdNullptrT);
            else if (k == null_keyword)
            /* [ext.gnu] GCC's and clang's __null: a null pointer
                   constant of the integer type as wide as a pointer: long,
                   or long long where long is 32 bits (Windows x64); it has
                   the literal's value 0 */
            {
                out.literal = LiteralKind::IntegerLiteral;
                out.set_type(FundamentalType::LongInt);
                if (behavior.microsoft_abi)
                    out.set_type(FundamentalType::LongLongInt);
                add_value(out).value = 0;
                out.value_known = true;
            }
        } else {
            if (k == extended) [[unlikely]] {
                OwnedBuffer written;
                spelled(source, 0, written.get());
                check_extended_characters(written.data(), written.size(),
                                          pp.location);
            }
            made.kind = TokenKind::Identifier;
            made.identifier = pp.identifier;
            out = made;
        }
        break;
    }
    case PreprocessingTokenKind::PpNumber:
        spelled(source, 0, spelling_buffer.get());
        out.kind = TokenKind::Literal;
        /* [lex.ppnumber]/2: the pp-number becomes an integer-literal or a
           floating-point-literal, or a user-defined-integer-literal or
           user-defined-floating-point-literal ([lex.ext]) */
        if (PpNumberAnalysis a; !analyze_pp_number(
                spelling_buffer.data(), spelling_buffer.size(), pp.location, a))
            out.kind = TokenKind::Invalid;
        else if (a.ud_suffix && !a.imaginary) {
            out.literal = LiteralKind::UserDefinedLiteral;
            own_value(out).ud_suffix_offset =
                static_cast<uint32_t>(a.suffix_begin);
        } else {
            if (a.floating)
                convert_floating_point_literal(a, out);
            else
                convert_integer_literal(a, out);
            /* [ext:gnu_complex]: an imaginary constant keeps where its
               suffix begins: with no literal operator of that name, a
               user-defined one too is the constant */
            if (a.imaginary && out.kind == TokenKind::Literal) {
                if (a.ud_suffix)
                    out.literal = LiteralKind::UserDefinedLiteral;
                own_value(out).ud_suffix_offset =
                    static_cast<uint32_t>(a.suffix_begin);
            }
        }
        break;
    case PreprocessingTokenKind::CharacterLiteral:
        spelled(source, 0, spelling_buffer.get());
        out.kind = TokenKind::Literal;
        convert_character_literal(spelling_buffer.data(),
                                  spelling_buffer.size(), out);
        break;
    case PreprocessingTokenKind::StringLiteral:
    case PreprocessingTokenKind::UserDefinedStringLiteral:
        /* a string literal on its own: a concatenation of one */
        /* (assigned, not returned: one return keeps out in place) */
        out = concatenate(source, 1);
        break;
    case PreprocessingTokenKind::UserDefinedCharacterLiteral:
        /* [lex.ext]/6: the character-literal before the ud-suffix has its
           value as any other, which the literal operator receives */
        spelled(source, 0, spelling_buffer.get());
        out.kind = TokenKind::Literal;
        {
            size_t close = spelling_buffer.size();
            while (close > 0 && spelling_buffer.data()[close - 1] != '\'')
                close--;
            convert_character_literal(spelling_buffer.data(), close, out);
        }
        out.literal = LiteralKind::UserDefinedLiteral;
        own_value(out).ud_suffix_offset = pp.ud_suffix_offset;
        break;
    case PreprocessingTokenKind::EndOfFile:
        out.kind = TokenKind::EndOfFile;
        break;
    default:
        /* a header-name, a placeholder of phase 4, or a single character:
           none has a token form */
        out.kind = TokenKind::Invalid;
        break;
    }
}

const char *clang_token_name(const Lexer &l, const Token &t)
{
    switch (t.kind) {
    case TokenKind::Identifier:
        return "identifier";
    case TokenKind::Keyword:
        /* tok::getTokenName names a keyword token by its spelling: kw_int is "int" */
        return keyword_clang_name(t.keyword) + 3;
    case TokenKind::OperatorOrPunctuator:
        /* clang names an alternative token by its primary's name, which is
           what out.op_or_punc already is */
        return preprocessing_op_or_punc_clang_name(t.op_or_punc);
    case TokenKind::EndOfFile:
        return "eof";
    default: {
        /* (what the preprocessing token's name depends on) */
        PreprocessingToken pp;
        pp.kind = t.preprocessing_kind;
        pp.prefix = t.prefix;
        pp.op_or_punc = t.op_or_punc;
        return clang_token_name(l, pp);
    }
    }
}

} // namespace cplusplus

} // extern "C++"
