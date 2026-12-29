/* Appending the synthetic input sections (.rela.dyn, .symtab, .strtab and the like) after all files. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

void synthetic_sections_add(ld::Context *ctx)
{
    /* lld appends synthetic input sections after all files, in this order */
    ctx->output.comment_section = ld::input_section_create(
        ctx, ".comment", ld::LdSectionKindMergeInput, ld::ShtProgbits,
        ld::ShfMerge | ld::ShfStrings, 1);
    {
        ld::InputSection *c =
            &ctx->inputs.sections[ctx->output.comment_section];
        size_t n = strlen(ctx->options.comment) + 1;
        auto *d = static_cast<uint8_t *>(ld::region_alloc(n));
        memcpy(d, ctx->options.comment, n);
        c->data = d;
        c->size = n;
        c->entry_size = 1;
    }
    /* (lld always has .rela.dyn: dropped when empty, but a script that names it
	   keeps an empty RELA output section) */
    ld::dyn_add_sections(ctx);
    if (!ctx->dyn.dynexe &&
        (ctx->relocations.pic || (ctx->inputs.x86 && ctx->options.script &&
                                  !ctx->options.relocatable))) {
        ctx->output.rela_dyn_section = ld::input_section_create(
            ctx, ".rela.dyn", ld::LdSectionKindDynamicRelocations, ld::ShtRela,
            ld::ShfAlloc, 8);
        ctx->inputs.sections[ctx->output.rela_dyn_section].entry_size =
            sizeof(ld::ElfRela);
    }
    /* dynamic sections only under a script (the vDSO; vmlinux discards them): a
	 * script-less -shared link keeps its old output, with no .dynamic yet */
    if (ctx->options.shared && ctx->options.script) {
        ctx->output.dynsym_section = ld::input_section_create(
            ctx, ".dynsym", ld::LdSectionKindDynamicSymbols, ld::ShtDynsym,
            ld::ShfAlloc, 8);
        ctx->inputs.sections[ctx->output.dynsym_section].entry_size =
            sizeof(ld::ElfSymbol);
        ctx->output.dynstr_section = ld::input_section_create(
            ctx, ".dynstr", ld::LdSectionKindDynamicStrings, ld::ShtStrtab,
            ld::ShfAlloc, 1);
        ctx->output.dynamic_section = ld::input_section_create(
            ctx, ".dynamic", ld::LdSectionKindDynamic, ld::ShtDynamic,
            ld::ShfAlloc | ld::ShfWrite, 8);
        ctx->inputs.sections[ctx->output.dynamic_section].entry_size = 16;
        if (ctx->script.version_definition_count) {
            ctx->output.versym_section = ld::input_section_create(
                ctx, ".gnu.version", ld::LdSectionKindSymbolVersions,
                SHT_GNU_VERSYM, ld::ShfAlloc, 2);
            ctx->inputs.sections[ctx->output.versym_section].entry_size = 2;
            ctx->output.verdef_section = ld::input_section_create(
                ctx, ".gnu.version_d", ld::LdSectionKindVersionDefinitions,
                SHT_GNU_VERDEF, ld::ShfAlloc, 4);
        }
        ctx->output.gnu_hash_section = ld::input_section_create(
            ctx, ".gnu.hash", ld::LdSectionKindGnuHashTable, SHT_GNU_HASH,
            ld::ShfAlloc, 8);
        ctx->output.hash_section =
            ld::input_section_create(ctx, ".hash", ld::LdSectionKindHashTable,
                                     ld::ShtHash, ld::ShfAlloc, 4);
        ctx->inputs.sections[ctx->output.hash_section].entry_size = 4;
    }
    if (ctx->options.build_id) {
        ctx->output.build_id_section = ld::input_section_create(
            ctx, ".note.gnu.build-id", ld::LdSectionKindBuildId, ld::ShtNote,
            ld::ShfAlloc, 4);
        ctx->inputs.sections[ctx->output.build_id_section].size =
            16 + (!strcmp(ctx->options.build_id, "md5")    ? 16
                  : !strcmp(ctx->options.build_id, "fast") ? 8
                                                           : 20);
    }
    /* lld: .eh_frame_hdr when there is an .eh_frame (sized by ld_eh_frame_merge) */
    for (uint32_t i = 0;
         ctx->options.eh_frame_header && !ctx->options.relocatable &&
         ctx->output.eh_frame_header_section == LD_NONE &&
         i < ctx->inputs.sections.size();
         i++)
        if (ld::eh_frame_is_input(ctx, &ctx->inputs.sections[i]))
            ctx->output.eh_frame_header_section = ld::input_section_create(
                ctx, ".eh_frame_hdr", ld::LdSectionKindEhFrameHeader,
                ld::ShtProgbits, ld::ShfAlloc, 4);
    /* only when some GOT relocation needs it (lld drops an empty .got); sized after the scan */
    if (ld::got_is_needed(ctx))
        ctx->output.got_section = ld::input_section_create(
            ctx, ".got", ld::LdSectionKindGot, ld::ShtProgbits,
            ld::ShfAlloc | ld::ShfWrite, 8);
    ld::dyn_add_gotplt(ctx);
    ctx->output.symtab_section = ld::input_section_create(
        ctx, ".symtab", ld::LdSectionKindSymbolTable, ld::ShtSymtab, 0, 8);
    ctx->inputs.sections[ctx->output.symtab_section].entry_size =
        sizeof(ld::ElfSymbol);
    ctx->output.shstrtab_section = ld::input_section_create(
        ctx, ".shstrtab", ld::LdSectionKindSectionNameTable, ld::ShtStrtab, 0,
        1);
    ctx->output.strtab_section = ld::input_section_create(
        ctx, ".strtab", ld::LdSectionKindStringTable, ld::ShtStrtab, 0, 1);
}

} // namespace ld

} // extern "C++"
