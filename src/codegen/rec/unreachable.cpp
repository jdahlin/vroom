/* Discard records after a definite transfer, up to the next possible entry.
 * No CFG or allocation is needed: every label and opaque record starts a
 * conservatively reachable region, even when no direct branch names it.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

uint32_t record_unreachable_remove(void *records, uint32_t count, size_t stride,
                                   size_t op_offset, const uint8_t *flow,
                                   size_t nflow,
                                   void (*remap)(void *, uint32_t, uint32_t),
                                   void *ctx)
{
    auto *base = static_cast<unsigned char *>(records);
    uint32_t n = 0;
    bool live = true;

    for (uint32_t k = 0; k < count; k++) {
        const unsigned char *i = base + static_cast<size_t>(k) * stride;
        unsigned op = i[op_offset];
        unsigned kind = 0;
        if (op < nflow) {
            kind = flow[op];
        } else {
            kind = RecordFlowEntry;
        }

        if (remap)
            remap(ctx, k, n);
        /* Default/unknown classifications are entry barriers as well. */
        if (kind != RecordFlowNext && kind != RecordFlowStop)
            live = true;
        if (!live)
            continue;
        if (n != k)
            memcpy(base + static_cast<size_t>(n) * stride, i, stride);
        n++;
        if (kind == RecordFlowStop)
            live = false;
    }
    if (remap)
        remap(ctx, UINT32_MAX, n);
    return n;
}
} // namespace codegen

} // extern "C++"
