/*
 * sema/field.h: [class.mem]: non-static data members.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FIELD_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FIELD_H

namespace cplusplus::sema
{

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

VCC_HANDLE_OF(Field, field,
              x.kind == Entity::Kind::Variable && x.nonstatic_member)

} // namespace cplusplus

#endif
