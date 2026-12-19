/*
 * ext-vector.cpp: [ext:clang_ext_vector_type] (clang Language Extensions,
 * Vectors and Extended Vectors): ext_vector_type(N) on an
 * alias-declaration makes its type a vector of N elements of the type,
 * which libc++'s __algorithm/simd_utils.h declares as
 *
 *     template <class T, size_t N>
 *     using __simd_vector __attribute__((__ext_vector_type__(N))) = T;
 *
 * The type has clang's layout on AArch64 (ext_vector_layout) and mangling
 * (Dv N _ element).  Its values (element access, operators, conversions)
 * are not analysed yet: an expression of the type is unsupported.
 */
#include "common/int128.h"
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "frontend/vector-layout.h"

namespace cplusplus
{

/* ext_vector_type(N)'s N: an integral constant at least 1, or in a
   template's own declaration a non-type template-parameter
   ([temp.dep.constexpr]/2), as for an array's bound */
AnalysisResult SemanticAnalysis::clang_ext_vector_count(SyntaxRef at,
                                                        SyntaxElement count,
                                                        GnuAttributeSet &g)
{
    if (Optional<sema::DependentEntity> named = value_parameter_named(count)) {
        if (!is_integral(entity_table[named].type))
            return not_supported_because(
                at, "temp.dep.constexpr",
                "an ext_vector_type length naming a non-type parameter of "
                "non-integral type");
        g.ext_vector.parameter = named.value().index();
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    AnalysisResult r = expression(count, m);
    if (r == AnalysisResult::WellFormed)
        r = operand_value(at, m);
    bool constant = false;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (is_integral(m.type))
        VTRY_SET(r, integral_constant_expression(at, m, constant));
    if (!constant)
        return not_supported_because(
            at, "ext.clang",
            "an ext_vector_type length that is not an integral constant");
    common::Int128 n =
        integer_value(tokens.files.behavior, fundamental_of(m.type), m.value);
    if (n < 1)
        return ill_formed(at, "a vector's element count shall be positive",
                          "ext.clang");
    /* (clang takes counts up to about 2^32) */
    if (n > 0xffffffff)
        return not_supported_because(at, "ext.clang",
                                     "an ext_vector_type count above 2^32");
    g.ext_vector.count = static_cast<uint64_t>(n);
    return AnalysisResult::WellFormed;
}

/* the vector of the type's elements g asks for: the element an
   arithmetic type (bool: one bit per element) or a template's type
   parameter */
AnalysisResult SemanticAnalysis::clang_ext_vector_type(SyntaxRef at,
                                                       const GnuAttributeSet &g,
                                                       QualifiedType &type)
{
    if (g.ext_vector.matrix)
        return clang_matrix_type(at, g, type);
    const struct Type &element = type_table[type.unqualified()];
    /* [impl.clang] an unscoped enumeration is an element type too (its
       lanes of the enumeration's type) */
    auto en = enumeration_of(type);
    bool unscoped_enumeration =
        element.kind == Type::Kind::Enumeration && en && !en->scoped();
    /* ... a scoped enumeration, a pointer, a class or a complex type is
       none: "invalid vector element type" */
    bool invalid =
        (element.kind == Type::Kind::Enumeration && en && en->scoped()) ||
        element.kind == Type::Kind::Pointer ||
        element.kind == Type::Kind::ClassType ||
        element.kind == Type::Kind::Complex ||
        element.kind == Type::Kind::PointerToMember;
    if (invalid)
        return ill_formed(at, "an invalid vector element type", "ext.clang");
    if (element.kind != Type::Kind::TemplateParameter &&
        !unscoped_enumeration &&
        (element.kind != Type::Kind::Fundamental || !is_arithmetic(type)))
        return not_supported_because(
            at, "ext.clang",
            "an ext_vector_type of a non-arithmetic element type");
    type = QualifiedType::make(
        type_table.ext_vector_of(
            QualifiedType::make(type.unqualified(), cv_none),
            g.ext_vector.count, g.ext_vector.parameter),
        cv_none);
    return AnalysisResult::WellFormed;
}

/* [impl.clang] the vector's size, or alignment, on AArch64: the elements'
   bytes rounded up to a power of two, aligned to it up to 16 */
uint64_t SemanticAnalysis::ext_vector_layout(const struct Type &record,
                                             bool alignment) const
{
    if (!record.bound)
        return 0;
    /* [impl.clang] a vector of bool holds a bit per element, its bytes
       rounded up to a power of two and aligned to them */
    const struct Type &element = type_table[record.operand.unqualified()];
    if (element.kind == Type::Kind::Fundamental &&
        element.fundamental == FundamentalType::Bool)
        return power_of_two_at_least((record.bound + 7) / 8);
    uint64_t size =
        power_of_two_at_least(record.bound * size_of_type(record.operand));
    if (alignment && size > 16)
        return 16;
    return size;
}

/* [ext:gnu_vector_size] the bytes of the elements; the alignment as C's
   (vector-layout.h) */
uint64_t SemanticAnalysis::vector_layout(const struct Type &record,
                                         bool alignment) const
{
    /* (clang rounds the bytes of a vector up to a power of two, vector_size(3)
       is 4 bytes) */
    uint64_t size =
        power_of_two_at_least(record.bound * size_of_type(record.operand));
    if (alignment)
        return vector_alignment(
            static_cast<uint32_t>(size),
            tokens.files.behavior.vector_alignment_uncapped);
    return size;
}

/* vector_size(bytes) of the declared type: clang's "invalid vector element
   type" unless the element is an integer (not bool) or floating-point type
   and bytes a multiple of its size */
AnalysisResult SemanticAnalysis::gnu_vector_type(SyntaxRef at, uint64_t bytes,
                                                 QualifiedType &type)
{
    const struct Type &element = type_table[type.unqualified()];
    bool half = element.kind == Type::Kind::Fundamental &&
                (element.fundamental == FundamentalType::Float16 ||
                 element.fundamental == FundamentalType::Bfloat16);
    if (!half &&
        (element.kind != Type::Kind::Fundamental ||
         element.fundamental == FundamentalType::Bool || !is_arithmetic(type)))
        /* [impl.clang] the declaration keeps the type without the
           attribute */
        return access_error(at, "invalid vector element type", "ext.gnu");
    uint64_t each = size_of_type(type);
    if (bytes > UINT32_MAX || !vector_size_fits(bytes, each))
        return ill_formed(at, "vector size is not a multiple of the element's",
                          "ext.gnu");
    type = QualifiedType::make(
        type_table.vector_of(QualifiedType::make(type.unqualified(), cv_none),
                             bytes / each),
        cv_none);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
