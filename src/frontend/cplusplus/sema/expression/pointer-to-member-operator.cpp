/*
 * pointer-to-member-operator.cpp: [expr.mptr.oper] Pointer-to-member operators:
 * /2 E1.*E2, /3 E1->*E2, /5 the cv-qualifiers of the result, /6 its value
 * category and the call of a member function through one.  (The syntax,
 * pm-expression, is binary-expression.cpp's.)
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [expr.mptr.oper]/2: "The binary operator .* binds its second operand,
 * which shall be of type "pointer to member of T" to its first operand,
 * which shall be a glvalue of class T or of a class of which T is an
 * unambiguous and accessible base class.  The result is an object or a
 * function of the type specified by the second operand."  /3: "The
 * expression E1->*E2 is converted into the equivalent form (*(E1)).*E2."
 * Both are analysed as the object's address converted to a pointer to T
 * ([conv.ptr]/3: the base class subobject) and the pointer to member.
 */
AnalysisResult SemanticAnalysis::member_pointer_operator(
    SyntaxRef n, TokenIndex at, bool arrow, ExpressionMeaning &left,
    ExpressionMeaning &right, ExpressionMeaning &m)
{
    VTRY(r, operand_value(n, right));
    if (!is_member_pointer(right.type)) {
        /* (.* converts nothing: any other right operand is ill-formed, a
           substitution failure in a template.  ->* has built-in
           candidates, so a class with conversion functions is a gap) */
        const struct Type other = type_table[right.type.unqualified()];
        if (arrow && fundamental_of(right.type) == FundamentalType::None &&
            !is_pointer(right.type) && other.kind != Type::Kind::Function &&
            !(other.kind == Type::Kind::ClassType &&
              !has_conversion_functions(class_of(other.entity))))
            return not_supported_because(
                n, "expr.mptr.oper",
                ".* or ->* with a right operand that is not a member pointer");
        return ill_formed(n,
                          "the second operand shall be of type pointer to "
                          "member of T",
                          "expr.mptr.oper");
    }
    const struct Type pointer = type_table[right.type.unqualified()];
    sema::Scope t = scope_at(pointer.entity);
    QualifiedType member = pointer.operand;
    bool function =
        type_table[member.unqualified()].kind == Type::Kind::Function;
    ExpressionMeaning object = left;
    ValueCategory category = ValueCategory::Lvalue;
    if (arrow) {
        VTRY_SET(r, operand_value(n, object));
        if (!is_pointer(object.type) ||
            type_table[type_table[object.type.unqualified()]
                           .operand.unqualified()]
                    .kind != Type::Kind::ClassType) {
            if (fundamental_of(object.type) == FundamentalType::None &&
                !is_pointer(object.type))
                return not_supported_because(
                    n, "expr.mptr.oper",
                    "->* with a left operand that is not a pointer to class");
            return ill_formed(n,
                              "the first operand of ->* shall be of type "
                              "pointer to U where U is either T or a class "
                              "of which T is an unambiguous and accessible "
                              "base class",
                              "expr.mptr.oper");
        }
    } else {
        if (type_table[object.type.unqualified()].kind !=
            Type::Kind::ClassType) {
            if (fundamental_of(object.type) == FundamentalType::None &&
                !is_pointer(object.type))
                return not_supported_because(
                    n, "expr.mptr.oper",
                    ".* with a left operand that is not of class type");
            return ill_formed(n,
                              "the first operand of .* shall be a glvalue of "
                              "class T or of a class of which T is an "
                              "unambiguous and accessible base class",
                              "expr.mptr.oper");
        }
        /* [basic.lval]/7: "Whenever a prvalue appears as an operand of an
           operator that expects a glvalue for that operand, the temporary
           materialization conversion ([conv.rval]) is applied to convert
           the expression to an xvalue": the address of a prvalue is its
           temporary's (lowering's bind_reference), destroyed at the end of
           the full-expression ([class.temporary]/4) when it has a
           destructor */
        /* /6: "The result of a .* expression whose second operand is a
           pointer to a data member is an lvalue if the first operand is an
           lvalue and an xvalue otherwise." */
        category = ValueCategory::Xvalue;
        if (object.category == ValueCategory::Lvalue)
            category = ValueCategory::Lvalue;
        address_of_glvalue(at, object);
    }
    QualifiedType pointee = type_table[object.type.unqualified()].operand;
    const sema::Class u = class_of(type_table[pointee.unqualified()].entity);
    require_complete(declared_or_none(t));
    require_complete(u);
    /* (the member pointer's own class, complete or not, needs no
       conversion: CWG1340) */
    if (u != t && (!entity_table[t].details().size || !u.size(*this)))
        return not_supported_because(
            n, "expr.mptr.oper",
            ".* or ->* through a base class where a class is incomplete");
    if (u != t) {
        if (!base_subobjects(u, declared_or_none(t)))
            return ill_formed(n,
                              "the first operand shall be of class T or of a "
                              "class of which T is an unambiguous and "
                              "accessible base class",
                              "expr.mptr.oper");
        VTRY_SET(r,
                 implicit_conversion(
                     n, object,
                     QualifiedType::make(
                         type_table.pointer_to(QualifiedType::make(
                             entity_table[t].type.unqualified(), pointee.cv())),
                         cv_none),
                     false));
    }
    m = ExpressionMeaning();
    if (function) {
        /* /5: "The restrictions on cv-qualification, and on the value
           category of E1, are the same as the rules for E1.E2 given in
           [expr.ref]" ([expr.ref]/6.3.2.2: a function with a cv-qualifier-seq
           or ref-qualifier [class.mfct.non-static]/4, [over.match.funcs]/5:
           an object with more cv-qualifiers, an lvalue for &&, a non-lvalue
           for &, has no such call); /6: "The result of a .* expression
           whose second operand is a pointer to a member function is a
           prvalue." */
        const struct Type &f = type_table[member.unqualified()];
        if (pointee.cv().without(f.function_cv).any(cv_const | cv_volatile))
            return ill_formed(n,
                              "a member function with fewer cv-qualifiers "
                              "than the object has cannot be called",
                              "expr.mptr.oper");
        /* (P0704, C++20, clang's extension before: const & binds an
           rvalue) */
        bool const_lvalue =
            f.function_cv.any(cv_const) && !f.function_cv.any(cv_volatile);
        if ((f.function_ref == RefQualifier::Lvalue && !const_lvalue &&
             category != ValueCategory::Lvalue) ||
            (f.function_ref == RefQualifier::Rvalue &&
             category == ValueCategory::Lvalue))
            return ill_formed(n,
                              "the ref-qualifier of the member function does "
                              "not match the value category of the object",
                              "expr.mptr.oper");
        m.type = member;
        m.category = ValueCategory::Prvalue;
    } else {
        /* /5 with [expr.ref]/6.2: "If E1 has type "cq1 vq1 X" and E2 has
           type "cq2 vq2 T", the expression designates ... cq12 vq12 T",
           the union of the object's and the member's (a pointer to member
           never names a mutable member's mutability: Note 1) */
        m.type = QualifiedType::make(member.unqualified(),
                                     member.cv() | pointee.cv());
        m.category = category;
    }
    m.evaluation = Constness::Unknown;
    m.node = expression_node(SemanticNode::Kind::MemberPointerAccess, m, at,
                             object.node, right.node);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
