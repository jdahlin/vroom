/*
 * member-access.cpp: [expr.ref] Class member access, E1.E2 and E1->E2
 * (doc/PLAN-sema2.md).  Ported from the old analysis's member_access and
 * member_reference (sema/expression/member-access.cpp): the object
 * expression, the member found in its class ([class.member.lookup], a
 * class without bases yet), and the type and value category of /6.2.
 * Member functions, static members and member types come with the rest
 * of [class.mfct] and [class.static].
 */
#include "expressions.h"
#include "../initialization/initialization.h"
#include "../../model/class.h"

namespace cplusplus::sema2
{

/* [expr.ref]/2: "For the first option (dot) the first expression shall be
   a glvalue.  For the second option (arrow) the first expression shall be
   a prvalue having pointer type.  The expression E1->E2 is converted to
   the equivalent form (*(E1)).E2" */
Analysed<Expression>
ExpressionRules::member_access(PostfixOperationMemberAccess written)
{
    bool arrow = written.op().is(PreprocessingOpOrPunc::Arrow);
    if (written.template_keyword())
        return context.not_yet(written.template_keyword(), "temp.names",
                               "template before a member name");
    SyntaxElement member = written.member();
    if (!member.is_identifier())
        return context.not_yet(member, "expr.ref",
                               "a member named by other than an identifier");
    auto object = expression(written.object());
    if (!object)
        return object.failure();
    Type type = object->type();
    if (arrow) {
        /* (clang: "member reference type 'S' is not a pointer; did you
           mean to use '.'?", of a class; of another type,
           "... is not a structure or union") */
        if (type.as_class())
            return context.ill_formed(
                written.op(), "expr.ref",
                "member reference type '{}' is not a pointer; did you mean "
                "to use '.'?",
                type);
        auto pointer = InitializationRules(context).pointer_value(*object);
        if (!pointer)
            return pointer.failure();
        auto pointed = pointer->type().as_pointer();
        if (!pointed)
            return not_a_class(written.op(), type);
        type = pointed->pointee();
        object = context.indirection(context.location(written.object()),
                                     *pointer, type);
    } else if (auto pointer = type.as_pointer();
               pointer && pointer->pointee().as_class()) {
        return context.ill_formed(written.op(), "expr.ref",
                                  "member reference type '{}' is a pointer; "
                                  "did you mean to use '->'?",
                                  type);
    }
    auto class_ = type.as_class();
    if (!class_)
        return not_a_class(written.op(), type);
    /* [expr.ref]/4: "The class type shall be complete unless the class
       member access appears in the definition of that class." (clang:
       "member access into incomplete type 'T'"; in the class's own
       definition, a member function's body is analysed once it is
       complete) */
    if (!type.is_complete()) {
        Failed failed = context.ill_formed(
            written.op(), "expr.ref", "member access into incomplete type '{}'",
            type.unqualified());
        context.note(class_->where(), "forward declaration of '{}'",
                     Declaration(*class_));
        return failed;
    }
    /* [class.member.lookup]/3: "The lookup set for f in C, called S(f,C),
       consists of two component sets: the declaration set, a set of
       members named f; and the subobject set" (a class without bases:
       its own members named f) */
    Name name = context.name(member);
    Optional<Declaration> found = class_->members().find(name);
    if (!found)
        return context.ill_formed(member, "expr.ref",
                                  "no member named '{}' in '{}'", name,
                                  type.unqualified());
    auto data_member = found->as_data_member();
    if (!data_member)
        return context.not_yet(member, "expr.ref",
                               "a member other than a non-static data "
                               "member");
    /* [expr.ref]/6.2: "If E2 is a non-static data member and the type of
       E1 is "cq1 vq1 X", and the type of E2 is "cq2 vq2 T", the expression
       designates the corresponding member subobject of the object
       designated by the first expression.  If E1 is an lvalue, then E1.E2
       is an lvalue; otherwise E1.E2 is an xvalue. ... If E2 is declared to
       be a mutable member, then the type of E1.E2 is "vq12 T"." */
    CvQualifiers object_cv = type.qualifiers();
    if (data_member->is_mutable())
        object_cv.const_ = false;
    Type result = context.qualified(data_member->type(), object_cv);
    ValueCategory category = ValueCategory::Xvalue;
    if (object->is_lvalue())
        category = ValueCategory::Lvalue;
    return context.member_access(context.location(member), *object,
                                 *data_member, result, category, arrow);
}

/* clang: "member reference base type 'int' is not a structure or union" */
Failed ExpressionRules::not_a_class(SyntaxElement op, Type type)
{
    return context.ill_formed(op, "expr.ref",
                              "member reference base type '{}' is not a "
                              "structure or union",
                              type);
}

} // namespace cplusplus::sema2
