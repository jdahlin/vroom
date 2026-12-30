/* --wrap=NAME: references to NAME are to __wrap_NAME, those to __real_NAME to NAME (as lld). */

module;

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

static const char *prefixed_name(const char *prefix, const char *name)
{
    const size_t size = strlen(prefix) + strlen(name) + 1;
    char *joined = static_cast<char *>(ld::region_alloc(size));
    snprintf(joined, size, "%s%s", prefix, name);
    return joined;
}

/* After the inputs were read in order: an archive's __wrap_NAME is taken when
   something names NAME, its NAME when something names __real_NAME */
void wrapped_symbols_extract(ld::Context *ctx)
{
    for (const char *name : ctx->options.wrapped) {
        if (!ctx->inputs.lazy_symbols.contains(ld::name_key(name)))
            continue;
        ld::lazy_name_reference(ctx, ld::prefixed_name("__wrap_", name));
        /* (looked up now: what defines __wrap_NAME may be what names it) */
        const char *real = ld::prefixed_name("__real_", name);
        if (ctx->inputs.lazy_symbols.contains(ld::name_key(real)))
            ld::lazy_name_reference(ctx, name);
    }
}

/* a wrapped name's three symbols; `real` may be LD_NONE */
struct WrappedSymbol {
    uint32_t symbol, wrap, real;
};

/* The names are resolved: every object's references are led to where --wrap
   says, also those of the object that defines NAME, whose definition keeps
   its name. */
void wrapped_symbols_redirect(ld::Context *ctx)
{
    ld::Vector<ld::WrappedSymbol> wrapped;
    for (const char *name : ctx->options.wrapped) {
        const uint32_t symbol = ld::global_name_find(ctx, name);
        if (symbol == LD_NONE)
            continue; /* nothing names it */
        bool again = false;
        for (const ld::WrappedSymbol &w : wrapped)
            again |= w.symbol == symbol;
        if (again)
            continue;
        const uint32_t wrap =
            ld::global_name_intern(ctx, ld::prefixed_name("__wrap_", name));
        const uint32_t real =
            ld::global_name_find(ctx, ld::prefixed_name("__real_", name));
        wrapped.push_back({.symbol = symbol, .wrap = wrap, .real = real});

        ld::GlobalSymbol *globals = ctx->symbols.globals;
        if (globals[symbol].strong_reference)
            globals[wrap].strong_reference = 1;
        globals[symbol].strong_reference = 0;
        /* (stored complemented: 0 is none) */
        globals[symbol].first_occurrence = 0;
        if (real != LD_NONE) {
            if (globals[real].strong_reference)
                globals[symbol].strong_reference = 1;
            globals[real].strong_reference = 0;
            globals[real].first_occurrence = 0;
        }
    }
    if (wrapped.empty())
        return;
    for (ld::Object *o : ctx->inputs.objects) {
        if (!o->file_bytes)
            continue;
        for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
            uint32_t &slot = o->global_slots[s - o->first_global_index];
            for (const ld::WrappedSymbol &w : wrapped) {
                if (slot == w.symbol)
                    slot = w.wrap;
                else if (slot == w.real)
                    slot = w.symbol;
                else
                    continue;
                ld::atomic_u64_min(&ctx->symbols.globals[slot].first_occurrence,
                                   ld::symbol_key(o->index, s));
                break;
            }
        }
    }
    /* what is defined and no longer named is still written */
    for (const ld::WrappedSymbol &w : wrapped) {
        ld::GlobalSymbol &symbol = ctx->symbols.globals[w.symbol];
        if (symbol.definition && !symbol.first_occurrence)
            ctx->symbols.script_inserted.push_back(w.symbol);
    }
}

} // namespace ld

} // extern "C++"
