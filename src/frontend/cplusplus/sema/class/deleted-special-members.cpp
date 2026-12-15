/*
 * deleted-special-members.cpp: when a defaulted special member function is
 * defined as deleted ([dcl.fct.def.delete]): [class.default.ctor]/2 the
 * default constructor, [class.copy.ctor]/6 and /10 the copy constructor,
 * [class.copy.assign]/2 and /7 the copy assignment operator.  Each rule has
 * one function here; implicit_special_members (class/constructor.cpp) and
 * implicit_assignments (class/implicit-assignment.cpp) declare the members
 * by them, and an expression that would call a deleted one is ill-formed
 * where it is ([dcl.fct.def.delete]/2).  When a member is trivial is
 * class/triviality.cpp's.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [class.default.ctor]/2's subobjects: whether the implicit default
   constructor of class c default-constructs a subobject of class k: a base,
   or a member (or array of them) "except for a non-static data member with a
   brace-or-equal-initializer" ([class.base.init]/9.1) */
bool SemanticAnalysis::default_constructed(EntityIndex c, EntityIndex k) const
{
    const Entity &x = entity_table[c];
    /* [special]/7: "For an abstract class, the virtual base classes are
       not potentially constructed subobjects" (CWG1658) */
    Optional<const DynamicClass &> dynamic = dynamic_of(c);
    bool abstract = dynamic && dynamic->abstract;
    for (EntityIndex base_index : bases_of(x))
        if (type_table[entity_table[base_index].type.unqualified()].entity ==
                k &&
            !(abstract && entity_table[base_index].virtual_base))
            return true;
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.base_subobject || m.details().default_initializer)
            continue;
        if (element_class(m.type) == k)
            return true;
    }
    return false;
}

/* [class.temporary]/4, [dcl.fct.def.delete]/2: whether destroying a
   temporary of class c, here, is ill-formed */
bool SemanticAnalysis::temporary_destructor_unusable(EntityIndex c)
{
    if (destructor_deleted(c))
        return true;
    EntityIndex destructor = entity_table[c].details().destructor;
    return destructor && !accessible(destructor, c);
}

/*
 * [class.dtor]/6: "A defaulted destructor for a class X is defined as
 * deleted if: X is a union-like class that has a variant member with a
 * non-trivial destructor, any potentially constructed subobject has class
 * type M (or array thereof) and M has a destructor that is deleted or
 * inaccessible".  Whether class c's destructor is deleted: by its
 * definition (= delete), or, when it is not user-provided, by a
 * subobject's (deleted or inaccessible).
 */
bool SemanticAnalysis::destructor_deleted(EntityIndex c) const
{
    OwnedArray<EntityIndex> seen;
    return destructor_deleted_in(c, seen);
}

bool SemanticAnalysis::destructor_deleted_in(
    EntityIndex c, OwnedArray<EntityIndex> &seen) const
{
    /* (only a class with virtual bases is met again: one of them is a
       base of several of its subobjects) */
    if (entity_table[c].details().virtual_base_count) {
        for (EntityIndex s : seen)
            if (s == c)
                return false;
        seen.append(c);
    }
    const Entity &x = entity_table[c];
    /* an anonymous union's destructor is never invoked: its owner's
       checks its variant members (below) */
    if (x.details().anonymous_object && x.union_)
        return false;
    /* (C++03: no deleted destructor, its error reported at the class) */
    for (EntityIndex reported : cxx03_ill_formed_destructors)
        if (reported == c)
            return false;
    if (x.details().destructor && entity_table[x.details().destructor].deleted)
        return true;
    if (x.details().destructor &&
        !entity_table[x.details().destructor].implicit)
        return false;
    /* [class.dtor]/7: a union-like class (a union, or a class with an
       anonymous union) that has a variant member with a non-trivial
       destructor */
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        EntityIndex owner = c;
        const struct Type &t = type_table[m.type.unqualified()];
        if (t.kind == Type::Kind::ClassType &&
            entity_table[t.entity].details().anonymous_object &&
            entity_table[t.entity].union_)
            owner = t.entity;
        if (owner == c && !x.union_)
            continue;
        const Entity &u = entity_table[owner];
        for (EntityIndex member_index_index : members_of(u)) {
            const Entity &v = entity_table[member_index_index];
            if (v.kind != Entity::Kind::Variable || !v.nonstatic_member ||
                v.base_subobject)
                continue;
            EntityIndex vk = element_class(v.type);
            if (vk && destroys(vk))
                return true;
        }
        if (owner == c)
            break;
    }
    /* (C++03 has no deleted functions: the implicit destructor's
       definition destroys no element of a zero-length array) */
    OwnedArray<EntityIndex> classes;
    subobject_classes(
        c, classes,
        tokens.files.behavior.has(LanguageFeature::RvalueReferences));
    for (EntityIndex k : classes)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            (destructor_deleted_in(k, seen) ||
             subobject_destructor_inaccessible(c, k)))
            return true;
    return false;
}

/*
 * [class.default.ctor]/2: "A defaulted default constructor for class X is
 * defined as deleted if:
 * - X is a union that has a variant member with a non-trivial default
 *   constructor and no variant member of X has a default member
 *   initializer,
 * - any non-static data member with no default member initializer is of
 *   reference type,
 * - any non-variant non-static data member of const-qualified type (or
 *   array thereof) with no brace-or-equal-initializer is not
 *   const-default-constructible,
 * - any potentially constructed subobject, except for a non-static data
 *   member with a brace-or-equal-initializer, has class type M (or array
 *   thereof) and either M has no default constructor or overload resolution
 *   as applied to find M's corresponding constructor results in an
 *   ambiguity or in a function that is deleted ...".
 * Whether class c's default constructor is implicitly declared or defaulted
 * ([dcl.fct.def.default]) and deleted.  Not analysed (false): a const member
 * of class type, the anonymous-union bullets, access.
 */
bool SemanticAnalysis::default_constructor_deleted(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.implicit_default_deleted)
        return true;
    if (x.union_) {
        /* [class.default.ctor]/1,/2: only an implicitly-declared or defaulted
           default constructor is defined as deleted; any user-declared
           constructor suppresses the implicit one (e.g. U(int = 0) {}) */
        if (!x.defaulted_default_constructor) {
            if (x.details().constructor_templates)
                return false;
            for (EntityIndex k : constructors_of(x))
                if (!entity_table[k].implicit)
                    return false;
        }
        /* [class.default.ctor]/2.2: a union with no default member
           initializers and a variant member with a non-trivial default
           constructor has a deleted defaulted default constructor */
        bool has_default_init = false;
        bool has_nontrivial = false;
        for (EntityIndex member_index : members_of(x)) {
            const Entity &m = entity_table[member_index];
            if (m.kind != Entity::Kind::Variable || !m.nonstatic_member)
                continue;
            if (m.details().default_initializer)
                has_default_init = true;
            if (EntityIndex mc = element_class(m.type))
                if (!default_constructor_trivial(mc))
                    has_nontrivial = true;
        }
        return !has_default_init && has_nontrivial;
    }
    /* a user-declared constructor (or constructor template) and no
       X() = default: no implicit default constructor ([class.default.ctor]/1) */
    if (!x.defaulted_default_constructor) {
        if (x.details().constructor_templates)
            return false;
        for (EntityIndex k : constructors_of(x))
            if (!entity_table[k].implicit)
                return false;
    }
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.details().default_initializer || (m.bit_field && !m.name))
            continue;
        QualifiedType t = m.type;
        Type::Kind k = type_table[t.unqualified()].kind;
        if (k == Type::Kind::LvalueReference ||
            k == Type::Kind::RvalueReference)
            return true;
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        if (cv_of(type_table, m.type).has(cv_const) &&
            type_table[t.unqualified()].kind != Type::Kind::ClassType)
            return true;
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    /* the last bullet: a subobject whose destructor is deleted */
    for (EntityIndex k : classes)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            destructor_deleted(k))
            return true;
    for (EntityIndex k : classes)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            default_constructed(c, k) && default_constructor_deleted(k))
            /* a member with a default member initializer is not
               default-initialized by the constructor ([class.base.init]/9.1),
               and a deleted function it would call does not delete this one */
            return true;
    return false;
}

/* whether default-initializing an object of class c finds no constructor
   callable without arguments, or one declared deleted (templates, defaulted
   and inherited ones are not followed: false) */
bool SemanticAnalysis::lacks_default_constructor(EntityIndex c)
{
    require_complete(c);
    const Entity &x = entity_table[c];
    if (x.defaulted_default_constructor || x.details().constructor_templates ||
        x.inherits_constructors)
        return false;
    bool user_declared = false;
    for (EntityIndex k : constructors_of(x)) {
        const Entity &f = entity_table[k];
        if (type_table[f.type.unqualified()].parameter_count <=
            f.details().default_arguments)
            return f.deleted && !f.implicit;
        if (!f.implicit)
            user_declared = true;
    }
    return user_declared;
}

/*
 * [class.inhctor.init]/1: an inherited constructor initializes the
 * subobjects beside its base "as if by a defaulted default constructor", and
 * is ill-formed to invoke where that would be ([class.default.ctor]/2): such
 * a constructor of class c, inherited from base subobject from, is deleted,
 * an error only where it is called ([dcl.fct.def.delete]/2).  A reference or
 * const scalar member without an initializer, or a subobject whose class has
 * no default constructor or a deleted one.  With no from, the same of c's
 * own default constructor.
 */
bool SemanticAnalysis::inheriting_constructor_deleted(EntityIndex c,
                                                      EntityIndex from)
{
    const uint32_t member_count = entity_table[c].member_count;
    const uint32_t first_member = entity_table[c].first_member;
    OwnedArray<EntityIndex> classes;
    for (EntityIndex b : bases_of(c)) {
        if (!from || entity_table[b].type.unqualified() !=
                         entity_table[from].type.unqualified())
            classes.append(
                type_table[entity_table[b].type.unqualified()].entity);
    }
    for (auto &member : class_members.run(first_member, member_count)) {
        const Entity &m = entity_table[member];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject || m.details().default_initializer ||
            (m.bit_field && !m.name) || entity_table[c].union_)
            continue;
        QualifiedType t = m.type;
        Type::Kind k = type_table[t.unqualified()].kind;
        if (k == Type::Kind::LvalueReference ||
            k == Type::Kind::RvalueReference)
            return true;
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        if (type_table[t.unqualified()].kind == Type::Kind::ClassType)
            classes.append(type_table[t.unqualified()].entity);
        else if (cv_of(type_table, m.type).has(cv_const))
            return true;
    }
    for (EntityIndex k : classes)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            (default_constructor_deleted(k) || lacks_default_constructor(k)))
            return true;
    return false;
}

/*
 * [class.copy.ctor]/6: "If the class definition declares a move
 * constructor or move assignment operator, the implicitly declared copy
 * constructor is defined as deleted"; /10: "A defaulted copy/move
 * constructor for a class X is defined as deleted if X has: a potentially
 * constructed subobject type M (or array thereof) that cannot be copied"
 * (here: whose copy constructor is deleted by /6).  Analysis sees only the
 * defaulted move members (a user-provided one makes the class no less
 * dynamic-free, and its copy is the one written or none).
 */
bool SemanticAnalysis::copy_constructor_deleted_by_move(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if ((x.defaulted_move_constructor || x.defaulted_move_assignment) &&
        !x.defaulted_copy_constructor)
        return true;
    /* a defined class's subobjects are fixed: its answer is too */
    size_t at = c.index();
    if (x.defined && at < copy_deleted_by_move_memo.size() &&
        copy_deleted_by_move_memo[at] != 0)
        return copy_deleted_by_move_memo[at] == 2;
    bool deleted = false;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (copy_constructor_deleted_by_move(k)) {
            deleted = true;
            break;
        }
    if (x.defined) {
        if (at >= copy_deleted_by_move_memo.size()) {
            size_t old = copy_deleted_by_move_memo.size();
            copy_deleted_by_move_memo.resize(at + 1);
            for (size_t i = old; i <= at; i++)
                copy_deleted_by_move_memo[i] = 0;
        }
        copy_deleted_by_move_memo[at] = 1;
        if (deleted)
            copy_deleted_by_move_memo[at] = 2;
    }
    return deleted;
}

/* [class.copy.assign]/3: "A user-declared move assignment operator
   X::operator= is a non-static non-template member function of class X with
   exactly one parameter of type X&&, const X&&, volatile X&&, or const
   volatile X&&"; whether class c declares one (true when the lookup of
   operator= is not followed) */
bool SemanticAnalysis::declares_move_assignment(EntityIndex c,
                                                bool unknown_declares)
{
    LookupResult found = lookup_qualified(
        c, operator_name(PreprocessingOpOrPunc::Equal), LookupFilter::Any);
    /* an ambiguous name is found in several bases: c declares none (its own
       declarations hide theirs, [class.member.lookup]/1) */
    if (found.ambiguous)
        return false;
    if (found.unknown) {
        /* the name is held for its member function templates, which are no
           move assignment operator ("non-template"): the plain functions
           beside them decide */
        if (!member_function_template_of(found.unknown_entity))
            return unknown_declares;
        OwnedArray<EntityIndex> plain;
        inline_set_functions(found.unknown_entity, plain);
        if (found.entity)
            overload_set(found.entity, plain);
        for (EntityIndex o : plain)
            if (move_assignment_operator(o, c))
                return true;
        return false;
    }
    for (EntityIndex overload : overloads_of(found.entity)) {
        if (entity_table[overload].kind != Entity::Kind::Function) {
            /* a member function template is no move assignment operator
               ("non-template", a base's too: std::pair's operator=(_UPair&&)
               under a class derived from it) */
            if (member_function_template_of(overload))
                continue;
            return true;
        }
        if (!entity_table[overload].implicit &&
            move_assignment_operator(overload, c))
            return true;
    }
    return false;
}

/*
 * [class.copy.assign]/2: "If the class definition declares a move
 * constructor or move assignment operator, the implicitly declared copy
 * assignment operator is defined as deleted"; /7: "A defaulted copy/move
 * assignment operator for class X is defined as deleted if X has:
 * - a non-static data member of reference type (7.3), or
 * - a direct non-static data member of class type M (or array thereof) or a
 *   direct base class M that cannot be copied/moved because overload
 *   resolution ... results in ... a function that is deleted" (7.4: here
 *   M's implicit copy assignment deleted by these rules).
 * Whether the implicit copy assignment operator of class c, whose
 * subobjects are assigned bitwise (assigned_bitwise), is deleted; a closure
 * type's is ([expr.prim.lambda.closure]/13).  7.2, a const member, is
 * bytewise_const_member's.
 */
bool SemanticAnalysis::copy_assignment_deleted(EntityIndex c)
{
    /* [class.copy.assign]/2: a user-declared copy assignment operator
       is deleted only if declared = delete (not because of a move
       constructor or subobject) */
    uint32_t eq = operator_name(PreprocessingOpOrPunc::Equal);
    /* [over.match.best]/2.6, [over.load]/2: beside an unconstrained copy
       assignment operator, a satisfied one with a requires-clause is the
       more constrained and the one called (std::pair's `operator=(const
       pair&) = delete` and the constrained definition after it) */
    for (EntityIndex f = entity_table.find(c, eq);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        const Entity &constrained = entity_table[f];
        if (constrained.kind == Entity::Kind::Function &&
            constrained.trailing_requires && !constrained.implicit &&
            copy_assignment_operator(f, c) && !constraint_unsatisfied_now(f))
            return constrained.deleted;
    }
    for (EntityIndex f = entity_table.find(c, eq);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        /* (a trivial one that is an entity is deleted for what only its
           declaration knows: an inaccessible subobject's operator) */
        const Entity &declared = entity_table[f];
        if ((!declared.implicit ||
             (declared.trivial_assignment && declared.deleted)) &&
            copy_assignment_operator(f, c))
            return declared.deleted;
    }
    /* [class.copy.assign]/2: only an implicitly-declared copy assignment
       operator is defined as deleted by a declared move constructor; a
       defaulted X& operator=(const X&) is a declaration of it */
    /* ([ext.clang] not before C++11) */
    bool moves_delete =
        tokens.files.behavior.has(LanguageFeature::RvalueReferences);
    if ((moves_delete &&
         (user_declares_move_constructor(c) ||
          entity_table[c].defaulted_move_constructor ||
          entity_table[c].defaulted_move_assignment) &&
         !entity_table[c].defaulted_copy_assignment) ||
        entity_table[c].closure_assignment_deleted)
        return true;
    const Entity &x = entity_table[c];
    for (EntityIndex member_index : members_of(x)) {
        Type::Kind k =
            type_table[entity_table[member_index].type.unqualified()].kind;
        if (k == Type::Kind::LvalueReference ||
            k == Type::Kind::RvalueReference)
            return true;
    }
    for (EntityIndex base : bases_of(x)) {
        EntityIndex k =
            type_table[entity_table[base].type.unqualified()].entity;
        if (k && entity_table[k].kind == Entity::Kind::ClassType &&
            copy_assignment_deleted(k))
            return true;
    }
    for (EntityIndex member : members_of(x)) {
        const Entity &m = entity_table[member];
        if (m.base_subobject)
            continue;
        EntityIndex k = element_class(m.type);
        if (k && entity_table[k].kind == Entity::Kind::ClassType &&
            copy_assignment_deleted(k))
            return true;
    }
    return false;
}

/* [class.copy.assign]/7.2: "a non-static data member of const non-class
   type (or array thereof)", here for a class assigned bytewise, in it or a
   subobject's class (a const member of class type is not analysed: true) */
bool SemanticAnalysis::bytewise_const_member(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        /* an unnamed bit-field is no member that is assigned */
        if (!m.name && m.bit_field)
            continue;
        if (cv_of(type_table, m.type).has(cv_const))
            return true;
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            bytewise_const_member(k))
            return true;
    return false;
}

} // namespace cplusplus
