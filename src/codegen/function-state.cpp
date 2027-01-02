/*
 * function-state.cpp: what the targets' lowerings of one function share: its frame and labels (FunctionState).
 */
module;

#include <algorithm>
#include <stdint.h>
#include <stdlib.h>
#include "common/bytes.h"
#include "common/fail.h"

module codegen;

import :internal;
import :function;

extern "C++" {

namespace codegen
{

FunctionState *function_state_get(CodegenContext *e)
{
    if (!e->function_state) {
        e->function_state =
            static_cast<FunctionState *>(calloc(1, sizeof(FunctionState)));
        if (!e->function_state)
            common::out_of_memory();
    }
    return e->function_state;
}

void function_state_free(CodegenContext *e)
{
    FunctionState *state = e->function_state;
    if (!state)
        return;
    state->call_sites.release();
    state->eh_pad.release();
    state->eh_action.release();
    state->eh_lsda.release();
    free(state);
    e->function_state = nullptr;
}

/* `size` bytes of the frame, for the whole function: their offset from its base, which is negative */
int64_t frame_slot_make(CodegenContext *e, uint64_t size, uint32_t align)
{
    FunctionState *state = e->function_state;
    align = std::max<uint32_t>(align, 1);
    /* (with room for the rounding here and the prologue's) */
    const uint64_t limit = static_cast<uint64_t>(INT64_MAX) - align - 15;
    if (static_cast<uint64_t>(state->frame_offset) > limit ||
        size > limit - static_cast<uint64_t>(state->frame_offset))
        codegen_fatal_report(e, e->current_location, "frame too large");
    state->frame_offset = common::align_up_power(
        state->frame_offset + static_cast<int64_t>(size), align);
    common::keep_max(state->frame_alignment, align);
    return -state->frame_offset;
}

uint32_t function_label_new(CodegenContext *e)
{
    return ++e->function_state->label_count;
}

} // namespace codegen

} // extern "C++"
