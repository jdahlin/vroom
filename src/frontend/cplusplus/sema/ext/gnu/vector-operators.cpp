/*
 * vector-operators.cpp: [ext:gnu_vector_size] the binary operators on
 * vectors (GCC manual 6.37, Using Vector Instructions through Built-in
 * Functions): "The types defined in this manner can be used with a subset
 * of normal C operations.  Currently, GCC allows using the following
 * operators on these types: +, -, *, /, unary minus, ^, |, &, ~, %."
 * and "The operations behave like C++ valarrays.  Addition is defined as
 * the addition of the corresponding elements of the operands. ... For
 * convenience, it is allowed to use a binary vector operation where one
 * operand is a scalar.  In that case the compiler transforms the scalar
 * operand into a vector where each element is the scalar from the
 * operation."  The comparisons give "a vector of the same width and number
 * of elements that has a signed integral element type", -1 where true
 * and 0 where false (clang's, as GCC's); the shifts take the elements of
 * the left operand by the right operand's, or by a scalar.
 *
 * What is analysed: two operands of one vector type, or a vector and a
 * scalar the element type holds (vector_scalar_fits: clang's "implicit
 * conversion would cause truncation");
 * a GCC vector with a Clang extended vector of the same element type and
 * count ([ext:clang_ext_vector_type]; clang's "compatible" vector types),
 * whose result is the extended vector's, or the left operand's in a
 * compound assignment; other pairs of vector types (clang's lax
 * conversions) and && || <=> are not.
 * The result is as C's front end builds it (frontend/c/expression.cpp):
 * the scalar converted to the element type, the node left to code
 * generation, which does the lanes.
 */
#include "common/int128.h"
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the integer vector of a comparison: elements of the element's size, as
   many ([impl.clang]: plain char for 1 byte, unsigned where the target's
   char is; for 8 bytes long long, but long where long is 64 bits for an
   ext_vector_type) */
TypeIndex Types::vector_mask_of(const struct Type &vector, uint64_t element,
                                bool long_is_64)
{
    FundamentalType t = FundamentalType::Int;
    switch (element) {
    case 1:
        t = FundamentalType::Char;
        break;
    case 2:
        t = FundamentalType::ShortInt;
        break;
    case 8:
        t = FundamentalType::LongLongInt;
        if (long_is_64 && vector.kind == Type::Kind::ExtVector)
            t = FundamentalType::LongInt;
        break;
    case 16:
        t = FundamentalType::Int128;
        break;
    default:
        break;
    }
    return vector_like(vector.kind,
                       QualifiedType::make(fundamental(t), cv_none),
                       vector.bound);
}

/*
 * Whether the scalar converts to the vector's element type without
 * changing its value, as clang's splat of a scalar operand checks it
 * ("implicit conversion would cause truncation" otherwise): fits is the
 * answer, false when analysis cannot tell.  Of the element's type, yes.  A
 * constant: an integer element holds it in its width, signed or unsigned
 * (clang: unsigned + -1 is allowed); a floating-point element has its value
 * exactly (constant_representable: double 1.1 to float is not, 0.5 is).
 * Not a constant: a floating-point scalar of a type no greater than the
 * element's ([conv.fpprom]'s order: _Float16, float, double); an integer
 * whose width is at most the element's significand (short to float, int to
 * double; int to float is not).  long double, __float128, __bf16 and a
 * non-constant integer to an integer element of another type: not told.
 */
bool SemanticAnalysis::vector_scalar_fits(const ExpressionMeaning &scalar,
                                          QualifiedType element,
                                          bool &fits) const
{
    fits = true;
    if (scalar.type.unqualified() == element.unqualified())
        return true;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    FundamentalType e = fundamental_of(element),
                    s = fundamental_of(scalar.type);
    if (is_integral(element) && is_integral(scalar.type)) {
        if (scalar.evaluation != Constness::Constant)
            return false;
        unsigned bits = static_cast<unsigned>(size_of_type(element)) * 8;
        if (bits >= 127)
            return true;
        common::Int128 v = integer_value(b, s, scalar.value);
        common::Int128 high = (static_cast<common::Int128>(1) << bits) - 1,
                       low = -(static_cast<common::Int128>(1) << (bits - 1));
        fits = v >= low && v <= high;
        return true;
    }
    if (!fundamental_type_is_floating(e))
        return false;
    if (scalar.evaluation == Constness::Constant)
        return constant_representable(scalar, e, fits);
    if (scalar.evaluation != Constness::NotConstant)
        return false;
    static const auto order = std::to_array<const FundamentalType>(
        {FundamentalType::Float16, FundamentalType::Float,
         FundamentalType::Double});
    static const auto precision = std::to_array<const unsigned>({11, 24, 53});
    int element_rank = -1, scalar_rank = -1;
    for (int i = 0; i < 3; i++) {
        if (order[static_cast<size_t>(i)] == e)
            element_rank = i;
        if (order[static_cast<size_t>(i)] == s)
            scalar_rank = i;
    }
    if (element_rank < 0)
        return false;
    if (fundamental_type_is_floating(s)) {
        if (scalar_rank < 0)
            return false;
        fits = scalar_rank <= element_rank;
        return true;
    }
    if (!fundamental_type_is_integral(s))
        return false;
    fits = fundamental_type_width(b, s) <=
           precision[static_cast<size_t>(element_rank)];
    return true;
}

/* [ext:clang_ext_vector_type] a GCC vector and an extended vector of the
   same element type and number of elements: the same values */
bool SemanticAnalysis::vectors_compatible(QualifiedType a,
                                          QualifiedType b) const
{
    const struct Type x = type_table[a.unqualified()],
                      y = type_table[b.unqualified()];
    return is_vector_kind(x.kind) && is_vector_kind(y.kind) &&
           x.kind != y.kind && x.bound == y.bound &&
           x.operand.unqualified() == y.operand.unqualified();
}

/* each lane of v compared with zero by op: a mask */
AnalysisResult SemanticAnalysis::vector_against_zero(SyntaxRef n, TokenIndex at,
                                                     PreprocessingOpOrPunc op,
                                                     ExpressionMeaning &v,
                                                     ExpressionMeaning &m)
{
    ExpressionMeaning zero;
    zero.type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Int), cv_none);
    zero.category = ValueCategory::Prvalue;
    zero.evaluation = Constness::Constant;
    zero.node = expression_node(SemanticNode::Kind::Constant, zero, at);
    return vector_binary(n, at, op, v, zero, m);
}

/* [ext:gnu_vector_size] !v: the lanes that are zero */
AnalysisResult SemanticAnalysis::vector_logical_not(SyntaxRef n, TokenIndex at,
                                                    ExpressionMeaning &m)
{
    VTRY(r, operand_value(n, m));
    ExpressionMeaning v = m;
    return vector_against_zero(n, at, PreprocessingOpOrPunc::EqualEqual, v, m);
}

/* [ext:gnu_vector_size] && and || of two vectors of one type, as clang
   does them: both operands evaluated, each lane compared with zero, the
   masks combined */
AnalysisResult SemanticAnalysis::vector_logical(SyntaxRef n, TokenIndex at,
                                                PreprocessingOpOrPunc op,
                                                ExpressionMeaning &left,
                                                ExpressionMeaning &right,
                                                ExpressionMeaning &m)
{
    using OpT = PreprocessingOpOrPunc;
    VTRY(r, operand_value(n, left));
    VTRY_SET(r, operand_value(n, right));
    /* ([impl.clang] a scalar operand in every lane, where it fits the
       element type as for the arithmetic operators: vector_binary) */
    bool left_vector = is_vector_kind(type_table[left.type.unqualified()].kind),
         right_vector =
             is_vector_kind(type_table[right.type.unqualified()].kind);
    if (left_vector != right_vector) {
        ExpressionMeaning *scalar = &left;
        QualifiedType vector = right.type;
        if (left_vector) {
            scalar = &right;
            vector = left.type;
        }
        vector = QualifiedType::make(vector.unqualified(), cv_none);
        QualifiedType element = type_table[vector.unqualified()].operand;
        bool fits = true;
        /* (any integer that is no constant, for an extended vector of
           integers, as vector_binary's; a bool, 0 or 1, fits every
           integer element) */
        bool truncated =
            (type_table[vector.unqualified()].kind == Type::Kind::ExtVector &&
             scalar->evaluation == Constness::NotConstant &&
             is_integral(element) && is_integral(scalar->type)) ||
            (is_integral(element) &&
             fundamental_of(scalar->type) == FundamentalType::Bool);
        if (is_arithmetic(scalar->type) &&
            (truncated || vector_scalar_fits(*scalar, element, fits))) {
            if (!fits)
                return ill_formed(n,
                                  "a scalar cannot be converted to a vector "
                                  "element type, as the implicit conversion "
                                  "would cause truncation",
                                  "ext.gnu");
            VTRY_SET(r, vector_splat(n, *scalar, vector));
        }
    }
    if (left.type.unqualified() != right.type.unqualified())
        return not_supported_because(
            n, "ext.gnu",
            "a logical operator on a vector and an operand of another type");
    auto operands = std::to_array<ExpressionMeaning *>({&left, &right});
    std::array<ExpressionMeaning, 2> masks;
    for (size_t i = 0; i < 2; i++)
        VTRY_SET(r, vector_against_zero(n, at, OpT::ExclamationEqual,
                                        *operands[i], masks[i]));
    OpT combined = OpT::Bar;
    if (op == OpT::AmpersandAmpersand)
        combined = OpT::Ampersand;
    VTRY_SET(r, vector_binary(n, at, combined, masks[0], masks[1], m));
    /* not for the evaluator: clang's gives a true lane 1 where the code
       gives -1 */
    if (r == AnalysisResult::WellFormed && m.node)
        m.node = semantics.with(m.node, [&](SemanticNode &changed) {
            changed.evaluation = Constness::NotConstant;
        });
    return r;
}

AnalysisResult SemanticAnalysis::vector_binary(SyntaxRef n, TokenIndex at,
                                               PreprocessingOpOrPunc op,
                                               ExpressionMeaning &left,
                                               ExpressionMeaning &right,
                                               ExpressionMeaning &m)
{
    using OpT = PreprocessingOpOrPunc;
    bool compare = op == OpT::Less || op == OpT::Greater ||
                   op == OpT::LessEqual || op == OpT::GreaterEqual ||
                   op == OpT::EqualEqual || op == OpT::ExclamationEqual;
    bool shift = op == OpT::LessLess || op == OpT::GreaterGreater;
    bool integer_only = shift || op == OpT::Percent || op == OpT::Ampersand ||
                        op == OpT::Bar || op == OpT::Caret;
    bool lanewise = compare || integer_only || op == OpT::Plus ||
                    op == OpT::Minus || op == OpT::Star || op == OpT::Slash;
    if (!lanewise)
        return not_supported_because(
            n, "ext.gnu",
            "a vector operand of an operator that does not work lane by lane");
    bool left_vector = is_vector_kind(type_table[left.type.unqualified()].kind),
         right_vector =
             is_vector_kind(type_table[right.type.unqualified()].kind);
    QualifiedType vector = left.type;
    if (!left_vector)
        vector = right.type;
    vector = QualifiedType::make(vector.unqualified(), cv_none);
    if (left_vector && right_vector &&
        left.type.unqualified() != right.type.unqualified()) {
        if (!vectors_compatible(left.type, right.type))
            /* clang's lax vector conversions */
            return not_supported_because(
                n, "ext.gnu",
                "a binary operator on vectors of different types");
        if (type_table[right.type.unqualified()].kind == Type::Kind::ExtVector)
            vector = QualifiedType::make(right.type.unqualified(), cv_none);
    }
    const struct Type record = type_table[vector.unqualified()];
    QualifiedType element = record.operand;
    if (integer_only && !is_integral(element))
        return ill_formed(n,
                          "the operands of this operator shall be vectors of "
                          "integer elements",
                          "ext.gnu");
    ExpressionMeaning *scalar = &right;
    if (right_vector)
        scalar = &left;
    if (!(left_vector && right_vector)) {
        if (!is_arithmetic(scalar->type))
            return ill_formed(
                n, "a vector operator with a non-arithmetic scalar operand",
                "ext.gnu");
        bool fits = true;
        /* [ext:clang_ext_vector_type] clang converts any integer that is
           no constant to an extended vector's integer element, truncated */
        bool truncated = record.kind == Type::Kind::ExtVector &&
                         scalar->evaluation == Constness::NotConstant &&
                         is_integral(element) && is_integral(scalar->type);
        if (!shift && !truncated &&
            !vector_scalar_fits(*scalar, element, fits)) {
            AnalysisResult refused = not_supported_because(
                n, "ext.gnu",
                "a vector operator with a scalar whose fit in the element type "
                "is unknown");
            /* [impl.clang] the scalar a variable whose initializer had an
               error, its value unknown for that error's sake */
            SyntaxElement written = last_element(n.elements());
            if (right_vector)
                written = first_element(n.elements());
            if (n.size() == 3 && written.is_token() &&
                tokens[written.token()].kind == TokenKind::Identifier) {
                LookupResult x = lookup_unqualified(
                    tokens.identifier(written.token()), LookupFilter::Any);
                if (x.entity && entity_table[x.entity].initializer_in_error)
                    unsupported[unsupported.size() - 1].follows_error = true;
            }
            return refused;
        }
        if (!fits)
            return ill_formed(n,
                              "a scalar cannot be converted to a vector "
                              "element type, as the implicit conversion "
                              "would cause truncation",
                              "ext.gnu");
        VTRY(r, implicit_conversion(n, *scalar, element, false));
    }
    m = ExpressionMeaning();
    m.type = vector;
    /* ([impl.clang] a comparison of vectors of bool is a vector of bool) */
    const struct Type &lane = type_table[element.unqualified()];
    bool bits = lane.kind == Type::Kind::Fundamental &&
                lane.fundamental == FundamentalType::Bool;
    if (compare && !bits)
        m.type = QualifiedType::make(
            type_table.vector_mask_of(record, size_of_type(element),
                                      tokens.files.behavior.long_width == 64),
            cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Unknown;
    m.beyond_integral_constant = true;
    return binary_built(AnalysisResult::WellFormed, at, op, left, right, m);
}

} // namespace cplusplus
