/* --gc-sections as lld's MarkLive. */
module;

#include <string_view>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* a section the compiler named for one function or variable of a unit (-flto; Options::sections in frontend/cplusplus/c/cc.h) */
static bool section_is_of_unit(const ld::Context *ctx,
                               const ld::InputSection *is)
{
    if (!ctx->inputs.objects[is->object]->is_made)
        return false;
    for (std::string_view prefix :
         {".text.", ".rodata.", ".data.", ".bss.", ".tdata.", ".tbss."})
        if (std::string_view(is->name).starts_with(prefix))
            return true;
    return false;
}

/* Without --gc-sections only the functions and variables of -flto's units are collected, as clang's and gcc's links
 * drop them, and all else is a root.
 *
 * --gc-sections as lld's MarkLive: roots are the entry symbol, KEEP, SHF_GNU_RETAIN,
 * init/fini/preinit arrays, notes outside groups,
 * .ctors/.dtors/.init/.fini/.jcr, and the exported definitions (-shared, --export-dynamic,
 * or named by a shared object or --dynamic-list);
 * relocations, SHF_LINK_ORDER and section groups propagate liveness; a
 * __start_X/__stop_X reference keeps nothing (lld's default -z start-stop-gc).
 * Non-allocated sections outside groups are kept, and nothing for their sake: debug
 * information names every function */
void sections_garbage_collect(ld::Context *ctx, const char *entry)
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
                    (!ctx->options.garbage_collect_sections &&
                     !section_is_of_unit(ctx, is)) ||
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
       executable one that a shared object names or --dynamic-list matches; none that
       the version script makes local */
    bool export_all = ctx->options.shared || ctx->options.export_dynamic;
    for (uint32_t g = 0;
         export_all && g < std::atomic_load(&ctx->symbols.count); g++)
        if (ctx->symbols.globals[g].state == ld::LdSymbolStateObject &&
            !ld::global_symbol_is_local(ctx, g))
            LD_SECTION_GARBAGE_MARK(ctx->symbols.globals[g].input_section);
    auto *exported = static_cast<uint8_t *>(
        common::allocated(calloc(size_t{symbol_count} + 1, 1)));
    if (!export_all)
        ld::executable_exports_match(ctx, exported);
    for (uint32_t g = 0; g < symbol_count; g++)
        if (exported[g] && !ld::global_symbol_is_local(ctx, g))
            LD_SECTION_GARBAGE_MARK(ctx->symbols.globals[g].input_section);
    free(exported);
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
                } else if (ld::symbol_is_in_section(&o->symbols[y]))
                    LD_SECTION_GARBAGE_MARK(
                        o->first_input_section +
                        ld::symbol_section(o, &o->symbols[y]));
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
        /* (one whose section goes, here or by the script, is undefined) */
        if (s->state == ld::LdSymbolStateObject)
            s->reference_dropped = !referenced[g];
        else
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

} // extern "C++"
