/* Internal dynamic executable APIs. */
VPRIV uint32_t xstr_add(ld_context *ctx, const char *str);
VPRIV const elf_symbol *g_dsosym(ld_context *ctx, const ld_global_symbol *s);
VPRIV void dyn_add_sections(ld_context *ctx);
VPRIV void dyn_add_gotplt(ld_context *ctx);
VPRIV void define_reserved(ld_context *ctx);
VPRIV uint32_t osec_named(ld_context *ctx, const char *n);
VPRIV void patch_reserved(ld_context *ctx);
VPRIV ld_global_symbol *dyn_imported(ld_context *ctx, const ld_object *o,
                                     uint32_t symi);
VPRIV void reloc_where(ld_context *ctx, const ld_object *o,
                       const ld_input_section *is, const elf_rela *rl,
                       char *buf, size_t n);
VPRIV uint32_t dyn_scan_reloc(ld_context *ctx, const ld_object *o,
                              const ld_input_section *is, const elf_rela *rl,
                              const ld_relocation_target *t);
VPRIV void dyn_reloc64(ld_context *ctx, const ld_object *o,
                       const ld_input_section *is, const elf_rela *rl,
                       const ld_relocation_target *t, uint64_t P, elf_rela *dyn,
                       uint32_t *nd);
VPRIV uint64_t dyn_plt_va(ld_context *ctx, const ld_global_symbol *s);
VPRIV void drop_isec(ld_context *ctx, uint32_t si);
VPRIV void dyn_localize(ld_context *ctx);
VPRIV void dyn_after_scan(ld_context *ctx);
VPRIV void dyn_shdrs(ld_context *ctx);
VPRIV void dyn_write_gotplt(ld_context *ctx);
VPRIV void dyn_write(ld_context *ctx);
VPRIV uint64_t deflayout_dot(ld_context *ctx, uint32_t oi, uint64_t d);
VPRIV uint32_t ld_symbol_name_elf_hash(const char *n);
VPRIV uint32_t ld_symbol_name_gnu_hash(const char *n);
VPRIV bool ld_dso_sym_def(const Dso *, uint32_t);
VPRIV uint8_t *isec_out(ld_context *ctx, uint32_t si);
VPRIV bool ld_output_section_is_relro(ld_context *ctx, uint32_t oi);
