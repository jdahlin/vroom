/*
 * convertvector.cpp: [ext:clang_convertvector] (clang Language Extensions,
 * Vector Operations, __builtin_convertvector): each element of a vector
 * converted to the element type of a vector type of as many elements, as
 * a C cast of each would.  libc++'s <__algorithm/simd_utils.h> converts a
 * comparison's mask to a vector of bool with it.
 *
 *     primary-expression:
 *         clang-convertvector-expression
 *
 *     clang-convertvector-expression:
 *         __builtin_convertvector ( assignment-expression , type-id )
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [ext:clang_convertvector] a prvalue of the type-id's type; the operand
   and the type-id are vectors of as many elements.  A dependent one waits
   for the instantiation ([temp.dep.constexpr]) */
AnalysisResult SemanticAnalysis::clang_convertvector(SyntaxRef n,
                                                     ExpressionMeaning &m)
{
    VTRY(r, expression(first_element(n.elements(2)), m));
    VTRY_VALUE(to, type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(to) ||
        depends_on_template_parameter(m.type))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_convertvector with a dependent type or operand");
    to = QualifiedType::make(to.unqualified(), cv_none);
    VTRY_SET(r, operand_value(n, m));
    const struct Type &from_type = type_table[m.type.unqualified()];
    const struct Type &to_type = type_table[to.unqualified()];
    bool vectors = (from_type.kind == Type::Kind::ExtVector ||
                    from_type.kind == Type::Kind::Vector) &&
                   (to_type.kind == Type::Kind::ExtVector ||
                    to_type.kind == Type::Kind::Vector);
    if (!vectors || from_type.bound != to_type.bound)
        return ill_formed(n,
                          "first two arguments to __builtin_convertvector "
                          "must have the same number of elements",
                          "ext.clang");
    m.evaluation = Constness::NotConstant;
    m.type = to;
    m.zero_literal = false;
    converted(m, ConversionKind::VectorConvert);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
