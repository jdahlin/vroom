#include <algorithm>

/* pe-export.cpp: the PE linker's exports (see the comment below). */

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
    static constexpr const char *const libs[] = {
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
    /* --exclude-libs takes names with or without the extension */
    return std::ranges::any_of(cfg.exclude_libs, [&](const char *e) {
        size_t n = strlen(e);
        return !strcmp(lib, e) || (n > 2 && !strncmp(lib, e, strlen(lib)) &&
                                   e[strlen(lib)] == '.');
    });
}

/* lld AutoExporter::shouldExport */
static bool pe_should_export(ld::PeSymbol *s)
{
    if ((s->kind != ld::PeSymRegular && s->kind != ld::PeSymCommon) ||
        !s->chunk || !s->file)
        return false;
    static constexpr const char *const syms[] = {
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
    for (auto &exclude_symbol : cfg.exclude_symbols)
        if (!strcmp(s->name, exclude_symbol))
            return false;
    static constexpr const char *const prefixes[] = {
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
        size_t selected = 0;
        if (dot) {
            selected = static_cast<size_t>(dot - lib);
        } else {
            selected = strlen(lib);
        }
        char *base = pe_strndup(lib, selected);
        /* --whole-archive libraries are not excluded */
        for (auto &pe_input : pe_inputs)
            if (pe_input.whole_archive && pe_input.path &&
                !strcmp(pe_input.path, s->file->parent))
                return true;
        return !pe_auto_export_excluded_lib(base);
    }
    static constexpr const char *const objs[] = {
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
        if (pe_msvc || !cfg.dll ||
            !cfg.exports.empty()) /* (link.exe exports only what is declared) */
            return;
    }
    for (auto *s : pe_globals) {
        if (!pe_should_export(s))
            continue;
        pe_gc_root_add(s);
        ld::PeExport e = {.name = nullptr};
        e.name = e.symbol_name = s->name;
        e.sym = s;
        if (!(s->chunk->chars & ImageScnMemExecute))
            e.data = true;
        pe_export_add(&e);
    }
}

/* lld fixupExports + assignExportOrdinals */
static void pe_exports_fixup()
{
    /* unique ordinals */
    for (uint32_t i = 0; i < cfg.exports.size(); i++)
        for (uint32_t k = i + 1;
             k < cfg.exports.size() && cfg.exports[i].ordinal; k++)
            if (cfg.exports[k].ordinal == cfg.exports[i].ordinal) {
                pe_error("duplicate export ordinal: %s", cfg.exports[k].name);
                return;
            }
    /* unique names: the first wins, a directive's entry is overridden silently */
    uint32_t n = 0;
    for (uint32_t i = 0; i < cfg.exports.size(); i++) {
        ld::PeExport *e = &cfg.exports[i];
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
    cfg.exports.resize(n);
    /* (names are unique now: any sort gives one order) */
    std::sort(cfg.exports.begin(), cfg.exports.end(),
              [](const ld::PeExport &x, const ld::PeExport &y) {
                  return strcmp(x.name, y.name) < 0;
              });
    uint32_t max = 0;
    for (auto &i : cfg.exports)
        i.given_ordinal = i.ordinal;
    for (auto &i : cfg.exports)
        max = std::max<uint32_t>(i.ordinal, max);
    for (auto &i : cfg.exports)
        if (!i.ordinal)
            i.ordinal = static_cast<uint16_t>(++max);
    if (max > 0xffff)
        pe_error("too many exported symbols (got %u, max 65535)", max);
    /* the symbols: exports of data are not functions; resolve to definitions */
    for (auto &i : cfg.exports) {
        ld::PeExport *e = &i;
        if (!e->sym && !e->forward_to)
            e->sym = pe_sym_find(e->symbol_name ? e->symbol_name : e->name);
    }
}

/* ---------------- --out-implib ---------------- */

/* a small COFF object: sections with data and relocations, symbols */
struct PeMiniSection {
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

struct PeMiniSymbol {
    const char *name;
    uint32_t value;
    int16_t sec;
    uint8_t sclass;
};

static void pe_mini_object(common::Buffer *out, PeMiniSection *secs,
                           uint32_t nsec, PeMiniSymbol *syms, uint32_t nsym)
{
    common::Buffer strtab = {};
    common::buffer_value_append<uint32_t>(&strtab, 0);
    uint32_t off = CoffFileHeaderSize + nsec * CoffSectionHeaderSize;
    uint32_t data_off[8], rel_off[8];
    for (uint32_t i = 0; i < nsec; i++) {
        data_off[i] = off;
        off += secs[i].size;
        rel_off[i] = off;
        off += secs[i].nrel * CoffRelocationSize;
    }
    uint32_t symoff = off;
    common::buffer_value_append<uint16_t>(out, ImageFileMachineAmd64);
    common::buffer_value_append<uint16_t>(out, static_cast<uint16_t>(nsec));
    common::buffer_value_append<uint32_t>(out, 0);
    common::buffer_value_append<uint32_t>(out, symoff);
    common::buffer_value_append<uint32_t>(out, nsym);
    common::buffer_value_append<uint16_t>(out, 0);
    common::buffer_value_append<uint16_t>(out, 0);
    for (uint32_t i = 0; i < nsec; i++) {
        char nm[8] = {0};
        size_t selected = 0;
        if (strlen(secs[i].name) < 8) {
            selected = strlen(secs[i].name);
        } else {
            selected = 8;
        }
        memcpy(nm, secs[i].name, selected);
        common::buffer_append(out, nm, 8);
        common::buffer_value_append<uint32_t>(out, 0);
        common::buffer_value_append<uint32_t>(out, 0);
        common::buffer_value_append<uint32_t>(out, secs[i].size);
        uint32_t selected_2 = 0;
        if (secs[i].size) {
            selected_2 = data_off[i];
        } else {
            selected_2 = 0;
        }
        common::buffer_value_append<uint32_t>(out, selected_2);
        uint32_t selected_3 = 0;
        if (secs[i].nrel) {
            selected_3 = rel_off[i];
        } else {
            selected_3 = 0;
        }
        common::buffer_value_append<uint32_t>(out, selected_3);
        common::buffer_value_append<uint32_t>(out, 0);
        common::buffer_value_append<uint16_t>(
            out, static_cast<uint16_t>(secs[i].nrel));
        common::buffer_value_append<uint16_t>(out, 0);
        common::buffer_value_append<uint32_t>(out, secs[i].chars);
    }
    for (uint32_t i = 0; i < nsec; i++) {
        common::buffer_append(out, secs[i].data, secs[i].size);
        for (uint32_t r = 0; r < secs[i].nrel; r++) {
            common::buffer_value_append<uint32_t>(out, secs[i].rel[r].off);
            common::buffer_value_append<uint32_t>(out, secs[i].rel[r].sym);
            common::buffer_value_append<uint16_t>(out, secs[i].rel[r].type);
        }
    }
    for (uint32_t i = 0; i < nsym; i++) {
        size_t n = strlen(syms[i].name);
        if (n <= 8) {
            char nm[8] = {0};
            memcpy(nm, syms[i].name, n);
            common::buffer_append(out, nm, 8);
        } else {
            common::buffer_value_append<uint32_t>(out, 0);
            common::buffer_value_append<uint32_t>(
                out, static_cast<uint32_t>(strtab.n));
            common::buffer_append(&strtab, syms[i].name, n + 1);
        }
        common::buffer_value_append<uint32_t>(out, syms[i].value);
        common::buffer_value_append<uint16_t>(
            out, static_cast<uint16_t>(syms[i].sec));
        common::buffer_value_append<uint16_t>(out, 0);
        uint8_t sc[2] = {syms[i].sclass, 0};
        common::buffer_append(out, sc, 2);
    }
    pe_wr32(strtab.p, static_cast<uint32_t>(strtab.n));
    common::buffer_append(out, strtab.p, strtab.n);
    common::buffer_release(&strtab);
}

struct PeArMember {
    const char *name{};
    common::Buffer body{};
    const char **syms{};
    uint32_t nsyms{};
};

static void pe_ar_header(common::Buffer *b, const char *name, size_t size)
{
    char h[61];
    /* (the linker members and the long name table have mode 0, as llvm's archive writer) */
    const char *mode = nullptr;
    if (name[0] == '/' && (name[1] == 0 || name[1] == '/')) {
        mode = "0";
    } else {
        mode = "644";
    }
    snprintf(h, sizeof h, "%-16s%-12s%-6s%-6s%-8s%-10zu`\n", name, "0", "0",
             "0", mode, size);
    common::buffer_append(b, h, 60);
}

static void pe_be32_put(common::Buffer *b, uint32_t v)
{
    uint8_t x[4] = {static_cast<uint8_t>(v >> 24),
                    static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                    static_cast<uint8_t>(v)};
    common::buffer_append(b, x, 4);
}

struct PeArSym {
    const char *name;
    uint32_t member;
};
/* whether x sorts before y: by name, then member (the order they were
   added in, as a stable sort by name keeps it) */
static bool pe_ar_sym_before(const PeArSym &x, const PeArSym &y)
{
    if (int c = strcmp(x.name, y.name))
        return c < 0;
    return x.member < y.member;
}

/* the import library for the DLL being linked: descriptor objects + one short record per export */
static bool pe_implib_write(const char *path)
{
    const char *dll = pe_basename(cfg.output);
    const char *dot = strrchr(dll, '.');
    size_t selected = 0;
    if (dot) {
        selected = static_cast<size_t>(dot - dll);
    } else {
        selected = strlen(dll);
    }
    char *base = pe_strndup(dll, selected);
    for (char *c = base; *c; c++)
        if (!isalnum(static_cast<unsigned char>(*c)) && *c != '_')
            *c = '_';
    common::vector<PeArMember> m;
    PeArMember mem;
    /* __IMPORT_DESCRIPTOR_<base>: .idata$2 (the directory entry) + .idata$6 (the DLL name) */
    {
        mem = {};
        mem.name = dll;
        size_t dn = strlen(dll) + 1;
        auto *name =
            static_cast<uint8_t *>(pe_memory.allocate_zeroed(dn + (dn & 1)));
        memcpy(name, dll, dn);
        static constexpr uint8_t dir[20] = {0};
        PeMiniSection secs[2] = {
            {.name = ".idata$2",
             .chars = static_cast<uint32_t>(ImageScnAlign4bytes |
                                            ImageScnCntInitializedData |
                                            ImageScnMemRead | ImageScnMemWrite),
             .data = dir,
             .size = 20,
             .rel = {{.off = 12, .sym = 2, .type = ImageRelAmd64Addr32nb},
                     {.off = 0, .sym = 3, .type = ImageRelAmd64Addr32nb},
                     {.off = 16, .sym = 4, .type = ImageRelAmd64Addr32nb}},
             .nrel = 3},
            {.name = ".idata$6",
             .chars = static_cast<uint32_t>(ImageScnAlign2bytes |
                                            ImageScnCntInitializedData |
                                            ImageScnMemRead | ImageScnMemWrite),
             .data = name,
             .size = static_cast<uint32_t>(dn + (dn & 1)),
             .rel = {{.off = 0}},
             .nrel = 0},
        };
        PeMiniSymbol syms[7] = {
            {.name = pe_format("__IMPORT_DESCRIPTOR_%s", base),
             .value = 0,
             .sec = 1,
             .sclass = ImageSymClassExternal},
            {.name = ".idata$2",
             .value = 0,
             .sec = 1,
             .sclass = ImageSymClassSection},
            {.name = ".idata$6",
             .value = 0,
             .sec = 2,
             .sclass = ImageSymClassStatic},
            {.name = ".idata$4",
             .value = 0,
             .sec = 0,
             .sclass = ImageSymClassSection},
            {.name = ".idata$5",
             .value = 0,
             .sec = 0,
             .sclass = ImageSymClassSection},
            {.name = "__NULL_IMPORT_DESCRIPTOR",
             .value = 0,
             .sec = 0,
             .sclass = ImageSymClassExternal},
            {.name = pe_format("\x7f%s_NULL_THUNK_DATA", base),
             .value = 0,
             .sec = 0,
             .sclass = ImageSymClassExternal},
        };
        pe_mini_object(&mem.body, secs, 2, syms, 7);
        mem.syms = static_cast<const char **>(
            pe_memory.allocate_zeroed(sizeof(char *)));
        mem.syms[0] = syms[0].name;
        mem.nsyms = 1;
        m.push_back(mem);
    }
    /* __NULL_IMPORT_DESCRIPTOR: .idata$3, a zero directory entry */
    {
        mem = {};
        mem.name = dll;
        static constexpr uint8_t z[20] = {0};
        PeMiniSection secs[1] = {
            {.name = ".idata$3",
             .chars = static_cast<uint32_t>(ImageScnAlign4bytes |
                                            ImageScnCntInitializedData |
                                            ImageScnMemRead | ImageScnMemWrite),
             .data = z,
             .size = 20,
             .rel = {{.off = 0}},
             .nrel = 0}};
        PeMiniSymbol syms[1] = {{.name = "__NULL_IMPORT_DESCRIPTOR",
                                 .value = 0,
                                 .sec = 1,
                                 .sclass = ImageSymClassExternal}};
        pe_mini_object(&mem.body, secs, 1, syms, 1);
        mem.syms = static_cast<const char **>(
            pe_memory.allocate_zeroed(sizeof(char *)));
        mem.syms[0] = "__NULL_IMPORT_DESCRIPTOR";
        mem.nsyms = 1;
        m.push_back(mem);
    }
    /* \x7f<base>_NULL_THUNK_DATA: the terminators of .idata$5 and .idata$4 */
    {
        mem = {};
        mem.name = dll;
        static constexpr uint8_t z[8] = {0};
        PeMiniSection secs[2] = {
            {.name = ".idata$5",
             .chars = static_cast<uint32_t>(ImageScnAlign8bytes |
                                            ImageScnCntInitializedData |
                                            ImageScnMemRead | ImageScnMemWrite),
             .data = z,
             .size = 8,
             .rel = {{.off = 0}},
             .nrel = 0},
            {.name = ".idata$4",
             .chars = static_cast<uint32_t>(ImageScnAlign8bytes |
                                            ImageScnCntInitializedData |
                                            ImageScnMemRead | ImageScnMemWrite),
             .data = z,
             .size = 8,
             .rel = {{.off = 0}},
             .nrel = 0},
        };
        PeMiniSymbol syms[1] = {
            {.name = pe_format("\x7f%s_NULL_THUNK_DATA", base),
             .value = 0,
             .sec = 1,
             .sclass = ImageSymClassExternal}};
        pe_mini_object(&mem.body, secs, 2, syms, 1);
        mem.syms = static_cast<const char **>(
            pe_memory.allocate_zeroed(sizeof(char *)));
        mem.syms[0] = syms[0].name;
        mem.nsyms = 1;
        m.push_back(mem);
    }
    /* one short import record per export */
    for (auto &i : cfg.exports) {
        ld::PeExport *e = &i;
        if (e->private_)
            continue;
        mem = {};
        mem.name = dll;
        size_t ln = strlen(e->name), dn = strlen(dll);
        common::buffer_value_append<uint16_t>(&mem.body, 0);
        common::buffer_value_append<uint16_t>(&mem.body, 0xffff);
        common::buffer_value_append<uint16_t>(&mem.body, 0);
        common::buffer_value_append<uint16_t>(&mem.body, ImageFileMachineAmd64);
        common::buffer_value_append<uint32_t>(&mem.body, 0);
        common::buffer_value_append<uint32_t>(
            &mem.body, static_cast<uint32_t>(ln + 1 + dn + 1));
        common::buffer_value_append<uint16_t>(&mem.body, e->given_ordinal);
        uint16_t type = 0;
        if (e->data) {
            type = ImportData;
        } else if (e->constant) {
            type = ImportConst;
        } else {
            type = ImportCode;
        }
        uint16_t name_type = 0;
        if (e->no_name) {
            name_type = ImportOrdinal;
        } else {
            name_type = ImportName;
        }
        common::buffer_value_append<uint16_t>(
            &mem.body, static_cast<uint16_t>(type | name_type << 2));
        common::buffer_append(&mem.body, e->name, ln + 1);
        common::buffer_append(&mem.body, dll, dn + 1);
        mem.syms = static_cast<const char **>(
            pe_memory.allocate_zeroed(2 * sizeof(char *)));
        mem.syms[0] = pe_format("__imp_%s", e->name);
        mem.nsyms = 1;
        if (type == ImportCode)
            mem.syms[mem.nsyms++] = e->name;
        m.push_back(mem);
    }
    /* the archive: first linker member (big endian), second (sorted), long names, members */
    uint32_t nsym = 0;
    for (auto &i : m)
        nsym += i.nsyms;
    auto *as = static_cast<PeArSym *>(
        pe_memory.allocate_zeroed(nsym * sizeof(PeArSym)));
    uint32_t k = 0;
    size_t names_size = 0;
    for (uint32_t i = 0; i < m.size(); i++)
        for (uint32_t j = 0; j < m[i].nsyms; j++) {
            as[k].name = m[i].syms[j];
            as[k++].member = i;
            names_size += strlen(m[i].syms[j]) + 1;
        }
    common::Buffer longnames = {};
    const char **hdrname = static_cast<const char **>(
        pe_memory.allocate_zeroed(m.size() * sizeof *hdrname));
    if (strlen(dll) + 1 > 15) {
        common::buffer_append(&longnames, dll, strlen(dll));
        common::buffer_append(&longnames, "/\n", 2);
    }
    for (uint32_t i = 0; i < m.size(); i++) {
        if (strlen(dll) + 1 > 15) {
            hdrname[i] = "/0";
        } else {
            hdrname[i] = pe_format("%s/", dll);
        }
    }
    size_t first_size = 4 + 4 * static_cast<size_t>(nsym) + names_size;
    size_t second_size = 4 + 4 * static_cast<size_t>(m.size()) + 4 +
                         2 * static_cast<size_t>(nsym) + names_size;
    size_t off = 8 + 60 + first_size + (first_size & 1) + 60 + second_size +
                 (second_size & 1);
    if (longnames.n)
        off += 60 + longnames.n + (longnames.n & 1);
    auto *member_off = static_cast<uint32_t *>(
        pe_memory.allocate_zeroed(m.size() * sizeof(uint32_t)));
    for (uint32_t i = 0; i < m.size(); i++) {
        member_off[i] = static_cast<uint32_t>(off);
        off += 60 + m[i].body.n + (m[i].body.n & 1);
    }
    common::Buffer out = {};
    common::buffer_append(&out, "!<arch>\n", 8);
    pe_ar_header(&out, "/", first_size);
    pe_be32_put(&out, nsym);
    for (uint32_t i = 0; i < nsym; i++)
        pe_be32_put(&out, member_off[as[i].member]);
    for (uint32_t i = 0; i < nsym; i++)
        common::buffer_append(&out, as[i].name, strlen(as[i].name) + 1);
    if (first_size & 1)
        common::buffer_append(&out, "\n", 1);
    std::sort(as, as + nsym, pe_ar_sym_before);
    pe_ar_header(&out, "/", second_size);
    common::buffer_value_append<uint32_t>(&out, m.size());
    for (uint32_t i = 0; i < m.size(); i++)
        common::buffer_value_append<uint32_t>(&out, member_off[i]);
    common::buffer_value_append<uint32_t>(&out, nsym);
    for (uint32_t i = 0; i < nsym; i++)
        common::buffer_value_append<uint16_t>(
            &out, static_cast<uint16_t>(as[i].member + 1));
    for (uint32_t i = 0; i < nsym; i++)
        common::buffer_append(&out, as[i].name, strlen(as[i].name) + 1);
    if (second_size & 1)
        common::buffer_append(&out, "\n", 1);
    if (longnames.n) {
        pe_ar_header(&out, "//", longnames.n);
        common::buffer_append(&out, longnames.p, longnames.n);
        if (longnames.n & 1)
            common::buffer_append(&out, "\n", 1);
    }
    for (uint32_t i = 0; i < m.size(); i++) {
        pe_ar_header(&out, hdrname[i], m[i].body.n);
        common::buffer_append(&out, m[i].body.p, m[i].body.n);
        if (m[i].body.n & 1)
            common::buffer_append(&out, "\n", 1);
        common::buffer_release(&m[i].body);
    }
    m.release();
    common::buffer_release(&longnames);
    bool ok = true;
    int fd = port::file_create_at(pe_dirfd, path, 0644);
    if (fd < 0 || !port::file_write_all(fd, out.p, out.n)) {
        pe_error("cannot write %s: %s", path, strerror(errno));
        ok = false;
    }
    if (fd >= 0)
        port::file_close(fd);
    common::buffer_release(&out);
    return ok;
}

} // namespace ld
