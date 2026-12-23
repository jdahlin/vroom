/*
 * special-members.cpp: [special] the implicit default constructor's
 * deletion, and what a written constructor
 * initializes, decided by the same rule per subobject.
 */
#include "special-members.h"
#include "../template/templates.h"
#include "../../context/well-formed.h"
#include "../expression/expressions.h"
#include "../expression/literal-type.h"
#include "../initialization/initialization.h"
#include "access.h"

namespace cplusplus::sema2
{

/* [basic.types]/10.5.2: a constexpr constructor or constructor template of
   `c`'s, declared or inherited, that is no copy or move constructor */
static bool has_constexpr_constructor(Class c)
{
    bool found = false;
    for (Declaration d : c.members()) {
        if (auto using_ = d.as_base_using();
            using_ && using_->constructors && using_->qualifier.as_class()) {
            found = found ||
                    has_constexpr_constructor(*using_->qualifier.as_class());
            continue;
        }
        Optional<Function> f = d.as_function();
        /* [class.copy.ctor]/1: a template is never a copy constructor */
        bool templated = false;
        if (auto t = d.as_template(); t && t->pattern()) {
            f = t->pattern()->as_function();
            templated = true;
        }
        if (!f || !f->is_constructor())
            continue;
        /* (a defaulted default constructor's subobjects are literal) */
        bool constexpr_ = f->constexpr_kind() != ConstexprKind::None ||
                          (f->is_defaulted() && f->parameters().empty());
        if (constexpr_)
            found = found || templated || !copy_member(*f, c);
    }
    return found;
}

/* [basic.types]/10.5.2: "is either a closure type, an aggregate type, or
   has at least one constexpr constructor or constructor template
   (possibly inherited from a base class) that is not a copy or move
   constructor" */
static bool constexpr_constructible(Class c)
{
    if (c.is_aggregate())
        return true;
    if (!c.has_constructors())
        return !c.has_virtual_bases();
    return has_constexpr_constructor(c);
}

/* [dcl.constexpr]/5, [class.dtor]/9: "A defaulted destructor is a constexpr
   destructor if it satisfies the requirements for a constexpr destructor":
   no virtual base classes, and its subobjects' are; a union's invokes none
   (it is trivial or deleted) */
static bool constexpr_destructor(Class c)
{
    if (auto provided = c.provided_destructor())
        return provided->constexpr_kind() != ConstexprKind::None;
    if (c.key() == ClassKey::Union)
        return true;
    if (c.has_virtual_bases())
        return false;
    bool all = true;
    for (BaseClass base : c.bases())
        all = all && base.base.has_constexpr_destructor();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                all = all && inner->has_constexpr_destructor();
    return all;
}

/* [basic.types]/10.5.3: "if it is a union, at least one of its non-static
   data members is of non-volatile literal type"; /10.5.4: "if it is not a
   union, all of its non-static data members and base classes are of
   non-volatile literal types" */
static bool literal_class(Class c)
{
    if (!c.has_constexpr_destructor() || !constexpr_constructible(c))
        return false;
    uint32_t members = 0;
    uint32_t literal = 0;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member()) {
            members++;
            if (!member->element_type().is_volatile() &&
                is_literal(member->type()))
                literal++;
        }
    if (c.key() == ClassKey::Union)
        return !members || literal;
    for (BaseClass base : c.bases())
        if (base.virtual_ || !base.base.is_literal())
            return false;
    return members == literal;
}

void SpecialMemberRules::completed_class_constants(Class c)
{
    if (!constexpr_destructor(c))
        c.rule_out_constexpr_destructor(context);
    if (!literal_class(c))
        c.rule_out_literal(context);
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
    Type element = type.element_type();
    auto inner = element.as_class();
    if (element.is_const() &&
        !(inner && inner->is_const_default_constructible()))
        return Reason::Const;
    if (!inner)
        return none_value;
    auto constructor = inner->default_constructor();
    if (inner->has_several_default_constructors()) {
        constructor = selected_default_constructor(*inner);
        if (!constructor)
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
    return !destruction(context, inner).subobject_deleted &&
           (!declared ||
            AccessRules(context).subobject_member_usable(of, *declared, base));
}

/* clang's word for the destructor, or its absence, that deletes the one of
   the class a subobject is in */
static const char *destructor_fault(Context &context, Class inner)
{
    if (destruction(context, inner).subobject_deleted)
        return "a deleted";
    return "an inaccessible";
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
                         destructor_fault(context, base.base));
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
                     of, FieldName{*member}, destructor_fault(context, *inner));
        deleted_subobject_destructor(*inner);
        return;
    }
}

void SpecialMemberRules::deleted_subobject_destructor(Class inner)
{
    if (destruction(context, inner).subobject_deleted)
        deleted_destructor_because(inner);
}

/* [class.default.ctor]/1: a class's default constructor may be the
   specialization of a constructor template whose parameters have default
   arguments, or one of several: what overload resolution of no arguments
   finds */
Optional<Function> SpecialMemberRules::selected_default_constructor(Class c)
{
    if (!c.has_several_default_constructors()) {
        auto declared = c.default_constructor();
        if (declared && !declared->is_deleted())
            return declared;
        if (declared || !has_constructor_template(context, c))
            return none_value;
    }
    ScratchFrame<Expression> none(context.scratch);
    Location at = Declaration(c).where();
    auto made = well_formed(context, [&] {
        return InitializationRules(context,
                                   {.kind = InitializedEntity::Kind::Base,
                                    .written = {},
                                    .place = at})
            .construct(SyntaxElement(), at, c, none);
    });
    if (!made || !*made || (*made)->kind() != ExpressionKind::Construct)
        return none_value;
    return (*made)->called();
}

bool SpecialMemberRules::default_constructible(Class c)
{
    /* [expr.prim.lambda.closure]/13: a closure type "has no default
       constructor if the lambda-expression has a lambda-capture" */
    if (c.is_closure() && c.closure()->has_lambda_capture())
        return false;
    if (!c.default_constructor_is_implicit())
        return selected_default_constructor(c).has_value();
    return !uninitialized_subobject(c, {}, true);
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
    using Reason = UninitializedSubobject::Reason;
    auto why = uninitialized_subobject(c, {}, true);
    if (!why)
        return;
    /* (clang: where a defaulted one was declared, first) */
    if (auto defaulted = c.default_constructor();
        defaulted && defaulted->is_defaulted())
        context.note(defaulted->where(),
                     "explicitly defaulted function was implicitly deleted "
                     "here");
    const Subobject &s = why->subobject;
    Location at = where_of(s);
    Declaration of(c);
    /* what a base or field of class type has */
    const char *has = "no default constructor";
    if (why->reason == Reason::Inaccessible)
        has = "an inaccessible default constructor";
    else if (why->reason == Reason::Deleted)
        has = "a deleted default constructor";
    else if (why->reason == Reason::Ambiguous)
        has = "multiple default constructors";
    else if (why->reason == Reason::Destructor &&
             destruction(context, *why->class_).subobject_deleted)
        has = "a deleted destructor";
    else if (why->reason == Reason::Destructor)
        has = "an inaccessible destructor";
    if (why->reason == Reason::Variant)
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because variant field '{}' has a non-trivial default "
                     "constructor",
                     of, FieldName{*s.member});
    else if (s.base)
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because base class '{}' has {}",
                     of, declaration_of(s), has);
    else if (why->reason == Reason::Reference)
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because field '{}' of reference type '{}' would not "
                     "be initialized",
                     of, FieldName{*s.member}, s.member->type());
    else if (why->reason == Reason::Const)
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because field '{}' of const-qualified type '{}' would "
                     "not be initialized",
                     of, FieldName{*s.member}, s.member->type());
    else
        context.note(at,
                     "default constructor of '{}' is implicitly deleted "
                     "because field '{}' has {}",
                     of, FieldName{*s.member}, has);
    if (why->reason == Reason::Destructor)
        deleted_subobject_destructor(*why->class_);
    if (why->reason == Reason::Deleted) {
        Function deleted = *why->class_->default_constructor();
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
        Function selected = *missing.class_->default_constructor();
        failed = context.ill_formed(at, "class.base.init",
                                    "call to deleted constructor of '{}'",
                                    Declaration(*missing.class_));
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

} // namespace cplusplus::sema2
