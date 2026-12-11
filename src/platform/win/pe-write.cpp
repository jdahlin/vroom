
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
    uint8_t raw[CoffSymbolSize];
    int32_t str;
};
static PeOutSymbol *pe_out_symbols;
static uint32_t pe_out_symbol_count, pe_out_symbol_capacity;
/* the string table: lld builds it with StringTableBuilder(WinCOFF), so the strings are
   deduplicated, sorted by their reversed text (descending) and tails are shared */
struct PeString {
    const char *s;
    uint32_t n, offset;
};
static PeString *pe_strings;
static uint32_t pe_string_count, pe_string_capacity;
static char *pe_strtab;
static size_t pe_strtab_size;
static uint64_t pe_symtab_offset;
static uint32_t pe_section_string_count;

static void pe_write_reset()
{
    free(pe_out_symbols);
    pe_out_symbols = nullptr;
    pe_out_symbol_count = pe_out_symbol_capacity = 0;
    free(pe_strings);
    pe_strings = nullptr;
    pe_string_count = pe_string_capacity = 0;
    free(pe_strtab);
    pe_strtab = nullptr;
    pe_strtab_size = 0;
    pe_symtab_offset = 0;
    pe_section_string_count = 0;
}

static int32_t pe_strtab_add(const char *s, size_t n)
{
    PeString x = {.s = s, .n = static_cast<uint32_t>(n), .offset = 0};
    PE_PUSH(pe_strings, pe_string_count, pe_string_capacity, x);
    return static_cast<int32_t>(pe_string_count) - 1;
}

/* two groups, each sorted and tail-merged on its own (common/string-table.h): section names first, then symbol names */
static size_t pe_strtab_group(uint32_t from, uint32_t to, size_t size)
{
    if (from >= to)
        return size;
    auto *v = static_cast<common::StringRef *>(
        malloc((to - from) * sizeof(common::StringRef)));
    if (!v)
        pe_oom();
    for (uint32_t i = from; i < to; i++)
        v[i - from] = VCC_LITERAL(common::StringRef, pe_strings[i].s,
                                  pe_strings[i].n, &pe_strings[i].offset);
    size =
        common::string_table_layout(v, to - from, static_cast<uint32_t>(size));
    common::string_table_fill(reinterpret_cast<uint8_t *>(pe_strtab), v,
                              to - from, 4);
    free(v);
    return size;
}

static void pe_strtab_finalize()
{
    if (!pe_string_count)
        return;
    size_t total = 0;
    for (uint32_t i = 0; i < pe_string_count; i++)
        total += pe_strings[i].n + 1;
    pe_strtab = static_cast<char *>(malloc(total + 1));
    if (!pe_strtab)
        pe_oom();
    size_t size = pe_strtab_group(0, pe_section_string_count, 4);
    size = pe_strtab_group(pe_section_string_count, pe_string_count, size);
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
    PeOutSymbol o;
    memset(&o, 0, sizeof o);
    o.str = -1;
    uint8_t *p = o.raw;
    if (d->kind == ld::PeSymAbsolute) {
        pe_wr32(p + 8, static_cast<uint32_t>(d->value));
        pe_wr16(p + 12, static_cast<uint16_t>(ImageSymAbsolute));
    } else {
        ld::PeOutput *os = pe_symbol_output(d);
        if (!os)
            return;
        pe_wr32(p + 8, static_cast<uint32_t>(pe_symbol_rva(d) - os->rva));
        pe_wr16(p + 12, static_cast<uint16_t>(os->index));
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
        pe_wr16(p + 14, d->type);
        p[16] = d->storage_class;
    } else if (d->kind == ld::PeSymImportThunk) {
        pe_wr16(p + 14, ImageSymDtypeFunction << 4);
        p[16] = ImageSymClassExternal;
    } else
        p[16] = ImageSymClassExternal;
    PE_PUSH(pe_out_symbols, pe_out_symbol_count, pe_out_symbol_capacity, o);
}

static void pe_symbol_table()
{
    for (uint32_t i = 0; i < pe_output_count; i++) {
        ld::PeOutput *o = pe_outputs[i];
        o->strtab_offset = 0;
        o->str = -1;
        if (strlen(o->name) > 8 && (o->chars & ImageScnMemDiscardable))
            o->str = pe_strtab_add(o->name, strlen(o->name));
    }
    pe_section_string_count = pe_string_count;
    if (cfg.debug) {
        for (uint32_t fi = 0; fi < pe_object_count; fi++) {
            ld::PeFile *f = pe_objects[fi];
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
    for (uint32_t i = 0; i < pe_output_count; i++)
        if (pe_outputs[i]->str >= 0)
            pe_outputs[i]->strtab_offset =
                pe_strings[pe_outputs[i]->str].offset;
    for (uint32_t i = 0; i < pe_out_symbol_count; i++)
        if (pe_out_symbols[i].str >= 0)
            pe_wr32(pe_out_symbols[i].raw + 4,
                    pe_strings[pe_out_symbols[i].str].offset);
    if (!pe_out_symbol_count && !pe_strtab_size)
        return;
    pe_symtab_offset = pe_file_size;
    uint64_t end = pe_file_size +
                   static_cast<uint64_t>(pe_out_symbol_count) * CoffSymbolSize +
                   4 + pe_strtab_size;
    pe_file_size = pe_align_up(end, cfg.file_align);
}

/* ---------------- relocations ---------------- */

static void pe_add16(uint8_t *p, uint16_t v)
{
    pe_wr16(p, static_cast<uint16_t>(pe_rd16(p) + v));
}
static void pe_add32(uint8_t *p, uint32_t v)
{
    pe_wr32(p, pe_rd32(p) + v);
}
static void pe_add64(uint8_t *p, uint64_t v)
{
    pe_wr64(p, pe_rd64(p) + v);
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
        uint32_t va = pe_rd32(rel), ix = pe_rd32(rel + 4);
        uint16_t type = pe_rd16(rel + 8);
        if (va >= c->size) {
            pe_error("relocation points beyond the end of its parent section");
            continue;
        }
        uint8_t *off = buf + va;
        ld::PeSymbol *sym;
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
        ld::PeOutput *os;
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
        uint32_t width;
        if (type == ImageRelAmd64Addr64) {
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
            uint16_t selected;
            if (os) {
                selected = static_cast<uint16_t>(os->index);
            } else {
                selected = static_cast<uint16_t>(pe_output_count + 1);
            }
            pe_add16(off, static_cast<uint16_t>(selected));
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
        pe_wr32(buf, c->target->rva);
        pe_wr32(buf + 12, c->target3->rva);
        pe_wr32(buf + 16, c->target2->rva);
        break;
    case ld::PeChunkLookup:
        pe_wr64(buf, c->target->rva);
        break;
    case ld::PeChunkOrdinalOnly:
        pe_wr64(buf, (1ull << 63) | c->value);
        break;
    case ld::PeChunkHintName:
        pe_wr16(buf, static_cast<uint16_t>(c->value));
        memcpy(buf + 2, c->str, strlen(c->str));
        break;
    case ld::PeChunkString:
        memcpy(buf, c->str, c->size);
        break;
    case ld::PeChunkImportThunk:
        buf[0] = 0xff;
        buf[1] = 0x25;
        pe_wr32(buf + 2,
                static_cast<uint32_t>(pe_symbol_rva(c->sym) - c->rva - 6));
        break;
    case ld::PeChunkAbsolutePointer:
        pe_wr64(buf, c->value);
        break;
    case ld::PeChunkPseudoRelocTable: {
        if (!c->aux_count)
            break;
        auto *rels = static_cast<PePseudoReloc *>(c->aux);
        pe_wr32(buf, 0);
        pe_wr32(buf + 4, 0);
        pe_wr32(buf + 8, 1);
        for (uint32_t i = 0; i < c->aux_count; i++) {
            pe_wr32(buf + 12 + 12 * i,
                    static_cast<uint32_t>(pe_symbol_rva(rels[i].sym)));
            pe_wr32(buf + 16 + 12 * i, rels[i].target->rva + rels[i].offset);
            pe_wr32(buf + 20 + 12 * i, rels[i].flags);
        }
        break;
    }
    case ld::PeChunkDebugDirectory: {
        ld::PeChunk *cv = pe_cv_record;
        memset(buf, 0, PeDebugDirectorySize);
        pe_wr32(buf + 12, ImageDebugTypeCodeview);
        pe_wr32(buf + 16, cv->size);
        pe_wr32(buf + 20, cv->rva);
        pe_wr32(buf + 24, cv->os->file_offset + (cv->rva - cv->os->rva));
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
        pe_wr64(buf, pe_symbol_rva(c->sym) + cfg.image_base);
        break;
    case ld::PeChunkExportDirectory: {
        auto *dll = static_cast<ld::PeChunk *>(c->aux);
        memset(buf, 0, PeExportDirectorySize);
        pe_wr32(buf + 12, dll->rva);
        pe_wr32(buf + 16, pe_export_base);
        pe_wr32(buf + 20, static_cast<uint32_t>(c->value));
        pe_wr32(buf + 24, c->aux_count);
        pe_wr32(buf + 28, c->target->rva);
        pe_wr32(buf + 32, c->target2->rva);
        pe_wr32(buf + 36, c->target3->rva);
        break;
    }
    case ld::PeChunkExportAddressTable:
        for (uint32_t i = 0; i < cfg.nexports; i++) {
            ld::PeExport *e = &cfg.exports[i];
            if (e->forward_chunk)
                pe_wr32(buf + 4 * (e->ordinal - pe_export_base),
                        e->forward_chunk->rva);
            else if (e->sym && pe_sym_is_defined(e->sym))
                pe_wr32(buf + 4 * (e->ordinal - pe_export_base),
                        static_cast<uint32_t>(pe_symbol_rva(e->sym)));
        }
        break;
    case ld::PeChunkExportNamePointers: {
        auto **strs = static_cast<ld::PeChunk **>(c->aux);
        for (uint32_t i = 0; i < c->aux_count; i++)
            pe_wr32(buf + 4 * i, strs[i]->rva);
        break;
    }
    case ld::PeChunkExportOrdinals: {
        uint32_t k = 0;
        for (uint32_t i = 0; i < cfg.nexports; i++)
            if (!cfg.exports[i].no_name)
                pe_wr16(buf + 2 * k++,
                        static_cast<uint16_t>(cfg.exports[i].ordinal -
                                              pe_export_base));
        break;
    }
    }
    (void)image;
}

/* ---------------- headers ---------------- */

static constexpr uint8_t pe_dos_program[] = {
    0x0e, 0x1f, 0xba, 0x0e, 0x00, 0xb4, 0x09, 0xcd, 0x21, 0xb8, 0x01, 0x4c,
    0xcd, 0x21, 0x54, 0x68, 0x69, 0x73, 0x20, 0x70, 0x72, 0x6f, 0x67, 0x72,
    0x61, 0x6d, 0x20, 0x63, 0x61, 0x6e, 0x6e, 0x6f, 0x74, 0x20, 0x62, 0x65,
    0x20, 0x72, 0x75, 0x6e, 0x20, 0x69, 0x6e, 0x20, 0x44, 0x4f, 0x53, 0x20,
    0x6d, 0x6f, 0x64, 0x65, 0x2e, 0x24, 0x00, 0x00,
};

static uint32_t pe_size_of_initialized_data()
{
    uint32_t r = 0;
    for (uint32_t i = 0; i < pe_output_count; i++)
        if (pe_outputs[i]->chars & ImageScnCntInitializedData)
            r += pe_outputs[i]->raw_size;
    return r;
}

static void pe_headers_write(uint8_t *img)
{
    const uint32_t stub = PeDosHeaderSize + sizeof pe_dos_program;
    img[0] = 'M';
    img[1] = 'Z';
    pe_wr16(img + 2, stub % 512);
    pe_wr16(img + 4, static_cast<uint16_t>((stub + 511) / 512));
    pe_wr16(img + 8, PeDosHeaderSize / 16);
    pe_wr16(img + 24, PeDosHeaderSize);
    pe_wr32(img + 60, stub);
    memcpy(img + PeDosHeaderSize, pe_dos_program, sizeof pe_dos_program);
    uint8_t *p = img + stub;
    memcpy(p, "PE\0\0", 4);
    uint8_t *coff = p + 4;
    pe_wr16(coff, ImageFileMachineAmd64);
    pe_wr16(coff + 2, static_cast<uint16_t>(pe_output_count));
    uint16_t ch = ImageFileExecutableImage;
    if (cfg.large_address_aware)
        ch |= ImageFileLargeAddressAware;
    if (cfg.dll)
        ch |= ImageFileDll;
    if (!cfg.relocatable)
        ch |= ImageFileRelocsStripped;
    pe_wr16(coff + 16, Pe32plusOptionalHeaderSize);
    pe_wr16(coff + 18, ch);
    if (pe_out_symbol_count || pe_strtab_size) {
        pe_wr32(coff + 8, static_cast<uint32_t>(pe_symtab_offset));
        pe_wr32(coff + 12, pe_out_symbol_count);
    }
    uint8_t *o = coff + CoffFileHeaderSize;
    pe_wr16(o, Pe32plusMagic);
    o[2] = 14;
    o[3] = 0;
    if (pe_text && !pe_text->removed && pe_text->virtual_size) {
        pe_wr32(o + 4, pe_text->raw_size);
        pe_wr32(o + 20, pe_text->rva);
    }
    pe_wr32(o + 8, pe_size_of_initialized_data());
    if (!cfg.no_entry && pe_entry_sym && pe_sym_is_defined(pe_entry_sym))
        pe_wr32(o + 16, static_cast<uint32_t>(pe_symbol_rva(pe_entry_sym)));
    pe_wr64(o + 24, cfg.image_base);
    pe_wr32(o + 32, cfg.section_align);
    pe_wr32(o + 36, cfg.file_align);
    pe_wr16(o + 40, cfg.major_os);
    pe_wr16(o + 42, cfg.minor_os);
    pe_wr16(o + 44, cfg.major_image);
    pe_wr16(o + 46, cfg.minor_image);
    pe_wr16(o + 48, cfg.major_subsystem);
    pe_wr16(o + 50, cfg.minor_subsystem);
    pe_wr32(o + 56, pe_size_of_image);
    pe_wr32(o + 60, pe_size_of_headers);
    pe_wr16(o + 68, cfg.subsystem);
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
    pe_wr16(o + 70, dc);
    pe_wr64(o + 72, cfg.stack_reserve);
    pe_wr64(o + 80, cfg.stack_commit);
    pe_wr64(o + 88, cfg.heap_reserve);
    pe_wr64(o + 96, cfg.heap_commit);
    pe_wr32(o + 108, PeDirCount);
    uint8_t *dir = o + 112;
#define PE_DIR(i, rva, size)                                                   \
    do {                                                                       \
        pe_wr32(dir + 8 * (i), (rva));                                         \
        pe_wr32(dir + 8 * (i) + 4, (size));                                    \
    } while (0)
    if (pe_edata_start)
        PE_DIR(PeDirExport, pe_edata_start->rva,
               pe_edata_end->rva + pe_edata_end->size - pe_edata_start->rva);
    if (pe_import_table_start)
        PE_DIR(PeDirImport, pe_import_table_start->rva, pe_import_table_size);
    if (pe_iat_start)
        PE_DIR(PeDirIat, pe_iat_start->rva, pe_iat_size);
    if (pe_pdata_first)
        PE_DIR(PeDirException, pe_pdata_first->rva,
               pe_pdata_last->rva + pe_pdata_last->size - pe_pdata_first->rva);
    if (!pe_reloc->removed && pe_reloc->virtual_size)
        PE_DIR(PeDirBasereloc, pe_reloc->rva, pe_reloc->virtual_size);
    ld::PeSymbol *tls = pe_sym_find("_tls_used");
    if (tls && pe_sym_is_defined(tls))
        PE_DIR(PeDirTls, (uint32_t)pe_symbol_rva(tls), PeTlsDirectory64Size);
    if (pe_debug_directory)
        PE_DIR(PeDirDebug, pe_debug_directory->rva, pe_debug_directory->size);
    ld::PeSymbol *lc = pe_sym_find("_load_config_used");
    if (lc && lc->kind == ld::PeSymRegular && lc->chunk) {
        ld::PeChunk *c = lc->chunk;
        uint64_t off = lc->value;
        if (!c->has_data || off + 4 > c->size)
            pe_error("_load_config_used is malformed");
        else {
            uint32_t size = pe_rd32(c->data + off);
            if (off + size > c->size)
                pe_error("_load_config_used is too large");
            else
                PE_DIR(PeDirLoadConfig, (uint32_t)pe_symbol_rva(lc), size);
        }
    }
#undef PE_DIR
    uint8_t *sh = dir + 8 * PeDirCount;
    for (uint32_t i = 0; i < pe_output_count;
         i++, sh += CoffSectionHeaderSize) {
        ld::PeOutput *s = pe_outputs[i];
        if (s->strtab_offset) {
            char nm[16];
            snprintf(nm, sizeof nm, "/%u", s->strtab_offset);
            size_t selected;
            if (strlen(nm) < 8) {
                selected = strlen(nm);
            } else {
                selected = 8;
            }
            memcpy(sh, nm, selected);
        } else
            memcpy(sh, s->name, strlen(s->name) < 8 ? strlen(s->name) : 8);
        pe_wr32(sh + 8, s->virtual_size);
        pe_wr32(sh + 12, s->rva);
        pe_wr32(sh + 16, s->raw_size);
        pe_wr32(sh + 20, s->file_offset);
        pe_wr32(sh + 36, s->chars);
    }
    if (pe_out_symbol_count || pe_strtab_size) {
        uint8_t *st = img + pe_symtab_offset;
        for (uint32_t i = 0; i < pe_out_symbol_count; i++)
            memcpy(st + static_cast<size_t>(i) * CoffSymbolSize,
                   pe_out_symbols[i].raw, CoffSymbolSize);
        st += static_cast<size_t>(pe_out_symbol_count) * CoffSymbolSize;
        pe_wr32(st, static_cast<uint32_t>(pe_strtab_size) + 4);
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
    int fd = port::file_open_at(pe_dirfd, cfg.map_file,
                                port::OPEN_WRITE | port::OPEN_CREATE |
                                    port::OPEN_TRUNC | port::OPEN_CLOEXEC,
                                0644);
    if (fd >= 0)
        m = fdopen(fd, "w");
    if (!m) {
        pe_error("cannot open %s: %s", cfg.map_file, strerror(errno));
        if (fd >= 0)
            port::file_close(fd);
        return;
    }
    fprintf(m, "Address  Size     Align Out     In      Symbol\n");
    for (uint32_t i = 0; i < pe_output_count; i++) {
        ld::PeOutput *o = pe_outputs[i];
        fprintf(m, "%08x %08x %5u %s\n", o->rva, o->virtual_size,
                cfg.section_align, o->name);
        for (uint32_t k = 0; k < o->nchunks; k++) {
            ld::PeChunk *c = o->chunks[k];
            if (c->kind != ld::PeChunkSection)
                continue;
            fprintf(m, "%08x %08x %5u         %s:(%s)\n", c->rva, c->size,
                    c->align, c->file->path, c->name);
        }
    }
    fclose(m);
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
    uint64_t __size;
    if (pe_file_size) {
        __size = pe_file_size;
    } else {
        __size = 1;
    }
    auto *img = static_cast<uint8_t *>(calloc(1, __size));
    if (!img)
        pe_oom();
    /* sections: code gaps are int3 */
    for (uint32_t i = 0; i < pe_output_count; i++) {
        ld::PeOutput *o = pe_outputs[i];
        uint8_t *sb = img + o->file_offset;
        if (o->raw_size && (o->chars & ImageScnCntCode))
            memset(sb, 0xcc, o->raw_size);
        for (uint32_t k = 0; k < o->nchunks; k++) {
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
        if ((e - b) % 12) {
            pe_error("unexpected .pdata size: %ld is not a multiple of 12",
                     static_cast<long>(e - b));
        } else {
            /* RUNTIME_FUNCTION rows of begin, end, unwind: sorted as a typed
               copy of the image's bytes */
            using Row = std::array<uint8_t, 12>;
            size_t n = static_cast<size_t>(e - b) / 12;
            auto *rows = static_cast<Row *>(pe_alloc(n * sizeof(Row)));
            memcpy(rows, b, n * sizeof(Row));
            std::sort(rows, rows + n, [](const Row &x, const Row &y) {
                return pe_rd32(x.data()) < pe_rd32(y.data());
            });
            memcpy(b, rows, n * sizeof(Row));
        }
    }
    /* the TLS directory's alignment field */
    if (pe_tls_alignment) {
        ld::PeSymbol *tls = pe_sym_find("_tls_used");
        ld::PeOutput *os;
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
                uint32_t chars = pe_rd32(d + 36);
                pe_wr32(d + 36,
                        (chars & ~static_cast<uint32_t>(ImageScnAlignMask)) |
                            ((a + 1) << 20));
            }
        }
    }
    /* build id and time stamps */
    uint32_t timestamp = 0;
    if (cfg.insert_timestamp) {
        const char *e = getenv("SOURCE_DATE_EPOCH");
        if (e) {
            uint64_t v;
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
        uint64_t h;
        if (cfg.build_id) {
            h = common::digest_xxh3(img, pe_file_size);
        } else {
            h = 0;
        }
        if (cfg.build_id) {
            memcpy(cv, "RSDS", 4);
            pe_wr64(cv + 4, h);
            memcpy(cv + 12, "LLD PDB.", 8);
            pe_wr32(cv + 20, 1);
        }
    }
    if (pe_debug_directory && !pe_debug_directory->os->removed)
        pe_wr32(pe_chunk_buffer(img, pe_debug_directory) + 4, timestamp);
    pe_wr32(img + PeDosHeaderSize + sizeof pe_dos_program + 4 + 4, timestamp);
    if (pe_error_count) {
        free(img);
        return false;
    }
    int fd = port::file_open_at(pe_dirfd, cfg.output,
                                port::OPEN_WRITE | port::OPEN_CREATE |
                                    port::OPEN_TRUNC | port::OPEN_CLOEXEC,
                                0755);
    bool ok = fd >= 0;
    size_t done = 0;
    while (ok && done < pe_file_size) {
        ptrdiff_t w =
            port::file_write_bytes(fd, img + done, pe_file_size - done);
        if (w <= 0)
            ok = false;
        else
            done += static_cast<size_t>(w);
    }
    if (!ok)
        pe_error("cannot write %s: %s", cfg.output, strerror(errno));
    if (fd >= 0)
        port::file_close(fd);
    free(img);
    if (cfg.map_file)
        pe_map_write();
    return ok;
}

} // namespace ld
