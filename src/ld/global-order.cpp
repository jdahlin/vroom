/* The order of global symbols: first occurrence in file order, then script insertions. */
module;

#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* global order: first occurrence in file order, then script insertions */
void global_order_build(ld::Context *ctx)
{
    ctx->symbols.order.clear();
    for (auto *object : ctx->inputs.objects) {
        ld::Object *o = object;
        if (!o->file_bytes)
            continue;
        for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
            uint32_t g = o->global_slots[s - o->first_global_index];
            if (ld::key_load(&ctx->symbols.globals[g].first_occurrence) ==
                ld::symbol_key(o->index, s))
                ctx->symbols.order.push_back(g);
        }
    }
    for (uint32_t i = 0; i < ctx->symbols.script_inserted.size(); i++)
        ctx->symbols.order.push_back(ctx->symbols.script_inserted[i]);
}

} // namespace ld

} // extern "C++"
