/*
 * primary-expression.cpp: [expr.prim] Primary expressions, with
 * [expr.prim.literal], [expr.prim.this] and [expr.prim.paren]; the names are
 * id-expression.cpp.
 *
 *     primary-expression:
 *         literal
 *         this
 *         ( expression )
 *         id-expression
 *         lambda-expression
 *         fold-expression
 *         requires-expression
 */
#include <bit>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

#include <string.h>

namespace cplusplus
{

/*
 * [expr.prim.literal]/1: "A literal is a primary expression.  The type of
 * a literal is determined based on its form as specified in [lex.literal].
 * A string-literal is an lvalue, a user-defined-literal has the same value
 * category as the corresponding operator call expression described in
 * [lex.ext], and any other literal is a prvalue."  The lexer found each
 * literal's type ([lex.icon] Table 8, [lex.ccon], [lex.fcon]) and value.
 */
/*
 * [ext.gnu] GCC's imaginary constants (1.0i, 2j): a literal with an i or j
 * suffix has a _Complex type, which the lexer does not record (it types
 * the literal as without the suffix).  Analysis has no complex types.
 */
bool semantic_analysis::imaginary_literal(token_index t) const
{
    OwnedBuffer spelling;
    tokens.files.spelling(tokens.preprocessing(t), spelling.get());
    for (size_t i = spelling.size(); i-- > 0;) {
        char c = spelling.data()[i];
        if (c == 'i' || c == 'I' || c == 'j' || c == 'J')
            return true;
        /* a digit ends the suffix; f, l, u and friends are part of it */
        if (c >= '0' && c <= '9')
            return false;
    }
    return false;
}

analysis_result semantic_analysis::literal(token_index t, ExpressionMeaning &m)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    const Token &k = tokens[t];
    const LiteralValue &v = tokens.files.value_of(k);
    m.category = ValueCategory::Prvalue;
    switch (k.literal) {
    case LiteralKind::IntegerLiteral:
    case LiteralKind::CharacterLiteral:
        if (!fundamental_type_is_integral(k.type))
            return not_supported_because(
                current_declaration, "lex.icon",
                "an integer or character literal whose type is not integral");
        if (k.literal == LiteralKind::IntegerLiteral && imaginary_literal(t))
            return not_supported_because(current_declaration, "ext.gnu",
                                         "an imaginary integer literal");
        m.type = qualified_type::make(type_table.fundamental(k.type), cv_none);
        if (!k.value_known)
            return ill_formed(
                current_declaration,
                "an integer or character literal that no type represents",
                "lex.icon");
        m.evaluation = constness::constant;
        m.value = integer_wrap(b, k.type, v.value);
        m.zero_literal =
            k.literal == LiteralKind::IntegerLiteral && v.value == 0;
        return analysis_result::WellFormed;
    case LiteralKind::FloatingPointLiteral:
        if (!fundamental_type_is_floating(k.type))
            return not_supported_because(
                current_declaration, "lex.fcon",
                "a floating literal whose type is not a floating-point type");
        if (imaginary_literal(t))
            return not_supported_because(current_declaration, "ext.gnu",
                                         "an imaginary floating literal");
        m.type = qualified_type::make(type_table.fundamental(k.type), cv_none);
        m.beyond_integral_constant = true;
        if (!k.value_known)
            return analysis_result::WellFormed;
        if (k.type == FundamentalType::long_double) {
            /* kept as a double, when a double holds it */
            if (v.long_double_in_double) {
                m.evaluation = constness::constant;
                m.value = v.long_double_bits;
            }
            return analysis_result::WellFormed;
        }
        m.evaluation = constness::constant;
        if (k.type == FundamentalType::float_) {
            m.value = floating_kept(std::bit_cast<float>(
                static_cast<uint32_t>(v.floating_bits_low)));
        } else if (k.type == FundamentalType::float16) {
            /* the literal's value is its binary16 bits */
            m.value = half_kept(static_cast<uint32_t>(v.floating_bits_low));
        } else {
            m.value = v.floating_bits_low;
        }
        return analysis_result::WellFormed;
    case LiteralKind::BooleanLiteral:
        /* [lex.bool]/1: "The Boolean literals are the keywords false and
           true.  Such literals are prvalues and have type bool." */
        m.type = qualified_type::make(
            type_table.fundamental(FundamentalType::bool_), cv_none);
        m.evaluation = constness::constant;
        m.value = integer_wrap(b, FundamentalType::bool_, v.value);
        return analysis_result::WellFormed;
    case LiteralKind::PointerLiteral:
        /* [lex.nullptr]/1: "The pointer-literal is the keyword nullptr.
           It is a prvalue of type std::nullptr_t." */
        m.type = qualified_type::make(
            type_table.fundamental(FundamentalType::std_nullptr_t), cv_none);
        m.evaluation = constness::constant;
        m.value = 0;
        return analysis_result::WellFormed;
    case LiteralKind::string_literal: {
        /* [lex.string]/5: "An ordinary string literal has type "array of n
           const char" where n is the size of the string", and so on for
           u8, u, U and L ([lex.string]/6-10); /12: the size counts the
           terminating '\0' */
        if (!string_literal_meaning(t, m))
            return not_supported_because(
                current_declaration, "lex.string",
                "a string literal whose meaning could not be formed");
        return analysis_result::WellFormed;
    }
    default:
        return not_supported_because(current_declaration, "lex.ext",
                                     "a literal of a kind without rules");
    }
}

/*
 * [expr.prim.paren]/1: "A parenthesized expression (E) is a primary
 * expression whose type, value, and value category are identical to those
 * of E."
 */
analysis_result semantic_analysis::parenthesized(SyntaxRef n,
                                                 ExpressionMeaning &m)
{
    if (n.size() != 3 || !n[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return not_supported_because(
            n, "expr.prim", "a primary expression of an unhandled form");
    if (n[1].is(syntax_kind::compound_statement)) {
        /* [ext.gnu] statement expression ({ stmt; ... expr; }) */
        if (!function_state.active)
            return not_supported_because(
                n, "ext.gnu", "a statement expression outside a function");
        scoped_value outer(current_scope);
        open_scope(0, false);
        OwnedArray<SyntaxElement> items;
        for (auto c : n[1].elements()) {
            if (c.is(preprocessing_op_or_punc::LEFT_BRACE,
                     preprocessing_op_or_punc::RIGHT_BRACE))
                continue;
            if (c.is(syntax_kind::statement_seq)) {
                for (auto child : c.elements())
                    items.append(child);
                continue;
            }
            items.append(c);
        }
        analysis_result result = analysis_result::WellFormed;
        OwnedArray<uint32_t> statements;
        size_t body_count = items.size();
        bool has_value =
            body_count > 0 &&
            items[body_count - 1].is(syntax_kind::expression_statement) &&
            items[body_count - 1].size() == 2;
        if (has_value)
            body_count--;
        for (size_t i = 0; i < body_count; i++) {
            uint32_t one = 0;
            result = worse(result, statement(items[i], one));
            statements.append(one);
        }
        uint32_t block = block_statement(n.first_token(), statements);
        uint32_t val_node = 0;
        if (has_value && result == analysis_result::WellFormed) {
            ExpressionMeaning val;
            result = expression(items[items.size() - 1][0], val);
            if (result == analysis_result::WellFormed) {
                if (fundamental_of(val.type) != FundamentalType::void_ &&
                    type_table[val.type.unqualified()].kind !=
                        type::Kind::ClassType) {
                    VTRY_SET(result, operand_value(n, val));
                }
                m = val;
                m.category = ValueCategory::Prvalue;
                m.evaluation = constness::Unknown;
                val_node = val.node;
            }
        } else {
            m = ExpressionMeaning();
            m.type = qualified_type::make(
                type_table.fundamental(FundamentalType::void_), cv_none);
            m.category = ValueCategory::Prvalue;
            m.evaluation = constness::Unknown;
        }
        if (result != analysis_result::WellFormed)
            return result;
        m.node = expression_node(SemanticNode::Kind::statement_expression, m,
                                 n.first_token(), block, val_node);
        return analysis_result::WellFormed;
    }
    return expression(n[1], m);
}

bool semantic_analysis::string_literal_meaning(token_index t,
                                               ExpressionMeaning &m)
{
    const Token &k = tokens[t];
    FundamentalType element = k.type;
    if (element != FundamentalType::char_ &&
        element != FundamentalType::char8_t_ &&
        element != FundamentalType::char16_t_ &&
        element != FundamentalType::char32_t_ &&
        element != FundamentalType::wchar_t_)
        return false;
    qualified_type e =
        qualified_type::make(type_table.fundamental(element), cv_const);
    m.type = qualified_type::make(
        type_table.array_of(
            e,
            static_cast<uint64_t>(tokens.files.value_of(k).string_length) + 1),
        cv_none);
    m.category = ValueCategory::Lvalue;
    m.evaluation = constness::constant;
    m.string_literal = t;
    return true;
}

ExpressionMeaning semantic_analysis::integer_constant(FundamentalType type,
                                                      uint64_t value,
                                                      token_index at)
{
    ExpressionMeaning c;
    c.type = qualified_type::make(type_table.fundamental(type), cv_none);
    c.category = ValueCategory::Prvalue;
    c.evaluation = constness::constant;
    c.value = value;
    c.node = expression_node(SemanticNode::Kind::constant, c, at);
    return c;
}

} // namespace cplusplus
