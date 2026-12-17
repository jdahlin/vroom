/*
 * va-arg.cpp: [ext:gnu_va_arg] (GCC manual 6.55, <cstdarg>'s va_arg
 * ([cstdarg.syn]): "The va_arg macro ... the expression has the type of
 * the second argument").  The builtin form is the primitive <stdarg.h>
 * expands va_arg to:
 *
 *     primary-expression:
 *         gnu-va-arg-expression
 *
 *     gnu-va-arg-expression:
 *         __builtin_va_arg ( assignment-expression , type-id )
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

bool SemanticAnalysis::is_va_list(QualifiedType t, Qualifiers &cv) const
{
    cv = t.cv();
    if (fundamental_of(t) == FundamentalType::BuiltinVaList)
        return true;
    const struct Type &r = type_table[t.unqualified()];
    /* [impl.clang] the Microsoft x64 ABI's va_list is char * */
    if (tokens.files.behavior.microsoft_abi && r.kind == Type::Kind::Pointer &&
        fundamental_of(r.operand) == FundamentalType::Char)
        return true;
    if (r.kind != Type::Kind::Array && r.kind != Type::Kind::Pointer)
        return false;
    if (fundamental_of(r.operand) != FundamentalType::BuiltinVaListTag)
        return false;
    cv = r.operand.cv();
    return true;
}

/* [expr.call]/12 whether an argument of the unqualified type t passed for an
   ellipsis arrives as a t: va_arg may read it as that type */
AnalysisResult SemanticAnalysis::read_through_ellipsis(SyntaxRef n,
                                                       QualifiedType t,
                                                       bool &kept)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    const struct Type &record = type_table[t.unqualified()];
    FundamentalType f = fundamental_of(t);
    if (record.kind == Type::Kind::ClassType) {
        if (!require_complete(t))
            return not_supported_because(n, "expr.call",
                                         "va_arg of an incomplete class");
        const sema::Class record_class = class_of(record.entity);
        kept = class_trivially_copyable(record_class) &&
               passable_through_ellipsis(record_class);
        return AnalysisResult::WellFormed;
    }
    if (auto enumeration = enumeration_of(t))
        f = enumeration->underlying(*this);
    kept = is_pointer(t) || record.kind == Type::Kind::PointerToMember ||
           f == FundamentalType::Double || f == FundamentalType::LongDouble ||
           (fundamental_type_is_integral(f) && f != FundamentalType::Bool &&
            fundamental_type_width(b, f) >= b.int_width);
    return AnalysisResult::WellFormed;
}

/* [ext:gnu_va_arg] a prvalue of the type-id's type read from the va_list,
   an lvalue.  The type is one the caller's default argument promotions
   ([expr.call]/12) leave as it is: an integer of at least int's width, a
   double, long double or pointer.  clang's SemaBuiltinVAArg answers a
   promotable type with a warning and a trap in place of the read (the
   behavior is undefined); vcc reads the promoted type.  A class type that
   ellipsis_argument passes ([expr.call]/12: trivially copyable, passed as
   a parameter of that type), an enumeration of at least int's width and a
   pointer to member are read as passed */
AnalysisResult SemanticAnalysis::gnu_va_arg(SyntaxRef n, ExpressionMeaning &m)
{
    ExpressionMeaning list;
    VTRY(r, expression(first_element(n.elements(2)), list));
    VTRY_VALUE(t, type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(t) ||
        depends_on_template_parameter(list.type))
        return not_supported_because(n, "temp.dep.constexpr",
                                     "va_arg with a dependent type or va_list");
    Qualifiers list_cv = cv_none;
    if (!is_va_list(list.type, list_cv))
        return ill_formed(n,
                          "first argument to 'va_arg' is of type that is not "
                          "'va_list'",
                          "ext.gnu");
    if (list.category != ValueCategory::Lvalue)
        return not_supported_because(
            n, "ext.gnu", "va_arg on a va_list that is not an lvalue");
    /* the va_list is read and advanced: clang's "binding reference of type
       '__builtin_va_list' to value of type 'const __builtin_va_list' drops
       'const' qualifier" */
    if (list_cv.has(cv_const))
        return ill_formed(n, "the va_list of va_arg shall not be const",
                          "ext.gnu");
    t = QualifiedType::make(t.unqualified(), cv_none);
    if (abstract_class(t))
        return ill_formed(n, "the type of va_arg shall not be abstract",
                          "class.abstract");
    bool kept = false;
    VTRY_SET(r, read_through_ellipsis(n, t, kept));
    /* a type the default argument promotions change (bool, char, short,
       float, an enumeration narrower than int): the behavior is undefined
       (clang warns, and traps); vcc reads the promoted type, as the caller
       passed it, and converts that */
    FundamentalType f = fundamental_of(t);
    if (auto enumeration = enumeration_of(t))
        f = enumeration->underlying(*this);
    FundamentalType promoted = FundamentalType::Void;
    if (!kept && fundamental_type_is_integral(f))
        promoted = promotion_of(f);
    if (!kept && f == FundamentalType::Float)
        promoted = FundamentalType::Double;
    if (!kept && promoted == FundamentalType::Void)
        return not_supported_because(n, "ext.gnu",
                                     "va_arg of an unhandled type");
    m = ExpressionMeaning();
    m.type = t;
    if (!kept)
        m.type = QualifiedType::make(type_table.fundamental(promoted), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    m.node = expression_node(SemanticNode::Kind::VaArg, m, n.first_token(),
                             list.node);
    if (!kept)
        return explicit_conversion(n, t, m, CastKinds{CastKind::Static});
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
