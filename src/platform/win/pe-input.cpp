#include "common/bytes.h"
#include <array>
#include <algorithm>

/* pe-input.cpp: the PE linker's inputs (see the comment below). */

namespace ld
{
/*
 * Inputs: COFF x86-64 objects, ar archives (GNU or Microsoft symbol tables)
 * and short import records, and the global symbol table with lld's
 * resolution rules (SymbolTable::add*).  Every structural check that lld
 * makes fatal is an error here that stops the link before anything reads
 * past the input; nothing in a file is trusted.
 */

struct PeMapping {
    const void *base;
    size_t size;
};
static common::vector<PeMapping> pe_mappings;
static common::vector<ld::PeArchive *> pe_archives;

static void pe_input_reset()
{
    for (auto &pe_mapping : pe_mappings)
        port::file_unmap_read(pe_mapping.base, pe_mapping.size);
    pe_mappings.release();
    for (auto &pe_archive : pe_archives)
        pe_archive->seen.release();
    pe_archives.release();
    pe_inputs.release();
    pe_search_dirs.release();
    pe_msvc_lib_env.release();
    pe_sysroot = nullptr;
    pe_machine_name = nullptr;
    pe_machine = 0;
}

/* the whole file, mapped read-only; NULL (with an error) when it cannot be read */
static const uint8_t *pe_file_map(const char *path, size_t *size)
{
    if (const GivenInput *given = ld::input_take(pe_host, path)) {
        *size = given->size;
        return given->bytes;
    }
    int fd = port::file_open_read_at(pe_dirfd, path);
    if (fd < 0) {
        ld::input_seen(pe_host, path, nullptr, 0);
        pe_error("could not open '%s': %s", path, strerror(errno));
        return nullptr;
    }
    port::FileStat st{};
    if (port::file_stat(fd, &st) < 0 || !port::mode_is_regular(st.st_mode)) {
        pe_error("cannot open %s: not a regular file", path);
        port::file_close(fd);
        return nullptr;
    }
    *size = static_cast<size_t>(st.st_size);
    if (!*size) {
        port::file_close(fd);
        static constexpr std::array<uint8_t, 1> empty{};
        ld::input_seen(pe_host, path, empty.data(), 0);
        return empty.data();
    }
    const void *p = nullptr;
    bool mapped = port::file_map_read(fd, *size, &p);
    port::file_close(fd);
    if (!mapped) {
        pe_error("cannot map %s: %s", path, strerror(errno));
        return nullptr;
    }
    PeMapping m = {.base = p, .size = *size};
    pe_mappings.push_back(m);
    ld::input_seen(pe_host, path, static_cast<const uint8_t *>(p), *size);
    return static_cast<const uint8_t *>(p);
}

/* ---------------- the global symbol table ---------------- */

static void pe_symbols_init()
{
    pe_global_index.reserve(8192);
}

static bool pe_global_is_named(uint32_t i, const char *name, size_t n)
{
    const ld::PeSymbol *s = pe_globals[i];
    return s->name_len == n && !memcmp(s->name, name, n);
}

static ld::PeSymbol *pe_sym_find_n(const char *name, size_t n)
{
    uint32_t at =
        pe_global_index.find(common::hash_bytes(name, n), [&](uint32_t i) {
            return pe_global_is_named(i, name, n);
        });
    if (at == common::no_index)
        return nullptr;
    return pe_globals[at];
}

static ld::PeSymbol *pe_sym_find(const char *name)
{
    return pe_sym_find_n(name, strlen(name));
}

/* lld SymbolTable::insert: the symbol, created Undefined when new */
static ld::PeSymbol *pe_sym_insert(const char *name, size_t n, bool *inserted)
{
    auto [at, added] = pe_global_index.try_emplace(
        common::hash_bytes(name, n), pe_globals.size(),
        [&](uint32_t i) { return pe_global_is_named(i, name, n); });
    *inserted = added;
    if (!added)
        return pe_globals[at];
    auto *s = static_cast<ld::PeSymbol *>(
        pe_memory.allocate_zeroed(sizeof(ld::PeSymbol)));
    s->name = pe_strndup(name, n);
    s->name_len = static_cast<uint32_t>(n);
    s->kind = ld::PeSymUndefined;
    s->external = true;
    pe_globals.push_back(s);
    return s;
}

static bool pe_sym_is_defined(const ld::PeSymbol *s)
{
    return s->kind != ld::PeSymUndefined && s->kind != ld::PeSymLazyArchive;
}

/* replaceSymbol: the record keeps its name, links and global flags; the rest is the new definition */
static void pe_sym_replace(ld::PeSymbol *s, uint8_t kind, ld::PeFile *f)
{
    bool used = s->used_in_regular, root = s->gc_root,
         pending = s->pending_load, written = s->written;
    const char *name = s->name;
    uint32_t n = s->name_len;
    bool ext = s->external;
    memset(s, 0, sizeof *s);
    s->name = name;
    s->name_len = n;
    s->external = ext;
    s->used_in_regular = used;
    s->gc_root = root;
    s->pending_load = pending;
    s->written = written;
    s->kind = kind;
    s->file = f;
}

static void pe_queue_member(ld::PeArchive *a, uint32_t offset, const char *why);

/* lld forceLazy */
static void pe_force_lazy(ld::PeSymbol *s)
{
    s->pending_load = true;
    if (s->kind == ld::PeSymLazyArchive)
        pe_queue_member(s->archive, s->member_offset, s->name);
}

static ld::PeSymbol *pe_add_undefined(const char *name, size_t n, ld::PeFile *f,
                                      bool override_lazy)
{
    bool inserted = false;
    ld::PeSymbol *s = pe_sym_insert(name, n, &inserted);
    s->used_in_regular = true;
    if (inserted || (s->kind == ld::PeSymLazyArchive && override_lazy)) {
        pe_sym_replace(s, ld::PeSymUndefined, f);
        return s;
    }
    if (s->kind == ld::PeSymLazyArchive && !s->pending_load)
        pe_force_lazy(s);
    return s;
}

static void pe_report_duplicate(ld::PeSymbol *existing, ld::PeFile *nf)
{
    const char *old = nullptr;
    if (existing->file) {
        old = pe_file_name(existing->file);
    } else {
        old = "<internal>";
    }
    if (cfg.allow_multiple)
        pe_warn("duplicate symbol: %s\n>>> defined at %s\n>>> defined at %s",
                existing->name, old, pe_file_name(nf));
    else
        pe_error("duplicate symbol: %s\n>>> defined at %s\n>>> defined at %s",
                 existing->name, old, pe_file_name(nf));
}

static void pe_sym_set_coff(ld::PeSymbol *s, const uint8_t *cs)
{
    s->storage_class = cs[16];
    s->type = common::vbytes_load_u16(cs + 14);
}

static ld::PeSymbol *pe_add_regular(ld::PeFile *f, const char *name, size_t n,
                                    const uint8_t *cs, ld::PeChunk *c,
                                    uint32_t value)
{
    bool inserted = false;
    ld::PeSymbol *s = pe_sym_insert(name, n, &inserted);
    s->used_in_regular = true;
    if (inserted || s->kind != ld::PeSymRegular) {
        pe_sym_replace(s, ld::PeSymRegular, f);
        pe_sym_set_coff(s, cs);
        s->chunk = c;
        s->value = value;
    } else
        pe_report_duplicate(s, f);
    return s;
}

static ld::PeSymbol *pe_add_common(ld::PeFile *f, const char *name, size_t n,
                                   uint64_t size, const uint8_t *cs,
                                   ld::PeChunk *c)
{
    bool inserted = false;
    ld::PeSymbol *s = pe_sym_insert(name, n, &inserted);
    s->used_in_regular = true;
    if (inserted ||
        (s->kind != ld::PeSymRegular && s->kind != ld::PeSymCommon) ||
        (s->kind == ld::PeSymCommon && size > s->value)) {
        pe_sym_replace(s, ld::PeSymCommon, f);
        pe_sym_set_coff(s, cs);
        s->chunk = c;
        s->value = size;
        c->sym = s;
        c->live =
            true; /* (and stays so when a later definition wins, as in lld) */
    }
    return s;
}

/* lld addAbsolute: from an object (cs) or the linker (cs NULL) */
static ld::PeSymbol *pe_add_absolute(const char *name, size_t n, uint64_t va,
                                     const uint8_t *cs, ld::PeFile *f)
{
    bool inserted = false;
    ld::PeSymbol *s = pe_sym_insert(name, n, &inserted);
    if (cs)
        s->used_in_regular = true;
    if (inserted || s->kind == ld::PeSymUndefined ||
        s->kind == ld::PeSymLazyArchive) {
        pe_sym_replace(s, ld::PeSymAbsolute, f);
        s->value = va;
        if (cs)
            pe_sym_set_coff(s, cs);
    } else if (s->kind == ld::PeSymAbsolute) {
        if (s->value != va)
            pe_report_duplicate(s, f);
    } else if (s->kind != ld::PeSymRegular && s->kind != ld::PeSymCommon)
        pe_report_duplicate(s, f);
    return s;
}

static ld::PeSymbol *pe_add_synthetic(const char *name, ld::PeChunk *c)
{
    bool inserted = false;
    ld::PeSymbol *s = pe_sym_insert(name, strlen(name), &inserted);
    if (inserted || s->kind == ld::PeSymUndefined ||
        s->kind == ld::PeSymLazyArchive) {
        pe_sym_replace(s, ld::PeSymSynthetic, nullptr);
        s->chunk = c;
    } else
        pe_report_duplicate(s, nullptr);
    return s;
}

static ld::PeSymbol *pe_add_lazy(ld::PeArchive *a, const char *name,
                                 uint32_t offset)
{
    bool inserted = false;
    ld::PeSymbol *s = pe_sym_insert(name, strlen(name), &inserted);
    if (inserted) {
        pe_sym_replace(s, ld::PeSymLazyArchive, nullptr);
        s->archive = a;
        s->member_offset = offset;
        return s;
    }
    if (s->kind != ld::PeSymUndefined || s->weak_alias || s->pending_load)
        return s;
    s->pending_load = true;
    pe_queue_member(a, offset, name);
    return s;
}

/* ---------------- COFF objects ---------------- */

static const char *pe_obj_symbol_name(ld::PeFile *f, const uint8_t *cs,
                                      size_t *len)
{
    if (common::vbytes_load_u32(cs) == 0) {
        uint32_t off = common::vbytes_load_u32(cs + 4);
        if (off < 4 || off >= f->strtab_size) {
            pe_error("%s: invalid symbol name offset %u", pe_file_name(f), off);
            *len = 0;
            return "";
        }
        const char *s = f->strtab + off;
        const char *e =
            static_cast<const char *>(memchr(s, 0, f->strtab_size - off));
        if (!e) {
            pe_error("%s: unterminated symbol name", pe_file_name(f));
            *len = 0;
            return "";
        }
        *len = static_cast<size_t>(e - s);
        return s;
    }
    const char *s = common::object_at<const char>(cs);
    size_t n = 0;
    while (n < 8 && s[n])
        n++;
    *len = n;
    return s;
}

static const uint8_t *pe_obj_sym(ld::PeFile *f, uint32_t i)
{
    return f->symtab + static_cast<size_t>(i) * CoffSymbolSize;
}

static void pe_file_chunk_add(ld::PeFile *f, ld::PeChunk *c)
{
    f->chunks.push_back(c);
}

static ld::PeChunk *pe_chunk_new(uint8_t kind)
{
    auto *c = static_cast<ld::PeChunk *>(
        pe_memory.allocate_zeroed(sizeof(ld::PeChunk)));
    c->kind = kind;
    c->live = true;
    c->has_data = true;
    c->align = 1;
    c->order = pe_chunk_order++;
    return c;
}

/* lld ObjFile::readSection: a chunk, or NULL when the section does not go to the output */
static ld::PeChunk *pe_section_read(ld::PeFile *f, uint32_t i, bool comdat)
{
    obj::CoffSectionHeader *h = &f->sections[i];
    const char *name = f->secnames[i];
    if (!strcmp(name, ".drectve")) {
        if (h->size_of_raw_data) {
            f->directives =
                common::object_at<const char>(f->data) + h->pointer_to_raw_data;
            f->directives_len = h->size_of_raw_data;
        }
        return nullptr;
    }
    if (!strcmp(name, ".llvm_addrsig") ||
        !strcmp(name, ".llvm.call-graph-profile"))
        return nullptr;
    if (cfg.debug < 2 && !strncmp(name, ".debug_", 7))
        return nullptr;
    if (h->characteristics & ImageScnLnkRemove)
        return nullptr;
    /* CodeView (.debug$S/T/P), the guard tables and .sxdata are not linked as data */
    if (!strcmp(name, ".debug") || !strncmp(name, ".debug$", 7) ||
        !strcmp(name, ".gfids$y") || !strcmp(name, ".giats$y") ||
        !strcmp(name, ".gljmp$y") || !strcmp(name, ".gehcont$y") ||
        !strcmp(name, ".sxdata"))
        return nullptr;
    if (!strcmp(name, ".rsrc") || !strncmp(name, ".rsrc$", 6)) {
        pe_error("%s: resource sections (.rsrc) are not supported by vlink",
                 pe_file_name(f));
        return nullptr;
    }
    ld::PeChunk *c = pe_chunk_new(ld::PeChunkSection);
    c->file = f;
    c->name = name;
    c->section_index = i;
    c->header_chars = h->characteristics;
    c->chars = h->characteristics &
               (0xfe000000u | ImageScnCntCode | ImageScnCntInitializedData |
                ImageScnCntUninitializedData);
    c->align = obj::coff_section_alignment(h->characteristics);
    c->size = h->size_of_raw_data;
    c->is_comdat = comdat;
    c->is_dwarf = !strncmp(name, ".debug_", 7);
    c->has_data = !(h->characteristics & ImageScnCntUninitializedData);
    if (c->has_data && c->size) {
        c->data = f->data + h->pointer_to_raw_data;
    } else {
        c->data = nullptr;
    }
    /* COMDAT sections are dead until --gc-sections marks them; without it everything is live */
    c->live = !cfg.gc || !comdat;
    uint32_t nrel = h->number_of_relocations;
    const uint8_t *rel = f->data + h->pointer_to_relocations;
    if ((h->characteristics & ImageScnLnkNrelocOvfl) && nrel) {
        /* the first record holds the real count and is not itself a relocation */
        rel += CoffRelocationSize;
        nrel--;
    }
    if (nrel) {
        c->relocs = rel;
    } else {
        c->relocs = nullptr;
    }
    c->nrelocs = nrel;
    pe_file_chunk_add(f, c);
    return c;
}

static bool pe_obj_validate(ld::PeFile *f)
{
    const uint8_t *d = f->data;
    size_t size = f->size;
    const char *fn = pe_file_name(f);
    if (size < CoffFileHeaderSize) {
        pe_error("%s: file is too small to be a COFF object", fn);
        return false;
    }
    uint16_t machine = common::vbytes_load_u16(d);
    if (machine == ImageFileMachineAmd64 && (pe_machine_name || pe_arm64())) {
        pe_error("%s: machine type x64 conflicts with %s", fn,
                 pe_machine_text());
        return false;
    }
    bool unknown_machine =
        machine == 0 && common::vbytes_load_u16(d + 2) != 0xffff;
    if (machine != pe_machine && !unknown_machine) {
        if (machine == 0 && common::vbytes_load_u16(d + 2) == 0xffff)
            pe_error("%s: bigobj COFF objects are not supported by vlink", fn);
        else
            pe_error("%s: machine type %#x conflicts with %s", fn, machine,
                     pe_machine_text());
        return false;
    }
    f->nsections = common::vbytes_load_u16(d + 2);
    uint32_t symptr = common::vbytes_load_u32(d + 8);
    f->nsyms = common::vbytes_load_u32(d + 12);
    uint16_t opt = common::vbytes_load_u16(d + 16);
    uint64_t shoff = CoffFileHeaderSize + static_cast<uint64_t>(opt);
    if (shoff + static_cast<uint64_t>(f->nsections) * CoffSectionHeaderSize >
        size) {
        pe_error("%s: section table extends past the end of the file", fn);
        return false;
    }
    if (f->nsyms) {
        if (static_cast<uint64_t>(symptr) +
                static_cast<uint64_t>(f->nsyms) * CoffSymbolSize + 4 >
            size) {
            pe_error("%s: symbol table extends past the end of the file", fn);
            return false;
        }
        f->symtab = d + symptr;
        const uint8_t *st =
            f->symtab + static_cast<size_t>(f->nsyms) * CoffSymbolSize;
        f->strtab_size = common::vbytes_load_u32(st);
        f->strtab_size = std::max<uint32_t>(f->strtab_size, 4);
        if (static_cast<uint64_t>(st - d) + f->strtab_size > size) {
            pe_error("%s: string table extends past the end of the file", fn);
            return false;
        }
        f->strtab = common::object_at<const char>(st);
    } else {
        static constexpr std::array<char, 4> empty{};
        f->strtab = empty.data();
        f->strtab_size = 4;
    }
    f->sections =
        static_cast<obj::CoffSectionHeader *>(pe_memory.allocate_zeroed(
            (static_cast<size_t>(f->nsections) + 1) * sizeof *f->sections));
    f->secnames = static_cast<const char **>(pe_memory.allocate_zeroed(
        (static_cast<size_t>(f->nsections) + 1) * sizeof *f->secnames));
    for (uint32_t i = 1; i <= f->nsections; i++) {
        const uint8_t *s =
            d + shoff + static_cast<size_t>(i - 1) * CoffSectionHeaderSize;
        obj::CoffSectionHeader *h = &f->sections[i];
        memcpy(h->name.data(), s, 8);
        h->name[8] = 0;
        h->virtual_size = common::vbytes_load_u32(s + 8);
        h->virtual_address = common::vbytes_load_u32(s + 12);
        h->size_of_raw_data = common::vbytes_load_u32(s + 16);
        h->pointer_to_raw_data = common::vbytes_load_u32(s + 20);
        h->pointer_to_relocations = common::vbytes_load_u32(s + 24);
        h->pointer_to_linenumbers = common::vbytes_load_u32(s + 28);
        h->number_of_relocations = common::vbytes_load_u16(s + 32);
        h->number_of_linenumbers = common::vbytes_load_u16(s + 34);
        h->characteristics = common::vbytes_load_u32(s + 36);
        if (h->name[0] == '/') {
            uint64_t off = 0;
            bool ok = h->name[1] != 0;
            if (h->name[1] == '/') {
                /* //BASE64 */
                for (int k = 2; k < 8 && h->name[static_cast<size_t>(k)]; k++) {
                    char ch = h->name[static_cast<size_t>(k)];
                    int v = 0;
                    if (ch >= 'A' && ch <= 'Z') {
                        v = ch - 'A';
                    } else if (ch >= 'a' && ch <= 'z') {
                        v = ch - 'a' + 26;
                    } else if (ch >= '0' && ch <= '9') {
                        v = ch - '0' + 52;
                    } else if (ch == '+') {
                        v = 62;
                    } else if (ch == '/') {
                        v = 63;
                    } else {
                        v = -1;
                    }
                    if (v < 0)
                        ok = false;
                    uint64_t selected = 0;
                    if (v < 0) {
                        selected = 0;
                    } else {
                        selected = static_cast<uint64_t>(v);
                    }
                    off = off * 64 + selected;
                }
            } else
                for (int k = 1; k < 8 && h->name[static_cast<size_t>(k)]; k++) {
                    if (h->name[static_cast<size_t>(k)] < '0' ||
                        h->name[static_cast<size_t>(k)] > '9')
                        ok = false;
                    off = off * 10 + static_cast<uint64_t>(
                                         h->name[static_cast<size_t>(k)] - '0');
                }
            if (!ok || off < 4 || off >= f->strtab_size ||
                !memchr(f->strtab + off, 0, f->strtab_size - off)) {
                pe_error("%s: invalid section name %.8s", fn, h->name.data());
                return false;
            }
            f->secnames[i] = f->strtab + off;
        } else
            f->secnames[i] = pe_strndup(h->name.data(), strlen(h->name.data()));
        if (h->characteristics & ImageScnLnkNrelocOvfl) {
            if (h->number_of_relocations == 0xffff &&
                static_cast<uint64_t>(h->pointer_to_relocations) +
                        CoffRelocationSize <=
                    size)
                h->number_of_relocations =
                    common::vbytes_load_u32(d + h->pointer_to_relocations);
        }
        if (!(h->characteristics & ImageScnCntUninitializedData) &&
            h->size_of_raw_data &&
            static_cast<uint64_t>(h->pointer_to_raw_data) +
                    h->size_of_raw_data >
                size) {
            pe_error("%s: section %u extends past the end of the file", fn, i);
            return false;
        }
        if (h->number_of_relocations &&
            static_cast<uint64_t>(h->pointer_to_relocations) +
                    static_cast<uint64_t>(h->number_of_relocations) *
                        CoffRelocationSize >
                size) {
            pe_error(
                "%s: relocations of section %u extend past the end of the file",
                fn, i);
            return false;
        }
    }
    return true;
}

static ld::PeSymbol *pe_local_new(ld::PeFile *f, const uint8_t *cs,
                                  uint8_t kind)
{
    auto *s = static_cast<ld::PeSymbol *>(
        pe_memory.allocate_zeroed(sizeof(ld::PeSymbol)));
    size_t n = 0;
    const char *name = pe_obj_symbol_name(f, cs, &n);
    s->name =
        name; /* (into the mapped file: not NUL-terminated for 8-byte short names) */
    s->name_len = static_cast<uint32_t>(n);
    s->kind = kind;
    s->external = false;
    s->file = f;
    pe_sym_set_coff(s, cs);
    return s;
}

static bool pe_coff_is_section_definition(const uint8_t *cs)
{
    auto secnum = static_cast<int16_t>(common::vbytes_load_u16(cs + 12));
    uint8_t sc = cs[16], naux = cs[17];
    if (!naux)
        return false;
    bool appdomain = sc == ImageSymClassExternal && secnum == ImageSymAbsolute;
    if (!appdomain && sc != ImageSymClassStatic)
        return false;
    return common::vbytes_load_u32(cs + 8) == 0;
}

/* lld ObjFile::createRegular */
static ld::PeSymbol *pe_create_regular(ld::PeFile *f, const uint8_t *cs)
{
    auto secnum = static_cast<int16_t>(common::vbytes_load_u16(cs + 12));
    ld::PeChunk *sc = f->sparse[secnum];
    if (sc == PE_PENDING_COMDAT)
        sc = nullptr;
    if (cs[16] == ImageSymClassExternal) {
        size_t n = 0;
        const char *name = pe_obj_symbol_name(f, cs, &n);
        if (sc)
            return pe_add_regular(f, name, n, cs, sc,
                                  common::vbytes_load_u32(cs + 8));
        if (n > 6 && !memcmp(name, ".weak.", 6))
            return nullptr;
        return pe_add_undefined(name, n, f, false);
    }
    if (!sc)
        return nullptr;
    ld::PeSymbol *s = pe_local_new(f, cs, ld::PeSymRegular);
    s->chunk = sc;
    s->value = common::vbytes_load_u32(cs + 8);
    return s;
}

/* lld readAssociativeDefinition: read the section if its parent prevails */
static void pe_read_associative(ld::PeFile *f, uint32_t secnum, uint32_t parent)
{
    ld::PeChunk *p = f->sparse[parent];
    if (p == PE_PENDING_COMDAT)
        return; /* (a parent read later, or without symbols: lld reports and keeps it pending) */
    if (!p) {
        f->sparse[secnum] = nullptr;
        return;
    }
    ld::PeChunk *c = pe_section_read(f, secnum, true);
    f->sparse[secnum] = c;
    if (!c)
        return;
    c->selection = ImageComdatSelectAssociative;
    c->assoc_next = nullptr;
    ld::PeChunk **tail = &p->assoc_first;
    while (*tail)
        tail = &(*tail)->assoc_next;
    *tail = c;
}

static void pe_comdat_duplicate(ld::PeSymbol *leader, ld::PeFile *f)
{
    pe_report_duplicate(leader, f);
}

/* lld ObjFile::initializeChunks + initializeSymbols; false on a malformed file */
static bool pe_obj_parse(ld::PeFile *f)
{
    if (!pe_obj_validate(f))
        return false;
    f->sparse = static_cast<ld::PeChunk **>(pe_memory.allocate_zeroed(
        (static_cast<size_t>(f->nsections) + 1) * sizeof *f->sparse));
    for (uint32_t i = 1; i <= f->nsections; i++) {
        if (f->sections[i].characteristics & ImageScnLnkComdat)
            f->sparse[i] = PE_PENDING_COMDAT;
        else {
            f->sparse[i] = pe_section_read(f, i, false);
        }
    }
    f->syms = static_cast<ld::PeSymbol **>(pe_memory.allocate_zeroed(
        (static_cast<size_t>(f->nsyms) + 1) * sizeof *f->syms));
    const auto **comdat_defs =
        static_cast<const uint8_t **>(pe_memory.allocate_zeroed(
            (static_cast<size_t>(f->nsections) + 1) * sizeof(const uint8_t *)));
    auto *pending = static_cast<uint32_t *>(pe_memory.allocate_zeroed(
        (static_cast<size_t>(f->nsyms) + 1) * sizeof(uint32_t)));
    uint32_t npending = 0;
    struct {
        ld::PeSymbol *sym;
        uint32_t tag;
        uint32_t characteristics;
    } *weak = static_cast<decltype(weak)>(pe_memory.allocate_zeroed(
        (static_cast<size_t>(f->nsyms) + 1) * sizeof *weak));
    uint32_t nweak = 0;
    const char *fn = pe_file_name(f);
    struct {
        const char *s;
        size_t n;
        uint32_t sec;
    } *prevailing_names = static_cast<decltype(prevailing_names)>(
        pe_memory.allocate_zeroed((static_cast<size_t>(f->nsections) + 1) *
                                  sizeof *prevailing_names));
    uint32_t nprevailing = 0;

    for (uint32_t i = 0; i < f->nsyms; i++) {
        const uint8_t *cs = pe_obj_sym(f, i);
        auto secnum = static_cast<int16_t>(common::vbytes_load_u16(cs + 12));
        uint8_t sc = cs[16], naux = cs[17];
        uint32_t value = common::vbytes_load_u32(cs + 8);
        if (static_cast<uint64_t>(i) + naux >= f->nsyms) {
            pe_error("%s: symbol %u: auxiliary records past the end of the "
                     "symbol table",
                     fn, i);
            return false;
        }
        size_t nlen = 0;
        const char *name = pe_obj_symbol_name(f, cs, &nlen);
        if (pe_error_count)
            return false;
        if (secnum == ImageSymUndefined && sc != ImageSymClassWeakExternal &&
            !(sc == ImageSymClassExternal && value != 0)) {
            /* undefined */
            f->syms[i] = pe_add_undefined(name, nlen, f, false);
        } else if (sc == ImageSymClassWeakExternal) {
            if (!naux) {
                pe_error("%s: weak external %.*s without auxiliary record", fn,
                         static_cast<int>(nlen), name);
                return false;
            }
            const uint8_t *aux = pe_obj_sym(f, i + 1);
            f->syms[i] = pe_add_undefined(name, nlen, f, true);
            weak[nweak].sym = f->syms[i];
            weak[nweak].tag = common::vbytes_load_u32(aux);
            weak[nweak].characteristics = common::vbytes_load_u32(aux + 4);
            nweak++;
        } else if (secnum == ImageSymUndefined) {
            /* COMMON: external, section 0, value = size */
            ld::PeChunk *c = pe_chunk_new(ld::PeChunkCommon);
            c->file = f;
            c->name = ".bss";
            c->chars = ImageScnCntUninitializedData | ImageScnMemRead |
                       ImageScnMemWrite;
            c->has_data = false;
            c->size = value;
            uint32_t a = 1;
            while (a < value && a < 32)
                a <<= 1;
            c->align = a;
            c->live = false; /* emitted once its symbol has won at some point */
            pe_file_chunk_add(f, c);
            f->syms[i] = pe_add_common(f, name, nlen, value, cs, c);
        } else if (secnum == ImageSymAbsolute) {
            if (nlen == 8 && !memcmp(name, "@feat.00", 8))
                f->feat00 = value;
            if ((nlen == 8 && !memcmp(name, "@feat.00", 8)) ||
                (nlen == 8 && !memcmp(name, "@comp.id", 8)))
                f->syms[i] = nullptr;
            else if (sc == ImageSymClassExternal)
                f->syms[i] = pe_add_absolute(name, nlen, value, cs, f);
            else {
                ld::PeSymbol *s = pe_local_new(f, cs, ld::PeSymAbsolute);
                s->value = value;
                s->storage_class =
                    0; /* lld's DefinedAbsolute: written as an external without type */
                f->syms[i] = s;
            }
        } else if (secnum == ImageSymDebug) {
            f->syms[i] = nullptr;
        } else if (secnum < 0 || static_cast<uint32_t>(secnum) > f->nsections) {
            pe_error("%s: %.*s should not refer to non-existent section %d", fn,
                     static_cast<int>(nlen), name, secnum);
            return false;
        } else if (comdat_defs[secnum]) {
            /* the COMDAT leader */
            const uint8_t *def = comdat_defs[secnum];
            comdat_defs[secnum] = nullptr;
            uint8_t selection = def[14];
            ld::PeSymbol *leader = nullptr;
            bool prevailing = false;
            if (sc == ImageSymClassExternal) {
                bool inserted = false;
                leader = pe_sym_insert(name, nlen, &inserted);
                leader->used_in_regular = true;
                if (inserted || leader->kind != ld::PeSymRegular) {
                    pe_sym_replace(leader, ld::PeSymRegular, f);
                    pe_sym_set_coff(leader, cs);
                    leader->is_comdat = true;
                    leader->value = value;
                    prevailing = true;
                } else {
                    prevailing = false;
                    if (!leader->is_comdat)
                        pe_report_duplicate(leader, f);
                }
            } else {
                leader = pe_local_new(f, cs, ld::PeSymRegular);
                leader->value = value;
                prevailing = true;
            }
            if (!prevailing && leader->is_comdat && leader->chunk) {
                /* lld handleComdatSelection */
                ld::PeChunk *lc = leader->chunk;
                uint8_t lsel = lc->selection;
                uint32_t nsize = f->sections[secnum].size_of_raw_data;
                if ((selection == ImageComdatSelectAny &&
                     lsel == ImageComdatSelectLargest) ||
                    (selection == ImageComdatSelectLargest &&
                     lsel == ImageComdatSelectAny))
                    lsel = selection = ImageComdatSelectLargest;
                if ((selection == ImageComdatSelectAny &&
                     lsel == ImageComdatSelectSameSize) ||
                    (selection == ImageComdatSelectSameSize &&
                     lsel == ImageComdatSelectAny))
                    lsel = selection = ImageComdatSelectSameSize;
                if (selection != lsel)
                    pe_comdat_duplicate(leader, f);
                else
                    switch (selection) {
                    case ImageComdatSelectNoduplicates:
                        pe_comdat_duplicate(leader, f);
                        break;
                    case ImageComdatSelectSameSize:
                        if (lc->size != nsize)
                            pe_comdat_duplicate(leader, f);
                        break;
                    case ImageComdatSelectExactMatch:
                        if (lc->size != nsize ||
                            (lc->has_data &&
                             f->sections[secnum].size_of_raw_data &&
                             !(f->sections[secnum].characteristics &
                               ImageScnCntUninitializedData) &&
                             memcmp(lc->data,
                                    f->data +
                                        f->sections[secnum].pointer_to_raw_data,
                                    nsize)))
                            pe_comdat_duplicate(leader, f);
                        break;
                    case ImageComdatSelectLargest:
                        if (lc->size < nsize) {
                            pe_sym_replace(leader, ld::PeSymRegular, f);
                            pe_sym_set_coff(leader, cs);
                            leader->is_comdat = true;
                            leader->value = value;
                            prevailing = true;
                        }
                        break;
                    default:
                        break;
                    }
            }
            if (prevailing) {
                ld::PeChunk *c =
                    pe_section_read(f, static_cast<uint32_t>(secnum), true);
                f->sparse[secnum] = c;
                if (c) {
                    c->leader = leader;
                    c->selection = selection;
                    leader->chunk = c;
                } else if (leader->external) {
                    /* (a COMDAT .drectve or debug section: no chunk) */
                    leader->chunk = nullptr;
                }
                if (!c && !leader->external) {
                    f->syms[i] = nullptr;
                    i += naux;
                    continue;
                }
            } else
                f->sparse[secnum] = nullptr;
            f->syms[i] = leader;
            /* lld recordPrevailingSymbolForMingw */
            ld::PeChunk *pc = f->sparse[secnum];
            if (prevailing && pc && (pc->chars & ImageScnMemExecute)) {
                const char *dollar = strchr(pc->name, '$');
                const char *suffix = nullptr;
                if (dollar) {
                    suffix = dollar + 1;
                } else {
                    suffix = "";
                }
                uint32_t k2 = 0;
                while (
                    k2 < nprevailing &&
                    !(prevailing_names[k2].n == strlen(suffix) &&
                      !memcmp(prevailing_names[k2].s, suffix, strlen(suffix))))
                    k2++;
                if (k2 == nprevailing)
                    nprevailing++;
                prevailing_names[k2].s = suffix;
                prevailing_names[k2].n = strlen(suffix);
                prevailing_names[k2].sec = static_cast<uint32_t>(secnum);
            }
        } else if (f->sparse[secnum] == PE_PENDING_COMDAT) {
            if (naux && pe_coff_is_section_definition(cs) &&
                sc == ImageSymClassStatic) {
                const uint8_t *def = pe_obj_sym(f, i + 1);
                if (def[14] != ImageComdatSelectAssociative)
                    comdat_defs[secnum] = def;
                if (def[14] == ImageComdatSelectNewest ||
                    def[14] > ImageComdatSelectLargest) {
                    pe_error("%s: unknown comdat type %u for %.*s", fn, def[14],
                             static_cast<int>(nlen), name);
                    return false;
                }
            }
            pending[npending++] = i;
        } else {
            f->syms[i] = pe_create_regular(f, cs);
            if (f->syms[i] && !f->syms[i]->external &&
                pe_coff_is_section_definition(cs))
                f->syms[i]->storage_class =
                    ImageSymClassSection; /* (marks "not written") */
        }
        i += naux;
    }

    for (uint32_t k = 0; k < npending; k++) {
        uint32_t i = pending[k];
        const uint8_t *cs = pe_obj_sym(f, i);
        auto secnum = static_cast<int16_t>(common::vbytes_load_u16(cs + 12));
        if (cs[17] && pe_coff_is_section_definition(cs) &&
            cs[16] == ImageSymClassStatic) {
            const uint8_t *def = pe_obj_sym(f, i + 1);
            if (def[14] == ImageComdatSelectAssociative) {
                uint32_t parent = common::vbytes_load_u16(def + 12);
                if (parent == 0 || parent > f->nsections ||
                    static_cast<int32_t>(parent) == secnum) {
                    pe_error("%s: associative comdat %s has invalid reference "
                             "to section %u",
                             fn, f->secnames[secnum], parent);
                    return false;
                }
                pe_read_associative(f, static_cast<uint32_t>(secnum), parent);
            } else {
                /* MinGW: .pdata$F, .xdata$F, .eh_frame$F belong to the prevailing .text$F (lld maybeAssociateSEHForMingw) */
                size_t nlen = 0;
                const char *nm = pe_obj_symbol_name(f, cs, &nlen);
                size_t pre = 0;
                if (nlen > 7 &&
                    (!memcmp(nm, ".pdata$", 7) || !memcmp(nm, ".xdata$", 7))) {
                    pre = 7;
                } else if (nlen > 10 && !memcmp(nm, ".eh_frame$", 10)) {
                    pre = 10;
                } else {
                    pre = 0;
                }
                if (pre)
                    for (uint32_t k2 = 0; k2 < nprevailing; k2++)
                        if (prevailing_names[k2].n == nlen - pre &&
                            !memcmp(prevailing_names[k2].s, nm + pre,
                                    nlen - pre)) {
                            pe_read_associative(f,
                                                static_cast<uint32_t>(secnum),
                                                prevailing_names[k2].sec);
                            break;
                        }
            }
        }
        if (f->sparse[secnum] == PE_PENDING_COMDAT) {
            pe_log(
                "comdat section %s without leader and unassociated, discarding",
                f->secnames[secnum]);
            continue;
        }
        f->syms[i] = pe_create_regular(f, cs);
        if (f->syms[i] && !f->syms[i]->external &&
            pe_coff_is_section_definition(cs))
            f->syms[i]->storage_class = ImageSymClassSection;
    }

    for (uint32_t k = 0; k < nweak; k++) {
        if (weak[k].tag >= f->nsyms) {
            pe_error("%s: weak external %s refers to symbol %u past the end",
                     fn, weak[k].sym->name, weak[k].tag);
            return false;
        }
        ld::PeSymbol *target = f->syms[weak[k].tag];
        ld::PeSymbol *u = weak[k].sym;
        bool anti = weak[k].characteristics == ImageWeakExternAntiDependency;
        if (u->kind != ld::PeSymUndefined)
            continue;
        if (u->weak_alias && u->weak_alias != target) {
            if (anti)
                continue;
            if (!u->weak_anti_dependency) {
                if (cfg.allow_duplicate_weak)
                    continue;
                pe_report_duplicate(u, f);
            }
        }
        u->weak_alias = target;
        u->weak_anti_dependency = anti;
    }
    return true;
}

/* ---------------- short import records ---------------- */

static ld::PeSymbol *pe_add_import_data(const char *name, ld::PeFile *f)
{
    bool inserted = false;
    ld::PeSymbol *s = pe_sym_insert(name, strlen(name), &inserted);
    s->used_in_regular = true;
    if (inserted || s->kind == ld::PeSymUndefined ||
        s->kind == ld::PeSymLazyArchive) {
        pe_sym_replace(s, ld::PeSymImportData, f);
        return s;
    }
    pe_report_duplicate(s, f);
    return nullptr;
}

static bool pe_import_parse(ld::PeFile *f)
{
    const uint8_t *d = f->data;
    if (f->size < CoffImportHeaderSize ||
        f->size != CoffImportHeaderSize +
                       static_cast<size_t>(common::vbytes_load_u32(d + 12))) {
        pe_error("%s: broken import library", pe_file_name(f));
        return false;
    }
    uint16_t machine = common::vbytes_load_u16(d + 6);
    if (machine != pe_machine) {
        pe_error("%s: machine type %#x conflicts with %s", pe_file_name(f),
                 machine, pe_machine_text());
        return false;
    }
    const char *p = common::object_at<const char>(d) + CoffImportHeaderSize,
               *end = common::object_at<const char>(d) + f->size;
    const char *z1 =
        static_cast<const char *>(memchr(p, 0, static_cast<size_t>(end - p)));
    if (!z1) {
        pe_error("%s: broken import library", pe_file_name(f));
        return false;
    }
    const char *dll = z1 + 1;
    const void *selected = nullptr;
    if (dll < end) {
        selected = memchr(dll, 0, static_cast<size_t>(end - dll));
    } else {
        selected = nullptr;
    }
    const char *z2 = static_cast<const char *>(selected);
    if (!z2) {
        pe_error("%s: broken import library", pe_file_name(f));
        return false;
    }
    const char *name = pe_strndup(p, static_cast<size_t>(z1 - p));
    f->dll_name = pe_strndup(dll, static_cast<size_t>(z2 - dll));
    f->hint = common::vbytes_load_u16(d + 16);
    uint16_t t = common::vbytes_load_u16(d + 18);
    f->import_type = t & 3;
    f->name_type = (t >> 2) & 7;
    switch (f->name_type) {
    case ImportOrdinal:
        f->external_name = "";
        break;
    case ImportName:
        f->external_name = name;
        break;
    case ImportNameNoprefix:
    case ImportNameUndecorate: {
        const char *e = name;
        if (*e == '?' || *e == '@' || *e == '_')
            e++;
        if (f->name_type == ImportNameUndecorate) {
            const char *at = strchr(e, '@');
            if (at) {
                f->external_name = pe_strndup(e, static_cast<size_t>(at - e));
            } else {
                f->external_name = e;
            }
        } else
            f->external_name = e;
        break;
    }
    case ImportNameExportas: {
        const char *x = z2 + 1;
        const void *selected_2 = nullptr;
        if (x < end) {
            selected_2 = memchr(x, 0, static_cast<size_t>(end - x));
        } else {
            selected_2 = nullptr;
        }
        const char *z3 = static_cast<const char *>(selected_2);
        if (z3) {
            f->external_name = pe_strndup(x, static_cast<size_t>(z3 - x));
        } else {
            f->external_name = "";
        }
        break;
    }
    default:
        pe_error("%s: unknown import name type %u", pe_file_name(f),
                 f->name_type);
        return false;
    }
    f->live = !cfg.gc;
    f->thunk_live = f->live;
    f->imp_sym = pe_add_import_data(pe_format("__imp_%s", name), f);
    if (!f->imp_sym)
        return true;
    if (f->import_type == ImportConst)
        (void)pe_add_import_data(name, f);
    if (f->import_type == ImportCode) {
        bool inserted = false;
        ld::PeSymbol *s = pe_sym_insert(name, strlen(name), &inserted);
        s->used_in_regular = true;
        if (inserted || s->kind == ld::PeSymUndefined ||
            s->kind == ld::PeSymLazyArchive) {
            pe_sym_replace(s, ld::PeSymImportThunk, f);
            s->wrapped = f->imp_sym;
            ld::PeChunk *c = pe_chunk_new(ld::PeChunkImportThunk);
            c->name = ".text";
            c->chars = ImageScnCntCode | ImageScnMemExecute | ImageScnMemRead;
            c->size = 6;
            c->align = 16;
            if (pe_arm64()) {
                c->size = 12;
                c->align = 4;
            }
            c->sym = f->imp_sym;
            c->file = f;
            s->chunk = c;
            f->thunk_sym = s;
        } else
            pe_report_duplicate(s, f);
    }
    return true;
}

/* ---------------- archives ---------------- */

static uint32_t pe_be32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) << 24 |
           static_cast<uint32_t>(p[1]) << 16 |
           static_cast<uint32_t>(p[2]) << 8 | p[3];
}

/* a header fits at the cursor */
static bool pe_archive_has_member(const common::ArchiveCursor &cursor)
{
    return cursor.offset + common::VarchiveHeaderSize <= cursor.size;
}

/* the size field is a number and spaces, as lld requires */
static bool pe_archive_size_valid(const common::ArchiveMember &member)
{
    const char *p = member.header + 48; /* (the header's "`" ends both spans) */
    p += strspn(p, "0123456789");
    p += strspn(p, " ");
    return p == member.header + 58;
}

/* the member at the cursor; false and an error if it is malformed */
static bool pe_archive_read(ld::PeArchive *a, common::ArchiveCursor *cursor,
                            common::ArchiveMember *member)
{
    if (!common::archive_member_next(cursor, member)) {
        pe_error("%s: truncated archive member header", a->path);
        return false;
    }
    if (!member->header_valid) {
        pe_error("%s: malformed archive member header at %zu", a->path,
                 member->header_offset);
        return false;
    }
    if (!member->data_fits || !pe_archive_size_valid(*member)) {
        pe_error("%s: archive member at %zu extends past the end of the file",
                 a->path, member->header_offset);
        return false;
    }
    if (member->kind == common::ArchiveMemberKind::File && !member->name) {
        pe_error("%s: invalid long member name", a->path);
        return false;
    }
    return true;
}

/* the member whose header is at offset */
static bool pe_archive_member(ld::PeArchive *a, uint32_t offset,
                              common::ArchiveMember *member)
{
    common::ArchiveCursor cursor = a->cursor;
    cursor.offset = offset;
    return pe_archive_read(a, &cursor, member);
}

/* the external symbols an object in an archive defines; malformed: none (the
   object's own reading says why, if it is ever read) */
static void pe_archive_object_index(const common::ArchiveMember &member,
                                    common::vector<ld::PeArchiveSymbol> *out)
{
    const uint8_t *d = member.data;
    if (member.size < CoffFileHeaderSize ||
        common::vbytes_load_u16(d) != pe_machine)
        return;
    const uint64_t at = common::vbytes_load_u32(d + 8),
                   n = common::vbytes_load_u32(d + 12);
    const uint64_t strings = at + n * CoffSymbolSize;
    if (!at || strings > member.size)
        return;
    for (uint64_t i = 0; i < n;) {
        const uint8_t *symbol = d + at + i * CoffSymbolSize;
        const uint16_t section = common::vbytes_load_u16(symbol + 12);
        const bool is_common = !section && common::vbytes_load_u32(symbol + 8);
        i += 1 + uint64_t{symbol[17]};
        if (symbol[16] != ImageSymClassExternal &&
            symbol[16] != ImageSymClassWeakExternal)
            continue;
        if (!section && !is_common && symbol[16] != ImageSymClassWeakExternal)
            continue;
        const uint8_t *name = symbol;
        size_t limit = 8;
        if (!common::vbytes_load_u32(symbol)) {
            const uint64_t offset =
                strings + common::vbytes_load_u32(symbol + 4);
            if (offset >= member.size)
                return;
            name = d + offset;
            limit = member.size - offset;
        }
        const auto *end = static_cast<const uint8_t *>(memchr(name, 0, limit));
        const size_t length = end ? static_cast<size_t>(end - name) : limit;
        auto *copy = static_cast<char *>(pe_memory.allocate_zeroed(length + 1));
        memcpy(copy, name, length);
        out->push_back({.name = copy,
                        .offset = static_cast<uint32_t>(member.header_offset)});
    }
}

/* an archive without a symbol table (macOS' ar indexes Mach-O alone): one
   made of its members' */
static bool pe_archive_index(ld::PeArchive *a)
{
    common::vector<ld::PeArchiveSymbol> found;
    common::ArchiveCursor cursor = a->cursor;
    bool valid = true;
    while (valid && pe_archive_has_member(cursor)) {
        common::ArchiveMember member{};
        valid = pe_archive_read(a, &cursor, &member);
        if (valid && member.kind == common::ArchiveMemberKind::File)
            pe_archive_object_index(member, &found);
        if (valid)
            common::archive_cursor_advance(&cursor, &member);
    }
    a->nsymbols = found.size();
    a->symbols = static_cast<ld::PeArchiveSymbol *>(pe_memory.allocate_zeroed(
        (size_t{a->nsymbols} + 1) * sizeof(ld::PeArchiveSymbol)));
    for (uint32_t i = 0; i < a->nsymbols; i++)
        a->symbols[i] = found[i];
    found.release();
    return valid;
}

static ld::PeArchive *pe_archive_open(const char *path, const uint8_t *data,
                                      size_t size)
{
    auto *a = static_cast<ld::PeArchive *>(
        pe_memory.allocate_zeroed(sizeof(ld::PeArchive)));
    a->path = path;
    a->data = data;
    a->size = size;
    pe_archives.push_back(a);
    common::archive_cursor_init(&a->cursor, data, size);
    if (a->cursor.thin) {
        pe_error("%s: thin archives are not supported by vlink", path);
        return nullptr;
    }
    const uint8_t *first = nullptr, *second = nullptr;
    size_t first_size = 0, second_size = 0;
    /* the special members: "/" (once or twice) and "//" */
    for (int k = 0; k < 3 && pe_archive_has_member(a->cursor); k++) {
        common::ArchiveCursor next = a->cursor;
        common::ArchiveMember member{};
        if (!pe_archive_read(a, &next, &member))
            return nullptr;
        if (!memcmp(member.header, "/ ", 2)) {
            if (!first) {
                first = member.data;
                first_size = member.size;
            } else {
                second = member.data;
                second_size = member.size;
            }
        } else if (member.kind != common::ArchiveMemberKind::LongNames)
            break;
        common::archive_cursor_advance(&next, &member);
        a->cursor = next;
    }
    if (second) {
        /* Microsoft's sorted table: members, offsets, symbols, 1-based indices, names */
        if (second_size < 4)
            goto bad;
        uint32_t m = common::vbytes_load_u32(second);
        if (static_cast<uint64_t>(4) + static_cast<uint64_t>(m) * 4 + 4 >
            second_size)
            goto bad;
        uint32_t n =
            common::vbytes_load_u32(second + 4 + static_cast<size_t>(m) * 4);
        const uint8_t *idx = second + 8 + static_cast<size_t>(m) * 4;
        if (static_cast<uint64_t>(8) + static_cast<uint64_t>(m) * 4 +
                static_cast<uint64_t>(n) * 2 >
            second_size)
            goto bad;
        const char *names = common::object_at<const char>(idx) +
                            static_cast<size_t>(n) * 2,
                   *nend = common::object_at<const char>(second) + second_size;
        a->symbols = static_cast<decltype(a->symbols)>(
            pe_memory.allocate_zeroed(n * sizeof *a->symbols));
        for (uint32_t i = 0; i < n; i++) {
            const void *selected = nullptr;
            if (names < nend) {
                selected = memchr(names, 0, static_cast<size_t>(nend - names));
            } else {
                selected = nullptr;
            }
            const char *z = static_cast<const char *>(selected);
            uint16_t ix =
                common::vbytes_load_u16(idx + static_cast<size_t>(i) * 2);
            if (!z || ix == 0 || ix > m)
                goto bad;
            a->symbols[i].name = names;
            a->symbols[i].offset = common::vbytes_load_u32(
                second + 4 + static_cast<size_t>(ix - 1) * 4);
            names = z + 1;
        }
        a->nsymbols = n;
    } else if (first) {
        if (first_size < 4)
            goto bad;
        uint32_t n = pe_be32(first);
        if (static_cast<uint64_t>(4) + static_cast<uint64_t>(n) * 4 >
            first_size)
            goto bad;
        const char *names = common::object_at<const char>(first) + 4 +
                            static_cast<size_t>(n) * 4,
                   *nend = common::object_at<const char>(first) + first_size;
        a->symbols = static_cast<decltype(a->symbols)>(
            pe_memory.allocate_zeroed(n * sizeof *a->symbols));
        for (uint32_t i = 0; i < n; i++) {
            const void *selected_2 = nullptr;
            if (names < nend) {
                selected_2 =
                    memchr(names, 0, static_cast<size_t>(nend - names));
            } else {
                selected_2 = nullptr;
            }
            const char *z = static_cast<const char *>(selected_2);
            if (!z)
                goto bad;
            a->symbols[i].name = names;
            a->symbols[i].offset =
                pe_be32(first + 4 + static_cast<size_t>(i) * 4);
            names = z + 1;
        }
        a->nsymbols = n;
    } else if (!pe_archive_index(a)) {
        return nullptr;
    }
    return a;
bad:
    pe_error("%s: malformed archive symbol table", path);
    return nullptr;
}

/* lld ArchiveFile::addMember's "seen" set: true the first time */
} // namespace ld
