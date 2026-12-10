/* The order of global symbols: first occurrence in file order, then script insertions. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* global order: first occurrence in file order, then script insertions */
VPRIV void global_order_build(ld::Context *ctx)
{
    ctx->symbols.order.n = 0;
    for (auto *object : ctx->inputs.objects) {
        ld::Object *o = object;
        if (!o->file_bytes)
            continue;
        for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
            uint32_t g = o->global_slots[s - o->first_global_index];
            if (ld::key_load(&ctx->symbols.globals[g].first_occurrence) ==
                ld::symbol_key(o->index, s))
                VVEC_PUSH(ctx->symbols.order, g, ld::region_alloc);
        }
    }
    for (uint32_t i = 0; i < ctx->symbols.script_inserted.n; i++)
        VVEC_PUSH(ctx->symbols.order, ctx->symbols.script_inserted.v[i],
                  ld::region_alloc);
}

} // namespace ld
