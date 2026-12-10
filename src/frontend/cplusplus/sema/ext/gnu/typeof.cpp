/*
 * typeof.cpp: [ext:gnu_typeof] (GCC manual 6.7, Referring to a Type with
 * typeof): the type of an expression, or a type-id itself, as a
 * type-specifier.  glibc's <math.h> uses it in iscanonical.
 *
 *     simple-type-specifier:
 *         gnu-typeof-specifier
 *
 *     gnu-typeof-specifier:
 *         typeof ( expression )
 *         typeof ( type-id )
 *
 * typeof, __typeof and __typeof__ spell it.  The operand is unevaluated.
 * Unlike decltype, an expression's value category does not add a
 * reference: typeof(e) is the type of e ([expr.type]/1: an expression's
 * type is never a reference), and a type-id gives its type with the
 * qualifiers it has.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [ext:gnu_typeof] the type the specifier denotes */
AnalysisResult SemanticAnalysis::gnu_typeof_type(SyntaxRef n,
                                                 QualifiedType &type)
{
    if (n.size() != 4)
        return not_supported_because(
            n, "ext.gnu", "a typeof specifier that is not typeof ( operand )");
    SyntaxElement operand = first_element(n.elements(2));
    if (operand.is(SyntaxKind::TypeId)) {
        variable_type_id = true;
        return type_id(operand).into(type);
    }
    /* a type-dependent operand: as decltype's */
    if (names_dependent_entity(n.first_token(), n.end_token())) {
        if (walk_state.instantiating || walk_state.class_instantiating ||
            substituting)
            return not_supported_because(
                n, "temp.dep.expr",
                "typeof of a dependent expression during instantiation or "
                "substitution");
        type = QualifiedType::make(dependent_written_type(n), cv_none);
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    walk_state.unevaluated++;
    /* only the type of a binary128 object is used */
    AnalysisResult r = passed_expression(operand, m);
    walk_state.unevaluated--;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (m.bit_field_width)
        return not_supported_because(n, "class.bit", "typeof of a bit-field");
    const struct Type record = type_table[m.type.unqualified()];
    if (record.kind == Type::Kind::None ||
        record.kind == Type::Kind::Placeholder ||
        record.kind == Type::Kind::Dependent)
        return not_supported_because(n, "ext.gnu",
                                     "typeof of an operand with no type, a "
                                     "placeholder or a dependent type");
    /* [ext:clang_vla] see decltype_type */
    if (has_variable_bound(m.type))
        return not_supported_because(
            n, "dcl.array", "typeof of a type with a variable array bound");
    type = m.type;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
