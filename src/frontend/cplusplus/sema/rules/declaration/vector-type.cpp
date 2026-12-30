/*
 * vector-type.cpp: [ext:gnu_vector_size], [ext:clang_ext_vector_type] the
 * type vector_size(BYTES) and ext_vector_type(LANES) make of the type they
 * are written on (GCC manual, "Using Vector Instructions through Built-in
 * Functions"; clang Language Extensions, "Vectors and Extended Vectors").
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_expression;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

bool is_lane_type(Type type, bool extended)
{
    if (type.is_unscoped_enumeration())
        return extended;
    if (!type.is_arithmetic())
        return false;
    return extended || type.fundamental_type() != FundamentalType::Bool;
}

/* [ext:clang_matrix_type]: a matrix's number of rows or columns (clang's
   words) */
static Analysed<uint32_t> matrix_dimension(Context &context, Location at,
                                           const char *which,
                                           SyntaxElement written)
{
    auto number = ExpressionRules(context).expression(written);
    if (!number)
        return number.failure();
    if (number->is_value_dependent())
        return context.not_yet(written, "ext:clang_matrix_type",
                               "a matrix of dependent size");
    Optional<ConstantValue> value;
    if (number->type().unqualified().is_integral()) {
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Argument,
                      .written = {},
                      .place = number->where()});
        auto read = initialization.pointer_value(*number);
        if (!read)
            return read.failure();
        auto known = initialization.constant_value(*read);
        if (!known)
            return known.failure();
        value = *known;
    }
    if (!value)
        return context.ill_formed(at, "ext:clang_matrix_type",
                                  "matrix_type attribute requires an integer "
                                  "constant");
    if (value->low == 0)
        return context.ill_formed(at, "ext:clang_matrix_type",
                                  "zero matrix size");
    constexpr uint64_t largest = (1U << 20) - 1;
    if (value->low > largest)
        return context.ill_formed(at, "ext:clang_matrix_type",
                                  "matrix {} size too large", which);
    return static_cast<uint32_t>(value->low);
}

static Analysed<Type> matrix_type(Context &context,
                                  AttributeEffects::VectorSize asked, Type type)
{
    const char *subclause = "ext:clang_matrix_type";
    if (type.is_dependent() || type.is_placeholder() || type.is_decltype_auto())
        return context.not_yet(asked.at, subclause,
                               "a matrix of a dependent or placeholder type");
    Type element = context.unqualified(type);
    /* (clang: a number of the target's registers, no bool, no _BitInt) */
    if (type.as_array() || !element.is_arithmetic() ||
        element.is_enumeration() ||
        element.fundamental_type() == FundamentalType::Bool ||
        is_bit_int(element.fundamental_type()))
        return context.ill_formed(asked.at, subclause,
                                  "invalid matrix element type '{}'", type);
    Location at = context.location(asked.at);
    auto rows = matrix_dimension(context, at, "row", asked.size);
    if (!rows)
        return rows.failure();
    auto columns = matrix_dimension(context, at, "column", asked.columns);
    if (!columns)
        return columns.failure();
    return context.matrix_of(context.array_of(element, *rows), *columns)
        .qualified(type.qualifiers());
}

Failed matrix_of_no_typedef(Context &context, SyntaxElement attribute)
{
    return context.ill_formed(attribute, "ext:clang_matrix_type",
                              "'matrix_type' attribute only applies to "
                              "typedefs");
}

/* [impl.clang]: whether T may be the element of a vector of ACLE's <arm_neon.h> */
static bool is_neon_lane(Type type, VectorKind kind)
{
    if (type.form() != TypeForm::Fundamental)
        return false;
    switch (type.fundamental_type()) {
    case FundamentalType::UnsignedChar:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::UnsignedLongInt:
    case FundamentalType::UnsignedLongLongInt:
        return true;
    case FundamentalType::SignedChar:
    case FundamentalType::ShortInt:
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
    case FundamentalType::LongInt:
    case FundamentalType::LongLongInt:
    case FundamentalType::Float:
    case FundamentalType::Double:
    case FundamentalType::Float16:
    case FundamentalType::Fp16:
    case FundamentalType::Bfloat16:
        return kind == VectorKind::Neon;
    default:
        return false;
    }
}

/* [impl.clang] neon_vector_type(N), neon_polyvector_type(N): N lanes, in a
   register of 64 or 128 bits (ACLE, "Vector data types") */
static Analysed<Type> neon_vector_type(Context &context,
                                       AttributeEffects::VectorSize asked,
                                       Type type)
{
    Location at = context.location(asked.at);
    Type element = context.unqualified(type);
    if (!context.is_arm64())
        return context.ill_formed(at, "impl.clang",
                                  "'neon_vector_type' attribute is not "
                                  "supported on targets missing 'neon'");
    if (type.is_dependent())
        return context.not_yet(asked.at, "impl.clang",
                               "a NEON vector of a dependent type");
    if (!is_neon_lane(element, asked.kind))
        return context.ill_formed(at, "impl.clang",
                                  "invalid vector element type '{}'", type);
    auto written = ExpressionRules(context).expression(asked.size);
    if (!written)
        return written.failure();
    /* (clang has none of a dependent size either) */
    if (written->is_value_dependent())
        return context.ill_formed(at, "impl.clang",
                                  "'neon_vector_type' attribute requires an "
                                  "integer constant");
    auto lanes = vector_lanes(context, at, element, *written, true);
    if (!lanes)
        return lanes.failure();
    uint64_t bits = uint64_t{context.layout(element)->size} * *lanes * 8;
    if (bits != 64 && bits != 128)
        return context.ill_formed(at, "impl.clang",
                                  "Neon vector size must be 64 or 128 bits");
    return context.vector_of(element, *lanes, asked.kind)
        .qualified(type.qualifiers());
}

Analysed<Type> vector_type(Context &context, AttributeEffects::VectorSize asked,
                           Type type)
{
    /* (no size: reported) */
    if (!asked.at || !asked.size)
        return type;
    if (asked.columns)
        return matrix_type(context, asked, type);
    if (asked.kind == VectorKind::Neon ||
        asked.kind == VectorKind::NeonPolynomial)
        return neon_vector_type(context, asked, type);
    const char *subclause = "ext:gnu_vector_size";
    const bool extended = asked.kind == VectorKind::Extended;
    if (extended)
        subclause = "ext:clang_ext_vector_type";
    Type element = context.unqualified(type);
    CvQualifiers cv = type.qualifiers();
    if (type.is_placeholder() || type.is_decltype_auto())
        return context.not_yet(asked.at, subclause,
                               "a vector of a placeholder type");
    if (type.as_array() ||
        (!type.is_dependent() && !is_lane_type(element, extended))) {
        Failed failed = context.ill_formed(
            asked.at, subclause, "invalid vector element type '{}'", type);
        if (context.is_trapping())
            return failed;
        return type;
    }
    auto written = ExpressionRules(context).expression(asked.size);
    if (!written)
        return written.failure();
    /* [temp.dep.type]/9: known at instantiation; an extended vector's lanes
       are, whatever its element */
    if (written->is_value_dependent() || (type.is_dependent() && !extended))
        return context.dependent_vector_of(element, *written, extended)
            .qualified(cv);
    auto lanes = vector_lanes(context, context.location(asked.at), element,
                              *written, extended);
    /* ([impl.clang]: an ill-formed attribute, reported, makes no vector) */
    if (!lanes && lanes.failure().why == Failure::Diagnosed &&
        !context.is_trapping())
        return type;
    if (!lanes)
        return lanes.failure();
    return context.vector_of(element, *lanes, extended).qualified(cv);
}

Analysed<Type> in_address_space(Context &context,
                                AttributeEffects::AddressSpace asked, Type type)
{
    if (!asked.at)
        return type;
    const char *subclause = "ext:clang_address_space";
    if (type.is_placeholder() || type.is_decltype_auto() || type.as_reference())
        return context.not_yet(asked.at, subclause,
                               "an address space of a placeholder or a "
                               "reference type");
    auto written = ExpressionRules(context).expression(asked.number);
    if (!written)
        return written.failure();
    if (written->is_value_dependent())
        return context.not_yet(asked.at, subclause,
                               "a value-dependent address space");
    Optional<ConstantValue> value;
    if (!written->type().as_array() &&
        written->type().unqualified().is_integral()) {
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Argument,
                      .written = {},
                      .place = written->where()});
        auto read = initialization.pointer_value(*written);
        if (!read)
            return read.failure();
        auto known = initialization.constant_value(*read);
        if (!known)
            return known.failure();
        value = *known;
    }
    if (!value)
        return context.ill_formed(asked.at, subclause,
                                  "'address_space' attribute requires an "
                                  "integer constant");
    if (context.is_signed(written->type().fundamental_type()) &&
        static_cast<int64_t>(value->low) < 0)
        return context.ill_formed(asked.at, subclause,
                                  "address space is negative");
    /* (what clang's qualifiers have room for) */
    if (value->low > 8388580)
        return context.ill_formed(asked.at, subclause,
                                  "address space is larger than the maximum "
                                  "supported (8388580)");
    if (value->low > CvQualifiers::spaces)
        return context.not_yet(asked.at, subclause,
                               "an address space of a number above 14");
    if (context.has_narrow_pointers() && value->low == CvQualifiers::spaces)
        return context.not_yet(asked.at, subclause,
                               "address space 14 where a pointer can be "
                               "__ptr32");
    auto space = static_cast<uint8_t>(value->low + 1);
    uint8_t already = type.element_type().qualifiers().space;
    if (already && already != space)
        return context.ill_formed(asked.at, subclause,
                                  "multiple address spaces specified for type");
    return context.qualified(type, {.space = space});
}

Analysed<uint32_t> vector_lanes(Context &context, Location at, Type element,
                                Expression written, bool extended)
{
    const char *subclause = "ext:gnu_vector_size";
    if (extended)
        subclause = "ext:clang_ext_vector_type";
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Argument,
                  .written = {},
                  .place = written.where()});
    Expression number = written;
    if (!written.type().as_array())
        number = ConversionRules(context).promote_enumeration(written);
    Optional<ConstantValue> value;
    Type type = context.unqualified(number.type());
    if (type.is_integral()) {
        auto read = initialization.pointer_value(number);
        if (!read)
            return read.failure();
        auto known = initialization.constant_value(*read);
        if (!known)
            return known.failure();
        value = *known;
    } else {
        type = Type::fundamental(context.size_type());
        auto known =
            initialization.converted_constant(type, number, "vector size");
        if (!known)
            return known.failure();
        value = *known;
    }
    if (!value)
        return context.ill_formed(at, subclause,
                                  "a vector attribute requires an integer "
                                  "constant");
    /* (judged as the number it is: of 128 bits, it may be negative or have
       more than 64) */
    FundamentalType which = type.representation();
    common::Int128 wide = context.integer_of(*value, which);
    if (wide < 0 && context.is_signed(which))
        return context.ill_formed(at, subclause,
                                  "vector must have non-negative size");
    if (static_cast<common::UInt128>(wide) > UINT64_MAX)
        return context.ill_formed(at, subclause, "vector size too large");
    auto size = static_cast<uint64_t>(wide);
    if (!size)
        return context.ill_formed(at, subclause, "zero vector size");
    uint64_t lanes = size;
    if (!extended) {
        auto layout = context.layout(element);
        if (!layout)
            return context.not_yet(at, subclause, "a vector of this type");
        /* (in clang's words) */
        if (size % layout->size)
            return context.ill_formed(at, subclause,
                                      "vector size not an integral multiple "
                                      "of component size");
        lanes = size / layout->size;
    }
    if (lanes > UINT32_MAX)
        return context.ill_formed(at, subclause, "vector size too large");
    if (!element.is_dependent() &&
        !context.layout(
            context.vector_of(element, static_cast<uint32_t>(lanes), extended)))
        return context.not_yet(at, subclause, "a vector this large");
    return static_cast<uint32_t>(lanes);
}

} // namespace cplusplus::sema

} // extern "C++"
