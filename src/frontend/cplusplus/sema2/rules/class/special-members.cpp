/*
 * special-members.cpp: [special] the implicit default constructor's and
 * copy assignment operator's deletion, and what a written constructor
 * initializes, decided by the same rule per subobject.
 */
#include "special-members.h"
#include "access.h"

namespace cplusplus::sema2
{

/* the type of an element of an array of `type`, or `type` */
static Type element_type(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
    return type;
}

static Declaration declaration_of(const Subobject &s)
{
    if (s.base)
        return {s.base->base};
    return *s.member;
}

static Location where_of(const Subobject &s)
{
    if (s.base)
        return s.base->where;
    return s.member->where();
}

/* [class.default.ctor]/2.3: "any non-static data member with no default
   member initializer ([class.mem]) is of reference type"; /2.4: "any
   non-variant non-static data member of const-qualified type (or array
   thereof) with no brace-or-equal-initializer is not
   const-default-constructible ([dcl.init])"; /2.7: "any potentially
   constructed subobject, except for a non-static data member with a
   brace-or-equal-initializer, has class type M (or array thereof) and
   either M has no default constructor or overload resolution
   ([over.match]) as applied to find M's corresponding constructor results
   in an ambiguity or in a function that is deleted or inaccessible from
   the defaulted default constructor" */
Optional<UninitializedSubobject::Reason>
SpecialMemberRules::default_initialization(Class of, Type type, bool base)
{
    using Reason = UninitializedSubobject::Reason;
    if (type.as_reference())
        return Reason::Reference;
    Type element = element_type(type);
    auto inner = element.as_class();
    if (element.is_const() &&
        !(inner && inner->is_const_default_constructible()))
        return Reason::Const;
    if (!inner)
        return none_value;
    if (!default_constructible(*inner))
        return Reason::NoDefaultConstructor;
    auto constructor = inner->default_constructor();
    if (constructor &&
        !AccessRules(context).subobject_member_usable(of, *constructor, base))
        return Reason::Inaccessible;
    return none_value;
}

bool SpecialMemberRules::default_constructible(Class c)
{
    if (!c.default_constructor_is_implicit())
        return c.default_constructor().has_value();
    return !uninitialized_subobject(c, {}, true);
}

void SpecialMemberRules::use_default_constructor(Class c)
{
    if (c.has_trivial_default_constructor())
        return;
    DeclarationIndex index = Declaration(c).index();
    context.default_constructed.resize_zeroed(context.next_declaration());
    if (context.default_constructed[index])
        return;
    context.default_constructed[index] = 1;
    if (c.default_constructor_is_implicit()) {
        use_default_constructors(c, {});
        return;
    }
    if (auto constructor = c.default_constructor())
        context.undefined_functions.append(*constructor);
}

void SpecialMemberRules::use_default_constructors(
    Class of, CheckedSpan<const Declaration> initialized)
{
    for (BaseClass base : of.bases()) {
        bool named = false;
        for (Declaration d : initialized)
            named = named || d == Declaration(base.base);
        if (!named)
            use_default_constructor(base.base);
    }
    if (of.key() == ClassKey::Union)
        return;
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member || member->default_initializer())
            continue;
        bool named = false;
        for (Declaration e : initialized)
            named = named || e == d;
        if (auto inner = element_type(member->type()).as_class();
            inner && !named)
            use_default_constructor(*inner);
    }
}

/* [class.base.init]/9: "if the entity is an anonymous union or a variant
   member ([class.union.anon]), no initialization is performed"; of the
   implicit constructor of a union, /2.5: "X is a union and all of its
   variant members are of const-qualified type (or array thereof)" */
Optional<UninitializedSubobject> SpecialMemberRules::uninitialized_subobject(
    Class of, CheckedSpan<const Declaration> initialized, bool implicit)
{
    for (BaseClass base : of.bases()) {
        uint32_t named = 0;
        for (Declaration d : initialized)
            named += static_cast<uint32_t>(d == Declaration(base.base));
        if (named)
            continue;
        if (auto reason =
                default_initialization(of, Type::of_class(base.base), true))
            return UninitializedSubobject{.reason = *reason,
                                          .subobject = {.base = base},
                                          .class_ = base.base};
    }
    bool union_ = of.key() == ClassKey::Union;
    uint32_t variants = 0;
    uint32_t const_variants = 0;
    Optional<DataMember> first;
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (union_) {
            variants++;
            const_variants +=
                static_cast<uint32_t>(element_type(member->type()).is_const());
            if (!first)
                first = member;
            continue;
        }
        uint32_t named = 0;
        for (Declaration e : initialized)
            named += static_cast<uint32_t>(e == d);
        if (named || member->default_initializer())
            continue;
        if (auto reason = default_initialization(of, member->type(), false))
            return UninitializedSubobject{
                .reason = *reason,
                .subobject = {.member = member},
                .class_ = element_type(member->type()).as_class()};
    }
    if (implicit && union_ && variants && variants == const_variants)
        return UninitializedSubobject{.reason =
                                          UninitializedSubobject::Reason::Const,
                                      .subobject = {.member = first},
                                      .class_ = {}};
    return none_value;
}

void SpecialMemberRules::deleted_default_constructor_because(Class c)
{
    using Reason = UninitializedSubobject::Reason;
    auto why = uninitialized_subobject(c, {}, true);
    if (!why)
        return;
    /* (clang: where a defaulted one was declared, first) */
    if (auto defaulted = c.default_constructor())
        context.note(defaulted->where(),
                     "explicitly defaulted function was implicitly deleted "
                     "here");
    const Subobject &s = why->subobject;
    Location at = where_of(s);
    Declaration of(c);
    if (s.base) {
        if (why->reason == Reason::Inaccessible)
            context.note(at,
                         "default constructor of '{}' is implicitly deleted "
                         "because base class '{}' has an inaccessible default "
                         "constructor",
                         of, declaration_of(s));
        else
            context.note(at,
                         "default constructor of '{}' is implicitly deleted "
                         "because base class '{}' has no default constructor",
                         of, declaration_of(s));
        return;
    }
    Name name = s.member->name();
    Type type = s.member->type();
    switch (why->reason) {
    case Reason::Reference:
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because field '{}' of reference type '{}' would not "
                     "be initialized",
                     of, name, type);
        return;
    case Reason::Const:
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because field '{}' of const-qualified type '{}' would "
                     "not be initialized",
                     of, name, type);
        return;
    case Reason::NoDefaultConstructor:
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because field '{}' has no default constructor",
                     of, name);
        return;
    case Reason::Inaccessible:
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because field '{}' has an inaccessible default "
                     "constructor",
                     of, name);
        return;
    }
}

static const char *spelled(MemberAccess access)
{
    if (access == MemberAccess::Protected)
        return "protected";
    return "private";
}

Failed
SpecialMemberRules::must_initialize(Function constructor, Class of,
                                    const UninitializedSubobject &missing)
{
    using Reason = UninitializedSubobject::Reason;
    const Subobject &s = missing.subobject;
    Location at = constructor.where();
    Failed failed{};
    switch (missing.reason) {
    case Reason::Reference:
    case Reason::Const: {
        const char *kind = "const";
        if (missing.reason == Reason::Reference)
            kind = "reference";
        failed = context.ill_formed(at, "class.base.init",
                                    "constructor for '{}' must explicitly "
                                    "initialize the {} member '{}'",
                                    Declaration(of), kind, s.member->name());
        context.note(s.member->where(), "declared here");
        return failed;
    }
    case Reason::NoDefaultConstructor:
        if (s.base) {
            failed = context.ill_formed(
                at, "class.base.init",
                "constructor for '{}' must explicitly initialize the base "
                "class '{}' which does not have a default constructor",
                Declaration(of), declaration_of(s));
        } else {
            failed = context.ill_formed(
                at, "class.base.init",
                "constructor for '{}' must explicitly initialize the member "
                "'{}' which does not have a default constructor",
                Declaration(of), s.member->name());
            context.note(s.member->where(), "member is declared here");
        }
        context.note(missing.class_->where(), "'{}' declared here",
                     Declaration(*missing.class_));
        return failed;
    case Reason::Inaccessible: {
        Function selected = *missing.class_->default_constructor();
        const char *access = spelled(selected.member_access());
        if (s.base)
            failed =
                context.ill_formed(at, "class.access",
                                   "base class '{}' has {} default constructor",
                                   Declaration(*missing.class_), access);
        else
            failed = context.ill_formed(
                at, "class.access",
                "field of type '{}' has {} default constructor",
                Declaration(*missing.class_), access);
        context.note(selected.where(), "declared {} here", access);
        return failed;
    }
    }
    return failed;
}

/* [class.copy.assign]/1: "A user-declared copy assignment operator
   X::operator= is a non-static non-template member function of class X
   with exactly one parameter of type X, X&, const X&, volatile X&, or
   const volatile X&"; /3: a move assignment operator's is X&& (any cv):
   either suppresses or deletes the implicit copy assignment operator
   (/2), the one overload resolution would choose for an operand of the
   class's type */
DeclaredAssignments SpecialMemberRules::declared_assignments(Class c)
{
    DeclaredAssignments counted;
    Name name = Name::operator_of(PreprocessingOpOrPunc::Equal);
    for (Declaration d : c.members()) {
        /* ([class.copy.assign]/1, footnote: a template is never the copy
           assignment operator, but competes with it) */
        if (d.as_template() && d.name() == name)
            counted.any++;
        auto f = d.as_function();
        if (!f || !(f->name() == name))
            continue;
        if (f->is_defaulted()) {
            counted.defaulted++;
            continue;
        }
        counted.any++;
        if (f->parameters().size() != 1)
            continue;
        Type type = (*f->parameters().begin()).type;
        auto reference = type.as_reference();
        if (reference)
            type = reference->referred();
        if (!type.as_class() || !(*type.as_class() == c))
            continue;
        if (reference && !reference->is_lvalue())
            counted.move++;
        else
            counted.copy++;
    }
    return counted;
}

static AssignmentKind worse(AssignmentKind a, AssignmentKind b)
{
    if (b > a)
        return b;
    return a;
}

/* [class.copy.assign]/7: "a non-static data member of const non-class
   type (or array thereof), or a non-static data member of reference
   type, or a direct non-static data member of class type M (or array
   thereof) or a direct base class M that cannot be copied/moved because
   overload resolution ([over.match]), as applied to find M's
   corresponding assignment operator, results in an ambiguity or a
   function that is deleted or inaccessible from the defaulted assignment
   operator"; /9: trivial when "the assignment operator selected to
   copy/move each direct base class subobject is trivial" and the same of
   each member of class type */
AssignmentKind SpecialMemberRules::subobject_assignment(Type type)
{
    if (type.as_reference())
        return AssignmentKind::Deleted;
    Type element = element_type(type);
    auto inner = element.as_class();
    if (!inner) {
        if (element.is_const())
            return AssignmentKind::Deleted;
        return AssignmentKind::Trivial;
    }
    /* (X& X::operator=(const X&) is not const-qualified: none for a const
       object) */
    if (element.is_const())
        return AssignmentKind::Deleted;
    DeclaredAssignments declared = declared_assignments(*inner);
    if (declared.copy)
        return AssignmentKind::NonTrivial;
    /* (a defaulted one beside it is the copy assignment operator, or the
       other move one: a declared function either way) */
    if (declared.defaulted)
        return AssignmentKind::NonTrivial;
    if (declared.move || inner->deleting_move_constructor())
        return AssignmentKind::Deleted;
    return implicit_copy_assignment(*inner);
}

/* /7.1: "a variant member with a non-trivial corresponding assignment
   operator and X is a union-like class"; a polymorphic class's virtual
   table pointer is no member: the assignment copies the rest */
AssignmentKind SpecialMemberRules::implicit_copy_assignment(Class c)
{
    if (c.deleting_move_constructor() || declared_assignments(c).move)
        return AssignmentKind::Deleted;
    AssignmentKind kind = AssignmentKind::Trivial;
    for (BaseClass base : c.bases())
        kind = worse(kind, subobject_assignment(Type::of_class(base.base)));
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            kind = worse(kind, subobject_assignment(member->type()));
    if (c.key() == ClassKey::Union && kind == AssignmentKind::NonTrivial)
        return AssignmentKind::Deleted;
    return kind;
}

void SpecialMemberRules::deleted_assignment_because(Class c)
{
    if (auto move = c.deleting_move_constructor()) {
        context.note(move->where(),
                     "copy assignment operator is implicitly deleted because "
                     "'{}' has a user-declared move constructor",
                     Declaration(c));
        return;
    }
    Name assign = Name::operator_of(PreprocessingOpOrPunc::Equal);
    if (declared_assignments(c).move) {
        for (Declaration d : c.members())
            if (auto f = d.as_function(); f && f->name() == assign) {
                context.note(f->where(),
                             "copy assignment operator is implicitly deleted "
                             "because '{}' has a user-declared move "
                             "assignment operator",
                             Declaration(c));
                return;
            }
    }
    for (BaseClass base : c.bases()) {
        if (subobject_assignment(Type::of_class(base.base)) !=
            AssignmentKind::Deleted)
            continue;
        context.note(base.where,
                     "copy assignment operator of '{}' is implicitly deleted "
                     "because base class '{}' has a deleted copy assignment "
                     "operator",
                     Declaration(c), Declaration(base.base));
        deleted_assignment_because(base.base);
        return;
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type type = member->type();
        if (subobject_assignment(type) != AssignmentKind::Deleted &&
            !(c.key() == ClassKey::Union &&
              subobject_assignment(type) == AssignmentKind::NonTrivial))
            continue;
        Type element = element_type(type);
        auto inner = element.as_class();
        if (type.as_reference())
            context.note(d.where(),
                         "copy assignment operator of '{}' is implicitly "
                         "deleted because field '{}' is of reference type "
                         "'{}'",
                         Declaration(c), d.name(), type);
        else if (!inner)
            context.note(d.where(),
                         "copy assignment operator of '{}' is implicitly "
                         "deleted because field '{}' is of const-qualified "
                         "type '{}'",
                         Declaration(c), d.name(), type);
        else if (element.is_const())
            context.note(d.where(),
                         "copy assignment operator of '{}' is implicitly "
                         "deleted because field '{}' has no copy assignment "
                         "operator",
                         Declaration(c), d.name());
        else {
            context.note(d.where(),
                         "copy assignment operator of '{}' is implicitly "
                         "deleted because field '{}' has a deleted copy "
                         "assignment operator",
                         Declaration(c), d.name());
            deleted_assignment_because(*inner);
        }
        return;
    }
}

} // namespace cplusplus::sema2
