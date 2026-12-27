/* unwind-info.h: __TEXT,__unwind_info of a linked image, built from its functions' compact unwind
 * encodings.  A plain function of its arguments: any thread, no state. */
#pragma once
#include "common/buffer.h"
#include "common/vector.h"
#include <stdint.h>

namespace ld
{

/* encodings (UNWIND_ARM64_*, UNWIND_HAS_LSDA, UNWIND_PERSONALITY_MASK) */
inline constexpr uint32_t UnwindModeMask = 0x0f000000;
inline constexpr uint32_t UnwindModeDwarf =
    0x03000000; /* | the FDE's offset in __eh_frame */
inline constexpr uint32_t UnwindDwarfOffsetMask = 0x00ffffff;
inline constexpr uint32_t UnwindHasLsda = 0x40000000;
inline constexpr uint32_t UnwindPersonalityShift = 28;
inline constexpr uint32_t UnwindPersonalitiesMax = 3;

/* where one encoding starts to hold.  Offsets are from the image's base */
struct UnwindRange {
    uint32_t function;
    uint32_t encoding; /* 0: no unwind information */
    uint32_t lsda;     /* 0: none */
};

/* the bytes unwind_info_append writes, which only the counts decide */
uint64_t unwind_info_size(uint32_t ranges, uint32_t lsdas,
                          uint32_t personalities);

/* ranges: in the order of their functions; end: the last one's end;
   personalities: the offsets of the GOT slots, by the encodings' index - 1 */
void unwind_info_append(common::Buffer *out,
                        const common::vector<UnwindRange> &ranges, uint32_t end,
                        const common::vector<uint32_t> &personalities);

} // namespace ld
