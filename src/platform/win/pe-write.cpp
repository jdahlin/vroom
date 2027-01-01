/* pe-write.cpp: the PE linker's file writer (see the comment below). */

namespace ld
{
/*
 * The file: section contents with relocations applied (x86-64 COFF types),
 * the synthetic chunks, DOS stub, PE32+ headers and data directories, the
 * section table, the COFF symbol table and string table lld writes for
 * MinGW (debug sections' long names, defined symbols per object in symbol
 * order), sorted .pdata, the TLS directory's alignment, and the build id:
 * XXH3-64 of the file with the time stamps still zero, then the time stamp
 * (SOURCE_DATE_EPOCH, the time, or 0 with --no-insert-timestamp).
 */

struct PeOutSymbol {
    std::array<uint8_t, CoffSymbolSize> raw;
    int32_t str;
};
static common::vector<PeOutSymbol> pe_out_symbols;
/* the string table: lld builds it with StringTableBuilder(WinCOFF), so the strings are
   deduplicated, sorted by their reversed text (descending) and tails are shared */
struct PeString {
    const char *s;
    uint32_t n, offset;
};
static common::vector<PeString> pe_strings;
static char *pe_strtab;
static size_t pe_strtab_size;
static uint64_t pe_symtab_offset;
static uint32_t pe_section_string_count;

static void pe_write_reset()
{
    pe_out_symbols.release();
    pe_strings.release();
    pe_strtab = nullptr;
    pe_strtab_size = 0;
    pe_symtab_offset = 0;
    pe_section_string_count = 0;
}

static int32_t pe_strtab_add(const char *s, size_t n)
{
    PeString x = {.s = s, .n = static_cast<uint32_t>(n), .offset = 0};
    pe_strings.push_back(x);
    return static_cast<int32_t>(pe_strings.size()) - 1;
}

/* two groups, each sorted and tail-merged on its own (common/string-table.h): section names first, then symbol names */
static size_t pe_strtab_group(uint32_t from, uint32_t to, size_t size)
{
    if (from >= to)
        return size;
    auto *v = static_cast<common::StringRef *>(
        pe_memory.allocate((to - from) * sizeof(common::StringRef)));
    for (uint32_t i = from; i < to; i++)
        v[i - from] = VCC_LITERAL(common::StringRef, pe_strings[i].s,
                                  pe_strings[i].n, &pe_strings[i].offset);
    size =
        common::string_table_layout(v, to - from, static_cast<uint32_t>(size));
    common::string_table_fill(common::object_at<uint8_t>(pe_strtab), v,
                              to - from, 4);
    return size;
}

static void pe_strtab_finalize()
{
    if (pe_strings.empty())
        return;
    size_t total = 0;
    for (auto &pe_string : pe_strings)
        total += pe_string.n + 1;
    pe_strtab = static_cast<char *>(pe_memory.allocate(total + 1));
    size_t size = pe_strtab_group(0, pe_section_string_count, 4);
    size = pe_strtab_group(pe_section_string_count, pe_strings.size(), size);
    pe_strtab_size = size - 4;
}

/* the chunk a symbol is in: an __imp_ symbol (also a copy made by auto-import) is its file's IAT slot */
static ld::PeChunk *pe_sym_chunk(const ld::PeSymbol *s)
{
    if (s->kind == ld::PeSymImportData) {
        if (s->file) {
            return s->file->location;
        }
        return nullptr;
    }
    return s->chunk;
}

/* the symbol's RVA (lld Defined::getRVA) */
static uint64_t pe_symbol_rva(const ld::PeSymbol *s)
{
    ld::PeChunk *c = pe_sym_chunk(s);
    switch (s->kind) {
    case ld::PeSymRegular: {
        if (c) {
            return static_cast<uint64_t>(c->rva) + s->value;
        }
        return 0;
    }
    case ld::PeSymCommon:
    case ld::PeSymImportData:
    case ld::PeSymImportThunk:
    case ld::PeSymLocalImport: {
        if (c) {
            return c->rva;
        }
        return 0;
    }
    case ld::PeSymSynthetic: {
        if (c) {
            return static_cast<uint64_t>(c->rva) + s->value;
        }
        return 0;
    }
    case ld::PeSymAbsolute:
        return s->value - cfg.image_base;
    default:
        return 0;
    }
}

static ld::PeOutput *pe_symbol_output(const ld::PeSymbol *s)
{
    if (s->kind == ld::PeSymAbsolute || s->kind == ld::PeSymUndefined ||
        s->kind == ld::PeSymLazyArchive)
        return nullptr;
    ld::PeChunk *c = pe_sym_chunk(s);
    if (!c || !c->os || c->os->removed)
        return nullptr;
    if ((c->kind == ld::PeChunkSection || c->kind == ld::PeChunkCommon) &&
        !c->live)
        return nullptr;
    return c->os;
}

/* ---------------- symbol table (lld createSymbolAndStringTable) ---------------- */

static void pe_symbol_emit(ld::PeSymbol *d)
{
    PeOutSymbol o{};
    memset(&o, 0, sizeof o);
    o.str = -1;
    uint8_t *p = o.raw.data();
    if (d->kind == ld::PeSymAbsolute) {
        common::vbytes_store_u32(p + 8, static_cast<uint32_t>(d->value));
        common::vbytes_store_u16(p + 12,
                                 static_cast<uint16_t>(ImageSymAbsolute));
    } else {
        ld::PeOutput *os = pe_symbol_output(d);
        if (!os)
            return;
        common::vbytes_store_u32(
            p + 8, static_cast<uint32_t>(pe_symbol_rva(d) - os->rva));
        common::vbytes_store_u16(p + 12, static_cast<uint16_t>(os->index));
    }
    if (d->runtime_pseudo_reloc)
        return;
    if (d->name_len > 8)
        o.str = pe_strtab_add(d->name, d->name_len);
    else
        memcpy(p, d->name, d->name_len);
    bool coff = d->storage_class &&
                (d->kind == ld::PeSymRegular || d->kind == ld::PeSymCommon);
    if (coff) {
        common::vbytes_store_u16(p + 14, d->type);
        p[16] = d->storage_class;
    } else if (d->kind == ld::PeSymImportThunk) {
        common::vbytes_store_u16(p + 14, ImageSymDtypeFunction << 4);
        p[16] = ImageSymClassExternal;
    } else
        p[16] = ImageSymClassExternal;
    pe_out_symbols.push_back(o);
}

static void pe_symbol_table()
{
    for (auto *o : pe_outputs) {
        o->strtab_offset = 0;
        o->str = -1;
        if (strlen(o->name) > 8 && (o->chars & ImageScnMemDiscardable))
            o->str = pe_strtab_add(o->name, strlen(o->name));
    }
    pe_section_string_count = pe_strings.size();
    if (cfg.debug) {
        for (auto *f : pe_objects) {
            for (uint32_t k = 0; k < f->nsyms; k++) {
                ld::PeSymbol *d = f->syms[k];
                if (!d || !pe_sym_is_defined(d) || d->written)
                    continue;
                d->written = true;
                if (d->kind == ld::PeSymRegular || d->kind == ld::PeSymCommon) {
                    const uint8_t *cs = nullptr;
                    /* section definitions and labels of the defining object are not written */
                    if (d->storage_class == ImageSymClassSection ||
                        d->storage_class == ImageSymClassLabel)
                        continue;
                    (void)cs;
                }
                pe_symbol_emit(d);
                if (d->kind == ld::PeSymImportThunk && d->wrapped &&
                    !d->wrapped->written) {
                    d->wrapped->written = true;
                    pe_symbol_emit(d->wrapped);
                }
            }
        }
    }
    pe_strtab_finalize();
    for (auto &pe_output : pe_outputs)
        if (pe_output->str >= 0)
            pe_output->strtab_offset = pe_strings[pe_output->str].offset;
    for (auto &pe_out_symbol : pe_out_symbols)
        if (pe_out_symbol.str >= 0)
            common::vbytes_store_u32(pe_out_symbol.raw.data() + 4,
                                     pe_strings[pe_out_symbol.str].offset);
    if (pe_out_symbols.empty() && !pe_strtab_size)
        return;
    pe_symtab_offset = pe_file_size;
    uint64_t end =
        pe_file_size +
        static_cast<uint64_t>(pe_out_symbols.size()) * CoffSymbolSize + 4 +
        pe_strtab_size;
    pe_file_size = common::valign_up(end, cfg.file_align);
}

/* ---------------- relocations ---------------- */

static void pe_add16(uint8_t *p, uint16_t v)
{
    common::vbytes_store_u16(
        p, static_cast<uint16_t>(common::vbytes_load_u16(p) + v));
}
static void pe_add32(uint8_t *p, uint32_t v)
{
    common::vbytes_store_u32(p, common::vbytes_load_u32(p) + v);
}
static void pe_add64(uint8_t *p, uint64_t v)
{
    common::vbytes_store_u64(p, common::vbytes_load_u64(p) + v);
}

/* ---- arm64 ("ARM64 Processors", PE format) ---- */

/* bytes a relocation of type t writes */
static uint32_t pe_arm64_width(uint16_t t)
{
    switch (t) {
    case ImageRelArm64Absolute:
        return 0;
    case ImageRelArm64Section:
        return 2;
    case ImageRelArm64Addr64:
        return 8;
    default:
        return 4;
    }
}

/* v onto the 12-bit immediate of an add, or of a load or store of
   1 << scale bytes */
static void pe_arm64_add12(uint8_t *p, uint32_t v, uint32_t scale)
{
    uint32_t word = common::vbytes_load_u32(p);
    v = (v >> scale) + ((word >> 10) & 0xfff);
    word &= ~(uint32_t{0xfff} << 10);
    common::vbytes_store_u32(p, word | (v & (uint32_t{0xfff} >> scale)) << 10);
}

/* the same of the load or store at p; false: v is not aligned for it */
static bool pe_arm64_load12(uint8_t *p, uint32_t v)
{
    const uint32_t word = common::vbytes_load_u32(p);
    uint32_t scale = word >> 30;
    if ((word & 0x04800000) == 0x04800000) /* a q register */
        scale += 4;
    if (v & ((uint32_t{1} << scale) - 1))
        return false;
    pe_arm64_add12(p, v, scale);
    return true;
}

/* adr (shift 0) and adrp (12); the field has the addend, in bytes */
static bool pe_arm64_adr(uint8_t *p, uint64_t s, uint64_t place, unsigned shift)
{
    uint32_t word = common::vbytes_load_u32(p);
    const uint32_t field = (word >> 29 & 3) | (word >> 3 & 0x1ffffc);
    const int64_t addend = static_cast<int64_t>(field ^ 0x100000) - 0x100000;
    const int64_t v = ((static_cast<int64_t>(s) + addend) >> shift) -
                      static_cast<int64_t>(place >> shift);
    if (v < -0x100000 || v > 0xfffff)
        return false;
    word &= 0x9f00001f;
    word |= (static_cast<uint32_t>(v) & 3) << 29 |
            (static_cast<uint32_t>(v) & 0x1ffffc) << 3;
    common::vbytes_store_u32(p, word);
    return true;
}

/* a branch's field of `bits` bits, in words, from bit `at` */
static bool pe_arm64_branch(uint8_t *p, int64_t v, unsigned bits, unsigned at)
{
    const int64_t limit = int64_t{1} << (bits + 1);
    if (v & 3 || v < -limit || v >= limit)
        return false;
    const uint32_t mask = (uint32_t{1} << bits) - 1;
    common::vbytes_store_u32(p, common::vbytes_load_u32(p) |
                                    (static_cast<uint32_t>(v >> 2) & mask)
                                        << at);
    return true;
}

static void pe_arm64_relocate(ld::PeChunk *c, uint16_t type, uint8_t *off,
                              const ld::PeSymbol *sym, uint64_t s, uint64_t p,
                              const ld::PeOutput *os)
{
    const auto distance = static_cast<int64_t>(s - p);
    uint32_t in_section = 0;
    if (os)
        in_section = static_cast<uint32_t>(s - os->rva);
    bool fits = true;
    switch (type) {
    case ImageRelArm64Secrel:
    case ImageRelArm64SecrelLow12a:
    case ImageRelArm64SecrelHigh12a:
    case ImageRelArm64SecrelLow12l:
        if (!os) {
            pe_error("SECREL relocation cannot be applied to absolute symbols");
            return;
        }
        if (type == ImageRelArm64Secrel)
            pe_add32(off, in_section);
        else if (type == ImageRelArm64SecrelLow12a)
            pe_arm64_add12(off, in_section & 0xfff, 0);
        else if (type == ImageRelArm64SecrelLow12l)
            fits = pe_arm64_load12(off, in_section & 0xfff);
        else if (in_section >> 24)
            fits = false;
        else
            pe_arm64_add12(off, in_section >> 12, 0);
        break;
    case ImageRelArm64Absolute:
        break;
    case ImageRelArm64Addr32:
        pe_add32(off, static_cast<uint32_t>(s + cfg.image_base));
        break;
    case ImageRelArm64Addr32nb:
        pe_add32(off, static_cast<uint32_t>(s));
        break;
    case ImageRelArm64Addr64:
        pe_add64(off, s + cfg.image_base);
        break;
    case ImageRelArm64Rel32:
        pe_add32(off, static_cast<uint32_t>(s - p - 4));
        break;
    case ImageRelArm64Branch26:
        fits = pe_arm64_branch(off, distance, 26, 0);
        break;
    case ImageRelArm64Branch19:
        fits = pe_arm64_branch(off, distance, 19, 5);
        break;
    case ImageRelArm64Branch14:
        fits = pe_arm64_branch(off, distance, 14, 5);
        break;
    case ImageRelArm64PagebaseRel21:
        fits = pe_arm64_adr(off, s, p, 12);
        break;
    case ImageRelArm64Rel21:
        fits = pe_arm64_adr(off, s, p, 0);
        break;
    case ImageRelArm64Pageoffset12a:
        pe_arm64_add12(off, static_cast<uint32_t>(s) & 0xfff, 0);
        break;
    case ImageRelArm64Pageoffset12l:
        fits = pe_arm64_load12(off, static_cast<uint32_t>(s) & 0xfff);
        break;
    case ImageRelArm64Section: {
        uint32_t index = pe_outputs.size() + 1;
        if (os)
            index = os->index;
        pe_add16(off, static_cast<uint16_t>(index));
    } break;
    default:
        pe_error("unsupported relocation type 0x%x in %s", type,
                 pe_file_name(c->file));
        break;
    }
    if (!fits) // TODO: #2146 branches past 128 MB get no range thunk
        pe_error("%s: relocation type 0x%x against %.*s in section %s is out "
                 "of range or misaligned",
                 pe_file_name(c->file), type, static_cast<int>(sym->name_len),
                 sym->name, c->name);
}

/* X's thunk: a jump through __imp_X */
static void pe_import_thunk_write(const ld::PeChunk *c, uint8_t *buf)
{
    const uint64_t slot = pe_symbol_rva(c->sym);
    if (!pe_arm64()) {
        buf[0] = 0xff;
        buf[1] = 0x25;
        common::vbytes_store_u32(buf + 2,
                                 static_cast<uint32_t>(slot - c->rva - 6));
        return;
    }
    common::vbytes_store_u32(buf, 0x90000010); /* adrp x16, __imp_X */
    common::vbytes_store_u32(buf + 4,
                             0xf9400210); /* ldr x16, [x16, :lo12:__imp_X] */
    common::vbytes_store_u32(buf + 8, 0xd61f0200); /* br x16 */
    pe_arm64_adr(buf, slot, c->rva, 12);
    pe_arm64_load12(buf + 4, static_cast<uint32_t>(slot) & 0xfff);
}

static void pe_section_chunk_write(ld::PeChunk *c, uint8_t *buf)
{
    if (!c->has_data)
        return;
    if (c->size)
        memcpy(buf, c->data, c->size);
    ld::PeFile *f = c->file;
    for (uint32_t r = 0; r < c->nrelocs; r++) {
        const uint8_t *rel =
            c->relocs + static_cast<size_t>(r) * CoffRelocationSize;
        uint32_t va = common::vbytes_load_u32(rel),
                 ix = common::vbytes_load_u32(rel + 4);
        uint16_t type = common::vbytes_load_u16(rel + 8);
        if (va >= c->size) {
            pe_error("relocation points beyond the end of its parent section");
            continue;
        }
        uint8_t *off = buf + va;
        ld::PeSymbol *sym = nullptr;
        if (ix < f->nsyms) {
            sym = f->syms[ix];
        } else {
            sym = nullptr;
        }
        if (ix >= f->nsyms) {
            pe_error("%s: relocation refers to symbol %u past the end of the "
                     "symbol table",
                     pe_file_name(f), ix);
            continue;
        }
        ld::PeOutput *os = nullptr;
        if (sym && pe_sym_is_defined(sym)) {
            os = pe_symbol_output(sym);
        } else {
            os = nullptr;
        }
        if (!sym || !pe_sym_is_defined(sym) ||
            (!os && sym->kind != ld::PeSymAbsolute &&
             sym->kind != ld::PeSymSynthetic)) {
            /* a reference into a discarded section: harmless from debug info */
            if (!c->is_dwarf && sym && pe_sym_is_defined(sym) &&
                !(sym->name_len > 6 && !memcmp(sym->name, ".weak.", 6)))
                pe_error("relocation against symbol in discarded section: %.*s",
                         static_cast<int>(sym->name_len), sym->name);
            continue;
        }
        /* bytes the relocation writes must lie in the section */
        uint32_t width = 0;
        if (pe_arm64()) {
            width = pe_arm64_width(type);
        } else if (type == ImageRelAmd64Addr64) {
            width = 8;
        } else if (type == ImageRelAmd64Section) {
            width = 2;
        } else if (type == ImageRelAmd64Absolute) {
            width = 0;
        } else {
            width = 4;
        }
        if (static_cast<uint64_t>(va) + width > c->size) {
            pe_error("%s: relocation at %#x does not fit in section %s",
                     pe_file_name(f), va, c->name);
            continue;
        }
        uint64_t s = pe_symbol_rva(sym);
        uint64_t p = static_cast<uint64_t>(c->rva) + va;
        if (pe_arm64()) {
            pe_arm64_relocate(c, type, off, sym, s, p, os);
            continue;
        }
        switch (type) {
        case ImageRelAmd64Absolute:
            break;
        case ImageRelAmd64Addr32:
            pe_add32(off, static_cast<uint32_t>(s + cfg.image_base));
            break;
        case ImageRelAmd64Addr64:
            pe_add64(off, s + cfg.image_base);
            break;
        case ImageRelAmd64Addr32nb:
            pe_add32(off, static_cast<uint32_t>(s));
            break;
        case ImageRelAmd64Rel32:
        case ImageRelAmd64Rel321:
        case ImageRelAmd64Rel322:
        case ImageRelAmd64Rel323:
        case ImageRelAmd64Rel324:
        case ImageRelAmd64Rel325:
            pe_add32(off, static_cast<uint32_t>(s - p - 4 -
                                                (type - ImageRelAmd64Rel32)));
            break;
        case ImageRelAmd64Section: {
            uint16_t selected = 0;
            if (os) {
                selected = static_cast<uint16_t>(os->index);
            } else {
                selected = static_cast<uint16_t>(pe_outputs.size() + 1);
            }
            pe_add16(off, selected);
        } break;
        case ImageRelAmd64Secrel:
            if (!os) {
                pe_error(
                    "SECREL relocation cannot be applied to absolute symbols");
                break;
            }
            if (s - os->rva > UINT32_MAX) {
                pe_error("overflow in SECREL relocation in section: %s",
                         c->name);
                break;
            }
            pe_add32(off, static_cast<uint32_t>(s - os->rva));
            break;
        default:
            pe_error("unsupported relocation type 0x%x in %s", type,
                     pe_file_name(f));
            break;
        }
    }
}

static void pe_chunk_write(ld::PeChunk *c, uint8_t *buf, uint8_t *image)
{
    switch (c->kind) {
    case ld::PeChunkSection:
        pe_section_chunk_write(c, buf);
        break;
    case ld::PeChunkCommon:
    case ld::PeChunkNull:
    case ld::PeChunkEmpty:
        break;
    case ld::PeChunkImportDirectory:
        memset(buf, 0, PeImportDirectorySize);
        common::vbytes_store_u32(buf, c->target->rva);
        common::vbytes_store_u32(buf + 12, c->target3->rva);
        common::vbytes_store_u32(buf + 16, c->target2->rva);
        break;
    case ld::PeChunkLookup:
        common::vbytes_store_u64(buf, c->target->rva);
        break;
    case ld::PeChunkOrdinalOnly:
        common::vbytes_store_u64(buf, (1ull << 63) | c->value);
        break;
    case ld::PeChunkHintName:
        common::vbytes_store_u16(buf, static_cast<uint16_t>(c->value));
        memcpy(buf + 2, c->str, strlen(c->str));
        break;
    case ld::PeChunkString:
        memcpy(buf, c->str, c->size);
        break;
    case ld::PeChunkImportThunk:
        pe_import_thunk_write(c, buf);
        break;
    case ld::PeChunkAbsolutePointer:
        common::vbytes_store_u64(buf, c->value);
        break;
    case ld::PeChunkPseudoRelocTable: {
        if (!c->aux_count)
            break;
        auto *rels = static_cast<PePseudoReloc *>(c->aux);
        common::vbytes_store_u32(buf, 0);
        common::vbytes_store_u32(buf + 4, 0);
        common::vbytes_store_u32(buf + 8, 1);
        for (uint32_t i = 0; i < c->aux_count; i++) {
            common::vbytes_store_u32(
                buf + 12 + 12 * i,
                static_cast<uint32_t>(pe_symbol_rva(rels[i].sym)));
            common::vbytes_store_u32(buf + 16 + 12 * i,
                                     rels[i].target->rva + rels[i].offset);
            common::vbytes_store_u32(buf + 20 + 12 * i, rels[i].flags);
        }
        break;
    }
    case ld::PeChunkDebugDirectory: {
        ld::PeChunk *cv = pe_cv_record;
        memset(buf, 0, PeDebugDirectorySize);
        common::vbytes_store_u32(buf + 12, ImageDebugTypeCodeview);
        common::vbytes_store_u32(buf + 16, cv->size);
        common::vbytes_store_u32(buf + 20, cv->rva);
        common::vbytes_store_u32(buf + 24,
                                 cv->os->file_offset + (cv->rva - cv->os->rva));
        break;
    }
    case ld::PeChunkCodeviewRecord:
        /* (filled in after the build id hash, which sees zeros here) */
        memset(buf, 0, c->size);
        break;
    case ld::PeChunkBaserelBlock:
        memcpy(buf, c->bytes, c->size);
        break;
    case ld::PeChunkLocalImport:
        common::vbytes_store_u64(buf, pe_symbol_rva(c->sym) + cfg.image_base);
        break;
    case ld::PeChunkExportDirectory: {
        auto *dll = static_cast<ld::PeChunk *>(c->aux);
        memset(buf, 0, PeExportDirectorySize);
        common::vbytes_store_u32(buf + 12, dll->rva);
        common::vbytes_store_u32(buf + 16, pe_export_base);
        common::vbytes_store_u32(buf + 20, static_cast<uint32_t>(c->value));
        common::vbytes_store_u32(buf + 24, c->aux_count);
        common::vbytes_store_u32(buf + 28, c->target->rva);
        common::vbytes_store_u32(buf + 32, c->target2->rva);
        common::vbytes_store_u32(buf + 36, c->target3->rva);
        break;
    }
    case ld::PeChunkExportAddressTable:
        for (auto &i : cfg.exports) {
            ld::PeExport *e = &i;
            if (e->forward_chunk)
                common::vbytes_store_u32(buf +
                                             4 * (e->ordinal - pe_export_base),
                                         e->forward_chunk->rva);
            else if (e->sym && pe_sym_is_defined(e->sym))
                common::vbytes_store_u32(
                    buf + 4 * (e->ordinal - pe_export_base),
                    static_cast<uint32_t>(pe_symbol_rva(e->sym)));
        }
        break;
    case ld::PeChunkExportNamePointers: {
        auto **strs = static_cast<ld::PeChunk **>(c->aux);
        for (uint32_t i = 0; i < c->aux_count; i++)
            common::vbytes_store_u32(buf + 4 * i, strs[i]->rva);
        break;
    }
    case ld::PeChunkExportOrdinals: {
        uint32_t k = 0;
        for (auto &i : cfg.exports)
            if (!i.no_name)
                common::vbytes_store_u16(
                    buf + 2 * k++,
                    static_cast<uint16_t>(i.ordinal - pe_export_base));
        break;
    }
    }
    (void)image;
}

/* ---------------- headers ---------------- */

static constexpr auto pe_dos_program = std::to_array<uint8_t>({
    0x0e, 0x1f, 0xba, 0x0e, 0x00, 0xb4, 0x09, 0xcd, 0x21, 0xb8, 0x01, 0x4c,
    0xcd, 0x21, 0x54, 0x68, 0x69, 0x73, 0x20, 0x70, 0x72, 0x6f, 0x67, 0x72,
    0x61, 0x6d, 0x20, 0x63, 0x61, 0x6e, 0x6e, 0x6f, 0x74, 0x20, 0x62, 0x65,
    0x20, 0x72, 0x75, 0x6e, 0x20, 0x69, 0x6e, 0x20, 0x44, 0x4f, 0x53, 0x20,
    0x6d, 0x6f, 0x64, 0x65, 0x2e, 0x24, 0x00, 0x00,
});

static uint32_t pe_size_of_initialized_data()
{
    uint32_t r = 0;
    for (auto &pe_output : pe_outputs)
        if (pe_output->chars & ImageScnCntInitializedData)
            r += pe_output->raw_size;
    return r;
}

/* entry i of the optional header's data directories */
static void pe_directory_write(uint8_t *directories, int i, uint32_t rva,
                               uint32_t size)
{
    common::vbytes_store_u32(directories + 8 * static_cast<size_t>(i), rva);
    common::vbytes_store_u32(directories + 8 * static_cast<size_t>(i) + 4,
                             size);
}

static void pe_headers_write(uint8_t *img)
{
    const uint32_t stub = PeDosHeaderSize + sizeof pe_dos_program;
    img[0] = 'M';
    img[1] = 'Z';
    common::vbytes_store_u16(img + 2, stub % 512);
    common::vbytes_store_u16(img + 4,
                             static_cast<uint16_t>((stub + 511) / 512));
    common::vbytes_store_u16(img + 8, PeDosHeaderSize / 16);
    common::vbytes_store_u16(img + 24, PeDosHeaderSize);
    common::vbytes_store_u32(img + 60, stub);
    memcpy(img + PeDosHeaderSize, pe_dos_program.data(), sizeof pe_dos_program);
    uint8_t *p = img + stub;
    memcpy(p, "PE\0\0", 4);
    uint8_t *coff = p + 4;
    common::vbytes_store_u16(coff, pe_machine);
    common::vbytes_store_u16(coff + 2,
                             static_cast<uint16_t>(pe_outputs.size()));
    uint16_t ch = ImageFileExecutableImage;
    if (cfg.large_address_aware)
        ch |= ImageFileLargeAddressAware;
    if (cfg.dll)
        ch |= ImageFileDll;
    if (!cfg.relocatable)
        ch |= ImageFileRelocsStripped;
    common::vbytes_store_u16(coff + 16, Pe32plusOptionalHeaderSize);
    common::vbytes_store_u16(coff + 18, ch);
    if (!pe_out_symbols.empty() || pe_strtab_size) {
        common::vbytes_store_u32(coff + 8,
                                 static_cast<uint32_t>(pe_symtab_offset));
        common::vbytes_store_u32(coff + 12, pe_out_symbols.size());
    }
    uint8_t *o = coff + CoffFileHeaderSize;
    common::vbytes_store_u16(o, Pe32plusMagic);
    o[2] = 14;
    o[3] = 0;
    if (pe_text && !pe_text->removed && pe_text->virtual_size) {
        common::vbytes_store_u32(o + 4, pe_text->raw_size);
        common::vbytes_store_u32(o + 20, pe_text->rva);
    }
    common::vbytes_store_u32(o + 8, pe_size_of_initialized_data());
    if (!cfg.no_entry && pe_entry_sym && pe_sym_is_defined(pe_entry_sym))
        common::vbytes_store_u32(
            o + 16, static_cast<uint32_t>(pe_symbol_rva(pe_entry_sym)));
    common::vbytes_store_u64(o + 24, cfg.image_base);
    common::vbytes_store_u32(o + 32, cfg.section_align);
    common::vbytes_store_u32(o + 36, cfg.file_align);
    common::vbytes_store_u16(o + 40, cfg.major_os);
    common::vbytes_store_u16(o + 42, cfg.minor_os);
    common::vbytes_store_u16(o + 44, cfg.major_image);
    common::vbytes_store_u16(o + 46, cfg.minor_image);
    common::vbytes_store_u16(o + 48, cfg.major_subsystem);
    common::vbytes_store_u16(o + 50, cfg.minor_subsystem);
    common::vbytes_store_u32(o + 56, pe_size_of_image);
    common::vbytes_store_u32(o + 60, pe_size_of_headers);
    common::vbytes_store_u16(o + 68, cfg.subsystem);
    uint16_t dc = 0;
    if (cfg.appcontainer)
        dc |= ImageDllCharacteristicsAppcontainer;
    if (cfg.dynamic_base)
        dc |= ImageDllCharacteristicsDynamicBase;
    if (cfg.high_entropy_va)
        dc |= ImageDllCharacteristicsHighEntropyVa;
    if (cfg.no_bind)
        dc |= ImageDllCharacteristicsNoBind;
    if (cfg.nx_compat)
        dc |= ImageDllCharacteristicsNxCompat;
    if (cfg.no_isolation)
        dc |= ImageDllCharacteristicsNoIsolation;
    if (cfg.integrity_check)
        dc |= ImageDllCharacteristicsForceIntegrity;
    if (cfg.no_seh)
        dc |= ImageDllCharacteristicsNoSeh;
    if (cfg.ts_aware)
        dc |= ImageDllCharacteristicsTerminalServerAware;
    common::vbytes_store_u16(o + 70, dc);
    common::vbytes_store_u64(o + 72, cfg.stack_reserve);
    common::vbytes_store_u64(o + 80, cfg.stack_commit);
    common::vbytes_store_u64(o + 88, cfg.heap_reserve);
    common::vbytes_store_u64(o + 96, cfg.heap_commit);
    common::vbytes_store_u32(o + 108, PeDirCount);
    uint8_t *dir = o + 112;
    if (pe_edata_start)
        pe_directory_write(dir, PeDirExport, pe_edata_start->rva,
                           pe_edata_end->rva + pe_edata_end->size -
                               pe_edata_start->rva);
    if (pe_import_table_start)
        pe_directory_write(dir, PeDirImport, pe_import_table_start->rva,
                           pe_import_table_size);
    if (pe_iat_start)
        pe_directory_write(dir, PeDirIat, pe_iat_start->rva, pe_iat_size);
    if (pe_pdata_first)
        pe_directory_write(dir, PeDirException, pe_pdata_first->rva,
                           pe_pdata_last->rva + pe_pdata_last->size -
                               pe_pdata_first->rva);
    if (!pe_reloc->removed && pe_reloc->virtual_size)
        pe_directory_write(dir, PeDirBasereloc, pe_reloc->rva,
                           pe_reloc->virtual_size);
    ld::PeSymbol *tls = pe_sym_find("_tls_used");
    if (tls && pe_sym_is_defined(tls))
        pe_directory_write(dir, PeDirTls,
                           static_cast<uint32_t>(pe_symbol_rva(tls)),
                           PeTlsDirectory64Size);
    if (pe_debug_directory)
        pe_directory_write(dir, PeDirDebug, pe_debug_directory->rva,
                           pe_debug_directory->size);
    ld::PeSymbol *lc = pe_sym_find("_load_config_used");
    if (lc && lc->kind == ld::PeSymRegular && lc->chunk) {
        ld::PeChunk *c = lc->chunk;
        uint64_t off = lc->value;
        if (!c->has_data || off + 4 > c->size)
            pe_error("_load_config_used is malformed");
        else {
            uint32_t size = common::vbytes_load_u32(c->data + off);
            if (off + size > c->size)
                pe_error("_load_config_used is too large");
            else
                pe_directory_write(dir, PeDirLoadConfig,
                                   static_cast<uint32_t>(pe_symbol_rva(lc)),
                                   size);
        }
    }
    uint8_t *sh = dir + 8 * PeDirCount;
    for (uint32_t i = 0; i < pe_outputs.size();
         i++, sh += CoffSectionHeaderSize) {
        ld::PeOutput *s = pe_outputs[i];
        if (s->strtab_offset) {
            std::array<char, 16> nm;
            snprintf(nm.data(), sizeof nm, "/%u", s->strtab_offset);
            size_t selected = 0;
            if (strlen(nm.data()) < 8) {
                selected = strlen(nm.data());
            } else {
                selected = 8;
            }
            memcpy(sh, nm.data(), selected);
        } else
            memcpy(sh, s->name, strlen(s->name) < 8 ? strlen(s->name) : 8);
        common::vbytes_store_u32(sh + 8, s->virtual_size);
        common::vbytes_store_u32(sh + 12, s->rva);
        common::vbytes_store_u32(sh + 16, s->raw_size);
        common::vbytes_store_u32(sh + 20, s->file_offset);
        common::vbytes_store_u32(sh + 36, s->chars);
    }
    if (!pe_out_symbols.empty() || pe_strtab_size) {
        uint8_t *st = img + pe_symtab_offset;
        for (uint32_t i = 0; i < pe_out_symbols.size(); i++)
            memcpy(st + static_cast<size_t>(i) * CoffSymbolSize,
                   pe_out_symbols[i].raw.data(), CoffSymbolSize);
        st += static_cast<size_t>(pe_out_symbols.size()) * CoffSymbolSize;
        common::vbytes_store_u32(st, static_cast<uint32_t>(pe_strtab_size) + 4);
        if (pe_strtab_size)
            memcpy(st + 4, pe_strtab, pe_strtab_size);
    }
}

static uint8_t *pe_chunk_buffer(uint8_t *img, ld::PeChunk *c)
{
    return img + c->os->file_offset + (c->rva - c->os->rva);
}

static void pe_map_write()
{
    FILE *m = nullptr;
    int fd = port::file_create_at(pe_dirfd, cfg.map_file, 0644);
    if (fd >= 0)
        m = fdopen(fd, "w");
    if (!m) {
        pe_error("cannot open %s: %s", cfg.map_file, strerror(errno));
        if (fd >= 0)
            port::file_close(fd);
        return;
    }
    fprintf(m, "Address  Size     Align Out     In      Symbol\n");
    for (auto *o : pe_outputs) {
        fprintf(m, "%08x %08x %5u %s\n", o->rva, o->virtual_size,
                cfg.section_align, o->name);
        for (auto *c : o->chunks) {
            if (c->kind != ld::PeChunkSection)
                continue;
            fprintf(m, "%08x %08x %5u         %s:(%s)\n", c->rva, c->size,
                    c->align, c->file->path, c->name);
        }
    }
    fclose(m);
}

/* .pdata by function start: rows of BeginAddress, EndAddress and UnwindData, or
   (arm64) of the start and the unwind data, sorted as a typed copy of the
   image's bytes */
template <size_t Size> static void pe_pdata_sort(uint8_t *b, const uint8_t *e)
{
    const auto length = static_cast<size_t>(e - b);
    if (length % Size) {
        pe_error("unexpected .pdata size: %zu is not a multiple of %zu", length,
                 Size);
        return;
    }
    using Row = std::array<uint8_t, Size>;
    const size_t n = length / Size;
    auto *rows = static_cast<Row *>(pe_memory.allocate_zeroed(length));
    memcpy(rows, b, length);
    std::sort(rows, rows + n, [](const Row &x, const Row &y) {
        return common::vbytes_load_u32(x.data()) <
               common::vbytes_load_u32(y.data());
    });
    memcpy(b, rows, length);
}

static bool pe_write_run()
{
    pe_symbol_table();
    if (pe_file_size > UINT32_MAX) {
        pe_error(
            "image size (%llu) exceeds maximum allowable size (4294967295)",
            static_cast<unsigned long long>(pe_file_size));
        return false;
    }
    auto *img = static_cast<uint8_t *>(pe_memory.allocate_zeroed(pe_file_size));
    /* sections: code gaps are int3 */
    for (auto *o : pe_outputs) {
        uint8_t *sb = img + o->file_offset;
        if (o->raw_size && (o->chars & ImageScnCntCode))
            memset(sb, 0xcc, o->raw_size);
        for (uint32_t k = 0; k < o->chunks.size(); k++) {
            ld::PeChunk *c = o->chunks[k];
            if (!c->has_data || !o->raw_size)
                continue;
            pe_chunk_write(c, sb + (c->rva - o->rva), img);
        }
    }
    pe_headers_write(img);
    /* .pdata: by function start */
    if (pe_pdata_first && pe_pdata_first->os && !pe_pdata_first->os->removed) {
        uint8_t *b = pe_chunk_buffer(img, pe_pdata_first);
        uint8_t *e = pe_chunk_buffer(img, pe_pdata_last) + pe_pdata_last->size;
        if (pe_arm64()) {
            pe_pdata_sort<8>(b, e);
        } else {
            pe_pdata_sort<12>(b, e);
        }
    }
    /* the TLS directory's alignment field */
    if (pe_tls_alignment) {
        ld::PeSymbol *tls = pe_sym_find("_tls_used");
        ld::PeOutput *os = nullptr;
        if (tls && pe_sym_is_defined(tls)) {
            os = pe_symbol_output(tls);
        } else {
            os = nullptr;
        }
        if (os) {
            uint64_t off = pe_symbol_rva(tls) - os->rva;
            if (off + PeTlsDirectory64Size > os->raw_size)
                pe_error("_tls_used sym is malformed");
            else {
                uint8_t *d = img + os->file_offset + off;
                uint32_t a = 0, al = pe_tls_alignment;
                while ((1u << a) < al)
                    a++;
                uint32_t chars = common::vbytes_load_u32(d + 36);
                common::vbytes_store_u32(
                    d + 36,
                    (chars & ~static_cast<uint32_t>(ImageScnAlignMask)) |
                        ((a + 1) << 20));
            }
        }
    }
    /* build id and time stamps */
    uint32_t timestamp = 0;
    if (cfg.insert_timestamp && pe_host) {
        timestamp = static_cast<uint32_t>(pe_host->time);
    } else if (cfg.insert_timestamp) {
        const char *e = getenv("SOURCE_DATE_EPOCH");
        if (e) {
            uint64_t v = 0;
            if (!pe_parse_u64(e, &v) || v > UINT32_MAX)
                pe_error("invalid SOURCE_DATE_EPOCH timestamp: %s.  Expected "
                         "32-bit integer",
                         e);
            timestamp = static_cast<uint32_t>(v);
        } else
            timestamp = static_cast<uint32_t>(time(nullptr));
    }
    if (pe_cv_record && !pe_cv_record->os->removed) {
        uint8_t *cv = pe_chunk_buffer(img, pe_cv_record);
        uint64_t h = 0;
        if (cfg.build_id) {
            h = common::digest_xxh3(img, pe_file_size);
        } else {
            h = 0;
        }
        if (cfg.build_id) {
            memcpy(cv, "RSDS", 4);
            common::vbytes_store_u64(cv + 4, h);
            memcpy(cv + 12, "LLD PDB.", 8);
            common::vbytes_store_u32(cv + 20, 1);
        }
    }
    if (pe_debug_directory && !pe_debug_directory->os->removed)
        common::vbytes_store_u32(pe_chunk_buffer(img, pe_debug_directory) + 4,
                                 timestamp);
    common::vbytes_store_u32(
        img + PeDosHeaderSize + sizeof pe_dos_program + 4 + 4, timestamp);
    if (pe_error_count)
        return false;
    int fd = port::file_create_at(pe_dirfd, cfg.output, 0755);
    bool ok = fd >= 0 && port::file_write_all(fd, img, pe_file_size);
    if (!ok)
        pe_error("cannot write %s: %s", cfg.output, strerror(errno));
    if (fd >= 0)
        port::file_close(fd);
    if (cfg.map_file)
        pe_map_write();
    return ok;
}

} // namespace ld
