/* Segment membership helpers and the assignment of file offsets to output sections. */
module;

#include <algorithm>
#include <stdint.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- output sections: liveness, flags ---------------- */

/* ---------------- phdrs / file layout ---------------- */

bool output_section_is_in_load_segment(ld::OutputSection *os)
{
    return (os->flags & ld::ShfAlloc) &&
           !((os->flags & ld::ShfTls) && os->type == ld::ShtNobits);
}
uint32_t output_section_segment_flags(ld::OutputSection *os)
{
    uint32_t f = ld::PfR;
    if (os->flags & ld::ShfWrite)
        f |= ld::PfW;
    if (os->flags & ld::ShfExecinstr)
        f |= ld::PfX;
    return f;
}

void segment_section_add(ld::Context *ctx, int ph, uint32_t oi)
{
    ld::SegmentSections *p = &ctx->layout.program_header_sections[ph];
    if (p->first_output_section < 0)
        p->first_output_section = static_cast<int>(oi);
    p->last_output_section = static_cast<int>(oi);
    ld::OutputSection *os = &ctx->script.sections[oi];
    ctx->layout.program_headers[ph].p_align = std::max<uint64_t>(
        os->address_alignment, ctx->layout.program_headers[ph].p_align);
    if (ctx->layout.program_headers[ph].p_type == ld::PtLoad)
        os->load_segment = ph;
}
int segment_create(ld::Context *ctx, uint32_t type, uint32_t flags)
{
    uint64_t selected = 0;
    if (type == ld::PtLoad) {
        selected = ctx->options.max_page_size;
    } else {
        selected = 0;
    }
    ld::ElfProgramHeader p = {
        .p_type = type, .p_flags = flags, .p_align = selected};
    ctx->layout.program_headers.push_back(p);
    ctx->layout.program_header_sections.push_back(
        (VCC_LITERAL(ld::SegmentSections, .first_output_section = -1,
                     .last_output_section = -1)));
    return static_cast<int>(ctx->layout.program_headers.size() - 1);
}

/* where segment p, at `address`, begins in the file, from `off` on.  Code is as far from the file's beginning as from
   the image's, as GNU ld places it, where that takes no more than a page: perf looks for the unwind rules of an address
   at its offset in the file, and in a program with another layout reads those of another function. */
static uint64_t segment_offset(const ld::Context *ctx,
                               const ld::ElfProgramHeader &p, uint64_t address,
                               uint64_t off)
{
    const uint64_t next = common::valign_skew(off, p.p_align, address);
    const uint64_t same = address - ctx->layout.file_header_address;

    if ((p.p_flags & ld::PfX) && ctx->layout.headers_loaded &&
        address >= ctx->layout.file_header_address && same >= next &&
        same - next <= p.p_align)
        return same;
    return next;
}

void file_offsets_assign(ld::Context *ctx)
{
    uint64_t off = sizeof(ld::ElfFileHeader) +
                   static_cast<uint64_t>(ctx->layout.program_headers.size()) *
                       sizeof(ld::ElfProgramHeader);
    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections[output_section];
        if (!(os->flags & ld::ShfAlloc))
            continue;
        if (os->load_segment >= 0 &&
            ctx->layout.program_header_sections[os->load_segment]
                .includes_headers &&
            os->type != ld::ShtNobits)
            off =
                os->address -
                ctx->layout
                    .file_header_address; /* the ELF header is the segment's first "section" */
        else if (os->load_segment >= 0 &&
                 ctx->layout.program_header_sections[os->load_segment]
                         .first_output_section ==
                     static_cast<int>(output_section))
            off = segment_offset(ctx,
                                 ctx->layout.program_headers[os->load_segment],
                                 os->address, off);
        else if (os->type == ld::ShtNobits)
            ;
        else if (os->load_segment < 0)
            off = common::valign_up(off, os->address_alignment);
        else {
            ld::OutputSection *f =
                &ctx->script
                     .sections[ctx->layout
                                   .program_header_sections[os->load_segment]
                                   .first_output_section];
            off = f->offset + os->address - f->address;
        }
        os->offset = off;
        if (os->type != ld::ShtNobits)
            off += os->size;
    }
    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections[output_section];
        if (os->flags & ld::ShfAlloc)
            continue;
        os->offset = common::valign_up(off, os->address_alignment);
        off = os->offset + os->size;
    }
    off = ld::emitted_relocations_place(ctx, off);
    ctx->layout.section_header_offset = common::valign_up(off, 8);
    ctx->layout.file_size = ctx->layout.section_header_offset +
                            (uint64_t{ctx->layout.output_sections.size()} +
                             ctx->output.emitted.size() + 1) *
                                sizeof(ld::ElfSectionHeader);
    for (uint32_t i = 0; i < ctx->layout.program_headers.size(); i++) {
        ld::ElfProgramHeader *p = &ctx->layout.program_headers[i];
        ld::SegmentSections *s = &ctx->layout.program_header_sections[i];
        uint64_t hs =
            sizeof(ld::ElfFileHeader) +
            static_cast<uint64_t>(ctx->layout.program_headers.size()) *
                sizeof(ld::ElfProgramHeader);
        if (p->p_type == ld::PtPhdr && ctx->layout.headers_loaded) {
            p->p_offset = sizeof(ld::ElfFileHeader);
            p->p_vaddr = p->p_paddr =
                ctx->layout.file_header_address + sizeof(ld::ElfFileHeader);
            p->p_filesz = p->p_memsz =
                static_cast<uint64_t>(ctx->layout.program_headers.size()) *
                sizeof(ld::ElfProgramHeader);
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
        ld::OutputSection *f = &ctx->script.sections[s->first_output_section],
                          *l = &ctx->script.sections[s->last_output_section];
        uint64_t foff = s->includes_headers ? 0 : f->offset,
                 fva = s->includes_headers ? ctx->layout.file_header_address
                                           : f->address;
        p->p_filesz =
            l->offset - foff + (l->type != ld::ShtNobits ? l->size : 0);
        p->p_memsz = l->address + l->size - fva;
        p->p_offset = foff;
        p->p_vaddr = p->p_paddr = fva;
        if (p->p_type == ld::PtTls) {
            uint64_t a = 0;
            if (p->p_align) {
                a = p->p_align;
            } else {
                a = 1;
            }
            ctx->layout.tls_thread_pointer =
                p->p_vaddr - common::valign_up(16, a);
            if (ctx->inputs
                    .x86) /* variant 2: the thread pointer at the block's end */
                ctx->layout.tls_thread_pointer =
                    p->p_vaddr + common::valign_up(p->p_memsz, a);
            ctx->layout.tls_start = p->p_vaddr;
            ctx->layout.has_tls = true;
        }
    }
}

} // namespace ld

} // extern "C++"
