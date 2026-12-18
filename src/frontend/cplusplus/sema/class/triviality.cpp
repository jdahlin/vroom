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

namespace cplusplus
{

/* [class.default.ctor]/3: whether the default constructor of class c, implicit
   or defaulted, is trivial; one deleted on its first declaration counts too
   [ext:clang_type_traits] */
bool SemanticAnalysis::trivial_default_constructor(sema::Class c) const
{
    return trivially_declared(c, ImplicitMember::DefaultConstructor);
}

bool sema::Class::constructs_nothing() const
{
    const SemanticAnalysis &analysis = current_analysis();
    OwnedArray<sema::Function> members;
    analysis.special_members(
        *this, SemanticAnalysis::ImplicitMember::DefaultConstructor, members);
    return analysis.trivial_member(
               *this, SemanticAnalysis::ImplicitMember::DefaultConstructor) &&
           (members.empty() ||
            analysis.entity_table[members[0]].access == Access::Public);
}

/* [class.copy.ctor]/11: whether each copy and move constructor of class c is
   trivial and can be used anywhere, so that a copy of an object of it copies
   its bytes, from a source that is not volatile */
bool SemanticAnalysis::copies_bytes(sema::Class c) const
{
    OwnedArray<sema::Function> members;
    special_members(c, ImplicitMember::CopyConstructor, members);
    special_members(c, ImplicitMember::MoveConstructor, members);
    bool bytes = trivial_member(c, ImplicitMember::CopyConstructor) &&
                 copies_from_const(c, ImplicitMember::CopyConstructor);
    for (sema::Function f : members) {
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
bool SemanticAnalysis::destroys(sema::Class c) const
{
    return static_cast<bool>(c.destructor());
}

/*
 * [impl.clang] (clang's code generation, not the standard's): a
 * constexpr destructor whose body is empty, of a class with no base and no
 * member that is destroyed, is no code: clang emits neither the function
 * nor a call of it, nor a global's registration with __cxa_atexit.
 */
bool SemanticAnalysis::elided_destructor(sema::Function d) const
{
    const Entity &x = entity_table[d];
    if (!x.constexpr_ || x.deleted || x.virtual_ ||
        x.special != Entity::SpecialMember::Destructor)
        return false;
    sema::Class cls = class_of(x.enclosing);
    if (cls.base_classes().begin() != cls.base_classes().end())
        return false;
    for (sema::Field field : cls.data_members()) {
        QualifiedType t = field.type();
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        if (type_table[t.unqualified()].kind == Type::Kind::ClassType &&
            destroys(class_of(type_table[t.unqualified()].entity)))
            return false;
    }
    for (DeclarationIndex k = x.first_declaration; k;
         k = entity_table.declaration(k).next) {
        auto definition =
            entity_table.declaration(k).node.function_definition();
        if (!definition)
            continue;
        auto body = definition.function_body();
        if (!body.plain())
            return false;
        /* (the braces and nothing between them) */
        uint32_t elements = 0;
        for (SyntaxElement e : body.compound_statement().elements()) {
            (void)e;
            elements++;
        }
        return elements == 2;
    }
    return false;
}

bool sema::Class::trivial() const
{
    const SemanticAnalysis &analysis = current_analysis();
    OwnedArray<sema::Function> members;
    analysis.special_members(
        *this, SemanticAnalysis::ImplicitMember::CopyConstructor, members);
    analysis.special_members(
        *this, SemanticAnalysis::ImplicitMember::MoveConstructor, members);
    bool available = entity().bytewise_construction, all_trivial = true;
    for (sema::Function f : members) {
        available |= !f.deleted();
        all_trivial &= f.deleted() || analysis.entity_table[f].trivial;
    }
    return available && all_trivial && !analysis.destroys(*this);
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
bool SemanticAnalysis::trivial_special_members(sema::Class c) const
{
    OwnedArray<sema::Function> members;
    for (ImplicitMember kind :
         {ImplicitMember::DefaultConstructor, ImplicitMember::CopyConstructor,
          ImplicitMember::MoveConstructor, ImplicitMember::CopyAssignment,
          ImplicitMember::MoveAssignment})
        special_members(c, kind, members);
    bool trivial = !c.dynamic() && !destroys(c);
    for (sema::Function f : members)
        trivial &= entity_table[f].trivial;
    return trivial;
}

} // namespace cplusplus
