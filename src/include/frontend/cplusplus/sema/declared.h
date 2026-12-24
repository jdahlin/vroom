/*
 * sema/declared.h: the inline definitions of sema/declared-type.h.  Included
 * by sema.h.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H

namespace cplusplus::sema
{

inline const Entity &Node::entity() const
{
    return current_analysis().entity_table[id];
}
inline uint32_t Declared::name() const
{
    return entity().name;
}
inline Scope Declared::enclosing() const
{
    const SemanticAnalysis &analysis = current_analysis();
    return analysis.entity_table[id].enclosing;
}
inline QualifiedType Declared::type() const
{
    return entity().type;
}
inline Access Declared::access() const
{
    return entity().access;
}
inline bool Declared::defined() const
{
    return entity().defined;
}
inline DeclarationIndex Declared::first_declaration() const
{
    return entity().first_declaration;
}
inline Optional<Function> Declared::enclosing_function() const
{
    return current_analysis().function_or_none(
        cplusplus::enclosing_function(current_analysis().entity_table, id));
}
inline bool Declared::names_type() const
{
    const Entity::Kind k = entity().kind;
    return k == Entity::Kind::TypedefName || k == Entity::Kind::ClassType ||
           k == Entity::Kind::Enumeration;
}
inline bool Declared::unanalysed() const
{
    return entity().kind == Entity::Kind::None;
}
inline bool Declared::hides_type_name() const
{
    const Entity::Kind k = entity().kind;
    if (k == Entity::Kind::None && entity().held_by_template)
        /* the name of function templates (a name that is none of an
           entity of its own, [temp.over]/1) */
        return current_analysis().names_function_template(*this);
    return k == Entity::Kind::Variable || k == Entity::Kind::Function ||
           k == Entity::Kind::Enumerator;
}
inline NameOverlap Declared::overlap_with_enumerator() const
{
    if (hides_type_name() || entity().kind == Entity::Kind::StructuredBinding)
        return NameOverlap::Conflict;
    if (names_class_or_enumeration())
        return NameOverlap::Hidden;
    return NameOverlap::NotJudged;
}
inline Optional<Declared> Declared::hidden_type() const
{
    return current_analysis().declared_or_none(entity().details().hidden_type);
}
inline bool Declared::names_class_or_enumeration() const
{
    const Entity::Kind k = entity().kind;
    return k == Entity::Kind::ClassType || k == Entity::Kind::Enumeration;
}
inline bool Declared::excludes_enumeration_name() const
{
    const Entity::Kind k = entity().kind;
    return k == Entity::Kind::ClassType || k == Entity::Kind::NamespaceEntity ||
           k == Entity::Kind::TemplateEntity;
}
inline bool Declared::names_enumeration_through_typedef() const
{
    const QualifiedType named = type();
    return entity().kind == Entity::Kind::TypedefName &&
           current_analysis().type_table[named.unqualified()].kind ==
               Type::Kind::Enumeration;
}
inline bool Declared::names_other_kind_of_type() const
{
    const Entity::Kind k = entity().kind;
    if (k == Entity::Kind::ClassType || k == Entity::Kind::TemplateEntity)
        return true;
    if (k != Entity::Kind::TypedefName)
        return false;
    const Type::Kind named =
        current_analysis().type_table[type().unqualified()].kind;
    return named == Type::Kind::Fundamental || named == Type::Kind::ClassType ||
           named == Type::Kind::Pointer || named == Type::Kind::Array ||
           named == Type::Kind::Function ||
           named == Type::Kind::LvalueReference ||
           named == Type::Kind::RvalueReference ||
           named == Type::Kind::PointerToMember;
}
inline bool Declared::visible_local_class() const
{
    return cplusplus::visible_local_class(current_analysis().entity_table, id);
}
inline DeclarationIndex
Declared::next_declaration(DeclarationIndex declaration) const
{
    return current_analysis().entity_table.declaration(declaration).next;
}
inline SyntaxRef Declared::declaration_node(DeclarationIndex declaration) const
{
    return current_analysis().entity_table.declaration(declaration).node;
}
template <typename Handle> inline Entity &Declaring<Handle>::record() const
{
    return writer->entity_table[this->id];
}
template <typename Handle>
inline void Declaring<Handle>::declare_type(QualifiedType declared) const
{
    this->record().type = declared;
}
template <typename Handle>
inline void Declaring<Handle>::declare_access(Access declared) const
{
    this->record().access = declared;
}
template <typename Handle>
inline void Declaring<Handle>::declare_linkage(Entity::Linkage declared) const
{
    this->record().linkage_of_name = declared;
}
template <typename Handle> inline void Declaring<Handle>::define() const
{
    this->record().defined = true;
}
template <typename Handle>
inline void Declaring<Handle>::add_declaration(SyntaxRef node,
                                               bool after_definition) const
{
    writer->entity_table.add_declaration(this->id, node, after_definition);
}
template <typename Handle>
inline void Declaring<Handle>::bind_in(Scope scope) const
{
    writer->entity_table.bind(scope.index(), this->name(), this->id);
}
template <typename Handle>
inline void Declaring<Handle>::declare_hidden_type(Declared hidden) const
{
    writer->entity_table.set(this->record(), &EntityDetails::hidden_type,
                             hidden.index());
}

inline void
DeclaredDeclaration::declare_held_because(const char *subclause) const
{
    writer->entity_table.set(record(), &EntityDetails::held_because, subclause);
}
inline void DeclaredDeclaration::declare_hidden_type(EntityIndex hidden) const
{
    writer->entity_table.set(record(), &EntityDetails::hidden_type, hidden);
}
inline void DeclaredDeclaration::declare_next_overload(EntityIndex next) const
{
    writer->entity_table.set(record(), &EntityDetails::next_overload, next);
}
inline void
DeclaredDeclaration::declare_unnamed_type_linkage(bool unnamed) const
{
    record().unnamed_type_linkage = unnamed;
}
inline void DeclaredDeclaration::declare_linkage_name(uint32_t name) const
{
    writer->entity_table.set(record(), &EntityDetails::linkage_name, name);
}
inline void DeclaredDeclaration::declare_exceptions(
    const ExceptionSpecification &declared) const
{
    record().exceptions = declared;
}
inline void DeclaredDeclaration::declare_inline() const
{
    record().inline_ = true;
}
inline void DeclaredDeclaration::declare_constexpr(bool immediate) const
{
    record().constexpr_ = true;
    record().immediate = immediate;
}
inline void DeclaredDeclaration::declare_argument_bound(bool bound) const
{
    record().argument_bound = bound;
}
inline void DeclaredDeclaration::declare_automatic(bool automatic) const
{
    record().automatic = automatic;
}
inline void DeclaredDeclaration::declare_c_language_linkage() const
{
    writer->entity_table.give_c_linkage(id);
}
inline void DeclaredDeclaration::declare_held_by_template() const
{
    record().held_by_template = true;
}

} // namespace cplusplus::sema

/* the as_X and X_of of a kind of declaration, in that kind's header */
#define VCC_HANDLE_OF(Name, lower, condition)                                  \
    inline Optional<sema::Name> SemanticAnalysis::as_##lower(EntityIndex e)    \
        const                                                                  \
    {                                                                          \
        if (!e)                                                                \
            return {};                                                         \
        const Entity &x = entity_table[e];                                     \
        if (!(condition))                                                      \
            return {};                                                         \
        return sema::Name(sema::indexed, e);                                   \
    }                                                                          \
    inline sema::Name SemanticAnalysis::lower##_of(EntityIndex e) const        \
    {                                                                          \
        return as_##lower(e).value();                                          \
    }

#endif
