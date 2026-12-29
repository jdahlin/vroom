/* ld_input_sections_assign: matching input sections to the script's output sections, orphans, and the order within each. */
module;

#include <algorithm>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

struct OrphanEntry {
    uint64_t key;
    uint32_t priority; /* .init_array.N, .fini_array.N: N, as lld; else 0 */
    uint32_t ordinal;  /* equal keys keep the input order */
    uint32_t section;
};

static int orphan_entry_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const ld::OrphanEntry *>(a);
    const auto *y = static_cast<const ld::OrphanEntry *>(b);

    if (x->key != y->key) {
        if (x->key < y->key)
            return -1;
        return 1;
    }
    if (x->priority != y->priority) {
        if (x->priority < y->priority)
            return -1;
        return 1;
    }
    if (x->ordinal < y->ordinal)
        return -1;
    return 1;
}

/* lld sorts .init_array.N and .fini_array.N by N, the unsuffixed ones last */
static uint32_t array_priority(const char *name)
{
    constexpr size_t prefix = 11;
    if (strncmp(name, ".init_array", prefix) &&
        strncmp(name, ".fini_array", prefix))
        return 0;
    if (!name[prefix])
        return 65535;
    if (name[prefix] != '.' ||
        !isdigit(static_cast<unsigned char>(name[prefix + 1])))
        return 65535;
    return static_cast<uint32_t>(strtoul(name + prefix + 1, nullptr, 10));
}

static void orphan_entries_sort(ld::OrphanEntry *v, uint32_t n)
{
    /* (key, ordinal) pairs are distinct: the order is qsort's, without a call per
       comparison */
    std::sort(v, v + n, [](const ld::OrphanEntry &x, const ld::OrphanEntry &y) {
        return ld::orphan_entry_compare(&x, &y) < 0;
    });
}

static const char *orphan_output_name(ld::Context *ctx,
                                      const ld::InputSection *is)
{
    if (ctx->dyn.deflayout)
        return ld::default_output_section_name(is->name);
    return is->name;
}

/* the output section `name` of the allocated orphans, or null */
static ld::OrphanOutput *orphan_output_find(ld::Context *ctx, const char *name)
{
    for (ld::OrphanOutput *o = ctx->layout.orphan_outputs; o; o = o->next)
        if (!strcmp(o->name, name))
            return o;
    return nullptr;
}

/* lld sorts output sections, whose flags are all their inputs' (GMP's
   assembler has a .data.rel.ro that is not writable): the entries sorted by
   their own keys give each output section's flags and type; true if an
   entry's key is not its output section's */
static bool orphan_outputs_collect(ld::Context *ctx, const ld::OrphanEntry *v,
                                   uint32_t n)
{
    bool mixed = false;
    const char *last = nullptr;
    ld::OrphanOutput *output = nullptr;
    for (uint32_t i = 0; i < n; i++) {
        const ld::InputSection *is = &ctx->inputs.sections[v[i].section];
        if (!(is->flags & ld::ShfAlloc) ||
            is->output_section == LD_OUTPUT_SECTION_DISCARD)
            continue;
        const char *name = ld::orphan_output_name(ctx, is);
        if (!last || strcmp(last, name)) {
            last = name;
            output = ld::orphan_output_find(ctx, name);
            if (!output) {
                output = static_cast<ld::OrphanOutput *>(
                    ld::region_alloc(sizeof(ld::OrphanOutput)));
                *output = {.next = ctx->layout.orphan_outputs,
                           .name = name,
                           .flags = is->flags,
                           .type = is->type};
                ctx->layout.orphan_outputs = output;
            }
        }
        int own = ld::orphan_section_rank(ctx, is->flags, is->type, name);
        mixed = mixed || own != ld::orphan_section_rank(ctx, output->flags,
                                                        output->type, name);
        output->flags |= is->flags;
        if (output->type != is->type)
            output->type = ld::ShtProgbits;
    }
    return mixed;
}

static void orphans_sort(ld::Context *ctx)
{
    uint32_t n = ctx->layout.orphans.size();
    auto *v = static_cast<ld::OrphanEntry *>(ld::region_alloc(
        n * sizeof(ld::OrphanEntry) + sizeof(ld::OrphanEntry)));

    for (uint32_t i = 0; i < n; i++) {
        uint32_t section = ctx->layout.orphans[i];

        const ld::InputSection *is = &ctx->inputs.sections[section];
        v[i].key = ld::orphan_section_key(ctx, is, is->flags, is->type);
        v[i].priority = ld::array_priority(is->name);
        v[i].ordinal = i;
        v[i].section = section;
    }
    ld::orphan_entries_sort(v, n);
    if (ld::orphan_outputs_collect(ctx, v, n)) {
        for (uint32_t i = 0; i < n; i++) {
            const ld::InputSection *is = &ctx->inputs.sections[v[i].section];
            const ld::OrphanOutput *output = nullptr;
            if (is->flags & ld::ShfAlloc)
                output = ld::orphan_output_find(
                    ctx, ld::orphan_output_name(ctx, is));
            if (output)
                v[i].key = ld::orphan_section_key(ctx, is, output->flags,
                                                  output->type);
        }
        ld::orphan_entries_sort(v, n);
    }
    for (uint32_t i = 0; i < n; i++)
        ctx->layout.orphans[i] = v[i].section;
}

void input_sections_assign(ld::Context *ctx)
{
    for (uint32_t i = 0; i < ctx->inputs.sections.size(); i++) {
        ld::InputSection *is = &ctx->inputs.sections[i];
        if (is->kind == ld::LdSectionKindNone)
            continue;
        uint32_t d = ld::input_section_description_match(ctx, is->name);
        if (d == LD_NONE) {
            ctx->layout.orphans.push_back(i);
            continue;
        }
        ld::InputSectionDescription *isd = &ctx->script.input_descriptions[d];
        if (ctx->script.sections[isd->output_section].discard) {
            is->output_section = LD_OUTPUT_SECTION_DISCARD;
            continue;
        }
        is->input_description = d;
        isd->sections.push_back(i);
    }
    for (uint32_t i = 0; i < ctx->script.input_descriptions.size(); i++) {
        ld::InputSectionDescription *d = &ctx->script.input_descriptions[i];
        if (d->pattern_count == 1 && d->patterns[0].sort != ld::LdSortNone)
            ld::section_ids_sort(ctx, d->sections.data(), d->sections.size(),
                                 d->patterns[0].sort == ld::LdSortName
                                     ? ld::LdSectionOrderName
                                     : ld::LdSectionOrderAlignmentDescending);
        else
            for (const auto &pattern :
                 common::vspan(d->patterns, d->pattern_count))
                if (pattern.sort != ld::LdSortNone)
                    ld::error_report(ctx,
                                     "linker script: SORT mixed with other "
                                     "patterns not supported");
    }
    for (uint32_t i = 0; i < ctx->layout.orphans.size(); i++) {
        ld::InputSection *is = &ctx->inputs.sections[ctx->layout.orphans[i]];
        if (!strcmp(is->name, ".note.GNU-stack") ||
            (is->flags & ld::ShfExclude))
            is->output_section = LD_OUTPUT_SECTION_DISCARD;
        else if (!ctx->options.orphan_handling ||
                 is->kind == ld::LdSectionKindGot)
            ; /* lld: placed silently by default */
        else
            (ctx->options.orphan_handling == 2 ? ld::error_report
                                               : ld::warning_report)(
                ctx, "%s:(%s) is being placed in '%s'",
                is->object != LD_NONE ? ctx->inputs.objects[is->object]->path
                                      : "<internal>",
                is->name, is->name);
    }
    /* lld sortSections: orphans stable-sorted by rank (non-allocated last), then
	 * placed one by one, each seeing those placed before it */
    ld::orphans_sort(ctx);
    /* the output section of the last orphan's output name: sorted orphans mostly
       share it (-ffunction-sections' .text.NAME all go to .text), and a scan of the
       output sections per orphan was most of this phase for V8's 1.2 million */
    const char *last_name = nullptr;
    uint32_t last_found = LD_NONE;
    for (uint32_t i = 0; i < ctx->layout.orphans.size(); i++) {
        ld::InputSection *is = &ctx->inputs.sections[ctx->layout.orphans[i]];
        if (is->output_section == LD_OUTPUT_SECTION_DISCARD)
            continue;
        const char *oname = ld::orphan_output_name(ctx, is);
        uint32_t found = LD_NONE;
        if (last_name && !strcmp(last_name, oname)) {
            found = last_found;
        } else {
            for (uint32_t k = 0; k < ctx->script.sections.size(); k++)
                if (!strcmp(ctx->script.sections[k].name, oname))
                    found = k;
        }
        last_name = oname;
        if (found == LD_NONE) {
            found = ld::output_section_find(ctx, oname);
            ctx->script.commands.push_back(
                (VCC_LITERAL(ld::Command, .kind = ld::LdCommandOutputSection,
                             .index = found)));
            /* lld findOrphanPos, on the coarse ranks: the first output section of
			 * the closest rank (sections without input sections do not count),
			 * then past those as close whose rank is not above the orphan's */
            int r = ld::orphan_section_rank(ctx, is->flags, is->type, oname);
            if (const ld::OrphanOutput *output =
                    ld::orphan_output_find(ctx, oname);
                output && r >= 0) {
                r = ld::orphan_section_rank(ctx, output->flags, output->type,
                                            oname);
                ctx->script.sections[found].orphan_rank = r;
            }
            if (r >= 0) {
                uint32_t at = LD_NONE;
                int best = -1;
                for (uint32_t c = 0; c + 1 < ctx->script.commands.size(); c++)
                    if (ctx->script.commands[c].kind ==
                        ld::LdCommandOutputSection) {
                        int q = ld::output_section_rank(
                            ctx, ctx->script.commands[c].index);
                        if (q >= 0 && ld::rank_proximity(q, r) > best) {
                            best = ld::rank_proximity(q, r);
                            at = c;
                        }
                    }
                if (at != LD_NONE) {
                    uint32_t c = at;
                    for (; c + 1 < ctx->script.commands.size(); c++) {
                        if (ctx->script.commands[c].kind !=
                            ld::LdCommandOutputSection)
                            continue;
                        int q = ld::output_section_rank(
                            ctx, ctx->script.commands[c].index);
                        if (q < 0)
                            continue;
                        if (ld::rank_proximity(q, r) != best || r < q)
                            break;
                    }
                    /* lld: back to just past the last output section with input
					 * sections, then past symbol assignments other than '.' */
                    if (c + 1 < ctx->script.commands.size()) {
                        uint32_t j = c;
                        while (
                            j > 0 &&
                            !(ctx->script.commands[j - 1].kind ==
                                  ld::LdCommandOutputSection &&
                              ld::output_section_rank(
                                  ctx, ctx->script.commands[j - 1].index) >= 0))
                            j--;
                        if (j ==
                            0) /* none before: not ahead of the commands before the first section */
                            while (j < c && ctx->script.commands[j].kind !=
                                                ld::LdCommandOutputSection)
                                j++;
                        while (j < c &&
                               ctx->script.commands[j].kind ==
                                   ld::LdCommandAssignment &&
                               ctx->script.commands[j].assignment->symbol !=
                                   LD_NONE)
                            j++;
                        c = j;
                    }
                    /* lld: with no section with input sections after, the orphan goes at the very end */
                    if (c + 1 < ctx->script.commands.size()) {
                        ld::Command cm =
                            ctx->script
                                .commands[ctx->script.commands.size() - 1];
                        memmove(&ctx->script.commands[c + 1],
                                &ctx->script.commands[c],
                                (ctx->script.commands.size() - 1 - c) *
                                    sizeof(ld::Command));
                        ctx->script.commands[c] = cm;
                    }
                }
            }
        }
        last_found = found;
        ld::OutputSection *os = &ctx->script.sections[found];
        uint32_t di = LD_NONE;
        for (const auto &command : os->commands)
            if (command.kind == ld::LdCommandInputSectionDescription)
                di = command.index;
        if (di == LD_NONE) {
            ld::InputSectionDescription d = {.output_section = found,
                                             .thunk_section = LD_NONE};
            ctx->script.input_descriptions.push_back(d);
            di = ctx->script.input_descriptions.size() - 1;
            ctx->script.sections[found].commands.push_back(VCC_LITERAL(
                ld::Command, .kind = ld::LdCommandInputSectionDescription,
                .index = di));
        }
        is->input_description = di;
        ctx->script.input_descriptions[di].sections.push_back(
            ctx->layout.orphans[i]);
    }

    /* merge sections: one synthetic per (flags, entsize[, align]) per output section */
    for (uint32_t c = 0; c < ctx->script.commands.size(); c++) {
        if (ctx->script.commands[c].kind != ld::LdCommandOutputSection)
            continue;
        uint32_t oi = ctx->script.commands[c].index;
        ld::OutputSection *os = &ctx->script.sections[oi];
        uint32_t first_merge = ctx->inputs.merge_sections.size();
        for (const auto &command : os->commands) {
            if (command.kind != ld::LdCommandInputSectionDescription)
                continue;
            ld::InputSectionDescription *d =
                &ctx->script.input_descriptions[command.index];
            uint32_t w = 0;
            for (auto section : d->sections) {
                uint32_t si = section;
                ld::InputSection *is = &ctx->inputs.sections[si];
                if (is->kind != ld::LdSectionKindMergeInput) {
                    d->sections[w++] = si;
                    continue;
                }
                uint32_t m = 0;
                for (m = first_merge; m < ctx->inputs.merge_sections.size();
                     m++) {
                    ld::MergeSection *mg = &ctx->inputs.merge_sections[m];
                    if (mg->flags == is->flags &&
                        mg->entry_size == is->entry_size &&
                        (mg->alignment == is->alignment ||
                         !(mg->flags & ld::ShfStrings)))
                        break;
                }
                if (m == ctx->inputs.merge_sections.size()) {
                    ld::MergeSection mg = {.output_section = oi,
                                           .flags = is->flags,
                                           .entry_size = is->entry_size,
                                           .alignment = is->alignment};
                    uint32_t syn = ld::input_section_create(
                        ctx, ctx->inputs.sections[si].name,
                        ld::LdSectionKindMerge, ctx->inputs.sections[si].type,
                        ctx->inputs.sections[si].flags,
                        ctx->inputs.sections[si].alignment);
                    is = &ctx->inputs.sections[si];
                    mg.synthetic_section = syn;
                    ctx->inputs.sections[syn].auxiliary_index = m;
                    ctx->inputs.sections[syn].entry_size = is->entry_size;
                    ctx->inputs.sections[syn].input_description = command.index;
                    ctx->inputs.merge_sections.push_back(mg);
                    d->sections[w++] = syn;
                }
                ld::MergeSection *mg = &ctx->inputs.merge_sections[m];
                common::keep_max(mg->alignment, is->alignment);
                ld::MergeInput mi = {.input_section = si,
                                     .synthetic_section =
                                         mg->synthetic_section};
                ctx->inputs.merge_inputs.push_back(mi);
                is->auxiliary_index = ctx->inputs.merge_inputs.size() - 1;
                mg->members.push_back(ctx->inputs.merge_inputs.size() - 1);
            }
            d->sections.resize(w);
        }
        for (uint32_t m = first_merge; m < ctx->inputs.merge_sections.size();
             m++)
            ctx->inputs
                .sections[ctx->inputs.merge_sections[m].synthetic_section]
                .alignment = ctx->inputs.merge_sections[m].alignment;
    }
    ld::eh_frame_merge(ctx);
    if (ctx->output.eh_frame_header_section !=
        LD_NONE) /* lld EhFrameHeader::getSize: 12 + 8 per FDE */
        ctx->inputs.sections[ctx->output.eh_frame_header_section].size =
            12 + 8 * static_cast<uint64_t>(ctx->layout.eh_frame_fdes.size());
    /* output section ownership */
    for (const auto &input_description : ctx->script.input_descriptions)
        for (uint32_t s = 0; s < input_description.sections.size(); s++)
            ctx->inputs.sections[input_description.sections[s]].output_section =
                input_description.output_section;
}

} // namespace ld

} // extern "C++"
