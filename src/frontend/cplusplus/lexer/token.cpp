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
#include "../cplusplus-internal.h"

namespace cplusplus
{

literal_value &lexer::add_value(token &out)
{
    literal_value &v = values.append(literal_value());
    out.value_index = static_cast<uint32_t>(values.size());
    return v;
}

literal_value &lexer::own_value(token &out)
{
    if (out.value_index)
        return values[out.value_index - 1];
    return add_value(out);
}

token lexer::convert(const preprocessing_token &pp)
{
    token out;
    out.take(pp);
    owned_buffer spelling_buffer;
    switch (pp.kind) {
    case preprocessing_token_kind::identifier: {
        /* [lex.key]/1: an identifier of Table 5 is a keyword; [lex.key]/2:
           one of Table 6 is the operator it represents ([lex.digraph]/2).
           (Once per identifier: its number keys the answer.) */
        int k = -2;
        if (pp.identifier) {
            uint32_t id = pp.identifier - 1;
            while (keyword_by_identifier.size() <= id)
                keyword_by_identifier.append(0);
            if (keyword_by_identifier[id])
                k = keyword_by_identifier[id] - 2;
        }
        if (k == -2) {
            spelling(pp, spelling_buffer.get());
            k = lookup_keyword(behavior, spelling_buffer.data(),
                               spelling_buffer.size());
            if (pp.identifier)
                keyword_by_identifier[pp.identifier - 1] =
                    static_cast<int16_t>(k + 2);
        }
        preprocessing_op_or_punc op;
        if (k >= 0 && keyword_is_alternative_representation(k, &op)) {
            out.kind = token_kind::operator_or_punctuator;
            out.op_or_punc = op;
        } else if (k >= 0) {
            out.kind = token_kind::keyword;
            out.keyword = static_cast<int16_t>(k);
            /* [lex.bool]/1: "The Boolean literals are the keywords false and
               true."  [lex.nullptr]/1: "The pointer literal is the keyword
               nullptr." */
            if (k == true_keyword)
                out.literal = literal_kind::boolean_literal,
                out.type = fundamental_type::bool_, add_value(out).value = 1,
                out.value_known = true;
            else if (k == false_keyword)
                /* its value is 0, as value_of() gives without an entry */
                out.literal = literal_kind::boolean_literal,
                out.type = fundamental_type::bool_, out.value_known = true;
            else if (k == nullptr_keyword)
                out.literal = literal_kind::pointer_literal,
                out.type = fundamental_type::std_nullptr_t;
            else if (k == null_keyword)
                /* [ext.gnu] GCC's and clang's __null: a null pointer
                   constant of the integer type as wide as a pointer, long;
                   it has the literal's value 0 */
                out.literal = literal_kind::integer_literal,
                out.type = fundamental_type::long_int, add_value(out).value = 0,
                out.value_known = true;
        } else {
            out.kind = token_kind::identifier;
            out.identifier = pp.identifier;
        }
        break;
    }
    case preprocessing_token_kind::pp_number:
        spelling(pp, spelling_buffer.get());
        out.kind = token_kind::literal;
        /* [lex.ppnumber]/2: the pp-number becomes an integer-literal or a
           floating-point-literal, or a user-defined-integer-literal or
           user-defined-floating-point-literal ([lex.ext]) */
        if (pp_number_analysis a; !analyze_pp_number(
                spelling_buffer.data(), spelling_buffer.size(), pp.location, a))
            out.kind = token_kind::invalid;
        else if (a.ud_suffix) {
            out.literal = literal_kind::user_defined_literal;
            own_value(out).ud_suffix_offset =
                static_cast<uint32_t>(a.suffix_begin);
        } else if (a.floating)
            convert_floating_point_literal(a, out);
        else
            convert_integer_literal(a, out);
        break;
    case preprocessing_token_kind::character_literal:
        spelling(pp, spelling_buffer.get());
        out.kind = token_kind::literal;
        convert_character_literal(spelling_buffer.data(),
                                  spelling_buffer.size(), out);
        break;
    case preprocessing_token_kind::string_literal:
    case preprocessing_token_kind::user_defined_string_literal:
        /* a string literal on its own: a concatenation of one */
        /* (assigned, not returned: one return keeps out in place) */
        out = convert_string_literals(&pp, 1);
        break;
    case preprocessing_token_kind::user_defined_character_literal:
        /* [lex.ext]/6: the character-literal before the ud-suffix has its
           value as any other, which the literal operator receives */
        spelling(pp, spelling_buffer.get());
        out.kind = token_kind::literal;
        {
            size_t close = spelling_buffer.size();
            while (close > 0 && spelling_buffer.data()[close - 1] != '\'')
                close--;
            convert_character_literal(spelling_buffer.data(), close, out);
        }
        out.literal = literal_kind::user_defined_literal;
        own_value(out).ud_suffix_offset = pp.ud_suffix_offset;
        break;
    case preprocessing_token_kind::preprocessing_op_or_punc:
        /* [lex.operators]/1: "Each operator-or-punctuator is converted to a
           single token in translation phase 7"; a preprocessing-operator
           (# ##) outside a directive has no token form */
        out.kind = token_kind::operator_or_punctuator;
        out.op_or_punc = preprocessing_op_or_punc_primary(pp.op_or_punc);
        break;
    case preprocessing_token_kind::end_of_file:
        out.kind = token_kind::end_of_file;
        break;
    default:
        /* a header-name, a placeholder of phase 4, or a single character:
           none has a token form */
        out.kind = token_kind::invalid;
        break;
    }
    return out;
}

const char *clang_token_name(const lexer &l, const token &t)
{
    switch (t.kind) {
    case token_kind::identifier:
        return "identifier";
    case token_kind::keyword:
        /* tok::getTokenName names a keyword token by its spelling: kw_int is "int" */
        return keyword_clang_name(t.keyword) + 3;
    case token_kind::operator_or_punctuator:
        /* clang names an alternative token by its primary's name, which is
           what out.op_or_punc already is */
        return preprocessing_op_or_punc_clang_name(t.op_or_punc);
    case token_kind::end_of_file:
        return "eof";
    default: {
        /* (what the preprocessing token's name depends on) */
        preprocessing_token pp;
        pp.kind = t.preprocessing_kind;
        pp.prefix = t.prefix;
        pp.op_or_punc = t.op_or_punc;
        return clang_token_name(l, pp);
    }
    }
}

} // namespace cplusplus
