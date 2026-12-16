/*
 * triviality.cpp: when a special member function is trivial ([special]):
 * [class.default.ctor]/3 the default constructor, [class.copy.ctor]/11 the
 * copy and move constructors, [class.dtor]/8 the destructor, and what the
 * rest of analysis asks in terms of them.  Each definition has one function
 * here; the clang traits (ext/clang/) and the rules that need a trivial
 * member ([class.union], [class.copy.elision], lowering) call these.
 *
 * What analysis keeps: a class all of whose implicit special members are
 * trivial and usable (bytewise_construction, bytewise_assignment) has no
 * entity for them; any other has each, with its `trivial` and `deleted`.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/function.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/* [class.default.ctor]/3: whether the default constructor of class c, implicit
   or defaulted, is trivial; one deleted on its first declaration counts too
   [ext:clang_type_traits] */
bool SemanticAnalysis::trivial_default_constructor(EntityIndex c) const
{
    return trivially_declared(c, ImplicitMember::DefaultConstructor);
}

/* whether default-initializing an object of class c calls no constructor:
   its default constructor is trivial and can be used anywhere */
bool SemanticAnalysis::constructs_nothing(EntityIndex c) const
{
    OwnedArray<EntityIndex> members;
    special_members(c, ImplicitMember::DefaultConstructor, members);
    return trivial_member(c, ImplicitMember::DefaultConstructor) &&
           (members.empty() ||
            entity_table[members[0]].access == Access::Public);
}

/* [class.copy.ctor]/11: whether each copy and move constructor of class c is
   trivial and can be used anywhere, so that a copy of an object of it copies
   its bytes, from a source that is not volatile */
bool SemanticAnalysis::copies_bytes(EntityIndex c) const
{
    OwnedArray<EntityIndex> members;
    special_members(c, ImplicitMember::CopyConstructor, members);
    special_members(c, ImplicitMember::MoveConstructor, members);
    bool bytes = trivial_member(c, ImplicitMember::CopyConstructor) &&
                 copies_from_const(c, ImplicitMember::CopyConstructor);
    for (EntityIndex f : members) {
        const Entity &x = entity_table[f];
        bytes &= x.trivial && !x.deleted && x.access == Access::Public;
    }
    return bytes;
}

/*
 * [class.dtor]/8: "A destructor is trivial if it is not user-provided and
 * if: the destructor is not virtual, all of the direct base classes of its
 * class have trivial destructors, and for all of the non-static data
 * members of its class that are of class type (or array thereof), each
 * such class has a trivial destructor."  Whether class c's is not: the
 * destructor found trivial when the class was completed is kept apart
 * (implicit_special_members).
 */
bool SemanticAnalysis::destroys(EntityIndex c) const
{
    return static_cast<bool>(class_of(c).destructor());
}

/* [class.temporary]/3: a class with a copy or move constructor that is not
   deleted, each of those trivial, and a trivial destructor: an object of it
   is passed as its bytes and destroyed by nothing */
bool SemanticAnalysis::trivial_class(EntityIndex c) const
{
    OwnedArray<EntityIndex> members;
    special_members(c, ImplicitMember::CopyConstructor, members);
    special_members(c, ImplicitMember::MoveConstructor, members);
    bool available = entity_table[c].bytewise_construction, trivial = true;
    for (EntityIndex f : members) {
        available |= !function_of(f).is_deleted();
        trivial &= function_of(f).is_deleted() || function_of(f).is_trivial();
    }
    return available && trivial && !destroys(c);
}

/*
 * [class.union]/4 Note 3: "Absent default member initializers, if any
 * non-static data member of a union has a non-trivial default
 * constructor, copy constructor, move constructor, copy assignment
 * operator, move assignment operator, or destructor, the corresponding
 * member function of the union must be user-provided or it will be
 * implicitly deleted for the union."  Whether class c has none of them
 * non-trivial.
 */
bool SemanticAnalysis::trivial_special_members(EntityIndex c) const
{
    OwnedArray<EntityIndex> members;
    for (ImplicitMember kind :
         {ImplicitMember::DefaultConstructor, ImplicitMember::CopyConstructor,
          ImplicitMember::MoveConstructor, ImplicitMember::CopyAssignment,
          ImplicitMember::MoveAssignment})
        special_members(c, kind, members);
    bool trivial = !class_of(c).is_dynamic() && !destroys(c);
    for (EntityIndex f : members)
        trivial &= function_of(f).is_trivial();
    return trivial;
}

} // namespace cplusplus
