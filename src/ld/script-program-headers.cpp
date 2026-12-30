/* Segments declared by the script's PHDRS command. */
module;

#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* PHDRS: segments from the script, sections assigned by their :phdr lists */
void script_program_headers_create(ld::Context *ctx)
{
    ctx->layout.program_headers.clear();
    ctx->layout.program_header_sections.clear();
    for (uint32_t i = 0; i < ctx->script.segments.size(); i++) {
        ld::ScriptSegment *h = &ctx->script.segments[i];
        int k = ld::segment_create(
            ctx, h->type,
            h->flags ? static_cast<uint32_t>(ld::expression_value_resolve(
                           ctx, ld::expression_eval(ctx, h->flags)))
                     : 0);
        ctx->layout.program_header_sections[k].includes_headers =
            (h->file_header || h->program_headers) && h->type == ld::PtLoad;
    }
    const char **cur = nullptr;
    uint32_t ncur = 0;
    uint64_t min = UINT64_MAX;
    for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
        uint32_t oi = ctx->layout.output_sections[i];
        ld::OutputSection *os = &ctx->script.sections[oi];
        os->load_segment = -1;
        if (!(os->flags & ld::ShfAlloc))
            continue;
        common::keep_min(min, os->address);
        if (os->program_header_name_count) {
            cur = os->program_header_names;
            ncur = os->program_header_name_count;
        }
        if (!ncur)
            ld::error_report(
                ctx, "section %s is not assigned to a PHDRS segment", os->name);
        for (const auto *entry : common::vspan(cur, ncur)) {
            uint32_t p = 0;
            while (p < ctx->script.segments.size() &&
                   strcmp(ctx->script.segments[p].name, entry))
                p++;
            if (p == ctx->script.segments.size()) {
                ld::error_report(
                    ctx, "section header '%s' is not listed in PHDRS", entry);
                continue;
            }
            ld::segment_section_add(ctx, static_cast<int>(p), oi);
            if (!ctx->script.segments[p].flags)
                ctx->layout.program_headers[p].p_flags |=
                    ld::output_section_segment_flags(os);
        }
    }
    /* allocateHeaders() with explicit headers */
    uint64_t hs = ld::headers_size(ctx);
    if (min == UINT64_MAX || min < hs)
        ld::error_report(ctx, "could not allocate headers");
    else
        ctx->layout.file_header_address =
            (min - hs) & ~(ctx->options.max_page_size - 1);
}

} // namespace ld

} // extern "C++"
