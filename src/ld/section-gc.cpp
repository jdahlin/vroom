/* --gc-sections as lld's MarkLive. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* --gc-sections as lld's MarkLive: roots are the entry symbol, KEEP, SHF_GNU_RETAIN,
 * init/fini/preinit arrays, notes outside groups,
 * .ctors/.dtors/.init/.fini/.jcr, and the exported definitions (-shared, --export-dynamic,
 * or named by a shared object or --dynamic-list);
 * relocations, SHF_LINK_ORDER and section groups propagate liveness; a
 * __start_X/__stop_X reference keeps nothing (lld's default -z start-stop-gc).
 * Non-allocated sections outside groups are kept, and nothing for their sake: debug
 * information names every function */
VPRIV void sections_garbage_collect(ld::Context *ctx, const char *entry)
{
    auto *live = static_cast<uint8_t *>(calloc(ctx->inputs.sections.size(), 1));
    uint32_t *work = static_cast<uint32_t *>(
                 malloc(ctx->inputs.sections.size() * sizeof(uint32_t))),
             nw = 0;
    /* the undefined symbols that something kept refers to */
    uint32_t symbol_count = std::atomic_load(&ctx->symbols.count);
    auto *referenced = static_cast<uint8_t *>(
        common::allocated(calloc(size_t{symbol_count} + 1, 1)));
#define LD_SECTION_GARBAGE_MARK(x)                                             \
    do {                                                                       \
        uint32_t m_ = (x);                                                     \
        if (m_ < ctx->inputs.sections.size() && !live[m_] &&                   \
            ctx->inputs.sections[m_].kind != ld::LdSectionKindNone) {          \
            live[m_] = 1;                                                      \
            work[nw++] = m_;                                                   \
        }                                                                      \
    } while (0)

    for (uint32_t i = 0; i < ctx->inputs.sections.size(); i++) {
        ld::InputSection *is = &ctx->inputs.sections[i];

        if (is->kind == ld::LdSectionKindNone || is->object == LD_NONE)
            continue;
        if (ld::eh_frame_is_input(ctx, is)) {
            /* lld MarkLive::scanEhFrameSection: kept, but its relocations do not
			 * keep the functions; a CIE's (the personality) keep their targets, an
			 * FDE's only outside code and section groups (an LSDA) */
            common::vector<ld::EhFrameRecord> rec =
                ld::eh_frame_records_split(ctx, i);
            const ld::Object *o = ctx->inputs.objects[is->object];

            live[i] = 1;
            for (const ld::EhFrameRecord &record : rec)
                for (uint32_t k = record.first_relocation;
                     k < record.end_relocation; k++) {
                    uint32_t y = ctx->inputs.sections[i].rela[k].r_info >> 32;
                    if (y >= o->first_global_index)
                        referenced[o->global_slots[y - o->first_global_index]] =
                            1;
                    uint32_t t = ld::relocation_symbol_input_section(ctx, o, y);

                    if (t == LD_NONE)
                        continue;
                    if (!record.is_cie &&
                        ((ctx->inputs.sections[t].flags & ld::ShfExecinstr) ||
                         ctx->inputs.sections[t].next_group_member))
                        continue;
                    LD_SECTION_GARBAGE_MARK(t);
                }
            rec.release();
            continue;
        }
        const char *n = is->name;
        uint32_t d = ld::input_section_description_match(ctx, n);
        if (!(is->flags & (ld::ShfAlloc | 0x200000 | 0x80)) &&
            !is->next_group_member) {
            live[i] = 1;
            continue;
        }
        bool root = (is->flags & 0x200000) /* SHF_GNU_RETAIN */ ||
                    is->type == ld::ShtInitArray ||
                    is->type == ld::ShtFiniArray ||
                    is->type == ld::ShtPreinitArray ||
                    (is->type == ld::ShtNote && !is->next_group_member) ||
                    !strncmp(n, ".ctors", 6) || !strncmp(n, ".dtors", 6) ||
                    !strncmp(n, ".init", 5) || !strncmp(n, ".fini", 5) ||
                    !strncmp(n, ".jcr", 4) ||
                    (d != LD_NONE && ctx->script.input_descriptions[d].keep);

        if (root)
            LD_SECTION_GARBAGE_MARK(i);
    }
    uint32_t eg = ld::global_name_find(ctx, entry);

    if (eg != LD_NONE &&
        ctx->symbols.globals[eg].state == ld::LdSymbolStateObject)
        LD_SECTION_GARBAGE_MARK(ctx->symbols.globals[eg].input_section);
    /* lld's isExported: every default or protected definition under -shared or
       --export-dynamic (-rdynamic: V8's PartitionAlloc calloc and memalign, which
       nothing in the executable calls but glibc's own calls reach), and in an
       executable one that a shared object's undefined symbol names; none that
       the version script makes local */
    bool export_all = ctx->options.shared || ctx->options.export_dynamic;
    for (uint32_t g = 0;
         export_all && g < std::atomic_load(&ctx->symbols.count); g++)
        if (ctx->symbols.globals[g].state == ld::LdSymbolStateObject &&
            !ld::global_symbol_is_local(ctx, g))
            LD_SECTION_GARBAGE_MARK(ctx->symbols.globals[g].input_section);
    for (uint32_t d = 0; !export_all && d < ctx->dso.dsos.size(); d++) {
        const ld::Dso *so = ctx->dso.dsos[d];

        for (uint32_t k = 1; k < so->ndsym; k++) {
            if (so->dsym[k].st_shndx != ld::ShnUndef)
                continue;
            uint32_t g =
                ld::global_name_find(ctx, so->dstr + so->dsym[k].st_name);

            if (g != LD_NONE &&
                ctx->symbols.globals[g].state == ld::LdSymbolStateObject &&
                !ld::global_symbol_is_local(ctx, g))
                LD_SECTION_GARBAGE_MARK(ctx->symbols.globals[g].input_section);
        }
    }
    auto *listed = static_cast<uint8_t *>(
        common::allocated(calloc(size_t{symbol_count} + 1, 1)));
    ld::dynamic_list_match(ctx, listed);
    for (uint32_t g = 0; g < symbol_count; g++)
        if (listed[g] && !ld::global_symbol_is_local(ctx, g))
            LD_SECTION_GARBAGE_MARK(ctx->symbols.globals[g].input_section);
    free(listed);
    for (bool again = true; again;) {
        while (nw) {
            ld::InputSection *is = &ctx->inputs.sections[work[--nw]];
            ld::Object *o = ctx->inputs.objects[is->object];

            for (const auto &rela : is->rela_range()) {
                uint32_t y = rela.r_info >> 32;

                if (!y)
                    continue;
                if (y >= o->first_global_index) {
                    uint32_t g = o->global_slots[y - o->first_global_index];
                    ld::GlobalSymbol *gs = &ctx->symbols.globals[g];
                    referenced[g] = 1;

                    if (gs->state == ld::LdSymbolStateObject)
                        LD_SECTION_GARBAGE_MARK(gs->input_section);
                } else if (o->symbols[y].st_shndx &&
                           o->symbols[y].st_shndx < 0xff00)
                    LD_SECTION_GARBAGE_MARK(o->first_input_section +
                                            o->symbols[y].st_shndx);
            }
            if (is->next_group_member)
                LD_SECTION_GARBAGE_MARK(is->next_group_member - 1);
        }
        /* SHF_LINK_ORDER: live when the section it links to is */
        again = false;
        for (uint32_t i = 0; i < ctx->inputs.sections.size(); i++) {
            ld::InputSection *is = &ctx->inputs.sections[i];

            if (live[i] || is->kind == ld::LdSectionKindNone ||
                is->object == LD_NONE || !(is->flags & 0x80))
                continue;
            const ld::Object *o = ctx->inputs.objects[is->object];
            uint32_t l = o->section_headers[is->section_header_index].sh_link;

            if (l && l < o->section_header_count &&
                live[o->first_input_section + l]) {
                LD_SECTION_GARBAGE_MARK(i);
                again = true;
            }
        }
    }
    for (uint32_t i = 0; i < ctx->inputs.sections.size(); i++) {
        ld::InputSection *is = &ctx->inputs.sections[i];

        if (live[i] || is->kind == ld::LdSectionKindNone ||
            is->object == LD_NONE)
            continue;
        if (ctx->options.print_garbage_collected_sections)
            fprintf(ctx->out, "removing unused section %s:(%s)\n",
                    ctx->inputs.objects[is->object]->path,
                    is->name); /* lld: stdout */
        is->kind = ld::LdSectionKindNone;
    }
    for (uint32_t g = 0; g < symbol_count; g++) {
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        s->reference_dropped = !referenced[g] &&
                               s->state == ld::LdSymbolStateUndefined &&
                               ld::global_symbol_is_referenced(ctx, g) &&
                               (ld::key_load(&s->first_occurrence) >> 32) <
                                   ctx->inputs.objects.size();
    }
#undef LD_SECTION_GARBAGE_MARK
    free(referenced);
    free(live);
    free(work);
}

} // namespace ld
