/*
 * class-traits.cpp: [ext:clang_type_traits] the traits clang answers from a
 * class's declarations: the deprecated GNU ones of its special members,
 * unique object representations ([meta.unary.prop]), trivial relocation
 * (clang's own rule, and C++26's [class.prop] of P2786), implicit lifetime
 * and passing in registers.  The old analysis's ext/clang/class-traits.cpp,
 * over sema2's members.
 */
#include "class-traits.h"
#include "expressions.h"
#include "../class/special-members.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"

namespace cplusplus::sema2
{

bool has_trivial_default(Class c)
{
    return c.has_trivial_default_constructor() &&
           (c.default_constructor() || c.default_constructor_is_implicit());
}

bool is_pod(Context &context, Type type)
{
    Type element = type.element_type();
    if (auto c = element.as_class())
        return c->is_standard_layout() && has_trivial_default(*c) &&
               SpecialMemberRules(context).is_trivially_copyable(*c);
    return !element.as_function_type() && !element.as_reference() &&
           !element.is_void() && !element.as_atomic();
}

/* [impl.clang] a deprecated GNU trait of class c (__has_trivial_*,
   __has_nothrow_*), which clang answers by the declarations of c's special
   members of one kind: __has_trivial_* each of them trivial, and (but for
   a copy, which clang does not ask) one there; __has_nothrow_* trivial so,
   or one there and each that is not deleted non-throwing */
Analysed<bool> ExpressionRules::gnu_member_trait(Location at,
                                                 TypeTraitKind trait, Class c)
{
    Optional<CopyMember> kind;
    bool nothrow = false;
    bool needs_existence = true;
    switch (trait) {
    case TypeTraitKind::HasNothrowConstructor:
        nothrow = true;
        break;
    case TypeTraitKind::HasTrivialCopy:
        kind = CopyMember::CopyConstructor;
        needs_existence = false;
        break;
    case TypeTraitKind::HasNothrowCopy:
        kind = CopyMember::CopyConstructor;
        nothrow = true;
        break;
    case TypeTraitKind::HasTrivialAssign:
        kind = CopyMember::CopyAssignment;
        needs_existence = false;
        break;
    case TypeTraitKind::HasNothrowAssign:
        kind = CopyMember::CopyAssignment;
        nothrow = true;
        break;
    case TypeTraitKind::HasTrivialMoveConstructor:
        kind = CopyMember::MoveConstructor;
        break;
    case TypeTraitKind::HasTrivialMoveAssign:
        kind = CopyMember::MoveAssignment;
        break;
    default:
        kind = CopyMember::MoveAssignment;
        nothrow = true;
        break;
    }
    bool exists = false;
    bool trivial = true;
    bool throws = false;
    /* whether `f` may throw */
    auto throwing = [&](Function f) -> Checked {
        if (Checked known = TemplateRules(context).exception_needed(f); !known)
            return known;
        ParameterList parameters = f.parameters();
        if (parameters.exception_state() != ExceptionState::Known)
            return context.not_yet(at, "except.spec",
                                   "a trait of a special member whose "
                                   "exception specification is not known");
        throws = throws || !parameters.non_throwing();
        return done;
    };
    SpecialMemberRules special(context);
    if (!kind && c.default_constructor_is_implicit()) {
        /* [impl.clang] the implicit one is there for clang when it is
           defined as deleted too, and throws nothing then */
        exists = true;
        trivial = has_trivial_default(c);
        if (special.default_constructible(c) && !trivial && nothrow) {
            std::array<Type, 1> types{Type::of_class(c)};
            auto made = direct_initialization(at, {types.data(), types.size()});
            if (!made)
                return made.failure();
            if (*made) {
                auto may = potentially_throwing(**made);
                if (!may)
                    return may.failure();
                throws = *may;
            }
        }
    } else {
        if (kind)
            special.declare_copies(c);
        /* ([class.copy.ctor]/8, [class.copy.assign]/4: a member that is a
           user's makes none of it) */
        ScratchFrame<Function> members(context.scratch);
        for (Declaration d : c.members()) {
            auto f = d.as_function();
            if (!f || f->specialization())
                continue;
            if (kind && copy_member(*f, c) == kind)
                members.append(*f);
            if (!kind && f->is_constructor() && !f->parameters().required())
                members.append(*f);
        }
        exists = !members.empty();
        trivial = exists || !needs_existence;
        for (Function f : members) {
            bool derived = f.is_implicit() || f.is_defaulted();
            /* [impl.clang] a member deleted by a declaration is not asked
               whether it is trivial; one defaulted as deleted is no
               non-throwing one */
            if (f.is_deleted() && !derived)
                continue;
            if (f.is_deleted())
                throws = true;
            if (kind)
                trivial = trivial && derived && f.is_trivial();
            else
                trivial = trivial && f.is_defaulted() && has_trivial_default(c);
            if (f.is_deleted())
                continue;
            if (!(derived && f.is_trivial()))
                if (Checked known = throwing(f); !known)
                    return known.failure();
            /* (clang's HasNoThrowConstructor asks for no parameters) */
            if (!kind && !f.parameters().empty())
                throws = true;
        }
    }
    return trivial || (nothrow && exists && !throws);
}

/* [meta.unary.prop] has_unique_object_representations: "T is trivially
   copyable, and any two objects of type T with the same value have the
   same object representation": an integer, pointer or enumeration type
   has; a floating-point one has not; a class, when it is trivially
   copyable, is no dynamic class, and its bases and members all have, with
   no padding between or after them.  [ext:clang_type_traits]
   __is_trivially_equality_comparable asks without the first
   (`check_copyable`) */
Analysed<bool> ExpressionRules::unique_representation(Location at, Type type,
                                                      bool check_copyable)
{
    UniqueBits known;
    return unique_representation(at, type, check_copyable, known);
}

Analysed<bool> ExpressionRules::unique_representation(Location at, Type type,
                                                      bool check_copyable,
                                                      UniqueBits &known)
{
    type = type.element_type().unqualified();
    if (type.is_enumeration() || type.as_pointer() || type.as_member_pointer())
        return true;
    /* (a reference member's is a pointer's) */
    if (type.as_reference())
        return true;
    if (type.as_function_type() || type.as_atomic() || type.as_complex() ||
        type.as_vector() || type.is_floating_point() || type.is_void() ||
        type.fundamental_type() == FundamentalType::StdNullptrT)
        return false;
    auto c = type.as_class();
    if (!c) {
        if (!type.is_integral())
            return context.not_yet(at, "ext:clang_type_traits",
                                   "the unique object representations of "
                                   "this type");
        /* _BitInt(N): when its bits fill its bytes */
        if (is_bit_int(type.fundamental_type())) {
            auto size = context.layout(type);
            return size &&
                   bit_int_width(type.fundamental_type()) == 8 * size->size;
        }
        return true;
    }
    auto whole = unique_extent(at, *c, check_copyable, known);
    if (!whole)
        return whole.failure();
    auto layout = context.layout(type);
    return whole->unique && layout && whole->bits == 8 * layout->size;
}

/* clang's structHasUniqueObjectRepresentations: whether the class's bases
   and members all have unique representations and cover its bytes from the
   first with no gap, and the bits they cover (a base's or an overlapping
   member's tail padding is left to what follows it) */
Analysed<ExpressionRules::UniqueExtent>
ExpressionRules::unique_extent(Location at, Class c, bool check_copyable,
                               UniqueBits &known)
{
    if (auto bits = known.find(c.index()))
        return UniqueExtent{.unique = true, .bits = *bits};
    auto found = unique_pieces(at, c, check_copyable, known);
    if (found && found->unique)
        known.replace(c.index(), found->bits);
    return found;
}

Analysed<ExpressionRules::UniqueExtent>
ExpressionRules::unique_pieces(Location at, Class c, bool check_copyable,
                               UniqueBits &known)
{
    if (Checked made = TemplateRules(context).complete(c); !made)
        return made.failure();
    /* (a member of it was diagnosed) */
    if (c.has_failed_member() || c.has_lost_members())
        return UniqueExtent{};
    UniqueExtent none;
    if ((check_copyable &&
         !SpecialMemberRules(context).is_trivially_copyable(c)) ||
        c.is_dynamic() || c.has_virtual_bases())
        return none;
    struct Piece {
        uint64_t offset;
        uint64_t size;
    };
    ScratchFrame<Piece> pieces(context.scratch);
    bool union_ = c.key() == ClassKey::Union;
    bool in_union = false;
    for (BaseClass base : c.bases()) {
        /* (an empty base has no bytes of its own) */
        if (base.base.is_empty())
            continue;
        auto sub = unique_extent(at, base.base, check_copyable, known);
        if (!sub)
            return sub.failure();
        if (!sub->unique)
            return none;
        pieces.append(Piece{.offset = 8 * base.offset, .size = sub->bits});
    }
    auto layout = context.layout(Type::of_class(c));
    if (!layout)
        return context.not_yet(at, "ext:clang_type_traits",
                               "the unique object representations of a class "
                               "that is not laid out");
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type type = member->type();
        /* (of a class itself, not an array of them) */
        Optional<Class> of = type.as_class();
        if (member->is_overlapping() && of && of->is_empty())
            continue;
        uint64_t size = 0;
        if (member->is_overlapping() && of) {
            auto sub = unique_extent(at, *of, check_copyable, known);
            if (!sub)
                return sub.failure();
            if (!sub->unique)
                return none;
            size = sub->bits;
        } else {
            auto sub = unique_representation(at, type, check_copyable, known);
            if (!sub)
                return sub.failure();
            if (!*sub)
                return none;
            auto whole = context.layout(type);
            if (!whole)
                return context.not_yet(at, "ext:clang_type_traits",
                                       "the unique object representations "
                                       "of a member of this type");
            size = 8 * whole->size;
        }
        if (uint32_t width = member->declared_bit_width()) {
            /* (a bit-field wider than its type has padding bits) */
            if (width > size)
                return none;
            size = width;
        }
        if (!size)
            continue;
        if (union_) {
            if (!member->bit_width() && size != 8 * layout->size)
                return none;
            in_union = true;
            continue;
        }
        pieces.append(
            Piece{.offset = 8 * member->offset() + member->bit_shift(),
                  .size = size});
    }
    if (union_)
        return UniqueExtent{.unique = in_union, .bits = 8 * layout->size};
    /* by offset (an insertion sort: they are nearly always in order) */
    for (uint32_t i = 1; i < pieces.size(); i++) {
        Piece one = pieces[i];
        uint32_t to = i;
        for (; to && pieces[to - 1].offset > one.offset; to--)
            pieces.set(to, pieces[to - 1]);
        pieces.set(to, one);
    }
    /* (each starts where the one before ends: a gap, an overlap or a piece
       of no bits is not unique) */
    uint64_t end = 0;
    for (Piece p : pieces) {
        if (p.offset != end || !p.size)
            return none;
        end += p.size;
    }
    return UniqueExtent{.unique = true, .bits = end};
}

/* __builtin_is_cpp_trivially_relocatable (P2786: a const or reference
   member, a defaulted move alone are not; a polymorphic class may be) and,
   not `cpp26`, clang's own __is_trivially_relocatable: that, of a class that
   is not polymorphic, or a class, not dynamic, that is passed in registers.
   What clang answers by rules not followed here is refused */
Analysed<bool> ExpressionRules::relocatable(Location at, Type type, bool cpp26)
{
    PassedClasses passed;
    return relocatable(at, type, cpp26, passed);
}

Analysed<bool> ExpressionRules::relocatable(Location at, Type type, bool cpp26,
                                            PassedClasses &passed)
{
    /* ([ext:clang_vla]: an array whose size the run gives is not) */
    if (type.is_variably_modified())
        return false;
    type = type.element_type().unqualified();
    if (type.as_reference() || type.as_function_type() || type.is_void())
        return false;
    auto refused = [&] {
        return context.not_yet(at, "ext:clang_type_traits",
                               "the trivial relocatability of this class");
    };
    auto c = type.as_class();
    if (!c) {
        if (type.is_scalar() ||
            type.fundamental_type() != FundamentalType::None)
            return true;
        return context.not_yet(at, "ext:clang_type_traits",
                               "the trivial relocatability of this type");
    }
    if (Checked made = TemplateRules(context).complete(*c); !made)
        return made.failure();
    if (c->has_virtual_bases())
        return false;
    SpecialMemberRules special(context);
    special.declare_copies(*c);
    if (!cpp26) {
        /* [impl.clang] first P2786's for a class that is not polymorphic */
        if (!c->is_polymorphic()) {
            auto later = relocatable(at, type, true);
            if (later && *later)
                return true;
            if (!later && !later.unsupported())
                return later.failure();
        }
        if (c->is_dynamic())
            return false;
        special.prepare_calls(type);
        return !c->is_nontrivial_for_calls().value_or(true);
    }
    if (!passed.insert(c->index()))
        return true;
    /* what the class declares of each copy or move member */
    std::array<bool, 4> declares{};
    std::array<bool, 4> defaults{};
    bool constructor_of_users = false;
    bool deleted_copy = false;
    for (Declaration d : c->members()) {
        auto f = d.as_function();
        if (!f)
            continue;
        auto kind = copy_member(*f, *c);
        if (!kind)
            continue;
        auto which = static_cast<size_t>(*kind);
        if (!f->is_implicit()) {
            declares[which] = true;
            defaults[which] = defaults[which] || f->is_defaulted();
        }
        bool constructor = *kind == CopyMember::CopyConstructor ||
                           *kind == CopyMember::MoveConstructor;
        constructor_of_users =
            constructor_of_users ||
            (constructor && !f->is_implicit() && !f->is_defaulted());
        deleted_copy = deleted_copy || (*kind == CopyMember::CopyConstructor &&
                                        f->is_deleted());
    }
    auto has = [](const std::array<bool, 4> &set, CopyMember kind) {
        return set[static_cast<size_t>(kind)];
    };
    bool moves = has(defaults, CopyMember::MoveConstructor);
    bool copies = has(defaults, CopyMember::CopyConstructor);
    bool move_assigns = has(defaults, CopyMember::MoveAssignment);
    bool copy_assigns = has(defaults, CopyMember::CopyAssignment);
    /* a user-declared move assignment operator: user-provided or deleted */
    if (has(declares, CopyMember::MoveAssignment) && !move_assigns)
        return false;
    if (c->key() == ClassKey::Union) {
        /* a union of members that copy as bytes */
        if (special.is_trivially_copyable(*c))
            return true;
        if (deleted_copy && !moves)
            return false;
        return refused();
    }
    if (c->provided_destructor() || constructor_of_users)
        return false;
    /* P2786's default movable: construction and assignment from an xvalue
       both choose implicit or defaulted members */
    if (moves && !move_assigns && !copy_assigns)
        return false;
    if (move_assigns && !moves && !copies)
        return false;
    bool defaulted_pair = (moves && move_assigns) ||
                          (copies && copy_assigns && !moves && !move_assigns);
    if (!defaulted_pair && has(declares, CopyMember::CopyAssignment))
        return false;
    for (BaseClass base : c->bases()) {
        auto one = relocatable(at, Type::of_class(base.base), cpp26, passed);
        if (!one || !*one)
            return one;
    }
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type field = member->type();
        bool constant = field.is_const();
        while (auto array = field.as_array()) {
            field = array->element();
            constant = constant || field.is_const();
        }
        if (field.as_reference() || constant)
            return false;
        auto one = relocatable(at, field, cpp26, passed);
        if (!one || !*one)
            return one;
    }
    return true;
}

/* [ext:clang_type_traits] the answer of a trait of a class's declarations,
   `type` complete where the trait asks it */
Analysed<bool> ExpressionRules::class_query(Location at, TypeTraitKind trait,
                                            Type type)
{
    bool array = type.as_array().has_value();
    Type element = type.element_type();
    bool constant = element.is_const();
    element = element.unqualified();
    Optional<Class> c = element.as_class();
    bool function = element.as_function_type().has_value();
    auto reference = element.as_reference();
    bool object = !function && !reference && !element.is_void();
    SpecialMemberRules special(context);
    switch (trait) {
    case TypeTraitKind::HasUniqueObjectRepresentations:
        if (reference || function)
            return false;
        return unique_representation(at, type, true);
    case TypeTraitKind::IsTriviallyRelocatable:
        return relocatable(at, type, false);
    case TypeTraitKind::IsCppTriviallyRelocatable:
        return relocatable(at, type, true);
    case TypeTraitKind::IsTriviallyEqualityComparable:
        if (array)
            return false;
        return equality_comparable(at, element);
    case TypeTraitKind::IsCompleteType: {
        Type outer = type;
        while (auto one = outer.as_array()) {
            if (!one->has_bound())
                return false;
            outer = one->element();
        }
        if (auto inner = outer.unqualified().as_class())
            if (Checked made = TemplateRules(context).complete(*inner); !made)
                return made.failure();
        if (outer.as_class())
            return outer.is_complete();
        return !outer.is_void();
    }
    case TypeTraitKind::IsBitwiseCloneable:
        return !element.is_void() &&
               !(c && (c->has_failed_member() || c->has_lost_members()));
    case TypeTraitKind::IsImplicitLifetime: {
        /* [basic.types]/9: scalar types, implicit-lifetime classes
           ([class.prop]/9: an aggregate whose destructor is not
           user-provided, or a class with a trivial eligible constructor
           and a trivial, non-deleted destructor) and arrays */
        if (array)
            return true;
        if (!c)
            return object;
        /* ([dcl.fct.def.default]/5: one deleted on its first declaration is
           not user-provided) */
        if (c->is_aggregate())
            return !c->provided_destructor() ||
                   c->provided_destructor()->is_deleted();
        /* (a trivial destructor, not deleted: whoever may name it) */
        if (c->has_nontrivial_destructor() ||
            (c->destructor() && c->destructor()->is_deleted()) ||
            destruction(*c).subobject_deleted)
            return false;
        /* an eligible constructor: not deleted */
        if (has_trivial_default(*c) && special.default_constructible(*c) &&
            !(c->default_constructor() &&
              c->default_constructor()->is_deleted()))
            return true;
        special.declare_copies(*c);
        bool found = false;
        for (Declaration d : c->members()) {
            auto f = d.as_function();
            found = found || (f && f->is_constructor() && !f->is_deleted() &&
                              (f->is_implicit() || f->is_defaulted()) &&
                              f->is_trivial() && copy_member(*f, *c));
        }
        return found;
    }
    case TypeTraitKind::CanPassInRegs: {
        if (!c || array || type.is_const() || type.is_volatile())
            return context.ill_formed(at, "ext:clang_type_traits",
                                      "__can_pass_in_regs of a type that is "
                                      "not an unqualified class type");
        special.declare_copies(*c);
        special.prepare_calls(type);
        auto nontrivial = c->is_nontrivial_for_calls();
        if (!nontrivial)
            return context.not_yet(at, "ext:clang_type_traits",
                                   "how an object of this class is passed");
        return !*nontrivial;
    }
    default:
        break;
    }
    /* the deprecated copy, assignment and nothrow traits */
    bool assign = trait == TypeTraitKind::HasTrivialAssign ||
                  trait == TypeTraitKind::HasNothrowAssign;
    bool copy = assign || trait == TypeTraitKind::HasTrivialCopy ||
                trait == TypeTraitKind::HasNothrowCopy;
    if (function || element.is_void())
        return false;
    if (reference)
        return trait == TypeTraitKind::HasTrivialCopy ||
               trait == TypeTraitKind::HasNothrowCopy;
    if (assign && constant)
        return false;
    /* [impl.clang] an array's copy and assignment are answered by whether
       it is a POD type, not by its element's members */
    if (array && copy)
        return is_pod(context, element);
    if (!c)
        return true;
    /* [impl.clang] a POD class answers true before its members are asked */
    if (is_pod(context, element))
        return true;
    return gnu_member_trait(at, trait, *c);
}

} // namespace cplusplus::sema2
