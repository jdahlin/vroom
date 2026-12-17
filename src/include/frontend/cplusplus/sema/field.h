/*
 * sema/field.h: [class.mem]: non-static data members.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FIELD_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FIELD_H

namespace cplusplus::sema
{

/* [class.mem]: a non-static data member, or an unnamed bit-field */
class Field : public Declared
{
  public:
    Field() = default;
    friend bool operator==(Field a, Field b)
    {
        return a.id == b.id;
    }
    bool bit_field() const;
    /* [class.bit]/2: padding, and no member */
    bool unnamed_bit_field() const;
    bool mutable_member() const;
    /* [[no_unique_address]] */
    bool no_unique_address() const;
    /* [class.mem]: a default member initializer is written for it */
    bool has_default_initializer() const;

  private:
    friend struct DataMemberSteps;
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

inline bool Field::unnamed_bit_field() const
{
    return bit_field() && !name();
}
inline bool Field::no_unique_address() const
{
    return entity().no_unique_address;
}
inline bool Field::has_default_initializer() const
{
    return static_cast<bool>(entity().details().default_initializer);
}
inline bool Field::bit_field() const
{
    return entity().bit_field;
}
inline bool Field::mutable_member() const
{
    return entity().mutable_member;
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

VCC_HANDLE_OF(Field, field,
              x.kind == Entity::Kind::Variable && x.nonstatic_member)
#undef VCC_HANDLE_OF

} // namespace cplusplus

#endif
