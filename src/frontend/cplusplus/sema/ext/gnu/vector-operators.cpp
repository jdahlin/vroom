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
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the signed integer vector of a comparison: elements of the element's
   size, as many ([impl.clang]: long for 8 bytes where long is 64 bits) */
type_index types::vector_mask_of(const struct type &vector, uint64_t element,
                                 bool long_is_64)
{
    fundamental_type t = fundamental_type::int_;
    switch (element) {
    case 1:
        t = fundamental_type::signed_char;
        break;
    case 2:
        t = fundamental_type::short_int;
        break;
    case 8:
        t = fundamental_type::long_long_int;
        if (long_is_64)
            t = fundamental_type::long_int;
        break;
    case 16:
        t = fundamental_type::int128;
        break;
    default:
        break;
    }
    return vector_like(vector.kind,
                       qualified_type::make(fundamental(t), cv_none),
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
bool semantic_analysis::vector_scalar_fits(const expression_meaning &scalar,
                                           qualified_type element,
                                           bool &fits) const
{
    fits = true;
    if (scalar.type.unqualified() == element.unqualified())
        return true;
    const implementation_defined_behavior &b = tokens.files.behavior;
    fundamental_type e = fundamental_of(element),
                     s = fundamental_of(scalar.type);
    if (is_integral(element) && is_integral(scalar.type)) {
        if (scalar.evaluation != constness::constant)
            return false;
        unsigned bits = static_cast<unsigned>(size_of_type(element)) * 8;
        if (bits >= 127)
            return true;
        __int128 v = integer_value(b, s, scalar.value);
        __int128 high = (static_cast<__int128>(1) << bits) - 1,
                 low = -(static_cast<__int128>(1) << (bits - 1));
        fits = v >= low && v <= high;
        return true;
    }
    if (!fundamental_type_is_floating(e))
        return false;
    if (scalar.evaluation == constness::constant)
        return constant_representable(scalar, e, fits);
    if (scalar.evaluation != constness::not_constant)
        return false;
    static const auto order = std::to_array<const fundamental_type>(
        {fundamental_type::float16, fundamental_type::float_,
         fundamental_type::double_});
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
bool semantic_analysis::vectors_compatible(qualified_type a,
                                           qualified_type b) const
{
    const struct type x = type_table[a.unqualified()],
                      y = type_table[b.unqualified()];
    return is_vector_kind(x.kind) && is_vector_kind(y.kind) &&
           x.kind != y.kind && x.bound == y.bound &&
           x.operand.unqualified() == y.operand.unqualified();
}

/* each lane of v compared with zero by op: a mask */
analysis_result semantic_analysis::vector_against_zero(
    SyntaxRef n, token_index at, preprocessing_op_or_punc op,
    expression_meaning &v, expression_meaning &m)
{
    expression_meaning zero;
    zero.type = qualified_type::make(
        type_table.fundamental(fundamental_type::int_), cv_none);
    zero.category = value_category::prvalue;
    zero.evaluation = constness::constant;
    zero.node = expression_node(semantic_node::Kind::constant, zero, at);
    return vector_binary(n, at, op, v, zero, m);
}

/* [ext:gnu_vector_size] !v: the lanes that are zero */
analysis_result semantic_analysis::vector_logical_not(SyntaxRef n,
                                                      token_index at,
                                                      expression_meaning &m)
{
    VTRY(r, operand_value(n, m));
    expression_meaning v = m;
    return vector_against_zero(n, at, preprocessing_op_or_punc::EQUAL_EQUAL, v,
                               m);
}

/* [ext:gnu_vector_size] && and || of two vectors of one type, as clang
   does them: both operands evaluated, each lane compared with zero, the
   masks combined */
analysis_result semantic_analysis::vector_logical(SyntaxRef n, token_index at,
                                                  preprocessing_op_or_punc op,
                                                  expression_meaning &left,
                                                  expression_meaning &right,
                                                  expression_meaning &m)
{
    using op_t = preprocessing_op_or_punc;
    VTRY(r, operand_value(n, left));
    VTRY_SET(r, operand_value(n, right));
    if (left.type.unqualified() != right.type.unqualified())
        return not_supported_because(
            n, "ext.gnu",
            "a logical operator on a vector and an operand of another type");
    auto operands = std::to_array<expression_meaning *>({&left, &right});
    std::array<expression_meaning, 2> masks;
    for (int i = 0; i < 2; i++)
        VTRY_SET(r, vector_against_zero(n, at, op_t::EXCLAMATION_EQUAL,
                                        *operands[static_cast<size_t>(i)],
                                        masks[static_cast<size_t>(i)]));
    op_t combined = op_t::BAR;
    if (op == op_t::AMPERSAND_AMPERSAND)
        combined = op_t::AMPERSAND;
    VTRY_SET(r, vector_binary(n, at, combined, masks[0], masks[1], m));
    /* not for the evaluator: clang's gives a true lane 1 where the code
       gives -1 */
    if (r == analysis_result::well_formed && m.node)
        semantics[m.node].evaluation = constness::not_constant;
    return r;
}

analysis_result semantic_analysis::vector_binary(SyntaxRef n, token_index at,
                                                 preprocessing_op_or_punc op,
                                                 expression_meaning &left,
                                                 expression_meaning &right,
                                                 expression_meaning &m)
{
    using op_t = preprocessing_op_or_punc;
    bool compare = op == op_t::LESS || op == op_t::GREATER ||
                   op == op_t::LESS_EQUAL || op == op_t::GREATER_EQUAL ||
                   op == op_t::EQUAL_EQUAL || op == op_t::EXCLAMATION_EQUAL;
    bool shift = op == op_t::LESS_LESS || op == op_t::GREATER_GREATER;
    bool integer_only = shift || op == op_t::PERCENT || op == op_t::AMPERSAND ||
                        op == op_t::BAR || op == op_t::CARET;
    bool lanewise = compare || integer_only || op == op_t::PLUS ||
                    op == op_t::MINUS || op == op_t::STAR || op == op_t::SLASH;
    if (!lanewise)
        return not_supported_because(
            n, "ext.gnu",
            "a vector operand of an operator that does not work lane by lane");
    bool left_vector = is_vector_kind(type_table[left.type.unqualified()].kind),
         right_vector =
             is_vector_kind(type_table[right.type.unqualified()].kind);
    qualified_type vector = left.type;
    if (!left_vector)
        vector = right.type;
    vector = qualified_type::make(vector.unqualified(), cv_none);
    if (left_vector && right_vector &&
        left.type.unqualified() != right.type.unqualified()) {
        if (!vectors_compatible(left.type, right.type))
            /* clang's lax vector conversions */
            return not_supported_because(
                n, "ext.gnu",
                "a binary operator on vectors of different types");
        if (type_table[right.type.unqualified()].kind == type::Kind::ext_vector)
            vector = qualified_type::make(right.type.unqualified(), cv_none);
    }
    const struct type record = type_table[vector.unqualified()];
    qualified_type element = record.operand;
    if (integer_only && !is_integral(element))
        return ill_formed(n,
                          "the operands of this operator shall be vectors of "
                          "integer elements",
                          "ext.gnu");
    expression_meaning *scalar = &right;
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
        bool truncated = record.kind == type::Kind::ext_vector &&
                         scalar->evaluation == constness::not_constant &&
                         is_integral(element) && is_integral(scalar->type);
        if (!shift && !truncated && !vector_scalar_fits(*scalar, element, fits))
            return not_supported_because(
                n, "ext.gnu",
                "a vector operator with a scalar whose fit in the element type "
                "is unknown");
        if (!fits)
            return ill_formed(n,
                              "a scalar cannot be converted to a vector "
                              "element type, as the implicit conversion "
                              "would cause truncation",
                              "ext.gnu");
        VTRY(r, implicit_conversion(n, *scalar, element, false));
    }
    m = expression_meaning();
    m.type = vector;
    /* ([impl.clang] a comparison of vectors of bool is a vector of bool) */
    const struct type &lane = type_table[element.unqualified()];
    bool bits = lane.kind == type::Kind::fundamental &&
                lane.fundamental == fundamental_type::bool_;
    if (compare && !bits)
        m.type = qualified_type::make(
            type_table.vector_mask_of(record, size_of_type(element),
                                      tokens.files.behavior.long_width == 64),
            cv_none);
    m.category = value_category::prvalue;
    m.evaluation = constness::unknown;
    m.beyond_integral_constant = true;
    return binary_built(analysis_result::well_formed, at, op, left, right, m);
}

} // namespace cplusplus
