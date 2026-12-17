/* Writing .eh_frame_hdr (lld's EhFrameHeader::write).  Its fields: version, eh_frame_ptr_enc,
   fde_count_enc, table_enc, eh_frame_ptr, fde_count and the binary search table of (initial
   location, FDE address): Linux Standard Base Core, "The .eh_frame_hdr section",
   https://refspecs.linuxfoundation.org/LSB_5.0.0/LSB-Core-generic/LSB-Core-generic/ehframechpt.html */

#include <algorithm>
#include "ld-internal.h"
#include "common/dwarf.h"
#include "common/span.h"

namespace ld
{

/* .eh_frame_hdr (lld EhFrameHeader::write): version 1, eh_frame_ptr pcrel
 * sdata4, fde_count udata4, a table datarel sdata4 of (initial location,
 * FDE) sorted by location, duplicate locations dropped; read from the
 * relocated FDEs */
VPRIV void eh_frame_header_write(ld::Context *ctx)
{
    if (ctx->output.eh_frame_header_section == LD_NONE)
        return;
    uint32_t ho = ld::input_section_output_section(
        ctx, ctx->output.eh_frame_header_section);

    if (ho == LD_NONE || ho == LD_OUTPUT_SECTION_DISCARD)
        return;
    uint64_t hva =
        ld::input_section_address(ctx, ctx->output.eh_frame_header_section, 0);
    uint8_t *h =
        ctx->output.image + ctx->script.sections.v[ho].offset +
        ctx->inputs.sections.v[ctx->output.eh_frame_header_section].offset;
    struct Entry {
        uint64_t pc, fde; /* the function's start and its FDE */
    };
    auto *t = static_cast<Entry *>(
        ld::region_alloc((ctx->layout.eh_frame_fdes.n + 1) * sizeof(Entry)));
    uint32_t n = 0;
    uint64_t ehva = 0;

    for (uint32_t k = 0; k < ctx->layout.eh_frame_fdes.n; k++) {
        uint32_t f = ctx->layout.eh_frame_fdes.v[k],
                 fo = ld::input_section_output_section(ctx, f);
        const uint8_t *b = ctx->output.image +
                           ctx->script.sections.v[fo].offset +
                           ctx->inputs.sections.v[f].offset;
        uint64_t fva = ld::input_section_address(ctx, f, 0);

        if (!k)
            ehva = ctx->script.sections.v[fo].address;
        t[n].pc =
            fva + 8 +
            static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int32_t>(ld::u32_load(
                    b + 8)))); /* initial_location: pcrel sdata4 (vcc, clang) */
        t[n].fde = fva;
        n++;
    }
    if (!ctx->layout.eh_frame_fdes.n && ctx->inputs.sections.n)
        for (uint32_t i = 0; i < ctx->inputs.sections.n; i++)
            if (!strcmp(ctx->inputs.sections.v[i].name, ".eh_frame") &&
                ctx->inputs.sections.v[i].kind == ld::LdSectionKindNormal &&
                ld::input_section_output_section(ctx, i) <
                    ctx->script.sections.n) {
                ehva = ctx->script.sections
                           .v[ld::input_section_output_section(ctx, i)]
                           .address;
                break;
            }
    /* by start, then FDE: lld's stable_sort gives the same order */
    std::sort(t, t + n, [](const Entry &x, const Entry &y) {
        if (x.pc != y.pc)
            return x.pc < y.pc;
        return x.fde < y.fde;
    });
    uint32_t m = 0;
    for (const auto &entry : common::vspan(t, n))
        if (!m || entry.pc != t[m - 1].pc) {
            t[m++] = entry;
        }
    h[0] = 1; /* version */
    /* eh_frame_ptr_enc, fde_count_enc, table_enc */
    h[1] = dwarf::DW_EH_PE_pcrel | dwarf::DW_EH_PE_sdata4;
    h[2] = dwarf::DW_EH_PE_udata4;
    h[3] = dwarf::DW_EH_PE_datarel | dwarf::DW_EH_PE_sdata4;
    ld::u32_store(h + 4, static_cast<uint32_t>(ehva - (hva + 4)));
    ld::u32_store(h + 8, m);
    for (uint32_t k = 0; k < m; k++) {
        ld::u32_store(h + 12 + 8 * k, static_cast<uint32_t>(t[k].pc - hva));
        ld::u32_store(h + 16 + 8 * k, static_cast<uint32_t>(t[k].fde - hva));
    }
}

} // namespace ld
