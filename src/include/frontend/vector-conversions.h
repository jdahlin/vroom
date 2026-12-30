/* vector-conversions.h: which implicit conversions there are from one vector
   type to another of the same size, for both front ends
   (-flax-vector-conversions=) */
#ifndef VCC_FRONTEND_VECTOR_CONVERSIONS_H
#define VCC_FRONTEND_VECTOR_CONVERSIONS_H

#include <stdint.h>

namespace frontend
{

enum class VectorConversions : uint32_t {
    All,
    Integer, /* between vectors of integers */
    None     /* only where the element type and the lanes are the same */
};

} // namespace frontend

#endif
