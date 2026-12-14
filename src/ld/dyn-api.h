/* dyn-api.h: the dynamic executable writer's functions the linker's parts share. */

namespace ld
{
/* Internal dynamic executable APIs. */
VPRIV uint32_t xstr_add(ld::Context *ctx, const char *str);
VPRIV const ld::ElfSymbol *g_dsosym(ld::Context *ctx,
                                    const ld::GlobalSymbol *s);
VPRIV void dyn_add_sections(ld::Context *ctx);
VPRIV void dyn_add_gotplt(ld::Context *ctx);
VPRIV void define_reserved(ld::Context *ctx);
VPRIV uint32_t osec_named(ld::Context *ctx, const char *n);
VPRIV void patch_reserved(ld::Context *ctx);
VPRIV ld::GlobalSymbol *dyn_imported(ld::Context *ctx, const ld::Object *o,
                                     uint32_t symi);
VPRIV void reloc_where(ld::Context *ctx, const ld::Object *o,
                       const ld::InputSection *is, const ld::ElfRela *rl,
                       char *buf, size_t n);
VPRIV uint32_t dyn_scan_reloc(ld::Context *ctx, const ld::Object *o,
                              const ld::InputSection *is, const ld::ElfRela *rl,
                              const ld::RelocationTarget *t);
VPRIV void dyn_reloc64(ld::Context *ctx, const ld::Object *o,
                       const ld::InputSection *is, const ld::ElfRela *rl,
                       const ld::RelocationTarget *t, uint64_t P,
                       ld::ElfRela *dyn, uint32_t *nd);
VPRIV uint64_t dyn_plt_va(ld::Context *ctx, const ld::GlobalSymbol *s);
VPRIV void drop_isec(ld::Context *ctx, uint32_t si);
VPRIV void dyn_localize(ld::Context *ctx);
VPRIV void dyn_after_scan(ld::Context *ctx);
VPRIV void dyn_shdrs(ld::Context *ctx);
VPRIV void dyn_write_gotplt(ld::Context *ctx);
VPRIV void dyn_write(ld::Context *ctx);
VPRIV uint64_t deflayout_dot(ld::Context *ctx, uint32_t oi, uint64_t d);
VPRIV uint32_t symbol_name_elf_hash(const char *n);
VPRIV uint32_t symbol_name_gnu_hash(const char *n);
VPRIV bool dso_sym_def(const ld::Dso *, uint32_t);
VPRIV uint8_t *isec_out(ld::Context *ctx, uint32_t si);
VPRIV bool output_section_is_relro(ld::Context *ctx, uint32_t oi);

} // namespace ld
