/* Segment membership helpers and the assignment of file offsets to output sections. */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- output sections: liveness, flags ---------------- */

/* ---------------- phdrs / file layout ---------------- */

VPRIV bool output_section_is_in_load_segment(ld::OutputSection *os)
{
    return (os->flags & ld::SHF_ALLOC) &&
           !((os->flags & ld::SHF_TLS) && os->type == ld::SHT_NOBITS);
}
VPRIV uint32_t output_section_segment_flags(ld::OutputSection *os)
{
    uint32_t f = ld::PF_R;
    if (os->flags & ld::SHF_WRITE)
        f |= ld::PF_W;
    if (os->flags & ld::SHF_EXECINSTR)
        f |= ld::PF_X;
    return f;
}

VPRIV void segment_section_add(ld::Context *ctx, int ph, uint32_t oi)
{
    ld::SegmentSections *p = &ctx->layout.program_header_sections.v[ph];
    if (p->first_output_section < 0)
        p->first_output_section = static_cast<int>(oi);
    p->last_output_section = static_cast<int>(oi);
    ld::OutputSection *os = &ctx->script.sections.v[oi];
    if (os->address_alignment > ctx->layout.program_headers.v[ph].p_align)
        ctx->layout.program_headers.v[ph].p_align = os->address_alignment;
    if (ctx->layout.program_headers.v[ph].p_type == ld::PT_LOAD)
        os->load_segment = ph;
}
VPRIV int segment_create(ld::Context *ctx, uint32_t type, uint32_t flags)
{
    uint64_t selected;
    if (type == ld::PT_LOAD) {
        selected = ctx->options.max_page_size;
    } else {
        selected = 0;
    }
    ld::elf_program_header p = {
        .p_type = type, .p_flags = flags, .p_align = selected};
    VVEC_PUSH(ctx->layout.program_headers, p, ld::region_alloc);
    VVEC_PUSH(ctx->layout.program_header_sections,
              (VCC_LITERAL(ld::SegmentSections, .first_output_section = -1,
                           .last_output_section = -1)),
              ld::region_alloc);
    return static_cast<int>(ctx->layout.program_headers.n - 1);
}

VPRIV void file_offsets_assign(ld::Context *ctx)
{
    uint64_t off = sizeof(ld::elf_file_header) +
                   static_cast<uint64_t>(ctx->layout.program_headers.n) *
                       sizeof(ld::elf_program_header);
    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections.v[output_section];
        if (!(os->flags & ld::SHF_ALLOC))
            continue;
        if (os->load_segment >= 0 &&
            ctx->layout.program_header_sections.v[os->load_segment]
                .includes_headers &&
            os->type != ld::SHT_NOBITS)
            off =
                os->address -
                ctx->layout
                    .file_header_address; /* the ELF header is the segment's first "section" */
        else if (os->load_segment >= 0 &&
                 ctx->layout.program_header_sections.v[os->load_segment]
                         .first_output_section ==
                     static_cast<int>(output_section))
            off = ld::value_align_skew(
                off, ctx->layout.program_headers.v[os->load_segment].p_align,
                os->address);
        else if (os->type == ld::SHT_NOBITS)
            ;
        else if (os->load_segment < 0)
            off = ld::value_align_up(off, os->address_alignment);
        else {
            ld::OutputSection *f =
                &ctx->script.sections
                     .v[ctx->layout.program_header_sections.v[os->load_segment]
                            .first_output_section];
            off = f->offset + os->address - f->address;
        }
        os->offset = off;
        if (os->type != ld::SHT_NOBITS)
            off += os->size;
    }
    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections.v[output_section];
        if (os->flags & ld::SHF_ALLOC)
            continue;
        os->offset = ld::value_align_up(off, os->address_alignment);
        off = os->offset + os->size;
    }
    ctx->layout.section_header_offset = ld::value_align_up(off, 8);
    ctx->layout.file_size =
        ctx->layout.section_header_offset +
        static_cast<uint64_t>(ctx->layout.output_sections.n + 1) *
            sizeof(ld::elf_section_header);
    for (uint32_t i = 0; i < ctx->layout.program_headers.n; i++) {
        ld::elf_program_header *p = &ctx->layout.program_headers.v[i];
        ld::SegmentSections *s = &ctx->layout.program_header_sections.v[i];
        uint64_t hs = sizeof(ld::elf_file_header) +
                      static_cast<uint64_t>(ctx->layout.program_headers.n) *
                          sizeof(ld::elf_program_header);
        if (p->p_type == ld::PT_PHDR && ctx->layout.headers_loaded) {
            p->p_offset = sizeof(ld::elf_file_header);
            p->p_vaddr = p->p_paddr =
                ctx->layout.file_header_address + sizeof(ld::elf_file_header);
            p->p_filesz = p->p_memsz =
                static_cast<uint64_t>(ctx->layout.program_headers.n) *
                sizeof(ld::elf_program_header);
            p->p_align = 8;
            continue;
        }
        if (s->first_output_section < 0 && s->includes_headers) {
            p->p_offset = 0;
            p->p_vaddr = p->p_paddr = ctx->layout.file_header_address;
            p->p_filesz = p->p_memsz = hs;
            continue;
        }
        if (s->first_output_section < 0)
            continue;
        ld::OutputSection *f = &ctx->script.sections.v[s->first_output_section],
                          *l = &ctx->script.sections.v[s->last_output_section];
        uint64_t foff = s->includes_headers ? 0 : f->offset,
                 fva = s->includes_headers ? ctx->layout.file_header_address
                                           : f->address;
        p->p_filesz =
            l->offset - foff + (l->type != ld::SHT_NOBITS ? l->size : 0);
        p->p_memsz = l->address + l->size - fva;
        p->p_offset = foff;
        p->p_vaddr = p->p_paddr = fva;
        if (p->p_type == ld::PT_TLS) {
            uint64_t a;
            if (p->p_align) {
                a = p->p_align;
            } else {
                a = 1;
            }
            ctx->layout.tls_thread_pointer =
                p->p_vaddr - ld::value_align_up(16, a);
            if (ctx->inputs
                    .x86) /* variant 2: the thread pointer at the block's end */
                ctx->layout.tls_thread_pointer =
                    p->p_vaddr + ld::value_align_up(p->p_memsz, a);
            ctx->layout.tls_start = p->p_vaddr;
            ctx->layout.has_tls = true;
        }
    }
}

} // namespace ld
