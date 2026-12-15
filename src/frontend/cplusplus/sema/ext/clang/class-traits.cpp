/*
 * class-traits.cpp: [ext:clang_type_traits] the traits of one type that ask
 * about a class's declaration ([meta.unary.prop]: is_abstract,
 * is_polymorphic, is_aggregate, is_empty, is_trivial, is_trivially_copyable,
 * is_trivially_destructible, has_virtual_destructor), from what the
 * analysis keeps of the class: its members and bases, its virtual
 * functions, its special members.  Those not decided here (is_final,
 * is_standard_layout, is_pod, has_unique_object_representations) are
 * unsupported.
 */
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/* [class.prop]/2 (an empty class): "no non-static data members other than
   bit-fields of size zero, no virtual functions, no virtual base classes,
   and no non-empty base classes" ([meta.unary.prop]: and not a union) */
bool SemanticAnalysis::empty_class(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.union_ || x.details().dynamic || x.details().virtual_base_count)
        return false;
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.base_subobject || m.kind != Entity::Kind::Variable ||
            !m.nonstatic_member)
            continue;
        /* [impl.clang] a [[no_unique_address]] member of an empty class
           type leaves the class empty (clang's CXXRecordDecl::isEmpty,
           whatever the class's size; libc++'s _LIBCPP_COMPRESSED_ELEMENT
           and __is_empty of __map_value_compare<K, V, less<K>>) */
        if (m.no_unique_address && !m.bit_field &&
            type_table[m.type.unqualified()].kind == Type::Kind::ClassType &&
            empty_class(type_table[m.type.unqualified()].entity))
            continue;
        if (!m.bit_field || m.details().bit_width)
            return false;
    }
    return std::ranges::all_of(bases_of(x), [&](EntityIndex base_index) {
        return empty_class(
            type_table[entity_table[base_index].type.unqualified()].entity);
    });
}

/* [class.copy.ctor]/14: a class whose implicit copy reads no value: no
   union, no scalar or array subobject */
bool SemanticAnalysis::copy_reads_nothing(EntityIndex c,
                                          bool empty_unions) const
{
    const Entity &x = entity_table[c];
    if ((x.union_ && !empty_unions) || x.details().dynamic ||
        x.details().virtual_base_count)
        return false;
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.base_subobject || m.kind != Entity::Kind::Variable ||
            !m.nonstatic_member)
            continue;
        const struct Type &t = type_table[m.type.unqualified()];
        if (x.union_ || t.kind != Type::Kind::ClassType ||
            !copy_reads_nothing(t.entity, empty_unions))
            return false;
    }
    return std::ranges::all_of(bases_of(x), [&](EntityIndex base) {
        return copy_reads_nothing(
            type_table[entity_table[base].type.unqualified()].entity,
            empty_unions);
    });
}

/* [class.virtual]/1 (polymorphic): a class that declares or inherits a
   virtual function (a virtual base alone does not make one) */
bool SemanticAnalysis::polymorphic_class(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (Optional<const DynamicClass &> d = dynamic_of(c))
        if (d->slot_count)
            return true;
    for (EntityIndex base_index : bases_of(x))
        if (polymorphic_class(
                type_table[entity_table[base_index].type.unqualified()].entity))
            return true;
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++)
        if (polymorphic_class(
                type_table
                    [entity_table[class_virtual_bases
                                      [x.details().first_virtual_base + i]]
                         .type.unqualified()]
                        .entity))
            return true;
    return false;
}

/* whether a destructor is declared virtual in class c or in a base class
   ([class.dtor]/9: a destructor overriding a virtual one is virtual) */
bool SemanticAnalysis::virtual_destructor(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.details().destructor && entity_table[x.details().destructor].virtual_)
        return true;
    for (EntityIndex base_index : bases_of(x))
        if (virtual_destructor(
                type_table[entity_table[base_index].type.unqualified()].entity))
            return true;
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++)
        if (virtual_destructor(
                type_table
                    [entity_table[class_virtual_bases
                                      [x.details().first_virtual_base + i]]
                         .type.unqualified()]
                        .entity))
            return true;
    return false;
}

/* whether class c, or a subobject's class, has what the analysis does not
   follow to its end in [class.prop]'s triviality: a deleted copy or move
   constructor or destructor (which clang counts as it does not
   the standard: "cwg1496: no"), a defaulted move */
bool SemanticAnalysis::triviality_unknown(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.implicit_copy_deleted || x.defaulted_move_constructor ||
        x.defaulted_move_assignment)
        return true;
    if (x.details().destructor && entity_table[x.details().destructor].deleted)
        return true;
    for (EntityIndex k : constructors_of(x))
        if (entity_table[k].deleted && copy_or_move_constructor(c, k))
            return true;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (triviality_unknown(k))
            return true;
    return false;
}

/* whether member function f is declared = default in its class
   ([dcl.fct.def.default]/5: not user-provided on its first declaration) */
bool SemanticAnalysis::declared_defaulted(EntityIndex f) const
{
    uint32_t d = entity_table[f].first_declaration;
    if (!d)
        return false;
    auto definition = entity_table.declaration(d).node.function_definition();
    return definition && definition.function_body().defaulted();
}

/* [class.prop]/3 as clang answers __is_trivial: no user-provided
   constructor of the default or the copy and move kinds, no user-provided
   copy assignment or destructor, no virtual function, no default member
   initializer, in the class and its subobjects; a special member declared
   deleted or defaulted is trivial (trivial_special_members counts them) */
bool SemanticAnalysis::clang_trivial_special_members(EntityIndex c,
                                                     bool as_subobject)
{
    const Entity &x = entity_table[c];
    bool const_copy = false;
    for (EntityIndex k : constructors_of(x))
        if (copy_or_move_constructor(c, k) &&
            !first_parameter_rvalue_reference(k) &&
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()]
                .operand.cv()
                .has(cv_const))
            const_copy = true;
    for (EntityIndex k : constructors_of(x)) {
        if (entity_table[k].implicit ||
            entity_table[k].constraint_unsatisfied || declared_deleted(k) ||
            declared_defaulted(k))
            continue;
        const struct Type &f = type_table[entity_table[k].type.unqualified()];
        if (as_subobject && const_copy && f.parameter_count &&
            copy_or_move_constructor(c, k) &&
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()]
                    .kind == Type::Kind::LvalueReference &&
            !type_table[type_table
                            .parameters(entity_table[k].type.unqualified())[0]
                            .unqualified()]
                 .operand.cv()
                 .has(cv_const))
            continue;
        if (!f.parameter_count || copy_or_move_constructor(c, k))
            return false;
    }
    if (x.details().dynamic ||
        (x.details().destructor && !declared_deleted(x.details().destructor) &&
         !declared_defaulted(x.details().destructor)))
        return false;
    LookupResult found = lookup_qualified(
        c, operator_name(PreprocessingOpOrPunc::Equal), LookupFilter::Any);
    if (found.unknown || found.ambiguous)
        return false;
    for (EntityIndex overload : overloads_of(found.entity))
        if (entity_table[overload].kind == Entity::Kind::Function &&
            (copy_assignment_operator(overload, c) ||
             move_assignment_operator(overload, c)) &&
            !entity_table[overload].constraint_unsatisfied &&
            !entity_table[overload].trivial_assignment &&
            !declared_deleted(overload) && !declared_defaulted(overload))
            return false;
    for (EntityIndex member_index : members_of(x))
        if (entity_table[member_index].details().default_initializer)
            return false;
    OwnedArray<EntityIndex> classes;
    OwnedArray<bool> from_const;
    subobject_copy_contexts(c, classes, from_const);
    for (size_t i = 0; i < classes.size(); i++)
        if (!clang_trivial_special_members(classes[i], from_const[i]))
            return false;
    return true;
}

/* what the subobject classes of a class are copied from: from a const
   object only when the class's implicit copy constructor takes a const
   reference, and a mutable member's class from a non-const one */
void SemanticAnalysis::subobject_copy_contexts(
    EntityIndex c, OwnedArray<EntityIndex> &classes,
    OwnedArray<bool> &from_const) const
{
    subobject_classes(c, classes);
    OwnedArray<EntityIndex> mutable_classes;
    mutable_member_classes(c, mutable_classes);
    bool const_parameter = true;
    for (EntityIndex k : classes)
        if (!has_const_copy_constructor(k))
            const_parameter = false;
    for (EntityIndex k : classes) {
        bool constant = const_parameter;
        for (EntityIndex m : mutable_classes)
            if (m == k)
                constant = false;
        from_const.append(constant);
    }
}

void SemanticAnalysis::mutable_member_classes(
    EntityIndex c, OwnedArray<EntityIndex> &out) const
{
    for (EntityIndex member : members_of(entity_table[c])) {
        const Entity &m = entity_table[member];
        if (m.base_subobject || !m.mutable_member)
            continue;
        QualifiedType t = m.type;
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        if (type_table[t.unqualified()].kind == Type::Kind::ClassType)
            out.append(type_table[t.unqualified()].entity);
    }
}

/* [class.prop]/1: whether class c is trivially copyable; known is false
   when the analysis cannot tell.  [ext:clang_type_traits] clang's answer
   (CXXRecordDecl::isTriviallyCopyable): no non-trivial copy or move
   constructor or assignment operator and a trivial destructor, where a
   deleted special member is trivial (cwg1734 is not applied: a class whose
   copy and move are all deleted is trivially copyable) */
bool SemanticAnalysis::class_trivially_copyable(EntityIndex c, bool &known,
                                                bool as_subobject)
{
    known = true;
    const Entity &x = entity_table[c];
    if (x.details().dynamic)
        return false;
    /* a user-provided destructor (a deleted one is trivial) */
    if (x.details().destructor && !declared_deleted(x.details().destructor) &&
        !declared_defaulted(x.details().destructor))
        return false;
    /* [class.copy.ctor]/11: a subobject's copy is made from a const object
       by the containing class's implicit copy constructor, which selects
       the base's const T& constructor ([over.match.best]) and not its
       T& one (cwg683): that one does not make the containing class
       non-trivial when the base also has a const one */
    bool const_copy = false;
    for (EntityIndex k : constructors_of(x))
        if (copy_or_move_constructor(c, k) &&
            !first_parameter_rvalue_reference(k) &&
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()]
                .operand.cv()
                .has(cv_const))
            const_copy = true;
    for (EntityIndex k : constructors_of(x)) {
        if (!copy_or_move_constructor(c, k) || entity_table[k].implicit ||
            declared_deleted(k) || declared_defaulted(k) ||
            entity_table[k].constraint_unsatisfied)
            continue;
        const struct Type &p =
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()];
        if (as_subobject && const_copy &&
            p.kind == Type::Kind::LvalueReference &&
            !p.operand.cv().has(cv_const))
            continue;
        return false;
    }
    LookupResult found = lookup_qualified(
        c, operator_name(PreprocessingOpOrPunc::Equal), LookupFilter::Any);
    /* [class.copy.assign]/1: "A user-declared copy assignment operator
       X::operator= is a non-static non-template member function of class
       X": a name held by member function templates only (move_iterator's
       operator=(const move_iterator<U>&)) declares none, and leaves the
       implicit ones (as trivial_assignment, operator-function.cpp) */
    OwnedArray<EntityIndex> assignments;
    if (found.unknown && found.unknown_entity &&
        member_function_template_of(found.unknown_entity) && !found.ambiguous) {
        for (const TemplateNameFunction &named : template_name_functions)
            if (named.name == found.unknown_entity)
                assignments.append(named.function);
    } else if (found.unknown || found.ambiguous) {
        known = false;
        return false;
    } else {
        for (EntityIndex o : overloads_of(found.entity))
            assignments.append(o);
    }
    for (EntityIndex o : assignments)
        if (entity_table[o].kind == Entity::Kind::Function &&
            (copy_assignment_operator(o, c) ||
             move_assignment_operator(o, c)) &&
            !entity_table[o].constraint_unsatisfied &&
            !entity_table[o].trivial_assignment && !declared_deleted(o) &&
            !declared_defaulted(o))
            return false;
    OwnedArray<EntityIndex> classes;
    OwnedArray<bool> from_const;
    subobject_copy_contexts(c, classes, from_const);
    for (size_t i = 0; i < classes.size(); i++) {
        if (entity_table[classes[i]].kind != Entity::Kind::ClassType) {
            known = false;
            return false;
        }
        if (!class_trivially_copyable(classes[i], known, from_const[i]) ||
            !known)
            return false;
    }
    return true;
}

/* [ext:clang_type_traits] __has_trivial_constructor and __is_trivial on a
   class with a constructor template: clang does not answer by the
   constructor [over.match.best] selects (llvm-project issue 59206); not
   followed */
static bool clang_template_default_constructor_of(const Entity &x)
{
    return x.details().constructor_template ||
           x.details().constructor_templates;
}

/* [class.derived]/2: whether class d has class b among its direct or
   indirect base classes, virtual ones included */
bool SemanticAnalysis::derives_from(EntityIndex d, EntityIndex b) const
{
    const Entity &x = entity_table[d];
    for (EntityIndex base_index : bases_of(x)) {
        EntityIndex k =
            type_table[entity_table[base_index].type.unqualified()].entity;
        if (k == b || derives_from(k, b))
            return true;
    }
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
        EntityIndex k =
            type_table[entity_table[class_virtual_bases
                                        [x.details().first_virtual_base + i]]
                           .type.unqualified()]
                .entity;
        if (k == b || derives_from(k, b))
            return true;
    }
    return false;
}

/* ( type-id , type-id ): __is_base_of(Base, Derived), [meta.rel] is_base_of:
   "Base is a base class of Derived, or both are the same non-union class
   type" (cv-qualification ignored); a type that is no class is none.  A
   Derived that is an incomplete class other than Base is ill-formed
   ([meta.rel]/5: "complete type"); [impl.clang] a union on either side is
   false before that is asked, and __builtin_is_virtual_base_of asks it of
   Base and Derived the same class too. */
AnalysisResult SemanticAnalysis::clang_base_of_trait(SyntaxRef n,
                                                     bool virtual_base,
                                                     ExpressionMeaning &m,
                                                     bool interconvertible)
{
    VTRY_VALUE(b, trait_type_id(first_element(n.elements(2))));
    VTRY_VALUE(d, trait_type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(b) || depends_on_template_parameter(d))
        return not_supported_because(n, "temp.dep.constexpr",
                                     "a base-of trait of a dependent type");
    /* [impl.clang] "variable length arrays are not supported in
       '__builtin_is_virtual_base_of'" (and in
       '__is_pointer_interconvertible_base_of'); __is_base_of's answer is
       false, neither being a class */
    if ((virtual_base || interconvertible) &&
        (variable_length_array(b) || variable_length_array(d)))
        return ill_formed(n,
                          "variable length arrays are not supported in this "
                          "type trait",
                          "ext.clang");
    const struct Type bk = type_table[b.unqualified()];
    const struct Type dk = type_table[d.unqualified()];
    bool value = false;
    if (bk.kind == Type::Kind::ClassType && dk.kind == Type::Kind::ClassType) {
        const auto both =
            std::to_array<const EntityIndex>({bk.entity, dk.entity});
        for (EntityIndex e : both)
            if (entity_table[e].kind != Entity::Kind::ClassType) {
                /* a class whose definition was refused: for that reason,
                   and held by its declaration */
                AnalysisResult refused = not_supported_because(
                    n, unknown_name_subclause(e, "meta.rel"),
                    "a base-of trait on a class type whose entity is not a "
                    "class");
                unsupported[unsupported.size() - 1].holder =
                    entity_table[e].holder;
                return refused;
            }
        /* an incomplete Derived (not one whose definition was refused):
           [meta.rel]/5 "Derived shall be a complete type" */
        auto incomplete = [&](EntityIndex e) {
            complete_for_trait(e);
            return !entity_table[e].defined && !entity_table[e].details().size;
        };
        bool either_union =
            entity_table[bk.entity].union_ || entity_table[dk.entity].union_;
        if (!interconvertible && either_union) {
            m = integer_constant(FundamentalType::Bool, false, n.first_token());
            return AnalysisResult::WellFormed;
        }
        /* (in a substitution clang's error is a hard one, LWG 3929, which
           substitution here would take as a failure: not followed) */
        if ((virtual_base || bk.entity != dk.entity) && incomplete(dk.entity) &&
            substituting)
            return not_supported_because(
                n, "meta.rel",
                "a base-of trait of an incomplete class in a substitution");
        if ((virtual_base || bk.entity != dk.entity) && incomplete(dk.entity))
            return ill_formed(n,
                              "if Base and Derived are class types and are "
                              "different types, Derived shall be a complete "
                              "type",
                              "meta.rel");
        if (virtual_base) {
            /* __builtin_is_virtual_base_of(B, D): B is one of D's virtual
               bases, direct or indirect ([class.mi]/4); a class is none of
               its own */
            require_complete(dk.entity);
            if (!entity_table[dk.entity].details().size)
                return not_supported_because(n, "meta.rel",
                                             "a virtual-base-of trait with a "
                                             "derived class that has no size");
            const Entity &x = entity_table[dk.entity];
            for (uint32_t i = 0; i < x.details().virtual_base_count; i++)
                if (type_table
                        [entity_table[class_virtual_bases
                                          [x.details().first_virtual_base + i]]
                             .type.unqualified()]
                            .entity == bk.entity)
                    value = true;
        } else if (bk.entity == dk.entity) {
            value = !entity_table[bk.entity].union_;
        } else {
            complete_for_trait(dk.entity);
            if (!entity_table[dk.entity].details().size)
                return not_supported_because(
                    n, "meta.rel",
                    "a base-of trait with a derived class that has no size");
            value = derives_from(dk.entity, bk.entity);
        }
        /* [meta.rel] is_pointer_interconvertible_base_of: "Derived is
           a standard-layout class and Base is Derived or one of its
           base classes" ([basic.compound]/4.3's chain of first
           members), what clang answers: a class with data in two of
           its bases is not standard-layout (not by this rule) */
        if (interconvertible && value) {
            bool layout = false;
            if (!class_property_trait(
                    static_cast<int>(UnaryTraitKind::IsStandardLayout), d,
                    layout))
                return not_supported_because(
                    n, "meta.rel",
                    "a pointer-interconvertible base trait with unknown "
                    "standard-layout property");
            value = layout;
        }
    }
    m = integer_constant(FundamentalType::Bool, value, n.first_token());
    return AnalysisResult::WellFormed;
}

/* the traits; known is false when the analysis cannot tell */
/*
 * [impl.clang] what clang's deprecated GNU traits (__has_trivial_*,
 * __has_nothrow_*) read of a class's special member of one kind, as its
 * CXXRecordDecl's bits say:
 *   exists: the kind is user-declared, or declared implicitly ([class.
 *     default.ctor]/1, [class.copy.ctor]/6 and /8, [class.copy.assign]/2
 *     and /4);
 *   trivial: none user-provided (defaulted or deleted on the first
 *     declaration is not), no virtual function or base, and each base and
 *     member of class type with that member trivial ([class.copy.ctor]/11,
 *     [class.copy.assign]/9, [class.default.ctor]/3: no default member
 *     initializer either);
 *   nothrow: each declared one non-throwing, an implicit one when the
 *     subobjects' are ([except.spec]/8).
 * false (not known) for a constructor template, a defaulted one whose
 * deletion is not followed, and the like.
 */
bool SemanticAnalysis::gnu_special_member(EntityIndex c, GnuMember kind,
                                          GnuMemberFacts &facts,
                                          bool selected_only)
{
    facts = {};
    require_complete(c);
    const Entity &x = entity_table[c];
    if (!x.details().size || x.details().constructor_templates ||
        x.details().constructor_template)
        return false;
    /* the user-declared members of each kind */
    EnumArray<GnuMember, bool> declared = {};
    bool any_constructor = false;
    bool user_provided = false, throwing = false, found = false;
    bool all_deleted = true, defaulted_here = false;
    /* selected_only: as a subobject, assigned by its owner's implicit
       operator through const X& or X&&, which a defaulted one takes over
       any other operator= (X&, const X&&) */
    bool defaulted_assignment =
        (kind == GnuMember::CopyAssignment && x.defaulted_copy_assignment) ||
        (kind == GnuMember::MoveAssignment && x.defaulted_move_assignment);
    auto note = [&](EntityIndex f, GnuMember k) {
        declared[k] = true;
        if (k != kind || (selected_only && defaulted_assignment))
            return;
        found = true;
        if (!declared_deleted(f))
            all_deleted = false;
        if (!declared_defaulted(f) && !declared_deleted(f))
            user_provided = true;
        if (!declared_deleted(f) && !declared_non_throwing(f))
            throwing = true;
    };
    for (EntityIndex f : constructors_of(x)) {
        if (entity_table[f].implicit)
            continue;
        any_constructor = true;
        auto parameters =
            type_table.parameters(entity_table[f].type.unqualified());
        if (parameters.size() == trailing_default_arguments(f)) {
            note(f, GnuMember::DefaultConstructor);
            /* [impl.clang] one with default arguments is no trivial or
               nothrow default constructor (clang's HasNoThrowConstructor
               asks for no parameters) */
            if (!parameters.empty() && kind == GnuMember::DefaultConstructor) {
                user_provided = true;
                throwing = true;
            }
            /* [impl.clang] X(...) = delete: its parameters are not the
               implicit declaration's, so it is never trivial */
            if (type_table[entity_table[f].type.unqualified()].variadic &&
                kind == GnuMember::DefaultConstructor)
                user_provided = true;
        } else if (copy_or_move_constructor(c, f)) {
            if (type_table[parameters[0].unqualified()].kind ==
                Type::Kind::RvalueReference)
                note(f, GnuMember::MoveConstructor);
            else
                note(f, GnuMember::CopyConstructor);
        }
    }
    /* the members declared = default on their first declaration, which
       the class keeps as flags, not entities: user-declared, not
       user-provided */
    auto defaulted = [&](bool flag, GnuMember k) {
        if (!flag)
            return;
        declared[k] = true;
        if (k == kind) {
            found = true;
            all_deleted = false;
            defaulted_here = true;
        }
    };
    defaulted(x.defaulted_default_constructor, GnuMember::DefaultConstructor);
    defaulted(x.defaulted_copy_constructor ||
                  x.defaulted_nonconst_copy_constructor,
              GnuMember::CopyConstructor);
    defaulted(x.defaulted_move_constructor, GnuMember::MoveConstructor);
    defaulted(x.defaulted_copy_assignment, GnuMember::CopyAssignment);
    defaulted(x.defaulted_move_assignment, GnuMember::MoveAssignment);
    if (x.defaulted_default_constructor || x.defaulted_copy_constructor ||
        x.defaulted_nonconst_copy_constructor || x.defaulted_move_constructor)
        any_constructor = true;
    for (EntityIndex overload : overloads_of(entity_table.find(
             c, operator_name(PreprocessingOpOrPunc::Equal)))) {
        if (entity_table[overload].kind != Entity::Kind::Function)
            return false;
        if (entity_table[overload].implicit)
            continue;
        auto parameters =
            type_table.parameters(entity_table[overload].type.unqualified());
        if (parameters.size() != 1)
            continue;
        QualifiedType p = parameters[0];
        const struct Type &pk = type_table[p.unqualified()];
        bool reference = pk.kind == Type::Kind::LvalueReference ||
                         pk.kind == Type::Kind::RvalueReference;
        QualifiedType of = p;
        if (reference)
            of = pk.operand;
        if (of.unqualified() != x.type.unqualified())
            continue;
        if (pk.kind == Type::Kind::RvalueReference)
            note(overload, GnuMember::MoveAssignment);
        else
            note(overload, GnuMember::CopyAssignment);
    }
    bool destructor_declared = x.details().destructor &&
                               !entity_table[x.details().destructor].implicit;
    auto user = [&](GnuMember k) { return declared[k]; };
    switch (kind) {
    case GnuMember::DefaultConstructor:
        facts.exists = found || !any_constructor;
        break;
    case GnuMember::CopyConstructor:
    case GnuMember::CopyAssignment:
        facts.exists = true;
        break;
    case GnuMember::MoveConstructor:
    case GnuMember::MoveAssignment:
        facts.exists =
            found || (!user(GnuMember::CopyConstructor) &&
                      !declares_copy_constructor(c) &&
                      !user(GnuMember::CopyAssignment) &&
                      !user(GnuMember::MoveConstructor) &&
                      !user(GnuMember::MoveAssignment) && !destructor_declared);
        break;
    }
    bool trivial = !user_provided && !x.details().virtual_base_count &&
                   !polymorphic_class(c);
    bool implicit_throws = false, subobject_missing = false;
    /* the subobjects: bases, and members of class type (array elements) */
    auto subobject = [&](QualifiedType t) {
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        const struct Type &k = type_table[t.unqualified()];
        if (k.kind != Type::Kind::ClassType)
            return true;
        GnuMemberFacts inner;
        GnuMember asked = kind;
        /* a member without a move member is moved by its copy one */
        if (!gnu_special_member(k.entity, asked, inner, true))
            return false;
        if (!inner.exists && (kind == GnuMember::MoveConstructor ||
                              kind == GnuMember::MoveAssignment)) {
            asked = GnuMember::CopyAssignment;
            if (kind == GnuMember::MoveConstructor)
                asked = GnuMember::CopyConstructor;
            if (!gnu_special_member(k.entity, asked, inner, true))
                return false;
        }
        /* none to call: the class's own is deleted ([class.default.ctor]/2,
           [class.copy.ctor]/10) */
        if (!inner.exists || inner.deleted)
            subobject_missing = true;
        if (!inner.trivial || !inner.exists)
            trivial = false;
        /* (an X& operator hands the subobject a non-const lvalue) */
        if (kind == GnuMember::CopyAssignment &&
            copy_assignment_needs_non_const(c) &&
            non_const_source_calls_function(k.entity))
            trivial = false;
        if (!inner.nothrow)
            implicit_throws = true;
        return true;
    };
    for (EntityIndex base : bases_of(x))
        if (!subobject(entity_table[base].type))
            return false;
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        if (kind == GnuMember::DefaultConstructor &&
            m.details().default_initializer)
            trivial = false;
        if (!subobject(m.type))
            return false;
    }
    facts.trivial = trivial;
    /* deleted: every declared one; an implicit copy one beside a declared
       move member ([class.copy.ctor]/6, [class.copy.assign]/2); an
       implicit one a subobject cannot do */
    if (defaulted_here)
        facts.deleted = subobject_missing;
    else if (found)
        facts.deleted = all_deleted;
    else if ((kind == GnuMember::CopyConstructor ||
              kind == GnuMember::CopyAssignment) &&
             (user(GnuMember::MoveConstructor) ||
              user(GnuMember::MoveAssignment)))
        facts.deleted = true;
    else
        facts.deleted = subobject_missing;
    if (found && !defaulted_here)
        facts.nothrow = !throwing;
    else if (defaulted_here)
        facts.nothrow = !throwing && !implicit_throws;
    else
        facts.nothrow = !implicit_throws;
    return true;
}

/* a GNU trait of class c from gnu_special_member: __has_trivial_* is
   the member existing (but for copy, which clang does not ask) and
   trivial; __has_nothrow_* trivial so, or existing and non-throwing.
   false when not known */
bool SemanticAnalysis::gnu_member_trait(int which, EntityIndex c, bool &answer)
{
    GnuMember kind = GnuMember::DefaultConstructor;
    bool nothrow = false, needs_existence = true;
    switch (static_cast<UnaryTraitKind>(which)) {
    case UnaryTraitKind::HasTrivialConstructor:
        break;
    case UnaryTraitKind::HasNothrowConstructor:
        nothrow = true;
        break;
    case UnaryTraitKind::HasTrivialCopy:
        kind = GnuMember::CopyConstructor;
        needs_existence = false;
        break;
    case UnaryTraitKind::HasNothrowCopy:
        kind = GnuMember::CopyConstructor;
        nothrow = true;
        break;
    case UnaryTraitKind::HasTrivialAssign:
        kind = GnuMember::CopyAssignment;
        needs_existence = false;
        break;
    case UnaryTraitKind::HasNothrowAssign:
        kind = GnuMember::CopyAssignment;
        nothrow = true;
        break;
    case UnaryTraitKind::HasTrivialMoveConstructor:
        kind = GnuMember::MoveConstructor;
        break;
    case UnaryTraitKind::HasTrivialMoveAssign:
        kind = GnuMember::MoveAssignment;
        break;
    case UnaryTraitKind::HasNothrowMoveAssign:
        kind = GnuMember::MoveAssignment;
        nothrow = true;
        break;
    default:
        return false;
    }
    GnuMemberFacts facts;
    if (!gnu_special_member(c, kind, facts))
        return false;
    bool trivial = facts.trivial && (facts.exists || !needs_existence);
    answer = trivial;
    if (nothrow && !trivial)
        answer = facts.exists && facts.nothrow;
    return true;
}

/* the deprecated copy and assignment traits (__has_trivial_copy,
   __has_trivial_assign, __has_nothrow_copy, __has_nothrow_assign) */
static bool copy_or_assign_trait(int which)
{
    auto w = static_cast<SemanticAnalysis::UnaryTraitKind>(which);
    return w == SemanticAnalysis::UnaryTraitKind::HasTrivialCopy ||
           w == SemanticAnalysis::UnaryTraitKind::HasTrivialAssign ||
           w == SemanticAnalysis::UnaryTraitKind::HasNothrowCopy ||
           w == SemanticAnalysis::UnaryTraitKind::HasNothrowAssign;
}

static bool assign_trait(int which)
{
    auto w = static_cast<SemanticAnalysis::UnaryTraitKind>(which);
    return w == SemanticAnalysis::UnaryTraitKind::HasTrivialAssign ||
           w == SemanticAnalysis::UnaryTraitKind::HasNothrowAssign;
}

/* C++03's POD-struct (its clause 9, paragraph 4) beyond C++11's trivial standard-layout class c: an
   aggregate (C++03's [dcl.init.aggr]/1: no user-declared constructor, no
   private or protected non-static data member, no base class), no member
   of reference type, every member's class (an array's element's) a POD
   too.  False when not known */
bool SemanticAnalysis::pod_before_cxx11(EntityIndex c, bool &answer)
{
    answer = false;
    const Entity &x = entity_table[c];
    for (EntityIndex k : constructors_of(c))
        if (!entity_table[k].implicit)
            return true;
    for (EntityIndex member : members_of(x)) {
        const Entity &m = entity_table[member];
        if (m.base_subobject)
            return true;
        /* an unnamed bit-field is no member ([class.bit]/2) */
        if (m.bit_field && !m.name)
            continue;
        if (m.access != Access::Public)
            return true;
        Type::Kind kind = type_table[m.type.unqualified()].kind;
        if (kind == Type::Kind::LvalueReference)
            return true;
        EntityIndex k = element_class(m.type);
        if (!is_class_entity(k))
            continue;
        bool pod = false;
        if (!class_property_trait(
                static_cast<int>(UnaryTraitKind::IsPod),
                QualifiedType::make(entity_table[k].type.unqualified(),
                                    cv_none),
                pod))
            return false;
        if (!pod)
            return true;
    }
    answer = true;
    return true;
}

bool SemanticAnalysis::class_property_trait(int which, QualifiedType t,
                                            bool &answer)
{
    bool const_qualified = t.cv().has(cv_const);
    t = QualifiedType::make(t.unqualified(), cv_none);
    /* an array of T is as T for what follows ([basic.types]/9) */
    Type::Kind kind = type_table[t.unqualified()].kind;
    bool array = kind == Type::Kind::Array;
    bool unbounded = array && !type_table[t.unqualified()].bound_known;
    while (kind == Type::Kind::Array) {
        t = type_table[t.unqualified()].operand;
        if (t.cv().has(cv_const))
            const_qualified = true;
        t = QualifiedType::make(t.unqualified(), cv_none);
        kind = type_table[t.unqualified()].kind;
    }
    bool is_class = kind == Type::Kind::ClassType;
    EntityIndex c = 0;
    if (is_class) {
        c = type_table[t.unqualified()].entity;
        complete_for_trait(c);
        if (!entity_table[c].details().size)
            return false;
    }
    answer = false;
    switch (static_cast<UnaryTraitKind>(which)) {
    case UnaryTraitKind::IsAbstract:
        answer = !array && is_class && abstract_class(t);
        return true;
    case UnaryTraitKind::IsFinal:
        answer = !array && is_class && entity_table[c].final_;
        return true;
    case UnaryTraitKind::IsStandardLayout: {
        /* [class.prop]/7: a scalar type is a standard-layout type
           ([basic.types]/9) */
        if (!is_class) {
            answer = kind != Type::Kind::Function &&
                     kind != Type::Kind::LvalueReference &&
                     kind != Type::Kind::RvalueReference &&
                     fundamental_of(t) != FundamentalType::Void;
            return true;
        }
        return standard_layout_class(c, answer);
    }
    /* a POD: trivial and standard-layout ([class.prop]); a scalar is */
    case UnaryTraitKind::IsPod: {
        bool trivial = false, layout = false;
        if (is_class &&
            clang_template_default_constructor_of(entity_table[c])) {
            /* [ext:clang_type_traits] __is_pod asks the declaration, where
               a constructor template is no default constructor: without
               X() = default there is none to be trivial (X() = delete,
               which clang counts, is not followed) */
            if (entity_table[c].defaulted_default_constructor) {
                bool known = true, known_default = true;
                trivial = class_trivially_copyable(c, known) &&
                          clang_trivial_special_members(c) &&
                          trivial_default_constructor(c, known_default);
                if (!known || !known_default)
                    return false;
            } else {
                for (EntityIndex k : constructors_of(c))
                    if (declared_deleted(k) &&
                        !type_table[entity_table[k].type.unqualified()]
                             .parameter_count)
                        return false;
            }
        } else if (!class_property_trait(
                       static_cast<int>(UnaryTraitKind::IsTrivial), t,
                       trivial)) {
            return false;
        }
        if (!class_property_trait(
                static_cast<int>(UnaryTraitKind::IsStandardLayout), t, layout))
            return false;
        answer = trivial && layout;
        /* [impl.clang] before C++11 a POD class is C++03's (its clause 9, paragraph 4):
           also an aggregate, with no reference member and its members'
           classes PODs */
        if (answer && is_class &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            return pod_before_cxx11(c, answer);
        return true;
    }
    /* [basic.types]/10 (literal_type), "unknown" is not answered */
    case UnaryTraitKind::IsLiteral: {
        if (kind == Type::Kind::Function)
            return true;
        Constness literal = literal_type(t);
        if (literal == Constness::Unknown)
            return false;
        answer = literal == Constness::Constant;
        return true;
    }
    /* [ext:clang_type_traits] __has_trivial_constructor, _copy, _assign:
       what clang answers for a scalar (true; an assignment of a const
       one, not) and a class (its trivial default constructor, copy
       constructor, copy assignment operator) */
    case UnaryTraitKind::HasTrivialConstructor:
    case UnaryTraitKind::HasTrivialCopy:
    case UnaryTraitKind::HasTrivialAssign: {
        /* [ext:clang_type_traits] void, a function: false; a reference:
           a trivial copy, nothing else; T[] as T */
        if (kind == Type::Kind::Function ||
            fundamental_of(t) == FundamentalType::Void)
            return true;
        if (kind == Type::Kind::LvalueReference ||
            kind == Type::Kind::RvalueReference) {
            answer = static_cast<UnaryTraitKind>(which) ==
                     UnaryTraitKind::HasTrivialCopy;
            return true;
        }
        /* [impl.clang] an array's copy and assignment are answered by
           whether it is a POD type, not by its element's members */
        if (array && copy_or_assign_trait(which)) {
            if (const_qualified && assign_trait(which))
                return true;
            return class_property_trait(static_cast<int>(UnaryTraitKind::IsPod),
                                        t, answer);
        }
        if (!is_class) {
            answer = true;
            if (static_cast<UnaryTraitKind>(which) ==
                    UnaryTraitKind::HasTrivialAssign &&
                const_qualified)
                answer = false;
            return true;
        }
        /* a const class: not copy-assignable (clang) */
        if (const_qualified && assign_trait(which))
            return true;
        /* [impl.clang] a POD class answers true before its members are
           asked */
        bool pod = false;
        if (class_property_trait(static_cast<int>(UnaryTraitKind::IsPod), t,
                                 pod) &&
            pod) {
            answer = true;
            return true;
        }
        if (gnu_member_trait(which, c, answer))
            return true;
        /* a user-provided default constructor beside constructor templates
           (std::pair's constrained pair(), whose defaulted copy and move
           members make the class's triviality unknown below): clang
           answers false by it, as for a class without templates */
        if (static_cast<UnaryTraitKind>(which) ==
                UnaryTraitKind::HasTrivialConstructor &&
            clang_template_default_constructor_of(entity_table[c]) &&
            !entity_table[c].defaulted_default_constructor)
            for (EntityIndex k : constructors_of(c))
                if (!entity_table[k].implicit && !declared_deleted(k) &&
                    !type_table[entity_table[k].type.unqualified()]
                         .parameter_count) {
                    answer = false;
                    return true;
                }
        if (triviality_unknown(c))
            return false;
        /* a declared move constructor or assignment deletes the implicit
           copy, which clang still answers for as it does not the
           standard: not followed (the implicit move constructor deletes
           nothing, [class.copy.ctor]/6) */
        if (static_cast<UnaryTraitKind>(which) !=
                UnaryTraitKind::HasTrivialConstructor &&
            (user_declares_move_constructor(c) || declares_move_assignment(c)))
            return false;
        switch (static_cast<UnaryTraitKind>(which)) {
        case UnaryTraitKind::HasTrivialConstructor: {
            if (clang_template_default_constructor_of(entity_table[c]))
                return false;
            bool known = true;
            answer = trivial_default_constructor(c, known);
            if (!known)
                return false;
            break;
        }
        case UnaryTraitKind::HasTrivialCopy:
            answer = copies_bytes(c);
            break;
        default:
            answer = assigned_bitwise(c);
            break;
        }
        return true;
    }
    /* [ext:clang_type_traits] the deprecated __has_trivial_move_* and
       __has_nothrow_* traits.  A scalar: true (an assignment of a const
       one, not).  A class: what clang answers by its implicit special
       members; one that declares its own copy or move members, or has a
       non-trivial subobject, is not followed (clang's answer there is
       by the declared exception specifications and by overload
       resolution of the copy and move members) */
    case UnaryTraitKind::HasTrivialMoveConstructor:
    case UnaryTraitKind::HasTrivialMoveAssign:
    case UnaryTraitKind::HasNothrowCopy:
    case UnaryTraitKind::HasNothrowAssign:
    case UnaryTraitKind::HasNothrowConstructor:
    case UnaryTraitKind::HasNothrowMoveAssign: {
        auto w = static_cast<UnaryTraitKind>(which);
        /* (as above: __has_nothrow_copy of a reference is true) */
        if (kind == Type::Kind::Function ||
            fundamental_of(t) == FundamentalType::Void)
            return true;
        if (kind == Type::Kind::LvalueReference ||
            kind == Type::Kind::RvalueReference) {
            answer = w == UnaryTraitKind::HasNothrowCopy;
            return true;
        }
        bool assign = w == UnaryTraitKind::HasNothrowAssign;
        /* [impl.clang] an array's copy and assignment are answered by
           whether it is a POD type, not by its element's members */
        if (array && copy_or_assign_trait(which)) {
            if (const_qualified && assign_trait(which))
                return true;
            return class_property_trait(static_cast<int>(UnaryTraitKind::IsPod),
                                        t, answer);
        }
        if (!is_class) {
            answer = !(assign && const_qualified);
            return true;
        }
        /* a const class: not copy-assignable (clang) */
        if (const_qualified && assign_trait(which))
            return true;
        /* [impl.clang] a POD class answers true before its members are
           asked */
        bool pod = false;
        if (class_property_trait(static_cast<int>(UnaryTraitKind::IsPod), t,
                                 pod) &&
            pod) {
            answer = true;
            return true;
        }
        if (gnu_member_trait(which, c, answer))
            return true;
        if (triviality_unknown(c))
            return false;
        const Entity &x = entity_table[c];
        if (declares_move_constructor(c) || declares_move_assignment(c) ||
            declares_copy_constructor(c) || x.details().user_copy_assignments)
            return false;
        bool declared_destructor =
            x.details().destructor &&
            !entity_table[x.details().destructor].implicit;
        switch (w) {
        case UnaryTraitKind::HasTrivialMoveConstructor:
        case UnaryTraitKind::HasTrivialMoveAssign:
        case UnaryTraitKind::HasNothrowMoveAssign:
            /* a user-declared destructor leaves no implicit move */
            if (declared_destructor)
                return false;
            break;
        default:
            break;
        }
        switch (w) {
        case UnaryTraitKind::HasTrivialMoveConstructor:
        case UnaryTraitKind::HasNothrowCopy:
            answer = copies_bytes(c);
            break;
        case UnaryTraitKind::HasNothrowConstructor: {
            if (clang_template_default_constructor_of(x))
                return false;
            bool known = true;
            answer = trivial_default_constructor(c, known);
            if (!known)
                return false;
            break;
        }
        default:
            if (assign && const_qualified) {
                answer = false;
                return true;
            }
            answer = assigned_bitwise(c);
            break;
        }
        /* a non-trivial answer rests on exception specifications */
        return answer;
    }
    case UnaryTraitKind::HasUniqueObjectRepresentations:
        if (kind == Type::Kind::LvalueReference ||
            kind == Type::Kind::RvalueReference) {
            answer = false;
            return true;
        }
        return unique_representation(t, answer);
    /* [ext:clang_type_traits] __is_trivially_relocatable (clang's own
       rule) and __builtin_is_cpp_trivially_relocatable ([class.prop] of
       C++26, P2786): an array is as its element */
    case UnaryTraitKind::IsTriviallyRelocatable:
    case UnaryTraitKind::IsCppTriviallyRelocatable: {
        bool known = true;
        answer = relocatable_type(t,
                                  static_cast<UnaryTraitKind>(which) ==
                                      UnaryTraitKind::IsCppTriviallyRelocatable,
                                  known);
        return known;
    }
    /* clang: not an array or an enumeration; a class as below; else the
       type has unique object representations without being trivially
       copyable */
    case UnaryTraitKind::IsTriviallyEqualityComparable: {
        if (array)
            return true;
        if (is_class)
            return trivially_equality_comparable_class(c, answer);
        /* an enumeration is, unless an operator== of its namespace takes
           it: one whose parameter is the enumeration (or a reference to
           it) makes it not; one that takes only other enumerations cannot
           take it; a template, or one taking a class (a converting
           constructor), is not followed */
        if (kind == Type::Kind::Enumeration) {
            EntityIndex space =
                entity_table[type_table[t.unqualified()].entity].enclosing;
            answer = true;
            for (EntityIndex overload : overloads_of(entity_table.find(
                     space,
                     operator_name(PreprocessingOpOrPunc::EqualEqual)))) {
                if (entity_table[overload].kind != Entity::Kind::Function)
                    return false;
                for (QualifiedType parameter : type_table.parameters(
                         entity_table[overload].type.unqualified())) {
                    QualifiedType p = referenced_type(parameter);
                    if (p.unqualified() == t.unqualified())
                        answer = false;
                    else if (type_table[p.unqualified()].kind !=
                             Type::Kind::Enumeration)
                        return false;
                }
            }
            return true;
        }
        if (kind == Type::Kind::Function ||
            kind == Type::Kind::LvalueReference ||
            kind == Type::Kind::RvalueReference ||
            fundamental_of(t) == FundamentalType::Void) {
            answer = false;
            return true;
        }
        return unique_representation(t, answer);
    }
    case UnaryTraitKind::IsPolymorphic:
        answer = !array && is_class && polymorphic_class(c);
        return true;
    case UnaryTraitKind::IsAggregate:
        /* [ext:clang_type_traits] a GNU or ext vector is one too */
        answer = array || (is_class && is_aggregate(c)) ||
                 kind == Type::Kind::Vector || kind == Type::Kind::ExtVector;
        return true;
    case UnaryTraitKind::IsEmpty:
        answer = !array && is_class && empty_class(c);
        return true;
    case UnaryTraitKind::HasVirtualDestructor:
        answer = !array && is_class && virtual_destructor(c);
        return true;
    case UnaryTraitKind::IsTrivial:
        /* [class.prop]/3: trivially copyable with a trivial default
           constructor; a scalar is trivial ([basic.types]/9) */
        if (!is_class) {
            answer = kind != Type::Kind::Function &&
                     kind != Type::Kind::LvalueReference &&
                     kind != Type::Kind::RvalueReference &&
                     fundamental_of(t) != FundamentalType::Void;
            return true;
        }
        {
            bool known = true;
            bool copyable = class_trivially_copyable(c, known);
            if (!known)
                return false;
            /* [ext:clang_type_traits] __is_trivial: a constructor template
               is no default constructor to be trivial (llvm-project issue
               59206): with X() = default beside it the defaulted one is
               the default constructor, as below (clang: struct A { A() =
               default; template <class I> A(I, I); } is trivial) */
            if (clang_template_default_constructor_of(entity_table[c]) &&
                !entity_table[c].defaulted_default_constructor) {
                return std::ranges::none_of(
                    constructors_of(c), [&](EntityIndex k) {
                        return declared_deleted(k) &&
                               !type_table[entity_table[k].type.unqualified()]
                                    .parameter_count;
                    });
            }
            bool known_default = true;
            answer = copyable && clang_trivial_special_members(c) &&
                     trivial_default_constructor(c, known_default);
            if (!known_default)
                return false;
        }
        return true;
    case UnaryTraitKind::IsTriviallyCopyable:
        if (!is_class) {
            answer = kind != Type::Kind::Function &&
                     kind != Type::Kind::LvalueReference &&
                     kind != Type::Kind::RvalueReference &&
                     fundamental_of(t) != FundamentalType::Void;
            return true;
        }
        {
            bool known = true;
            answer = class_trivially_copyable(c, known);
            if (!known)
                return false;
        }
        return true;
    case UnaryTraitKind::IsTriviallyDestructible:
    case UnaryTraitKind::HasTrivialDestructor:
        if (kind == Type::Kind::Function ||
            fundamental_of(t) == FundamentalType::Void)
            return true;
        /* is_destructible: an array of unknown bound is not */
        if (unbounded && static_cast<UnaryTraitKind>(which) ==
                             UnaryTraitKind::IsTriviallyDestructible)
            return true;
        if (!is_class) {
            answer = true;
            return true;
        }
        {
            bool throws = false;
            /* [ext:clang_type_traits] __has_trivial_destructor: a deleted
               destructor is trivial (clang's hasTrivialDestructor) */
            if (static_cast<UnaryTraitKind>(which) ==
                UnaryTraitKind::HasTrivialDestructor) {
                EntityIndex d = entity_table[c].details().destructor;
                if (d && declared_deleted(d)) {
                    answer = true;
                    OwnedArray<EntityIndex> classes;
                    subobject_classes(c, classes);
                    for (EntityIndex k : classes)
                        if (destroys(k))
                            answer = false;
                } else {
                    answer = !destroys(c);
                }
            } else {
                answer = class_destructible(c, throws) && !destroys(c);
            }
        }
        return true;
    /* [meta.unary.prop] is_destructible: "the expression declval<U&>().~U()
       is well-formed when treated as an unevaluated operand" for U the
       type without its array extents or reference ("T is a reference
       type: true; void, a function, an array of unknown bound: false");
       is_nothrow_destructible: and the destructor does not throw */
    case UnaryTraitKind::IsDestructible:
    case UnaryTraitKind::IsNothrowDestructible:
        if (kind == Type::Kind::Function ||
            fundamental_of(t) == FundamentalType::Void || unbounded)
            return true;
        if (!is_class) {
            answer = true;
            return true;
        }
        {
            bool throws = false;
            answer = class_destructible(c, throws);
            if (static_cast<UnaryTraitKind>(which) ==
                    UnaryTraitKind::IsNothrowDestructible &&
                throws)
                answer = false;
        }
        return true;
    default:
        return false;
    }
}

/* the direct and indirect base classes of c (non-virtual ones: a class
   with a virtual base is no standard-layout class) */
void SemanticAnalysis::base_classes_of(EntityIndex c,
                                       OwnedArray<EntityIndex> &out) const
{
    const Entity &x = entity_table[c];
    for (EntityIndex base_index : bases_of(x)) {
        EntityIndex b =
            type_table[entity_table[base_index].type.unqualified()].entity;
        out.append(b);
        base_classes_of(b, out);
    }
}

/* [class.prop]/3: the class that declares c's (possibly inherited)
   first non-static data member, 0 if none; false when two classes of the
   hierarchy declare some (not standard-layout) */
bool SemanticAnalysis::first_data_class(EntityIndex c, EntityIndex &owner) const
{
    owner = 0;
    OwnedArray<EntityIndex> all;
    all.append(c);
    base_classes_of(c, all);
    uint32_t declaring = 0;
    for (EntityIndex k : all) {
        const Entity &x = entity_table[k];
        bool has = false;
        for (EntityIndex member_index : members_of(x)) {
            const Entity &m = entity_table[member_index];
            if (m.kind == Entity::Kind::Variable && m.nonstatic_member &&
                !m.base_subobject)
                has = true;
        }
        if (has) {
            owner = k;
            declaring++;
        }
    }
    return declaring <= 1;
}

/* [class.prop]/3's M(X) for the standard-layout rule: the types of the
   first non-static data member of X (and of a member of zero size), and
   of those, recursively (an
   array's element type is included); a union's, of every member */
void SemanticAnalysis::layout_member_types(EntityIndex c,
                                           OwnedArray<TypeIndex> &out)
{
    auto add = [&](auto &&self, QualifiedType t) -> void {
        t = QualifiedType::make(t.unqualified(), cv_none);
        while (type_table[t.unqualified()].kind == Type::Kind::Array) {
            t = type_table[t.unqualified()].operand;
            t = QualifiedType::make(t.unqualified(), cv_none);
        }
        out.append(t.unqualified());
        if (type_table[t.unqualified()].kind == Type::Kind::ClassType)
            layout_member_types(type_table[t.unqualified()].entity, out);
        (void)self;
    };
    const Entity &x = entity_table[c];
    if (x.union_) {
        for (EntityIndex member_index : members_of(x)) {
            const Entity &m = entity_table[member_index];
            if (m.kind == Entity::Kind::Variable && m.nonstatic_member &&
                !m.base_subobject)
                add(add, m.type);
        }
        return;
    }
    EntityIndex owner = 0;
    first_data_class(c, owner);
    if (!owner)
        return;
    /* [class.bit]/2: "An unnamed bit-field is not a member": the first
       member is the first named one.  [intro.object]/8: a member of zero
       size ([[no_unique_address]] of an empty class) may be at offset zero
       wherever it is declared, and is in M(X) too (clang's IsZeroSize) */
    const Entity &o = entity_table[owner];
    bool first = true;
    for (EntityIndex member_index : members_of(o)) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject || (m.bit_field && !m.name))
            continue;
        const Type &mt = type_table[m.type.unqualified()];
        bool zero_size = m.no_unique_address &&
                         mt.kind == Type::Kind::ClassType &&
                         empty_class(mt.entity);
        if (first || zero_size)
            add(add, m.type);
        first = false;
    }
}

/* [class.prop]/3: a standard-layout class has no virtual functions or
   virtual bases, no non-static data member of reference or
   non-standard-layout type, the same access control for all its
   non-static data members, no non-standard-layout base class, all its
   non-static data members (and its bases') first declared in one class,
   and no base class of a type in M(S).  false: not analysed */
bool SemanticAnalysis::standard_layout_class(EntityIndex c, bool &answer)
{
    const Entity &x = entity_table[c];
    answer = false;
    if (x.details().dynamic || x.details().virtual_base_count)
        return true;
    Optional<Access> first_access;
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        Type::Kind mk = type_table[m.type.unqualified()].kind;
        if (mk == Type::Kind::LvalueReference ||
            mk == Type::Kind::RvalueReference)
            return true;
        if (!first_access)
            first_access = m.access;
        else if (m.access != first_access.value())
            return true;
        bool sub = false;
        if (!class_property_trait(
                static_cast<int>(UnaryTraitKind::IsStandardLayout), m.type,
                sub))
            return false;
        if (!sub)
            return true;
    }
    for (EntityIndex base_index : bases_of(x)) {
        const Entity &b = entity_table[base_index];
        bool sub = false;
        if (!class_property_trait(
                static_cast<int>(UnaryTraitKind::IsStandardLayout), b.type,
                sub))
            return false;
        if (!sub)
            return true;
    }
    if (x.details().base_count) {
        EntityIndex owner = 0;
        if (!first_data_class(c, owner))
            return true;
        /* two base class subobjects of one type cannot have different
           addresses */
        OwnedArray<EntityIndex> every;
        base_classes_of(c, every);
        for (size_t i = 0; i < every.size(); i++)
            for (size_t j = i + 1; j < every.size(); j++)
                if (every[i] == every[j])
                    return true;
        /* a base's access also counts: all data members of the hierarchy
           have one access control ([class.prop]/3.2) */
        OwnedArray<TypeIndex> forbidden;
        layout_member_types(c, forbidden);
        OwnedArray<EntityIndex> classes;
        base_classes_of(c, classes);
        for (EntityIndex k : classes)
            for (TypeIndex f : forbidden)
                if (entity_table[k].type.unqualified() == f)
                    return true;
        for (EntityIndex k : classes) {
            const Entity &kx = entity_table[k];
            for (EntityIndex member : members_of(kx)) {
                const Entity &m = entity_table[member];
                if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
                    m.base_subobject)
                    continue;
                if (!first_access)
                    first_access = m.access;
                else if (m.access != first_access.value())
                    return true;
            }
        }
    }
    answer = true;
    return true;
}

/*
 * [meta.unary.prop] has_unique_object_representations: "T is trivially
 * copyable, and any two objects of type T with the same value have the same
 * object representation" ([basic.types]/9 for the value): an integer,
 * pointer or enumeration type has; a floating-point one has not; an array of
 * such; a class, when it is trivially copyable, is no dynamic class, and its
 * bases and members all have, with no padding between or after them (their
 * bytes cover the class's size); a union, when each member has and fills
 * it; a bit-field counts its width.  false: not analysed (an array of
 * unknown bound).
 */
/*
 * clang's rule for a class: defaulted_equality_subobjects, and unique
 * object representations of the whole (a base's tail padding may be
 * filled by what follows it).  Not followed: a class that is not
 * trivially copyable and passes the first.
 */
/* [impl.clang] HasNonDeletedDefaultedEqualityComparison: the operator==
   that declval<const C&>() == declval<const C&>() selects, as an
   unevaluated operand; known false: ill-formed, or none chosen */
bool SemanticAnalysis::selected_equality(EntityIndex c, EntityIndex &f)
{
    f = EntityIndex();
    QualifiedType self =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                entity_table[c].type.unqualified(), cv_const)),
                            cv_none);
    ExpressionMeaning left = declval_meaning(self);
    ExpressionMeaning right = declval_meaning(self);
    TokenIndex at = entity_table.declaration(entity_table[c].first_declaration)
                        .node.first_token();
    left.node = expression_node(SemanticNode::Kind::Constant, left, at);
    right.node = expression_node(SemanticNode::Kind::Constant, right, at);
    ExpressionMeaning result;
    bool handled = false;
    SubstitutionMark mark = mark_substitution();
    size_t unsupported_before = unsupported.size();
    /* (as clang: operator== looked up from the translation unit, the
       class's own namespaces through argument-dependent lookup) */
    EntityIndex outer_scope = current_scope;
    current_scope = EntityIndex();
    substituting++;
    unevaluated++;
    AnalysisResult r = binary_operator_function(
        entity_table.declaration(entity_table[c].first_declaration).node, at,
        PreprocessingOpOrPunc::EqualEqual, SyntaxElement{}, left,
        SyntaxElement{}, right, handled, result);
    unevaluated--;
    substituting--;
    current_scope = outer_scope;
    if (r == AnalysisResult::IllFormed)
        return undo_substitution(mark);
    if (r != AnalysisResult::WellFormed || !handled) {
        unsupported.resize(unsupported_before);
        return r == AnalysisResult::WellFormed;
    }
    SemanticIndex k = result.node;
    for (int depth = 0; k && depth < 8; depth++) {
        const SemanticNode s = semantics[k];
        if (s.kind == SemanticNode::Kind::Entity) {
            f = s.entity_a();
            return true;
        }
        if (s.kind == SemanticNode::Kind::Call ||
            s.kind == SemanticNode::Kind::Conversion ||
            s.kind == SemanticNode::Kind::Address ||
            s.kind == SemanticNode::Kind::Indirection)
            k = s.children()[0];
        else
            break;
    }
    return false;
}

bool SemanticAnalysis::trivially_equality_comparable_class(EntityIndex c,
                                                           bool &answer)
{
    answer = false;
    bool compares = false;
    if (!defaulted_equality_subobjects(c, compares))
        return false;
    if (!compares)
        return true;
    /* [impl.clang] then hasUniqueObjectRepresentations, without asking
       for a trivially copyable class (CheckIfTriviallyCopyable false) */
    return unique_representation(entity_table[c].type, answer, false);
}

/* [impl.clang] HasNonDeletedDefaultedEqualityComparison: no union; a
   lambda without captures; the operator== that const C& == const C&
   selects is defaulted, takes C (by value only if C is trivially
   copyable); each base passes, and each member (array element) is no
   reference, an enumeration that is trivially equality comparable, or a
   class that passes.  false: not analysed */
bool SemanticAnalysis::defaulted_equality_subobjects(EntityIndex c,
                                                     bool &answer)
{
    answer = false;
    require_complete(c);
    const Entity &x = entity_table[c];
    if (!x.details().size)
        return false;
    if (x.union_)
        return true;
    if (x.details().lambda) {
        answer = empty_class(c);
        return true;
    }
    EntityIndex chosen;
    if (!selected_equality(c, chosen))
        return false;
    if (!chosen || entity_table[chosen].kind != Entity::Kind::Function ||
        declared_deleted(chosen))
        return true;
    bool defaulted = false;
    for (uint32_t d = entity_table[chosen].first_declaration; d;
         d = entity_table.declaration(d).next) {
        auto definition =
            entity_table.declaration(d).node.function_definition();
        if (definition && definition.function_body().defaulted())
            defaulted = true;
    }
    if (!defaulted)
        return true;
    auto parameters =
        type_table.parameters(entity_table[chosen].type.unqualified());
    if (parameters.empty())
        return false;
    QualifiedType p = parameters[parameters.size() - 1];
    const struct Type &pk = type_table[p.unqualified()];
    bool reference = pk.kind == Type::Kind::LvalueReference ||
                     pk.kind == Type::Kind::RvalueReference;
    if (referenced_type(p).unqualified() != x.type.unqualified())
        return true;
    if (!reference) {
        bool known = true;
        bool copyable = class_trivially_copyable(c, known);
        if (!known)
            return false;
        if (!copyable)
            return true;
    }
    OwnedArray<QualifiedType> subobjects;
    for (EntityIndex base : bases_of(x))
        subobjects.append(entity_table[base].type);
    for (EntityIndex member : members_of(x)) {
        const Entity &m = entity_table[member];
        if (m.kind == Entity::Kind::Variable && m.nonstatic_member &&
            !m.base_subobject)
            subobjects.append(m.type);
    }
    for (QualifiedType t : subobjects) {
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        const struct Type record = type_table[t.unqualified()];
        if (record.kind == Type::Kind::LvalueReference ||
            record.kind == Type::Kind::RvalueReference)
            return true;
        if (record.kind == Type::Kind::Enumeration) {
            bool enumeration = false;
            if (!class_property_trait(
                    static_cast<int>(
                        UnaryTraitKind::IsTriviallyEqualityComparable),
                    t, enumeration))
                return false;
            if (!enumeration)
                return true;
        }
        /* [impl.clang] a captureless lambda's closure as a member
           compares as nothing (isCapturelessLambda): no data member */
        if (record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].details().lambda) {
            const Entity &closure = entity_table[record.entity];
            bool captures = false;
            for (EntityIndex member_index : members_of(closure)) {
                const Entity &m = entity_table[member_index];
                if (m.kind == Entity::Kind::Variable && m.nonstatic_member)
                    captures = true;
            }
            if (!captures)
                continue;
        }
        if (record.kind == Type::Kind::ClassType) {
            bool member = false;
            if (!defaulted_equality_subobjects(record.entity, member))
                return false;
            if (!member)
                return true;
        }
    }
    answer = true;
    return true;
}

bool SemanticAnalysis::unique_representation(QualifiedType t, bool &answer,
                                             bool check_copyable)
{
    t = QualifiedType::make(t.unqualified(), cv_none);
    while (type_table[t.unqualified()].kind == Type::Kind::Array) {
        if (!type_table[t.unqualified()].bound_known)
            return false;
        t = type_table[t.unqualified()].operand;
        t = QualifiedType::make(t.unqualified(), cv_none);
    }
    const struct Type &record = type_table[t.unqualified()];
    answer = false;
    switch (record.kind) {
    case Type::Kind::Enumeration:
    case Type::Kind::Pointer:
    case Type::Kind::PointerToMember:
        answer = true;
        return true;
    /* [ext:clang_type_traits] an atomic, complex or vector type has not
       (clang++) */
    case Type::Kind::Atomic:
    case Type::Kind::Complex:
    case Type::Kind::Vector:
    case Type::Kind::Matrix:
    case Type::Kind::ExtVector:
        return true;
    case Type::Kind::Fundamental:
        if (is_integral(t)) {
            answer = true;
            return true;
        }
        /* a floating-point type has two representations of a zero */
        if (is_floating(t))
            return true;
        /* void and std::nullptr_t: no object representation of a value
           ([ext:clang_type_traits]) */
        return fundamental_of(t) == FundamentalType::Void ||
               fundamental_of(t) == FundamentalType::StdNullptrT;
    case Type::Kind::BitInt:
        /* [ext:clang_type_traits] _BitInt(N): unique when its bits fill
           its bytes, as clang's isUniqueObjRep: N == 8 * the size */
        if (!record.bound)
            return false;
        answer = record.bound == 8 * bit_int_layout(record.bound, false);
        return true;
    case Type::Kind::Function:
        /* no object of the type */
        return true;
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        /* a reference member is as a pointer ("References are still
           unique", clang's test); the trait of a reference type is false,
           where the trait's case answers it */
        answer = true;
        return true;
    case Type::Kind::ClassType:
        break;
    default:
        return false;
    }
    bool unique = false;
    uint64_t extent = 0;
    if (!unique_class_extent(record.entity, unique, extent, check_copyable))
        return false;
    answer = unique && extent == 8 * entity_table[record.entity].details().size;
    return true;
}

/*
 * clang's structHasUniqueObjectRepresentations: whether the class's bases
 * and members all have unique representations and cover its bytes from
 * the first with no gap; `extent` is the bits they cover (a base's or a
 * [[no_unique_address]] member's tail padding is left to what follows it,
 * the caller compares the whole).  false: not analysed.
 */
bool SemanticAnalysis::unique_class_extent(EntityIndex c, bool &unique,
                                           uint64_t &extent,
                                           bool check_copyable)
{
    unique = false;
    extent = 0;
    require_complete(c);
    const Entity &x = entity_table[c];
    if (!x.details().size)
        return false;
    /* (check_copyable false: as clang's __is_trivially_equality_comparable
       asks, CheckIfTriviallyCopyable) */
    bool copyable = true;
    if (check_copyable) {
        bool known = true;
        copyable = class_trivially_copyable(c, known);
        if (!known)
            return false;
    }
    if (!copyable || x.details().dynamic || x.details().virtual_base_count)
        return true;
    struct Piece {
        uint64_t offset, size;
    };
    OwnedArray<Piece> pieces;
    bool pieces_in_union = false;
    for (EntityIndex base_index : bases_of(x)) {
        const Entity &b = entity_table[base_index];
        EntityIndex bc = type_table[b.type.unqualified()].entity;
        /* an empty base has no bytes of its own */
        if (empty_class(bc))
            continue;
        bool sub = false;
        uint64_t covered = 0;
        if (!unique_class_extent(bc, sub, covered, check_copyable))
            return false;
        /* clang: a base without unique representations has the class
           without */
        if (!sub)
            return true;
        pieces.append(Piece{.offset = 8 * b.details().offset, .size = covered});
    }
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        /* an unnamed bit-field is padding */
        if (m.bit_field && !m.name)
            continue;
        /* an empty [[no_unique_address]] member has no bytes */
        if (m.no_unique_address &&
            type_table[m.type.unqualified()].kind == Type::Kind::ClassType &&
            empty_class(type_table[m.type.unqualified()].entity))
            continue;
        bool sub = false;
        uint64_t covered = 0;
        bool overlapping =
            m.no_unique_address &&
            type_table[m.type.unqualified()].kind == Type::Kind::ClassType;
        if (overlapping) {
            if (!unique_class_extent(type_table[m.type.unqualified()].entity,
                                     sub, covered, check_copyable))
                return false;
        } else if (!unique_representation(m.type, sub, check_copyable))
            return false;
        if (!sub)
            return true;
        uint64_t size = 8 * size_of_type(m.type);
        /* a [[no_unique_address]] class leaves its tail padding to the
           next member */
        if (overlapping)
            size = covered;
        /* [ext:clang_type_traits] a bit-field's bits are its width, a
           union's the whole class (as clang++ answers) */
        if (m.bit_field) {
            size = m.details().bit_width;
            /* (a bit-field wider than its type has padding bits) */
            if (size > 8 * size_of_type(m.type))
                return true;
        }
        /* a reference member's bytes are a pointer's */
        if (type_table[m.type.unqualified()].kind ==
                Type::Kind::LvalueReference ||
            type_table[m.type.unqualified()].kind ==
                Type::Kind::RvalueReference)
            size = 8 * size_of_type(QualifiedType::make(
                           type_table.pointer_to(m.type), cv_none));
        if (!size)
            continue;
        if (x.union_) {
            if (!m.bit_field && size != 8 * x.details().size)
                return true;
            pieces_in_union = true;
            continue;
        }
        if (m.bit_field)
            pieces.append(
                Piece{.offset = m.details().bit_offset, .size = size});
        else
            pieces.append(
                Piece{.offset = 8 * m.details().offset, .size = size});
    }
    if (x.union_) {
        unique = pieces_in_union;
        extent = 8 * x.details().size;
        return true;
    }
    uint64_t end = 0;
    uint32_t taken = 0;
    for (;;) {
        /* the piece that starts at the end of those taken */
        bool found = false;
        for (const Piece &p : pieces)
            if (p.offset == end && p.size) {
                end += p.size;
                taken++;
                found = true;
                break;
            }
        if (!found)
            break;
    }
    /* a piece left over starts after a gap */
    unique = taken == pieces.size();
    extent = end;
    return true;
}

/* the non-static data members of the class of standard-layout class c's
   hierarchy that declares them (none for one that declares none) */
void SemanticAnalysis::member_declaring_fields(
    EntityIndex c, OwnedArray<EntityIndex> &out) const
{
    const Entity &x = entity_table[c];
    for (EntityIndex member : members_of(x)) {
        const Entity &m = entity_table[member];
        if (m.kind == Entity::Kind::Variable && m.nonstatic_member &&
            !m.base_subobject)
            out.append(member);
    }
    if (!out.empty())
        return;
    for (uint32_t i = 0; i < x.details().base_count && out.empty(); i++) {
        const struct Type &b =
            type_table[entity_table[class_bases[x.details().first_base + i]]
                           .type.unqualified()];
        if (b.kind == Type::Kind::ClassType)
            member_declaring_fields(b.entity, out);
    }
}

/*
 * [basic.types]/11 and [class.mem]/26: whether a and b are
 * layout-compatible types, cv-qualification ignored: the same type; two
 * enumerations with the same underlying type; two arrays of
 * layout-compatible elements and the same bound; two standard-layout
 * non-union classes, without base classes, whose members are in order
 * layout-compatible, with the same bit-field widths, offsets and no
 * [[no_unique_address]] (clang, CWG 2759); two unions whose members match
 * in some order; the members of the class of each hierarchy that declares
 * them.  known is false for
 * what is not followed: an incomplete class, a virtual base.
 */
bool SemanticAnalysis::layout_compatible(QualifiedType a, QualifiedType b,
                                         bool &known)
{
    a = QualifiedType::make(a.unqualified(), cv_none);
    b = QualifiedType::make(b.unqualified(), cv_none);
    if (a == b) {
        const struct Type &k = type_table[a.unqualified()];
        if (k.kind == Type::Kind::ClassType) {
            require_complete(k.entity);
            if (!entity_table[k.entity].details().size)
                known = false;
        }
        return true;
    }
    const struct Type &x = type_table[a.unqualified()];
    const struct Type &y = type_table[b.unqualified()];
    if (x.kind == Type::Kind::Array && y.kind == Type::Kind::Array) {
        if (x.bound_known != y.bound_known)
            return false;
        if (x.bound_known && x.bound != y.bound)
            return false;
        return layout_compatible(x.operand, y.operand, known);
    }
    if (x.kind == Type::Kind::Enumeration &&
        y.kind == Type::Kind::Enumeration) {
        require_complete(x.entity);
        require_complete(y.entity);
        return as_enumeration(x.entity)->underlying() ==
               as_enumeration(y.entity)->underlying();
    }
    if (x.kind != Type::Kind::ClassType || y.kind != Type::Kind::ClassType)
        return false;
    EntityIndex c = x.entity, d = y.entity;
    require_complete(c);
    require_complete(d);
    const Entity &p = entity_table[c];
    const Entity &q = entity_table[d];
    if (!p.details().size || !q.details().size) {
        known = false;
        return false;
    }
    if (p.union_ != q.union_)
        return false;
    bool layout_p = false, layout_q = false;
    if (!standard_layout_class(c, layout_p) ||
        !standard_layout_class(d, layout_q)) {
        known = false;
        return false;
    }
    if (!layout_p || !layout_q)
        return false;
    if (p.details().virtual_base_count || q.details().virtual_base_count) {
        known = false;
        return false;
    }
    /* [class.prop]/3: a standard-layout class declares all its non-static
       data members in one class of its hierarchy: those are compared
       (clang: an empty base, or members a base declares, as the class's
       own) */
    OwnedArray<EntityIndex> first, second;
    member_declaring_fields(c, first);
    member_declaring_fields(d, second);
    if (first.size() != second.size())
        return false;
    /* [class.mem]/26 for unions: each member matched with a distinct
       layout-compatible one of the other, in any order (clang's
       isLayoutCompatibleUnion: the members' alignment is not compared) */
    if (p.union_) {
        OwnedArray<bool> taken;
        for (uint32_t j = 0; j < second.size(); j++)
            taken.append(false);
        for (auto i : first) {
            const Entity &m = entity_table[i];
            bool matched = false;
            for (uint32_t j = 0; j < second.size() && !matched; j++) {
                const Entity &n = entity_table[second[j]];
                if (taken[j] || m.bit_field != n.bit_field ||
                    m.details().bit_width != n.details().bit_width ||
                    m.no_unique_address || n.no_unique_address)
                    continue;
                if (layout_compatible(m.type, n.type, known)) {
                    taken[j] = true;
                    matched = true;
                }
            }
            if (!matched)
                return false;
        }
        return true;
    }
    for (uint32_t i = 0; i < first.size(); i++) {
        const Entity &m = entity_table[first[i]];
        const Entity &n = entity_table[second[i]];
        /* clang: a [[no_unique_address]] member makes two distinct
           classes not layout-compatible (CWG 2759); a member with another
           alignment or offset is not the same layout */
        if (m.bit_field != n.bit_field ||
            m.details().bit_width != n.details().bit_width ||
            m.no_unique_address || n.no_unique_address ||
            m.details().offset != n.details().offset)
            return false;
        if (!layout_compatible(m.type, n.type, known))
            return false;
    }
    return true;
}

/* ( type-id , type-id ): __is_layout_compatible(T, U), [meta.rel] */
AnalysisResult
SemanticAnalysis::clang_layout_compatible_trait(SyntaxRef n,
                                                ExpressionMeaning &m)
{
    VTRY_VALUE(t, trait_type_id(first_element(n.elements(2))));
    VTRY_VALUE(u, trait_type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(t) || depends_on_template_parameter(u))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__is_layout_compatible of a dependent type");
    /* [impl.clang] "variable length arrays are not supported in
       '__is_layout_compatible'" */
    if (variable_length_array(t) || variable_length_array(u))
        return ill_formed(n,
                          "variable length arrays are not supported in "
                          "__is_layout_compatible",
                          "ext.clang");
    bool known = true;
    bool answer = layout_compatible(t, u, known);
    if (!known)
        return not_supported_because(n, "meta.rel",
                                     "__is_layout_compatible of types whose "
                                     "layout compatibility is unknown");
    m = integer_constant(FundamentalType::Bool, answer, n.first_token());
    return AnalysisResult::WellFormed;
}

/*
 * Whether t is trivially relocatable.  cpp26 is clang's
 * __builtin_is_cpp_trivially_relocatable (P2786: a const field, a
 * defaulted move, a union with a member that is not are not; a polymorphic
 * class may be), else __is_trivially_relocatable (clang's own: the
 * classic rule).  A scalar is; a reference, void and a function are not; an
 * array is as its element; a class is not with a virtual base, a
 * user-provided destructor, copy or move constructor, or a base or member
 * that is not.  known is false for what clang answers by rules this does
 * not follow (a defaulted or deleted special member beside others, a
 * union, a user-provided copy assignment).
 */
/* [impl.clang] whether the attributes at a class-head name trivial_abi:
   __attribute__((trivial_abi)), or [[clang::trivial_abi]] (also _Clang::
   and using clang:), either name with __ around it */
bool SemanticAnalysis::names_trivial_abi(SyntaxElement attributes) const
{
    if (attributes.is_token())
        return false;
    if (attributes.is(SyntaxKind::AttributeSpecifierSeq)) {
        for (auto child : attributes.elements())
            if (names_trivial_abi(child))
                return true;
        return false;
    }
    bool gnu = attributes.is(SyntaxKind::GnuAttributeSpecifier);
    if (!gnu && !attributes.is(SyntaxKind::AttributeSpecifier))
        return false;
    bool clang_namespace = false;
    for (TokenIndex t = attributes.first_token(); t < attributes.end_token();
         t++) {
        OwnedBuffer text;
        tokens.spelling(t, text.get());
        const char *s = text.data();
        size_t n = text.size();
        if (n > 4 && !memcmp(s, "__", 2) && !memcmp(s + n - 2, "__", 2)) {
            s += 2;
            n -= 4;
        }
        if ((n == 5 && !memcmp(s, "clang", 5)) ||
            (n == 6 && !memcmp(s, "_Clang", 6)))
            clang_namespace = true;
        if (n == 11 && !memcmp(s, "trivial_abi", 11) &&
            (gnu || clang_namespace))
            return true;
    }
    return false;
}

bool SemanticAnalysis::class_head_has_trivial_abi(SyntaxRef head) const
{
    for (auto child : head.elements(1))
        if (names_trivial_abi(child))
            return true;
    return false;
}

/* a class whose move constructor is declared deleted: selected for an
   rvalue, so a class holding one cannot be moved */
bool SemanticAnalysis::move_constructor_declared_deleted(EntityIndex c) const
{
    for (EntityIndex k : constructors_of(c)) {
        if (!entity_table[k].deleted || !copy_or_move_constructor(c, k))
            continue;
        QualifiedType p =
            type_table.parameters(entity_table[k].type.unqualified())[0];
        if (type_table[p.unqualified()].kind == Type::Kind::RvalueReference)
            return true;
    }
    return false;
}

/*
 * [impl.clang] Whether class c has a copy or move constructor that is not
 * deleted, implicit ones (no entity when trivial) included.
 */
bool SemanticAnalysis::copy_or_move_available(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    bool declared = false;
    for (EntityIndex k : constructors_of(x)) {
        if (entity_table[k].implicit || !copy_or_move_constructor(c, k))
            continue;
        declared = true;
        if (!entity_table[k].deleted)
            return true;
    }
    if (x.defaulted_copy_constructor || x.defaulted_move_constructor)
        return true;
    if (declared)
        return false;
    if (!x.implicit_copy_deleted && !copy_constructor_deleted_by_move(c))
        return true;
    /* [class.copy.ctor]/8: the implicit move constructor */
    if (x.defaulted_move_assignment || x.defaulted_copy_assignment ||
        x.details().user_copy_assignments ||
        (x.details().destructor &&
         !entity_table[x.details().destructor].implicit))
        return false;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!copy_or_move_available(k) || move_constructor_declared_deleted(k))
            return false;
    return true;
}

/*
 * [impl.clang] Whether each copy constructor, move constructor and
 * destructor of class c that is not deleted is "trivial for the purposes
 * of calls": not user-provided, no virtual function or base, and the same
 * of each subobject's class, where one that trivial_abi applies to counts
 * whatever it declares.
 */
bool SemanticAnalysis::trivial_for_calls(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.details().dynamic)
        return false;
    for (EntityIndex k : constructors_of(x))
        if (!entity_table[k].implicit && !entity_table[k].deleted &&
            copy_or_move_constructor(c, k))
            return false;
    EntityIndex destructor = x.details().destructor;
    if (destructor && !entity_table[destructor].implicit &&
        !entity_table[destructor].deleted)
        return false;
    /* [impl.clang] a template's specialization that trivial_abi was
       dropped from for its base or member: what it declares implicitly
       still counts as trivial */
    if (x.trivial_abi_attribute && x.instantiation)
        return true;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!entity_table[k].trivial_abi && !trivial_for_calls(k))
            return false;
    return true;
}

/*
 * [expr.call]/12, [impl.clang]: an object of class type passed for an
 * ellipsis is conditionally-supported; clang passes one whose copy and move
 * constructors and destructor are trivial for the purposes of calls and
 * none deleted (and rejects the call otherwise: "call to deleted
 * constructor", "cannot pass object of non-trivial type").
 */
bool SemanticAnalysis::passable_through_ellipsis(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (!trivial_for_calls(c) || destructor_deleted(c))
        return false;
    /* (a defaulted copy or move constructor of a trivial class is no entity:
       the access it was written with is kept in the class) */
    if (x.details().defaulted_constructor_access != Access::Public ||
        x.defaulted_nonconst_copy_constructor)
        return false;
    for (EntityIndex k : constructors_of(x))
        /* (a private or protected one is accessed from the call's context,
           which is not decided here: not passed) */
        if ((entity_table[k].deleted ||
             entity_table[k].access != Access::Public) &&
            copy_or_move_constructor(c, k))
            return false;
    return true;
}

/* [impl.clang] such a specialization whose subobjects alone would not let
   it be passed as trivial: clang passes it by its members' conventions
   (in memory on x86-64), which code generation does not */
bool SemanticAnalysis::passes_by_dropped_trivial_abi(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    if (x.trivial_abi_attribute && x.instantiation && !x.trivial_abi &&
        passes_in_registers(c))
        for (EntityIndex k : classes)
            if (!passes_in_registers(k))
                return true;
    for (EntityIndex k : classes)
        if (passes_by_dropped_trivial_abi(k))
            return true;
    return false;
}

/* [abi:definitions]: "non-trivial for the purposes of calls" is a
   non-trivial copy constructor, move constructor or destructor, or all
   copy and move constructors deleted; [impl.clang] trivial_abi overrides
   it */
bool SemanticAnalysis::passes_in_registers(EntityIndex c) const
{
    if (entity_table[c].trivial_abi)
        return true;
    return trivial_for_calls(c) && copy_or_move_available(c);
}

/* [impl.clang] a parameter passed as a trivial one whose class has a
   destructor: the function called destroys it, not the caller */
bool SemanticAnalysis::destroyed_by_callee(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    return r.kind == Type::Kind::ClassType &&
           entity_table[r.entity].kind == Entity::Kind::ClassType &&
           destroys(r.entity) && passes_in_registers(r.entity);
}

/* the automatic variable a return statement's operand copies (a copy
   constructor's call on it, as [class.copy.elision]/1.1 allows to omit),
   0 if it is not one */
EntityIndex SemanticAnalysis::returned_variable(SemanticIndex operand) const
{
    if (!operand)
        return {};
    const SemanticNode &n = semantics[operand];
    SemanticIndex argument = {};
    if (n.kind == SemanticNode::Kind::Conversion &&
        n.conversion() == ConversionKind::LvalueToRvalue)
        /* a class trivially copyable but non-trivial for the purposes of
           calls (a non-trivial destructor): its copy is the bytes, still
           elided as clang does */
        argument = n.as<SemanticNode::Kind::Conversion>().operand();
    else if (n.kind != SemanticNode::Kind::Construct ||
             n.as<SemanticNode::Kind::Construct>().object() ||
             n.as<SemanticNode::Kind::Construct>().arguments_count() != 1)
        return {};
    else
        argument = semantics.nodes(
            n.as<SemanticNode::Kind::Construct>().arguments_first())[0];
    if (semantics[argument].kind == SemanticNode::Kind::BindReference)
        argument = semantics[argument]
                       .as<SemanticNode::Kind::BindReference>()
                       .operand();
    const SemanticNode &named = semantics[argument];
    if (named.kind != SemanticNode::Kind::Entity)
        return {};
    const Entity &x = entity_table[named.entity_a()];
    if (x.kind != Entity::Kind::Variable || !x.automatic ||
        x.type.unqualified() != n.type.unqualified() || x.type.cv() ||
        entity_table[x.enclosing].parameter_scope)
        return {};
    return named.entity_a();
}

/* [class.copy.elision]/1.1 as clang applies it: every return statement
   names the same variable */
void SemanticAnalysis::find_named_return(SemanticIndex statement,
                                         EntityIndex &found, bool &mixed) const
{
    if (!statement || !semantics.contains(statement))
        return;
    const SemanticNode &n = semantics[statement];
    if (n.kind < SemanticNode::Kind::Block ||
        n.kind > SemanticNode::Kind::NullStatement)
        return;
    if (n.kind == SemanticNode::Kind::ReturnStatement) {
        EntityIndex e = returned_variable(
            n.as<SemanticNode::Kind::ReturnStatement>().operand());
        if (!e || (found && found != e))
            mixed = true;
        found = e;
        return;
    }
    if (n.kind == SemanticNode::Kind::Block ||
        n.kind == SemanticNode::Kind::Declarations) {
        uint32_t first = 0, count = 0;
        if (n.kind == SemanticNode::Kind::Block) {
            auto block = n.as<SemanticNode::Kind::Block>();
            first = block.statements_first();
            count = block.statements_count();
        } else {
            auto list = n.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = semantics.nodes(first);
        for (uint32_t i = 0; i < count; i++)
            find_named_return(items[i], found, mixed);
        return;
    }
    if (n.kind == SemanticNode::Kind::DeclarationStatement)
        return;
    /* [except.pre]: the handlers are the list, the try block is a */
    if (n.kind == SemanticNode::Kind::TryStatement) {
        auto tried = n.as<SemanticNode::Kind::TryStatement>();
        NodeList handlers = semantics.nodes(tried.handlers_first());
        for (uint32_t i = 0; i < tried.handlers_count(); i++)
            find_named_return(handlers[i], found, mixed);
    }
    for (SemanticIndex child : n.children())
        find_named_return(child, found, mixed);
}

EntityIndex SemanticAnalysis::named_return_variable(SemanticIndex body) const
{
    bool mixed = false;
    EntityIndex found;
    find_named_return(body, found, mixed);
    if (mixed)
        return {};
    return found;
}

/* [conv.mem]: a null pointer to data member is -1, not all zero bits */
bool SemanticAnalysis::holds_data_member_pointer(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind == Type::Kind::Array)
        return holds_data_member_pointer(r.operand);
    if (r.kind == Type::Kind::PointerToMember)
        return type_table[r.operand.unqualified()].kind != Type::Kind::Function;
    if (r.kind != Type::Kind::ClassType)
        return false;
    const Entity &x = entity_table[r.entity];
    for (EntityIndex member_index : members_of(x))
        if (holds_data_member_pointer(entity_table[member_index].type))
            return true;
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++)
        if (holds_data_member_pointer(
                entity_table
                    [class_virtual_bases[x.details().first_virtual_base + i]]
                        .type))
            return true;
    return false;
}

/*
 * [impl.clang] Whether trivial_abi applies to the complete class c whose
 * class-head has it: clang drops it (with a warning, none for a template's
 * specialization) from a class with a virtual function or base, a base or
 * member of a class it does not pass in registers, or every copy and move
 * constructor deleted.
 */
bool SemanticAnalysis::trivial_abi_applies(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.details().dynamic || x.details().virtual_base_count)
        return false;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!passes_in_registers(k))
            return false;
    return copy_or_move_available(c);
}

bool SemanticAnalysis::relocatable_type(QualifiedType t, bool cpp26,
                                        bool &known)
{
    t = QualifiedType::make(t.unqualified(), cv_none);
    while (type_table[t.unqualified()].kind == Type::Kind::Array) {
        t = type_table[t.unqualified()].operand;
        t = QualifiedType::make(t.unqualified(), cv_none);
    }
    const struct Type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::Function:
        return false;
    case Type::Kind::ClassType:
        break;
    case Type::Kind::Fundamental:
        return fundamental_of(t) != FundamentalType::Void;
    case Type::Kind::Pointer:
    case Type::Kind::Enumeration:
    case Type::Kind::PointerToMember:
        return true;
    default:
        known = false;
        return false;
    }
    EntityIndex c = record.entity;
    require_complete(c);
    const Entity &x = entity_table[c];
    if (!x.details().size) {
        known = false;
        return false;
    }
    if (x.details().virtual_base_count)
        return false;
    /* [impl.clang] clang's own rule: a class it passes in registers by
       its trivial_abi */
    if (!cpp26 && x.trivial_abi_attribute && passes_in_registers(c))
        return true;
    if (x.details().dynamic && !cpp26)
        return false;
    /* a user-declared move assignment operator: user-provided or deleted */
    if (cpp26 && declares_move_assignment(c) && !x.defaulted_move_assignment)
        return false;
    if (x.union_) {
        /* a union of members that copy as bytes */
        bool copyable_known = true;
        bool copyable = class_trivially_copyable(c, copyable_known);
        if (!copyable_known || !copyable) {
            known = false;
            return false;
        }
        return true;
    }
    if (x.details().destructor &&
        !entity_table[x.details().destructor].implicit)
        return false;
    for (EntityIndex k : constructors_of(x))
        if (!entity_table[k].implicit && copy_or_move_constructor(c, k))
            return false;
    /* (a constructor template changes nothing: the class has no
       user-declared copy or move constructor, so its implicit move
       constructor, a non-template, is preferred to a specialization for an
       xvalue, [over.match.best]) */
    /* P2786's default movable: construction and assignment from an xvalue
       both choose implicit or defaulted members.  A defaulted move member
       alone leaves the other operation the implicitly deleted copy
       ([class.copy.ctor]/6, [class.copy.assign]/2) unless that is
       defaulted too (deletion by a base or member is theirs to answer,
       below) */
    if (cpp26 && x.defaulted_move_constructor && !x.defaulted_move_assignment &&
        !x.defaulted_copy_assignment)
        return false;
    if (cpp26 && x.defaulted_move_assignment && !x.defaulted_move_constructor &&
        !x.defaulted_copy_constructor)
        return false;
    /* (both operations an xvalue takes defaulted) */
    bool defaulted_pair =
        cpp26 &&
        ((x.defaulted_move_constructor && x.defaulted_move_assignment) ||
         (x.defaulted_copy_constructor && x.defaulted_copy_assignment &&
          !x.defaulted_move_constructor && !x.defaulted_move_assignment));
    if (!defaulted_pair && x.details().user_copy_assignments) {
        if (cpp26)
            return false;
        known = false;
        return false;
    }
    if (!defaulted_pair && x.implicit_copy_deleted && !cpp26) {
        known = false;
        return false;
    }
    for (EntityIndex base_index : bases_of(x)) {
        const Entity &b = entity_table[base_index];
        if (!relocatable_type(b.type, cpp26, known) || !known)
            return false;
    }
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        QualifiedType f = m.type;
        bool constant = f.cv().has(cv_const);
        while (type_table[f.unqualified()].kind == Type::Kind::Array) {
            f = type_table[f.unqualified()].operand;
            constant = constant || f.cv().has(cv_const);
        }
        Type::Kind fk = type_table[f.unqualified()].kind;
        /* a reference member: P2786's rule excludes it, clang's own does
           not */
        if (fk == Type::Kind::LvalueReference ||
            fk == Type::Kind::RvalueReference) {
            if (cpp26)
                return false;
            continue;
        }
        if (cpp26 && constant)
            return false;
        if (!relocatable_type(f, cpp26, known) || !known)
            return false;
    }
    return true;
}

} // namespace cplusplus
