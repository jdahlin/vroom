/* Remove an unconditional jump when its destination labels the next instruction.
 * Records remain opaque: arm64's ins and x86's rec are distinct C types.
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

namespace
{
static constexpr uint32_t dropped_jump =
    UINT32_MAX; /* the label of one that goes */

struct RecordView {
    unsigned char *base;
    const RecordLayout *layout;

    unsigned char *at(uint32_t k) const
    {
        return base + static_cast<size_t>(k) * layout->stride;
    }
    uint8_t op(uint32_t k) const
    {
        return at(k)[layout->op_offset];
    }
    uint32_t label(uint32_t k) const
    {
        uint32_t label = 0;

        memcpy(&label, at(k) + layout->label_offset, sizeof(label));
        return label;
    }
    bool is_dropped(uint32_t k) const
    {
        return op(k) == layout->jump_op && label(k) == dropped_jump;
    }
};
} // namespace

uint32_t record_fallthrough_drop(void *records, uint32_t count,
                                 const RecordLayout *layout,
                                 void (*remap)(void *, uint32_t, uint32_t),
                                 void *ctx)
{
    const RecordView view{.base = static_cast<unsigned char *>(records),
                          .layout = layout};
    uint32_t n = 0;

    /* From the end: a jump over one that goes (an edge's block without moves) goes too.  Only
     * labels and such jumps can be crossed; raw asm, named labels and every other record stop
     * the search.
     */
    for (uint32_t k = count; k-- > 0;) {
        if (view.op(k) != layout->jump_op)
            continue;
        const uint32_t target = view.label(k);

        for (uint32_t j = k + 1; j < count; j++) {
            if (view.is_dropped(j))
                continue;
            if (view.op(j) != layout->label_op)
                break;
            if (view.label(j) == target) {
                memcpy(view.at(k) + layout->label_offset, &dropped_jump,
                       sizeof(dropped_jump));
                break;
            }
        }
    }
    for (uint32_t k = 0; k < count; k++) {
        if (remap)
            remap(ctx, k, n);
        if (view.is_dropped(k))
            continue;
        if (n != k)
            memcpy(view.at(n), view.at(k), layout->stride);
        n++;
    }
    if (remap)
        remap(ctx, UINT32_MAX, n);
    return n;
}
} // namespace codegen

} // extern "C++"
