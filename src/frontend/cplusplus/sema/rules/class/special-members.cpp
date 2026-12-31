/*
 * special-members.cpp: [special] the implicit default constructor's
 * deletion, and what a written constructor
 * initializes, decided by the same rule per subobject.
 */
module;

#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_class;
import :rules_template;
import :context;
import :rules_expression;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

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
    Type element = type.element_type();
    auto inner = element.as_class();
    if (element.is_const() &&
        !(inner && inner->is_const_default_constructible()))
        return Reason::Const;
    if (!inner)
        return none_value;
    auto constructor = inner->default_constructor();
    bool several = inner->has_several_default_constructors();
    if (several ||
        (!constructor && !inner->default_constructor_is_implicit())) {
        constructor = selected_default_constructor(*inner);
        if (!constructor && several)
            return Reason::Ambiguous;
    }
    if (constructor && constructor->is_deleted())
        return Reason::Deleted;
    if (!default_constructible(*inner))
        return Reason::NoDefaultConstructor;
    if (constructor &&
        !AccessRules(context).subobject_member_usable(of, *constructor, base))
        return Reason::Inaccessible;
    /* /2.8: "any potentially constructed subobject has a type with a
       destructor that is deleted or inaccessible from the defaulted default
       constructor" */
    if (!is_destructible(of, *inner, base))
        return Reason::Destructor;
    return none_value;
}

/* [class.dtor]/7: a defaulted destructor is deleted if the class "is a
   union-like class that has a variant member with a non-trivial
   destructor", or "any potentially constructed subobject has class type M
   (or array thereof) and M has a deleted destructor or a destructor that
   is inaccessible from the defaulted destructor" */
bool SpecialMemberRules::is_destructible(Class of, Class inner, bool base)
{
    if (!inner.has_restricted_destructor())
        return true;
    auto declared = inner.destructor();
    return !destruction(inner).subobject_deleted &&
           (!declared ||
            AccessRules(context).subobject_member_usable(of, *declared, base));
}

/* clang's word for the destructor, or its absence, that deletes the one of
   the class a subobject is in */
static const char *destructor_fault(Class inner)
{
    if (destruction(inner).subobject_deleted)
        return "a deleted";
    return "an inaccessible";
}

/* [class.dtor]/7: whether a subobject of `c` deletes a destructor defaulted
   there; [special]/7: "the class's non-static data members ..., its
   non-virtual direct base classes, and, if the class is not abstract, its
   virtual base classes" */
bool SpecialMemberRules::deletes_destructor(Class c)
{
    bool deleted = false;
    for (BaseClass base : c.bases())
        if (!base.virtual_ || !c.is_abstract())
            deleted = deleted || !is_destructible(c, base.base, true);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                deleted = deleted || !is_destructible(c, *inner, false);
    return deleted;
}

/* [class.union.anon]/4: the class whose variant members those of `c` are:
   of an anonymous union, the one it is in */
Class variant_class(Class c)
{
    while (c.key() == ClassKey::Union) {
        auto object = c.anonymous_object();
        if (!object || !object->as_data_member())
            break;
        c = *object->scope().owner()->as_class();
    }
    return c;
}

void SpecialMemberRules::missing_deallocation(Class c)
{
    context.note(Declaration(c).where(),
                 "virtual destructor requires an unambiguous, accessible "
                 "'operator delete'");
}

void SpecialMemberRules::deleted_destructor_because(Class c)
{
    if (context.is_trapping())
        return;
    Declaration of(variant_class(c));
    auto declared = c.destructor();
    if (declared && declared->is_deleted()) {
        context.note(declared->where(),
                     "'{}' has been explicitly marked deleted here",
                     declared->name());
        return;
    }
    if (declared)
        context.note(declared->where(),
                     "explicitly defaulted function was implicitly deleted "
                     "here");
    /* [class.dtor]/7 */
    if (c.lacks_deallocation()) {
        missing_deallocation(c);
        return;
    }
    for (BaseClass base : c.bases())
        if (!is_destructible(c, base.base, true)) {
            context.note(base.where,
                         "destructor of '{}' is implicitly deleted because "
                         "base class '{}' has {} destructor",
                         of, Declaration(base.base),
                         destructor_fault(base.base));
            deleted_subobject_destructor(base.base);
            return;
        }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        Optional<Class> inner;
        if (member)
            inner = member->element_type().as_class();
        if (!inner)
            continue;
        if (member->is_anonymous_union() &&
            !is_destructible(c, *inner, false)) {
            deleted_destructor_because(*inner);
            return;
        }
        if (c.key() == ClassKey::Union && inner->has_nontrivial_destructor()) {
            context.note(member->where(),
                         "destructor of '{}' is implicitly deleted because "
                         "variant field '{}' has a non-trivial destructor",
                         of, FieldName{*member});
            return;
        }
        if (is_destructible(c, *inner, false))
            continue;
        context.note(member->where(),
                     "destructor of '{}' is implicitly deleted because field "
                     "'{}' has {} destructor",
                     of, FieldName{*member}, destructor_fault(*inner));
        deleted_subobject_destructor(*inner);
        return;
    }
}

void SpecialMemberRules::deleted_subobject_destructor(Class inner)
{
    if (destruction(inner).subobject_deleted)
        deleted_destructor_because(inner);
}

/* [class.default.ctor]/1: a class's default constructor may be the
   specialization of a constructor template whose parameters have default
   arguments, or one of several: what overload resolution of no arguments
   finds, whoever asks (it is kept): its access is the caller's to check */
Optional<Function> SpecialMemberRules::selected_default_constructor(Class c)
{
    HackShare hack_share(20);
    if (!c.has_several_default_constructors()) {
        auto declared = c.default_constructor();
        if (declared && !declared->is_deleted())
            return declared;
        if (declared || !has_constructor_template(context, c))
            return none_value;
    }
    if (auto known = c.selected_default_constructor())
        return known;
    ScratchFrame<Expression> none(context.scratch);
    Location at = Declaration(c).where();
    auto made = well_formed(context, [&] {
        InitializationRules rules(context,
                                  {.kind = InitializedEntity::Kind::Base,
                                   .written = {},
                                   .place = at});
        rules.access_checked = true;
        return rules.construct(SyntaxElement(), at, c, none);
    });
    if (!made || !*made || (*made)->kind() != ExpressionKind::Construct)
        return none_value;
    Function selected = (*made)->called();
    if (c.is_defined())
        context.set_selected_default_constructor(c, selected);
    return selected;
}

bool SpecialMemberRules::chooses_deleted_default(Class c)
{
    if (!c.has_several_default_constructors() &&
        !has_constructor_template(context, c))
        return false;
    ScratchFrame<Expression> none(context.scratch);
    Location at = Declaration(c).where();
    Deeper unused(context.within.unevaluated);
    Diagnostics::Trap trap(context);
    InitializationRules rules(
        context,
        {.kind = InitializedEntity::Kind::Base, .written = {}, .place = at});
    rules.access_checked = true;
    (void)rules.construct(SyntaxElement(), at, c, none);
    bool deleted = trap.chose_deleted();
    trap.answered();
    return deleted;
}

/* (a deleted one is not selected, but is the one declared) */
Function SpecialMemberRules::named_default_constructor(Class c)
{
    if (auto selected = selected_default_constructor(c))
        return *selected;
    return *c.default_constructor();
}

bool SpecialMemberRules::default_constructible(Class c)
{
    HackShare hack_share(21);
    /* [expr.prim.lambda.closure]/13: a closure type "has no default
       constructor if the lambda-expression has a lambda-capture" */
    if (c.is_closure() && c.closure()->has_lambda_capture())
        return false;
    if (!c.default_constructor_is_implicit())
        return selected_default_constructor(c).has_value();
    if (auto known = c.is_default_constructible())
        return *known;
    bool constructible = !uninitialized_subobject(c, {}, true);
    if (c.is_defined())
        context.set_default_constructible(c, constructible);
    return constructible;
}

/* [class.base.init]/9: "if the entity is an anonymous union or a variant
   member ([class.union.anon]), no initialization is performed"; of the
   implicit constructor of a union, /2.5: "X is a union and all of its
   variant members are of const-qualified type (or array thereof)" */
Optional<UninitializedSubobject> SpecialMemberRules::uninitialized_subobject(
    Class of, CheckedSpan<const Declaration> initialized, bool implicit)
{
    /* [class.base.init]/9: the virtual bases too, of a class that is not
       abstract (its constructors initialize none) */
    OwnedArray<BaseClass> bases;
    for (BaseClass base : of.bases())
        if (!base.virtual_)
            bases.append(base);
    if (!of.is_abstract())
        for (BaseClass base : of.virtual_bases())
            bases.append(base);
    for (BaseClass base : bases) {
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
    bool initialized_variant = false;
    Optional<DataMember> first;
    Optional<DataMember> nontrivial;
    Optional<UninitializedSubobject> unusable;
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (union_) {
            variants++;
            const_variants +=
                static_cast<uint32_t>(member->element_type().is_const());
            if (!first)
                first = member;
            initialized_variant =
                initialized_variant || member->has_variant_initializer();
            auto inner = member->element_type().as_class();
            if (inner && !unusable)
                if (auto reason = default_initialization(
                        of, Type::of_class(*inner), false))
                    unusable =
                        UninitializedSubobject{.reason = *reason,
                                               .subobject = {.member = member},
                                               .class_ = inner};
            if (inner && !nontrivial &&
                !inner->has_trivial_default_constructor())
                nontrivial = member;
            continue;
        }
        /* [class.union.anon]/1: its members are the class's */
        if (auto inner = member->anonymous_class()) {
            if (auto missing =
                    uninitialized_subobject(*inner, initialized, implicit))
                return missing;
            continue;
        }
        uint32_t named = 0;
        for (Declaration e : initialized)
            named += static_cast<uint32_t>(e == d);
        /* [ext:gnu_zero_length_array] [impl.clang]: a constructor written
           constructs none of no elements, which an implicit one is deleted
           for all the same */
        if (!implicit && member->type().has_no_elements())
            continue;
        if (named || member->has_default_initializer())
            continue;
        if (auto reason = default_initialization(of, member->type(), false))
            return UninitializedSubobject{
                .reason = *reason,
                .subobject = {.member = member},
                .class_ = member->element_type().as_class()};
    }
    /* [class.default.ctor]/2.1: "X is a union that has a variant member with
       a non-trivial default constructor and no variant member of X has a
       default member initializer" */
    if (implicit && unusable && !initialized_variant)
        return unusable;
    if (implicit && nontrivial && !initialized_variant)
        return UninitializedSubobject{
            .reason = UninitializedSubobject::Reason::Variant,
            .subobject = {.member = nontrivial},
            .class_ = nontrivial->element_type().as_class()};
    if (implicit && union_ && variants && variants == const_variants)
        return UninitializedSubobject{.reason =
                                          UninitializedSubobject::Reason::Const,
                                      .subobject = {.member = first},
                                      .class_ = {}};
    return none_value;
}

void SpecialMemberRules::deleted_default_constructor_because(Class c)
{
    if (context.is_trapping())
        return;
    if (auto why = uninitialized_subobject(c, {}, true))
        not_initialized_because(c, *why, "default constructor of");
}

bool SpecialMemberRules::inherited_deleted(Function f, Location at)
{
    Class of = *f.object_class();
    Class base = *f.inherited_from()->object_class();
    OwnedArray<Function> called;
    subobject_constructors(of, *f.inherited_from(), called);
    OwnedArray<Declaration> initialized;
    for (Function one : called)
        initialized.append(Declaration(*one.object_class()));
    auto why = uninitialized_subobject(
        of, {initialized.data(), initialized.size()}, true);
    if (!why)
        return false;
    (void)context.ill_formed(at, "class.inhctor.init",
                             "constructor inherited by '{}' from base class "
                             "'{}' is implicitly deleted",
                             Declaration(of), Declaration(base));
    not_initialized_because(of, *why, "constructor inherited by");
    return true;
}

/* clang's notes: why `constructor`, one of `c`, is deleted */
void SpecialMemberRules::not_initialized_because(
    Class c, const UninitializedSubobject &why, const char *constructor)
{
    using Reason = UninitializedSubobject::Reason;
    if (context.is_trapping())
        return;
    /* (clang: where a defaulted one was declared, first) */
    if (auto defaulted = c.default_constructor();
        defaulted && defaulted->is_defaulted() && !defaulted->inherited_from())
        context.note(defaulted->where(),
                     "explicitly defaulted function was implicitly deleted "
                     "here");
    const Subobject &s = why.subobject;
    Location at = where_of(s);
    Declaration of(c);
    /* what a base or field of class type has */
    const char *has = "no default constructor";
    if (why.reason == Reason::Inaccessible)
        has = "an inaccessible default constructor";
    else if (why.reason == Reason::Deleted)
        has = "a deleted default constructor";
    else if (why.reason == Reason::Ambiguous)
        has = "multiple default constructors";
    else if (why.reason == Reason::Destructor &&
             destruction(*why.class_).subobject_deleted)
        has = "a deleted destructor";
    else if (why.reason == Reason::Destructor)
        has = "an inaccessible destructor";
    if (why.reason == Reason::Variant)
        context.note(at,
                     "{} '{}' is implicitly deleted "
                     "because variant field '{}' has a non-trivial default "
                     "constructor",
                     constructor, of, FieldName{*s.member});
    else if (s.base)
        context.note(at,
                     "{} '{}' is implicitly deleted "
                     "because base class '{}' has {}",
                     constructor, of, declaration_of(s), has);
    else if (why.reason == Reason::Reference)
        context.note(at,
                     "{} '{}' is implicitly deleted "
                     "because field '{}' of reference type '{}' would not "
                     "be initialized",
                     constructor, of, FieldName{*s.member}, s.member->type());
    else if (why.reason == Reason::Const)
        context.note(at,
                     "{} '{}' is implicitly deleted "
                     "because field '{}' of const-qualified type '{}' would "
                     "not be initialized",
                     constructor, of, FieldName{*s.member}, s.member->type());
    else
        context.note(at,
                     "{} '{}' is implicitly deleted "
                     "because field '{}' has {}",
                     constructor, of, FieldName{*s.member}, has);
    if (why.reason == Reason::Destructor)
        deleted_subobject_destructor(*why.class_);
    if (why.reason == Reason::Deleted) {
        Function deleted = named_default_constructor(*why.class_);
        context.note(deleted.where(),
                     "'{}' has been explicitly marked deleted here",
                     deleted.name());
    }
}

static const char *spelled(MemberAccess access)
{
    if (access == MemberAccess::Protected)
        return "protected";
    return "private";
}

Failed
SpecialMemberRules::must_initialize(Location at, Class of,
                                    const UninitializedSubobject &missing)
{
    using Reason = UninitializedSubobject::Reason;
    const Subobject &s = missing.subobject;
    Failed failed{};
    switch (missing.reason) {
    case Reason::Reference:
    case Reason::Const: {
        const char *kind = "const";
        if (missing.reason == Reason::Reference)
            kind = "reference";
        failed =
            context.ill_formed(at, "class.base.init",
                               "constructor for '{}' must explicitly "
                               "initialize the {} member '{}'",
                               Type::of_class(of), kind, FieldName{*s.member});
        context.note(s.member->where(), "declared here");
        return failed;
    }
    case Reason::NoDefaultConstructor:
        if (missing.class_->default_constructor_is_implicit()) {
            failed = context.ill_formed(
                at, "class.default.ctor",
                "call to implicitly-deleted default constructor of '{}'",
                Type::of_class(*missing.class_));
            deleted_default_constructor_because(*missing.class_);
            return failed;
        }
        if (s.base) {
            failed = context.ill_formed(
                at, "class.base.init",
                "constructor for '{}' must explicitly initialize the base "
                "class '{}' which does not have a default constructor",
                Type::of_class(of), declaration_of(s));
        } else {
            failed = context.ill_formed(
                at, "class.base.init",
                "constructor for '{}' must explicitly initialize the member "
                "'{}' which does not have a default constructor",
                Type::of_class(of), FieldName{*s.member});
            context.note(s.member->where(), "member is declared here");
        }
        context.note(missing.class_->where(), "'{}' declared here",
                     Declaration(*missing.class_));
        return failed;
    case Reason::Ambiguous: {
        ScratchFrame<Expression> none(context.scratch);
        return InitializationRules(context,
                                   {.kind = InitializedEntity::Kind::Base,
                                    .written = {},
                                    .place = at})
            .construct(SyntaxElement(), at, *missing.class_, none)
            .failure();
    }
    /* (of an implicit constructor alone) */
    case Reason::Variant:
        VBUG("a written constructor initializes no variant member");
    case Reason::Deleted: {
        Function selected = named_default_constructor(*missing.class_);
        failed = context.ill_formed(at, "class.base.init",
                                    "call to deleted constructor of '{}'",
                                    Type::of_class(*missing.class_));
        if (s.member)
            context.note(s.member->where(),
                         "default constructed field '{}' declared here",
                         FieldName{*s.member});
        context.note(selected.where(),
                     "'{}' has been explicitly marked deleted here",
                     selected.name());
        return failed;
    }
    /* [class.base.init]/12: "a mem-initializer ... potentially invokes the
       destructor" of its subobject */
    case Reason::Destructor: {
        auto used = AccessRules::Destroyed::Field;
        if (s.base)
            used = AccessRules::Destroyed::Base;
        return AccessRules(context)
            .destructor_accessible(at, *missing.class_, used)
            .failure();
    }
    case Reason::Inaccessible: {
        Function selected = named_default_constructor(*missing.class_);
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

} // namespace cplusplus::sema

} // extern "C++"
