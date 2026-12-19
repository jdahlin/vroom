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
inline bool Declared::is_held_name() const
{
    return entity().kind == Entity::Kind::None;
}
inline bool Declared::is_enumerator() const
{
    return entity().kind == Entity::Kind::Enumerator;
}
inline bool Declared::is_enumeration() const
{
    return entity().kind == Entity::Kind::Enumeration;
}
inline bool Declared::is_class() const
{
    return entity().kind == Entity::Kind::ClassType;
}
inline bool Declared::is_typedef() const
{
    return entity().kind == Entity::Kind::TypedefName;
}
inline bool Declared::is_namespace() const
{
    return entity().kind == Entity::Kind::NamespaceEntity;
}
inline bool Declared::is_template() const
{
    return entity().kind == Entity::Kind::TemplateEntity;
}
inline bool Declared::hides_type_name() const
{
    const Entity::Kind k = entity().kind;
    return k == Entity::Kind::Variable || k == Entity::Kind::Function ||
           k == Entity::Kind::Enumerator;
}
inline Entity::Linkage Declared::linkage_of_name() const
{
    return entity().linkage_of_name;
}
inline Optional<Declared> Declared::hidden_type() const
{
    return current_analysis().declared_or_none(entity().details().hidden_type);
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
inline void Declaring<Handle>::declare_hidden_type(EntityIndex hidden) const
{
    writer->entity_table.set(this->record(), &EntityDetails::hidden_type,
                             hidden);
}
template <typename Handle>
inline void Declaring<Handle>::add_declaration(SyntaxRef node) const
{
    writer->entity_table.add_declaration(this->id, node);
}
template <typename Handle>
inline void Declaring<Handle>::bind_in(Scope scope) const
{
    writer->entity_table.bind(scope.index(), this->name(), this->id);
}

inline void
DeclaredDeclaration::declare_held_because(const char *subclause) const
{
    writer->entity_table.set(record(), &EntityDetails::held_because, subclause);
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
