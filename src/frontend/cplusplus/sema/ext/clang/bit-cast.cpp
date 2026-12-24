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
#include <array>
#include <bit>
#include <math.h>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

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
    auto significand = static_cast<uint32_t>(ldexp(v, 11 - exponent));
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
    auto significand = static_cast<double>(fraction);
    if (exponent)
        significand += 1024;
    else
        exponent = 1;
    return sign |
           floating_kept(ldexp(significand, static_cast<int>(exponent) - 25));
}

bool bit_cast_kept(const ImplementationDefinedBehavior &behavior,
                   FundamentalType from, FundamentalType to, uint64_t kept,
                   uint64_t &result)
{
    /* the object representation of from's value */
    uint64_t bits = kept;
    if (from == FundamentalType::Float) {
        bits = float_storage_bits(kept);
    } else if (from == FundamentalType::Bfloat16) {
        /* __bf16 is a float's upper half */
        bits = float_storage_bits(kept) >> 16;
    } else if (from == FundamentalType::Float16) {
        bits = half_storage_bits(kept);
    } else if (from != FundamentalType::Double &&
               (!fundamental_type_is_integral(from) ||
                fundamental_type_width(behavior, from) > 64)) {
        return false;
    }
    if (to == FundamentalType::Float16) {
        result = half_kept(static_cast<uint32_t>(bits));
        return true;
    }
    if (to == FundamentalType::Float || to == FundamentalType::Bfloat16) {
        auto b32 = static_cast<uint32_t>(bits);
        if (to == FundamentalType::Bfloat16)
            b32 <<= 16;
        uint32_t fraction = b32 & UINT32_C(0x007fffff);
        if ((b32 & UINT32_C(0x7f800000)) == UINT32_C(0x7f800000) && fraction) {
            result = static_cast<uint64_t>(b32 & UINT32_C(0x80000000)) << 32 |
                     UINT64_C(0x7ff0000000000000) |
                     static_cast<uint64_t>(fraction) << 29;
            return true;
        }
        result = floating_kept(std::bit_cast<float>(b32));
        return true;
    }
    if (to == FundamentalType::Double) {
        result = bits;
        return true;
    }
    if (!fundamental_type_is_integral(to) ||
        fundamental_type_width(behavior, to) > 64)
        return false;
    /* [bit.cast]/2: a value representation that is no value of bool is
       undefined: not a constant */
    if (to == FundamentalType::Bool && bits > 1)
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
AnalysisResult SemanticAnalysis::clang_bit_cast(SyntaxRef n,
                                                ExpressionMeaning &m)
{
    VTRY_VALUE(to, type_id(first_element(n.elements(2))));
    VTRY(r, expression(first_element(n.elements(4)), m));
    if (depends_on_template_parameter(to) ||
        depends_on_template_parameter(m.type))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_bit_cast with a dependent type or operand");
    to = QualifiedType::make(to.unqualified(), cv_none);
    /* ([bit.cast]/3: no constant with a pointer or a pointer to member) */
    bool pointer =
        is_pointer(to) || is_pointer(m.type) ||
        type_table[to.unqualified()].kind == Type::Kind::PointerToMember ||
        type_table[m.type.unqualified()].kind == Type::Kind::PointerToMember;
    /* arithmetic types (__bf16 among them, which no arithmetic conversion
       takes), pointers, and [bit.cast]/1's trivially copyable classes */
    const auto both = std::to_array<const QualifiedType>({to, m.type});
    for (size_t side = 0; side < 2; side++) {
        QualifiedType t = both[side];
        /* [basic.types]/9: an array of trivially copyable
           elements is trivially copyable (std::bit_cast of a char array:
           V8's heap snapshot generator) */
        while (side == 1 &&
               type_table[t.unqualified()].kind == Type::Kind::Array &&
               type_table[t.unqualified()].bound_known)
            t = type_table[t.unqualified()].operand;
        const struct Type &x = type_table[t.unqualified()];
        /* ([ext:gnu_vector_size], [ext:clang_ext_vector_type] vectors,
           trivially copyable: libc++'s __find_first_set casts a vector of
           bool to an integer) */
        /* ([basic.types]/9: an enumeration, a pointer to member and
           std::nullptr_t are scalar types, trivially copyable: std::bit_cast of a V8 enum
           class) */
        if (is_arithmetic(t) || is_pointer(t) || is_vector_kind(x.kind) ||
            x.kind == Type::Kind::Enumeration ||
            x.kind == Type::Kind::PointerToMember ||
            (x.kind == Type::Kind::Fundamental &&
             (x.fundamental == FundamentalType::Bfloat16 ||
              x.fundamental == FundamentalType::StdNullptrT)))
            continue;
        if (x.kind != Type::Kind::ClassType ||
            entity_table[x.entity].kind != Entity::Kind::ClassType)
            return not_supported_because(n, "bit.cast",
                                         "__builtin_bit_cast of this type");
        require_complete(declared_or_none(x.entity));
        if (!class_trivially_copyable(class_of(t)))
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
    if (type_table[m.type.unqualified()].kind != Type::Kind::Array)
        VTRY_SET(r, operand_value(n, m));
    uint64_t value = 0;
    if (pointer)
        m.evaluation = Constness::NotConstant;
    else if (m.evaluation == Constness::Constant &&
             bit_cast_kept(tokens.files.behavior, fundamental_of(m.type),
                           fundamental_of(to), m.value, value))
        m.value = value;
    else if (m.evaluation == Constness::Constant)
        m.evaluation = Constness::Unknown;
    m.type = to;
    m.zero_literal = false;
    /* ([expr.prim]: the result is a prvalue, of an array operand too) */
    m.category = ValueCategory::Prvalue;
    converted(m, ConversionKind::BitCast);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
