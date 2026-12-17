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
bool SemanticAnalysis::imaginary_literal(TokenIndex t) const
{
    OwnedBuffer spelling;
    tokens.files.spelling(tokens.preprocessing(t), spelling.get());
    /* a number (no string's or character's), its suffix made of i or j
       and the standard's letters only: 1_widget is a user-defined one */
    const char *text = spelling.data();
    if (!spelling.size() ||
        !((text[0] >= '0' && text[0] <= '9') || text[0] == '.'))
        return false;
    const bool hex = spelling.size() > 1 && (text[1] == 'x' || text[1] == 'X');
    /* (a suffix beginning with _ is a user-defined one, [usrlit.suffix]) */
    if (memchr(text, '_', spelling.size()))
        return false;
    bool imaginary = false;
    for (size_t i = spelling.size(); i-- > 0;) {
        const char c = text[i];
        if (c == 'i' || c == 'I' || c == 'j' || c == 'J')
            imaginary = true;
        else if ((c >= '0' && c <= '9') || c == '.' ||
                 (hex && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))))
            break;
        else if (c != 'f' && c != 'F' && c != 'l' && c != 'L' && c != 'u' &&
                 c != 'U')
            return false;
    }
    return imaginary;
}

/* [ext:gnu_complex] an imaginary constant is the complex value (0, x) */
AnalysisResult SemanticAnalysis::literal(TokenIndex t, ExpressionMeaning &m)
{
    VTRY(r, real_literal(t, m));
    const LiteralKind kind = tokens[t].literal;
    if ((kind != LiteralKind::IntegerLiteral &&
         kind != LiteralKind::FloatingPointLiteral) ||
        !imaginary_literal(t))
        return r;
    const QualifiedType part = m.type;
    const FundamentalType f = fundamental_of(part);
    ExpressionMeaning zero = integer_constant(FundamentalType::Int, 0, t);
    InitializedValue re, im;
    VTRY(a, initialize_with(current_declaration, zero, part, InitForm::Copy)
                .into(re));
    ExpressionMeaning value = m;
    if (fundamental_type_is_integral(f))
        value = integer_constant(f, m.value, t);
    else
        value.node = expression_node(SemanticNode::Kind::Constant, value, t);
    VTRY(c, initialize_with(current_declaration, value, part, InitForm::Copy)
                .into(im));
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type_table.complex_of(part), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = combined_constness(re.evaluation, im.evaluation);
    m.beyond_integral_constant = true;
    m.node = expression_node(SemanticNode::Kind::ComplexValue, m, t, re.node,
                             im.node);
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::real_literal(TokenIndex t,
                                              ExpressionMeaning &m)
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
        /* (from C++14 the library's operator""i may be what the suffix
           names) */
        if (k.literal == LiteralKind::IntegerLiteral && imaginary_literal(t) &&
            b.edition >= StandardEdition::Cplusplus14)
            return not_supported_because(current_declaration, "ext.gnu",
                                         "an imaginary integer literal");
        m.type = QualifiedType::make(type_table.fundamental(k.type), cv_none);
        if (!k.value_known)
            return ill_formed(
                current_declaration,
                "an integer or character literal that no type represents",
                "lex.icon");
        m.evaluation = Constness::Constant;
        m.value = integer_wrap(b, k.type, v.value);
        m.zero_literal =
            k.literal == LiteralKind::IntegerLiteral && v.value == 0;
        return AnalysisResult::WellFormed;
    case LiteralKind::FloatingPointLiteral:
        if (!fundamental_type_is_floating(k.type) &&
            k.type != FundamentalType::Float128)
            return not_supported_because(
                current_declaration, "lex.fcon",
                "a floating literal whose type is not a floating-point type");
        if (imaginary_literal(t) && b.edition >= StandardEdition::Cplusplus14)
            return not_supported_because(current_declaration, "ext.gnu",
                                         "an imaginary floating literal");
        m.type = QualifiedType::make(type_table.fundamental(k.type), cv_none);
        m.beyond_integral_constant = true;
        if (!k.value_known)
            return AnalysisResult::WellFormed;
        if (k.type == FundamentalType::LongDouble ||
            k.type == FundamentalType::Float128) {
            /* kept as a double, when a double holds it */
            if (v.long_double_in_double) {
                m.evaluation = Constness::Constant;
                m.value = v.long_double_bits;
            }
            return AnalysisResult::WellFormed;
        }
        m.evaluation = Constness::Constant;
        if (k.type == FundamentalType::Float) {
            m.value = floating_kept(std::bit_cast<float>(
                static_cast<uint32_t>(v.floating_bits_low)));
        } else if (k.type == FundamentalType::Float16) {
            /* the literal's value is its binary16 bits */
            m.value = half_kept(static_cast<uint32_t>(v.floating_bits_low));
        } else {
            m.value = v.floating_bits_low;
        }
        return AnalysisResult::WellFormed;
    case LiteralKind::BooleanLiteral:
        /* [lex.bool]/1: "The Boolean literals are the keywords false and
           true.  Such literals are prvalues and have type bool." */
        m.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Bool), cv_none);
        m.evaluation = Constness::Constant;
        m.value = integer_wrap(b, FundamentalType::Bool, v.value);
        return AnalysisResult::WellFormed;
    case LiteralKind::PointerLiteral:
        /* [lex.nullptr]/1: "The pointer-literal is the keyword nullptr.
           It is a prvalue of type std::nullptr_t." */
        m.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::StdNullptrT), cv_none);
        m.evaluation = Constness::Constant;
        m.value = 0;
        return AnalysisResult::WellFormed;
    case LiteralKind::StringLiteral: {
        /* [lex.string]/5: "An ordinary string literal has type "array of n
           const char" where n is the size of the string", and so on for
           u8, u, U and L ([lex.string]/6-10); /12: the size counts the
           terminating '\0' */
        if (!string_literal_meaning(t, m))
            return not_supported_because(
                current_declaration, "lex.string",
                "a string literal whose meaning could not be formed");
        return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::parenthesized(SyntaxRef n,
                                               ExpressionMeaning &m)
{
    if (n.size() != 3 ||
        !first_element(n.elements()).is(PreprocessingOpOrPunc::LeftParenthesis))
        return not_supported_because(
            n, "expr.prim", "a primary expression of an unhandled form");
    if (first_element(n.elements(1)).is(SyntaxKind::CompoundStatement)) {
        /* [ext.gnu] statement expression ({ stmt; ... expr; }) */
        if (!function_state.active)
            return not_supported_because(
                n, "ext.gnu", "a statement expression outside a function");
        ScopedValue outer(current_scope);
        open_scope({}, false);
        OwnedArray<SyntaxElement> items;
        for (auto c : first_element(n.elements(1)).elements()) {
            if (c.is(PreprocessingOpOrPunc::LeftBrace,
                     PreprocessingOpOrPunc::RightBrace))
                continue;
            if (c.is(SyntaxKind::StatementSeq)) {
                for (auto child : c.elements())
                    items.append(child);
                continue;
            }
            items.append(c);
        }
        AnalysisResult result = AnalysisResult::WellFormed;
        OwnedArray<SemanticIndex> statements;
        size_t body_count = items.size();
        bool has_value =
            body_count > 0 &&
            items[body_count - 1].is(SyntaxKind::ExpressionStatement) &&
            items[body_count - 1].size() == 2;
        if (has_value)
            body_count--;
        for (size_t i = 0; i < body_count; i++) {
            SemanticIndex one = {};
            result = worse(result, statement(items[i], one));
            statements.append(one);
        }
        SemanticIndex block = block_statement(n.first_token(), statements);
        SemanticIndex val_node = {};
        if (has_value && result == AnalysisResult::WellFormed) {
            ExpressionMeaning val;
            result = expression(
                first_element(items[items.size() - 1].elements()), val);
            if (result == AnalysisResult::WellFormed) {
                if (fundamental_of(val.type) != FundamentalType::Void &&
                    type_table[val.type.unqualified()].kind !=
                        Type::Kind::ClassType) {
                    VTRY_SET(result, operand_value(n, val));
                }
                /* [ext:gnu_statement_expressions]: the result of class
                   type is a prvalue copy-initialized from the last
                   expression ([dcl.init]/17.6), a glvalue's by a
                   constructor: clang moves no local implicitly */
                if (val.category != ValueCategory::Prvalue &&
                    type_table[val.type.unqualified()].kind ==
                        Type::Kind::ClassType) {
                    QualifiedType object =
                        QualifiedType::make(val.type.unqualified(), cv_none);
                    VTRY_VALUE(copy,
                               initialize_with(n, val, object, InitForm::Copy));
                    val.node = copy.node;
                    val.type = object;
                }
                m = val;
                m.category = ValueCategory::Prvalue;
                m.evaluation = Constness::Unknown;
                val_node = val.node;
            }
        } else {
            m = ExpressionMeaning();
            m.type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none);
            m.category = ValueCategory::Prvalue;
            m.evaluation = Constness::Unknown;
        }
        if (result != AnalysisResult::WellFormed)
            return result;
        m.node = expression_node(SemanticNode::Kind::StatementExpression, m,
                                 n.first_token(), block, val_node);
        return AnalysisResult::WellFormed;
    }
    return expression(first_element(n.elements(1)), m);
}

bool SemanticAnalysis::string_literal_meaning(TokenIndex t,
                                              ExpressionMeaning &m)
{
    const Token &k = tokens[t];
    FundamentalType element = k.type;
    if (element != FundamentalType::Char &&
        element != FundamentalType::Char8T &&
        element != FundamentalType::Char16T &&
        element != FundamentalType::Char32T &&
        element != FundamentalType::WcharT)
        return false;
    QualifiedType e =
        QualifiedType::make(type_table.fundamental(element), cv_const);
    m.type = QualifiedType::make(
        type_table.array_of(
            e,
            static_cast<uint64_t>(tokens.files.value_of(k).string_length) + 1),
        cv_none);
    m.category = ValueCategory::Lvalue;
    m.evaluation = Constness::Constant;
    m.string_literal = t;
    return true;
}

ExpressionMeaning SemanticAnalysis::integer_constant(FundamentalType type,
                                                     uint64_t value,
                                                     TokenIndex at)
{
    ExpressionMeaning c;
    c.type = QualifiedType::make(type_table.fundamental(type), cv_none);
    c.category = ValueCategory::Prvalue;
    c.evaluation = Constness::Constant;
    c.value = value;
    c.node = expression_node(SemanticNode::Kind::Constant, c, at);
    return c;
}

} // namespace cplusplus
