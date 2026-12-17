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
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/* [class.temporary]/4, [dcl.fct.def.delete]/2: whether destroying a
   temporary of class c, here, is ill-formed */
bool SemanticAnalysis::temporary_destructor_unusable(sema::Class c) const
{
    return destructor_deleted(c) || destructor_inaccessible(c);
}

/* ... and where the prvalue m becomes one ([class.temporary]/2: a member of
   it is named, a reference is bound to it, its value is discarded) */
AnalysisResult SemanticAnalysis::temporary_destroyed(TokenIndex at,
                                                     const ExpressionMeaning &m)
{
    if (m.category == ValueCategory::Prvalue && is_class_type(m.type) &&
        temporary_destructor_unusable(
            class_of(type_table[m.type.unqualified()].entity)))
        return ill_formed_at_token(at,
                                   "the destructor of a temporary object is "
                                   "potentially invoked and it is deleted or "
                                   "inaccessible",
                                   "class.temporary");
    return AnalysisResult::WellFormed;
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
bool SemanticAnalysis::destructor_deleted(sema::Class c) const
{
    OwnedArray<EntityIndex> seen;
    return destructor_deleted_in(c, seen);
}

bool SemanticAnalysis::destructor_deleted_in(
    sema::Class c, OwnedArray<EntityIndex> &seen) const
{
    /* (a class given up after an error is none) */
    Optional<sema::Class> cls = as_class(c);
    if (!cls)
        return false;
    /* (only a class with virtual bases is met again: one of them is a
       base of several of its subobjects) */
    if (cls->has_virtual_bases()) {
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
    for (EntityIndex member_index : cls->data_members()) {
        const Entity &m = entity_table[member_index];
        EntityIndex owner = c;
        const struct Type &t = type_table[m.type.unqualified()];
        if (t.kind == Type::Kind::ClassType &&
            entity_table[t.entity].details().anonymous_object &&
            entity_table[t.entity].union_)
            owner = t.entity;
        if (owner == c && !x.union_)
            continue;
        for (EntityIndex variant : class_of(owner).data_members()) {
            Optional<sema::Class> vk =
                element_class(entity_table[variant].type);
            if (vk && destroys(vk.value()))
                return true;
        }
        if (owner == c)
            break;
    }
    /* (C++03 has no deleted functions: the implicit destructor's
       definition destroys no element of a zero-length array) */
    OwnedArray<EntityIndex> classes;
    const sema::Class cls2 = c;
    subobject_classes(
        cls2, classes,
        tokens.files.behavior.has(LanguageFeature::RvalueReferences));
    for (EntityIndex k : classes)
        if (destructor_deleted_in(class_of(k), seen) ||
            subobject_destructor_inaccessible(cls2, class_of(k)))
            return true;
    return false;
}

/* [class.default.ctor]/2: whether class c's default constructor is
   implicitly declared or defaulted, and defined as deleted, or it has only
   defaulted copy and move constructors (/1: no default one) */
bool SemanticAnalysis::default_constructor_deleted(sema::Class c) const
{
    OwnedArray<EntityIndex> members;
    special_members(c, ImplicitMember::DefaultConstructor, members);
    const EntityDetails &d = entity_table[c].details();
    if (members.empty())
        return d.first_uncalled_constructor && !d.first_constructor &&
               !d.constructor_templates;
    return entity_table[members[0]].implicit &&
           entity_table[members[0]].deleted;
}

} // namespace cplusplus
