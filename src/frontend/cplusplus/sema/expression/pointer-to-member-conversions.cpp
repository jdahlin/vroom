/*
 * pointer-to-member-conversions.cpp: [conv.mem] Pointer-to-member conversions:
 * /1 the null member pointer conversion, /2 a pointer to member of a base class
 * to one of the derived class; and the conversion the other way that
 * [expr.static.cast]/12 allows, which shares the path.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

bool SemanticAnalysis::is_member_pointer(QualifiedType t) const
{
    return type_table[t.unqualified()].kind == Type::Kind::PointerToMember;
}

bool SemanticAnalysis::is_member_function_pointer(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    return r.kind == Type::Kind::PointerToMember &&
           type_table[r.operand.unqualified()].kind == Type::Kind::Function;
}

/*
 * [conv.mem]/1: "A null pointer constant ([conv.ptr]) can be converted to a
 * pointer-to-member type; the result is the null member pointer value of
 * that type and is distinguishable from any pointer to member not created
 * from a null pointer constant."  /2: "A prvalue of type "pointer to member
 * of B of type cv T", where B is a class type, can be converted to a
 * prvalue of type "pointer to member of D of type cv T", where D is a
 * complete class derived ([class.derived]) from B."  Then, or alone,
 * [conv.qual]/3 (member_pointer_qualification).
 */
AnalysisResult SemanticAnalysis::member_pointer_conversion(SyntaxRef at,
                                                           ExpressionMeaning &m,
                                                           QualifiedType to,
                                                           bool &handled)
{
    handled = false;
    to = QualifiedType::make(to.unqualified(), cv_none);
    const Optional<sema::MemberPointerType> target = as_member_pointer_type(to);
    if (!target)
        return AnalysisResult::WellFormed;
    handled = true;
    const char *rule = "a standard conversion sequence converts the "
                       "initializer expression to the cv-unqualified "
                       "destination type, else the initialization is "
                       "ill-formed";
    if (m.zero_literal ||
        fundamental_of(m.type) == FundamentalType::StdNullptrT) {
        null_pointer_constant_to(m, to, ConversionKind::NullMemberPointer);
        return AnalysisResult::WellFormed;
    }
    const struct Type source = type_table[m.type.unqualified()];
    if (source.kind != Type::Kind::PointerToMember) {
        if (source.kind == Type::Kind::ClassType ||
            source.kind == Type::Kind::Pointer ||
            (source.kind == Type::Kind::Fundamental &&
             !(is_integral(m.type) && m.evaluation != Constness::NotConstant)))
            return ill_formed(at, rule, "dcl.init");
        return not_supported_because(
            at, "conv.mem",
            "a conversion to member pointer from a type that is not one");
    }
    if (m.type.unqualified() == to.unqualified()) {
        m.type = to;
        return AnalysisResult::WellFormed;
    }
    const sema::Declared b = declared_of(source.entity),
                         d = declared_of(target->class_entity());
    if (b == d) {
        /* [conv.fctptr]/1: a pointer to noexcept member function to one
           without */
        if (qualification_convertible(m.type, to) ||
            member_function_pointer_convertible(m.type, to)) {
            member_pointer_qualification(m, to);
            return AnalysisResult::WellFormed;
        }
        if (similar(m.type, to))
            return ill_formed(at, rule, "dcl.init");
        /* [dcl.fct]/6: member function types that differ in their
           cv-qualifier-seq (or ref-qualifier, or [ext:gnu_restrict]'s
           __restrict) alone: no conversion takes one to the other */
        const struct Type from_pointee =
            type_table[source.operand.unqualified()];
        const struct Type to_pointee =
            type_table[target->member().unqualified()];
        if (from_pointee.kind == Type::Kind::Function &&
            to_pointee.kind == Type::Kind::Function &&
            type_table.function_qualified(source.operand.unqualified(), cv_none,
                                          RefQualifier::None) ==
                type_table.function_qualified(target->member().unqualified(),
                                              cv_none, RefQualifier::None))
            return ill_formed(at, rule, "dcl.init");
        return not_supported_because(at, "conv.mem",
                                     "a member pointer conversion to another "
                                     "member type of the same class");
    }
    QualifiedType via = QualifiedType::make(
        type_table.pointer_to_member(d, source.operand), cv_none);
    require_complete(d);
    /* [conv.mem]/2 changes the class alone, [conv.qual] the cv-qualifiers:
       no standard conversion takes D X::* to B Y::* (CWG794; a function
       pointer conversion of a member function, [conv.fctptr], is left as
       before) */
    if (via.unqualified() != to.unqualified() &&
        !qualification_convertible(via, to) && !similar(via, to) &&
        type_table[source.operand.unqualified()].kind != Type::Kind::Function &&
        type_table[target->member().unqualified()].kind != Type::Kind::Function)
        return ill_formed(at, rule, "dcl.init");
    if ((via.unqualified() != to.unqualified() &&
         !qualification_convertible(via, to)) ||
        entity_table[d].kind != Entity::Kind::ClassType ||
        entity_table[b].kind != Entity::Kind::ClassType ||
        !entity_table[d].details().size)
        return not_supported_because(at, "conv.mem",
                                     "a member pointer conversion to another "
                                     "member type or incomplete class");
    const sema::Class derived_class = class_of(d), base_class = class_of(b);
    if (!base_subobjects(derived_class, b))
        return ill_formed(at,
                          "a pointer to member of B converts to a pointer to "
                          "member of D, where D is a complete class derived "
                          "from B",
                          "conv.mem");
    /* "If B is an inaccessible ([class.access]), ambiguous
       ([class.member.lookup]), or virtual ([class.mi]) base class of D, or
       a base class of a virtual base class of D, a program that
       necessitates this conversion is ill-formed." */
    if (base_subobjects(derived_class, b) != 1 ||
        !nonvirtual_subobjects(derived_class, base_class))
        return ill_formed(at,
                          "if B is an ambiguous or virtual base class of D, "
                          "or a base class of a virtual base class of D, a "
                          "program that necessitates this conversion is "
                          "ill-formed",
                          "conv.mem");
    AnalysisResult r = member_pointer_along_path(
        at.first_token(), derived_class, base_class, via, false, true, m);
    if (r == AnalysisResult::WellFormed)
        member_pointer_qualification(m, to);
    return r;
}

/*
 * [conv.qual]/3: "A prvalue of type T1 can be converted to type T2 if the
 * cv-combined type of T1 and T2 is T2"; /4: "A prvalue of type "pointer to
 * member of X of type cv1 T" can be converted to a prvalue of type "pointer
 * to member of X of type cv2 T" if "cv2 T" is more cv-qualified than "cv1
 * T"": the same value.  The caller has checked the conversion.
 */
void SemanticAnalysis::member_pointer_qualification(ExpressionMeaning &m,
                                                    QualifiedType to)
{
    to = QualifiedType::make(to.unqualified(), cv_none);
    if (m.type.unqualified() == to.unqualified())
        return;
    m.type = to;
    converted(m, ConversionKind::MemberPointerQualification);
}

/*
 * [abi:data-member-pointers]: "Base-to-derived and derived-to-base
 * conversions of a non-null data member pointer can be performed by adding
 * or subtracting (respectively) the static offset of the base within the
 * derived class."  [abi:member-function-pointers]: "by adding or
 * subtracting (respectively) the static offset of the base within the
 * derived class to the stored this-adjustment value."  One conversion, the
 * offsets of the steps on the non-virtual path summed (base-clause.cpp's
 * path, which pointers to classes take too).
 */
AnalysisResult SemanticAnalysis::member_pointer_along_path(
    TokenIndex at, sema::Class derived, sema::Class base, QualifiedType type,
    bool to_base, bool access, ExpressionMeaning &m)
{
    uint64_t offset = 0;
    OwnedArray<sema::Field> steps;
    VTRY(r, accessible_path(at, derived, base, access, "conv.mem", steps));
    for (sema::Field step : steps)
        offset += entity_table[step].details().offset;
    m.type = QualifiedType::make(type.unqualified(), cv_none);
    if (m.evaluation == Constness::Constant)
        m.evaluation = Constness::Unknown;
    ConversionKind kind = ConversionKind::MemberPointerToDerived;
    if (to_base)
        kind = ConversionKind::MemberPointerToBase;
    /* (the conversion node's value is the offset) */
    const uint64_t kept = m.value;
    m.value = offset;
    converted(m, kind);
    m.value = kept;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
