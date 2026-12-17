/*
 * sema/pack.h: [temp.variadic]: packs.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_PACK_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_PACK_H

namespace cplusplus::sema
{

/* [temp.variadic]: a pack with its elements */
class Pack : public Declared
{
  public:
    Pack() = default;
    friend bool operator==(Pack a, Pack b)
    {
        return a.id == b.id;
    }
    uint32_t size() const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

class PackDeclaration : public Declaring<Pack>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

inline uint32_t Pack::size() const
{
    return entity().member_count;
}

} // namespace cplusplus::sema

namespace cplusplus
{

#define VCC_HANDLE_OF(Name, lower, condition)                                  \
    inline Optional<sema::Name> SemanticAnalysis::as_##lower(EntityIndex e)    \
        const                                                                  \
    {                                                                          \
        if (!e)                                                                \
            return {};                                                         \
        const Entity &x = entity_table[e];                                     \
        if (!(condition))                                                      \
            return {};                                                         \
        return sema::Name(*this, e);                                           \
    }                                                                          \
    inline sema::Name SemanticAnalysis::lower##_of(EntityIndex e) const        \
    {                                                                          \
        return as_##lower(e).value();                                          \
    }

VCC_HANDLE_OF(Pack, pack, x.kind == Entity::Kind::Pack)
#undef VCC_HANDLE_OF

inline sema::PackDeclaration SemanticAnalysis::new_pack(uint32_t name,
                                                        sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Pack, name, scope)};
}

} // namespace cplusplus

#endif
