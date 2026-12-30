/* lld's replaceCommonSymbols: a NOBITS section per common symbol. */
module;

#include <algorithm>
#include <atomic>
#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* lld replaceCommonSymbols: each common symbol one NOBITS "COMMON" section
 * (after every file's sections), of the largest size and alignment among its
 * commons, in the first file with that size; placed in the order of the files
 * that have commons, each file's globals in order, at the first mention.
 * A shared object's definition of the name counts for the size: the loader
 * gives the object the executable's */
void common_symbols_replace(ld::Context *ctx)
{
    bool any = false;

    for (uint32_t g = 0; g < std::atomic_load(&ctx->symbols.count) && !any; g++)
        any = ctx->symbols.globals[g].common &&
              ctx->symbols.globals[g].state == ld::LdSymbolStateObject;
    if (!any)
        return;
    for (uint32_t g = 0; g < std::atomic_load(&ctx->symbols.count); g++)
        if (ctx->symbols.globals[g].common &&
            ctx->symbols.globals[g].state == ld::LdSymbolStateObject)
            ctx->symbols.globals[g].size = 0, ctx->symbols.globals[g].value = 1,
            ctx->symbols.globals[g].object = LD_NONE;
    for (uint32_t i = 0; i < ctx->inputs.real_object_count; i++) {
        ld::Object *o = ctx->inputs.objects[i];

        for (uint32_t k = o->file_bytes ? o->first_global_index : 0;
             o->file_bytes && k < o->symbol_count; k++) {
            const ld::ElfSymbol *y = &o->symbols[k];
            ld::GlobalSymbol *s =
                &ctx->symbols
                     .globals[o->global_slots[k - o->first_global_index]];

            if (y->st_shndx != ld::ShnCommon || !s->common ||
                s->state != ld::LdSymbolStateObject)
                continue;
            s->value = std::max(y->st_value,
                                s->value); /* the alignment, until placed */
            if (s->object == LD_NONE || y->st_size > s->size)
                s->object = i, s->symbol_index = k, s->size = y->st_size;
        }
    }
    for (const ld::Dso *so : ctx->dso.dsos)
        for (uint32_t k = 1; k < so->ndsym; k++) {
            if (!ld::dso_sym_def(so, k))
                continue;
            uint32_t g =
                ld::global_name_find(ctx, so->dstr + so->dsym[k].st_name);
            if (g != LD_NONE && ctx->symbols.globals[g].common &&
                ctx->symbols.globals[g].state == ld::LdSymbolStateObject)
                ctx->symbols.globals[g].size =
                    std::max(so->dsym[k].st_size, ctx->symbols.globals[g].size);
        }
    for (uint32_t i = 0; i < ctx->inputs.real_object_count; i++) {
        ld::Object *o = ctx->inputs.objects[i];
        bool has = false;

        for (uint32_t k = o->file_bytes ? o->first_global_index : 0;
             o->file_bytes && k < o->symbol_count && !has; k++)
            has = o->symbols[k].st_shndx == ld::ShnCommon;
        /* every global the file names, references too, in its order */
        for (uint32_t k = o->first_global_index; has && k < o->symbol_count;
             k++) {
            ld::GlobalSymbol *s =
                &ctx->symbols
                     .globals[o->global_slots[k - o->first_global_index]];

            if (!s->common || s->state != ld::LdSymbolStateObject ||
                s->input_section != LD_NONE)
                continue;
            uint32_t align = 0;
            if (s->value) {
                align = static_cast<uint32_t>(s->value);
            } else {
                align = 1;
            }
            uint32_t is = ld::input_section_create(
                ctx, "COMMON", ld::LdSectionKindNormal, ld::ShtNobits,
                ld::ShfAlloc | ld::ShfWrite, align);

            ctx->inputs.sections[is].size = s->size;
            ctx->inputs.sections[is].object = s->object;
            s->input_section = is;
            s->value = 0;
        }
    }
}

} // namespace ld

} // extern "C++"
