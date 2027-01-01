/* Copying each input section into the output image and applying its relocations, in parallel. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

void input_section_write(void *arg, size_t j)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    uint32_t si = ctx->output.write_jobs[j];
    ld::InputSection *is = &ctx->inputs.sections[si];
    uint32_t oi = ld::input_section_output_section(ctx, si);
    ld::OutputSection *os = &ctx->script.sections[oi];
    if (os->type == ld::ShtNobits || is->type == ld::ShtNobits)
        return;
    uint8_t *dst = ctx->output.image + os->offset + is->offset;
    switch (is->kind) {
    case ld::LdSectionKindNormal:
        memcpy(dst, is->data, is->size);
        if (is->eh_frame_cie_piece) /* an FDE's CIE pointer: from the field to its CIE */
            common::vbytes_store_u32(
                dst + 4,
                static_cast<uint32_t>(ld::input_section_address(ctx, si, 4) -
                                      ld::input_section_address(
                                          ctx, is->eh_frame_cie_piece - 1, 0)));
        if (is->rela_count &&
            (is->flags & ld::ShfAlloc || !ctx->options.relocatable)) {
            if (ctx->inputs.x86)
                ld::x64_ld_input_section_relocate(ctx, si, dst);
            else
                ld::a64_ld_input_section_relocate(ctx, si, dst);
        }
        break;
    case ld::LdSectionKindMerge: {
        ld::MergeSection *mg = &ctx->inputs.merge_sections[is->auxiliary_index];
        for (auto &unique_piece : mg->unique_pieces)
            for (auto entry : unique_piece) {
                uint64_t u = entry;
                ld::MergeInput *m = &ctx->inputs.merge_inputs[u >> 32];
                auto p = static_cast<uint32_t>(u);
                memcpy(dst + m->output_offsets[p],
                       ctx->inputs.sections[m->input_section].data +
                           m->input_offsets[p],
                       ld::merge_piece_length(ctx, m, p));
            }
        break;
    }
    case ld::LdSectionKindThunk: {
        ld::A64LdThunkSection *ts =
            &ctx->relocations.thunk_sections[is->auxiliary_index];
        for (auto entry : ts->list) {
            uint32_t t = entry;
            uint8_t *b = dst + ctx->relocations.thunks[t].offset;
            uint64_t s = ld::a64_ld_thunk_destination(ctx, t),
                     p = ld::a64_ld_thunk_address(ctx, t);
            if (!ctx->relocations.thunks[t].is_long) {
                common::vbytes_store_u32(
                    b, 0x14000000 |
                           static_cast<uint32_t>(((s - p) & 0x0ffffffc) >> 2));
                continue;
            }
            auto pg = static_cast<int64_t>((s & ~0xfffULL) - (p & ~0xfffULL));
            uint64_t imm = static_cast<uint64_t>(pg) >> 12;
            uint32_t adrp =
                0x90000010 | static_cast<uint32_t>((imm & 3) << 29 |
                                                   ((imm >> 2) & 0x7ffff) << 5);
            common::vbytes_store_u32(b, adrp);
            common::vbytes_store_u32(
                b + 4, 0x91000210 | static_cast<uint32_t>(s & 0xfff) << 10);
            common::vbytes_store_u32(b + 8, 0xd61f0200);
        }
        break;
    }
    case ld::LdSectionKindGot: {
        ld::ElfRela *dyn = nullptr;
        if (ctx->relocations.rela_dyn_buffer) {
            dyn =
                ctx->relocations.rela_dyn_buffer + is->first_dynamic_relocation;
        } else {
            dyn = nullptr;
        }
        uint32_t nd = 0;
        for (uint32_t k = 0; k < ctx->output.got_symbols.size(); k++) {
            uint32_t g = ctx->output.got_symbols[k];
            bool undef =
                ctx->symbols.globals[g].state == ld::LdSymbolStateUndefined ||
                ctx->symbols.globals[g].demoted;
            uint64_t v = 0;
            if (undef || ld::got_slot_is_symbolic(ctx, g)) {
                v = 0;
            } else {
                v = ld::global_symbol_address(ctx, g);
                if (uint64_t plt = ld::ifunc_plt_global(ctx, g))
                    v = plt; /* an ifunc: its address is its PLT entry */
            }
            /* (a shared object's own thread-local variable: the dynamic linker
               adds where it puts the TLS block to its place there) */
            const bool own_tls = ctx->dyn.shlib && !undef &&
                                 ctx->symbols.globals[g].type == ld::SttTls &&
                                 !ld::got_slot_is_symbolic(ctx, g);
            if (own_tls)
                v -= ctx->layout.tls_start;
            common::vbytes_store_u64(dst + 8 * k, own_tls ? 0 : v);
            if (ld::got_slot_is_symbolic(ctx, g)) {
                dyn[nd].r_offset = ld::input_section_address(ctx, si, 8 * k);
                auto kind = ld::DynRelocKind::GlobDat;

                if (ctx->symbols.globals[g].type == ld::SttTls)
                    kind = ld::DynRelocKind::TpOffset;
                dyn[nd].r_info =
                    static_cast<uint64_t>(ctx->symbols.globals[g].dynamic_index)
                        << 32 |
                    ld::dyn_reloc_type(ctx, kind);
                dyn[nd++].r_addend = 0;
            } else if (ctx->relocations.pic && !undef &&
                       !ld::global_symbol_is_absolute(ctx, g)) {
                dyn[nd].r_offset = ld::input_section_address(ctx, si, 8 * k);
                dyn[nd].r_info = ld::dyn_reloc_type(
                    ctx, own_tls ? ld::DynRelocKind::TpOffset
                                 : ld::DynRelocKind::Relative);
                dyn[nd].r_addend = static_cast<int64_t>(v);
                nd++;
            }
        }
        for (uint32_t k = 0; k < ctx->output.got_locals.size(); k++) {
            const ld::Object *o =
                ctx->inputs.objects[ctx->output.got_locals[k].object_index];
            const ld::ElfSymbol *y =
                &o->symbols[ctx->output.got_locals[k].symbol_index];
            bool abs = y->st_shndx == ld::ShnAbs;
            uint64_t v = 0;
            if (abs) {
                v = y->st_value;
            } else {
                v = ld::input_section_address(
                    ctx, o->first_input_section + ld::symbol_section(o, y),
                    y->st_value);
                if (uint64_t plt = ld::ifunc_plt_local(
                        ctx, o, ctx->output.got_locals[k].symbol_index))
                    v = plt;
            }
            uint64_t at =
                8 * (static_cast<uint64_t>(ctx->output.got_symbols.size()) + k);

            const bool own_tls =
                ctx->dyn.shlib && !abs && (y->st_info & 15) == ld::SttTls;
            if (own_tls)
                v -= ctx->layout.tls_start;
            common::vbytes_store_u64(dst + at, own_tls ? 0 : v);
            if (ctx->relocations.pic && !abs) {
                dyn[nd].r_offset = ld::input_section_address(ctx, si, at);
                dyn[nd].r_info = ld::dyn_reloc_type(
                    ctx, own_tls ? ld::DynRelocKind::TpOffset
                                 : ld::DynRelocKind::Relative);
                dyn[nd].r_addend = static_cast<int64_t>(v);
                nd++;
            }
        }
        for (uint32_t k = 0; k < ctx->output.got_tls.size(); k++) {
            const ld::TlsGotEntry e = ctx->output.got_tls[k];
            uint64_t at =
                8 * (static_cast<uint64_t>(ctx->output.got_symbols.size()) +
                     ctx->output.got_locals.size() + 2 * k);
            uint64_t offset = 0;
            uint32_t dynsym = 0;
            bool symbolic = false;

            common::vbytes_store_u64(dst + at, 0);
            if (e.global != LD_NONE) {
                symbolic = ld::tls_pair_is_symbolic(ctx, e.global);
                dynsym = ctx->symbols.globals[e.global].dynamic_index;
                if (!symbolic)
                    offset = ld::global_symbol_address(ctx, e.global) -
                             ctx->layout.tls_start;
            } else if (!e.module) {
                const ld::Object *o = ctx->inputs.objects[e.object_index];
                const ld::ElfSymbol *y = &o->symbols[e.symbol_index];

                offset = ld::input_section_address(ctx,
                                                   o->first_input_section +
                                                       ld::symbol_section(o, y),
                                                   y->st_value) -
                         ctx->layout.tls_start;
            }
            if (!symbolic)
                dynsym = 0;
            dyn[nd].r_offset = ld::input_section_address(ctx, si, at);
            if (!ctx->inputs.x86) {
                /* (the dynamic linker fills both slots: "ELF for the Arm 64-bit
                   Architecture", Thread-local storage descriptors) */
                dyn[nd].r_info =
                    static_cast<uint64_t>(dynsym) << 32 |
                    ld::dyn_reloc_type(ctx, ld::DynRelocKind::TlsDesc);
                dyn[nd++].r_addend = static_cast<int64_t>(offset);
                common::vbytes_store_u64(dst + at + 8, 0);
                continue;
            }
            dyn[nd].r_info = static_cast<uint64_t>(dynsym) << 32 |
                             ld::dyn_reloc_type(ctx, ld::DynRelocKind::DtpMod);
            dyn[nd++].r_addend = 0;
            if (symbolic) {
                dyn[nd].r_offset = ld::input_section_address(ctx, si, at + 8);
                dyn[nd].r_info =
                    static_cast<uint64_t>(dynsym) << 32 |
                    ld::dyn_reloc_type(ctx, ld::DynRelocKind::DtpOff);
                dyn[nd++].r_addend = 0;
                common::vbytes_store_u64(dst + at + 8, 0);
            } else {
                common::vbytes_store_u64(dst + at + 8, offset);
            }
        }
        break;
    }
    case ld::LdSectionKindBuildId:
        common::vbytes_store_u32(dst, 4);
        common::vbytes_store_u32(dst + 4, static_cast<uint32_t>(is->size) - 16);
        common::vbytes_store_u32(dst + 8, 3);
        memcpy(dst + 12, "GNU", 4);
        break;
    default:
        break;
    }
}

} // namespace ld

} // extern "C++"
