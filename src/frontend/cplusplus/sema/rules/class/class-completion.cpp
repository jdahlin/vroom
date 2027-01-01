/*
 * class-completion.cpp: what a class is once it is complete, see
 * class-completion.h.
 */
module;

#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_class;
import :rules_declaration;
import :context;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

/* each base class subobject of `c`, by its class, depth first */
static void base_subobjects(Class c, OwnedArray<DeclarationIndex> &out)
{
    for (BaseClass base : c.bases()) {
        out.append(Declaration(base.base).index());
        base_subobjects(base.base, out);
    }
}

/* [class.prop]/3: "S has at most one base class subobject of any given
   type": no class is a base of `c`, whose bases are standard-layout
   classes, along two paths */
static bool repeated_base(Class c)
{
    /* (one base's own are not repeated: it is a standard-layout class) */
    if (c.bases().size() < 2)
        return false;
    OwnedArray<DeclarationIndex> subobjects;
    base_subobjects(c, subobjects);
    std::sort(
        subobjects.begin(), subobjects.end(),
        [](DeclarationIndex a, DeclarationIndex b) { return a.precedes(b); });
    return std::adjacent_find(subobjects.begin(), subobjects.end()) !=
           subobjects.end();
}

/* [class.prop]/3, a class in the set M(X) of types: `x` holds an object of class `c`
   that may be at its own address: in its first non-static data member, any
   of a union's, or one of zero size, or in theirs */
static bool may_begin_with(Class x, Class c)
{
    bool found = false;
    bool first = true;
    for (Declaration d : x.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto inner = member->element_type().unqualified().as_class();
        bool considered = first || x.key() == ClassKey::Union ||
                          (member->is_overlapping() && inner->is_empty());
        first = false;
        if (inner && considered)
            found = found || Declaration(*inner) == Declaration(c) ||
                    may_begin_with(*inner, c);
    }
    return found;
}

/* ... "has no element of the set M(S) of types as a base class" */
static bool base_at_first_member(Class s, Class of)
{
    bool found = false;
    for (BaseClass base : of.bases())
        found = found || may_begin_with(s, base.base) ||
                base_at_first_member(s, base.base);
    return found;
}

static bool has_data_members(Class c)
{
    /* (an unnamed bit-field is one, [class.prop]/3.6, though no member) */
    bool has = c.data_member_access() != 0 ||
               static_cast<bool>(c.first_unnamed_bit_field());
    for (BaseClass base : c.bases())
        has = has || has_data_members(base.base);
    return has;
}

/* [class.prop]/3: a standard-layout class "has the same access control
   ([class.access]) for all non-static data members", members and base
   classes of standard-layout types, "has all non-static data members and
   bit-fields in the class and its base classes first declared in the same
   class", at most one base class subobject of a type, and no base class
   of a type in M(S); "has no virtual functions" and no virtual
   base classes.  Each member's and base's class is complete
   before it, so its answer is already known */
static bool standard_layout(Class c)
{
    uint8_t access = c.data_member_access();
    bool standard = (access & (access - 1)) == 0 && !c.is_dynamic();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member()) {
            /* [class.prop]/3.1: no member "of type ... reference" */
            if (member->type().as_reference())
                standard = false;
            if (auto inner = member->element_type().unqualified().as_class())
                standard = standard && inner->is_standard_layout();
        }
    /* (the classes with non-static data members: itself and its bases) */
    uint32_t with_members = 0;
    if (access || c.first_unnamed_bit_field())
        with_members++;
    for (BaseClass base : c.bases()) {
        standard = standard && base.base.is_standard_layout();
        /* (asked of a standard-layout class alone: a tree of bases) */
        if (standard && has_data_members(base.base))
            with_members++;
    }
    return standard && with_members <= 1 && !repeated_base(c) &&
           !base_at_first_member(c, c);
}

/* [dcl.constexpr]/3, /4: the defaulted or implicit default constructor of
   `c` would be constexpr: no virtual base classes, and each constructor it
   selects for a base or a member is ([impl.clang]: a union's calls none) */
static bool default_constructs_constant(Class c)
{
    if (c.has_virtual_bases())
        return false;
    bool all = true;
    for (BaseClass base : c.bases())
        all = all && base.base.has_constexpr_default_constructor();
    if (c.key() == ClassKey::Union)
        return all;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member();
            member && !member->has_variant_initializer())
            if (auto inner = member->element_type().as_class())
                all = all && inner->has_constexpr_default_constructor();
    return all;
}

/* Class::has_constexpr_default_constructor, a constructor template's too */
static bool constexpr_default_constructor(Class c)
{
    bool implied = default_constructs_constant(c);
    if (!c.has_constructors() || c.default_constructor_is_implicit())
        return implied;
    bool found = false;
    for (Declaration d : c.members()) {
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        if (!f || !f->is_constructor() || !f->parameters().needs_no_argument())
            continue;
        if (f->is_defaulted())
            found = found || implied;
        else
            found = found || f->constexpr_kind() != ConstexprKind::None;
    }
    return found;
}

/* [basic.types]/10.5.2: a constexpr constructor or constructor template of
   `c`'s, declared or inherited, that is no copy or move constructor */
static bool has_constexpr_constructor(Class c, bool default_)
{
    bool found = false;
    for (Declaration d : c.members()) {
        if (auto using_ = d.as_base_using();
            using_ && using_->constructors && using_->qualifier.as_class()) {
            Class base = *using_->qualifier.as_class();
            found =
                found || has_constexpr_constructor(
                             base, base.has_constexpr_default_constructor());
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
        bool constexpr_ =
            f->constexpr_kind() != ConstexprKind::None ||
            (f->is_defaulted() && f->parameters().empty() && default_);
        if (constexpr_)
            found = found || templated || !copy_member(*f, c);
    }
    return found;
}

/* [basic.types]/10.5.2: "is either a closure type, an aggregate type, or
   has at least one constexpr constructor or constructor template
   (possibly inherited from a base class) that is not a copy or move
   constructor" */
static bool constexpr_constructible(Class c, bool default_)
{
    if (c.is_closure() || c.is_aggregate())
        return true;
    /* (beside inherited ones too) */
    if (!c.has_constructors() || c.default_constructor_is_implicit())
        if (default_)
            return true;
    return has_constexpr_constructor(c, default_);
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
static bool literal_class(Class c, const ClassProperties &found)
{
    if (!found.constexpr_destructor ||
        !constexpr_constructible(c, found.constexpr_default_constructor))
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

static bool structural(Type type)
{
    if (auto reference = type.as_reference())
        return reference->is_lvalue();
    if (auto c = type.as_class())
        return c->is_structural();
    /* ([ext:clang_atomic]: an atomic type is no scalar type) */
    return !type.is_void() && !type.as_array() && !type.as_function_type() &&
           !type.as_atomic();
}

/* [temp.param]/7: "a literal class type with the following properties: all
   base classes and non-static data members are public and non-mutable and
   the types of all bases classes and non-static data members are structural
   types or (possibly multi-dimensional) array thereof" */
static bool structural_class(Class c, const ClassProperties &found)
{
    bool all = found.constexpr_destructor;
    /* [expr.prim.lambda.capture]/10: "an unnamed non-static data member" for
       each capture ([impl.clang]: not public) */
    if (c.is_closure() && c.closure()->first_capture())
        return false;
    for (BaseClass base : c.bases())
        all = all && base.access == MemberAccess::Public &&
              base.base.is_structural();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            all = all && member->member_access() == MemberAccess::Public &&
                  !member->is_mutable() && structural(member->element_type());
    return all;
}

/* [class.default.ctor]/3: "A default constructor is trivial if it is not
   user-provided and if": /3.1 no virtual functions and no virtual base
   classes, /3.2 the direct bases' are, /3.3 no default member initializer
   (counted as the members are declared), /3.4 the members' are.  A base or
   a member's class with no default constructor at all has no trivial one
   either; one with no other than a template's specialization calls that */
static bool nontrivial_default_constructor(Class c)
{
    bool found = !c.has_trivial_default_constructor() || c.is_dynamic();
    if (c.has_constructors() && !c.default_constructor())
        found = found || c.has_default_constructor_template();
    auto trivial = [](Class of) {
        return of.has_trivial_default_constructor() &&
               (of.default_constructor() ||
                of.default_constructor_is_implicit());
    };
    for (BaseClass base : c.bases())
        found = found || !trivial(base.base);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                found = found || !trivial(*inner);
    return found;
}

/* [class.copy.ctor]/11: no virtual functions and no virtual base classes
   (/11.1), and the constructor "selected" for each base (/11.2) and member
   (/11.3), the declared one or the implicit one, is trivial */
static bool nontrivial_copy(Class c)
{
    bool found = c.has_nontrivial_copy() || c.is_dynamic();
    for (BaseClass base : c.bases())
        found = found || base.base.has_nontrivial_copy();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                found = found || inner->has_nontrivial_copy();
    return found;
}

/* [class.dtor]/8: a virtual destructor (/8.1; a base's makes the implicit
   one virtual, /13) is not trivial, nor one whose bases' (/8.2) or members'
   (/8.3) are not */
static bool nontrivial_destructor(Class c)
{
    bool found = c.has_nontrivial_destructor() ||
                 c.virtual_destructor_slot().has_value();
    for (BaseClass base : c.bases())
        found = found || base.base.has_nontrivial_destructor();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                found = found || inner->has_nontrivial_destructor();
    return found;
}

/* Class::has_restricted_destructor; a union's implicit one is deleted by a
   variant member's that is not trivial ([class.dtor]/7.1) */
static bool restricted_destructor(Class c)
{
    bool found = c.has_restricted_destructor();
    if (auto destructor = c.destructor())
        found = found || destructor->is_deleted() ||
                destructor->member_access() != MemberAccess::Public;
    for (BaseClass base : c.bases())
        found = found || base.base.has_restricted_destructor();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                found = found || inner->has_restricted_destructor() ||
                        (c.key() == ClassKey::Union &&
                         inner->has_nontrivial_destructor());
    return found;
}

/* [class.dtor]/7: a destructor that is deleted, or not accessible from `c`;
   a union's variant member's that is not trivial */
bool undestroyable_subobject(Class c)
{
    for (BaseClass base : c.bases()) {
        Destruction of = destruction(base.base);
        auto declared = base.base.destructor();
        bool usable =
            of.public_ || class_in_member_or_friend(c, base.base) ||
            (declared && declared->member_access() == MemberAccess::Protected);
        if (of.subobject_deleted || !usable)
            return true;
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        Optional<Class> inner;
        if (member)
            inner = member->element_type().as_class();
        if (!inner)
            continue;
        Destruction of = destruction(*inner);
        if (of.subobject_deleted ||
            !(of.public_ || class_in_member_or_friend(c, *inner)) ||
            (c.key() == ClassKey::Union && inner->has_nontrivial_destructor()))
            return true;
    }
    return false;
}

/* Class::has_nothrow_destruction */
static bool nothrow_destruction(Class c)
{
    if (auto destructor = c.destructor();
        destructor && destructor->parameters().noexcept_written())
        return false;
    bool all = true;
    for (BaseClass base : c.bases())
        all = all && base.base.has_nothrow_destruction();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                all = all && inner->has_nothrow_destruction();
    return all;
}

static bool declares_assignment(Class c)
{
    Name assign = Name::operator_of(PreprocessingOpOrPunc::Equal);
    bool found = false;
    for (Declaration d : c.members())
        found = found || d.name() == assign;
    return found;
}

/* [diff.cpp17.dcl.dcl]/3: "A class that has user-declared constructors is
   never an aggregate."  Before C++20 only a user-provided, explicit or
   inherited one kept it from being one */
static bool constructors_allow_aggregate(Class c)
{
    if (c.inherits_constructors())
        return false;
    for (Declaration d : c.members()) {
        Optional<Function> f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        if (f && f->is_constructor() &&
            (f->is_explicit() || !(f->is_defaulted() || f->is_deleted())))
            return false;
    }
    return true;
}

void ClassCompletion::complete(Class defined)
{
    if (defined.symbol_attributes().bit_field_units ==
            BitFieldUnits::SameSize &&
        !context.microsoft_bit_fields() && !context.microsoft_layout() &&
        (defined.is_polymorphic() || !defined.bases().empty()))
        (void)context.extension_error(
            defined.where(), "incompatible-ms-struct",
            "ms_struct may not produce Microsoft-compatible layouts for "
            "classes with base classes or virtual functions");
    context.define_class(defined);
    if (!context.has(
            LanguageFeature::AggregatesWithoutUserDeclaredConstructors) &&
        defined.has_constructors() && constructors_allow_aggregate(defined))
        defined.mark_aggregate_despite_constructors(context);
    ClassProperties found{
        .standard_layout = standard_layout(defined),
        /* (a dependent base may override what another base leaves pure: each
           instantiation's own) */
        .abstract = defined.is_polymorphic() &&
                    !(defined.is_pattern() && defined.dependent_base_count()) &&
                    contains_pure_overrider(defined),
        .nontrivial_default_constructor =
            nontrivial_default_constructor(defined),
        .nontrivial_copy = nontrivial_copy(defined),
        .nontrivial_destructor = nontrivial_destructor(defined),
        .restricted_destructor = restricted_destructor(defined),
        .declares_assignment = declares_assignment(defined),
        .constexpr_destructor = constexpr_destructor(defined),
        .constexpr_default_constructor = constexpr_default_constructor(defined),
        .nothrow_destruction = nothrow_destruction(defined),
    };
    found.literal = literal_class(defined, found);
    found.structural = structural_class(defined, found);
    found.undestroyable_subobject =
        found.restricted_destructor && undestroyable_subobject(defined);
    defined.record_properties(context, found);
    if (auto at = Declaration(defined).symbol_attributes().signs_vtable)
        (void)vtable_signed(context, *at, defined);
    /* [impl.clang] Apple's "POD for the purpose of layout" is C++11's */
    if (context.apple_layout() && is_pod(context, Type::of_class(defined)))
        defined.keep_tail_padding(context);
}

} // namespace cplusplus::sema

} // extern "C++"
