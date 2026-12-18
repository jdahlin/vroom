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
    return analysis.scope_at(analysis.entity_table[id].enclosing);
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
inline uint32_t Declared::first_declaration() const
{
    return entity().first_declaration;
}
inline uint32_t Declared::next_declaration(uint32_t declaration) const
{
    return current_analysis().entity_table.declaration(declaration).next;
}
inline SyntaxRef Declared::declaration_node(uint32_t declaration) const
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

inline void
DeclaredDeclaration::declare_held_because(const char *subclause) const
{
    writer->entity_table.set(record(), &EntityDetails::held_because, subclause);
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
