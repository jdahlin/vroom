/*
 * triviality.cpp: when a special member function is trivial ([special]):
 * [class.default.ctor]/3 the default constructor, [class.copy.ctor]/11 the
 * copy and move constructors, [class.dtor]/8 the destructor, and what the
 * rest of analysis asks in terms of them.  Each definition has one function
 * here; the clang traits (ext/clang/) and the rules that need a trivial
 * member ([class.union], [class.copy.elision], lowering) call these.
 *
 * What analysis keeps: a trivial implicitly-declared constructor or
 * destructor is no entity (implicit_special_members); a non-trivial one is,
 * as a user-declared one.  So "not user-provided" is "no constructor entity
 * that is not implicit", and the recursion over "direct base classes" and
 * "non-static data members of class type (or array thereof)" is
 * subobject_classes.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [class.default.ctor]/3, for X() = default beside other constructors: it
   is trivial when no constructor without parameters is an entity (a
   trivial one is none) */
bool SemanticAnalysis::trivial_defaulted_default_constructor(
    EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (!x.defaulted_default_constructor)
        return false;
    for (EntityIndex k : constructors_of(x))
        if (!type_table[entity_table[k].type.unqualified()].parameter_count &&
            !entity_table[k].constraint_unsatisfied)
            return false;
    return true;
}

/* [class.default.ctor]/3: whether class c's default constructor is trivial:
   no virtual functions or virtual bases, no default member initializer, and
   each base and member of class type has a trivial one; a declared
   X() = default beside other constructors counts as the implicit one
   (X(const X&) = delete next to it does not make it non-trivial, which
   trivial_special_members, all the special members at once, would say) */
bool SemanticAnalysis::default_constructor_trivial(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (trivial_special_members(c))
        return true;
    if (x.details().dynamic ||
        (x.details().first_constructor &&
         !trivial_defaulted_default_constructor(c)) ||
        x.details().constructor_templates)
        return false;
    bool trivial = true;
    for (EntityIndex base_index : bases_of(x)) {
        EntityIndex k = element_class(entity_table[base_index].type);
        if (entity_table[base_index].virtual_base ||
            (k && !default_constructor_trivial(k)))
            trivial = false;
    }
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (!m.nonstatic_member || m.base_subobject)
            continue;
        EntityIndex k = element_class(m.type);
        if (m.details().default_initializer ||
            (k && k != c && !default_constructor_trivial(k)))
            trivial = false;
    }
    return trivial;
}

/* C++03 [class.ctor]/5: "A constructor is trivial if it is an
   implicitly-declared default constructor and if: its class has no virtual
   functions and no virtual base classes, and all the direct base classes
   of its class have trivial constructors, and for all the nonstatic data
   members of its class that are of class type (or array thereof), each
   such class has a trivial constructor" */
bool SemanticAnalysis::cxx03_trivial_default(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.details().first_constructor || x.details().constructor_templates ||
        x.details().dynamic)
        return false;
    for (EntityIndex base_index : bases_of(x)) {
        EntityIndex k = element_class(entity_table[base_index].type);
        if (entity_table[base_index].virtual_base ||
            (k && !cxx03_trivial_default(k)))
            return false;
    }
    bool trivial = true;
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        /* (a base subobject was checked above: walking it again is
           exponential in the depth of the derivation) */
        if (!m.nonstatic_member || m.base_subobject)
            continue;
        EntityIndex k = element_class(m.type);
        if (m.virtual_base || (k && k != c && !cxx03_trivial_default(k)))
            trivial = false;
    }
    return trivial;
}

/* [class.default.ctor]/1: X() = default is the class's default constructor
   when no other constructor without parameters is declared.  The entity
   declared for X() = default itself beside a constructor template
   ([class.copy.ctor]/6) is not another, whether trivial or not. */
bool SemanticAnalysis::defaulted_default_constructor_is_the_one(
    EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (!x.defaulted_default_constructor)
        return false;
    for (EntityIndex k : constructors_of(x)) {
        if (entity_table[k].implicit)
            continue;
        if (!type_table[entity_table[k].type.unqualified()].parameter_count &&
            !entity_table[k].constraint_unsatisfied)
            return false;
    }
    return true;
}

/*
 * [class.default.ctor]/3: "A default constructor is trivial if it is not
 * user-provided and if:
 * - its class has no virtual functions and no virtual base classes, and
 * - no non-static data member of its class has a default member
 *   initializer, and
 * - all the direct base classes of its class have trivial default
 *   constructors, and
 * - for all the non-static data members of its class that are of class type
 *   (or array thereof), each such class has a trivial default constructor."
 * Whether class c has one: /1 declares it implicitly when "there is no
 * user-declared constructor", else X() = default declares it.  known is
 * false for a constructor template that may be the one, which analysis
 * does not follow.
 */
bool SemanticAnalysis::trivial_default_constructor(EntityIndex c,
                                                   bool &known) const
{
    const Entity &x = entity_table[c];
    /* (3.1) */
    if (x.details().dynamic || x.details().virtual_base_count)
        return false;
    /* not user-provided */
    bool user_declared = false;
    bool deleted_default = false;
    for (EntityIndex k : constructors_of(x)) {
        /* [special]/6: one whose constraint is not satisfied is none
           beside X() = default */
        if (entity_table[k].implicit ||
            (entity_table[k].constraint_unsatisfied &&
             x.defaulted_default_constructor))
            continue;
        const struct Type &f = type_table[entity_table[k].type.unqualified()];
        /* [ext:clang_type_traits] X() = delete is not user-provided
           ([dcl.fct.def.default]/5): clang counts it trivial, and the
           class has a default constructor beside other constructors */
        /* (A(...) = delete is not one of them, though a default
           constructor too) */
        if (entity_table[k].deleted && !f.parameter_count && !f.variadic) {
            deleted_default = true;
            continue;
        }
        user_declared = true;
        /* a user-provided default constructor ([class.default.ctor]/1: one
           "for which each parameter that is not a function parameter pack
           has a default argument") */
        if (f.parameter_count == entity_table[k].details().default_arguments &&
            !entity_table[k].constraint_unsatisfied)
            return false;
        /* (one whose requires-clause is not satisfied is none, but
           without a template there is no other to be trivial) */
    }
    /* a defaulted copy or move constructor is user-declared too (its
       entity is kept as the implicit one) */
    if (x.defaulted_copy_constructor || x.defaulted_nonconst_copy_constructor ||
        x.defaulted_move_constructor)
        user_declared = true;
    /* a constructor template may be the default constructor; beside
       X() = default it is not the one default-initialization selects
       ([over.match.best]/2.4: "F1 is not a function template
       specialization and F2 is") */
    if ((x.details().constructor_template ||
         x.details().constructor_templates) &&
        !x.defaulted_default_constructor) {
        known = false;
        return false;
    }
    /* /1: a user-declared constructor and no X() = default: there is no
       default constructor to be trivial */
    if (user_declared && !deleted_default &&
        !defaulted_default_constructor_is_the_one(c))
        return false;
    /* (3.2) */
    for (EntityIndex member : members_of(x))
        if (entity_table[member].details().default_initializer)
            return false;
    /* (3.3), (3.4) */
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!trivial_default_constructor(k, known))
            return false;
    return true;
}

/*
 * [class.copy.ctor]/11: "A copy/move constructor for class X is trivial if
 * it is not user-provided and if:
 * - class X has no virtual functions and no virtual base classes, and
 * - the constructor selected to copy/move each direct base class subobject
 *   is trivial, and
 * - for each non-static data member of X that is of class type (or array
 *   thereof), the constructor selected to copy/move that member is
 *   trivial".
 * The constructor selected is the subobject class's copy constructor
 * (analysis does not tell the copy from the move here).  Whether it exists
 * or is deleted is copy_constructor_deleted_by_move's.
 */
bool SemanticAnalysis::trivial_copy_constructor(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    /* (11.1): a virtual base makes the class dynamic too */
    if (x.details().dynamic)
        return false;
    /* not user-provided: an implicit one is an entity for overload
       resolution (declared beside a constructor template, /6) or because
       a subobject's is not trivial, which (11.2) and (11.3) say */
    for (EntityIndex k : constructors_of(x))
        if (!entity_table[k].implicit && copy_or_move_constructor(c, k))
            return false;
    /* (11.2), (11.3) */
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!trivial_copy_constructor(k))
            return false;
    return true;
}

SemanticAnalysis::CopySelection
SemanticAnalysis::select_copy_constructor(EntityIndex c, bool rvalue,
                                          bool source_const) const
{
    CopySelection selected;
    const Entity &x = entity_table[c];
    /* X(X&) = default, trivial, is no entity: not told apart here */
    if (x.details().constructor_template || x.details().constructor_templates ||
        x.defaulted_nonconst_copy_constructor) {
        selected.known = false;
        return selected;
    }
    for (EntityIndex k : constructors_of(x)) {
        if (!copy_or_move_constructor(c, k))
            continue;
        const struct Type &p =
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()];
        bool is_rvalue = p.kind == Type::Kind::RvalueReference;
        Qualifiers cv = p.operand.cv() & (cv_const | cv_volatile);
        /* [dcl.init.ref]/5: the reference is at least as cv-qualified */
        if (source_const && !cv.has(cv_const))
            continue;
        /* [over.ics.rank]/3.2.3: an rvalue binds to an rvalue reference
           in preference; an lvalue does not bind to one */
        if (is_rvalue && !rvalue)
            continue;
        bool better = !selected.constructor;
        if (selected.constructor) {
            if (is_rvalue != selected.rvalue_reference)
                better = rvalue && is_rvalue;
            else if (cv != selected.cv)
                better = !cv.without(selected.cv);
            else {
                selected.known = false;
                return selected;
            }
        }
        if (better) {
            selected.constructor = k;
            selected.rvalue_reference = is_rvalue;
            selected.cv = cv;
        }
    }
    return selected;
}

/*
 * Whether the constructor that [over.match.ctor] selects to construct a
 * class c object from one object of its own class is trivial
 * ([class.copy.ctor]/11), for a source of the given value category and
 * constness.  A user-declared copy or move constructor is user-provided;
 * the implicit one (and X(const X&) = default, an entity beside another
 * copy constructor) is trivial when the constructor each subobject's copy
 * selects is: from a const source for X(const X&), from a non-const one
 * for X(X&) ([class.copy.ctor]/7).  known is false when analysis cannot
 * tell (a constructor template, a mutable subobject, an ambiguity).
 */
bool SemanticAnalysis::trivial_copy_selected(EntityIndex c, bool rvalue,
                                             bool source_const,
                                             bool &known) const
{
    const Entity &x = entity_table[c];
    if (x.details().dynamic)
        return false;
    /* [over.ics.rank]/3.2.6: from a non-const lvalue a constructor
       template X(T&) (T deduced as X) binds better than X(const X&), and
       [over.match.best]/2.4 prefers the non-template only between equal
       conversions: the template is chosen when viable (its viability, a
       substitution, is not followed: taken as viable), and a template is
       no copy constructor ([class.copy.ctor]/1), never trivial */
    if (!rvalue && !source_const && x.details().constructor_templates)
        return false;
    CopySelection selected = select_copy_constructor(c, rvalue, source_const);
    if (!selected.known) {
        known = false;
        return false;
    }
    EntityIndex best = selected.constructor;
    bool have_best = best != 0;
    bool best_rvalue = selected.rvalue_reference;
    Qualifiers best_cv = selected.cv;
    /* [over.ics.rank]/3.2.3: X(X&&) = default, no entity when trivial,
       beats a copy constructor for an rvalue that is not const: the
       selection below is the defaulted move constructor's, not the copy
       constructor's (B(const B &); B(B &&) = default) */
    if (have_best && rvalue && !source_const && !best_rvalue &&
        x.defaulted_move_constructor) {
        have_best = false;
    }
    /* no user-declared copy or move constructor selected: X(const X&),
       defaulted or implicit ([class.copy.ctor]/6, /7) */
    if (have_best && !entity_table[best].implicit)
        return false;
    /* implicit: X(const X&), whose subobjects are copied from const
       objects; X(X&&) from rvalues */
    bool sub_const = true;
    bool sub_rvalue = false;
    if (have_best && best_rvalue) {
        sub_const = false;
        sub_rvalue = true;
    }
    /* [class.copy.ctor]/8: with no user-declared copy constructor, copy
       assignment operator, move assignment operator or destructor, a move
       constructor is implicitly declared (no entity when trivial), and an
       rvalue selects it; /14: it moves each subobject from an xvalue */
    bool user_move_assignment = x.defaulted_move_assignment;
    for (EntityIndex member : members_of(x)) {
        if (entity_table[member].kind == Entity::Kind::Function &&
            !entity_table[member].implicit &&
            move_assignment_operator(member, c))
            user_move_assignment = true;
    }
    /* (X(X&&) = default, no entity when trivial: the same, /14) */
    if (!have_best && rvalue && x.defaulted_move_constructor) {
        sub_const = false;
        sub_rvalue = true;
    }
    if (!have_best && rvalue && !x.implicit_move_deleted &&
        !declares_copy_constructor(c) && !x.defaulted_copy_constructor &&
        !x.details().user_copy_assignments && !x.defaulted_copy_assignment &&
        !user_move_assignment &&
        !(x.details().destructor &&
          !entity_table[x.details().destructor].implicit)) {
        sub_const = false;
        sub_rvalue = true;
    }
    /* [class.copy.ctor]/7: X(X&) copies each subobject from a non-const one */
    if (have_best && !best_rvalue && !best_cv.has(cv_const))
        sub_const = false;
    /* [class.copy.ctor]/14: each base or member is copied "in the manner
       appropriate to its type", from the corresponding subobject of the
       source; [dcl.stc]/9: a mutable member of a const object is not
       const, so X(const X&) copies it from a non-const lvalue (a
       TemplateCtor(T&) may be selected, clang's
       CXX/special/class.copy/p12-0x.cpp) */
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
        EntityIndex k =
            type_table[entity_table[class_virtual_bases
                                        [x.details().first_virtual_base + i]]
                           .type.unqualified()]
                .entity;
        if (!trivial_copy_selected(k, sub_rvalue, sub_const, known))
            return false;
    }
    for (EntityIndex base_index : bases_of(x)) {
        const Entity &b = entity_table[base_index];
        if (b.virtual_base)
            continue;
        EntityIndex k = type_table[b.type.unqualified()].entity;
        if (!trivial_copy_selected(k, sub_rvalue, sub_const, known))
            return false;
    }
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.base_subobject)
            continue;
        EntityIndex k = element_class(m.type);
        if (!k)
            continue;
        bool from_const = sub_const && !m.mutable_member;
        if (!trivial_copy_selected(k, sub_rvalue, from_const, known))
            return false;
    }
    return true;
}

/* whether a copy of a class c object copies its bytes: its copy constructor
   is not deleted ([class.copy.ctor]/6, /10) and is trivial (/11) */
bool SemanticAnalysis::copies_bytes(EntityIndex c) const
{
    return trivial_copy_constructor(c) && !copy_constructor_deleted_by_move(c);
}

/*
 * [class.copy.ctor]/11 for the copy constructor alone: a copy/move
 * constructor's triviality is its own, so X(const X&) = default beside a
 * user-provided X(X&&) is trivial when the class is not dynamic and each
 * subobject's copy constructor is trivial, though the class does not copy
 * its bytes when moved (copies_bytes).  Whether copying an object of class c
 * from an lvalue copies its bytes.
 */
bool SemanticAnalysis::copy_copies_bytes(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.details().dynamic || copy_constructor_deleted_by_move(c))
        return false;
    for (EntityIndex k : constructors_of(x)) {
        if (entity_table[k].implicit || !copy_or_move_constructor(c, k))
            continue;
        /* a user-provided X(X&&): the copy constructor is the defaulted
           one, or deleted (/6) */
        bool move =
            type_table[type_table
                           .parameters(entity_table[k].type.unqualified())[0]
                           .unqualified()]
                .kind == Type::Kind::RvalueReference;
        if (!move || !x.defaulted_copy_constructor)
            return false;
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!copy_copies_bytes(k))
            return false;
    return true;
}

/*
 * [class.dtor]/8: "A destructor is trivial if it is not user-provided and
 * if: the destructor is not virtual, all of the direct base classes of its
 * class have trivial destructors, and for all of the non-static data
 * members of its class that are of class type (or array thereof), each
 * such class has a trivial destructor."  Whether class c's is not: it has
 * a destructor entity (user-declared, or implicit and non-trivial), or a
 * subobject's class has.
 */
bool SemanticAnalysis::destroys(EntityIndex c) const
{
    OwnedArray<EntityIndex> seen;
    return destroys_in(c, seen);
}

bool SemanticAnalysis::destroys_in(EntityIndex c,
                                   OwnedArray<EntityIndex> &seen) const
{
    if (entity_table[c].details().destructor)
        return true;
    /* (only a class with virtual bases is met again: one of them is a
       base of several of its subobjects) */
    if (entity_table[c].details().virtual_base_count) {
        for (EntityIndex s : seen)
            if (s == c)
                return false;
        seen.append(c);
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (destroys_in(k, seen))
            return true;
    return false;
}

/* a class whose copy constructor (/11) and destructor ([class.dtor]/8) are
   trivial: an object of it is copied as bytes and destroyed by nothing
   (lowering passes it as C's struct) */
bool SemanticAnalysis::trivial_class(EntityIndex c) const
{
    return copies_bytes(c) && !destroys(c);
}

/*
 * [class.union]/4 Note 3: "Absent default member initializers, if any
 * non-static data member of a union has a non-trivial default
 * constructor, copy constructor, move constructor, copy assignment
 * operator, move assignment operator, or destructor, the corresponding
 * member function of the union must be user-provided or it will be
 * implicitly deleted for the union."  Whether class c has none of them
 * non-trivial: a non-trivial constructor is an entity
 * (implicit_special_members), and so is a destructor.
 */
bool SemanticAnalysis::trivial_special_members(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    for (EntityIndex k : constructors_of(x)) {
        if (entity_table[k].implicit)
            continue;
        const struct Type &f = type_table[entity_table[k].type.unqualified()];
        /* [ext:clang_type_traits] X() = delete is trivial for clang */
        if (entity_table[k].deleted && !f.parameter_count)
            continue;
        if (!f.parameter_count || copy_or_move_constructor(c, k))
            return false;
    }
    if (x.details().dynamic || x.details().destructor ||
        x.details().user_copy_assignments)
        return false;
    for (EntityIndex member_index : members_of(x))
        if (entity_table[member_index].details().default_initializer)
            return false;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!trivial_special_members(k))
            return false;
    return true;
}

} // namespace cplusplus
