/* Program header creation (lld's createPhdrs) and finishing. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- phdrs (lld createPhdrs) ---------------- */

/* lld isRelroSection */
VPRIV bool output_section_is_relro(ld::Context *ctx, uint32_t oi)
{
    const ld::OutputSection *os = &ctx->script.sections.v[oi];
    const char *n = os->name;

    if (!(os->flags & ld::SHF_ALLOC) || !(os->flags & ld::SHF_WRITE))
        return false;
    if ((os->flags & ld::SHF_TLS) || os->type == ld::SHT_INIT_ARRAY ||
        os->type == ld::SHT_FINI_ARRAY || os->type == ld::SHT_PREINIT_ARRAY)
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
    ctx->layout.program_headers.n = ctx->layout.program_header_sections.n = 0;
    ld::segment_create(ctx, ld::PT_PHDR, ld::PF_R);
    if (ctx->dyn.interp_isec != LD_NONE &&
        ld::input_section_is_live(ctx, ctx->dyn.interp_isec))
        ld::segment_section_add(
            ctx, ld::segment_create(ctx, 3, ld::PF_R),
            ld::input_section_output_section(ctx, ctx->dyn.interp_isec));
    int hdrload = ld::segment_create(ctx, ld::PT_LOAD, ld::PF_R);
    if (ctx->dyn.deflayout)
        ctx->layout.program_header_sections.v[hdrload].includes_headers = true;
    int load = hdrload;
    uint32_t flags = ld::PF_R;
    /* lld relroEnd: the first section after the relro run starts a PT_LOAD */
    uint32_t relro_end = LD_NONE;

    for (uint32_t i = 0, in = 0;
         i < ctx->layout.output_sections.n && !ctx->options.no_relro &&
         !ctx->options.relocatable && relro_end == LD_NONE;
         i++) {
        if (!ld::output_section_is_in_load_segment(
                &ctx->script.sections.v[ctx->layout.output_sections.v[i]]))
            continue;
        if (ld::output_section_is_relro(ctx, ctx->layout.output_sections.v[i]))
            in = 1;
        else if (in)
            relro_end = ctx->layout.output_sections.v[i];
    }
    for (uint32_t i = 0; i < ctx->layout.output_sections.n; i++) {
        uint32_t oi = ctx->layout.output_sections.v[i];
        ld::OutputSection *os = &ctx->script.sections.v[oi];
        os->load_segment = -1;
        if (!ld::output_section_is_in_load_segment(os))
            continue;
        uint32_t nf = ld::output_section_segment_flags(os);
        if ((flags ^ nf) || oi == relro_end)
            load = -1;
        bool last_is_hdr =
            load == hdrload &&
            ctx->layout.program_header_sections.v[load].last_output_section < 0;
        if (load >= 0 && (!os->load_address_expression || last_is_hdr)) {
            ctx->layout.program_headers.v[load].p_flags |= nf;
        } else {
            load = ld::segment_create(ctx, ld::PT_LOAD, nf);
            flags = nf;
        }
        ld::segment_section_add(ctx, load, oi);
    }
    /* lld: one PT_TLS over the SHF_TLS sections, after the PT_LOADs */
    {
        int tls = -1;
        for (uint32_t i = 0; i < ctx->layout.output_sections.n; i++) {
            uint32_t oi = ctx->layout.output_sections.v[i];
            if ((ctx->script.sections.v[oi].flags &
                 (ld::SHF_ALLOC | ld::SHF_TLS)) !=
                (ld::SHF_ALLOC | ld::SHF_TLS))
                continue;
            if (tls < 0)
                tls = ld::segment_create(ctx, ld::PT_TLS, ld::PF_R);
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
                ctx, ld::PT_DYNAMIC,
                ld::output_section_segment_flags(
                    &ctx->script.sections.v[ld::input_section_output_section(
                        ctx, ctx->output.dynamic_section)])),
            ld::input_section_output_section(ctx, ctx->output.dynamic_section));
    /* lld: one PT_GNU_RELRO over the contiguous relro sections */
    if (!ctx->options.no_relro && !ctx->options.relocatable) {
        int rr = -1;
        bool in = false, ended = false;

        for (uint32_t i = 0; i < ctx->layout.output_sections.n; i++) {
            uint32_t oi = ctx->layout.output_sections.v[i];

            if (!ld::output_section_is_in_load_segment(
                    &ctx->script.sections.v[oi]))
                continue;
            if (ld::output_section_is_relro(ctx, oi)) {
                in = true;
                if (ended)
                    ld::error_report(ctx,
                                     "section: %s is not contiguous with other "
                                     "relro sections",
                                     ctx->script.sections.v[oi].name);
                else {
                    if (rr < 0)
                        rr =
                            ld::segment_create(ctx, ld::PT_GNU_RELRO, ld::PF_R);
                    ld::segment_section_add(ctx, rr, oi);
                }
            } else if (in) {
                in = false;
                ended = true;
            }
        }
        if (rr >= 0)
            ctx->layout.program_headers.v[rr].p_align = 1;
    }
    if (ctx->output.eh_frame_header_section != LD_NONE &&
        ld::input_section_output_section(
            ctx, ctx->output.eh_frame_header_section) != LD_NONE &&
        ld::input_section_output_section(ctx,
                                         ctx->output.eh_frame_header_section) !=
            LD_OUTPUT_SECTION_DISCARD)
        ld::segment_section_add(
            ctx, ld::segment_create(ctx, ld::PT_GNU_EH_FRAME, ld::PF_R),
            ld::input_section_output_section(
                ctx, ctx->output.eh_frame_header_section));
    ld::segment_create(ctx, ld::PT_GNU_STACK, ld::PF_R | ld::PF_W);
    int note = -1;
    for (uint32_t i = 0; i < ctx->layout.output_sections.n; i++) {
        uint32_t oi = ctx->layout.output_sections.v[i];
        ld::OutputSection *os = &ctx->script.sections.v[oi];
        if (os->type == ld::SHT_NOTE && (os->flags & ld::SHF_ALLOC)) {
            if (note < 0 || os->load_address_expression ||
                ctx->script.sections
                        .v[ctx->layout.program_header_sections.v[note]
                               .last_output_section]
                        .address_alignment != os->address_alignment)
                note = ld::segment_create(ctx, ld::PT_NOTE, ld::PF_R);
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
        ld::OutputSection *os = &ctx->script.sections.v[output_section];
        if ((os->flags & ld::SHF_ALLOC) && os->address < min)
            min = os->address;
    }
    uint64_t hsize = sizeof(ld::elf_file_header) +
                     static_cast<uint64_t>(ctx->layout.program_headers.n) *
                         sizeof(ld::elf_program_header);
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
        ld::region_alloc(ctx->layout.program_headers.n * sizeof(int)));
    uint32_t w = 0;
    for (uint32_t i = 0; i < ctx->layout.program_headers.n; i++) {
        ld::elf_program_header *p = &ctx->layout.program_headers.v[i];
        ld::SegmentSections *s = &ctx->layout.program_header_sections.v[i];
        bool keep = true;
        if (p->p_type == ld::PT_PHDR)
            keep = ctx->layout.headers_loaded;
        else if (p->p_type == ld::PT_LOAD) {
            if (s->includes_headers && ctx->dyn.deflayout)
                keep = true;
            else if (s->first_output_section < 0)
                keep = false;
            else {
                ld::OutputSection
                    *f = &ctx->script.sections.v[s->first_output_section],
                    *l = &ctx->script.sections.v[s->last_output_section];
                keep = l->address + l->size - f->address != 0;
            }
        }
        if (keep) {
            map[i] = static_cast<int>(w);
        } else {
            map[i] = -1;
        }
        if (keep) {
            ctx->layout.program_headers.v[w] = *p;
            ctx->layout.program_header_sections.v[w] = *s;
            w++;
        }
    }
    ctx->layout.program_headers.n = ctx->layout.program_header_sections.n = w;
    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections.v[output_section];
        if (os->load_segment >= 0)
            os->load_segment = map[os->load_segment];
    }
}

} // namespace ld
