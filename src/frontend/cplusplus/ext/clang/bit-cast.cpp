/*
 * bit-cast.cpp: [ext:clang_bit_cast] (clang Language Extensions,
 * __builtin_bit_cast): the primitive libc++'s std::bit_cast is.  [bit.cast]/1:
 * "Returns: An object of type To.  Implicitly creates objects nested within
 * the result.  Each bit of the value representation of the result is equal
 * to the corresponding bit in the object representation of from."
 *
 *     primary-expression:
 *         clang-bit-cast-expression
 *
 *     clang-bit-cast-expression:
 *         __builtin_bit_cast ( type-id , assignment-expression )
 */
#include <math.h>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

node_index parser::clang_bit_cast_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* __builtin_bit_cast */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after __builtin_bit_cast", "ext.clang");
    flag_set greater(greater_is_operator, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::COMMA))
        return expected("',' after the type-id", "ext.clang");
    assignment_expression();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end __builtin_bit_cast", "ext.clang");
    return finish_node(syntax_kind::clang_bit_cast_expression, mark, first);
}

/* the binary16 bits of a _Float16 value kept as a double's bits, a NaN's
   payload with it */
uint32_t half_storage_bits(uint64_t kept)
{
    uint32_t sign = static_cast<uint32_t>(kept >> 48) & 0x8000;
    double v = fabs(floating_value(kept));
    if (isnan(v)) {
        uint32_t payload = static_cast<uint32_t>(kept >> 42) & 0x3ff;
        if (!payload)
            payload = 0x200;
        return sign | 0x7c00 | payload;
    }
    if (isinf(v))
        return sign | 0x7c00;
    if (v == 0)
        return sign;
    int exponent = 0;
    frexp(v, &exponent);
    if (exponent < -13)
        return sign | static_cast<uint32_t>(ldexp(v, 24));
    uint32_t significand = static_cast<uint32_t>(ldexp(v, 11 - exponent));
    return sign | static_cast<uint32_t>(exponent + 14) << 10 |
           (significand & 0x3ff);
}

/* the kept value of binary16 bits */
uint64_t half_kept(uint32_t bits)
{
    uint32_t exponent = bits >> 10 & 31;
    uint64_t sign = static_cast<uint64_t>(bits & 0x8000) << 48;
    uint64_t fraction = bits & 0x3ff;
    if (exponent == 31)
        return sign | UINT64_C(0x7ff0000000000000) | fraction << 42;
    double significand = static_cast<double>(fraction);
    if (exponent)
        significand += 1024;
    else
        exponent = 1;
    return sign |
           floating_kept(ldexp(significand, static_cast<int>(exponent) - 25));
}

bool bit_cast_kept(const implementation_defined_behavior &behavior,
                   fundamental_type from, fundamental_type to, uint64_t kept,
                   uint64_t &result)
{
    /* the object representation of from's value */
    uint64_t bits = kept;
    if (from == fundamental_type::float_) {
        bits = float_storage_bits(kept);
    } else if (from == fundamental_type::bfloat16) {
        /* __bf16 is a float's upper half */
        bits = float_storage_bits(kept) >> 16;
    } else if (from == fundamental_type::float16) {
        bits = half_storage_bits(kept);
    } else if (from != fundamental_type::double_ &&
               (!fundamental_type_is_integral(from) ||
                fundamental_type_width(behavior, from) > 64)) {
        return false;
    }
    if (to == fundamental_type::float16) {
        result = half_kept(static_cast<uint32_t>(bits));
        return true;
    }
    if (to == fundamental_type::float_ || to == fundamental_type::bfloat16) {
        uint32_t b32 = static_cast<uint32_t>(bits);
        if (to == fundamental_type::bfloat16)
            b32 <<= 16;
        uint32_t fraction = b32 & UINT32_C(0x007fffff);
        if ((b32 & UINT32_C(0x7f800000)) == UINT32_C(0x7f800000) && fraction) {
            result = static_cast<uint64_t>(b32 & UINT32_C(0x80000000)) << 32 |
                     UINT64_C(0x7ff0000000000000) |
                     static_cast<uint64_t>(fraction) << 29;
            return true;
        }
        float f;
        memcpy(&f, &b32, sizeof f);
        result = floating_kept(f);
        return true;
    }
    if (to == fundamental_type::double_) {
        result = bits;
        return true;
    }
    if (!fundamental_type_is_integral(to) ||
        fundamental_type_width(behavior, to) > 64)
        return false;
    /* [bit.cast]/2: a value representation that is no value of bool is
       undefined: not a constant */
    if (to == fundamental_type::bool_ && bits > 1)
        return false;
    unsigned width = fundamental_type_width(behavior, to);
    if (width < 64)
        bits &= (static_cast<uint64_t>(1) << width) - 1;
    result = integer_wrap(behavior, to, bits);
    return true;
}

/* [ext:clang_bit_cast] a prvalue of the type-id's type.  [bit.cast]/1:
   "sizeof(To) == sizeof(From) is true"; analysis handles arithmetic,
   pointer, vector and trivially copyable class types (a class's value is not
   folded).  [bit.cast]/3: a constant expression unless a type is a pointer
   type (among others); folded here for arithmetic types up to 64 bits */
analysis_result semantic_analysis::clang_bit_cast(SyntaxRef n,
                                                  expression_meaning &m)
{
    qualified_type to;
    VTRY(r, type_id(n[2], to));
    VTRY_SET(r, expression(n[4], m));
    if (depends_on_template_parameter(to) ||
        depends_on_template_parameter(m.type))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_bit_cast with a dependent type or operand");
    to = qualified_type::make(to.unqualified(), cv_none);
    bool pointer = is_pointer(to) || is_pointer(m.type);
    /* arithmetic types (__bf16 among them, which no arithmetic conversion
       takes), pointers, and [bit.cast]/1's trivially copyable classes */
    const qualified_type both[] = {to, m.type};
    for (size_t side = 0; side < 2; side++) {
        qualified_type t = both[side];
        /* [basic.types.general]/9: an array of trivially copyable
           elements is trivially copyable (std::bit_cast of a char array:
           V8's heap snapshot generator) */
        while (side == 1 &&
               type_table[t.unqualified()].kind == type_kind::array &&
               type_table[t.unqualified()].bound_known)
            t = type_table[t.unqualified()].operand;
        const struct type &x = type_table[t.unqualified()];
        /* ([ext:gnu_vector_size], [ext:clang_ext_vector_type] vectors,
           trivially copyable: libc++'s __find_first_set casts a vector of
           bool to an integer) */
        /* ([basic.types]/9: an enumeration is a scalar type,
           trivially copyable: std::bit_cast of a V8 enum class) */
        if (is_arithmetic(t) || is_pointer(t) || is_vector_kind(x.kind) ||
            x.kind == type_kind::enumeration ||
            (x.kind == type_kind::fundamental &&
             x.fundamental == fundamental_type::bfloat16))
            continue;
        if (x.kind != type_kind::class_type ||
            entity_table[x.entity].kind != entity_kind::class_type)
            return not_supported_because(n, "bit.cast",
                                         "__builtin_bit_cast of this type");
        require_complete(x.entity);
        bool known = true;
        bool copyable = class_trivially_copyable(x.entity, known);
        if (!known)
            return not_supported_because(
                n, "bit.cast",
                "__builtin_bit_cast of a class whose triviality is not known");
        if (!copyable)
            return ill_formed(n,
                              "__builtin_bit_cast requires trivially copyable "
                              "types",
                              "bit.cast");
    }
    if (size_of_type(to) != size_of_type(m.type))
        return ill_formed(n,
                          "__builtin_bit_cast requires sizeof(To) == "
                          "sizeof(From)",
                          "bit.cast");
    /* (an array operand is its object, not a pointer to its first
       element: [bit.cast]/2 its object representation) */
    if (type_table[m.type.unqualified()].kind != type_kind::array)
        VTRY_SET(r, operand_value(n, m));
    uint64_t value = 0;
    if (pointer)
        m.evaluation = constness::not_constant;
    else if (m.evaluation == constness::constant &&
             bit_cast_kept(tokens.files.behavior, fundamental_of(m.type),
                           fundamental_of(to), m.value, value))
        m.value = value;
    else if (m.evaluation == constness::constant)
        m.evaluation = constness::unknown;
    m.type = to;
    m.zero_literal = false;
    /* ([expr.prim]: the result is a prvalue, of an array operand too) */
    m.category = value_category::prvalue;
    converted(m, conversion_kind::bit_cast);
    return analysis_result::well_formed;
}

} // namespace cplusplus
