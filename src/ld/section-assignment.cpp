/* ld_input_sections_assign: matching input sections to the script's output sections, orphans, and the order within each. */

#include <algorithm>
#include "common/keep-extremum.h"

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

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
        const ld::InputSection *is = &ctx->inputs.sections.v[v[i].section];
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
    uint32_t n = ctx->layout.orphans.n;
    auto *v = static_cast<ld::OrphanEntry *>(ld::region_alloc(
        n * sizeof(ld::OrphanEntry) + sizeof(ld::OrphanEntry)));

    for (uint32_t i = 0; i < n; i++) {
        uint32_t section = ctx->layout.orphans.v[i];

        v[i].key = ld::orphan_section_key(ctx, &ctx->inputs.sections.v[section],
                                          ctx->inputs.sections.v[section].flags,
                                          ctx->inputs.sections.v[section].type);
        v[i].priority =
            ld::array_priority(ctx->inputs.sections.v[section].name);
        v[i].ordinal = i;
        v[i].section = section;
    }
    ld::orphan_entries_sort(v, n);
    if (ld::orphan_outputs_collect(ctx, v, n)) {
        for (uint32_t i = 0; i < n; i++) {
            const ld::InputSection *is = &ctx->inputs.sections.v[v[i].section];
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
        ctx->layout.orphans.v[i] = v[i].section;
}

VPRIV void input_sections_assign(ld::Context *ctx)
{
    ld::name_cache_init(ctx);
    for (uint32_t i = 0; i < ctx->inputs.sections.n; i++) {
        ld::InputSection *is = &ctx->inputs.sections.v[i];
        if (is->kind == ld::LdSectionKindNone)
            continue;
        uint32_t d = ld::input_section_description_match(ctx, is->name);
        if (d == LD_NONE) {
            VVEC_PUSH(ctx->layout.orphans, i, ld::region_alloc);
            continue;
        }
        ld::InputSectionDescription *isd = &ctx->script.input_descriptions.v[d];
        if (ctx->script.sections.v[isd->output_section].discard) {
            is->output_section = LD_OUTPUT_SECTION_DISCARD;
            continue;
        }
        is->input_description = d;
        VVEC_PUSH(isd->sections, i, ld::region_alloc);
    }
    for (uint32_t i = 0; i < ctx->script.input_descriptions.n; i++) {
        ld::InputSectionDescription *d = &ctx->script.input_descriptions.v[i];
        if (d->pattern_count == 1 && d->patterns[0].sort != ld::LdSortNone)
            ld::section_ids_sort(ctx, d->sections.v, d->sections.n,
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
    for (uint32_t i = 0; i < ctx->layout.orphans.n; i++) {
        ld::InputSection *is =
            &ctx->inputs.sections.v[ctx->layout.orphans.v[i]];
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
                is->object != LD_NONE ? ctx->inputs.objects.v[is->object]->path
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
    for (uint32_t i = 0; i < ctx->layout.orphans.n; i++) {
        ld::InputSection *is =
            &ctx->inputs.sections.v[ctx->layout.orphans.v[i]];
        if (is->output_section == LD_OUTPUT_SECTION_DISCARD)
            continue;
        const char *oname = ld::orphan_output_name(ctx, is);
        uint32_t found = LD_NONE;
        if (last_name && !strcmp(last_name, oname)) {
            found = last_found;
        } else {
            for (uint32_t k = 0; k < ctx->script.sections.n; k++)
                if (!strcmp(ctx->script.sections.v[k].name, oname))
                    found = k;
        }
        last_name = oname;
        if (found == LD_NONE) {
            found = ld::output_section_find(ctx, oname);
            VVEC_PUSH(
                ctx->script.commands,
                (VCC_LITERAL(ld::Command, .kind = ld::LdCommandOutputSection,
                             .index = found)),
                ld::region_alloc);
            /* lld findOrphanPos, on the coarse ranks: the first output section of
			 * the closest rank (sections without input sections do not count),
			 * then past those as close whose rank is not above the orphan's */
            int r = ld::orphan_section_rank(ctx, is->flags, is->type, oname);
            if (const ld::OrphanOutput *output =
                    ld::orphan_output_find(ctx, oname);
                output && r >= 0) {
                r = ld::orphan_section_rank(ctx, output->flags, output->type,
                                            oname);
                ctx->script.sections.v[found].orphan_rank = r;
            }
            if (r >= 0) {
                uint32_t at = LD_NONE;
                int best = -1;
                for (uint32_t c = 0; c + 1 < ctx->script.commands.n; c++)
                    if (ctx->script.commands.v[c].kind ==
                        ld::LdCommandOutputSection) {
                        int q = ld::output_section_rank(
                            ctx, ctx->script.commands.v[c].index);
                        if (q >= 0 && ld::rank_proximity(q, r) > best) {
                            best = ld::rank_proximity(q, r);
                            at = c;
                        }
                    }
                if (at != LD_NONE) {
                    uint32_t c = at;
                    for (; c + 1 < ctx->script.commands.n; c++) {
                        if (ctx->script.commands.v[c].kind !=
                            ld::LdCommandOutputSection)
                            continue;
                        int q = ld::output_section_rank(
                            ctx, ctx->script.commands.v[c].index);
                        if (q < 0)
                            continue;
                        if (ld::rank_proximity(q, r) != best || r < q)
                            break;
                    }
                    /* lld: back to just past the last output section with input
					 * sections, then past symbol assignments other than '.' */
                    if (c + 1 < ctx->script.commands.n) {
                        uint32_t j = c;
                        while (j > 0 &&
                               !(ctx->script.commands.v[j - 1].kind ==
                                     ld::LdCommandOutputSection &&
                                 ld::output_section_rank(
                                     ctx,
                                     ctx->script.commands.v[j - 1].index) >= 0))
                            j--;
                        if (j ==
                            0) /* none before: not ahead of the commands before the first section */
                            while (j < c && ctx->script.commands.v[j].kind !=
                                                ld::LdCommandOutputSection)
                                j++;
                        while (j < c &&
                               ctx->script.commands.v[j].kind ==
                                   ld::LdCommandAssignment &&
                               ctx->script.commands.v[j].assignment->symbol !=
                                   LD_NONE)
                            j++;
                        c = j;
                    }
                    /* lld: with no section with input sections after, the orphan goes at the very end */
                    if (c + 1 < ctx->script.commands.n) {
                        ld::Command cm =
                            ctx->script.commands.v[ctx->script.commands.n - 1];
                        memmove(&ctx->script.commands.v[c + 1],
                                &ctx->script.commands.v[c],
                                (ctx->script.commands.n - 1 - c) *
                                    sizeof(ld::Command));
                        ctx->script.commands.v[c] = cm;
                    }
                }
            }
        }
        last_found = found;
        ld::OutputSection *os = &ctx->script.sections.v[found];
        uint32_t di = LD_NONE;
        for (const auto &command : os->commands)
            if (command.kind == ld::LdCommandInputSectionDescription)
                di = command.index;
        if (di == LD_NONE) {
            ld::InputSectionDescription d = {.output_section = found,
                                             .thunk_section = LD_NONE};
            VVEC_PUSH(ctx->script.input_descriptions, d, ld::region_alloc);
            di = ctx->script.input_descriptions.n - 1;
            VVEC_PUSH(ctx->script.sections.v[found].commands,
                      (VCC_LITERAL(ld::Command,
                                   .kind = ld::LdCommandInputSectionDescription,
                                   .index = di)),
                      ld::region_alloc);
        }
        is->input_description = di;
        VVEC_PUSH(ctx->script.input_descriptions.v[di].sections,
                  ctx->layout.orphans.v[i], ld::region_alloc);
    }

    /* merge sections: one synthetic per (flags, entsize[, align]) per output section */
    for (uint32_t c = 0; c < ctx->script.commands.n; c++) {
        if (ctx->script.commands.v[c].kind != ld::LdCommandOutputSection)
            continue;
        uint32_t oi = ctx->script.commands.v[c].index;
        ld::OutputSection *os = &ctx->script.sections.v[oi];
        uint32_t first_merge = ctx->inputs.merge_sections.n;
        for (const auto &command : os->commands) {
            if (command.kind != ld::LdCommandInputSectionDescription)
                continue;
            ld::InputSectionDescription *d =
                &ctx->script.input_descriptions.v[command.index];
            uint32_t w = 0;
            for (auto section : d->sections) {
                uint32_t si = section;
                ld::InputSection *is = &ctx->inputs.sections.v[si];
                if (is->kind != ld::LdSectionKindMergeInput) {
                    d->sections.v[w++] = si;
                    continue;
                }
                uint32_t m = 0;
                for (m = first_merge; m < ctx->inputs.merge_sections.n; m++) {
                    ld::MergeSection *mg = &ctx->inputs.merge_sections.v[m];
                    if (mg->flags == is->flags &&
                        mg->entry_size == is->entry_size &&
                        (mg->alignment == is->alignment ||
                         !(mg->flags & ld::ShfStrings)))
                        break;
                }
                if (m == ctx->inputs.merge_sections.n) {
                    ld::MergeSection mg = {.output_section = oi,
                                           .flags = is->flags,
                                           .entry_size = is->entry_size,
                                           .alignment = is->alignment};
                    uint32_t syn = ld::input_section_create(
                        ctx, ctx->inputs.sections.v[si].name,
                        ld::LdSectionKindMerge, ctx->inputs.sections.v[si].type,
                        ctx->inputs.sections.v[si].flags,
                        ctx->inputs.sections.v[si].alignment);
                    is = &ctx->inputs.sections.v[si];
                    mg.synthetic_section = syn;
                    ctx->inputs.sections.v[syn].auxiliary_index = m;
                    ctx->inputs.sections.v[syn].entry_size = is->entry_size;
                    ctx->inputs.sections.v[syn].input_description =
                        command.index;
                    VVEC_PUSH(ctx->inputs.merge_sections, mg, ld::region_alloc);
                    d->sections.v[w++] = syn;
                }
                ld::MergeSection *mg = &ctx->inputs.merge_sections.v[m];
                common::keep_max(mg->alignment, is->alignment);
                ld::MergeInput mi = {.input_section = si,
                                     .synthetic_section =
                                         mg->synthetic_section};
                VVEC_PUSH(ctx->inputs.merge_inputs, mi, ld::region_alloc);
                is->auxiliary_index = ctx->inputs.merge_inputs.n - 1;
                VVEC_PUSH(mg->members, ctx->inputs.merge_inputs.n - 1,
                          ld::region_alloc);
            }
            d->sections.n = w;
        }
        for (uint32_t m = first_merge; m < ctx->inputs.merge_sections.n; m++)
            ctx->inputs.sections
                .v[ctx->inputs.merge_sections.v[m].synthetic_section]
                .alignment = ctx->inputs.merge_sections.v[m].alignment;
    }
    ld::eh_frame_merge(ctx);
    if (ctx->output.eh_frame_header_section !=
        LD_NONE) /* lld EhFrameHeader::getSize: 12 + 8 per FDE */
        ctx->inputs.sections.v[ctx->output.eh_frame_header_section].size =
            12 + 8 * static_cast<uint64_t>(ctx->layout.eh_frame_fdes.n);
    /* output section ownership */
    for (const auto &input_description : ctx->script.input_descriptions)
        for (uint32_t s = 0; s < input_description.sections.n; s++)
            ctx->inputs.sections.v[input_description.sections.v[s]]
                .output_section = input_description.output_section;
}

} // namespace ld
