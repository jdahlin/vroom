/* Symbol resolution: COMDAT groups, each object's definitions and references into the global table, duplicate checks and symbol finalisation. */
module;

#include <string.h>
#include <atomic>
#include <stddef.h>
#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* A group's members in a ring, for --gc-sections (lld nextInSectionGroup); a
 * group of one has none.
 * Relocation sections and others that are no input section stay out of it: the
 * marking stops at one and would not reach the members behind it. */
static void group_members_link(ld::Context *ctx, const ld::Object *o,
                               const uint32_t *w, uint64_t nword)
{
    uint32_t first = LD_NONE, last = LD_NONE;

    for (uint64_t k = 1; k < nword; k++) {
        uint32_t m = o->first_input_section + w[k];
        if (ctx->inputs.sections[m].kind == ld::LdSectionKindNone)
            continue;
        if (first == LD_NONE)
            first = m;
        else
            ctx->inputs.sections[last].next_group_member = m + 1;
        last = m;
    }
    if (last != first)
        ctx->inputs.sections[last].next_group_member = first + 1;
}

/* ---------------- symbol resolution ---------------- */

/* lld: the first COMDAT group of a signature (in file order) is kept; a later
 * one's members are dropped.  Their definitions still take part in resolution
 * (lld postParse); one that wins is demoted (ld_symbols_demote), and relocations
 * against it fail as lld's "refers to a symbol in a discarded section" */
void comdat_groups_deduplicate(ld::Context *ctx)
{
    common::Owned<common::unordered_set<common::StringKey>> signatures;

    for (uint32_t i = 0; i < ctx->inputs.objects.size(); i++) {
        ld::Object *o = ctx->inputs.objects[i];

        for (uint32_t s = 0; o->file_bytes && s < o->section_header_count;
             s++) {
            const ld::ElfSectionHeader *h = &o->section_headers[s];
            const auto *w = reinterpret_cast<const uint32_t *>(o->file_bytes +
                                                               h->sh_offset);

            if (h->sh_type != ld::ShtGroup)
                continue;
            ld::group_members_link(ctx, o, w, h->sh_size / 4);
            if (!(w[0] & 1)) /* GRP_COMDAT */
                continue;
            const char *name = o->string_table + o->symbols[h->sh_info].st_name;
            if (signatures.insert(ld::name_key(name)).second)
                continue;
            for (uint64_t k = 1; k < h->sh_size / 4; k++) {
                ld::InputSection *is =
                    &ctx->inputs.sections[o->first_input_section + w[k]];

                is->kind = ld::LdSectionKindNone;
                is->dropped = true;
            }
        }
    }
}

void object_symbols_resolve(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects[i];
    if (!o->file_bytes)
        return;
    for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
        const ld::ElfSymbol *y = &o->symbols[s];
        uint8_t bind = y->st_info >> 4;
        if (bind == ld::StbLocal) {
            ld::error_report(ctx, "%s: local symbol after sh_info", o->path);
            continue;
        }
        const char *name = o->string_table + y->st_name;
        if (strchr(name, '@')) [[unlikely]] {
            o->versioned = true;
            name = ld::resolved_name(ctx, name);
        }
        uint32_t g = ld::global_name_intern(ctx, name);
        o->global_slots[s - o->first_global_index] = g;
        ld::GlobalSymbol *gs = &ctx->symbols.globals[g];
        uint64_t k = ld::symbol_key(o->index, s);
        ld::atomic_u64_min(&gs->first_occurrence, k);
        ld::atomic_u8_min(
            &gs->visibility_rank,
            static_cast<uint8_t>(ld::visibility_rank(y->st_other)));
        if ((y->st_other & ld::StoAarch64VariantPcs) && !ctx->inputs.x86)
            gs->variant_pcs.store(ld::StoAarch64VariantPcs,
                                  std::memory_order_relaxed);
        if (y->st_shndx == ld::ShnCommon && ctx->options.relocatable)
            ld::error_report(ctx, "%s: common symbol %s not supported with -r",
                             o->path, o->string_table + y->st_name);
        else if (y->st_shndx == ld::ShnUndef) {
            if (bind != ld::StbWeak &&
                !std::atomic_load_explicit(&gs->strong_reference,
                                           std::memory_order_relaxed))
                std::atomic_store_explicit(&gs->strong_reference, 1,
                                           std::memory_order_relaxed);
        } else
            /* lld Symbol::compare: a strong definition beats a common one, which beats a weak one */
            ld::atomic_u64_min(
                &gs->definition,
                static_cast<uint64_t>(
                    bind == ld::StbWeak ? 2 : y->st_shndx == ld::ShnCommon)
                        << 62 |
                    k);
    }
}

void duplicate_symbols_check(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects[i];
    if (!o->file_bytes)
        return;
    for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
        const ld::ElfSymbol *y = &o->symbols[s];
        if (y->st_shndx == ld::ShnUndef || y->st_shndx == ld::ShnCommon ||
            (y->st_info >> 4) == ld::StbWeak)
            continue;
        /* a dropped COMDAT copy defines nothing twice (STB_GNU_UNIQUE symbols, which are not weak) */
        if (ld::symbol_is_in_section(y) &&
            ctx->inputs
                .sections[o->first_input_section + ld::symbol_section(o, y)]
                .dropped)
            continue;
        ld::GlobalSymbol *g =
            &ctx->symbols.globals[o->global_slots[s - o->first_global_index]];
        uint64_t d = ld::key_load(&g->definition);
        if ((d >> 62) == 0 && d != ld::symbol_key(o->index, s)) {
            ld::Object *first = ctx->inputs.objects[(d >> 32) & 0x3fffffff];
            /* .symver f, f@@V makes both f and f@@V: one symbol (lld's
               reportDuplicate) */
            const ld::ElfSymbol *other =
                &first->symbols[static_cast<uint32_t>(d)];
            if (first == o && (strstr(o->string_table + y->st_name, "@@") ||
                               strstr(o->string_table + other->st_name, "@@")))
                continue;
            ld::error_report(
                ctx,
                "duplicate symbol: %s\n>>> defined in %s\n>>> defined in %s",
                o->string_table + y->st_name, first->path, o->path);
        }
    }
}

/* fill state/value of every global from its winning definition */
void global_symbol_finish(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    uint32_t g = ctx->symbols.order[i];
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    s->visibility =
        ld::visibility_from_rank(ld::visibility_load(&s->visibility_rank));
    s->thunk = LD_NONE;
    uint64_t d = ld::key_load(&s->definition);
    if (s->state == ld::LdSymbolStateScript)
        return;
    if (d == UINT64_MAX) {
        s->state = ld::LdSymbolStateUndefined;
        s->object = LD_NONE;
        /* weak only if every reference is weak; type from the first one */
        if (s->strong_reference) {
            s->binding = ld::StbGlobal;
        } else {
            s->binding = ld::StbWeak;
        }
        uint64_t f = ld::key_load(&s->first_occurrence);
        if ((f >> 32) < ctx->inputs.objects.size()) {
            ld::Object *o = ctx->inputs.objects[f >> 32];
            const ld::ElfSymbol *y = &o->symbols[static_cast<uint32_t>(f)];
            s->type = y->st_info & 15;
        } else {
            s->binding = ld::StbGlobal;
        }
        const ld::DsoSym *ds = nullptr;
        /* a hidden or protected reference is to a definition in this link (lld Symbol::resolve) */
        if (!ctx->dso.dsos.empty() && !ctx->options.relocatable &&
            s->visibility == ld::StvDefault) {
            ds = ld::dso_lookup(ctx, ld::global_name(ctx, g));
        } else {
            ds = nullptr;
        }
        if (ds) {
            const ld::ElfSymbol *y = &ctx->dso.dsos[ds->dso]->dsym[ds->idx];
            s->dso1 = ds->dso + 1;
            s->dsym = ds->idx;
            s->type = y->st_info & 15;
            s->size = y->st_size;
            std::atomic_store_explicit(&ctx->dso.dsos[ds->dso]->used, true,
                                       std::memory_order_relaxed);
        }
        return;
    }
    uint32_t oi = (d >> 32) & 0x3fffffff, si = static_cast<uint32_t>(d);
    ld::Object *o = ctx->inputs.objects[oi];
    const ld::ElfSymbol *y = &o->symbols[si];
    s->state = ld::LdSymbolStateObject;
    s->object = oi;
    s->symbol_index = si;
    s->binding = y->st_info >> 4;
    s->type = y->st_info & 15;
    s->size = y->st_size;
    s->value = y->st_value;
    if (y->st_shndx == ld::ShnAbs || y->st_shndx == ld::ShnCommon) {
        s->input_section = LD_NONE;
    } else {
        s->input_section = o->first_input_section + ld::symbol_section(o, y);
    }
    s->common = y->st_shndx == ld::ShnCommon;
    if (s->common)
        s->type = ld::SttObject;
    else if (y->st_shndx > ld::ShnAbs && y->st_shndx != ld::ShnXindex)
        ld::error_report(ctx, "%s: unsupported section index for %s", o->path,
                         o->string_table + y->st_name);
}

} // namespace ld

} // extern "C++"
