/* Symbol resolution: COMDAT groups, each object's definitions and references into the global table, duplicate checks and symbol finalisation. */

#include "ld-internal.h"

/* A group's members in a ring, for --gc-sections (lld nextInSectionGroup).
 * Relocation sections and others that are no input section stay out of it: the
 * marking stops at one and would not reach the members behind it. */
static void ld_group_members_link(struct ld_context *ctx, const ld_object *o,
                                  const uint32_t *w, uint64_t nword)
{
    uint32_t first = LD_NONE, last = LD_NONE;

    for (uint64_t k = 1; k < nword; k++) {
        uint32_t m = o->first_input_section + w[k];
        if (ctx->inputs.sections.v[m].kind == LD_SECTION_KIND_NONE)
            continue;
        if (first == LD_NONE)
            first = m;
        else
            ctx->inputs.sections.v[last].next_group_member = m + 1;
        last = m;
    }
    if (last != LD_NONE)
        ctx->inputs.sections.v[last].next_group_member = first + 1;
}

/* ---------------- symbol resolution ---------------- */

/* lld: the first COMDAT group of a signature (in file order) is kept; a later
 * one's members are dropped.  Their definitions still take part in resolution
 * (lld postParse); one that wins is demoted (ld_symbols_demote), and relocations
 * against it fail as lld's "refers to a symbol in a discarded section" */
VPRIV void ld_comdat_groups_deduplicate(struct ld_context *ctx)
{
    struct {
        const char *name;
        uint32_t h;
    } *tab = nullptr;
    uint32_t mask = 0, n = 0;

    for (uint32_t i = 0; i < ctx->inputs.objects.n; i++) {
        ld_object *o = ctx->inputs.objects.v[i];

        for (uint32_t s = 0; o->file_bytes && s < o->section_header_count;
             s++) {
            const elf_section_header *h = &o->section_headers[s];
            const uint32_t *w = reinterpret_cast<const uint32_t *>(
                o->file_bytes + h->sh_offset);

            if (h->sh_type != SHT_GROUP)
                continue;
            ld_group_members_link(ctx, o, w, h->sh_size / 4);
            if (!(w[0] & 1)) /* GRP_COMDAT */
                continue;
            const char *name = o->string_table + o->symbols[h->sh_info].st_name;
            uint32_t len = static_cast<uint32_t>(strlen(name)),
                     hh = ld_name_hash(name, len);

            if (!tab || (n + 1) * 2 > mask) {
                uint32_t m = tab ? (mask + 1) * 2 : 1024;
                __typeof__(tab) nt =
                    static_cast<__typeof__(nt)>(calloc(m, sizeof *tab));

                for (uint32_t k = 0; tab && k <= mask; k++)
                    if (tab[k].name) {
                        uint32_t j = tab[k].h & (m - 1);

                        while (nt[j].name)
                            j = (j + 1) & (m - 1);
                        nt[j] = tab[k];
                    }
                free(tab);
                tab = nt;
                mask = m - 1;
            }
            uint32_t j = hh & mask;
            bool seen = false;

            for (; tab[j].name; j = (j + 1) & mask)
                if (tab[j].h == hh && !strcmp(tab[j].name, name)) {
                    seen = true;
                    break;
                }
            if (!seen) {
                tab[j].name = name;
                tab[j].h = hh;
                n++;
                continue;
            }
            for (uint64_t k = 1; k < h->sh_size / 4; k++) {
                ld_input_section *is =
                    &ctx->inputs.sections.v[o->first_input_section + w[k]];

                is->kind = LD_SECTION_KIND_NONE;
                is->dropped = true;
            }
        }
    }
    free(tab);
}

VPRIV void ld_object_symbols_resolve(void *arg, size_t i)
{
    struct ld_context *ctx = static_cast<struct ld_context *>(arg);
    ld_object *o = ctx->inputs.objects.v[i];
    if (!o->file_bytes)
        return;
    for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
        const elf_symbol *y = &o->symbols[s];
        uint8_t bind = y->st_info >> 4;
        if (bind == STB_LOCAL) {
            ld_error_report(ctx, "%s: local symbol after sh_info", o->path);
            continue;
        }
        uint32_t g = ld_global_name_intern(ctx, o->string_table + y->st_name);
        o->global_slots[s - o->first_global_index] = g;
        ld_global_symbol *gs = &ctx->symbols.globals[g];
        uint64_t k = ld_symbol_key(o->index, s);
        ld_atomic_u64_min(&gs->first_occurrence, k);
        ld_atomic_u8_min(&gs->visibility_rank,
                         static_cast<uint8_t>(ld_visibility_rank(y->st_other)));
        if (y->st_shndx == SHN_COMMON && ctx->options.relocatable)
            ld_error_report(ctx, "%s: common symbol %s not supported with -r",
                            o->path, o->string_table + y->st_name);
        else if (y->st_shndx == SHN_UNDEF) {
            if (bind != STB_WEAK && !atomic_load_explicit(&gs->strong_reference,
                                                          memory_order_relaxed))
                atomic_store_explicit(&gs->strong_reference, 1,
                                      memory_order_relaxed);
        } else
            /* lld Symbol::compare: a strong definition beats a common one, which beats a weak one */
            ld_atomic_u64_min(
                &gs->definition,
                static_cast<uint64_t>(
                    bind == STB_WEAK ? 2 : y->st_shndx == SHN_COMMON)
                        << 62 |
                    k);
    }
}

VPRIV void ld_duplicate_symbols_check(void *arg, size_t i)
{
    struct ld_context *ctx = static_cast<struct ld_context *>(arg);
    ld_object *o = ctx->inputs.objects.v[i];
    if (!o->file_bytes)
        return;
    for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
        const elf_symbol *y = &o->symbols[s];
        if (y->st_shndx == SHN_UNDEF || y->st_shndx == SHN_COMMON ||
            (y->st_info >> 4) == STB_WEAK)
            continue;
        ld_global_symbol *g =
            &ctx->symbols.globals[o->global_slots[s - o->first_global_index]];
        uint64_t d = ld_key_load(&g->definition);
        if ((d >> 62) == 0 && d != ld_symbol_key(o->index, s)) {
            ld_object *first = ctx->inputs.objects.v[(d >> 32) & 0x3fffffff];
            ld_error_report(
                ctx,
                "duplicate symbol: %s\n>>> defined in %s\n>>> defined in %s",
                o->string_table + y->st_name, first->path, o->path);
        }
    }
}

/* fill state/value of every global from its winning definition */
VPRIV void ld_global_symbol_finish(void *arg, size_t i)
{
    struct ld_context *ctx = static_cast<struct ld_context *>(arg);
    uint32_t g = ctx->symbols.order.v[i];
    ld_global_symbol *s = &ctx->symbols.globals[g];
    s->visibility =
        ld_visibility_from_rank(ld_visibility_load(&s->visibility_rank));
    s->thunk = LD_NONE;
    uint64_t d = ld_key_load(&s->definition);
    if (s->state == LD_SYMBOL_STATE_SCRIPT)
        return;
    if (d == UINT64_MAX) {
        s->state = LD_SYMBOL_STATE_UNDEFINED;
        s->object = LD_NONE;
        /* weak only if every reference is weak; type from the first one */
        s->binding = s->strong_reference ? STB_GLOBAL : STB_WEAK;
        uint64_t f = ld_key_load(&s->first_occurrence);
        if ((f >> 32) < ctx->inputs.objects.n) {
            ld_object *o = ctx->inputs.objects.v[f >> 32];
            const elf_symbol *y = &o->symbols[static_cast<uint32_t>(f)];
            s->type = y->st_info & 15;
        } else {
            s->binding = STB_GLOBAL;
        }
        const DsoSym *ds = ctx->dso.dsos.n && !ctx->options.relocatable
                               ? ld_dso_lookup(ctx, ld_global_name(ctx, g))
                               : nullptr;
        if (ds) {
            const elf_symbol *y = &ctx->dso.dsos.v[ds->dso]->dsym[ds->idx];
            s->dso1 = ds->dso + 1;
            s->dsym = ds->idx;
            s->type = y->st_info & 15;
            s->size = y->st_size;
            atomic_store_explicit(&ctx->dso.dsos.v[ds->dso]->used, true,
                                  memory_order_relaxed);
        }
        return;
    }
    uint32_t oi = (d >> 32) & 0x3fffffff, si = static_cast<uint32_t>(d);
    ld_object *o = ctx->inputs.objects.v[oi];
    const elf_symbol *y = &o->symbols[si];
    s->state = LD_SYMBOL_STATE_OBJECT;
    s->object = oi;
    s->symbol_index = si;
    s->binding = y->st_info >> 4;
    s->type = y->st_info & 15;
    s->size = y->st_size;
    s->value = y->st_value;
    s->input_section = y->st_shndx == SHN_ABS || y->st_shndx == SHN_COMMON
                           ? LD_NONE
                           : o->first_input_section + y->st_shndx;
    s->common = y->st_shndx == SHN_COMMON;
    if (s->common)
        s->type = STT_OBJECT;
    else if (y->st_shndx >= SHN_ABS && y->st_shndx != SHN_ABS)
        ld_error_report(ctx, "%s: unsupported section index for %s", o->path,
                        o->string_table + y->st_name);
}
