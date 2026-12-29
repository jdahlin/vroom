/* Omit an x86 leaf frame only when no emitted operation depends on it.
   Fold the decision into the existing two-address traversal: no extra scan. */
module;

#include <stdint.h>

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

bool x64_framefree_candidate(CodegenContext *e)
{
    return e->unit->options->omit_frame_pointer &&
           !e->unit->cleanups_disabled && !e->x64_context->interrupt &&
           !e->walk_state->frame_offset &&
           e->walk_state->frame_alignment <= 16 &&
           !e->walk_state->stack_pointer_needed && !e->has_calls;
}

bool x64_framefree_record(CodegenContext *e, const Record *i)
{
    RecordEffects f = x64_record_effects(e, i);
    RecordRegisterMask frame = (UINT64_C(1) << Rbp) | (UINT64_C(1) << Rsp);

    /* Includes frame/return-address builtins, stack arguments, calls, stack
	   adjustments and opaque asm. Unknown opcodes have conservative effects.
	   Two-address expansion only adds moves among these same registers. */
    return !((f.used | f.defines) & frame) && !(f.flags & RecordEffectCall);
}

/* System V's 128 bytes below rsp are the function's own while it calls nothing, as clang's
 * -O0 uses them: a leaf whose locals fit there leaves rsp where the push of rbp put it, so
 * its prologue has no subq and its epilogue no movq %rbp, %rsp (a frame of no bytes too: rsp
 * is rbp already, Oscar's Rand).  Not with -mno-red-zone
 * (kernels, interrupt code), Windows, a realigned frame, or any record that moves rsp
 * (alloca, a call, a probe) or may (inline assembly). */
bool x64_frame_in_red_zone(CodegenContext *e, int64_t frame)
{
    X64LoweringContext *x = e->x64_context;
    constexpr int64_t red_zone_bytes = 128;

    if (frame < 0 || frame > red_zone_bytes || e->unit->options->no_red_zone ||
        x->winframe || x->interrupt || x->stack_pointer_frame ||
        x->frame_free || e->has_calls || e->walk_state->frame_alignment > 16)
        return false;
    for (uint32_t k = 0; k < x->record_count; k++) {
        RecordEffects f = x64_record_effects(e, &x->records[k]);

        if ((f.defines & (UINT64_C(1) << Rsp)) ||
            (f.flags & (RecordEffectCall | RecordEffectBarrier)))
            return false;
    }
    return true;
}
} // namespace codegen

} // extern "C++"
