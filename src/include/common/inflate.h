/*
 * inflate.h: reading zlib's format (RFC 1950 and 1951).
 *
 * Purpose: compressed debug sections, whose size is known before they are read.
 * Boundary: a whole input to a whole output, in one call; it writes nothing.
 */
#ifndef VCC_COMMON_INFLATE_H
#define VCC_COMMON_INFLATE_H

#include <stdint.h>

#include "common/span.h"

namespace common
{

/* a byte of input gives at most this many: 258 for two bits */
inline constexpr uint64_t inflate_ratio_max = 1032;

/* false: `from` is damaged, or not `to`.size() bytes; `to` then has anything */
[[nodiscard]] bool zlib_decompress(VspanRange<const uint8_t> from,
                                   VspanRange<uint8_t> to);

} // namespace common
#endif
