#include <algorithm>

/* pe-layout.cpp: the PE linker's layout (see the comment below). */

namespace ld
{
/*
 * Layout, as lld's Writer::run up to the file: import tables, partial and
 * output sections, import thunks, the misc chunks (local imports, the debug
 * directory and build id record, pseudo relocations, constructor lists),
 * the export table, section merging, the order of output sections, and
 * addresses (with the base relocation blocks made when .reloc's turn comes).
 */

static ld::PePartial **pe_partials; /* sorted by (name, chars) */
static uint32_t pe_partial_count, pe_partial_capacity;
static ld::PeOutput **pe_outputs;
static uint32_t pe_output_count, pe_output_capacity;
static ld::PeOutput *pe_text, *pe_rdata, *pe_buildid, *pe_data, *pe_pdata,
    *pe_edata, *pe_reloc, *pe_ctors, *pe_dtors;
static ld::PeChunk *pe_pdata_first, *pe_pdata_last;
static ld::PeChunk *pe_import_table_start, *pe_iat_start;
static uint32_t pe_import_table_size, pe_iat_size;
static ld::PeChunk *pe_edata_start, *pe_edata_end;
static ld::PeChunk *pe_debug_directory, *pe_cv_record;
static uint32_t pe_tls_alignment;
static uint32_t
    pe_export_base; /* the lowest ordinal (the export directory's OrdinalBase) */
static uint32_t pe_size_of_headers, pe_size_of_image;
static uint64_t pe_file_size;
/* idata */
static ld::PeChunk **pe_idata_dirs, **pe_idata_lookups, **pe_idata_addresses,
    **pe_idata_hints, **pe_idata_names;
static uint32_t pe_ndirs, pe_nlookups, pe_naddresses, pe_nhints, pe_nnames;
static uint32_t pe_cdirs, pe_clookups, pe_caddresses, pe_chints, pe_cnames;

struct PePseudoReloc {
    ld::PeSymbol *sym;
    ld::PeChunk *target;
    uint32_t offset;
    uint32_t flags;
};

static void pe_layout_reset()
{
    for (uint32_t i = 0; i < pe_partial_count; i++)
        free(pe_partials[i]->chunks);
    free(pe_partials);
    pe_partials = nullptr;
    pe_partial_count = pe_partial_capacity = 0;
    for (uint32_t i = 0; i < pe_output_count; i++)
        free(pe_outputs[i]->chunks);
    free(pe_outputs);
    pe_outputs = nullptr;
    pe_output_count = pe_output_capacity = 0;
    pe_text = pe_rdata = pe_buildid = pe_data = pe_pdata = pe_edata = pe_reloc =
        pe_ctors = pe_dtors = nullptr;
    pe_pdata_first = pe_pdata_last = nullptr;
    pe_import_table_start = pe_iat_start = nullptr;
    pe_import_table_size = pe_iat_size = 0;
    pe_edata_start = pe_edata_end = nullptr;
    pe_debug_directory = pe_cv_record = nullptr;
    pe_tls_alignment = 0;
    pe_export_base = 0;
    pe_size_of_headers = pe_size_of_image = 0;
    pe_file_size = 0;
    free(pe_idata_dirs);
    free(pe_idata_lookups);
    free(pe_idata_addresses);
    free(pe_idata_hints);
    free(pe_idata_names);
    pe_idata_dirs = pe_idata_lookups = pe_idata_addresses = pe_idata_hints =
        pe_idata_names = nullptr;
    pe_ndirs = pe_nlookups = pe_naddresses = pe_nhints = pe_nnames = 0;
    pe_cdirs = pe_clookups = pe_caddresses = pe_chints = pe_cnames = 0;
}

static int pe_partial_cmp(const char *name, uint32_t chars,
                          const ld::PePartial *p)
{
    int c = strcmp(name, p->name);
    if (c)
        return c;
    if (chars < p->chars) {
        return -1;
    }
    if (chars > p->chars) {
        return 1;
    }
    return 0;
}

/* lld createPartialSection: find or insert, keeping the list sorted */
static ld::PePartial *pe_partial_get(const char *name, uint32_t chars)
{
    uint32_t lo = 0, hi = pe_partial_count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        int c = pe_partial_cmp(name, chars, pe_partials[mid]);
        if (!c)
            return pe_partials[mid];
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    auto *p = static_cast<ld::PePartial *>(pe_alloc(sizeof(ld::PePartial)));
    p->name = name;
    p->chars = chars;
    PE_PUSH(pe_partials, pe_partial_count, pe_partial_capacity, p);
    memmove(&pe_partials[lo + 1], &pe_partials[lo],
            (pe_partial_count - 1 - lo) * sizeof *pe_partials);
    pe_partials[lo] = p;
    return p;
}

static ld::PePartial *pe_partial_find(const char *name, uint32_t chars)
{
    for (uint32_t i = 0; i < pe_partial_count; i++)
        if (!pe_partial_cmp(name, chars, pe_partials[i]))
            return pe_partials[i];
    return nullptr;
}

static void pe_partial_add(ld::PePartial *p, ld::PeChunk *c)
{
    PE_PUSH(p->chunks, p->nchunks, p->capacity, c);
}

static void pe_output_add(ld::PeOutput *o, ld::PeChunk *c)
{
    PE_PUSH(o->chunks, o->nchunks, o->capacity, c);
    c->os = o;
}

static ld::PeOutput *pe_output_get(const char *name, uint32_t chars)
{
    for (uint32_t i = 0; i < pe_output_count; i++)
        if (!strcmp(pe_outputs[i]->name, name) && pe_outputs[i]->chars == chars)
            return pe_outputs[i];
    auto *o = static_cast<ld::PeOutput *>(pe_alloc(sizeof(ld::PeOutput)));
    o->name = name;
    o->chars = chars;
    PE_PUSH(pe_outputs, pe_output_count, pe_output_capacity, o);
    return o;
}

static ld::PeOutput *pe_output_find(const char *name)
{
    for (uint32_t i = 0; i < pe_output_count; i++)
        if (!strcmp(pe_outputs[i]->name, name))
            return pe_outputs[i];
    return nullptr;
}

/* ".text$foo" -> ".text"; ".ctors.01234" -> ".ctors" */
static const char *pe_output_section_name(const char *name)
{
    size_t n = strcspn(name, "$");
    const void *selected = nullptr;
    if (n > 1) {
        selected = memchr(name + 1, '.', n - 1);
    } else {
        selected = nullptr;
    }
    const char *dot = static_cast<const char *>(selected);
    if (dot)
        n = static_cast<size_t>(dot - name);
    if (name[n]) {
        return pe_strndup(name, n);
    }
    return name;
}

static bool pe_strip_suffix(const ld::PeChunk *c)
{
    if (c->kind != ld::PeChunkSection || !c->is_comdat || !strchr(c->name, '$'))
        return false;
    static constexpr const char *const p[] = {
        ".text$", ".data$", ".rdata$", ".pdata$", ".xdata$", ".eh_frame$"};
    for (const auto *i : p)
        if (!strncmp(c->name, i, strlen(i)))
            return true;
    return false;
}

static ld::PeChunk *pe_synth(uint8_t kind, uint32_t size, uint32_t align)
{
    ld::PeChunk *c = pe_chunk_new(kind);
    c->size = size;
    c->align = align;
    return c;
}

/* ---------------- .idata (lld IdataContents) ---------------- */

/* whether x's import sorts before y's: by the name after __imp_, then the
   order they were seen */
static bool pe_import_name_before(const ld::PeFile *x, const ld::PeFile *y)
{
    if (int c = strcmp(x->imp_sym->name + 6, y->imp_sym->name + 6))
        return c < 0;
    return x->order < y->order;
}

static bool pe_idata_create()
{
    /* live import files, grouped by DLL (first appearance, case-insensitive), names sorted */
    const char **dlls = nullptr;
    uint32_t ndll = 0, capdll = 0;
    for (uint32_t i = 0; i < pe_import_count; i++) {
        ld::PeFile *f = pe_imports[i];
        if (!f->live || !f->imp_sym ||
            f->imp_sym->kind != ld::PeSymImportData || f->imp_sym->file != f)
            continue;
        bool known = false;
        for (uint32_t k = 0; k < ndll && !known; k++)
            known = !strcasecmp(dlls[k], f->dll_name);
        if (!known)
            PE_PUSH(dlls, ndll, capdll, f->dll_name);
    }
    auto **group = static_cast<ld::PeFile **>(
        malloc((pe_import_count + 1) * sizeof(ld::PeFile *)));
    if (!group)
        pe_oom();
    for (uint32_t d = 0; d < ndll; d++) {
        uint32_t n = 0;
        for (uint32_t i = 0; i < pe_import_count; i++) {
            ld::PeFile *f = pe_imports[i];
            if (f->live && f->imp_sym &&
                f->imp_sym->kind == ld::PeSymImportData &&
                f->imp_sym->file == f && !strcasecmp(f->dll_name, dlls[d]))
                group[n++] = f;
        }
        std::sort(group, group + n, pe_import_name_before);
        uint32_t base = pe_naddresses;
        for (uint32_t i = 0; i < n; i++) {
            ld::PeFile *f = group[i];
            ld::PeChunk *lk = nullptr, *ad = nullptr;
            if (!f->external_name[0]) {
                lk = pe_synth(ld::PeChunkOrdinalOnly, 8, 8);
                ad = pe_synth(ld::PeChunkOrdinalOnly, 8, 8);
                lk->value = ad->value = f->hint;
            } else {
                size_t ln = strlen(f->external_name);
                ld::PeChunk *h =
                    pe_synth(ld::PeChunkHintName,
                             static_cast<uint32_t>(pe_align_up(ln + 3, 2)), 2);
                h->str = f->external_name;
                h->value = f->hint;
                lk = pe_synth(ld::PeChunkLookup, 8, 8);
                ad = pe_synth(ld::PeChunkLookup, 8, 8);
                lk->target = ad->target = h;
                PE_PUSH(pe_idata_hints, pe_nhints, pe_chints, h);
            }
            PE_PUSH(pe_idata_lookups, pe_nlookups, pe_clookups, lk);
            PE_PUSH(pe_idata_addresses, pe_naddresses, pe_caddresses, ad);
        }
        ld::PeChunk *nl = pe_synth(ld::PeChunkNull, 8, 8);
        nl->has_data = false;
        ld::PeChunk *na = pe_synth(ld::PeChunkNull, 8, 8);
        na->has_data = false;
        PE_PUSH(pe_idata_lookups, pe_nlookups, pe_clookups, nl);
        PE_PUSH(pe_idata_addresses, pe_naddresses, pe_caddresses, na);
        for (uint32_t i = 0; i < n; i++) {
            group[i]->location = pe_idata_addresses[base + i];
            group[i]->imp_sym->chunk = group[i]->location;
        }
        ld::PeChunk *name =
            pe_synth(ld::PeChunkString,
                     static_cast<uint32_t>(strlen(group[0]->dll_name)) + 1, 1);
        name->str = group[0]->dll_name;
        PE_PUSH(pe_idata_names, pe_nnames, pe_cnames, name);
        ld::PeChunk *dir =
            pe_synth(ld::PeChunkImportDirectory, PeImportDirectorySize, 4);
        dir->target = pe_idata_lookups[base];
        dir->target2 = pe_idata_addresses[base];
        dir->target3 = name;
        PE_PUSH(pe_idata_dirs, pe_ndirs, pe_cdirs, dir);
    }
    ld::PeChunk *term = pe_synth(ld::PeChunkNull, PeImportDirectorySize, 4);
    term->has_data = false;
    PE_PUSH(pe_idata_dirs, pe_ndirs, pe_cdirs, term);
    free(group);
    free(dlls);
    return ndll != 0;
}

static bool pe_any_live_import()
{
    for (uint32_t i = 0; i < pe_import_count; i++) {
        ld::PeFile *f = pe_imports[i];
        if (f->live && f->imp_sym && f->imp_sym->kind == ld::PeSymImportData &&
            f->imp_sym->file == f)
            return true;
    }
    return false;
}

/* sortCRTSectionChunks: chunks of one object by section number (lld's comparator, stably) */
static bool pe_crt_before(const ld::PeChunk *a, const ld::PeChunk *b)
{
    return a->kind == ld::PeChunkSection && b->kind == ld::PeChunkSection &&
           a->file == b->file && a->section_index < b->section_index;
}

static void pe_crt_sort(ld::PeChunk **v, uint32_t n)
{
    for (uint32_t i = 1; i < n; i++) {
        ld::PeChunk *x = v[i];
        uint32_t j = i;
        while (j > 0 && pe_crt_before(x, v[j - 1])) {
            v[j] = v[j - 1];
            j--;
        }
        v[j] = x;
    }
}

static bool pe_idata_chunk_before(const ld::PeChunk *s, const ld::PeChunk *t)
{
    bool a = s->kind == ld::PeChunkSection, b = t->kind == ld::PeChunkSection;
    if (!a || !b)
        return a && !b;
    const char *pa = s->file->parent ? s->file->parent : "",
               *pb = t->file->parent ? t->file->parent : "";
    int c = strcmp(pa, pb);
    if (c)
        return c < 0;
    return strcmp(s->file->path, t->file->path) < 0;
}

static void pe_create_sections()
{
    const uint32_t data = ImageScnCntInitializedData,
                   bss = ImageScnCntUninitializedData;
    const uint32_t code = ImageScnCntCode, r = ImageScnMemRead,
                   w = ImageScnMemWrite, x = ImageScnMemExecute,
                   discardable = ImageScnMemDiscardable;
    /* link.exe's section order */
    pe_text = pe_output_get(".text", code | r | x);
    pe_output_get(".bss", bss | r | w);
    pe_rdata = pe_output_get(".rdata", data | r);
    pe_buildid = pe_output_get(".buildid", data | r);
    pe_data = pe_output_get(".data", data | r | w);
    pe_pdata = pe_output_get(".pdata", data | r);
    pe_output_get(".idata", data | r);
    pe_edata = pe_output_get(".edata", data | r);
    pe_output_get(".didat", data | r);
    pe_output_get(".rsrc", data | r);
    pe_reloc = pe_output_get(".reloc", data | discardable | r);
    pe_ctors = pe_output_get(".ctors", data | r | w);
    pe_dtors = pe_output_get(".dtors", data | r | w);

    for (uint32_t fi = 0; fi < pe_object_count; fi++) {
        ld::PeFile *f = pe_objects[fi];
        for (uint32_t ci = 0; ci < f->nchunks; ci++) {
            ld::PeChunk *c = f->chunks[ci];
            if (!c->live)
                continue;
            const char *name = c->name;
            if (pe_strip_suffix(c))
                name = pe_strndup(name, strcspn(name, "$"));
            if (!strncmp(name, ".tls", 4) && c->align > pe_tls_alignment)
                pe_tls_alignment = c->align;
            pe_partial_add(pe_partial_get(name, c->chars), c);
        }
    }
    /* GNU import libraries: .idata$N as read-only data, sorted by library/object */
    bool has_idata = false;
    uint32_t rdata_chars = data | r;
    for (bool again = true; again;) {
        again = false;
        for (uint32_t i = 0; i < pe_partial_count && !again; i++) {
            ld::PePartial *p = pe_partials[i];
            if (strncmp(p->name, ".idata", 6) ||
                (p->name[6] && p->name[6] != '$') || p->chars == rdata_chars ||
                !p->nchunks)
                continue;
            ld::PePartial *dst = pe_partial_get(p->name, rdata_chars);
            for (uint32_t k = 0; k < p->nchunks; k++)
                pe_partial_add(dst, p->chunks[k]);
            p->nchunks = 0;
            again = true; /* (the list may have shifted) */
        }
    }
    for (uint32_t i = 0; i < pe_partial_count; i++) {
        ld::PePartial *p = pe_partials[i];
        if (strncmp(p->name, ".idata", 6))
            continue;
        if (p->nchunks)
            has_idata = true;
        for (uint32_t a = 1; a < p->nchunks; a++) {
            ld::PeChunk *v = p->chunks[a];
            uint32_t b = a;
            while (b > 0 && pe_idata_chunk_before(v, p->chunks[b - 1])) {
                p->chunks[b] = p->chunks[b - 1];
                b--;
            }
            p->chunks[b] = v;
        }
    }
    if (pe_any_live_import())
        has_idata = true;
    if (has_idata) {
        pe_idata_create();
        /* lld addSyntheticIdata (only when there is something to import) */
        struct {
            const char *n;
            ld::PeChunk **v;
            uint32_t c;
        } add[] = {
            {.n = ".idata$2", .v = pe_idata_dirs, .c = pe_ndirs},
            {.n = ".idata$4", .v = pe_idata_lookups, .c = pe_nlookups},
            {.n = ".idata$5", .v = pe_idata_addresses, .c = pe_naddresses},
            {.n = ".idata$6", .v = pe_idata_hints, .c = pe_nhints},
            {.n = ".idata$7", .v = pe_idata_names, .c = pe_nnames},
        };
        for (auto &i : add) {
            if (!strcmp(i.n, ".idata$6") && !i.c)
                continue;
            if (!i.c && strcmp(i.n, ".idata$2") && strcmp(i.n, ".idata$4") &&
                strcmp(i.n, ".idata$5") && strcmp(i.n, ".idata$7"))
                continue;
            ld::PePartial *p = pe_partial_get(i.n, rdata_chars);
            for (uint32_t k = 0; k < i.c; k++)
                pe_partial_add(p, i.v[k]);
        }
        /* locateImportTables */
        ld::PePartial *dirs = pe_partial_find(".idata$2", rdata_chars);
        if (dirs) {
            if (dirs->nchunks)
                pe_import_table_start = dirs->chunks[0];
            for (uint32_t k = 0; k < dirs->nchunks; k++)
                pe_import_table_size += dirs->chunks[k]->size;
        }
        ld::PePartial *iat = pe_partial_find(".idata$5", rdata_chars);
        if (iat) {
            if (iat->nchunks)
                pe_iat_start = iat->chunks[0];
            for (uint32_t k = 0; k < iat->nchunks; k++)
                pe_iat_size += iat->chunks[k]->size;
        }
    }
    for (uint32_t i = 0; i < pe_partial_count; i++) {
        ld::PePartial *p = pe_partials[i];
        const char *name = pe_output_section_name(p->name);
        uint32_t chars = p->chars;
        if (!strcmp(name, ".CRT")) {
            chars = data | r;
            pe_log("Processing section %s -> %s", p->name, name);
            pe_crt_sort(p->chunks, p->nchunks);
        }
        ld::PeOutput *o = pe_output_get(name, chars);
        for (uint32_t k = 0; k < p->nchunks; k++)
            pe_output_add(o, p->chunks[k]);
    }
    /* discardable sections last, .debug_* after the others, .rsrc before them */
    auto **sorted = static_cast<ld::PeOutput **>(
        malloc(pe_output_count * sizeof(ld::PeOutput *)));
    if (!sorted)
        pe_oom();
    uint32_t n = 0;
    for (int cls = 0; cls < 4; cls++)
        for (uint32_t i = 0; i < pe_output_count; i++) {
            ld::PeOutput *o = pe_outputs[i];
            int c = 0;
            if ((o->chars & ImageScnMemDiscardable)) {
                if (!strncmp(o->name, ".debug_", 7)) {
                    c = 3;
                } else {
                    c = 2;
                }
            } else if (!strcmp(o->name, ".rsrc")) {
                c = 1;
            } else {
                c = 0;
            }
            if (c == cls)
                sorted[n++] = o;
        }
    memcpy(pe_outputs, sorted, n * sizeof *sorted);
    free(sorted);
}

static void pe_append_import_thunks()
{
    for (uint32_t i = 0; i < pe_import_count; i++) {
        ld::PeFile *f = pe_imports[i];
        if (!f->live || !f->thunk_sym || !f->thunk_live)
            continue;
        if (f->thunk_sym->kind != ld::PeSymImportThunk) {
            pe_error("%s was replaced", f->thunk_sym->name);
            continue;
        }
        pe_output_add(pe_text, f->thunk_sym->chunk);
    }
}

static void pe_runtime_pseudo_relocs()
{
    PePseudoReloc *rels = nullptr;
    uint32_t n = 0, cap = 0;
    for (uint32_t fi = 0; fi < pe_object_count; fi++) {
        ld::PeFile *f = pe_objects[fi];
        for (uint32_t ci = 0; ci < f->nchunks; ci++) {
            ld::PeChunk *c = f->chunks[ci];
            if (c->kind != ld::PeChunkSection || !c->live ||
                (c->header_chars & ImageScnMemDiscardable))
                continue;
            for (uint32_t r = 0; r < c->nrelocs; r++) {
                const uint8_t *rel =
                    c->relocs + static_cast<size_t>(r) * CoffRelocationSize;
                uint32_t ix = pe_rd32(rel + 4);
                ld::PeSymbol *t = nullptr;
                if (ix < f->nsyms) {
                    t = f->syms[ix];
                } else {
                    t = nullptr;
                }
                if (!t || !t->runtime_pseudo_reloc || !pe_sym_is_defined(t) ||
                    !(t->kind == ld::PeSymImportData
                          ? (t->file ? t->file->location
                                     : static_cast<ld::PeChunk *>(nullptr))
                          : t->chunk))
                    continue;
                uint16_t type = pe_rd16(rel + 8);
                int bits = 0;
                if (type == ImageRelAmd64Addr64) {
                    bits = 64;
                } else if ((type == ImageRelAmd64Addr32 ||
                            type == ImageRelAmd64Addr32nb ||
                            (type >= ImageRelAmd64Rel32 &&
                             type <= ImageRelAmd64Rel325))) {
                    bits = 32;
                } else {
                    bits = 0;
                }
                if (!bits) {
                    pe_error("unable to automatically import from %s with "
                             "relocation type %u in %s",
                             t->name, type, pe_file_name(f));
                    continue;
                }
                if (bits < 64)
                    pe_warn("runtime pseudo relocation in %s against symbol %s "
                            "is too narrow (only %d bits wide); this can fail "
                            "at runtime depending on memory layout",
                            pe_file_name(f), t->name, bits);
                PePseudoReloc pr = {.sym = t,
                                    .target = c,
                                    .offset = pe_rd32(rel),
                                    .flags = static_cast<uint32_t>(bits)};
                PE_PUSH(rels, n, cap, pr);
            }
        }
    }
    if (!cfg.pseudo_relocs) {
        for (uint32_t i = 0; i < n; i++)
            pe_error(
                "automatic dllimport of %s in %s requires pseudo relocations",
                rels[i].sym->name, pe_file_name(rels[i].target->file));
        free(rels);
        return;
    }
    if (n) {
        pe_log("Writing %u runtime pseudo relocations", n);
        if (!pe_sym_find("_pei386_runtime_relocator"))
            pe_error("output image has runtime pseudo relocations, but the "
                     "function _pei386_runtime_relocator is missing; it is "
                     "needed for fixing the relocations at runtime");
    }
    uint32_t size = 0;
    if (n) {
        size = 12 + 12 * n;
    } else {
        size = 0;
    }
    ld::PeChunk *table = pe_synth(ld::PeChunkPseudoRelocTable, size, 4);
    if (n) {
        /* (into the arena: the table lives as long as the link) */
        auto *keep =
            static_cast<PePseudoReloc *>(pe_alloc(n * sizeof(PePseudoReloc)));
        memcpy(keep, rels, n * sizeof *keep);
        free(rels);
        rels = keep;
    } else {
        free(rels);
        rels = nullptr;
    }
    table->aux = rels;
    table->aux_count = n;
    pe_output_add(pe_rdata, table);
    ld::PeChunk *end = pe_synth(ld::PeChunkEmpty, 0, 1);
    pe_output_add(pe_rdata, end);
    ld::PeSymbol *head = pe_sym_find("__RUNTIME_PSEUDO_RELOC_LIST__");
    ld::PeSymbol *tail = pe_sym_find("__RUNTIME_PSEUDO_RELOC_LIST_END__");
    if (head) {
        pe_sym_replace(head, ld::PeSymSynthetic, nullptr);
        head->chunk = table;
    }
    if (tail) {
        pe_sym_replace(tail, ld::PeSymSynthetic, nullptr);
        tail->chunk = end;
    }
}

static void pe_insert_at_start(ld::PeOutput *o, ld::PeChunk *c)
{
    PE_PUSH(o->chunks, o->nchunks, o->capacity, c);
    memmove(&o->chunks[1], &o->chunks[0], (o->nchunks - 1) * sizeof *o->chunks);
    o->chunks[0] = c;
    c->os = o;
}

static void pe_ctor_dtor_lists()
{
    ld::PeChunk *ch = pe_synth(ld::PeChunkAbsolutePointer, 8, 8),
                *ce = pe_synth(ld::PeChunkAbsolutePointer, 8, 8);
    ld::PeChunk *dh = pe_synth(ld::PeChunkAbsolutePointer, 8, 8),
                *de = pe_synth(ld::PeChunkAbsolutePointer, 8, 8);
    ch->value = dh->value = UINT64_MAX;
    pe_insert_at_start(pe_ctors, ch);
    pe_output_add(pe_ctors, ce);
    pe_insert_at_start(pe_dtors, dh);
    pe_output_add(pe_dtors, de);
    ld::PeSymbol *cs = pe_sym_find("__CTOR_LIST__"),
                 *ds = pe_sym_find("__DTOR_LIST__");
    if (cs) {
        pe_sym_replace(cs, ld::PeSymSynthetic, nullptr);
        cs->chunk = ch;
    }
    if (ds) {
        pe_sym_replace(ds, ld::PeSymSynthetic, nullptr);
        ds->chunk = dh;
    }
}

static void pe_misc_chunks()
{
    /* (createGuardCFTables without /guard:cf) the image is instrumented if any object was built so */
    for (uint32_t i = 0; i < pe_object_count; i++)
        if (pe_objects[i]->feat00 & 0x800) {
            ld::PeSymbol *g = pe_sym_find("__guard_flags");
            if (g && g->kind == ld::PeSymAbsolute)
                g->value = 0x100;
            break;
        }
    for (uint32_t i = 0; i < pe_local_import_count; i++)
        pe_output_add(pe_rdata, pe_local_import_chunks[i]);
    if (cfg.build_id || cfg.debug == 2) {
        pe_debug_directory =
            pe_synth(ld::PeChunkDebugDirectory, PeDebugDirectorySize, 4);
        pe_output_add(pe_buildid, pe_debug_directory);
        pe_cv_record = pe_synth(ld::PeChunkCodeviewRecord, 25, 4);
        ld::PeSymbol *b = pe_sym_find("__buildid");
        if (b) {
            pe_sym_replace(b, ld::PeSymSynthetic, nullptr);
            b->chunk = pe_cv_record;
            b->value = 4;
        }
        pe_output_add(pe_buildid, pe_cv_record);
    }
    if (cfg.auto_import)
        pe_runtime_pseudo_relocs();
    pe_ctor_dtor_lists();
}

/* ---------------- exports (.edata) ---------------- */

static void pe_export_table()
{
    if (pe_edata->nchunks) {
        pe_edata_start = pe_edata->chunks[0];
        pe_edata_end = pe_edata->chunks[pe_edata->nchunks - 1];
        return;
    }
    if (!cfg.nexports)
        return;
    uint32_t max = 0, base = 0x10000, nnames = 0;
    for (uint32_t i = 0; i < cfg.nexports; i++) {
        max = std::max<uint32_t>(cfg.exports[i].ordinal, max);
        base = std::min<uint32_t>(cfg.exports[i].ordinal, base);
        if (!cfg.exports[i].no_name)
            nnames++;
    }
    ld::PeChunk *dll =
        pe_synth(ld::PeChunkString,
                 static_cast<uint32_t>(strlen(pe_basename(cfg.output))) + 1, 1);
    dll->str = pe_basename(cfg.output);
    pe_export_base = base;
    ld::PeChunk *addr =
        pe_synth(ld::PeChunkExportAddressTable, (max - base + 1) * 4, 1);
    ld::PeChunk *names = pe_synth(ld::PeChunkExportNamePointers, nnames * 4, 1);
    ld::PeChunk *ords = pe_synth(ld::PeChunkExportOrdinals, nnames * 2, 1);
    ld::PeChunk *dir =
        pe_synth(ld::PeChunkExportDirectory, PeExportDirectorySize, 4);
    auto **strs = static_cast<ld::PeChunk **>(
        pe_alloc((nnames + 1) * sizeof(ld::PeChunk *)));
    uint32_t k = 0;
    for (uint32_t i = 0; i < cfg.nexports; i++)
        if (!cfg.exports[i].no_name) {
            ld::PeChunk *s = pe_synth(
                ld::PeChunkString,
                static_cast<uint32_t>(strlen(cfg.exports[i].name)) + 1, 1);
            s->str = cfg.exports[i].name;
            strs[k++] = s;
        }
    dir->target = addr;
    dir->target2 = names;
    dir->target3 = ords;
    dir->sym = nullptr;
    dir->aux = dll;
    dir->value = max - base + 1;
    dir->aux_count = nnames;
    names->aux = strs;
    names->aux_count = nnames;
    pe_output_add(pe_edata, dir);
    pe_output_add(pe_edata, dll);
    pe_output_add(pe_edata, addr);
    pe_output_add(pe_edata, names);
    pe_output_add(pe_edata, ords);
    for (uint32_t i = 0; i < nnames; i++)
        pe_output_add(pe_edata, strs[i]);
    /* forwarders: the address entry is the RVA of "DLL.NAME" */
    for (uint32_t i = 0; i < cfg.nexports; i++)
        if (cfg.exports[i].forward_to) {
            ld::PeChunk *f = pe_synth(
                ld::PeChunkString,
                static_cast<uint32_t>(strlen(cfg.exports[i].forward_to)) + 1,
                1);
            f->str = cfg.exports[i].forward_to;
            cfg.exports[i].forward_chunk = f;
            pe_output_add(pe_edata, f);
        }
    pe_edata_start = dir;
    pe_edata_end = pe_edata->chunks[pe_edata->nchunks - 1];
}

/* ---------------- merging, addresses ---------------- */

/* /MERGE combines named output sections, or renames the source when the
   destination is absent (Microsoft LINK /MERGE documentation):
   https://learn.microsoft.com/en-us/cpp/build/reference/merge-combine-sections
   Resolve chains after $ suffixes have been grouped; reject cycles. */
static const char *pe_directive_merge_target(const char *name)
{
    const char *target = name;
    for (uint32_t depth = 0; depth <= cfg.nmerges; depth++) {
        const char *next = nullptr;
        for (uint32_t i = 0; i < cfg.nmerges; i++)
            if (!strcmp(cfg.merges[i].from, target))
                next = cfg.merges[i].to;
        if (!next || !strcmp(next, target))
            return target;
        target = next;
    }
    pe_error("cyclic /merge directive for %s", name);
    return name;
}

static void pe_merge_sections()
{
    if (pe_pdata->nchunks) {
        pe_pdata_first = pe_pdata->chunks[0];
        pe_pdata_last = pe_pdata->chunks[pe_pdata->nchunks - 1];
    }
    /* lld's defaults (a std::map: in key order) */
    static const struct {
        const char *from, *to;
    } merges[] = {
        {.from = ".00cfg", .to = ".rdata"}, {.from = ".CRT", .to = ".rdata"},
        {.from = ".bss", .to = ".data"},    {.from = ".ctors", .to = ".rdata"},
        {.from = ".didat", .to = ".rdata"}, {.from = ".dtors", .to = ".rdata"},
        {.from = ".edata", .to = ".rdata"}, {.from = ".idata", .to = ".rdata"},
        {.from = ".xdata", .to = ".rdata"},
    };
    for (auto merge : merges) {
        ld::PeOutput *from = pe_output_find(merge.from);
        if (!from)
            continue;
        ld::PeOutput *to = pe_output_find(merge.to);
        if (!to) {
            from->name = merge.to;
            continue;
        }
        for (uint32_t k = 0; k < from->nchunks; k++)
            pe_output_add(to, from->chunks[k]);
        from->nchunks = 0;
    }
    for (uint32_t i = 0; i < pe_output_count; i++) {
        ld::PeOutput *from = pe_outputs[i];
        const char *target = pe_directive_merge_target(from->name);
        if (!strcmp(from->name, target))
            continue;
        ld::PeOutput *to = pe_output_find(target);
        if (!to) {
            from->name = target;
            continue;
        }
        for (uint32_t k = 0; k < from->nchunks; k++)
            pe_output_add(to, from->chunks[k]);
        from->nchunks = 0;
    }
}

static void pe_remove_unused_sections()
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < pe_output_count; i++)
        if (pe_outputs[i] == pe_reloc || pe_outputs[i]->nchunks)
            pe_outputs[n++] = pe_outputs[i];
    pe_output_count = n;
}

struct PeBaserel {
    uint32_t rva;
    uint8_t type;
};

static void pe_baserel_blocks(PeBaserel *v, uint32_t n)
{
    if (!n)
        return;
    std::sort(v, v + n, [](const PeBaserel &x, const PeBaserel &y) {
        return x.rva < y.rva;
    });
    uint32_t i = 0;
    while (i < n) {
        uint32_t page = v[i].rva & ~0xfffu, j = i;
        while (j < n && (v[j].rva & ~0xfffu) == page)
            j++;
        auto size = static_cast<uint32_t>(pe_align_up((j - i) * 2 + 8, 4));
        ld::PeChunk *c = pe_synth(ld::PeChunkBaserelBlock, size, 4);
        c->bytes = static_cast<uint8_t *>(pe_alloc(size));
        pe_wr32(c->bytes, page);
        pe_wr32(c->bytes + 4, size);
        for (uint32_t k = i; k < j; k++)
            pe_wr16(
                c->bytes + 8 + (k - i) * 2,
                static_cast<uint16_t>(static_cast<uint32_t>(v[k].type << 12) |
                                      (v[k].rva - page)));
        pe_output_add(pe_reloc, c);
        i = j;
    }
}

static void pe_add_baserels()
{
    if (!cfg.relocatable)
        return;
    pe_reloc->nchunks = 0;
    PeBaserel *v = nullptr;
    uint32_t n = 0, cap = 0;
    for (uint32_t oi = 0; oi < pe_output_count; oi++) {
        ld::PeOutput *o = pe_outputs[oi];
        if (o->chars & ImageScnMemDiscardable)
            continue;
        for (uint32_t ci = 0; ci < o->nchunks; ci++) {
            ld::PeChunk *c = o->chunks[ci];
            if (c->kind == ld::PeChunkLocalImport) {
                PeBaserel b = {.rva = c->rva, .type = ImageRelBasedDir64};
                PE_PUSH(v, n, cap, b);
                continue;
            }
            if (c->kind != ld::PeChunkSection)
                continue;
            for (uint32_t r = 0; r < c->nrelocs; r++) {
                const uint8_t *rel =
                    c->relocs + static_cast<size_t>(r) * CoffRelocationSize;
                if (pe_rd16(rel + 8) != ImageRelAmd64Addr64)
                    continue;
                uint32_t ix = pe_rd32(rel + 4);
                ld::PeSymbol *t = nullptr;
                if (ix < c->file->nsyms) {
                    t = c->file->syms[ix];
                } else {
                    t = nullptr;
                }
                if (!t || t->kind == ld::PeSymAbsolute)
                    continue;
                PeBaserel b = {.rva = c->rva + pe_rd32(rel),
                               .type = ImageRelBasedDir64};
                PE_PUSH(v, n, cap, b);
            }
        }
        pe_baserel_blocks(v, n);
        n = 0;
    }
    free(v);
}

static void pe_assign_addresses()
{
    pe_size_of_headers = static_cast<uint32_t>(
        pe_align_up(PeDosHeaderSize + 56 + 4 + CoffFileHeaderSize +
                        Pe32plusOptionalHeaderSize +
                        CoffSectionHeaderSize * pe_output_count,
                    cfg.file_align));
    pe_file_size = pe_size_of_headers;
    uint64_t rva = pe_align_up(pe_size_of_headers, cfg.section_align);
    for (uint32_t oi = 0; oi < pe_output_count; oi++) {
        ld::PeOutput *o = pe_outputs[oi];
        if (o == pe_reloc)
            pe_add_baserels();
        uint64_t raw = 0, vsize = 0;
        o->rva = static_cast<uint32_t>(rva);
        for (uint32_t ci = 0; ci < o->nchunks; ci++) {
            ld::PeChunk *c = o->chunks[ci];
            vsize = pe_align_up(vsize, c->align);
            c->rva = static_cast<uint32_t>(rva + vsize);
            c->os = o;
            vsize += c->size;
            if (c->has_data)
                raw = pe_align_up(vsize, cfg.file_align);
        }
        if (vsize > UINT32_MAX)
            pe_error("section larger than 4 GiB: %s", o->name);
        o->virtual_size = static_cast<uint32_t>(vsize);
        o->raw_size = static_cast<uint32_t>(raw);
        if (raw)
            o->file_offset = static_cast<uint32_t>(pe_file_size);
        rva += pe_align_up(vsize, cfg.section_align);
        pe_file_size += pe_align_up(raw, cfg.file_align);
    }
    pe_size_of_image =
        static_cast<uint32_t>(pe_align_up(rva, cfg.section_align));
    if (rva > UINT32_MAX)
        pe_error("image larger than 4 GiB");
}

static void pe_remove_empty_sections()
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < pe_output_count; i++)
        if (pe_outputs[i]->virtual_size)
            pe_outputs[n++] = pe_outputs[i];
        else
            pe_outputs[i]->removed = true;
    pe_output_count = n;
    for (uint32_t i = 0; i < pe_output_count; i++)
        pe_outputs[i]->index = i + 1;
}

static bool pe_layout_run()
{
    pe_create_sections();
    pe_append_import_thunks();
    pe_misc_chunks();
    pe_export_table();
    pe_merge_sections();
    pe_remove_unused_sections();
    if (pe_error_count)
        return false;
    pe_assign_addresses();
    pe_remove_empty_sections();
    if (cfg.implib && (cfg.nexports || cfg.dll))
        pe_implib_write(cfg.implib);
    return pe_error_count == 0;
}

} // namespace ld
