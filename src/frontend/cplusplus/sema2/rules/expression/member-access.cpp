/*
 * member-access.cpp: [expr.ref] Class member access, E1.E2 and E1->E2
 * (doc/PLAN-sema2.md).  Ported from the old analysis's member_access and
 * member_reference (sema/expression/member-access.cpp): the object
 * expression, the member found in its class ([class.member.lookup], a
 * class without bases yet), and the type and value category of /6.2;
 * `this` ([expr.prim.this]) and the implicit (*this). of a member's name
 * in a member function ([class.mfct.non-static]/2).  Static members and
 * member types come with the rest of [class.static].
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
Analysed<MemberLookup>
ExpressionRules::member_lookup(PostfixOperationMemberAccess written)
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
    LookupResult found = context.lookup_in(class_->members(), name);
    if (found.empty())
        return context.ill_formed(member, "expr.ref",
                                  "no member named '{}' in '{}'", name,
                                  type.unqualified());
    return MemberLookup{.object = *object,
                        .member = member,
                        .name = name,
                        .found = found,
                        .arrow = arrow};
}

Analysed<Expression>
ExpressionRules::member_access(PostfixOperationMemberAccess written)
{
    auto looked_up = member_lookup(written);
    if (!looked_up)
        return looked_up.failure();
    return member_expression(*looked_up);
}

Analysed<Expression>
ExpressionRules::member_expression(const MemberLookup &member)
{
    auto data_member = member.found.first()->as_data_member();
    if (data_member)
        if (Checked checked = accessible(member.member, *data_member); !checked)
            return checked.failure();
    if (!data_member)
        return context.not_yet(member.member, "expr.ref",
                               "a member other than a non-static data "
                               "member");
    return data_member_access(context.location(member.member), member.object,
                              *data_member, member.arrow);
}

/* [expr.ref]/6.2: "If E2 is a non-static data member and the type of E1
   is "cq1 vq1 X", and the type of E2 is "cq2 vq2 T", the expression
   designates the corresponding member subobject of the object designated
   by the first expression.  If E1 is an lvalue, then E1.E2 is an lvalue;
   otherwise E1.E2 is an xvalue. ... If E2 is declared to be a mutable
   member, then the type of E1.E2 is "vq12 T"." */
Expression ExpressionRules::data_member_access(Location at, Expression object,
                                               DataMember member, bool arrow)
{
    CvQualifiers object_cv = object.type().qualifiers();
    if (member.is_mutable())
        object_cv.const_ = false;
    Type result = context.qualified(member.type(), object_cv);
    ValueCategory category = ValueCategory::Xvalue;
    if (object.is_lvalue())
        category = ValueCategory::Lvalue;
    return context.member_access(at, object, member, result, category, arrow);
}

/* [expr.prim.this]/1: "The keyword this names a pointer to the object for
   which a non-static member function ([class.this]) is invoked"; /2: "If
   a declaration declares a member function or member function template of
   a class X, the expression this is a prvalue of type "pointer to
   cv-qualifier-seq X" between the optional cv-qualifier-seq and the end
   of the function-definition, member-declarator, or declarator." */
Analysed<Expression> ExpressionRules::this_expression(SyntaxElement at)
{
    Optional<Function> function = context.enclosing_function();
    Optional<Class> class_;
    if (function)
        class_ = function->member_of();
    if (!class_)
        return context.ill_formed(at, "expr.prim.this",
                                  "invalid use of 'this' outside of a "
                                  "non-static member function");
    Type object =
        Type::of_class(*class_).qualified(function->object_qualifiers());
    return context.this_pointer(context.location(at),
                                context.pointer_to(object));
}

/* [class.mfct.non-static]/3: "When an id-expression ([expr.prim.id]) that
   is not part of a class member access syntax ([expr.ref]) and not used
   to form a pointer to member ([expr.unary.op]) is used in a member of
   class X in a context where this can be used ([expr.prim.this]), if name
   lookup ([basic.lookup]) resolves the name in the id-expression to a
   non-static non-type member of some class C, and if either the
   id-expression is potentially evaluated or C is X or a base class of X,
   the id-expression is transformed into a class member access expression
   ([expr.ref]) using (*this) ([class.this]) as the postfix-expression to
   the left of the . operator."  The object `*this`, or clang's error
   where there is no `this` */
Analysed<Expression> ExpressionRules::implicit_object(SyntaxElement at,
                                                      Declaration member)
{
    Optional<Function> function = context.enclosing_function();
    Optional<Class> class_;
    if (function)
        class_ = function->member_of();
    Declaration owner = *member.scope().owner();
    if (!class_ || !(Declaration(*class_) == owner)) {
        if (member.as_function())
            return context.ill_formed(at, "class.mfct.non-static",
                                      "call to non-static member function "
                                      "without an object argument");
        return context.ill_formed(at, "class.mfct.non-static",
                                  "invalid use of non-static data member "
                                  "'{}'",
                                  member.name());
    }
    auto pointer = this_expression(at);
    if (!pointer)
        return pointer.failure();
    return context.indirection(context.location(at), *pointer,
                               pointer->type().as_pointer()->pointee());
}

/* [class.access]/1: "A member of a class can be private; that is, its
   name can be used only by members and friends of the class in which it is
   declared.  protected; that is, its name can be used only by members and
   friends of the class in which it is declared, by classes derived from
   that class, and by their friends"; [class.access.nest]/1: "A nested
   class is a member and as such has the same access rights as any other
   member."  Used by a member: from within the class's region (a member
   function's body is in it).  (sema2 has neither friends nor base classes
   yet: a class that declares either is refused.) */
Checked ExpressionRules::accessible(SyntaxElement at, Declaration member)
{
    MemberAccess access = member.member_access();
    if (access == MemberAccess::Public)
        return done;
    Scope region = member.scope();
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing())
        if (*s == region)
            return done;
    const char *spelled = "private";
    if (access == MemberAccess::Protected)
        spelled = "protected";
    Failed failed =
        context.ill_formed(at, "class.access", "'{}' is a {} member of '{}'",
                           member.name(), spelled, *region.owner());
    if (member.access_written())
        context.note(member.where(), "declared {} here", spelled);
    else
        context.note(member.where(), "implicitly declared {} here", spelled);
    return failed;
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
