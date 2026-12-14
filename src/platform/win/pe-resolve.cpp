#include <algorithm>
#include "common/keep-extremum.h"

/* pe-resolve.cpp: the PE linker's symbol resolution (see the comment below). */

namespace ld
{
/*
 * Resolution, in lld-link's order (LinkerDriver::linkerMain): the command
 * line's files are queued and read FIFO; an archive adds lazy symbols and
 * queues the members that define symbols already undefined; an object's
 * undefined references to lazy symbols queue their members at the end.
 * Then the entry point, the linker-defined symbols, exports, alternate
 * names and _load_config_used, until nothing new is read; MinGW
 * auto-import loads; the remaining undefined symbols are resolved (weak
 * aliases, __imp_ of local symbols, auto-import) or reported; crtend.o is
 * moved last; COMMON alignment from -aligncomm; --gc-sections.
 */

struct PeTask {
    const char *path; /* a command-line file, or NULL: an archive member */
    bool whole;
    bool default_library;
    bool loaded;
    ld::PeArchive *archive;
    uint32_t offset;
    const char *why;
};

static PeTask *pe_tasks;
static uint32_t pe_task_count, pe_task_capacity, pe_task_next;
static ld::PeSymbol **pe_gc_roots;
static uint32_t pe_gc_root_count, pe_gc_root_capacity;
static const char **pe_directive_exports;
static uint32_t pe_directive_export_count;
static ld::PeChunk **pe_local_import_chunks;
static uint32_t pe_local_import_count, pe_local_import_capacity;
static ld::PeSymbol *pe_entry_sym;
static const char **pe_excluded_defaultlibs;
static uint32_t pe_excluded_defaultlib_count;
static bool pe_exclude_all_defaultlibs;

static void pe_resolve_reset()
{
    free(pe_tasks);
    pe_tasks = nullptr;
    pe_task_count = pe_task_capacity = pe_task_next = 0;
    free(pe_gc_roots);
    pe_gc_roots = nullptr;
    pe_gc_root_count = pe_gc_root_capacity = 0;
    free(static_cast<void *>(pe_directive_exports));
    pe_directive_exports = nullptr;
    pe_directive_export_count = 0;
    free(pe_local_import_chunks);
    pe_local_import_chunks = nullptr;
    pe_local_import_count = pe_local_import_capacity = 0;
    pe_entry_sym = nullptr;
    free(pe_excluded_defaultlibs);
    pe_excluded_defaultlibs = nullptr;
    pe_excluded_defaultlib_count = 0;
    pe_exclude_all_defaultlibs = false;
}

static void pe_queue_member(ld::PeArchive *a, uint32_t offset, const char *why)
{
    if (!pe_archive_seen_insert(a, offset))
        return;
    PeTask t = {.path = nullptr,
                .whole = false,
                .default_library = false,
                .loaded = false,
                .archive = a,
                .offset = offset,
                .why = why};
    PE_PUSH(pe_tasks, pe_task_count, pe_task_capacity, t);
}

static void pe_gc_root_add(ld::PeSymbol *s)
{
    if (s->gc_root)
        return;
    s->gc_root = true;
    PE_PUSH(pe_gc_roots, pe_gc_root_count, pe_gc_root_capacity, s);
}

/* LinkerDriver::addUndefined: a GC root */
static ld::PeSymbol *pe_driver_undefined(const char *name)
{
    ld::PeSymbol *s = pe_add_undefined(name, strlen(name), nullptr, false);
    pe_gc_root_add(s);
    return s;
}

/* ---------------- .drectve ---------------- */

/* Windows command-line tokenizing (lld uses cl::TokenizeWindowsCommandLine) */
static uint32_t pe_directive_tokens(const char *s, size_t n, char ***out)
{
    char **v = nullptr;
    uint32_t count = 0, cap = 0;
    size_t i = 0;
    while (i < n) {
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' ||
                         s[i] == '\r' || s[i] == 0))
            i++;
        if (i >= n)
            break;
        char *tok = static_cast<char *>(pe_alloc(n - i + 1));
        size_t k = 0;
        bool quoted = false;
        while (i < n) {
            char c = s[i];
            if (!quoted &&
                (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0))
                break;
            if (c == '\\') {
                size_t bs = 0;
                while (i < n && s[i] == '\\') {
                    bs++;
                    i++;
                }
                if (i < n && s[i] == '"') {
                    for (size_t b = 0; b < bs / 2; b++)
                        tok[k++] = '\\';
                    if (bs & 1) {
                        tok[k++] = '"';
                        i++;
                    }
                } else
                    for (size_t b = 0; b < bs; b++)
                        tok[k++] = '\\';
                continue;
            }
            if (c == '"') {
                if (quoted && i + 1 < n && s[i + 1] == '"') {
                    tok[k++] = '"';
                    i += 2;
                    continue;
                }
                quoted = !quoted;
                i++;
                continue;
            }
            tok[k++] = c;
            i++;
        }
        tok[k] = 0;
        PE_PUSH(v, count, cap, tok);
    }
    *out = v;
    return count;
}

/* "-NAME:value" or "/NAME:value", NAME case-insensitive: the value or NULL */
static const char *pe_directive_opt(const char *tok, const char *name)
{
    if (tok[0] != '-' && tok[0] != '/')
        return nullptr;
    size_t n = strlen(name);
    if (strncasecmp(tok + 1, name, n))
        return nullptr;
    if (tok[1 + n] == ':')
        return tok + 2 + n;
    if (tok[1 + n] == 0)
        return "";
    return nullptr;
}

static void pe_aligncomm_parse(const char *v)
{
    const char *comma = strrchr(v, ',');
    if (!comma) {
        pe_error("/aligncomm: invalid argument: %s", v);
        return;
    }
    char *name = pe_strndup(v, static_cast<size_t>(comma - v));
    uint64_t a = 0;
    if (!pe_parse_u64(comma + 1, &a) || a > 31) {
        pe_error("/aligncomm: invalid argument: %s", v);
        return;
    }
    for (uint32_t i = 0; i < cfg.nalign_comm; i++)
        if (!strcmp(cfg.align_comm[i].name, name)) {
            cfg.align_comm[i].align =
                std::max(cfg.align_comm[i].align, static_cast<uint32_t>(a));
            return;
        }
    VVECTOR_NEED(cfg.align_comm, cfg.nalign_comm, cfg.align_comm_capacity, 1);
    cfg.align_comm[cfg.nalign_comm].name = name;
    cfg.align_comm[cfg.nalign_comm].align = static_cast<uint32_t>(a);
    cfg.nalign_comm++;
}

static void pe_alternate_name_add(const char *from, const char *to)
{
    for (uint32_t i = 0; i < cfg.nalternate_names; i++)
        if (!strcmp(cfg.alternate_names[i].from, from)) {
            if (strcmp(cfg.alternate_names[i].to, to))
                pe_error("/alternatename: conflicts: %s", from);
            return;
        }
    VVECTOR_NEED(cfg.alternate_names, cfg.nalternate_names,
                 cfg.alternate_names_capacity, 1);
    cfg.alternate_names[cfg.nalternate_names].from = from;
    cfg.alternate_names[cfg.nalternate_names].to = to;
    cfg.nalternate_names++;
}

static void pe_queue_path(const char *path, bool whole,
                          bool default_library = false);

/* /DISALLOWLIB is lld's alias for /NODEFAULTLIB: it suppresses implicit
   libraries, but never a library explicitly named on the command line.
   https://learn.microsoft.com/en-us/cpp/build/reference/nodefaultlib-ignore-libraries */
static bool pe_defaultlib_matches(const char *a, const char *b)
{
    a = pe_basename(a);
    b = pe_basename(b);
    size_t an = strlen(a), bn = strlen(b);
    if (an >= 4 && !strcasecmp(a + an - 4, ".lib"))
        an -= 4;
    if (bn >= 4 && !strcasecmp(b + bn - 4, ".lib"))
        bn -= 4;
    return an == bn && !strncasecmp(a, b, an);
}

static bool pe_defaultlib_excluded(const char *name)
{
    if (pe_exclude_all_defaultlibs)
        return true;
    for (uint32_t i = 0; i < pe_excluded_defaultlib_count; i++)
        if (pe_defaultlib_matches(pe_excluded_defaultlibs[i], name))
            return true;
    return false;
}

static void pe_defaultlib_exclude(const char *name)
{
    /* A late exclusion cannot safely undo symbols already loaded from a
       default library. Diagnose that case until resolution is replayable. */
    for (uint32_t i = 0; i < pe_task_next; i++)
        if (pe_tasks[i].default_library && pe_tasks[i].loaded &&
            (!*name || pe_defaultlib_matches(name, pe_tasks[i].path))) {
            pe_error(
                "late /nodefaultlib excludes an already loaded library: %s",
                pe_tasks[i].path);
            return;
        }
    if (!*name) {
        pe_exclude_all_defaultlibs = true;
        return;
    }
    const char **grown = static_cast<const char **>(
        realloc(pe_excluded_defaultlibs,
                (pe_excluded_defaultlib_count + 1) * sizeof *grown));
    if (!grown)
        common::out_of_memory();
    pe_excluded_defaultlibs = grown;
    pe_excluded_defaultlibs[pe_excluded_defaultlib_count++] = pe_strdup(name);
}

/* /MERGE:FROM=TO.  MSVC CRT objects use /MERGE:.rtc=.rdata.  The names stay
   in the link arena until output sections have been collected. */
static void pe_merge_add(const char *v)
{
    const char *eq = strchr(v, '=');
    if (!eq || eq == v || !eq[1]) {
        pe_error("/merge: invalid argument: %s", v);
        return;
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast)
    VVECTOR_NEED(cfg.merges, cfg.nmerges, cfg.merge_capacity, 1);
    cfg.merges[cfg.nmerges].from = pe_strndup(v, static_cast<size_t>(eq - v));
    cfg.merges[cfg.nmerges].to = pe_strdup(eq + 1);
    cfg.nmerges++;
}

static void pe_directives_parse(ld::PeFile *f)
{
    if (!f->directives_len)
        return;
    pe_log("Directives: %s: %.*s", pe_file_name(f),
           static_cast<int>(f->directives_len), f->directives);
    char **tok = nullptr;
    uint32_t n = pe_directive_tokens(f->directives, f->directives_len, &tok);
    for (uint32_t i = 0; i < n; i++) {
        const char *t = tok[i], *v = nullptr;
        if ((v = pe_directive_opt(t, "export"))) {
            bool dup = false;
            for (uint32_t k = 0; k < pe_directive_export_count && !dup; k++)
                dup = !strcmp(pe_directive_exports[k], v);
            if (dup)
                continue;
            PE_PUSH_STR(pe_directive_exports, pe_directive_export_count, v);
            pe_export_parse(v, true);
        } else if ((v = pe_directive_opt(t, "include"))) {
            pe_driver_undefined(v);
        } else if ((v = pe_directive_opt(t, "exclude-symbols"))) {
            for (const char *s = v; *s;) {
                size_t k = strcspn(s, ",");
                if (k)
                    PE_PUSH_STR(cfg.exclude_symbols, cfg.nexclude_symbols,
                                pe_strndup(s, k));
                s += k;
                if (*s)
                    s++;
            }
        } else if ((v = pe_directive_opt(t, "aligncomm"))) {
            pe_aligncomm_parse(v);
        } else if ((v = pe_directive_opt(t, "alternatename"))) {
            const char *eq = strchr(v, '=');
            if (!eq || eq == v || !eq[1])
                pe_error("/alternatename: invalid argument: %s", v);
            else
                pe_alternate_name_add(
                    pe_strndup(v, static_cast<size_t>(eq - v)), eq + 1);
        } else if ((v = pe_directive_opt(t, "merge"))) {
            pe_merge_add(v);
        } else if ((v = pe_directive_opt(t, "defaultlib"))) {
            /* lld findLib: the name as given, with .lib appended without an extension */
            const char *name = v;
            if (!strchr(pe_basename(name), '.'))
                name = pe_format("%s.lib", name);
            const char *p = pe_msvc_lookup(name);
            if (p)
                pe_queue_path(p, false, true);
        } else if ((v = pe_directive_opt(t, "nodefaultlib")) ||
                   (v = pe_directive_opt(t, "disallowlib"))) {
            pe_defaultlib_exclude(v);
        } else if (pe_directive_opt(t, "failifmismatch") ||
                   pe_directive_opt(t, "editandcontinue") ||
                   pe_directive_opt(t, "guardsym") ||
                   pe_directive_opt(t, "throwingnew") ||
                   pe_directive_opt(t, "manifestdependency") ||
                   pe_directive_opt(t, "release") ||
                   pe_directive_opt(t, "inferasanlibs") ||
                   pe_directive_opt(t, "inferasanlibs:no")) {
            /* nothing to do for these here */
        } else if ((v = pe_directive_opt(t, "section")) ||
                   (v = pe_directive_opt(t, "entry")) ||
                   (v = pe_directive_opt(t, "subsystem")) ||
                   (v = pe_directive_opt(t, "stack"))) {
            pe_error("%s in .drectve is not supported by vlink (%s)", t,
                     pe_file_name(f));
        } else
            pe_error("%s is not allowed in .drectve (%s)", t, pe_file_name(f));
    }
    free(tok);
}

/* ---------------- reading files ---------------- */

static bool pe_is_coff_object(const uint8_t *d, size_t n)
{
    /* machine 0 (IMAGE_FILE_MACHINE_UNKNOWN): objects of the CRT that hold only debug sections, taken as x64 as lld does */
    return n >= CoffFileHeaderSize &&
           (pe_rd16(d) == ImageFileMachineAmd64 || pe_rd16(d) == 0);
}

static bool pe_is_short_import(const uint8_t *d, size_t n)
{
    return n >= 4 && pe_rd16(d) == 0 && pe_rd16(d + 2) == ImportObjectHdrSig2;
}

static void pe_buffer_add(const char *path, const char *parent,
                          const uint8_t *d, size_t n)
{
    auto *f = static_cast<ld::PeFile *>(pe_alloc(sizeof(ld::PeFile)));
    f->path = path;
    f->parent = parent;
    f->data = d;
    f->size = n;
    pe_log("Reading %s", pe_file_name(f));
    if (pe_is_short_import(d, n)) {
        f->kind = ld::PeFileImport;
        if (pe_import_parse(f)) {
            f->order = pe_import_count;
            PE_PUSH(pe_imports, pe_import_count, pe_import_capacity, f);
        }
        return;
    }
    if (n >= 2 && (pe_rd16(d) == ImageFileMachineI386 ||
                   pe_rd16(d) == ImageFileMachineArm64 || pe_rd16(d) == 0x1c4 ||
                   pe_rd16(d) == 0xa641)) {
        pe_error("%s: machine type %#x conflicts with x64", pe_file_name(f),
                 pe_rd16(d));
        return;
    }
    if (!pe_is_coff_object(d, n)) {
        if (n >= 4 && !memcmp(d,
                              "\x7f"
                              "ELF",
                              4))
            pe_error("%s: unknown file type (an ELF file)", pe_file_name(f));
        else if (n >= 2 && d[0] == 'M' && d[1] == 'Z')
            pe_error("%s: bad file type. Did you specify a DLL instead of an "
                     "import library?",
                     pe_file_name(f));
        else
            pe_error("%s: unknown file type", pe_file_name(f));
        return;
    }
    f->kind = ld::PeFileObject;
    if (!pe_obj_parse(f))
        return;
    f->order = pe_object_count;
    PE_PUSH(pe_objects, pe_object_count, pe_object_capacity, f);
    pe_directives_parse(f);
}

static void pe_queue_path(const char *path, bool whole, bool default_library)
{
    PeTask t = {.path = path,
                .whole = whole,
                .default_library = default_library,
                .loaded = false,
                .archive = nullptr,
                .offset = 0,
                .why = nullptr};
    PE_PUSH(pe_tasks, pe_task_count, pe_task_capacity, t);
}

static void pe_task_run(PeTask *t)
{
    if (t->path && t->default_library && pe_defaultlib_excluded(t->path))
        return;
    if (!t->path) {
        const uint8_t *body = nullptr;
        size_t n = 0;
        const char *name = nullptr;
        if (!pe_archive_member(t->archive, t->offset, &body, &n, &name))
            return;
        uint32_t before = pe_object_count + pe_import_count;
        pe_buffer_add(name, t->archive->path, body, n);
        if (pe_object_count + pe_import_count > before && t->why)
            pe_log("Loaded %s(%s) for %s", pe_basename(t->archive->path), name,
                   t->why);
        return;
    }
    size_t n = 0;
    const uint8_t *d = pe_file_map(t->path, &n);
    if (!d)
        return;
    if (n >= 8 && (!memcmp(d, "!<arch>\n", 8) || !memcmp(d, "!<thin>\n", 8))) {
        pe_log("Reading %s", t->path);
        ld::PeArchive *a = pe_archive_open(t->path, d, n);
        if (!a)
            return;
        if (t->whole) {
            /* every member, in order */
            uint32_t off = 8;
            while (static_cast<uint64_t>(off) + 60 <= n) {
                const uint8_t *body = nullptr;
                size_t sz = 0;
                const char *name = nullptr;
                if (!pe_archive_member(a, off, &body, &sz, &name))
                    return;
                const uint8_t *h = d + off;
                bool special = h[0] == '/' &&
                               (h[1] == ' ' || (h[1] == '/' && h[2] == ' '));
                if (!special && pe_archive_seen_insert(a, off))
                    pe_buffer_add(name, t->path, body, sz);
                off += 60 + static_cast<uint32_t>(sz);
                off += off & 1;
            }
            return;
        }
        for (uint32_t i = 0; i < a->nsymbols; i++)
            pe_add_lazy(a, a->symbols[i].name, a->symbols[i].offset);
        return;
    }
    pe_buffer_add(t->path, nullptr, d, n);
}

/* LinkerDriver::run: true if anything was read */
static bool pe_run()
{
    bool did = pe_task_next < pe_task_count;
    while (pe_task_next < pe_task_count && pe_error_count == 0) {
        uint32_t index = pe_task_next++;
        PeTask t = pe_tasks[index];
        if (t.path && t.default_library && !pe_defaultlib_excluded(t.path))
            pe_tasks[index].loaded = true;
        pe_task_run(&t);
    }
    return did;
}

/* ---------------- the driver's steps ---------------- */

static void pe_resolve_weak(ld::PeSymbol *s)
{
    /* follow the chain of weak aliases to a definition (lld Undefined::getDefinedWeakAlias) */
    ld::PeSymbol *a = s->weak_alias;
    for (int depth = 0; a && depth < 64; depth++) {
        if (pe_sym_is_defined(a))
            break;
        if (a->kind != ld::PeSymUndefined)
            return;
        a = a->weak_alias;
    }
    if (!a || !pe_sym_is_defined(a))
        return;
    /* lld replaceKeepingName: the definition copied over the undefined symbol, which keeps its name */
    ld::PeSymbol *next = s->hash_next;
    const char *name = s->name;
    uint32_t n = s->name_len;
    bool root = s->gc_root;
    *s = *a;
    s->hash_next = next;
    s->name = name;
    s->name_len = n;
    s->gc_root = root || a->gc_root;
    s->external = true;
}

static bool pe_auto_import(ld::PeSymbol *s)
{
    ld::PeSymbol *imp = pe_sym_find(pe_format("__imp_%s", s->name));
    if (!imp ||
        (imp->kind != ld::PeSymImportData && imp->kind != ld::PeSymRegular))
        return false;
    if (imp->kind == ld::PeSymImportData)
        pe_log("Automatically importing %s from %s", s->name,
               imp->file->dll_name);
    else
        pe_log("Automatically importing %s from %s", s->name,
               pe_file_name(imp->file));
    /* replaceKeepingName: the IAT slot, marked for a pseudo relocation per reference */
    ld::PeSymbol *next = s->hash_next;
    const char *name = s->name;
    uint32_t n = s->name_len;
    bool root = s->gc_root, used = s->used_in_regular;
    *s = *imp;
    s->hash_next = next;
    s->name = name;
    s->name_len = n;
    s->gc_root = root;
    s->used_in_regular = used;
    s->written = false;
    s->runtime_pseudo_reloc = true;
    /* .refptr.NAME pointing at NAME alone becomes the IAT slot itself */
    ld::PeSymbol *refptr = pe_sym_find(pe_format(".refptr.%s", name));
    if (refptr && refptr->kind == ld::PeSymRegular && refptr->chunk &&
        refptr->chunk->size == 8 && refptr->chunk->kind == ld::PeChunkSection &&
        refptr->chunk->nrelocs == 1) {
        ld::PeChunk *rc = refptr->chunk;
        uint32_t ix = pe_rd32(rc->relocs + 4);
        if (ix < rc->file->nsyms && rc->file->syms[ix] == s) {
            pe_log("Replacing .refptr.%s with %s", name, imp->name);
            rc->live = false;
            ld::PeSymbol *rn = refptr->hash_next;
            const char *rname = refptr->name;
            uint32_t rl = refptr->name_len;
            bool rroot = refptr->gc_root, rused = refptr->used_in_regular;
            *refptr = *imp;
            refptr->hash_next = rn;
            refptr->name = rname;
            refptr->name_len = rl;
            refptr->gc_root = rroot;
            refptr->used_in_regular = rused;
            refptr->written = false;
        }
    }
    return true;
}

/* where an undefined symbol is referenced (lld getSymbolLocations) */
static void pe_undefined_locations(ld::PeFile *f, uint32_t symindex, char **out,
                                   size_t *len, uint32_t *shown,
                                   uint32_t *total)
{
    for (uint32_t ci = 0; ci < f->nchunks; ci++) {
        ld::PeChunk *c = f->chunks[ci];
        if (c->kind != ld::PeChunkSection)
            continue;
        for (uint32_t r = 0; r < c->nrelocs; r++) {
            const uint8_t *rel =
                c->relocs + static_cast<size_t>(r) * CoffRelocationSize;
            if (pe_rd32(rel + 4) != symindex)
                continue;
            (*total)++;
            if (*shown >= 3)
                continue;
            uint32_t addr = pe_rd32(rel);
            ld::PeSymbol *best = nullptr;
            for (uint32_t k = 0; k < f->nsyms; k++) {
                ld::PeSymbol *s = f->syms[k];
                if (!s || s->kind != ld::PeSymRegular || s->file != f ||
                    s->chunk != c || s->value > addr ||
                    (best && s->value < best->value))
                    continue;
                best = s;
            }
            const char *loc = nullptr;
            if (best) {
                loc =
                    pe_format("\n>>> referenced by %s:(%.*s)", pe_file_name(f),
                              static_cast<int>(best->name_len), best->name);
            } else {
                loc = pe_format("\n>>> referenced by %s", pe_file_name(f));
            }
            size_t ln = strlen(loc);
            char *nb = static_cast<char *>(pe_alloc(*len + ln + 1));
            memcpy(nb, *out, *len);
            memcpy(nb + *len, loc, ln + 1);
            *out = nb;
            *len += ln;
            (*shown)++;
        }
    }
}

static void pe_report_undefined(ld::PeSymbol **undefs, uint32_t nundef)
{
    if (!nundef)
        return;
    for (uint32_t i = 0; i < pe_gc_root_count; i++)
        for (uint32_t k = 0; k < nundef; k++)
            if (undefs[k] == pe_gc_roots[i])
                pe_error("<root>: undefined symbol: %s", undefs[k]->name);
    /* per symbol, the files that refer to it, in file order */
    ld::PeSymbol **order = nullptr;
    uint32_t norder = 0, cap = 0;
    for (uint32_t fi = 0; fi < pe_object_count; fi++) {
        ld::PeFile *f = pe_objects[fi];
        for (uint32_t k = 0; k < f->nsyms; k++) {
            ld::PeSymbol *s = f->syms[k];
            if (!s || s->kind != ld::PeSymUndefined || !s->used_in_regular)
                continue;
            bool listed = false, undef = false;
            for (uint32_t j = 0; j < nundef && !undef; j++)
                undef = undefs[j] == s;
            for (uint32_t j = 0; j < norder && !listed; j++)
                listed = order[j] == s;
            if (undef && !listed)
                PE_PUSH(order, norder, cap, s);
        }
    }
    for (uint32_t j = 0; j < norder; j++) {
        ld::PeSymbol *s = order[j];
        char *msg = pe_strdup("");
        size_t len = 0;
        uint32_t shown = 0, total = 0;
        for (uint32_t fi = 0; fi < pe_object_count; fi++) {
            ld::PeFile *f = pe_objects[fi];
            for (uint32_t k = 0; k < f->nsyms; k++)
                if (f->syms[k] == s)
                    pe_undefined_locations(f, k, &msg, &len, &shown, &total);
        }
        if (shown < total)
            pe_error("undefined symbol: %s%s\n>>> referenced %u more times",
                     s->name, msg, total - shown);
        else
            pe_error("undefined symbol: %s%s", s->name, msg);
    }
    free(order);
}

static void pe_resolve_remaining()
{
    ld::PeSymbol **undefs = nullptr;
    uint32_t nundef = 0, cap = 0;
    for (uint32_t i = 0; i < pe_global_count; i++) {
        ld::PeSymbol *s = pe_globals[i];
        if (s->kind != ld::PeSymUndefined || !s->used_in_regular)
            continue;
        if (s->weak_alias) {
            pe_resolve_weak(s);
            if (s->kind != ld::PeSymUndefined)
                continue;
        }
        if (s->name_len > 6 && !memcmp(s->name, "__imp_", 6)) {
            ld::PeSymbol *imp = pe_sym_find(s->name + 6);
            if (imp && imp->kind == ld::PeSymUndefined && imp->weak_alias)
                pe_resolve_weak(imp);
            if (imp && pe_sym_is_defined(imp)) {
                ld::PeChunk *c = pe_chunk_new(ld::PeChunkLocalImport);
                c->name = ".rdata";
                c->chars = ImageScnCntInitializedData | ImageScnMemRead;
                c->size = 8;
                c->align = 8;
                c->sym = imp;
                pe_sym_replace(s, ld::PeSymLocalImport, nullptr);
                s->chunk = c;
                PE_PUSH(pe_local_import_chunks, pe_local_import_count,
                        pe_local_import_capacity, c);
                continue;
            }
        }
        if (cfg.auto_import && pe_auto_import(s))
            continue;
        if (cfg.force_unresolved) {
            /* /FORCE:UNRESOLVED: a warning; the symbol is the image base */
            pe_warn("undefined symbol: %s [LNK4006 forced]", s->name);
            pe_sym_replace(s, ld::PeSymAbsolute, nullptr);
            s->value = cfg.image_base;
            continue;
        }
        PE_PUSH(undefs, nundef, cap, s);
    }
    pe_report_undefined(undefs, nundef);
    free(undefs);
    /* lld's LNK4217 warning, once per object that refers to such an __imp_ symbol */
    if (pe_local_import_count)
        for (uint32_t fi = 0; fi < pe_object_count; fi++) {
            ld::PeFile *f = pe_objects[fi];
            for (uint32_t k = 0; k < f->nsyms; k++) {
                ld::PeSymbol *s = f->syms[k];
                if (s && s->kind == ld::PeSymLocalImport && s->chunk &&
                    s->chunk->sym)
                    pe_warn("%s: locally defined symbol imported: %s (defined "
                            "in %s) [LNK4217]",
                            pe_file_name(f), s->chunk->sym->name,
                            pe_file_name(s->chunk->sym->file));
            }
        }
}

static bool pe_is_crtend(const char *path)
{
    const char *b = pe_basename(path);
    return !strcmp(b, "crtend.o") || !strcmp(b, "crtend.obj");
}

/* MinGW's auto-import: load __imp_X members for still undefined X (SymbolTable::loadMinGWSymbols) */
static void pe_load_mingw_symbols()
{
    uint32_t n = pe_global_count;
    for (uint32_t i = 0; i < n; i++) {
        ld::PeSymbol *s = pe_globals[i];
        if (s->kind != ld::PeSymUndefined || s->weak_alias)
            continue;
        if (s->name_len >= 6 && !memcmp(s->name, "__imp_", 6))
            continue;
        ld::PeSymbol *l = pe_sym_find(pe_format("__imp_%s", s->name));
        if (!l || l->pending_load || l->kind != ld::PeSymLazyArchive)
            continue;
        pe_log("Loading lazy %s from %s for automatic import", l->name,
               l->archive->path);
        pe_force_lazy(l);
    }
}

/* --gc-sections (lld markLive) */
static void pe_mark_live()
{
    ld::PeChunk **work = nullptr;
    uint32_t n = 0, cap = 0;
    for (uint32_t fi = 0; fi < pe_object_count; fi++) {
        ld::PeFile *f = pe_objects[fi];
        for (uint32_t ci = 0; ci < f->nchunks; ci++) {
            ld::PeChunk *c = f->chunks[ci];
            if (c->kind == ld::PeChunkSection && c->live && !c->is_dwarf)
                PE_PUSH(work, n, cap, c);
        }
    }
#define PE_ENQUEUE(c)                                                          \
    do {                                                                       \
        ld::PeChunk *pe_c_ = (c);                                              \
        if (pe_c_ && pe_c_->kind == ld::PeChunkSection && !pe_c_->live) {      \
            pe_c_->live = true;                                                \
            PE_PUSH(work, n, cap, pe_c_);                                      \
        }                                                                      \
    } while (0)
    for (uint32_t pass = 0;; pass++) {
        /* roots once, then the work list */
        if (pass == 0)
            for (uint32_t i = 0; i < pe_gc_root_count; i++) {
                ld::PeSymbol *b = pe_gc_roots[i];
                if (b->kind == ld::PeSymRegular)
                    PE_ENQUEUE(b->chunk);
                else if (b->kind == ld::PeSymImportData)
                    b->file->live = true;
                else if (b->kind == ld::PeSymImportThunk)
                    b->wrapped->file->live = b->wrapped->file->thunk_live =
                        true;
            }
        if (!n)
            break;
        ld::PeChunk *c = work[--n];
        for (uint32_t r = 0; r < c->nrelocs; r++) {
            uint32_t ix = pe_rd32(
                c->relocs + static_cast<size_t>(r) * CoffRelocationSize + 4);
            ld::PeSymbol *b = nullptr;
            if (ix < c->file->nsyms) {
                b = c->file->syms[ix];
            } else {
                b = nullptr;
            }
            if (!b)
                continue;
            if (b->kind == ld::PeSymRegular)
                PE_ENQUEUE(b->chunk);
            else if (b->kind == ld::PeSymImportData)
                b->file->live = true;
            else if (b->kind == ld::PeSymImportThunk)
                b->wrapped->file->live = b->wrapped->file->thunk_live = true;
            else if (b->kind == ld::PeSymLocalImport && b->chunk->sym &&
                     b->chunk->sym->kind == ld::PeSymRegular)
                PE_ENQUEUE(b->chunk->sym->chunk);
        }
        for (ld::PeChunk *a = c->assoc_first; a; a = a->assoc_next)
            PE_ENQUEUE(a);
    }
#undef PE_ENQUEUE
    free(work);
}

static void pe_auto_export();
static void pe_exports_fixup();

static bool pe_resolve_run()
{
    /* lld findFileIfNew: a file named twice is read once (the name compared case-insensitively) */
    for (uint32_t i = 0; i < pe_input_count; i++) {
        bool seen = false;
        for (uint32_t k = 0; k < i && !seen; k++)
            seen = pe_inputs[k].path && pe_inputs[i].path &&
                   !strcasecmp(pe_inputs[k].path, pe_inputs[i].path);
        if (!seen && pe_inputs[i].path)
            pe_queue_path(pe_inputs[i].path, pe_inputs[i].whole_archive,
                          pe_inputs[i].default_library);
    }
    pe_run();
    if (pe_error_count)
        return false;

    /* the entry point */
    if (cfg.entry) {
        if (!cfg.entry[0])
            cfg.no_entry = true;
        else
            pe_entry_sym = pe_driver_undefined(cfg.entry);
    } else if (cfg.dll) {
        pe_entry_sym = pe_driver_undefined("DllMainCRTStartup");
    } else {
        if (cfg.subsystem == ImageSubsystemUnknown)
            cfg.subsystem = ImageSubsystemWindowsCui;
        const char *e = nullptr;
        if (cfg.subsystem == ImageSubsystemWindowsGui) {
            e = "WinMainCRTStartup";
        } else {
            e = "mainCRTStartup";
        }
        pe_entry_sym = pe_driver_undefined(e);
        pe_log("Entry name inferred: %s", e);
    }
    if (cfg.subsystem == ImageSubsystemUnknown) {
        if (cfg.dll) {
            cfg.subsystem = ImageSubsystemWindowsGui;
        } else {
            cfg.subsystem = ImageSubsystemWindowsCui;
        }
    }
    for (uint32_t i = 0; i < cfg.nincludes; i++)
        pe_driver_undefined(cfg.includes[i]);

    /* the linker's symbols */
    pe_add_synthetic("__ImageBase", nullptr);
    /* lld provides a zero enclave configuration when no object defines one:
       https://reviews.llvm.org/D52053 (MSVC CRT load configuration). */
    static constexpr const char *const guards[] = {
        "__guard_fids_count",    "__guard_fids_table",
        "__guard_flags",         "__guard_iat_count",
        "__guard_iat_table",     "__guard_longjmp_count",
        "__guard_longjmp_table", "__guard_eh_cont_count",
        "__guard_eh_cont_table", "__enclave_config",
    };
    for (const auto *guard : guards)
        pe_add_absolute(guard, strlen(guard), 0, nullptr, nullptr);
    if (cfg.pseudo_relocs) {
        pe_add_absolute("__RUNTIME_PSEUDO_RELOC_LIST__", 29, 0, nullptr,
                        nullptr);
        pe_add_absolute("__RUNTIME_PSEUDO_RELOC_LIST_END__", 33, 0, nullptr,
                        nullptr);
    }
    pe_add_absolute("__CTOR_LIST__", 13, 0, nullptr, nullptr);
    pe_add_absolute("__DTOR_LIST__", 13, 0, nullptr, nullptr);
    if ((cfg.debug == 2 || cfg.build_id) && pe_sym_find("__buildid"))
        pe_driver_undefined("__buildid");
    pe_alternate_name_add("__image_base__", "__ImageBase");

    do {
        for (uint32_t i = 0; i < cfg.nexports; i++) {
            ld::PeExport *e = &cfg.exports[i];
            if (e->forward_to)
                continue;
            const char *name_2 = nullptr;
            if (e->symbol_name) {
                name_2 = e->symbol_name;
            } else {
                name_2 = e->name;
            }
            e->sym = pe_driver_undefined(name_2);
        }
        for (uint32_t i = 0; i < cfg.nalternate_names; i++) {
            ld::PeSymbol *s = pe_sym_find(cfg.alternate_names[i].from);
            if (s && s->kind == ld::PeSymUndefined && !s->weak_alias)
                s->weak_alias = pe_driver_undefined(cfg.alternate_names[i].to);
        }
        if (pe_sym_find("_load_config_used"))
            pe_driver_undefined("_load_config_used");
        for (uint32_t i = 0; i < cfg.noptional_includes; i++) {
            ld::PeSymbol *s = pe_sym_find(cfg.optional_includes[i]);
            if (s && s->kind == ld::PeSymLazyArchive)
                pe_driver_undefined(cfg.optional_includes[i]);
        }
    } while (pe_run() && !pe_error_count);
    if (pe_error_count)
        return false;

    if (cfg.auto_import) {
        pe_load_mingw_symbols();
        pe_run();
    }
    pe_auto_export();
    pe_run();
    if (pe_error_count)
        return false;

    pe_resolve_remaining();
    if (pe_error_count)
        return false;

    /* crtend.o last: its chunks terminate lists */
    for (uint32_t i = 0; i < pe_object_count; i++)
        if (pe_is_crtend(pe_objects[i]->path) && !pe_objects[i]->parent) {
            ld::PeFile *f = pe_objects[i];
            memmove(&pe_objects[i], &pe_objects[i + 1],
                    (pe_object_count - i - 1) * sizeof *pe_objects);
            pe_objects[pe_object_count - 1] = f;
            break;
        }

    if (cfg.nexports || cfg.dll)
        pe_exports_fixup();

    for (uint32_t i = 0; i < cfg.nalign_comm; i++) {
        ld::PeSymbol *s = pe_sym_find(cfg.align_comm[i].name);
        if (s && s->kind == ld::PeSymCommon && s->chunk) {
            uint32_t a = 1u << cfg.align_comm[i].align;
            common::keep_max(s->chunk->align, a);
        }
    }

    if (cfg.gc) {
        static constexpr const char *const personalities[] = {
            "__gxx_personality_v0", "__gcc_personality_v0",
            "rust_eh_personality"};
        for (const auto *personalitie : personalities) {
            ld::PeSymbol *d = pe_sym_find(personalitie);
            if (d && pe_sym_is_defined(d))
                pe_gc_root_add(d);
        }
        pe_mark_live();
    }
    return pe_error_count == 0;
}

} // namespace ld
