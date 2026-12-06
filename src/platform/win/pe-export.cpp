
namespace ld
{
/*
 * Exports: -export: directives, MinGW's automatic export of every eligible
 * global of a DLL (lld's AutoExporter), the .edata tables (lld's
 * EdataContents) and --out-implib, an import library in the COFF archive
 * format with short import records (what llvm-dlltool and lld write).
 */

static bool pe_auto_export_excluded_lib(const char *lib)
{
    static const char *const libs[] = {
        "libgcc",
        "libgcc_s",
        "libstdc++",
        "libmingw32",
        "libmingwex",
        "libg2c",
        "libsupc++",
        "libobjc",
        "libgcj",
        "libclang_rt.builtins",
        "libclang_rt.builtins-aarch64",
        "libclang_rt.builtins-arm",
        "libclang_rt.builtins-i386",
        "libclang_rt.builtins-x86_64",
        "libclang_rt.profile",
        "libclang_rt.profile-aarch64",
        "libclang_rt.profile-arm",
        "libclang_rt.profile-i386",
        "libclang_rt.profile-x86_64",
        "libc++",
        "libc++abi",
        "libFortranRuntime",
        "libFortranDecimal",
        "libflang_rt.runtime",
        "libunwind",
        "libmsvcrt",
        "libmsvcrt-os",
        "libucrt",
        "libucrtbase",
        "libucrtapp",
        nullptr,
    };
    for (const char *const *l = libs; *l; l++)
        if (!strcmp(lib, *l))
            return true;
    for (uint32_t i = 0; i < cfg.nexclude_libs; i++) {
        const char *e = cfg.exclude_libs[i];
        size_t n = strlen(e);
        /* --exclude-libs takes names with or without the extension */
        if (!strcmp(lib, e) ||
            (n > 2 && !strncmp(lib, e, strlen(lib)) && e[strlen(lib)] == '.'))
            return true;
    }
    return false;
}

/* lld AutoExporter::shouldExport */
static bool pe_should_export(ld::pe_symbol *s)
{
    if ((s->kind != ld::PE_SYM_REGULAR && s->kind != ld::PE_SYM_COMMON) ||
        !s->chunk || !s->file)
        return false;
    static const char *const syms[] = {
        "__NULL_IMPORT_DESCRIPTOR",
        "_pei386_runtime_relocator",
        "do_pseudo_reloc",
        "_DllMainCRTStartup",
        "_DllEntryPoint",
        "DllMainCRTStartup",
        "DllEntryPoint",
        "DllMain",
        nullptr,
    };
    for (const char *const *e = syms; *e; e++)
        if (!strcmp(s->name, *e))
            return false;
    for (uint32_t i = 0; i < cfg.nexclude_symbols; i++)
        if (!strcmp(s->name, cfg.exclude_symbols[i]))
            return false;
    static const char *const prefixes[] = {
        "__imp_",     "__IMPORT_DESCRIPTOR_",
        "__nm_",      "__rtti_",
        "__builtin_", ".",
        "__profc_",   "__profd_",
        "__profvp_",  "_head_",
        nullptr,
    };
    for (const char *const *p = prefixes; *p; p++)
        if (!strncmp(s->name, *p, strlen(*p)))
            return false;
    size_t n = s->name_len;
    if ((n >= 6 && !strcmp(s->name + n - 6, "_iname")) ||
        (n >= 16 && !strcmp(s->name + n - 16, "_NULL_THUNK_DATA")))
        return false;
    if (s->file->parent) {
        if (cfg.exclude_libs_all)
            return false;
        const char *lib = pe_basename(s->file->parent);
        const char *dot = strrchr(lib, '.');
        size_t selected;
        if (dot) {
            selected = static_cast<size_t>(dot - lib);
        } else {
            selected = strlen(lib);
        }
        char *base = pe_strndup(lib, selected);
        /* --whole-archive libraries are not excluded */
        for (uint32_t i = 0; i < pe_input_count; i++)
            if (pe_inputs[i].whole_archive &&
                !strcmp(pe_inputs[i].path, s->file->parent))
                return true;
        return !pe_auto_export_excluded_lib(base);
    }
    static const char *const objs[] = {
        "crt0.o",     "crt1.o",    "crt1u.o", "crt2.o",  "crt2u.o",
        "dllcrt1.o",  "dllcrt2.o", "gcrt0.o", "gcrt1.o", "gcrt2.o",
        "crtbegin.o", "crtend.o",  nullptr,
    };
    const char *b = pe_basename(s->file->path);
    for (const char *const *o = objs; *o; o++)
        if (!strcmp(b, *o))
            return false;
    return true;
}

static void pe_auto_export()
{
    if (cfg.exclude_all)
        return;
    if (!cfg.export_all) {
        if (!cfg.dll || cfg.nexports)
            return;
    }
    for (uint32_t i = 0; i < pe_global_count; i++) {
        ld::pe_symbol *s = pe_globals[i];
        if (!pe_should_export(s))
            continue;
        pe_gc_root_add(s);
        ld::pe_export e = {.name = nullptr};
        e.name = e.symbol_name = s->name;
        e.sym = s;
        if (!(s->chunk->chars & IMAGE_SCN_MEM_EXECUTE))
            e.data = true;
        pe_export_add(&e);
    }
}

static int pe_export_cmp(const void *a, const void *b)
{
    const auto *x = static_cast<const ld::pe_export *>(a),
               *y = static_cast<const ld::pe_export *>(b);
    int c = strcmp(x->name, y->name);
    return c;
}

/* lld fixupExports + assignExportOrdinals */
static void pe_exports_fixup()
{
    /* unique ordinals */
    for (uint32_t i = 0; i < cfg.nexports; i++)
        for (uint32_t k = i + 1; k < cfg.nexports && cfg.exports[i].ordinal;
             k++)
            if (cfg.exports[k].ordinal == cfg.exports[i].ordinal) {
                pe_error("duplicate export ordinal: %s", cfg.exports[k].name);
                return;
            }
    /* unique names: the first wins, a directive's entry is overridden silently */
    uint32_t n = 0;
    for (uint32_t i = 0; i < cfg.nexports; i++) {
        ld::pe_export *e = &cfg.exports[i];
        bool dup = false;
        for (uint32_t k = 0; k < n && !dup; k++)
            if (!strcmp(cfg.exports[k].name, e->name)) {
                dup = true;
                if (cfg.exports[k].from_directive && !e->from_directive)
                    cfg.exports[k] = *e;
            }
        if (!dup)
            cfg.exports[n++] = *e;
    }
    cfg.nexports = n;
    /* (a stable sort: names are unique now) */
    qsort(cfg.exports, cfg.nexports, sizeof *cfg.exports, pe_export_cmp);
    uint32_t max = 0;
    for (uint32_t i = 0; i < cfg.nexports; i++)
        cfg.exports[i].given_ordinal = cfg.exports[i].ordinal;
    for (uint32_t i = 0; i < cfg.nexports; i++)
        if (cfg.exports[i].ordinal > max)
            max = cfg.exports[i].ordinal;
    for (uint32_t i = 0; i < cfg.nexports; i++)
        if (!cfg.exports[i].ordinal)
            cfg.exports[i].ordinal = static_cast<uint16_t>(++max);
    if (max > 0xffff)
        pe_error("too many exported symbols (got %u, max 65535)", max);
    /* the symbols: exports of data are not functions; resolve to definitions */
    for (uint32_t i = 0; i < cfg.nexports; i++) {
        ld::pe_export *e = &cfg.exports[i];
        if (!e->sym && !e->forward_to)
            e->sym = pe_sym_find(e->symbol_name ? e->symbol_name : e->name);
    }
}

/* ---------------- --out-implib ---------------- */

struct pe_bytes {
    uint8_t *p;
    size_t n, cap;
};

static void pe_bytes_put(pe_bytes *b, const void *d, size_t n)
{
    VVECTOR_NEED(b->p, b->n, b->cap, n);
    memcpy(b->p + b->n, d, n);
    b->n += n;
}

static void pe_bytes_u16(pe_bytes *b, uint16_t v)
{
    pe_bytes_put(b, &v, 2);
}
static void pe_bytes_u32(pe_bytes *b, uint32_t v)
{
    pe_bytes_put(b, &v, 4);
}

/* a small COFF object: sections with data and relocations, symbols */
struct pe_mini_section {
    const char *name;
    uint32_t chars;
    const uint8_t *data;
    uint32_t size;
    struct {
        uint32_t off, sym;
        uint16_t type;
    } rel[4];
    uint32_t nrel;
};

struct pe_mini_symbol {
    const char *name;
    uint32_t value;
    int16_t sec;
    uint8_t sclass;
};

static void pe_mini_object(pe_bytes *out, pe_mini_section *secs, uint32_t nsec,
                           pe_mini_symbol *syms, uint32_t nsym)
{
    pe_bytes strtab = {.p = nullptr};
    pe_bytes_u32(&strtab, 0);
    uint32_t off = COFF_FILE_HEADER_SIZE + nsec * COFF_SECTION_HEADER_SIZE;
    uint32_t data_off[8], rel_off[8];
    for (uint32_t i = 0; i < nsec; i++) {
        data_off[i] = off;
        off += secs[i].size;
        rel_off[i] = off;
        off += secs[i].nrel * COFF_RELOCATION_SIZE;
    }
    uint32_t symoff = off;
    size_t start = out->n;
    pe_bytes_u16(out, IMAGE_FILE_MACHINE_AMD64);
    pe_bytes_u16(out, static_cast<uint16_t>(nsec));
    pe_bytes_u32(out, 0);
    pe_bytes_u32(out, symoff);
    pe_bytes_u32(out, nsym);
    pe_bytes_u16(out, 0);
    pe_bytes_u16(out, 0);
    for (uint32_t i = 0; i < nsec; i++) {
        char nm[8] = {0};
        size_t selected;
        if (strlen(secs[i].name) < 8) {
            selected = strlen(secs[i].name);
        } else {
            selected = 8;
        }
        memcpy(nm, secs[i].name, selected);
        pe_bytes_put(out, nm, 8);
        pe_bytes_u32(out, 0);
        pe_bytes_u32(out, 0);
        pe_bytes_u32(out, secs[i].size);
        uint32_t selected_2;
        if (secs[i].size) {
            selected_2 = data_off[i];
        } else {
            selected_2 = 0;
        }
        pe_bytes_u32(out, selected_2);
        uint32_t selected_3;
        if (secs[i].nrel) {
            selected_3 = rel_off[i];
        } else {
            selected_3 = 0;
        }
        pe_bytes_u32(out, selected_3);
        pe_bytes_u32(out, 0);
        pe_bytes_u16(out, static_cast<uint16_t>(secs[i].nrel));
        pe_bytes_u16(out, 0);
        pe_bytes_u32(out, secs[i].chars);
    }
    for (uint32_t i = 0; i < nsec; i++) {
        pe_bytes_put(out, secs[i].data, secs[i].size);
        for (uint32_t r = 0; r < secs[i].nrel; r++) {
            pe_bytes_u32(out, secs[i].rel[r].off);
            pe_bytes_u32(out, secs[i].rel[r].sym);
            pe_bytes_u16(out, secs[i].rel[r].type);
        }
    }
    for (uint32_t i = 0; i < nsym; i++) {
        size_t n = strlen(syms[i].name);
        if (n <= 8) {
            char nm[8] = {0};
            memcpy(nm, syms[i].name, n);
            pe_bytes_put(out, nm, 8);
        } else {
            pe_bytes_u32(out, 0);
            pe_bytes_u32(out, static_cast<uint32_t>(strtab.n));
            pe_bytes_put(&strtab, syms[i].name, n + 1);
        }
        pe_bytes_u32(out, syms[i].value);
        pe_bytes_u16(out, static_cast<uint16_t>(syms[i].sec));
        pe_bytes_u16(out, 0);
        uint8_t sc[2] = {syms[i].sclass, 0};
        pe_bytes_put(out, sc, 2);
    }
    pe_wr32(strtab.p, static_cast<uint32_t>(strtab.n));
    pe_bytes_put(out, strtab.p, strtab.n);
    free(strtab.p);
    (void)start;
}

struct pe_ar_member {
    const char *name;
    pe_bytes body;
    const char **syms;
    uint32_t nsyms;
};

static void pe_ar_header(pe_bytes *b, const char *name, size_t size)
{
    char h[61];
    /* (the linker members and the long name table have mode 0, as llvm's archive writer) */
    const char *mode;
    if (name[0] == '/' && (name[1] == 0 || name[1] == '/')) {
        mode = "0";
    } else {
        mode = "644";
    }
    snprintf(h, sizeof h, "%-16s%-12s%-6s%-6s%-8s%-10zu`\n", name, "0", "0",
             "0", mode, size);
    pe_bytes_put(b, h, 60);
}

static void pe_be32_put(pe_bytes *b, uint32_t v)
{
    uint8_t x[4] = {static_cast<uint8_t>(v >> 24),
                    static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                    static_cast<uint8_t>(v)};
    pe_bytes_put(b, x, 4);
}

struct pe_ar_sym {
    const char *name;
    uint32_t member;
};
static int pe_ar_sym_cmp(const void *a, const void *b)
{
    return strcmp((static_cast<const pe_ar_sym *>(a))->name,
                  (static_cast<const pe_ar_sym *>(b))->name);
}

/* the import library for the DLL being linked: descriptor objects + one short record per export */
static bool pe_implib_write(const char *path)
{
    const char *dll = pe_basename(cfg.output);
    const char *dot = strrchr(dll, '.');
    size_t selected;
    if (dot) {
        selected = static_cast<size_t>(dot - dll);
    } else {
        selected = strlen(dll);
    }
    char *base = pe_strndup(dll, selected);
    for (char *c = base; *c; c++)
        if (!isalnum(static_cast<unsigned char>(*c)) && *c != '_')
            *c = '_';
    pe_ar_member *m = nullptr;
    uint32_t nm = 0, capm = 0;
    pe_ar_member mem;
    /* __IMPORT_DESCRIPTOR_<base>: .idata$2 (the directory entry) + .idata$6 (the DLL name) */
    {
        memset(&mem, 0, sizeof mem);
        mem.name = dll;
        size_t dn = strlen(dll) + 1;
        auto *name = static_cast<uint8_t *>(pe_alloc(dn + (dn & 1)));
        memcpy(name, dll, dn);
        static const uint8_t dir[20] = {0};
        pe_mini_section secs[2] = {
            {.name = ".idata$2",
             .chars = IMAGE_SCN_ALIGN_4BYTES | IMAGE_SCN_CNT_INITIALIZED_DATA |
                      IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE,
             .data = dir,
             .size = 20,
             .rel = {{.off = 12, .sym = 2, .type = IMAGE_REL_AMD64_ADDR32NB},
                     {.off = 0, .sym = 3, .type = IMAGE_REL_AMD64_ADDR32NB},
                     {.off = 16, .sym = 4, .type = IMAGE_REL_AMD64_ADDR32NB}},
             .nrel = 3},
            {.name = ".idata$6",
             .chars = IMAGE_SCN_ALIGN_2BYTES | IMAGE_SCN_CNT_INITIALIZED_DATA |
                      IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE,
             .data = name,
             .size = static_cast<uint32_t>(dn + (dn & 1)),
             .rel = {{.off = 0}},
             .nrel = 0},
        };
        pe_mini_symbol syms[7] = {
            {.name = pe_format("__IMPORT_DESCRIPTOR_%s", base),
             .value = 0,
             .sec = 1,
             .sclass = IMAGE_SYM_CLASS_EXTERNAL},
            {.name = ".idata$2",
             .value = 0,
             .sec = 1,
             .sclass = IMAGE_SYM_CLASS_SECTION},
            {.name = ".idata$6",
             .value = 0,
             .sec = 2,
             .sclass = IMAGE_SYM_CLASS_STATIC},
            {.name = ".idata$4",
             .value = 0,
             .sec = 0,
             .sclass = IMAGE_SYM_CLASS_SECTION},
            {.name = ".idata$5",
             .value = 0,
             .sec = 0,
             .sclass = IMAGE_SYM_CLASS_SECTION},
            {.name = "__NULL_IMPORT_DESCRIPTOR",
             .value = 0,
             .sec = 0,
             .sclass = IMAGE_SYM_CLASS_EXTERNAL},
            {.name = pe_format("\x7f%s_NULL_THUNK_DATA", base),
             .value = 0,
             .sec = 0,
             .sclass = IMAGE_SYM_CLASS_EXTERNAL},
        };
        pe_mini_object(&mem.body, secs, 2, syms, 7);
        mem.syms = static_cast<const char **>(pe_alloc(sizeof(char *)));
        mem.syms[0] = syms[0].name;
        mem.nsyms = 1;
        PE_PUSH(m, nm, capm, mem);
    }
    /* __NULL_IMPORT_DESCRIPTOR: .idata$3, a zero directory entry */
    {
        memset(&mem, 0, sizeof mem);
        mem.name = dll;
        static const uint8_t z[20] = {0};
        pe_mini_section secs[1] = {
            {.name = ".idata$3",
             .chars = IMAGE_SCN_ALIGN_4BYTES | IMAGE_SCN_CNT_INITIALIZED_DATA |
                      IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE,
             .data = z,
             .size = 20,
             .rel = {{.off = 0}},
             .nrel = 0}};
        pe_mini_symbol syms[1] = {{.name = "__NULL_IMPORT_DESCRIPTOR",
                                   .value = 0,
                                   .sec = 1,
                                   .sclass = IMAGE_SYM_CLASS_EXTERNAL}};
        pe_mini_object(&mem.body, secs, 1, syms, 1);
        mem.syms = static_cast<const char **>(pe_alloc(sizeof(char *)));
        mem.syms[0] = "__NULL_IMPORT_DESCRIPTOR";
        mem.nsyms = 1;
        PE_PUSH(m, nm, capm, mem);
    }
    /* \x7f<base>_NULL_THUNK_DATA: the terminators of .idata$5 and .idata$4 */
    {
        memset(&mem, 0, sizeof mem);
        mem.name = dll;
        static const uint8_t z[8] = {0};
        pe_mini_section secs[2] = {
            {.name = ".idata$5",
             .chars = IMAGE_SCN_ALIGN_8BYTES | IMAGE_SCN_CNT_INITIALIZED_DATA |
                      IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE,
             .data = z,
             .size = 8,
             .rel = {{.off = 0}},
             .nrel = 0},
            {.name = ".idata$4",
             .chars = IMAGE_SCN_ALIGN_8BYTES | IMAGE_SCN_CNT_INITIALIZED_DATA |
                      IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE,
             .data = z,
             .size = 8,
             .rel = {{.off = 0}},
             .nrel = 0},
        };
        pe_mini_symbol syms[1] = {
            {.name = pe_format("\x7f%s_NULL_THUNK_DATA", base),
             .value = 0,
             .sec = 1,
             .sclass = IMAGE_SYM_CLASS_EXTERNAL}};
        pe_mini_object(&mem.body, secs, 2, syms, 1);
        mem.syms = static_cast<const char **>(pe_alloc(sizeof(char *)));
        mem.syms[0] = syms[0].name;
        mem.nsyms = 1;
        PE_PUSH(m, nm, capm, mem);
    }
    /* one short import record per export */
    for (uint32_t i = 0; i < cfg.nexports; i++) {
        ld::pe_export *e = &cfg.exports[i];
        if (e->private_)
            continue;
        memset(&mem, 0, sizeof mem);
        mem.name = dll;
        size_t ln = strlen(e->name), dn = strlen(dll);
        pe_bytes_u16(&mem.body, 0);
        pe_bytes_u16(&mem.body, 0xffff);
        pe_bytes_u16(&mem.body, 0);
        pe_bytes_u16(&mem.body, IMAGE_FILE_MACHINE_AMD64);
        pe_bytes_u32(&mem.body, 0);
        pe_bytes_u32(&mem.body, static_cast<uint32_t>(ln + 1 + dn + 1));
        pe_bytes_u16(&mem.body, e->given_ordinal);
        uint16_t type;
        if (e->data) {
            type = IMPORT_DATA;
        } else if (e->constant) {
            type = IMPORT_CONST;
        } else {
            type = IMPORT_CODE;
        }
        uint16_t name_type;
        if (e->no_name) {
            name_type = IMPORT_ORDINAL;
        } else {
            name_type = IMPORT_NAME;
        }
        pe_bytes_u16(&mem.body, static_cast<uint16_t>(type | name_type << 2));
        pe_bytes_put(&mem.body, e->name, ln + 1);
        pe_bytes_put(&mem.body, dll, dn + 1);
        mem.syms = static_cast<const char **>(pe_alloc(2 * sizeof(char *)));
        mem.syms[0] = pe_format("__imp_%s", e->name);
        mem.nsyms = 1;
        if (type == IMPORT_CODE)
            mem.syms[mem.nsyms++] = e->name;
        PE_PUSH(m, nm, capm, mem);
    }
    /* the archive: first linker member (big endian), second (sorted), long names, members */
    uint32_t nsym = 0;
    for (uint32_t i = 0; i < nm; i++)
        nsym += m[i].nsyms;
    size_t __nmemb;
    if (nsym) {
        __nmemb = nsym;
    } else {
        __nmemb = 1;
    }
    auto *as = static_cast<pe_ar_sym *>(calloc(__nmemb, sizeof(pe_ar_sym)));
    if (!as)
        pe_oom();
    uint32_t k = 0;
    size_t names_size = 0;
    for (uint32_t i = 0; i < nm; i++)
        for (uint32_t j = 0; j < m[i].nsyms; j++) {
            as[k].name = m[i].syms[j];
            as[k++].member = i;
            names_size += strlen(m[i].syms[j]) + 1;
        }
    pe_bytes longnames = {.p = nullptr};
    const char **hdrname =
        static_cast<const char **>(pe_alloc(nm * sizeof *hdrname));
    if (strlen(dll) + 1 > 15) {
        pe_bytes_put(&longnames, dll, strlen(dll));
        pe_bytes_put(&longnames, "/\n", 2);
    }
    for (uint32_t i = 0; i < nm; i++) {
        if (strlen(dll) + 1 > 15) {
            hdrname[i] = "/0";
        } else {
            hdrname[i] = pe_format("%s/", dll);
        }
    }
    size_t first_size = 4 + 4 * static_cast<size_t>(nsym) + names_size;
    size_t second_size = 4 + 4 * static_cast<size_t>(nm) + 4 +
                         2 * static_cast<size_t>(nsym) + names_size;
    size_t off = 8 + 60 + first_size + (first_size & 1) + 60 + second_size +
                 (second_size & 1);
    if (longnames.n)
        off += 60 + longnames.n + (longnames.n & 1);
    auto *member_off = static_cast<uint32_t *>(pe_alloc(nm * sizeof(uint32_t)));
    for (uint32_t i = 0; i < nm; i++) {
        member_off[i] = static_cast<uint32_t>(off);
        off += 60 + m[i].body.n + (m[i].body.n & 1);
    }
    pe_bytes out = {.p = nullptr};
    pe_bytes_put(&out, "!<arch>\n", 8);
    pe_ar_header(&out, "/", first_size);
    pe_be32_put(&out, nsym);
    for (uint32_t i = 0; i < nsym; i++)
        pe_be32_put(&out, member_off[as[i].member]);
    for (uint32_t i = 0; i < nsym; i++)
        pe_bytes_put(&out, as[i].name, strlen(as[i].name) + 1);
    if (first_size & 1)
        pe_bytes_put(&out, "\n", 1);
    qsort(as, nsym, sizeof *as, pe_ar_sym_cmp);
    pe_ar_header(&out, "/", second_size);
    pe_bytes_u32(&out, nm);
    for (uint32_t i = 0; i < nm; i++)
        pe_bytes_u32(&out, member_off[i]);
    pe_bytes_u32(&out, nsym);
    for (uint32_t i = 0; i < nsym; i++)
        pe_bytes_u16(&out, static_cast<uint16_t>(as[i].member + 1));
    for (uint32_t i = 0; i < nsym; i++)
        pe_bytes_put(&out, as[i].name, strlen(as[i].name) + 1);
    if (second_size & 1)
        pe_bytes_put(&out, "\n", 1);
    if (longnames.n) {
        pe_ar_header(&out, "//", longnames.n);
        pe_bytes_put(&out, longnames.p, longnames.n);
        if (longnames.n & 1)
            pe_bytes_put(&out, "\n", 1);
    }
    for (uint32_t i = 0; i < nm; i++) {
        pe_ar_header(&out, hdrname[i], m[i].body.n);
        pe_bytes_put(&out, m[i].body.p, m[i].body.n);
        if (m[i].body.n & 1)
            pe_bytes_put(&out, "\n", 1);
        free(m[i].body.p);
    }
    free(m);
    free(as);
    free(longnames.p);
    bool ok = true;
    int fd =
        openat(pe_dirfd, path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0 || write(fd, out.p, out.n) != static_cast<ssize_t>(out.n)) {
        pe_error("cannot write %s: %s", path, strerror(errno));
        ok = false;
    }
    if (fd >= 0)
        close(fd);
    free(out.p);
    return ok;
}

} // namespace ld
