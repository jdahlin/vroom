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
                       const ld::RelocationTarget *t, uint64_t p,
                       ld::ElfRela *dyn, uint32_t *nd);
/* the dynamic relocation types of the target (x86-64: R_X86_64_*, arm64: R_AARCH64_*) */
enum class DynRelocKind {
    Abs64,
    Relative,
    GlobDat,
    JumpSlot,
    Copy,
    Irelative,
    TpOffset, /* a TLS symbol's offset from the thread pointer */
    DtpMod,   /* a TLS module's id */
    DtpOff    /* a TLS symbol's offset in its module's block */
};
VPRIV uint32_t dyn_reloc_type(ld::Context *ctx, ld::DynRelocKind kind);
/* a general-dynamic TLS pair of global G is filled by name (two dynamic relocations) */
VPRIV bool tls_pair_is_symbolic(ld::Context *ctx, uint32_t g);
/* the offset in .plt of entry INDEX (after the header), and of .plt for COUNT entries */
VPRIV uint64_t dyn_plt_offset(ld::Context *ctx, uint32_t index);
VPRIV uint64_t dyn_plt_size(ld::Context *ctx, uint32_t count);
/* arch/a64/ld/dynamic.cpp: what arm64 adds to a dynamic executable */
VPRIV uint32_t a64_dyn_scan_reloc(ld::Context *ctx, const ld::Object *o,
                                  const ld::InputSection *is,
                                  const ld::ElfRela *rl);
/* PLT entries: the imported functions', then the ifuncs' */
VPRIV uint32_t dyn_plt_count(ld::Context *ctx);
/* ifunc.cpp: ifuncs defined in the link */
VPRIV void ifunc_reference_note(ld::Context *ctx, const ld::Object *o,
                                uint32_t symi);
VPRIV void ifunc_assign(ld::Context *ctx);
VPRIV void ifunc_static_finish(ld::Context *ctx);
VPRIV void ifunc_refuse(ld::Context *ctx);
VPRIV uint64_t ifunc_plt_global(ld::Context *ctx, uint32_t g);
VPRIV uint64_t ifunc_plt_local(ld::Context *ctx, const ld::Object *o,
                               uint32_t symi);
VPRIV void ifunc_target_set(ld::Context *ctx, const ld::Object *o,
                            uint32_t symi, bool alloc, int64_t addend,
                            ld::RelocationTarget *t);
VPRIV void ifunc_slot_write(ld::Context *ctx, const ld::DynIfunc &f,
                            uint8_t *data, uint64_t slot, ld::ElfRela *rela);
VPRIV void a64_dyn_plt_write(ld::Context *ctx);
VPRIV uint64_t dyn_plt_va(ld::Context *ctx, const ld::GlobalSymbol *s);
VPRIV void drop_isec(ld::Context *ctx, uint32_t si);
VPRIV void dyn_localize(ld::Context *ctx);
VPRIV void executable_exports_match(ld::Context *ctx, uint8_t *exported);
VPRIV void dyn_after_scan(ld::Context *ctx);
VPRIV void dyn_shdrs(ld::Context *ctx);
VPRIV void dyn_write_gotplt(ld::Context *ctx);
VPRIV void dyn_write(ld::Context *ctx);
VPRIV uint64_t deflayout_dot(ld::Context *ctx, uint32_t oi, uint64_t d);
VPRIV uint32_t symbol_name_elf_hash(const char *n);
VPRIV uint32_t symbol_name_gnu_hash(const char *n);
VPRIV bool dso_sym_def(const ld::Dso *, uint32_t);
VPRIV bool dso_sym_undefined(const ld::Dso *, uint32_t);
VPRIV uint8_t *isec_out(ld::Context *ctx, uint32_t si);
VPRIV bool output_section_is_relro(ld::Context *ctx, uint32_t oi);

} // namespace ld
