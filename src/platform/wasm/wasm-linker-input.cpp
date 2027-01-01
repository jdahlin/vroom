/*
 * vlink's WebAssembly linker: reading.  A relocatable object (the format of
 * tool-conventions' Linking.md, as LLVM's WasmObjectFile reads it) becomes
 * chunks, globals, tags, tables and symbols; its symbols are resolved against
 * the table one by one, in order, as wasm-ld's ObjFile::parse does, so an
 * archive member is taken in the middle of the object that names it.  Every
 * count and offset of an input is checked before it is used: a corrupt file
 * is an error.
 */
#include <algorithm>
#include <array>
#include "common/archive-reader.h"
#include "wasm-linker-internal.h"

namespace ld::wasmlink
{

namespace
{

const char *chars(const uint8_t *p)
{
    return static_cast<const char *>(static_cast<const void *>(p));
}

/* ---------------- a checked cursor ---------------- */

struct Reader {
    const uint8_t *p;
    const uint8_t *end;
    bool ok;
};

Reader reader_of(const uint8_t *p, size_t n)
{
    return {.p = p, .end = p + n, .ok = true};
}

size_t reader_left(const Reader &r)
{
    return static_cast<size_t>(r.end - r.p);
}

uint8_t read_u8(Reader *r)
{
    if (!r->ok || r->p >= r->end) {
        r->ok = false;
        return 0;
    }
    return *r->p++;
}

uint64_t read_uleb(Reader *r, unsigned bits)
{
    uint64_t value = 0;
    unsigned shift = 0;
    for (;;) {
        if (!r->ok || r->p >= r->end || shift >= bits + 6) {
            r->ok = false;
            return 0;
        }
        uint8_t byte = *r->p++;
        if (shift < 64)
            value |= static_cast<uint64_t>(byte & 0x7f) << shift;
        shift += 7;
        if (!(byte & 0x80))
            break;
    }
    if (bits < 64 && (value >> bits)) {
        r->ok = false;
        return 0;
    }
    return value;
}

uint32_t read_u32(Reader *r)
{
    return static_cast<uint32_t>(read_uleb(r, 32));
}

int64_t read_sleb(Reader *r)
{
    uint64_t value = 0;
    unsigned shift = 0;
    uint8_t byte = 0;
    for (;;) {
        if (!r->ok || r->p >= r->end || shift >= 70) {
            r->ok = false;
            return 0;
        }
        byte = *r->p++;
        if (shift < 64)
            value |= static_cast<uint64_t>(byte & 0x7f) << shift;
        shift += 7;
        if (!(byte & 0x80))
            break;
    }
    if (shift < 64 && (byte & 0x40))
        value |= ~uint64_t{0} << shift;
    return static_cast<int64_t>(value);
}

const uint8_t *read_bytes(Reader *r, size_t n)
{
    if (!r->ok || reader_left(*r) < n) {
        r->ok = false;
        return r->p;
    }
    const uint8_t *at = r->p;
    r->p += n;
    return at;
}

Text read_text(Reader *r)
{
    uint32_t n = read_u32(r);
    const uint8_t *p = read_bytes(r, n);
    if (!r->ok)
        return {.p = "", .n = 0};
    return {.p = chars(p), .n = n};
}

void read_limits(Reader *r, uint32_t *flags, uint64_t *minimum,
                 uint64_t *maximum)
{
    *flags = read_u32(r);
    *minimum = read_uleb(r, 64);
    *maximum = 0;
    if (*flags & wasm::limits_has_max)
        *maximum = read_uleb(r, 64);
}

/* an initializer expression: to its end */
void read_init_expression(Reader *r)
{
    for (unsigned n = 0; r->ok && n < 64; n++) {
        uint8_t op = read_u8(r);
        switch (op) {
        case wasm::op_end:
            return;
        case wasm::op_i32_const:
        case wasm::op_i64_const:
            read_sleb(r);
            break;
        case wasm::op_f32_const:
            read_bytes(r, 4);
            break;
        case wasm::op_f64_const:
            read_bytes(r, 8);
            break;
        case wasm::op_global_get:
        case wasm::op_ref_func:
            read_u32(r);
            break;
        case wasm::op_ref_null:
            read_u8(r);
            break;
        case 0x6a: /* the extended constants: i32 and i64 add, sub, mul */
        case 0x6b:
        case 0x6c:
        case 0x7c:
        case 0x7d:
        case 0x7e:
            break;
        default:
            r->ok = false;
            return;
        }
    }
    r->ok = false;
}

struct SectionRef {
    uint8_t id;
    Text name;              /* a custom section's */
    const uint8_t *payload; /* a custom section's: after its name */
    uint32_t size;
    uint32_t chunk; /* a custom section kept as a chunk */
};

/* what a file's parse needs from one step to the next */
struct Parse {
    Link *l{};
    uint32_t file{};
    bool failed{};
    common::vector<SectionRef> sections;
    common::vector<ObjectImport> function_imports;
    common::vector<ObjectImport> global_imports;
    common::vector<ObjectImport> tag_imports;
    common::vector<ObjectImport> table_imports;
    common::vector<uint32_t> function_types; /* of the defined ones */
    common::vector<uint32_t> symbol_kinds;   /* by symbol: wasm::SymbolKind */
    uint32_t code_section{};
    uint32_t data_section{};
};

File *file_of(Parse *p)
{
    return &p->l->files[p->file];
}

VFORMAT(2, 3) bool fail(Parse *p, const char *format, ...)
{
    if (p->failed)
        return false;
    p->failed = true;
    std::array<char, 512> text = {};
    va_list arguments{};
    va_start(arguments, format);
    vsnprintf(text.data(), text.size(), format, arguments);
    va_end(arguments);
    error(p->l, "%s: %s", file_name(p->l, p->file), text.data());
    return false;
}

void parse_release(Parse *p)
{
    p->sections.release();
    p->function_imports.release();
    p->global_imports.release();
    p->tag_imports.release();
    p->table_imports.release();
    p->function_types.release();
    p->symbol_kinds.release();
}

bool value_type_valid(uint8_t type)
{
    switch (type) {
    case wasm::type_i32:
    case wasm::type_i64:
    case wasm::type_f32:
    case wasm::type_f64:
    case wasm::type_v128:
    case wasm::type_funcref:
    case wasm::type_externref:
    case wasm::type_exnref:
        return true;
    default:
        return false;
    }
}

/* ---------------- sections ---------------- */

bool sections_read(Parse *p)
{
    File *f = file_of(p);
    if (f->size < 8 || memcmp(f->data, "\0asm", 4) != 0)
        return fail(p, "not a WebAssembly object");
    if (f->data[4] != 1 || f->data[5] || f->data[6] || f->data[7])
        return fail(p, "invalid version");
    Reader r = reader_of(f->data + 8, f->size - 8);
    while (r.p < r.end) {
        SectionRef s = {};
        s.id = read_u8(&r);
        uint32_t size = read_u32(&r);
        const uint8_t *payload = read_bytes(&r, size);
        if (!r.ok)
            return fail(p, "section too large");
        s.payload = payload;
        s.size = size;
        s.chunk = none;
        if (s.id == static_cast<uint8_t>(wasm::SectionId::Custom)) {
            Reader inner = reader_of(payload, size);
            s.name = read_text(&inner);
            if (!inner.ok)
                return fail(p, "invalid custom section name");
            s.payload = inner.p;
            s.size = static_cast<uint32_t>(reader_left(inner));
        } else if (s.id > static_cast<uint8_t>(wasm::SectionId::Tag)) {
            return fail(p, "invalid section type: %u", s.id);
        }
        p->sections.push_back(s);
    }
    return true;
}

bool types_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        if (read_u8(&r) != wasm::type_func)
            return fail(p, "bad form in the type section");
        uint32_t np = read_u32(&r);
        const uint8_t *parameters = read_bytes(&r, np);
        uint32_t nr = read_u32(&r);
        const uint8_t *results = read_bytes(&r, nr);
        if (!r.ok)
            break;
        for (uint32_t k = 0; k < np; k++)
            if (!value_type_valid(parameters[k]))
                return fail(p, "invalid value type in the type section");
        for (uint32_t k = 0; k < nr; k++)
            if (!value_type_valid(results[k]))
                return fail(p, "invalid value type in the type section");
        uint32_t signature = signature_intern(l, parameters, np, results, nr);
        file_of(p)->types.push_back(signature);
    }
    if (!r.ok)
        return fail(p, "malformed type section");
    return true;
}

bool imports_read(Parse *p, const SectionRef &s)
{
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        ObjectImport import = {};
        import.module = read_text(&r);
        import.field = read_text(&r);
        uint8_t kind = read_u8(&r);
        switch (kind) {
        case wasm::external_function: {
            uint32_t type = read_u32(&r);
            if (!r.ok || type >= file_of(p)->types.size())
                return fail(p, "invalid function type");
            import.signature = file_of(p)->types[type];
            p->function_imports.push_back(import);
            break;
        }
        case wasm::external_table:
            import.value_type = read_u8(&r);
            read_limits(&r, &import.limit_flags, &import.minimum,
                        &import.maximum);
            p->table_imports.push_back(import);
            break;
        case wasm::external_memory: {
            uint32_t flags = 0;
            uint64_t minimum = 0;
            uint64_t maximum = 0;
            read_limits(&r, &flags, &minimum, &maximum);
            if (!r.ok)
                break;
            /* (fatal in wasm-ld: nothing is reported after it) */
            const bool is_64 = (flags & wasm::limits_is_64) != 0;
            if (is_64 && !p->l->options.has_width) {
                fail(p, "must specify -mwasm64 to process wasm64 "
                        "object files");
                p->l->fatal = true;
                return false;
            }
            if (is_64 != p->l->options.is_64) {
                fail(p, "wasm32 object file can't be linked in "
                        "wasm64 mode");
                p->l->fatal = true;
                return false;
            }
            break;
        }
        case wasm::external_global:
            import.value_type = read_u8(&r);
            import.is_mutable = read_u8(&r) != 0;
            p->global_imports.push_back(import);
            break;
        case wasm::external_tag: {
            read_u8(&r); /* the attribute */
            uint32_t type = read_u32(&r);
            if (!r.ok || type >= file_of(p)->types.size())
                return fail(p, "invalid tag type");
            import.signature = file_of(p)->types[type];
            p->tag_imports.push_back(import);
            break;
        }
        default:
            return fail(p, "unexpected import kind");
        }
    }
    if (!r.ok)
        return fail(p, "malformed import section");
    return true;
}

bool functions_read(Parse *p, const SectionRef &s)
{
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        uint32_t type = read_u32(&r);
        if (!r.ok || type >= file_of(p)->types.size())
            return fail(p, "invalid function type");
        p->function_types.push_back(type);
    }
    if (!r.ok)
        return fail(p, "malformed function section");
    return true;
}

bool tables_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        Table table = {};
        table.file = p->file;
        table.name = {.p = "", .n = 0};
        table.element_type = read_u8(&r);
        read_limits(&r, &table.limit_flags, &table.minimum, &table.maximum);
        table.live = !l->options.gc_sections;
        table.number = none;
        if (!r.ok)
            break;
        l->tables.push_back(table);
        file_of(p)->tables.push_back(l->tables.size() - 1);
    }
    if (!r.ok)
        return fail(p, "malformed table section");
    return true;
}

bool tags_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        read_u8(&r);
        uint32_t type = read_u32(&r);
        if (!r.ok || type >= file_of(p)->types.size())
            return fail(p, "invalid tag type");
        Tag tag = {};
        tag.file = p->file;
        tag.name = {.p = "", .n = 0};
        tag.signature = file_of(p)->types[type];
        tag.live = !l->options.gc_sections;
        tag.index = none;
        l->tags.push_back(tag);
        file_of(p)->tags.push_back(l->tags.size() - 1);
    }
    if (!r.ok)
        return fail(p, "malformed tag section");
    return true;
}

bool globals_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        Global global = {};
        global.file = p->file;
        global.name = {.p = "", .n = 0};
        global.type = read_u8(&r);
        global.is_mutable = read_u8(&r) != 0;
        global.init = r.p;
        read_init_expression(&r);
        if (!r.ok)
            break;
        global.init_size = static_cast<uint32_t>(r.p - global.init);
        global.live = !l->options.gc_sections;
        global.index = none;
        l->globals.push_back(global);
        file_of(p)->globals.push_back(l->globals.size() - 1);
    }
    if (!r.ok)
        return fail(p, "malformed global section");
    return true;
}

Chunk chunk_new(Parse *p, ChunkKind kind)
{
    Chunk c = {};
    c.kind = kind;
    c.file = p->file;
    c.name = {.p = "", .n = 0};
    c.debug_name = {.p = "", .n = 0};
    c.comdat = none;
    c.live = !p->l->options.gc_sections;
    c.signature = none;
    c.index = none;
    c.table_index = none;
    c.parent = none;
    c.output = none;
    c.section_index = none;
    return c;
}

bool code_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    if (!r.ok || count != p->function_types.size())
        return fail(p, "invalid function count");
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *start = r.p;
        uint32_t size = read_u32(&r);
        const uint8_t *body = read_bytes(&r, size);
        if (!r.ok)
            return fail(p, "function body too large");
        Chunk c = chunk_new(p, ChunkKind::Function);
        c.data = start;
        c.size = static_cast<uint32_t>(r.p - start);
        c.input_offset = static_cast<uint32_t>(start - s.payload);
        c.code_offset = static_cast<uint32_t>(body - start);
        c.signature = file_of(p)->types[p->function_types[i]];
        uint32_t chunk = chunk_add(l, c);
        file_of(p)->functions.push_back(chunk);
    }
    if (r.p != r.end)
        return fail(p, "code section ended prematurely");
    return true;
}

bool data_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        uint32_t flags = read_u32(&r);
        if (flags & wasm::data_has_memory_index)
            read_u32(&r);
        if (!(flags & wasm::data_passive))
            read_init_expression(&r);
        uint32_t size = read_u32(&r);
        const uint8_t *content = read_bytes(&r, size);
        if (!r.ok)
            break;
        Chunk c = chunk_new(p, ChunkKind::Segment);
        c.data = content;
        c.size = size;
        c.input_offset = static_cast<uint32_t>(content - s.payload);
        uint32_t chunk = chunk_add(l, c);
        file_of(p)->segments.push_back(chunk);
    }
    if (!r.ok)
        return fail(p, "malformed data section");
    return true;
}

bool exports_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        Text name = read_text(&r);
        uint8_t kind = read_u8(&r);
        uint32_t index = read_u32(&r);
        if (!r.ok)
            break;
        if (kind != wasm::external_function)
            continue;
        uint32_t imports = p->function_imports.size();
        if (index < imports || index - imports >= file_of(p)->functions.size())
            return fail(p, "invalid function export");
        Chunk *c = &l->chunks[file_of(p)->functions[index - imports]];
        c->export_name = name;
        c->has_export_name = true;
    }
    if (!r.ok)
        return fail(p, "malformed export section");
    return true;
}

bool producers_read(Parse *p, const SectionRef &s)
{
    Reader r = reader_of(s.payload, s.size);
    uint32_t fields = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < fields; i++) {
        Text field = read_text(&r);
        uint32_t values = read_u32(&r);
        for (uint32_t k = 0; r.ok && k < values; k++) {
            NamePair pair = {};
            pair.name = read_text(&r);
            pair.value = read_text(&r);
            if (!r.ok)
                break;
            if (text_is(field, "language"))
                file_of(p)->languages.push_back(pair);
            else if (text_is(field, "processed-by"))
                file_of(p)->tools.push_back(pair);
            else if (text_is(field, "sdk"))
                file_of(p)->sdks.push_back(pair);
            else
                return fail(p, "producers section field is not named one of "
                               "language, processed-by, or sdk");
        }
    }
    if (!r.ok)
        return fail(p, "malformed producers section");
    return true;
}

bool features_read(Parse *p, const SectionRef &s)
{
    Reader r = reader_of(s.payload, s.size);
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        Feature feature = {};
        feature.prefix = read_u8(&r);
        feature.name = read_text(&r);
        if (!r.ok)
            break;
        if (feature.prefix != '+' && feature.prefix != '-')
            return fail(p, "unknown feature policy prefix");
        file_of(p)->features.push_back(feature);
    }
    if (!r.ok)
        return fail(p, "malformed target features section");
    return true;
}

/* ---------------- the linking section ---------------- */

bool segment_info_read(Parse *p, Reader r)
{
    Link *l = p->l;
    uint32_t count = read_u32(&r);
    if (!r.ok || count != file_of(p)->segments.size())
        return fail(p, "too many segment names");
    for (uint32_t i = 0; i < count; i++) {
        Text name = read_text(&r);
        uint32_t alignment = read_u32(&r);
        uint32_t flags = read_u32(&r);
        if (!r.ok)
            return fail(p, "malformed segment info");
        if (alignment > 31)
            return fail(p, "invalid segment alignment");
        Chunk *c = &l->chunks[file_of(p)->segments[i]];
        c->name = name;
        c->alignment = alignment;
        c->flags = flags;
        /* (objects older than the flag named their TLS segments) */
        if (text_starts_with(name, ".tdata") || text_starts_with(name, ".tbss"))
            c->flags |= wasm::segment_tls;
    }
    return true;
}

bool init_functions_read(Parse *p, Reader r)
{
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        InitFunction f = {};
        f.priority = read_u32(&r);
        f.symbol = read_u32(&r);
        if (!r.ok)
            break;
        file_of(p)->init_functions.push_back(f);
    }
    if (!r.ok)
        return fail(p, "malformed init functions");
    return true;
}

bool comdats_read(Parse *p, Reader r)
{
    Link *l = p->l;
    uint32_t count = read_u32(&r);
    for (uint32_t i = 0; r.ok && i < count; i++) {
        Text name = read_text(&r);
        uint32_t flags = read_u32(&r);
        uint32_t entries = read_u32(&r);
        if (!r.ok)
            break;
        if (flags)
            return fail(p, "unsupported COMDAT flags");
        /* the first file that has the group keeps it */
        bool kept =
            l->comdat_index
                .try_emplace(common::string_key(name.p, name.n), p->file)
                .second;
        file_of(p)->comdats.push_back({.name = name, .kept = kept});
        for (uint32_t k = 0; r.ok && k < entries; k++) {
            uint32_t kind = read_u32(&r);
            uint32_t index = read_u32(&r);
            if (!r.ok)
                break;
            uint32_t chunk = none;
            switch (kind) {
            case wasm::comdat_data:
                if (index >= file_of(p)->segments.size())
                    return fail(p, "COMDAT data index out of range");
                chunk = file_of(p)->segments[index];
                break;
            case wasm::comdat_function: {
                uint32_t imports = p->function_imports.size();
                if (index < imports ||
                    index - imports >= file_of(p)->functions.size())
                    return fail(p, "COMDAT function index out of range");
                chunk = file_of(p)->functions[index - imports];
                break;
            }
            case wasm::comdat_section:
                if (index >= p->sections.size() ||
                    p->sections[index].chunk == none)
                    return fail(p, "COMDAT section index out of range");
                chunk = p->sections[index].chunk;
                break;
            default:
                return fail(p, "invalid COMDAT entry type");
            }
            if (l->chunks[chunk].comdat != none)
                return fail(p, "bad/duplicate COMDAT index");
            l->chunks[chunk].comdat = i;
            l->chunks[chunk].discarded = !kept;
        }
    }
    if (!r.ok)
        return fail(p, "malformed COMDAT info");
    return true;
}

} // namespace

/* ---------------- the symbol table ---------------- */

bool symbol_is_defined(const Symbol &s)
{
    return s.state == Definition::Defined;
}

bool symbol_is_shared(const Symbol &s)
{
    return s.state == Definition::Shared;
}

bool symbol_is_undefined(const Symbol &s)
{
    return s.state == Definition::Undefined;
}

bool symbol_is_weak(const Symbol &s)
{
    return (s.flags & wasm::symbol_binding_mask) == wasm::symbol_weak;
}

bool symbol_is_hidden(const Symbol &s)
{
    return (s.flags & wasm::symbol_visibility_mask) == wasm::symbol_hidden;
}

bool symbol_is_live(Link *l, const Symbol &s)
{
    if (symbol_is_defined(s) && s.element != none) {
        switch (s.kind) {
        case wasm::SymbolKind::Global:
            return l->globals[s.element].live;
        case wasm::SymbolKind::Tag:
            return l->tags[s.element].live;
        case wasm::SymbolKind::Table:
            return l->tables[s.element].live;
        default:
            break;
        }
    }
    if (symbol_is_defined(s) && s.chunk != none)
        return l->chunks[s.chunk].live;
    return s.referenced;
}

void symbol_mark_live(Link *l, uint32_t symbol)
{
    Symbol *s = &l->symbols[symbol];
    s->referenced = true;
    if (!symbol_is_defined(*s))
        return;
    if (s->file != none)
        l->files[s->file].live = true;
    if (s->element != none) {
        switch (s->kind) {
        case wasm::SymbolKind::Global:
            l->globals[s->element].live = true;
            break;
        case wasm::SymbolKind::Tag:
            l->tags[s->element].live = true;
            break;
        case wasm::SymbolKind::Table:
            l->tables[s->element].live = true;
            break;
        default:
            break;
        }
    }
    if (s->chunk == none)
        return;
    Chunk *c = &l->chunks[s->chunk];
    /* a section of strings is live string by string */
    if (s->kind == wasm::SymbolKind::Data && c->merge) {
        for (uint32_t i = 0; i < c->piece_count; i++) {
            Piece *piece = &l->pieces[c->pieces + i];
            if (s->value >= piece->input_offset &&
                s->value < uint64_t{piece->input_offset} + piece->size)
                piece->live = true;
        }
    }
    c->live = true;
}

uint32_t signature_intern(Link *l, const uint8_t *parameters, uint32_t np,
                          const uint8_t *results, uint32_t nr)
{
    for (uint32_t i = 0; i < l->signatures.size(); i++) {
        const Signature &s = l->signatures[i];
        if (s.parameters != np || s.results != nr)
            continue;
        const uint8_t *types = l->signature_types.data() + s.at;
        if ((!np || !memcmp(types, parameters, np)) &&
            (!nr || !memcmp(types + np, results, nr)))
            return i;
    }
    Signature s = {
        .at = l->signature_types.size(), .parameters = np, .results = nr};
    for (uint32_t i = 0; i < np; i++)
        l->signature_types.push_back(parameters[i]);
    for (uint32_t i = 0; i < nr; i++)
        l->signature_types.push_back(results[i]);
    l->signatures.push_back(s);
    return l->signatures.size() - 1;
}

static const char *value_type_name(uint8_t type)
{
    switch (type) {
    case wasm::type_i32:
        return "i32";
    case wasm::type_i64:
        return "i64";
    case wasm::type_f32:
        return "f32";
    case wasm::type_f64:
        return "f64";
    case wasm::type_v128:
        return "v128";
    case wasm::type_funcref:
        return "funcref";
    case wasm::type_externref:
        return "externref";
    case wasm::type_exnref:
        return "exnref";
    default:
        return "<unknown>";
    }
}

Text signature_display(Link *l, uint32_t signature)
{
    if (signature == none)
        return text_of("<unknown>");
    const Signature &s = l->signatures[signature];
    common::Buffer text = {};
    common::buffer_append(&text, "(", 1);
    for (uint32_t i = 0; i < s.parameters; i++) {
        if (i)
            common::buffer_append(&text, ", ", 2);
        const char *name = value_type_name(l->signature_types[s.at + i]);
        common::buffer_append(&text, name, strlen(name));
    }
    common::buffer_append(&text, ") -> ", 5);
    if (!s.results)
        common::buffer_append(&text, "void", 4);
    for (uint32_t i = 0; i < s.results; i++) {
        if (i)
            common::buffer_append(&text, ", ", 2);
        const char *name =
            value_type_name(l->signature_types[s.at + s.parameters + i]);
        common::buffer_append(&text, name, strlen(name));
    }
    Text result = text_copy(l, text.p, text.n);
    common::buffer_release(&text);
    return result;
}

uint32_t symbol_find(Link *l, Text name)
{
    auto found = l->symbol_index.find(common::string_key(name.p, name.n));
    if (found == l->symbol_index.end())
        return none;
    return found->second;
}

Symbol symbol_blank(Text name)
{
    Symbol s = {};
    s.name = name;
    s.kind = wasm::SymbolKind::None;
    s.state = Definition::Undefined;
    s.file = none;
    s.chunk = none;
    s.element = none;
    s.signature = none;
    s.stub = none;
    s.index = none;
    s.table_index = none;
    s.got_index = none;
    s.lazy_file = none;
    return s;
}

uint32_t symbol_insert(Link *l, Text name, bool *inserted)
{
    uint32_t found = symbol_find(l, name);
    *inserted = found == none;
    if (found != none)
        return found;
    Symbol s = symbol_blank(name);
    s.referenced = !l->options.gc_sections;
    l->symbols.push_back(s);
    uint32_t id = l->symbols.size() - 1;
    l->symbol_index.try_emplace(common::string_key(name.p, name.n), id);
    l->symbol_order.push_back(id);
    return id;
}

uint32_t symbol_add_local(Link *l, const Symbol &symbol)
{
    l->symbols.push_back(symbol);
    return l->symbols.size() - 1;
}

uint32_t chunk_add(Link *l, const Chunk &chunk)
{
    l->chunks.push_back(chunk);
    return l->chunks.size() - 1;
}

/* `symbol` becomes what `to` says; what the table knows of its use stays
   (wasm-ld's replaceSymbol) */
static void symbol_replace(Link *l, uint32_t symbol, const Symbol &to)
{
    Symbol *s = &l->symbols[symbol];
    Symbol next = to;
    next.name = s->name;
    next.used_in_object = s->used_in_object;
    next.force_export = s->force_export;
    next.referenced = s->referenced;
    next.local = false;
    *s = next;
}

static const char *kind_name(wasm::SymbolKind kind)
{
    switch (kind) {
    case wasm::SymbolKind::Function:
        return "WASM_SYMBOL_TYPE_FUNCTION";
    case wasm::SymbolKind::Data:
        return "WASM_SYMBOL_TYPE_DATA";
    case wasm::SymbolKind::Global:
        return "WASM_SYMBOL_TYPE_GLOBAL";
    case wasm::SymbolKind::Section:
        return "WASM_SYMBOL_TYPE_SECTION";
    case wasm::SymbolKind::Tag:
        return "WASM_SYMBOL_TYPE_TAG";
    case wasm::SymbolKind::Table:
        return "WASM_SYMBOL_TYPE_TABLE";
    case wasm::SymbolKind::None:
        break;
    }
    return "<unknown>";
}

/* false, with an error, when the table's symbol is of another kind or type */
static bool symbol_type_check(Link *l, uint32_t symbol, const Symbol &next)
{
    const Symbol &s = l->symbols[symbol];
    if (s.state == Definition::Lazy || s.kind == wasm::SymbolKind::None)
        return true;
    Text name = symbol_display(l, s.name);
    if (s.kind != next.kind) {
        error(l,
              "symbol type mismatch: %.*s\n>>> defined as %s in %s\n>>> "
              "defined as %s in %s",
              text_length(name), name.p, kind_name(s.kind),
              file_name(l, s.file), kind_name(next.kind),
              file_name(l, next.file));
        return false;
    }
    if (s.kind == wasm::SymbolKind::Global) {
        uint8_t type = s.value_type;
        bool is_mutable = s.is_mutable;
        if (symbol_is_defined(s) && s.element != none) {
            type = l->globals[s.element].type;
            is_mutable = l->globals[s.element].is_mutable;
        }
        if (type != next.value_type || is_mutable != next.is_mutable) {
            error(l,
                  "Global type mismatch: %.*s\n>>> defined as %s in %s\n>>> "
                  "defined as %s in %s",
                  text_length(name), name.p, value_type_name(type),
                  file_name(l, s.file), value_type_name(next.value_type),
                  file_name(l, next.file));
            return false;
        }
    }
    if (s.kind == wasm::SymbolKind::Tag && s.signature != none &&
        next.signature != none && s.signature != next.signature) {
        Text was = signature_display(l, s.signature);
        Text is = signature_display(l, next.signature);
        error(l,
              "Tag signature mismatch: %.*s\n>>> defined as %.*s in %s\n>>> "
              "defined as %.*s in %s",
              text_length(name), name.p, text_length(was), was.p,
              file_name(l, s.file), text_length(is), is.p,
              file_name(l, next.file));
        return false;
    }
    /* (two types of a function: function_variants_resolve) */
    return true;
}

void symbol_extract(Link *l, uint32_t symbol)
{
    uint32_t file = l->symbols[symbol].lazy_file;
    if (file == none || !l->files[file].lazy)
        return;
    object_parse(l, file);
}

static void import_attributes_merge(Link *l, uint32_t symbol,
                                    const Symbol &next)
{
    Symbol *s = &l->symbols[symbol];
    Text name = symbol_display(l, s->name);
    s = &l->symbols[symbol];
    if (next.has_import_name) {
        if (!s->has_import_name) {
            s->import_name = next.import_name;
            s->has_import_name = true;
        }
        if (!text_equal(s->import_name, next.import_name))
            error(l,
                  "import name mismatch for symbol: %.*s\n>>> defined as "
                  "%.*s in %s\n>>> defined as %.*s in %s",
                  text_length(name), name.p, text_length(s->import_name),
                  s->import_name.p, file_name(l, s->file),
                  text_length(next.import_name), next.import_name.p,
                  file_name(l, next.file));
    }
    if (next.has_import_module) {
        if (!s->has_import_module) {
            s->import_module = next.import_module;
            s->has_import_module = true;
        }
        if (!text_equal(s->import_module, next.import_module))
            error(l,
                  "import module mismatch for symbol: %.*s\n>>> defined as "
                  "%.*s in %s\n>>> defined as %.*s in %s",
                  text_length(name), name.p, text_length(s->import_module),
                  s->import_module.p, file_name(l, s->file),
                  text_length(next.import_module), next.import_module.p,
                  file_name(l, next.file));
    }
    if (symbol_is_weak(*s) && !symbol_is_weak(next))
        s->flags = (s->flags & ~wasm::symbol_binding_mask) |
                   (next.flags & wasm::symbol_binding_mask);
}

/* a name of the table is used by an object without being defined there */
static uint32_t symbol_add_undefined(Link *l, const Symbol &next)
{
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, next.name, &inserted);
    l->symbols[symbol].used_in_object = true;
    if (inserted) {
        symbol_replace(l, symbol, next);
        return symbol;
    }
    if (l->symbols[symbol].state == Definition::Lazy) {
        if (symbol_is_weak(next)) {
            /* a weak reference takes no archive member */
            Symbol *s = &l->symbols[symbol];
            s->flags |= wasm::symbol_weak;
            s->kind = next.kind;
            s->signature = next.signature;
            s->value_type = next.value_type;
            s->is_mutable = next.is_mutable;
        } else {
            symbol_extract(l, symbol);
        }
        return symbol;
    }
    if (!symbol_type_check(l, symbol, next))
        return symbol;
    Symbol *s = &l->symbols[symbol];
    if (s->signature == none)
        s->signature = next.signature;
    if (symbol_is_undefined(*s)) {
        bool weak = symbol_is_weak(*s);
        import_attributes_merge(l, symbol, next);
        s = &l->symbols[symbol];
        if (weak)
            s->flags = next.flags;
    }
    return symbol;
}

static uint32_t symbol_add_defined(Link *l, const Symbol &next)
{
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, next.name, &inserted);
    l->symbols[symbol].used_in_object = true;
    if (inserted || l->symbols[symbol].state == Definition::Lazy) {
        uint32_t signature = l->symbols[symbol].signature;
        symbol_replace(l, symbol, next);
        if (l->symbols[symbol].signature == none)
            l->symbols[symbol].signature = signature;
        return symbol;
    }
    if (!symbol_type_check(l, symbol, next))
        return symbol;
    const Symbol &s = l->symbols[symbol];
    bool replace = false;
    if (symbol_is_shared(s)) {
        replace = !symbol_is_weak(next);
    } else if (!symbol_is_defined(s) ||
               (symbol_is_weak(s) && !symbol_is_weak(next))) {
        replace = true;
    } else if (!symbol_is_weak(next)) {
        Text name = symbol_display(l, s.name);
        const Symbol &now = l->symbols[symbol];
        error(l, "duplicate symbol: %.*s\n>>> defined in %s\n>>> defined in %s",
              text_length(name), name.p, file_name(l, now.file),
              file_name(l, next.file));
        replace = true;
    }
    if (replace)
        symbol_replace(l, symbol, next);
    return symbol;
}

/* a definition of another module: it stands behind every one of this link */
static void symbol_add_shared(Link *l, const Symbol &next)
{
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, next.name, &inserted);
    const Symbol &s = l->symbols[symbol];
    if (!inserted && s.state != Definition::Lazy) {
        /* (a type that differs: function_variants_resolve) */
        if (!symbol_type_check(l, symbol, next) || symbol_is_defined(s))
            return;
        if (symbol_is_shared(s) && s.kind == wasm::SymbolKind::Function)
            return;
    }
    symbol_replace(l, symbol, next);
}

static void symbol_add_lazy(Link *l, Text name, uint32_t file)
{
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, name, &inserted);
    Symbol *s = &l->symbols[symbol];
    if (inserted) {
        s->state = Definition::Lazy;
        s->lazy_file = file;
        s->file = file;
        return;
    }
    if (!symbol_is_undefined(*s))
        return;
    if (symbol_is_weak(*s)) {
        /* still not a reason to take the member; the kind and signature
           the reference had are kept */
        s->state = Definition::Lazy;
        s->lazy_file = file;
        return;
    }
    s->lazy_file = file;
    symbol_extract(l, symbol);
}

namespace
{

struct RawSymbol {
    wasm::SymbolKind kind;
    uint32_t flags;
    Text name;
    uint32_t index;  /* the element, or a data symbol's segment */
    uint64_t offset; /* data */
    uint64_t size;
    bool defined;
};

/* one entry of the symbol table, checked against the file's index spaces */
bool raw_symbol_read(Parse *p, Reader *r, RawSymbol *raw)
{
    File *f = file_of(p);
    uint8_t kind = read_u8(r);
    raw->flags = read_u32(r);
    raw->defined = !(raw->flags & wasm::symbol_undefined);
    raw->name = {.p = "", .n = 0};
    raw->index = 0;
    raw->offset = 0;
    raw->size = 0;
    if (!r->ok)
        return fail(p, "malformed symbol table");
    bool explicit_name = (raw->flags & wasm::symbol_explicit_name) != 0;
    switch (kind) {
    case static_cast<uint8_t>(wasm::SymbolKind::Function):
    case static_cast<uint8_t>(wasm::SymbolKind::Global):
    case static_cast<uint8_t>(wasm::SymbolKind::Tag):
    case static_cast<uint8_t>(wasm::SymbolKind::Table): {
        raw->kind = static_cast<wasm::SymbolKind>(kind);
        raw->index = read_u32(r);
        uint32_t defined = 0;
        const common::vector<ObjectImport> *imported = nullptr;
        if (raw->kind == wasm::SymbolKind::Function) {
            imported = &p->function_imports;
            defined = f->functions.size();
        } else if (raw->kind == wasm::SymbolKind::Global) {
            imported = &p->global_imports;
            defined = f->globals.size();
        } else if (raw->kind == wasm::SymbolKind::Tag) {
            imported = &p->tag_imports;
            defined = f->tags.size();
        } else {
            imported = &p->table_imports;
            defined = f->tables.size();
        }
        uint32_t imports = imported->size();
        if (!r->ok)
            break;
        if (raw->defined) {
            if (raw->index < imports || raw->index - imports >= defined)
                return fail(p, "invalid %s symbol index", kind_name(raw->kind));
            raw->name = read_text(r);
        } else {
            if (raw->index >= imports)
                return fail(p, "invalid %s symbol index", kind_name(raw->kind));
            if (explicit_name)
                raw->name = read_text(r);
            else
                raw->name = (*imported)[raw->index].field;
        }
        break;
    }
    case static_cast<uint8_t>(wasm::SymbolKind::Data):
        raw->kind = wasm::SymbolKind::Data;
        raw->name = read_text(r);
        if (raw->defined) {
            raw->index = read_u32(r);
            raw->offset = read_uleb(r, 64);
            raw->size = read_uleb(r, 64);
            if (!r->ok)
                break;
            if (!(raw->flags & wasm::symbol_absolute)) {
                if (raw->index >= f->segments.size())
                    return fail(p, "invalid data segment index: %u",
                                raw->index);
                if (raw->offset > p->l->chunks[f->segments[raw->index]].size)
                    return fail(p, "invalid data symbol offset");
            }
        }
        break;
    case static_cast<uint8_t>(wasm::SymbolKind::Section):
        raw->kind = wasm::SymbolKind::Section;
        if ((raw->flags & wasm::symbol_binding_mask) != wasm::symbol_local)
            return fail(p, "section symbols must have local binding");
        raw->index = read_u32(r);
        if (!r->ok)
            break;
        if (raw->index >= p->sections.size() ||
            p->sections[raw->index].chunk == none)
            return fail(p, "invalid section symbol index");
        raw->defined = true;
        break;
    default:
        return fail(p, "invalid symbol type: %u", kind);
    }
    if (!r->ok)
        return fail(p, "malformed symbol table");
    return true;
}

void import_take(Symbol *s, const ObjectImport &import, uint32_t flags)
{
    s->import_module = import.module;
    s->has_import_module = true;
    if (flags & wasm::symbol_explicit_name) {
        s->import_name = import.field;
        s->has_import_name = true;
    }
}

Symbol symbol_from_raw(Parse *p, const RawSymbol &raw)
{
    Link *l = p->l;
    File *f = file_of(p);
    Symbol s = symbol_blank(raw.name);
    s.kind = raw.kind;
    s.flags = raw.flags;
    s.file = p->file;
    s.used_in_object = true;
    s.referenced = !l->options.gc_sections;
    s.local = (raw.flags & wasm::symbol_binding_mask) == wasm::symbol_local;
    switch (raw.kind) {
    case wasm::SymbolKind::Function:
        if (raw.defined) {
            s.chunk = f->functions[raw.index - p->function_imports.size()];
            s.signature = l->chunks[s.chunk].signature;
        } else {
            s.signature = p->function_imports[raw.index].signature;
            import_take(&s, p->function_imports[raw.index], raw.flags);
        }
        break;
    case wasm::SymbolKind::Data:
        if (raw.defined) {
            if (!(raw.flags & wasm::symbol_absolute)) {
                s.chunk = f->segments[raw.index];
                if (l->chunks[s.chunk].flags & wasm::segment_tls)
                    s.flags |= wasm::symbol_tls;
            }
            s.value = raw.offset;
            s.size = raw.size;
        }
        break;
    case wasm::SymbolKind::Global:
        if (raw.defined) {
            s.element = f->globals[raw.index - p->global_imports.size()];
            s.value_type = l->globals[s.element].type;
            s.is_mutable = l->globals[s.element].is_mutable;
        } else {
            s.value_type = p->global_imports[raw.index].value_type;
            s.is_mutable = p->global_imports[raw.index].is_mutable;
            import_take(&s, p->global_imports[raw.index], raw.flags);
        }
        break;
    case wasm::SymbolKind::Tag:
        if (raw.defined) {
            s.element = f->tags[raw.index - p->tag_imports.size()];
            s.signature = l->tags[s.element].signature;
        } else {
            s.signature = p->tag_imports[raw.index].signature;
            import_take(&s, p->tag_imports[raw.index], raw.flags);
        }
        break;
    case wasm::SymbolKind::Table:
        if (raw.defined) {
            s.element = f->tables[raw.index - p->table_imports.size()];
            s.value_type = l->tables[s.element].element_type;
        } else {
            s.value_type = p->table_imports[raw.index].value_type;
            import_take(&s, p->table_imports[raw.index], raw.flags);
        }
        break;
    case wasm::SymbolKind::Section:
        s.chunk = p->sections[raw.index].chunk;
        break;
    case wasm::SymbolKind::None:
        break;
    }
    return s;
}

/* the element a defined symbol names takes the symbol's name */
void element_name(Parse *p, const RawSymbol &raw, const Symbol &s)
{
    Link *l = p->l;
    if (!raw.defined)
        return;
    if (raw.kind == wasm::SymbolKind::Function && !l->chunks[s.chunk].name.n)
        l->chunks[s.chunk].name = raw.name;
    if (raw.kind == wasm::SymbolKind::Global && !l->globals[s.element].name.n)
        l->globals[s.element].name = raw.name;
    if (raw.kind == wasm::SymbolKind::Tag && !l->tags[s.element].name.n)
        l->tags[s.element].name = raw.name;
    if (raw.kind == wasm::SymbolKind::Table && !l->tables[s.element].name.n)
        l->tables[s.element].name = raw.name;
}

/* wasm-ld's ObjFile::parse over the symbols: each resolved in turn */
bool symbols_read(Parse *p, Reader r)
{
    Link *l = p->l;
    uint32_t count = read_u32(&r);
    if (!r.ok || count > reader_left(r))
        return fail(p, "malformed symbol table");
    for (uint32_t i = 0; i < count; i++) {
        RawSymbol raw = {};
        if (!raw_symbol_read(p, &r, &raw))
            return false;
        Symbol s = symbol_from_raw(p, raw);
        element_name(p, raw, s);
        if (raw.kind == wasm::SymbolKind::Table)
            file_of(p)->table_symbols++;
        p->symbol_kinds.push_back(static_cast<uint32_t>(raw.kind));
        uint32_t id = none;
        bool discarded =
            raw.defined && s.chunk != none && l->chunks[s.chunk].discarded;
        if (raw.defined && (s.local || raw.kind == wasm::SymbolKind::Section)) {
            s.state = Definition::Defined;
            id = symbol_add_local(l, s);
        } else if (raw.defined && !discarded) {
            s.state = Definition::Defined;
            id = symbol_add_defined(l, s);
        } else {
            /* undefined, or defined in a group another file gave */
            s.state = Definition::Undefined;
            s.flags |= wasm::symbol_undefined;
            s.chunk = none;
            s.element = none;
            s.value = 0;
            if (s.local)
                id = symbol_add_local(l, s);
            else
                id = symbol_add_undefined(l, s);
        }
        if (raw.kind == wasm::SymbolKind::Function && !s.local)
            l->function_uses.push_back(
                {.file = p->file, .index = i, .signature = s.signature});
        file_of(p)->symbols.push_back(id);
        if (l->errors > 100)
            return false;
    }
    return true;
}

/* an object older than table symbols imports the one table it calls through */
bool legacy_table_add(Parse *p)
{
    Link *l = p->l;
    File *f = file_of(p);
    uint32_t tables = p->table_imports.size() + f->tables.size();
    if (tables == f->table_symbols)
        return true;
    if (f->table_symbols || !f->tables.empty() ||
        p->table_imports.size() != 1 ||
        !text_is(p->table_imports[0].field, "__indirect_function_table"))
        return fail(p,
                    "expected one symbol table entry for each of the %u "
                    "table(s) present, but got %u symbol(s) instead.",
                    tables, f->table_symbols);
    const ObjectImport &import = p->table_imports[0];
    Symbol s = symbol_blank(import.field);
    s.kind = wasm::SymbolKind::Table;
    s.flags = wasm::symbol_undefined | wasm::symbol_no_strip;
    s.file = p->file;
    s.value_type = import.value_type;
    s.import_module = import.module;
    s.has_import_module = true;
    s.used_in_object = true;
    s.referenced = true;
    uint32_t symbol = symbol_add_undefined(l, s);
    l->symbols[symbol].referenced = true;
    l->legacy_function_table = true;
    return true;
}

/* ---------------- relocations ---------------- */

bool relocation_symbol_valid(Parse *p, wasm::Reloc type, uint32_t index)
{
    if (type == wasm::Reloc::TypeIndexLeb)
        return index < file_of(p)->types.size();
    if (index >= p->symbol_kinds.size())
        return false;
    auto kind = static_cast<wasm::SymbolKind>(p->symbol_kinds[index]);
    switch (type) {
    case wasm::Reloc::FunctionIndexLeb:
    case wasm::Reloc::FunctionIndexI32:
    case wasm::Reloc::TableIndexSleb:
    case wasm::Reloc::TableIndexI32:
    case wasm::Reloc::TableIndexRelSleb:
    case wasm::Reloc::TableIndexSleb64:
    case wasm::Reloc::TableIndexI64:
    case wasm::Reloc::TableIndexRelSleb64:
    case wasm::Reloc::FunctionOffsetI32:
    case wasm::Reloc::FunctionOffsetI64:
        return kind == wasm::SymbolKind::Function;
    case wasm::Reloc::MemoryAddrLeb:
    case wasm::Reloc::MemoryAddrSleb:
    case wasm::Reloc::MemoryAddrI32:
    case wasm::Reloc::MemoryAddrRelSleb:
    case wasm::Reloc::MemoryAddrTlsSleb:
    case wasm::Reloc::MemoryAddrLeb64:
    case wasm::Reloc::MemoryAddrSleb64:
    case wasm::Reloc::MemoryAddrI64:
    case wasm::Reloc::MemoryAddrRelSleb64:
    case wasm::Reloc::MemoryAddrTlsSleb64:
    case wasm::Reloc::MemoryAddrLocrelI32:
        return kind == wasm::SymbolKind::Data;
    case wasm::Reloc::GlobalIndexLeb:
        /* (the address of data or of a function through the GOT) */
        return kind == wasm::SymbolKind::Global ||
               kind == wasm::SymbolKind::Data ||
               kind == wasm::SymbolKind::Function;
    case wasm::Reloc::GlobalIndexI32:
        return kind == wasm::SymbolKind::Global;
    case wasm::Reloc::TagIndexLeb:
        return kind == wasm::SymbolKind::Tag;
    case wasm::Reloc::TableNumberLeb:
        return kind == wasm::SymbolKind::Table;
    case wasm::Reloc::SectionOffsetI32:
        return kind == wasm::SymbolKind::Section;
    default:
        return false;
    }
}

/* the relocations of one section go to the chunks they lie in */
bool relocations_read(Parse *p, const SectionRef &s)
{
    Link *l = p->l;
    File *f = file_of(p);
    Reader r = reader_of(s.payload, s.size);
    uint32_t target = read_u32(&r);
    uint32_t count = read_u32(&r);
    if (!r.ok || target >= p->sections.size())
        return fail(p, "invalid section index");
    const common::vector<uint32_t> *chunks = nullptr;
    common::vector<uint32_t> one = {};
    if (target == p->code_section) {
        chunks = &f->functions;
    } else if (target == p->data_section) {
        chunks = &f->segments;
    } else if (p->sections[target].chunk != none) {
        one.push_back(p->sections[target].chunk);
        chunks = &one;
    } else {
        return fail(p, "invalid section index");
    }
    uint32_t at = 0; /* the chunk the last relocation was in */
    uint32_t previous = 0;
    bool ok = true;
    for (uint32_t i = 0; ok && i < count; i++) {
        Relocation reloc = {};
        uint32_t type = read_u32(&r);
        uint32_t offset = read_u32(&r);
        reloc.index = read_u32(&r);
        if (!r.ok || type >= static_cast<uint32_t>(wasm::Reloc::Count)) {
            ok = fail(p, "bad relocation type: %u", type);
            break;
        }
        reloc.type = static_cast<wasm::Reloc>(type);
        if (wasm::reloc_has_addend(reloc.type))
            reloc.addend = read_sleb(&r);
        if (!r.ok) {
            ok = fail(p, "malformed relocation section");
            break;
        }
        if (offset < previous) {
            ok = fail(p, "relocations not in offset order");
            break;
        }
        previous = offset;
        if (!relocation_symbol_valid(p, reloc.type, reloc.index)) {
            ok = fail(p, "invalid relocation symbol index");
            break;
        }
        uint32_t width = wasm::reloc_field_size(wasm::reloc_field(reloc.type));
        /* the chunk that holds [offset, offset + width) */
        while (at < chunks->size()) {
            const Chunk &c = l->chunks[(*chunks)[at]];
            if (offset < uint64_t{c.input_offset} + c.size)
                break;
            at++;
        }
        if (at >= chunks->size()) {
            ok = fail(p, "invalid relocation offset");
            break;
        }
        Chunk *c = &l->chunks[(*chunks)[at]];
        if (offset < c->input_offset ||
            uint64_t{offset} + width > uint64_t{c->input_offset} + c->size) {
            ok = fail(p, "invalid relocation offset");
            break;
        }
        reloc.offset = offset - c->input_offset;
        if (!c->relocation_count)
            c->relocations = l->relocations.size();
        c->relocation_count++;
        l->relocations.push_back(reloc);
    }
    one.release();
    return ok;
}

bool linking_read(Parse *p, const SectionRef &s)
{
    Reader r = reader_of(s.payload, s.size);
    uint32_t version = read_u32(&r);
    if (!r.ok || version != wasm::linking_version)
        return fail(p, "unexpected metadata version: %u (Expected: %u)",
                    version, wasm::linking_version);
    Reader symbols = {};
    Reader segment_info = {};
    Reader init_functions = {};
    Reader comdats = {};
    while (r.ok && r.p < r.end) {
        uint8_t kind = read_u8(&r);
        uint32_t size = read_u32(&r);
        const uint8_t *payload = read_bytes(&r, size);
        if (!r.ok)
            return fail(p, "malformed linking section");
        Reader sub = reader_of(payload, size);
        switch (kind) {
        case wasm::linking_symbol_table:
            symbols = sub;
            break;
        case wasm::linking_segment_info:
            segment_info = sub;
            break;
        case wasm::linking_init_funcs:
            init_functions = sub;
            break;
        case wasm::linking_comdat_info:
            comdats = sub;
            break;
        default:
            break;
        }
    }
    if (segment_info.ok && !segment_info_read(p, segment_info))
        return false;
    if (comdats.ok && !comdats_read(p, comdats))
        return false;
    if (symbols.ok && !symbols_read(p, symbols))
        return false;
    if (init_functions.ok && !init_functions_read(p, init_functions))
        return false;
    return true;
}

bool section_read(Parse *p, uint32_t i, uint32_t *linking)
{
    Link *l = p->l;
    SectionRef s = p->sections[i];
    auto id = static_cast<wasm::SectionId>(s.id);
    if (id != wasm::SectionId::Custom) {
        /* (each known section at most once: the index spaces rely on it) */
        for (uint32_t k = 0; k < i; k++)
            if (p->sections[k].id == s.id)
                return fail(p, "out of order section type: %u", s.id);
    }
    switch (id) {
    case wasm::SectionId::Type:
        return types_read(p, s);
    case wasm::SectionId::Import:
        return imports_read(p, s);
    case wasm::SectionId::Function:
        return functions_read(p, s);
    case wasm::SectionId::Table:
        return tables_read(p, s);
    case wasm::SectionId::Tag:
        return tags_read(p, s);
    case wasm::SectionId::Global:
        return globals_read(p, s);
    case wasm::SectionId::Code:
        p->code_section = i;
        return code_read(p, s);
    case wasm::SectionId::Data:
        p->data_section = i;
        return data_read(p, s);
    case wasm::SectionId::Custom:
        break;
    default:
        return true;
    }
    if (text_is(s.name, "linking")) {
        *linking = i;
        return true;
    }
    if (text_is(s.name, "producers"))
        return producers_read(p, s);
    if (text_is(s.name, "target_features"))
        return features_read(p, s);
    if (text_starts_with(s.name, "reloc.") || text_is(s.name, "name"))
        return true;
    Chunk c = chunk_new(p, ChunkKind::Custom);
    c.name = s.name;
    c.data = s.payload;
    c.size = s.size;
    c.section_index = i;
    /* (custom sections are not collected: they go or stay by name) */
    c.live = true;
    p->sections[i].chunk = chunk_add(l, c);
    file_of(p)->customs.push_back(p->sections[i].chunk);
    return true;
}

bool object_read(Parse *p)
{
    if (!sections_read(p))
        return false;
    p->code_section = none;
    p->data_section = none;
    uint32_t linking = none;
    for (uint32_t i = 0; i < p->sections.size(); i++)
        if (!section_read(p, i, &linking))
            return false;
    if (p->function_types.size() != file_of(p)->functions.size())
        return fail(p, "function section without a code section");
    for (uint32_t i = 0; i < p->sections.size(); i++) {
        SectionRef s = p->sections[i];
        if (s.id == static_cast<uint8_t>(wasm::SectionId::Export) &&
            !exports_read(p, s))
            return false;
    }
    if (linking == none)
        return fail(p, "not a relocatable wasm file (no linking section)");
    if (!linking_read(p, p->sections[linking]))
        return false;
    if (!legacy_table_add(p))
        return false;
    for (uint32_t i = 0; i < p->sections.size(); i++) {
        SectionRef s = p->sections[i];
        if (s.id == static_cast<uint8_t>(wasm::SectionId::Custom) &&
            text_starts_with(s.name, "reloc.") && !relocations_read(p, s))
            return false;
    }
    /* the init functions name function symbols */
    File *f = file_of(p);
    for (const InitFunction &init : f->init_functions) {
        if (init.symbol >= p->symbol_kinds.size() ||
            static_cast<wasm::SymbolKind>(p->symbol_kinds[init.symbol]) !=
                wasm::SymbolKind::Function)
            return fail(p, "invalid function symbol: %u", init.symbol);
    }
    f->type_used.resize(f->types.size(), 0);
    f->type_map.resize(f->types.size(), none);
    return true;
}

/* a name in the module's export section */
void shared_export_add(Parse *p, const common::vector<uint32_t> &tag_types,
                       Text name, uint8_t kind, uint32_t index)
{
    Symbol s = symbol_blank(name);
    s.state = Definition::Shared;
    s.file = p->file;
    /* (each module has its own) */
    if (text_is(name, "__wasm_apply_data_relocs") ||
        text_is(name, "__wasm_call_ctors") ||
        text_starts_with(name, "__start_") || text_starts_with(name, "__stop_"))
        return;
    const uint32_t functions = p->function_imports.size();
    const uint32_t tags = p->tag_imports.size();
    switch (kind) {
    case wasm::external_function:
        if (index < functions || index - functions >= p->function_types.size())
            return;
        s.kind = wasm::SymbolKind::Function;
        s.signature = file_of(p)->types[p->function_types[index - functions]];
        break;
    case wasm::external_global: /* the address of data */
        if (index < p->global_imports.size())
            return;
        s.kind = wasm::SymbolKind::Data;
        break;
    case wasm::external_tag:
        if (index < tags || index - tags >= tag_types.size())
            return;
        s.kind = wasm::SymbolKind::Tag;
        s.signature = tag_types[index - tags];
        break;
    default:
        return;
    }
    symbol_add_shared(p->l, s);
}

/* the flags dylink.0 gives an export: a thread-local one's */
void shared_flags_read(Link *l, uint32_t file, Reader r)
{
    while (r.ok && r.p < r.end) {
        const uint8_t kind = read_u8(&r);
        const uint32_t size = read_u32(&r);
        const uint8_t *payload = read_bytes(&r, size);
        constexpr uint8_t export_info = 3;
        if (!r.ok || kind != export_info)
            continue;
        Reader inner = reader_of(payload, size);
        const uint32_t count = read_u32(&inner);
        for (uint32_t i = 0; inner.ok && i < count; i++) {
            const Text name = read_text(&inner);
            const uint32_t flags = read_u32(&inner);
            const uint32_t symbol = symbol_find(l, name);
            if (inner.ok && symbol != none &&
                symbol_is_shared(l->symbols[symbol]) &&
                l->symbols[symbol].file == file)
                l->symbols[symbol].flags = flags;
        }
    }
}

bool shared_read(Parse *p, common::vector<uint32_t> *tag_types)
{
    if (!sections_read(p))
        return false;
    for (const SectionRef &s : p->sections) {
        Reader r = reader_of(s.payload, s.size);
        bool ok = true;
        switch (static_cast<wasm::SectionId>(s.id)) {
        case wasm::SectionId::Type:
            ok = types_read(p, s);
            break;
        case wasm::SectionId::Import:
            ok = imports_read(p, s);
            break;
        case wasm::SectionId::Function:
            ok = functions_read(p, s);
            break;
        case wasm::SectionId::Tag:
            for (uint32_t i = read_u32(&r); r.ok && i; i--) {
                read_u8(&r);
                const uint32_t type = read_u32(&r);
                if (!r.ok || type >= file_of(p)->types.size())
                    return fail(p, "invalid tag type");
                tag_types->push_back(file_of(p)->types[type]);
            }
            break;
        case wasm::SectionId::Export:
            for (uint32_t i = read_u32(&r); r.ok && i; i--) {
                const Text name = read_text(&r);
                const uint8_t kind = read_u8(&r);
                const uint32_t index = read_u32(&r);
                if (r.ok)
                    shared_export_add(p, *tag_types, name, kind, index);
            }
            break;
        default:
            break;
        }
        if (!ok)
            return false;
        if (!r.ok)
            return fail(p, "malformed section");
    }
    shared_flags_read(p->l, p->file,
                      reader_of(p->sections[0].payload, p->sections[0].size));
    return true;
}

} // namespace

uint32_t file_add(Link *l, Text name, const uint8_t *data, size_t size,
                  bool lazy)
{
    File f = {};
    f.name = name;
    f.data = data;
    f.size = size;
    f.lazy = lazy;
    f.live = !lazy;
    l->files.push_back(f);
    return l->files.size() - 1;
}

bool is_shared_module(const uint8_t *data, size_t size)
{
    if (size < 8 || memcmp(data, "\0asm", 4) != 0)
        return false;
    Reader r = reader_of(data + 8, size - 8);
    if (read_u8(&r) != static_cast<uint8_t>(wasm::SectionId::Custom))
        return false;
    read_u32(&r);
    const Text name = read_text(&r);
    return r.ok && text_is(name, "dylink.0");
}

/* a module the loader will bring: what it exports, and nothing in the output
   but its name */
void shared_file_parse(Link *l, uint32_t file)
{
    Parse p = {};
    common::vector<uint32_t> tag_types = {};

    l->files[file].parsed = true;
    p.l = l;
    p.file = file;
    if (shared_read(&p, &tag_types))
        l->shared_files.push_back(file);
    tag_types.release();
    parse_release(&p);
}

void object_parse(Link *l, uint32_t file)
{
    if (l->files[file].parsed)
        return;
    l->files[file].parsed = true;
    l->files[file].lazy = false;
    if (l->parse_depth > 2000) {
        error(l, "%s: archive members nest too deeply", file_name(l, file));
        return;
    }
    l->parse_depth++;
    Parse p = {};
    p.l = l;
    p.file = file;
    bool ok = object_read(&p);
    parse_release(&p);
    l->parse_depth--;
    /* (a member taken while this one was read comes before it) */
    if (ok)
        l->objects.push_back(file);
}

/* the defined symbols of a symbol table that have a name of their own: no
   index space is needed to read those */
static void lazy_symbols_read(Link *l, uint32_t file, Reader sub)
{
    uint32_t count = read_u32(&sub);
    for (uint32_t k = 0; sub.ok && k < count; k++) {
        uint8_t kind = read_u8(&sub);
        uint32_t flags = read_u32(&sub);
        bool defined = !(flags & wasm::symbol_undefined);
        Text name = {.p = "", .n = 0};
        if (kind == static_cast<uint8_t>(wasm::SymbolKind::Data)) {
            name = read_text(&sub);
            if (defined) {
                read_u32(&sub);
                read_uleb(&sub, 64);
                read_uleb(&sub, 64);
            }
        } else if (kind == static_cast<uint8_t>(wasm::SymbolKind::Section)) {
            read_u32(&sub);
            continue;
        } else if (kind <= static_cast<uint8_t>(wasm::SymbolKind::Table)) {
            read_u32(&sub);
            if (defined || (flags & wasm::symbol_explicit_name))
                name = read_text(&sub);
        } else {
            return;
        }
        if (!sub.ok)
            return;
        bool local = (flags & wasm::symbol_binding_mask) == wasm::symbol_local;
        if (defined && !local && l->files[file].lazy)
            symbol_add_lazy(l, name, file);
    }
}

void object_parse_lazy(Link *l, uint32_t file)
{
    Parse p = {};
    p.l = l;
    p.file = file;
    if (!sections_read(&p)) {
        parse_release(&p);
        return;
    }
    for (auto s : p.sections) {
        if (s.id != static_cast<uint8_t>(wasm::SectionId::Custom) ||
            !text_is(s.name, "linking"))
            continue;
        Reader r = reader_of(s.payload, s.size);
        read_u32(&r);
        while (r.ok && r.p < r.end) {
            uint8_t kind = read_u8(&r);
            uint32_t size = read_u32(&r);
            const uint8_t *payload = read_bytes(&r, size);
            if (r.ok && kind == wasm::linking_symbol_table)
                lazy_symbols_read(l, file, reader_of(payload, size));
        }
    }
    parse_release(&p);
}

void archive_add(Link *l, const char *path, const uint8_t *data, size_t size)
{
    common::ArchiveCursor cursor = {};
    common::archive_cursor_init(&cursor, data, size);
    if (cursor.thin) {
        error(l, "%s: thin archives are not supported", path);
        return;
    }
    common::ArchiveMember member = {};
    uint32_t first = l->files.size();
    while (common::archive_member_next(&cursor, &member)) {
        if (!member.header_valid || !member.data_fits) {
            error(l, "%s: truncated or malformed archive", path);
            return;
        }
        if (member.kind == common::ArchiveMemberKind::File) {
            if (!member.name) {
                error(l, "%s: archive member without a name", path);
                return;
            }
            bool is_wasm = member.size >= 8 && !memcmp(member.data, "\0asm", 4);
            if (is_wasm) {
                Text name = text_format(l, "%s(%.*s)", path,
                                        static_cast<int>(member.name_length),
                                        member.name);
                file_add(l, name, member.data, static_cast<size_t>(member.size),
                         !l->options.whole_archive);
            } else if (l->options.whole_archive) {
                error(l, "%s(%.*s): unknown file type", path,
                      static_cast<int>(member.name_length), member.name);
            }
        }
        common::archive_cursor_advance(&cursor, &member);
    }
    if (cursor.offset < size) {
        error(l, "%s: truncated or malformed archive", path);
        return;
    }
    uint32_t last = l->files.size();
    for (uint32_t file = first; file < last; file++) {
        if (l->options.whole_archive)
            object_parse(l, file);
        else if (l->files[file].lazy)
            object_parse_lazy(l, file);
    }
}

uint32_t synthetic_function_add(Link *l, const char *name, uint32_t flags,
                                uint32_t signature)
{
    Chunk c = {};
    c.kind = ChunkKind::Function;
    c.file = none;
    c.name = text_of(name);
    c.debug_name = {.p = "", .n = 0};
    c.comdat = none;
    c.live = !l->options.gc_sections;
    c.signature = signature;
    c.index = none;
    c.table_index = none;
    c.parent = none;
    c.output = none;
    c.section_index = none;
    uint32_t chunk = chunk_add(l, c);
    l->synthetic_functions.push_back(chunk);
    Symbol s = symbol_blank(c.name);
    s.kind = wasm::SymbolKind::Function;
    s.flags = flags;
    s.state = Definition::Defined;
    s.chunk = chunk;
    s.signature = signature;
    if ((flags & wasm::symbol_binding_mask) == wasm::symbol_local) {
        s.local = true;
        s.referenced = !l->options.gc_sections;
        return symbol_add_local(l, s);
    }
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, c.name, &inserted);
    symbol_replace(l, symbol, s);
    return symbol;
}

void function_body_set(Link *l, uint32_t chunk, const common::Buffer &body)
{
    /* the size, then the body */
    std::array<uint8_t, 10> size = {};
    size_t n = common::leb128_unsigned_store(size.data(), body.n);
    auto *bytes = static_cast<uint8_t *>(l->memory.allocate(n + body.n + 1));
    memcpy(bytes, size.data(), n);
    if (body.n)
        memcpy(bytes + n, body.p, body.n);
    Chunk *c = &l->chunks[chunk];
    c->data = bytes;
    c->size = static_cast<uint32_t>(n + body.n);
    c->code_offset = static_cast<uint32_t>(n);
}

} // namespace ld::wasmlink
