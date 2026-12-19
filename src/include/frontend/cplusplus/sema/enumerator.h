/*
 * sema/enumerator.h: [dcl.enum]: enumerators.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_H

namespace cplusplus::sema
{

inline uint64_t Enumerator::value() const
{
    return entity().value;
}
inline Constness Enumerator::usable() const
{
    return entity().usable;
}

} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(Enumerator, enumerator, x.kind == Entity::Kind::Enumerator)

} // namespace cplusplus

#endif
