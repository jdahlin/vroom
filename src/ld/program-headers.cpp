/* Program header creation (lld's createPhdrs) and finishing. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- phdrs (lld createPhdrs) ---------------- */

/* lld isRelroSection */
VPRIV bool output_section_is_relro(ld::Context *ctx, uint32_t oi)
{
    const ld::OutputSection *os = &ctx->script.sections[oi];
    const char *n = os->name;

    if (!(os->flags & ld::ShfAlloc) || !(os->flags & ld::ShfWrite))
        return false;
    if ((os->flags & ld::ShfTls) || os->type == ld::ShtInitArray ||
        os->type == ld::ShtFiniArray || os->type == ld::ShtPreinitArray)
        return true;
    if (ctx->output.got_section != LD_NONE &&
        ld::input_section_output_section(ctx, ctx->output.got_section) == oi)
        return true;
    if (ctx->output.dynamic_section != LD_NONE &&
        ld::input_section_output_section(ctx, ctx->output.dynamic_section) ==
            oi)
        return true;
    return !strcmp(n, ".data.rel.ro") || !strcmp(n, ".bss.rel.ro") ||
           !strcmp(n, ".ctors") || !strcmp(n, ".dtors") || !strcmp(n, ".jcr") ||
           !strcmp(n, ".eh_frame") || !strcmp(n, ".fini_array") ||
           !strcmp(n, ".init_array") || !strcmp(n, ".preinit_array");
}

VPRIV void program_headers_create(ld::Context *ctx)
{
    ctx->layout.program_headers.clear();
    ctx->layout.program_header_sections.clear();
    ld::segment_create(ctx, ld::PtPhdr, ld::PfR);
    if (ctx->dyn.interp_isec != LD_NONE &&
        ld::input_section_is_live(ctx, ctx->dyn.interp_isec))
        ld::segment_section_add(
            ctx, ld::segment_create(ctx, 3, ld::PfR),
            ld::input_section_output_section(ctx, ctx->dyn.interp_isec));
    int hdrload = ld::segment_create(ctx, ld::PtLoad, ld::PfR);
    if (ctx->dyn.deflayout)
        ctx->layout.program_header_sections[hdrload].includes_headers = true;
    int load = hdrload;
    uint32_t flags = ld::PfR;
    /* lld relroEnd: the first section after the relro run starts a PT_LOAD */
    uint32_t relro_end = LD_NONE;

    for (uint32_t i = 0, in = 0;
         i < ctx->layout.output_sections.size() && !ctx->options.no_relro &&
         !ctx->options.relocatable && relro_end == LD_NONE;
         i++) {
        if (!ld::output_section_is_in_load_segment(
                &ctx->script.sections[ctx->layout.output_sections[i]]))
            continue;
        if (ld::output_section_is_relro(ctx, ctx->layout.output_sections[i]))
            in = 1;
        else if (in)
            relro_end = ctx->layout.output_sections[i];
    }
    for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
        uint32_t oi = ctx->layout.output_sections[i];
        ld::OutputSection *os = &ctx->script.sections[oi];
        os->load_segment = -1;
        if (!ld::output_section_is_in_load_segment(os))
            continue;
        uint32_t nf = ld::output_section_segment_flags(os);
        if ((flags ^ nf) || oi == relro_end)
            load = -1;
        bool last_is_hdr =
            load == hdrload &&
            ctx->layout.program_header_sections[load].last_output_section < 0;
        if (load >= 0 && (!os->load_address_expression || last_is_hdr)) {
            ctx->layout.program_headers[load].p_flags |= nf;
        } else {
            load = ld::segment_create(ctx, ld::PtLoad, nf);
            flags = nf;
        }
        ld::segment_section_add(ctx, load, oi);
    }
    /* lld: one PT_TLS over the SHF_TLS sections, after the PT_LOADs */
    {
        int tls = -1;
        for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
            uint32_t oi = ctx->layout.output_sections[i];
            if ((ctx->script.sections[oi].flags &
                 (ld::ShfAlloc | ld::ShfTls)) != (ld::ShfAlloc | ld::ShfTls))
                continue;
            if (tls < 0)
                tls = ld::segment_create(ctx, ld::PtTls, ld::PfR);
            ld::segment_section_add(ctx, tls, oi);
        }
    }
    /* lld: PT_DYNAMIC over .dynamic */
    if (ctx->output.dynamic_live ||
        (ctx->dyn.dynexe &&
         ld::input_section_is_live(ctx, ctx->output.dynamic_section)))
        ld::segment_section_add(
            ctx,
            ld::segment_create(
                ctx, ld::PtDynamic,
                ld::output_section_segment_flags(
                    &ctx->script.sections[ld::input_section_output_section(
                        ctx, ctx->output.dynamic_section)])),
            ld::input_section_output_section(ctx, ctx->output.dynamic_section));
    /* lld: one PT_GNU_RELRO over the contiguous relro sections */
    if (!ctx->options.no_relro && !ctx->options.relocatable) {
        int rr = -1;
        bool in = false, ended = false;

        for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
            uint32_t oi = ctx->layout.output_sections[i];

            if (!ld::output_section_is_in_load_segment(
                    &ctx->script.sections[oi]))
                continue;
            if (ld::output_section_is_relro(ctx, oi)) {
                in = true;
                if (ended)
                    ld::error_report(ctx,
                                     "section: %s is not contiguous with other "
                                     "relro sections",
                                     ctx->script.sections[oi].name);
                else {
                    if (rr < 0)
                        rr = ld::segment_create(ctx, ld::PtGnuRelro, ld::PfR);
                    ld::segment_section_add(ctx, rr, oi);
                }
            } else if (in) {
                in = false;
                ended = true;
            }
        }
        if (rr >= 0)
            ctx->layout.program_headers[rr].p_align = 1;
    }
    if (ctx->output.eh_frame_header_section != LD_NONE &&
        ld::input_section_output_section(
            ctx, ctx->output.eh_frame_header_section) != LD_NONE &&
        ld::input_section_output_section(ctx,
                                         ctx->output.eh_frame_header_section) !=
            LD_OUTPUT_SECTION_DISCARD)
        ld::segment_section_add(
            ctx, ld::segment_create(ctx, ld::PtGnuEhFrame, ld::PfR),
            ld::input_section_output_section(
                ctx, ctx->output.eh_frame_header_section));
    ld::segment_create(ctx, ld::PtGnuStack, ld::PfR | ld::PfW);
    int note = -1;
    for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
        uint32_t oi = ctx->layout.output_sections[i];
        ld::OutputSection *os = &ctx->script.sections[oi];
        if (os->type == ld::ShtNote && (os->flags & ld::ShfAlloc)) {
            if (note < 0 || os->load_address_expression ||
                ctx->script
                        .sections[ctx->layout.program_header_sections[note]
                                      .last_output_section]
                        .address_alignment != os->address_alignment)
                note = ld::segment_create(ctx, ld::PtNote, ld::PfR);
            ld::segment_section_add(ctx, note, oi);
        } else {
            note = -1;
        }
    }
}

/* allocateHeaders() + removeEmptyPTLoad() */
VPRIV void program_headers_finish(ld::Context *ctx)
{
    uint64_t min = UINT64_MAX;
    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections[output_section];
        if ((os->flags & ld::ShfAlloc) && os->address < min)
            min = os->address;
    }
    uint64_t hsize = sizeof(ld::ElfFileHeader) +
                     static_cast<uint64_t>(ctx->layout.program_headers.size()) *
                         sizeof(ld::ElfProgramHeader);
    uint64_t base = min & ~(ctx->options.max_page_size - 1);
    ctx->layout.headers_loaded = !ctx->options.nmagic && hsize <= min - base;
    if (ctx->dyn.deflayout) {
        ctx->layout.headers_loaded = true;
        ctx->layout.file_header_address = ctx->dyn.image_base;
    } else if (ctx->layout.headers_loaded)
        ld::error_report(ctx,
                         "ELF headers in the first PT_LOAD are not supported "
                         "(no SECTIONS gap below the first section)");
    int *map = static_cast<int *>(
        ld::region_alloc(ctx->layout.program_headers.size() * sizeof(int)));
    uint32_t w = 0;
    for (uint32_t i = 0; i < ctx->layout.program_headers.size(); i++) {
        ld::ElfProgramHeader *p = &ctx->layout.program_headers[i];
        ld::SegmentSections *s = &ctx->layout.program_header_sections[i];
        bool keep = true;
        if (p->p_type == ld::PtPhdr)
            keep = ctx->layout.headers_loaded;
        else if (p->p_type == ld::PtLoad) {
            if (s->includes_headers && ctx->dyn.deflayout)
                keep = true;
            else if (s->first_output_section < 0)
                keep = false;
            else {
                ld::OutputSection
                    *f = &ctx->script.sections[s->first_output_section],
                    *l = &ctx->script.sections[s->last_output_section];
                keep = l->address + l->size - f->address != 0;
            }
        }
        if (keep) {
            map[i] = static_cast<int>(w);
        } else {
            map[i] = -1;
        }
        if (keep) {
            ctx->layout.program_headers[w] = *p;
            ctx->layout.program_header_sections[w] = *s;
            w++;
        }
    }
    ctx->layout.program_headers.resize(w);
    ctx->layout.program_header_sections.resize(w);
    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections[output_section];
        if (os->load_segment >= 0)
            os->load_segment = map[os->load_segment];
    }
}

} // namespace ld
