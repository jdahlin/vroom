/* Appending the synthetic input sections (.rela.dyn, .symtab, .strtab and the like) after all files. */

#include "ld-internal.h"

namespace ld
{

VPRIV void synthetic_sections_add(ld::Context *ctx)
{
    /* lld appends synthetic input sections after all files, in this order */
    ctx->output.comment_section = ld::input_section_create(
        ctx, ".comment", ld::LD_SECTION_KIND_MERGE_INPUT, ld::SHT_PROGBITS,
        ld::SHF_MERGE | ld::SHF_STRINGS, 1);
    {
        ld::InputSection *c =
            &ctx->inputs.sections.v[ctx->output.comment_section];
        size_t n = strlen(ctx->options.comment) + 1;
        uint8_t *d = static_cast<uint8_t *>(ld::region_alloc(n));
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
            ctx, ".rela.dyn", ld::LD_SECTION_KIND_DYNAMIC_RELOCATIONS,
            ld::SHT_RELA, ld::SHF_ALLOC, 8);
        ctx->inputs.sections.v[ctx->output.rela_dyn_section].entry_size =
            sizeof(ld::elf_rela);
    }
    /* dynamic sections only under a script (the vDSO; vmlinux discards them): a
	 * script-less -shared link keeps its old output, with no .dynamic yet */
    if (ctx->options.shared && ctx->options.script) {
        ctx->output.dynsym_section = ld::input_section_create(
            ctx, ".dynsym", ld::LD_SECTION_KIND_DYNAMIC_SYMBOLS, ld::SHT_DYNSYM,
            ld::SHF_ALLOC, 8);
        ctx->inputs.sections.v[ctx->output.dynsym_section].entry_size =
            sizeof(ld::elf_symbol);
        ctx->output.dynstr_section = ld::input_section_create(
            ctx, ".dynstr", ld::LD_SECTION_KIND_DYNAMIC_STRINGS, ld::SHT_STRTAB,
            ld::SHF_ALLOC, 1);
        ctx->output.dynamic_section = ld::input_section_create(
            ctx, ".dynamic", ld::LD_SECTION_KIND_DYNAMIC, ld::SHT_DYNAMIC,
            ld::SHF_ALLOC | ld::SHF_WRITE, 8);
        ctx->inputs.sections.v[ctx->output.dynamic_section].entry_size = 16;
        if (ctx->script.version_definition_count) {
            ctx->output.versym_section = ld::input_section_create(
                ctx, ".gnu.version", ld::LD_SECTION_KIND_SYMBOL_VERSIONS,
                SHT_GNU_VERSYM, ld::SHF_ALLOC, 2);
            ctx->inputs.sections.v[ctx->output.versym_section].entry_size = 2;
            ctx->output.verdef_section = ld::input_section_create(
                ctx, ".gnu.version_d", ld::LD_SECTION_KIND_VERSION_DEFINITIONS,
                SHT_GNU_VERDEF, ld::SHF_ALLOC, 4);
        }
        ctx->output.gnu_hash_section = ld::input_section_create(
            ctx, ".gnu.hash", ld::LD_SECTION_KIND_GNU_HASH_TABLE, SHT_GNU_HASH,
            ld::SHF_ALLOC, 8);
        ctx->output.hash_section = ld::input_section_create(
            ctx, ".hash", ld::LD_SECTION_KIND_HASH_TABLE, ld::SHT_HASH,
            ld::SHF_ALLOC, 4);
        ctx->inputs.sections.v[ctx->output.hash_section].entry_size = 4;
    }
    if (ctx->options.build_id) {
        ctx->output.build_id_section = ld::input_section_create(
            ctx, ".note.gnu.build-id", ld::LD_SECTION_KIND_BUILD_ID,
            ld::SHT_NOTE, ld::SHF_ALLOC, 4);
        ctx->inputs.sections.v[ctx->output.build_id_section].size =
            16 + (!strcmp(ctx->options.build_id, "md5")    ? 16
                  : !strcmp(ctx->options.build_id, "fast") ? 8
                                                           : 20);
    }
    /* lld: .eh_frame_hdr when there is an .eh_frame (sized by ld_eh_frame_merge) */
    for (uint32_t i = 0;
         ctx->options.eh_frame_header && !ctx->options.relocatable &&
         ctx->output.eh_frame_header_section == LD_NONE &&
         i < ctx->inputs.sections.n;
         i++)
        if (ld::eh_frame_is_input(ctx, &ctx->inputs.sections.v[i]))
            ctx->output.eh_frame_header_section = ld::input_section_create(
                ctx, ".eh_frame_hdr", ld::LD_SECTION_KIND_EH_FRAME_HEADER,
                ld::SHT_PROGBITS, ld::SHF_ALLOC, 4);
    /* only when some GOT relocation needs it (lld drops an empty .got); sized after the scan */
    if (ld::got_is_needed(ctx))
        ctx->output.got_section = ld::input_section_create(
            ctx, ".got", ld::LD_SECTION_KIND_GOT, ld::SHT_PROGBITS,
            ld::SHF_ALLOC | ld::SHF_WRITE, 8);
    ld::dyn_add_gotplt(ctx);
    ctx->output.symtab_section = ld::input_section_create(
        ctx, ".symtab", ld::LD_SECTION_KIND_SYMBOL_TABLE, ld::SHT_SYMTAB, 0, 8);
    ctx->inputs.sections.v[ctx->output.symtab_section].entry_size =
        sizeof(ld::elf_symbol);
    ctx->output.shstrtab_section = ld::input_section_create(
        ctx, ".shstrtab", ld::LD_SECTION_KIND_SECTION_NAME_TABLE,
        ld::SHT_STRTAB, 0, 1);
    ctx->output.strtab_section = ld::input_section_create(
        ctx, ".strtab", ld::LD_SECTION_KIND_STRING_TABLE, ld::SHT_STRTAB, 0, 1);
}

} // namespace ld
