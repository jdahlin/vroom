/*
 * vlink's WebAssembly linker: from the resolved symbols to a laid-out
 * module.  The steps and their order are wasm-ld's (Driver.cpp after the
 * files are read, MarkLive.cpp, Writer.cpp up to the sections): the linker's
 * own symbols, stubs for weak undefined functions, live chunks from the
 * roots, output segments with their strings merged, the memory layout, the
 * imports, the relocation scan (types, table entries, GOT globals, undefined
 * symbols), the index spaces, the functions the linker writes
 * (__wasm_call_ctors, __wasm_init_memory, __wasm_init_tls, export wrappers),
 * the type and export lists.
 */
#include <algorithm>
#include <array>
#include "common/bytes.h"
#include "wasm-linker-internal.h"

namespace ld::wasmlink
{

namespace
{

uint8_t pointer_type(Link *l)
{
    if (l->options.is_64)
        return wasm::type_i64;
    return wasm::type_i32;
}

bool option_names(const common::vector<Text> &list, Text name)
{
    return std::ranges::any_of(
        list, [name](Text entry) { return text_equal(entry, name); });
}

uint32_t global_add(Link *l, const char *name, bool is_mutable)
{
    Global g = {};
    g.file = none;
    g.name = text_of(name);
    g.type = pointer_type(l);
    g.is_mutable = is_mutable;
    g.live = !l->options.gc_sections;
    g.index = none;
    l->globals.push_back(g);
    l->synthetic_globals.push_back(l->globals.size() - 1);
    return l->globals.size() - 1;
}

/* a global of the linker's, under a name of the table */
void global_define(Link *l, uint32_t symbol, uint32_t global, uint32_t flags)
{
    Symbol *s = &l->symbols[symbol];
    s->kind = wasm::SymbolKind::Global;
    s->flags = flags;
    s->state = Definition::Defined;
    s->file = none;
    s->chunk = none;
    s->element = global;
    s->value_type = l->globals[global].type;
    s->is_mutable = l->globals[global].is_mutable;
    s->lazy_file = none;
}

uint32_t global_variable_create(Link *l, const char *name, bool is_mutable,
                                uint32_t flags)
{
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, text_of(name), &inserted);
    global_define(l, symbol, global_add(l, name, is_mutable), flags);
    return symbol;
}

/* a global the loader gives a module at an address of its choice */
uint32_t undefined_global_create(Link *l, const char *name, bool is_mutable)
{
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, text_of(name), &inserted);
    Symbol *s = &l->symbols[symbol];
    s->kind = wasm::SymbolKind::Global;
    s->flags = wasm::symbol_undefined;
    s->state = Definition::Undefined;
    s->value_type = pointer_type(l);
    s->is_mutable = is_mutable;
    s->used_in_object = true;
    l->options.allow_undefined.push_back(text_of(name));
    return symbol;
}

/* defined only where an object or an option names it */
uint32_t optional_global_create(Link *l, const char *name, bool is_mutable)
{
    uint32_t symbol = symbol_find(l, text_of(name));
    if (symbol == none && (l->options.export_all ||
                           option_names(l->options.exports, text_of(name)))) {
        bool inserted = false;
        symbol = symbol_insert(l, text_of(name), &inserted);
    } else if (symbol == none || symbol_is_defined(l->symbols[symbol])) {
        return none;
    }
    global_define(l, symbol, global_add(l, name, is_mutable),
                  wasm::symbol_hidden);
    return symbol;
}

void data_define(Link *l, uint32_t symbol, uint64_t value)
{
    Symbol *s = &l->symbols[symbol];
    s->kind = wasm::SymbolKind::Data;
    s->flags = wasm::symbol_hidden;
    s->state = Definition::Defined;
    s->file = none;
    s->chunk = none;
    s->element = none;
    s->value = value;
    s->size = 0;
    s->lazy_file = none;
}

uint32_t optional_data_create(Link *l, Text name, uint64_t value)
{
    uint32_t symbol = symbol_find(l, name);
    if (symbol == none &&
        (l->options.export_all || option_names(l->options.exports, name))) {
        bool inserted = false;
        symbol = symbol_insert(l, name, &inserted);
    } else if (symbol == none || symbol_is_defined(l->symbols[symbol])) {
        return none;
    }
    data_define(l, symbol, value);
    return symbol;
}

void data_set(Link *l, uint32_t symbol, uint64_t value)
{
    if (symbol != none)
        l->symbols[symbol].value = value;
}

void global_set(Link *l, uint32_t symbol, uint64_t value)
{
    if (symbol != none && (symbol_is_defined(l->symbols[symbol]) ||
                           symbol_is_shared(l->symbols[symbol])))
        l->globals[l->symbols[symbol].element].value = value;
}

uint32_t null_signature(Link *l)
{
    return signature_intern(l, nullptr, 0, nullptr, 0);
}

/* a function that traps, in place of one that is not there */
uint32_t unreachable_function_add(Link *l, Text name, Text debug_name,
                                  uint32_t signature)
{
    Chunk c = {};
    c.kind = ChunkKind::Function;
    c.file = none;
    c.name = name;
    c.debug_name = debug_name;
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
    common::Buffer body = {};
    const std::array<uint8_t, 3> code = {0, wasm::op_unreachable, wasm::op_end};
    common::buffer_append(&body, code.data(), code.size());
    function_body_set(l, chunk, body);
    common::buffer_release(&body);
    return chunk;
}

} // namespace

void synthetic_symbols_create(Link *l)
{
    Known *k = &l->known;
    k->call_ctors = synthetic_function_add(
        l, "__wasm_call_ctors", wasm::symbol_hidden, null_signature(l));
    if (l->options.is_pic) {
        k->stack_pointer = undefined_global_create(l, "__stack_pointer", true);
        k->memory_base = undefined_global_create(l, "__memory_base", false);
        k->table_base = undefined_global_create(l, "__table_base", false);
        symbol_mark_live(l, k->memory_base);
        symbol_mark_live(l, k->table_base);
    } else {
        k->stack_pointer =
            global_variable_create(l, "__stack_pointer", true, 0);
    }
    if (l->options.shared_memory) {
        k->tls_base =
            global_variable_create(l, "__tls_base", true, wasm::symbol_hidden);
        k->tls_size =
            global_variable_create(l, "__tls_size", false, wasm::symbol_hidden);
        k->tls_align = global_variable_create(l, "__tls_align", false,
                                              wasm::symbol_hidden);
        uint8_t parameter = pointer_type(l);
        k->init_tls = synthetic_function_add(
            l, "__wasm_init_tls", wasm::symbol_hidden,
            signature_intern(l, &parameter, 1, nullptr, 0));
    }
}

void optional_symbols_create(Link *l)
{
    Known *k = &l->known;
    k->dso_handle = optional_data_create(l, text_of("__dso_handle"), 0);
    /* (a shared module's data is laid out by the loader) */
    if (!l->options.shared) {
        k->data_end = optional_data_create(l, text_of("__data_end"), 0);
        k->rodata_start = optional_data_create(l, text_of("__rodata_start"), 0);
        k->rodata_end = optional_data_create(l, text_of("__rodata_end"), 0);
    }
    if (!l->options.is_pic) {
        k->stack_low = optional_data_create(l, text_of("__stack_low"), 0);
        k->stack_high = optional_data_create(l, text_of("__stack_high"), 0);
        k->global_base = optional_data_create(l, text_of("__global_base"), 0);
        k->heap_base = optional_data_create(l, text_of("__heap_base"), 0);
        k->heap_end = optional_data_create(l, text_of("__heap_end"), 0);
        k->memory_base = optional_global_create(l, "__memory_base", false);
        k->table_base = optional_global_create(l, "__table_base", false);
    }
    k->first_page_end =
        optional_data_create(l, text_of("__wasm_first_page_end"), 0);
    /* an object built for threads names __tls_base in a link without them:
       there it is the address of the one copy */
    if (!l->options.shared_memory)
        k->tls_base = optional_global_create(l, "__tls_base", false);
}

void lazy_symbols_demote(Link *l)
{
    for (uint32_t id : l->symbol_order) {
        Symbol *s = &l->symbols[id];
        if (s->state != Definition::Lazy || s->kind == wasm::SymbolKind::None)
            continue;
        /* a weak reference that took no member */
        s->state = Definition::Undefined;
        s->flags = wasm::symbol_weak | wasm::symbol_undefined;
        s->lazy_file = none;
    }
}

namespace
{

/* the function symbol a use is of; none: of the type the symbol has */
uint32_t function_use_other(const Link *l, const FunctionUse &use)
{
    uint32_t id = l->files[use.file].symbols[use.index];
    const Symbol &s = l->symbols[id];
    if (s.kind != wasm::SymbolKind::Function || s.signature == none ||
        s.signature == use.signature)
        return none;
    return id;
}

/* whether the file has a call instruction of the symbol: only its type has
   to be right (clang gives a function whose address alone it takes none) */
bool function_use_is_call(const Link *l, const FunctionUse &use)
{
    for (uint32_t function : l->files[use.file].functions) {
        const Chunk &c = l->chunks[function];
        for (uint32_t i = 0; i < c.relocation_count; i++) {
            const Relocation &reloc = l->relocations[c.relocations + i];
            if (reloc.type == wasm::Reloc::FunctionIndexLeb &&
                reloc.index == use.index)
                return true;
        }
    }
    return false;
}

/* (the use's type, then the definition's or the first call's) */
void function_mismatch_report(Link *l, uint32_t id, const FunctionUse &use)
{
    const Symbol &s = l->symbols[id];
    Text name = symbol_display(l, s.name);
    Text is = signature_display(l, use.signature);
    Text wanted = signature_display(l, s.signature);
    constexpr const char *text =
        "function signature mismatch: %.*s\n>>> defined as %.*s in %s\n>>> "
        "defined as %.*s in %s";
    if (symbol_is_undefined(s) && !symbol_is_weak(s))
        error(l, text, text_length(name), name.p, text_length(wanted), wanted.p,
              file_name(l, s.file), text_length(is), is.p,
              file_name(l, use.file));
    else
        warning(l, text, text_length(name), name.p, text_length(is), is.p,
                file_name(l, use.file), text_length(wanted), wanted.p,
                file_name(l, s.file));
}

/* a call of another module's function with a type it does not have */
void shared_mismatch_report(Link *l, uint32_t id, const FunctionUse &use)
{
    const Symbol &s = l->symbols[id];
    Text name = symbol_display(l, s.name);
    Text first = signature_display(l, s.signature);
    Text second = signature_display(l, use.signature);
    uint32_t first_file = s.file;
    uint32_t second_file = use.file;
    if (second_file < first_file) {
        std::swap(first, second);
        std::swap(first_file, second_file);
    }
    error(l,
          "function signature mismatch: %.*s\n>>> defined as %.*s in %s\n>>> "
          "defined as %.*s in %s",
          text_length(name), name.p, text_length(first), first.p,
          file_name(l, first_file), text_length(second), second.p,
          file_name(l, second_file));
}

struct Variant {
    uint32_t symbol;
    uint32_t signature;
    uint32_t stands; /* the symbol that stands for it */
};

/* a function of the type a file calls `id` with, which traps */
uint32_t function_variant(Link *l, common::vector<Variant> *variants,
                          uint32_t id, uint32_t signature)
{
    for (const Variant &v : *variants)
        if (v.symbol == id && v.signature == signature)
            return v.stands;
    Text shown = symbol_display(l, l->symbols[id].name);
    Text name =
        text_format(l, "signature_mismatch:%.*s", text_length(shown), shown.p);
    Symbol s = symbol_blank(name);
    s.kind = wasm::SymbolKind::Function;
    s.flags = wasm::symbol_local | wasm::symbol_hidden;
    s.local = true;
    s.state = Definition::Defined;
    s.file = none;
    s.chunk = unreachable_function_add(l, name, name, signature);
    s.signature = signature;
    s.referenced = !l->options.gc_sections;
    uint32_t stands = symbol_add_local(l, s);
    variants->push_back(
        {.symbol = id, .signature = signature, .stands = stands});
    return stands;
}

} // namespace

/* wasm-ld's handleSymbolVariants: a file that calls a function with another
   type than its definition's gets one that traps, and a warning; an import
   has the type that the first call has */
void function_variants_resolve(Link *l)
{
    common::vector<Variant> variants = {};
    common::vector<uint32_t> settled = {};
    for (uint32_t i = 0; i < l->function_uses.size(); i++) {
        const FunctionUse use = l->function_uses[i];
        uint32_t id = function_use_other(l, use);
        if (id == none)
            continue;
        if (symbol_is_shared(l->symbols[id])) {
            if (!function_use_is_call(l, use))
                continue;
            if (l->options.any_shared_signature)
                l->symbols[id].signature = use.signature;
            else
                shared_mismatch_report(l, id, use);
            continue;
        }
        if (!symbol_is_defined(l->symbols[id]) &&
            std::find(settled.begin(), settled.end(), id) == settled.end()) {
            settled.push_back(id);
            for (const FunctionUse &first : l->function_uses)
                if (l->files[first.file].symbols[first.index] == id &&
                    function_use_is_call(l, first)) {
                    l->symbols[id].signature = first.signature;
                    l->symbols[id].file = first.file;
                    break;
                }
            /* (the uses before this one had the type it had) */
            i = none;
            continue;
        }
        if (!function_use_is_call(l, use))
            continue;
        function_mismatch_report(l, id, use);
        uint32_t stands = function_variant(l, &variants, id, use.signature);
        l->files[use.file].symbols[use.index] = stands;
    }
    settled.release();
    variants.release();
}

void weak_undefined_handle(Link *l)
{
    if (l->options.is_pic)
        return; /* another module may define it */
    uint32_t count = l->symbol_order.size();
    for (uint32_t i = 0; i < count; i++) {
        uint32_t id = l->symbol_order[i];
        Symbol s = l->symbols[id];
        /* (also one an archive could define: a weak reference takes no
           member) */
        if (symbol_is_defined(s) || symbol_is_shared(s) || !symbol_is_weak(s) ||
            !s.used_in_object || s.kind != wasm::SymbolKind::Function ||
            s.signature == none)
            continue;
        Text shown = symbol_display(l, s.name);
        Text debug_name =
            text_format(l, "undefined_weak:%.*s", text_length(shown), shown.p);
        uint32_t chunk =
            unreachable_function_add(l, s.name, debug_name, s.signature);
        Symbol *to = &l->symbols[id];
        to->state = Definition::Defined;
        to->flags = wasm::symbol_local | wasm::symbol_hidden;
        to->file = none;
        to->chunk = chunk;
        to->is_stub = true;
        to->has_import_name = false;
        to->has_import_module = false;
        to->lazy_file = none;
    }
}

void strings_split(Link *l)
{
    if (!l->options.optimize)
        return;
    for (uint32_t i = 0; i < l->chunks.size(); i++) {
        Chunk *c = &l->chunks[i];
        bool wanted = false;
        if (c->kind == ChunkKind::Segment)
            wanted =
                (c->flags & wasm::segment_strings) && !c->alignment && c->size;
        else if (c->kind == ChunkKind::Custom)
            wanted = c->size && (text_is(c->name, ".debug_str") ||
                                 text_is(c->name, ".debug_str.dwo") ||
                                 text_is(c->name, ".debug_line_str"));
        if (!wanted || c->file == none)
            continue;
        if (c->data[c->size - 1] != 0) {
            error(l, "%s:(%.*s): string is not null terminated",
                  file_name(l, c->file), text_length(c->name), c->name.p);
            continue;
        }
        c->merge = true;
        c->pieces = l->pieces.size();
        /* a segment's strings live by the symbols that name them; a custom
           section has none */
        bool live = !l->options.gc_sections || c->kind == ChunkKind::Custom;
        uint32_t at = 0;
        while (at < c->size) {
            const void *end = memchr(c->data + at, 0, c->size - at);
            auto size = static_cast<uint32_t>(
                static_cast<const uint8_t *>(end) - (c->data + at) + 1);
            l->pieces.push_back({.input_offset = at,
                                 .size = size,
                                 .output_offset = 0,
                                 .live = live});
            at += size;
        }
        c = &l->chunks[i];
        c->piece_count = l->pieces.size() - c->pieces;
    }
}

bool symbol_is_exported(Link *l, const Symbol &s)
{
    if (!symbol_is_defined(s) ||
        (s.flags & wasm::symbol_binding_mask) == wasm::symbol_local)
        return false;
    /* (the one the loader chooses may be this module's) */
    if (l->options.shared && symbol_is_live(l, s) && symbol_is_weak(s) &&
        !symbol_is_hidden(s))
        return true;
    if (l->options.export_all ||
        (l->options.export_dynamic && !symbol_is_hidden(s)))
        return true;
    return s.force_export || (s.flags & wasm::symbol_exported);
}

/* ---------------- live chunks ---------------- */

namespace
{

struct Marker {
    Link *l{};
    common::vector<uint32_t> queue; /* chunks */
};

bool symbol_is_discarded(Link *l, const Symbol &s)
{
    return symbol_is_defined(s) && s.chunk != none &&
           l->chunks[s.chunk].discarded;
}

void enqueue(Marker *m, uint32_t symbol);

void init_functions_enqueue(Marker *m, uint32_t file)
{
    Link *l = m->l;
    for (uint32_t i = 0; i < l->files[file].init_functions.size(); i++) {
        uint32_t symbol =
            l->files[file].symbols[l->files[file].init_functions[i].symbol];
        if (!symbol_is_discarded(l, l->symbols[symbol]))
            enqueue(m, symbol);
    }
}

void retained_segments_enqueue(Marker *m, uint32_t file)
{
    Link *l = m->l;
    for (uint32_t chunk : l->files[file].segments) {
        Chunk *c = &l->chunks[chunk];
        if ((c->flags & wasm::segment_retain) && !c->discarded && !c->live) {
            c->live = true;
            m->queue.push_back(chunk);
        }
    }
}

void enqueue(Marker *m, uint32_t symbol)
{
    Link *l = m->l;
    if (symbol == none)
        return;
    Symbol s = l->symbols[symbol];
    if (symbol_is_discarded(l, s))
        return;
    bool merge =
        symbol_is_defined(s) && s.chunk != none && l->chunks[s.chunk].merge;
    if (symbol_is_live(l, s) && !merge)
        return;
    bool was_live = symbol_is_live(l, s);
    bool implicit =
        s.file != none && !l->files[s.file].live && symbol_is_defined(s);
    symbol_mark_live(l, symbol);
    if (implicit) {
        /* the object's constructors run once anything of it is used */
        init_functions_enqueue(m, s.file);
        retained_segments_enqueue(m, s.file);
    }
    if (symbol_is_defined(s) && s.chunk != none && !was_live)
        m->queue.push_back(s.chunk);
}

bool reloc_is_table_index(wasm::Reloc type)
{
    switch (type) {
    case wasm::Reloc::TableIndexSleb:
    case wasm::Reloc::TableIndexI32:
    case wasm::Reloc::TableIndexRelSleb:
    case wasm::Reloc::TableIndexSleb64:
    case wasm::Reloc::TableIndexI64:
    case wasm::Reloc::TableIndexRelSleb64:
        return true;
    default:
        return false;
    }
}

} // namespace

void live_mark(Link *l)
{
    for (auto &chunk : l->chunks)
        if (chunk.discarded)
            chunk.live = false;
    if (!l->options.gc_sections)
        return;
    Marker marker = {};
    Marker *m = &marker;
    m->l = l;
    if (l->options.entry[0])
        enqueue(m, symbol_find(l, text_of(l->options.entry)));
    for (uint32_t i = 0; i < l->symbol_order.size(); i++) {
        uint32_t id = l->symbol_order[i];
        const Symbol &s = l->symbols[id];
        if ((s.flags & wasm::symbol_no_strip) || symbol_is_exported(l, s))
            enqueue(m, id);
    }
    enqueue(m, l->known.call_dtors);
    for (uint32_t file : l->objects) {
        if (!l->files[file].live)
            continue;
        init_functions_enqueue(m, file);
        retained_segments_enqueue(m, file);
    }
    while (!m->queue.empty()) {
        uint32_t chunk = m->queue.back();
        m->queue.pop_back();
        Chunk c = l->chunks[chunk];
        if (c.file == none)
            continue;
        for (uint32_t i = 0; i < c.relocation_count; i++) {
            Relocation reloc = l->relocations[c.relocations + i];
            if (reloc.type == wasm::Reloc::TypeIndexLeb)
                continue;
            uint32_t symbol = l->files[c.file].symbols[reloc.index];
            /* a function that is never in the table is not kept by its
               address: that is null */
            if (reloc_is_table_index(reloc.type) && l->symbols[symbol].is_stub)
                continue;
            enqueue(m, symbol);
        }
    }
    m->queue.release();
    if (l->options.is_pic)
        symbol_mark_live(l, l->known.call_ctors);
    /* constructors that stayed are called */
    for (uint32_t file : l->objects) {
        for (const InitFunction &init : l->files[file].init_functions) {
            const Symbol &s = l->symbols[l->files[file].symbols[init.symbol]];
            if (!symbol_is_discarded(l, s) && symbol_is_live(l, s))
                symbol_mark_live(l, l->known.call_ctors);
        }
    }
}

/* the table, the loader's or an embedder's */
static void function_table_import(Link *l)
{
    Text name = text_of("__indirect_function_table");
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, name, &inserted);
    Symbol *s = &l->symbols[symbol];
    s->kind = wasm::SymbolKind::Table;
    s->flags = wasm::symbol_undefined;
    s->state = Definition::Undefined;
    s->value_type = wasm::type_funcref;
    s->referenced = true;
    s->used_in_object = true;
    s->import_module = text_of("env");
    s->import_name = name;
    s->has_import_module = true;
    s->has_import_name = true;
    l->known.function_table = symbol;
}

void function_table_resolve(Link *l, bool required)
{
    Text name = text_of("__indirect_function_table");
    uint32_t existing = symbol_find(l, name);
    if (existing != none) {
        const Symbol &s = l->symbols[existing];
        if (s.kind != wasm::SymbolKind::Table && s.state != Definition::Lazy) {
            error(l, "reserved symbol must be of type table: `%.*s`",
                  text_length(name), name.p);
            return;
        }
        if (symbol_is_defined(s)) {
            error(l,
                  "reserved symbol must not be defined in input files: `%.*s`",
                  text_length(name), name.p);
            return;
        }
    }
    if (l->options.import_table) {
        if (existing != none) {
            Symbol *s = &l->symbols[existing];
            s->import_module = text_of("env");
            s->import_name = name;
            s->has_import_module = true;
            s->has_import_name = true;
            l->known.function_table = existing;
        } else if (required) {
            function_table_import(l);
        }
        return;
    }
    if ((existing == none || !symbol_is_live(l, l->symbols[existing])) &&
        !l->options.export_table && !required)
        return;
    Table table = {};
    table.file = none;
    table.name = name;
    table.element_type = wasm::type_funcref;
    table.live = true;
    table.number = none;
    l->tables.push_back(table);
    uint32_t element = l->tables.size() - 1;
    l->synthetic_tables.push_back(element);
    bool inserted = false;
    uint32_t symbol = symbol_insert(l, name, &inserted);
    Symbol *s = &l->symbols[symbol];
    s->kind = wasm::SymbolKind::Table;
    s->flags = 0;
    if (!l->options.export_table)
        s->flags = wasm::symbol_hidden;
    s->state = Definition::Defined;
    s->file = none;
    s->chunk = none;
    s->element = element;
    s->value_type = wasm::type_funcref;
    s->referenced = true;
    s->force_export = l->options.export_table;
    s->has_import_name = false;
    s->has_import_module = false;
    l->known.function_table = symbol;
}

/* ---------------- output segments ---------------- */

namespace
{

Text output_segment_name(Link *l, const Chunk &c)
{
    if (c.flags & wasm::segment_tls)
        return text_of(".tdata");
    if (!l->options.merge_data_segments)
        return c.name;
    if (text_starts_with(c.name, ".text."))
        return text_of(".text");
    if (text_starts_with(c.name, ".data."))
        return text_of(".data");
    if (text_starts_with(c.name, ".bss."))
        return text_of(".bss");
    if (text_starts_with(c.name, ".rodata."))
        return text_of(".rodata");
    return c.name;
}

/* wasm-ld 24's order (23 had thread-local data after .data) */
int segment_rank(Text name)
{
    if (text_starts_with(name, ".tdata"))
        return 0;
    if (text_starts_with(name, ".rodata"))
        return 1;
    if (text_starts_with(name, ".data"))
        return 2;
    if (text_starts_with(name, ".bss"))
        return 4;
    return 3;
}

struct MergeString {
    const char *p;
    uint32_t n;
    uint64_t offset;
};

/* LLVM's StringTableBuilder order: by the characters from the end, larger
   first, a string before its own tails */
bool merge_string_before(const MergeString &a, const MergeString &b)
{
    uint32_t common_length = std::min(a.n, b.n);
    for (uint32_t i = 0; i < common_length; i++) {
        auto ca = static_cast<uint8_t>(a.p[a.n - 1 - i]);
        auto cb = static_cast<uint8_t>(b.p[b.n - 1 - i]);
        if (ca != cb)
            return ca > cb;
    }
    return a.n > b.n;
}

/* The strings of `members` once each, tails shared, as the contents of
   `merged`; every live piece learns where its string went. */
void strings_merge(Link *l, uint32_t merged,
                   const common::vector<uint32_t> &members)
{
    common::vector<MergeString> strings = {};
    common::unordered_map<common::StringKey, uint32_t> index = {};
    for (uint32_t member : members) {
        const Chunk &c = l->chunks[member];
        for (uint32_t i = 0; i < c.piece_count; i++) {
            const Piece &piece = l->pieces[c.pieces + i];
            if (!piece.live)
                continue;
            const char *text = static_cast<const char *>(
                static_cast<const void *>(c.data + piece.input_offset));
            if (index
                    .try_emplace(common::string_key(text, piece.size),
                                 strings.size())
                    .second)
                strings.push_back({.p = text, .n = piece.size, .offset = 0});
        }
    }
    common::vector<uint32_t> order = {};
    for (uint32_t i = 0; i < strings.size(); i++)
        order.push_back(i);
    std::sort(order.begin(), order.end(), [&strings](uint32_t a, uint32_t b) {
        return merge_string_before(strings[a], strings[b]);
    });
    uint64_t size = 0;
    const MergeString *previous = nullptr;
    for (uint32_t i : order) {
        MergeString *s = &strings[i];
        if (previous && previous->n >= s->n &&
            !memcmp(previous->p + previous->n - s->n, s->p, s->n)) {
            s->offset = size - s->n;
            continue;
        }
        s->offset = size;
        size += s->n;
        previous = s;
    }
    auto *bytes = static_cast<uint8_t *>(l->memory.allocate_zeroed(size + 1));
    for (const MergeString &s : strings)
        memcpy(bytes + s.offset, s.p, s.n);
    for (uint32_t member : members) {
        Chunk *c = &l->chunks[member];
        c->parent = merged;
        for (uint32_t i = 0; i < c->piece_count; i++) {
            Piece *piece = &l->pieces[c->pieces + i];
            if (!piece->live)
                continue;
            const char *text = static_cast<const char *>(
                static_cast<const void *>(c->data + piece->input_offset));
            auto found = index.find(common::string_key(text, piece->size));
            piece->output_offset = strings[found->second].offset;
        }
    }
    Chunk *to = &l->chunks[merged];
    to->data = bytes;
    to->size = static_cast<uint32_t>(size);
    strings.release();
    order.release();
    index.release();
}

Chunk merged_chunk_new(ChunkKind kind, Text name, uint32_t alignment,
                       uint32_t flags, uint32_t output)
{
    Chunk c = {};
    c.kind = kind;
    c.file = none;
    c.name = name;
    c.debug_name = {.p = "", .n = 0};
    c.comdat = none;
    c.live = true;
    c.signature = none;
    c.index = none;
    c.table_index = none;
    c.alignment = alignment;
    c.flags = flags;
    c.merged = true;
    c.parent = none;
    c.output = output;
    c.section_index = none;
    return c;
}

/* wasm-ld's OutputSegment::finalizeInputSegments */
void segment_strings_merge(Link *l, uint32_t segment)
{
    common::vector<uint32_t> chunks = {};
    common::vector<uint32_t> merged = {};
    common::vector<uint32_t> old = l->segments[segment].chunks;
    for (uint32_t chunk : old) {
        Chunk c = l->chunks[chunk];
        if (!c.merge) {
            chunks.push_back(chunk);
            continue;
        }
        uint32_t to = none;
        for (uint32_t candidate : merged)
            if (l->chunks[candidate].flags == c.flags &&
                l->chunks[candidate].alignment == c.alignment)
                to = candidate;
        if (to == none) {
            to = chunk_add(l, merged_chunk_new(ChunkKind::Segment,
                                               l->segments[segment].name,
                                               c.alignment, c.flags, segment));
            merged.push_back(to);
            chunks.push_back(to);
        }
    }
    for (uint32_t to : merged) {
        common::vector<uint32_t> members = {};
        for (uint32_t chunk : old) {
            const Chunk &c = l->chunks[chunk];
            if (c.merge && c.flags == l->chunks[to].flags &&
                c.alignment == l->chunks[to].alignment)
                members.push_back(chunk);
        }
        strings_merge(l, to, members);
        members.release();
    }
    OutputSegment *s = &l->segments[segment];
    s->size = 0;
    for (uint32_t chunk : chunks) {
        Chunk *c = &l->chunks[chunk];
        s->size = common::valign_up(s->size, uint64_t{1} << c->alignment);
        c->output_offset = s->size;
        s->size += c->size;
    }
    old.release();
    merged.release();
    s->chunks = chunks;
}

void output_segments_create(Link *l)
{
    for (uint32_t file : l->objects) {
        for (uint32_t k = 0; k < l->files[file].segments.size(); k++) {
            uint32_t chunk = l->files[file].segments[k];
            Chunk c = l->chunks[chunk];
            if (!c.live)
                continue;
            Text name = output_segment_name(l, c);
            uint32_t segment = none;
            for (uint32_t i = 0; i < l->segments.size(); i++)
                if (text_equal(l->segments[i].name, name))
                    segment = i;
            if (segment == none) {
                OutputSegment s = {};
                s.name = name;
                s.passive = l->options.shared_memory;
                s.bss = text_starts_with(name, ".bss");
                s.tls = text_is(name, ".tdata");
                s.index = l->segments.size();
                l->segments.push_back(s);
                segment = l->segments.size() - 1;
            }
            OutputSegment *s = &l->segments[segment];
            s->alignment = std::max(s->alignment, c.alignment);
            s->chunks.push_back(chunk);
        }
    }
    /* thread-local data, read-only data, data, the rest, then what needs
       no bytes */
    std::sort(l->segments.begin(), l->segments.end(),
              [](const OutputSegment &a, const OutputSegment &b) {
                  int ra = segment_rank(a.name);
                  int rb = segment_rank(b.name);
                  if (ra != rb)
                      return ra < rb;
                  return a.index < b.index;
              });
    for (uint32_t i = 0; i < l->segments.size(); i++) {
        l->segments[i].index = i;
        for (uint32_t chunk : l->segments[i].chunks)
            l->chunks[chunk].output = i;
        segment_strings_merge(l, i);
    }
}

bool name_is_c_identifier(Text name)
{
    if (!name.n)
        return false;
    for (uint32_t i = 0; i < name.n; i++) {
        char c = name.p[i];
        bool letter =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        bool digit = c >= '0' && c <= '9';
        if (!letter && (!digit || !i))
            return false;
    }
    return true;
}

void memory_lay_out(Link *l)
{
    const Options &o = l->options;
    Known *k = &l->known;
    uint64_t at = 0;
    const uint64_t page = wasm::page_size;
    auto stack_place = [&]() {
        if (o.is_pic)
            return; /* the program's */
        at = common::valign_up(at, 16);
        data_set(l, k->stack_low, at);
        if (o.stack_size != common::valign_up(o.stack_size, 16))
            error(l, "stack size must be 16-byte aligned");
        at += o.stack_size;
        data_set(l, k->stack_high, at);
        global_set(l, k->stack_pointer, at);
    };
    if (o.stack_first) {
        stack_place();
        if (o.global_base) {
            if (o.global_base < at)
                error(l, "--global-base cannot be less than stack size when "
                         "--stack-first is used");
            at = o.global_base;
        }
    } else {
        at = o.global_base;
    }
    data_set(l, k->global_base, at);
    uint64_t data_start = at;
    bool rodata_seen = false;
    if (!l->options.shared_memory)
        global_set(l, k->tls_base, data_start);
    data_set(l, k->dso_handle, data_start);
    global_set(l, k->memory_base, 0);
    data_set(l, k->first_page_end, page);
    for (uint32_t i = 0; i < l->segments.size(); i++) {
        OutputSegment *s = &l->segments[i];
        l->static_alignment = std::max(l->static_alignment, s->alignment);
        at = common::valign_up(at, uint64_t{1} << s->alignment);
        s->start = at;
        at += s->size;
        if (text_starts_with(s->name, ".rodata")) {
            if (!rodata_seen)
                data_set(l, k->rodata_start, s->start);
            rodata_seen = true;
            data_set(l, k->rodata_end, at);
        }
        if (s->tls) {
            global_set(l, k->tls_size, s->size);
            global_set(l, k->tls_align, uint64_t{1} << s->alignment);
            if (!o.shared_memory)
                global_set(l, k->tls_base, s->start);
        }
    }
    bool passive = false;
    for (const OutputSegment &s : l->segments)
        passive = passive || segment_needs_passive_init(l, s);
    if (o.shared_memory && passive) {
        at = common::valign_up(at, 4);
        bool inserted = false;
        k->init_memory_flag =
            symbol_insert(l, text_of("__wasm_init_memory_flag"), &inserted);
        data_define(l, k->init_memory_flag, at);
        l->symbols[k->init_memory_flag].referenced = true;
        at += 4;
    }
    data_set(l, k->data_end, at);
    if (o.is_pic)
        l->static_size = at - data_start;
    if (!o.stack_first)
        stack_place();
    if (k->heap_base != none) {
        at = common::valign_up(at, 16);
        data_set(l, k->heap_base, at);
    }
    uint64_t limit = uint64_t{1} << 32;
    if (o.is_64)
        limit = uint64_t{1} << 34;
    if (o.initial_heap) {
        if (o.initial_heap != common::valign_up(o.initial_heap, page))
            error(l, "initial heap must be %llu-byte aligned",
                  static_cast<unsigned long long>(page));
        if (at > limit || o.initial_heap > limit - at)
            error(l, "initial heap too large, cannot be greater than %llu",
                  static_cast<unsigned long long>(limit - at));
        at += o.initial_heap;
    }
    if (o.initial_memory) {
        if (o.initial_memory != common::valign_up(o.initial_memory, page))
            error(l, "initial memory must be %llu-byte aligned",
                  static_cast<unsigned long long>(page));
        if (at > o.initial_memory)
            error(l, "initial memory too small, %llu bytes needed",
                  static_cast<unsigned long long>(at));
        if (o.initial_memory > limit)
            error(l, "initial memory too large, cannot be greater than %llu",
                  static_cast<unsigned long long>(limit));
        at = o.initial_memory;
    }
    at = common::valign_up(at, page);
    l->memory_pages = at / page;
    data_set(l, k->heap_end, at);
    uint64_t maximum = 0;
    if (o.max_memory) {
        if (o.max_memory != common::valign_up(o.max_memory, page))
            error(l, "maximum memory must be %llu-byte aligned",
                  static_cast<unsigned long long>(page));
        if (at > o.max_memory)
            error(l, "maximum memory too small, %llu bytes needed",
                  static_cast<unsigned long long>(at));
        if (o.max_memory > limit)
            error(l, "maximum memory too large, cannot be greater than %llu",
                  static_cast<unsigned long long>(limit));
        maximum = o.max_memory;
    } else if (o.no_growable_memory) {
        maximum = at;
    }
    if (o.shared_memory && !maximum && o.is_pic)
        maximum = limit;
    else if (o.shared_memory && !maximum)
        maximum = at;
    l->max_memory_pages = maximum / page;
    /* __start_NAME and __stop_NAME of a segment, where they are named */
    for (uint32_t i = 0; i < l->segments.size(); i++) {
        OutputSegment s = l->segments[i];
        if (!name_is_c_identifier(s.name))
            continue;
        optional_data_create(
            l, text_format(l, "__start_%.*s", text_length(s.name), s.name.p),
            s.start);
        optional_data_create(
            l, text_format(l, "__stop_%.*s", text_length(s.name), s.name.p),
            s.start + s.size);
    }
}

/* A constant expression without extended-const holds __memory_base alone:
   the segments that the loader fills become one (wasm-ld's
   combineActiveOutputSegments). */
void segments_combine(Link *l)
{
    auto is_active = [l](const OutputSegment &s) {
        return segment_in_data_section(l, s) && !s.passive;
    };
    uint32_t active = 0;
    for (const OutputSegment &s : l->segments)
        if (is_active(s))
            active++;
    if (active < 2)
        return;
    common::vector<OutputSegment> segments = {};
    segments.push_back({.name = text_of(".data")});
    bool first = true;
    for (OutputSegment &s : l->segments) {
        if (!is_active(s)) {
            segments.push_back(s);
            continue;
        }
        OutputSegment *to = &segments[0];
        if (first)
            to->start = s.start;
        first = false;
        for (uint32_t chunk : s.chunks) {
            l->chunks[chunk].output_offset += s.start - to->start;
            to->chunks.push_back(chunk);
        }
        to->alignment = std::max(to->alignment, s.alignment);
        to->size = s.start + s.size - to->start;
        s.chunks.release();
    }
    l->segments.release();
    l->segments = segments;
    for (uint32_t i = 0; i < l->segments.size(); i++) {
        l->segments[i].index = i;
        for (uint32_t chunk : l->segments[i].chunks)
            l->chunks[chunk].output = i;
    }
    /* (strings cut out of a chunk are in the merged one) */
    for (Chunk &c : l->chunks)
        if (c.kind == ChunkKind::Segment && c.merge && c.parent != none)
            c.output = l->chunks[c.parent].output;
}

/* ---------------- features ---------------- */

bool feature_allowed(Link *l, const char *name)
{
    return option_names(l->allowed_features, text_of(name));
}

void feature_allow(Link *l, Text name)
{
    if (!option_names(l->allowed_features, name))
        l->allowed_features.push_back(name);
}

/* the file that has `name` with `prefix`, or none */
uint32_t feature_file(Link *l, Text name, uint8_t prefix)
{
    for (uint32_t file : l->objects)
        for (const Feature &feature : l->files[file].features)
            if (feature.prefix == prefix && text_equal(feature.name, name))
                return file;
    return none;
}

void features_check(Link *l, bool infer)
{
    bool tls_used = false;
    for (uint32_t file : l->objects)
        for (uint32_t chunk : l->files[file].segments)
            tls_used =
                tls_used || (l->chunks[chunk].live &&
                             (l->chunks[chunk].flags & wasm::segment_tls));
    const std::array<const char *, 2> needed = {"atomics", "bulk-memory"};
    if (l->options.shared_memory) {
        uint32_t by = feature_file(l, text_of("shared-mem"), '-');
        if (by != none)
            error(l,
                  "--shared-memory is disallowed by %s because it was not "
                  "compiled with 'atomics' or 'bulk-memory' features.",
                  file_name(l, by));
        for (const char *feature : needed)
            if (!feature_allowed(l, feature))
                error(l,
                      "'%s' feature must be used in order to use shared "
                      "memory",
                      feature);
    }
    if (tls_used) {
        for (const char *feature : needed)
            if (!feature_allowed(l, feature))
                error(l,
                      "'%s' feature must be used in order to use "
                      "thread-local storage",
                      feature);
    }
    for (uint32_t file : l->objects) {
        for (uint32_t i = 0; i < l->files[file].features.size(); i++) {
            Feature feature = l->files[file].features[i];
            if (feature.prefix != '+')
                continue;
            if (!infer && !option_names(l->allowed_features, feature.name) &&
                feature_file(l, feature.name, '+') == file)
                error(l, "Target feature '%.*s' used by %s is not allowed.",
                      text_length(feature.name), feature.name.p,
                      file_name(l, file));
            uint32_t by = feature_file(l, feature.name, '-');
            if (by != none)
                error(l,
                      "Target feature '%.*s' used in %s is disallowed by %s. "
                      "Use --no-check-features to suppress.",
                      text_length(feature.name), feature.name.p,
                      file_name(l, file), file_name(l, by));
        }
    }
}

void features_populate(Link *l)
{
    if (l->options.is_pic)
        feature_allow(l, text_of("mutable-globals"));
    for (Text feature : l->options.extra_features)
        feature_allow(l, feature);
    bool infer = !l->options.has_features;
    for (Text feature : l->options.features)
        feature_allow(l, feature);
    if (infer) {
        for (uint32_t file : l->objects)
            for (const Feature &feature : l->files[file].features)
                if (feature.prefix == '+')
                    feature_allow(l, feature.name);
    }
    if (l->options.check_features)
        features_check(l, infer);
    /* zeros of an imported memory are not known to be there */
    if (l->options.import_memory && !feature_allowed(l, "bulk-memory"))
        l->emit_bss = true;
    l->extended_const = feature_allowed(l, "extended-const");
    std::sort(l->allowed_features.begin(), l->allowed_features.end(),
              [](const Text &a, const Text &b) {
                  uint32_t n = std::min(a.n, b.n);
                  int order = memcmp(a.p, b.p, n);
                  if (order)
                      return order < 0;
                  return a.n < b.n;
              });
}

/* ---------------- imports ---------------- */

bool should_import(Link *l, const Symbol &s)
{
    if (s.kind == wasm::SymbolKind::Data || s.kind == wasm::SymbolKind::None)
        return false;
    if (!symbol_is_live(l, s) || !s.used_in_object)
        return false;
    if (symbol_is_shared(s))
        return true;
    /* another module's definition may come before a weak one */
    if (l->options.shared && symbol_is_weak(s) && symbol_is_defined(s) &&
        !symbol_is_hidden(s))
        return true;
    if (!symbol_is_undefined(s))
        return false;
    if (symbol_is_weak(s) && !l->options.is_pic)
        return false;
    /* (its address comes from GOT.func) */
    if (l->options.is_pic && s.kind == wasm::SymbolKind::Function &&
        !s.called_directly)
        return false;
    if (l->options.is_pic || l->options.import_undefined ||
        l->options.unresolved == Unresolved::ImportDynamic)
        return true;
    if (option_names(l->options.allow_undefined, s.name))
        return true;
    return s.has_import_name || s.force_import;
}

Text import_module_of(const Symbol &s)
{
    if (s.has_import_module)
        return s.import_module;
    return text_of("env");
}

Text import_name_of(const Symbol &s)
{
    if (s.has_import_name)
        return s.import_name;
    return s.name;
}

void import_add(Link *l, uint32_t symbol)
{
    Symbol *s = &l->symbols[symbol];
    if (s->has_index)
        return;
    if ((s->kind == wasm::SymbolKind::Function ||
         s->kind == wasm::SymbolKind::Tag) &&
        s->signature == none) {
        error(l, "imported symbol without a signature: %.*s",
              text_length(s->name), s->name.p);
        return;
    }
    /* the same import under two names is one import */
    for (uint32_t other_id : l->imports) {
        const Symbol &other = l->symbols[other_id];
        if (other.kind != s->kind || other.signature != s->signature ||
            other.value_type != s->value_type ||
            other.is_mutable != s->is_mutable ||
            !text_equal(import_module_of(other), import_module_of(*s)) ||
            !text_equal(import_name_of(other), import_name_of(*s)))
            continue;
        s->index = other.index;
        s->has_index = true;
        return;
    }
    switch (s->kind) {
    case wasm::SymbolKind::Function:
        s->index = l->imported_functions++;
        break;
    case wasm::SymbolKind::Global:
        s->index = l->imported_globals++;
        break;
    case wasm::SymbolKind::Tag:
        s->index = l->imported_tags++;
        break;
    default:
        s->index = l->imported_tables++;
        break;
    }
    s->has_index = true;
    l->imports.push_back(symbol);
}

/* which functions a call instruction names; other uses take the address */
void direct_calls_mark(Link *l)
{
    for (uint32_t file : l->objects) {
        const File &f = l->files[file];
        for (uint32_t chunk : f.functions) {
            const Chunk &c = l->chunks[chunk];
            for (uint32_t i = 0; i < c.relocation_count; i++) {
                const Relocation &reloc = l->relocations[c.relocations + i];
                if (reloc.type == wasm::Reloc::FunctionIndexLeb)
                    l->symbols[f.symbols[reloc.index]].called_directly = true;
            }
        }
    }
}

void imports_calculate(Link *l)
{
    if (l->options.is_pic)
        direct_calls_mark(l);
    /* an imported function table is table 0: objects older than table
       numbers assume it */
    if (l->known.function_table != none &&
        should_import(l, l->symbols[l->known.function_table]))
        import_add(l, l->known.function_table);
    for (uint32_t i = 0; i < l->symbol_order.size(); i++) {
        uint32_t id = l->symbol_order[i];
        if (should_import(l, l->symbols[id]))
            import_add(l, id);
    }
}

/* ---------------- the relocation scan ---------------- */

bool allow_undefined(Link *l, const Symbol &s)
{
    if (s.has_import_name || s.force_import)
        return true;
    if (s.kind == wasm::SymbolKind::Function && l->options.import_undefined)
        return true;
    return option_names(l->options.allow_undefined, s.name);
}

void undefined_report(Link *l, uint32_t file, uint32_t symbol)
{
    Symbol s = l->symbols[symbol];
    if (allow_undefined(l, s))
        return;
    {
        Text shown = symbol_display(l, s.name);
        if (l->options.unresolved == Unresolved::Error)
            error(l, "%s: undefined symbol: %.*s", file_name(l, file),
                  text_length(shown), shown.p);
        else if (l->options.unresolved == Unresolved::Warn)
            warning(l, "%s: undefined symbol: %.*s", file_name(l, file),
                    text_length(shown), shown.p);
    }
    if (s.kind != wasm::SymbolKind::Function || s.stub != none ||
        l->options.unresolved == Unresolved::ImportDynamic ||
        s.signature == none)
        return;
    /* calls of it trap: one function a signature stands for all */
    uint32_t stub = none;
    for (uint32_t candidate : l->stub_functions)
        if (l->symbols[candidate].signature == s.signature)
            stub = candidate;
    if (stub == none) {
        Text name = text_of("undefined_stub");
        uint32_t chunk = unreachable_function_add(l, name, name, s.signature);
        l->chunks[chunk].live = true;
        Symbol stub_symbol = {};
        stub_symbol.name = name;
        stub_symbol.kind = wasm::SymbolKind::Function;
        stub_symbol.flags = wasm::symbol_hidden | wasm::symbol_local;
        stub_symbol.state = Definition::Defined;
        stub_symbol.file = none;
        stub_symbol.chunk = chunk;
        stub_symbol.element = none;
        stub_symbol.signature = s.signature;
        stub_symbol.local = true;
        stub_symbol.is_stub = true;
        stub_symbol.stub = none;
        stub_symbol.index = none;
        stub_symbol.table_index = none;
        stub_symbol.got_index = none;
        stub_symbol.lazy_file = none;
        stub = symbol_add_local(l, stub_symbol);
        l->stub_functions.push_back(stub);
    }
    l->symbols[symbol].stub = stub;
    l->symbols[symbol].is_stub = true;
}

/* whether another module may define what the symbol names: its address is
   then an imported global's value */
bool requires_got_import(Link *l, const Symbol &s)
{
    const Options &o = l->options;

    if (symbol_is_shared(s))
        return true;
    if (!o.is_pic && o.unresolved != Unresolved::ImportDynamic)
        return false;
    if (symbol_is_hidden(s) ||
        (s.flags & wasm::symbol_binding_mask) == wasm::symbol_local)
        return false;
    return !symbol_is_defined(s) || (o.shared && !o.symbolic);
}

void table_entry_add(Link *l, uint32_t id)
{
    Symbol *s = &l->symbols[id];
    if (table_index_of(l, *s) != none || s->is_stub)
        return;
    auto index =
        static_cast<uint32_t>(l->options.table_base + l->table_entries.size());
    if (symbol_is_defined(*s) && s->chunk != none)
        l->chunks[s->chunk].table_index = index;
    else
        s->table_index = index;
    l->table_entries.push_back(id);
}

/* a global that holds the address of the symbol: imported, or the module's */
void got_entry_add(Link *l, uint32_t id)
{
    Symbol *s = &l->symbols[id];
    if (s->got_index != none)
        return;
    if (requires_got_import(l, *s)) {
        s->got_index = l->imported_globals++;
        s->got_imported = true;
        /* (the loader may choose this module's: it must see it) */
        if (l->options.is_pic)
            s->force_export = true;
        l->got_imports.push_back(id);
        return;
    }
    s->got_index = 0;
    l->got_symbols.push_back(id);
    if (s->kind != wasm::SymbolKind::Function)
        return;
    if (l->known.function_table == none)
        function_table_resolve(l, true);
    table_entry_add(l, id);
}

/* a use of an address that only the loader knows */
void loaded_address_scan(Link *l, uint32_t file, const Relocation &reloc,
                         uint32_t id)
{
    const Symbol &s = l->symbols[id];
    if (!l->options.is_pic && !symbol_is_shared(s) &&
        (!symbol_is_undefined(s) ||
         l->options.unresolved != Unresolved::ImportDynamic))
        return;
    switch (reloc.type) {
    case wasm::Reloc::TableIndexSleb:
    case wasm::Reloc::TableIndexSleb64:
    case wasm::Reloc::MemoryAddrSleb:
    case wasm::Reloc::MemoryAddrLeb:
    case wasm::Reloc::MemoryAddrSleb64:
    case wasm::Reloc::MemoryAddrLeb64: {
        Text shown = symbol_display(l, s.name);
        error(l,
              "%s: relocation %s cannot be used against symbol `%.*s`; "
              "recompile with -fPIC",
              file_name(l, file), wasm::reloc_name(reloc.type),
              text_length(shown), shown.p);
        return;
    }
    case wasm::Reloc::TableIndexI32:
    case wasm::Reloc::TableIndexI64:
    case wasm::Reloc::MemoryAddrI32:
    case wasm::Reloc::MemoryAddrI64:
        /* (stored by __wasm_apply_data_relocs) */
        if (requires_got_import(l, s))
            got_entry_add(l, id);
        return;
    default:
        return;
    }
}

void chunk_scan(Link *l, uint32_t chunk)
{
    Chunk c = l->chunks[chunk];
    if (!c.live || c.discarded || c.file == none)
        return;
    for (uint32_t i = 0; i < c.relocation_count; i++) {
        Relocation reloc = l->relocations[c.relocations + i];
        if (reloc.type == wasm::Reloc::TypeIndexLeb) {
            File *f = &l->files[c.file];
            f->type_map[reloc.index] = type_register(l, f->types[reloc.index]);
            f->type_used[reloc.index] = 1;
            continue;
        }
        uint32_t id = l->files[c.file].symbols[reloc.index];
        Symbol *s = &l->symbols[id];
        switch (reloc.type) {
        case wasm::Reloc::TableIndexI32:
        case wasm::Reloc::TableIndexI64:
        case wasm::Reloc::TableIndexSleb:
        case wasm::Reloc::TableIndexSleb64:
        case wasm::Reloc::TableIndexRelSleb:
        case wasm::Reloc::TableIndexRelSleb64:
            if (!requires_got_import(l, *s))
                table_entry_add(l, id);
            break;
        case wasm::Reloc::GlobalIndexLeb:
        case wasm::Reloc::GlobalIndexI32:
            /* the address of data or of a function, held in a global */
            if (s->kind != wasm::SymbolKind::Global)
                got_entry_add(l, id);
            break;
        case wasm::Reloc::MemoryAddrTlsSleb:
        case wasm::Reloc::MemoryAddrTlsSleb64: {
            Text shown = symbol_display(l, s->name);
            s = &l->symbols[id];
            const char *type = "R_WASM_MEMORY_ADDR_TLS_SLEB";
            if (reloc.type == wasm::Reloc::MemoryAddrTlsSleb64)
                type = "R_WASM_MEMORY_ADDR_TLS_SLEB64";
            if (!symbol_is_defined(*s) && !symbol_is_shared(*s)) {
                error(l,
                      "%s: relocation %s cannot be used against an "
                      "undefined symbol `%.*s`",
                      file_name(l, c.file), type, text_length(shown), shown.p);
            } else if (l->options.shared_memory) {
                if (!(s->flags & wasm::symbol_tls))
                    error(l,
                          "%s: relocation %s cannot be used against "
                          "non-TLS symbol `%.*s`",
                          file_name(l, c.file), type, text_length(shown),
                          shown.p);
                else if (s->chunk != none &&
                         l->chunks[s->chunk].output != none &&
                         !l->segments[l->chunks[s->chunk].output].tls)
                    error(l,
                          "%s: relocation %s cannot be used against `%.*s` "
                          "in non-TLS section: %.*s",
                          file_name(l, c.file), type, text_length(shown),
                          shown.p,
                          text_length(
                              l->segments[l->chunks[s->chunk].output].name),
                          l->segments[l->chunks[s->chunk].output].name.p);
            }
            break;
        }
        default:
            break;
        }
        loaded_address_scan(l, c.file, reloc, id);
        s = &l->symbols[id];
        if ((symbol_is_undefined(*s) || symbol_is_shared(*s)) &&
            (reloc.type == wasm::Reloc::TableIndexRelSleb ||
             reloc.type == wasm::Reloc::TableIndexRelSleb64 ||
             reloc.type == wasm::Reloc::MemoryAddrRelSleb ||
             reloc.type == wasm::Reloc::MemoryAddrRelSleb64)) {
            Text shown = symbol_display(l, s->name);
            error(l,
                  "%s: relocation %s is not supported against an undefined "
                  "symbol `%.*s`",
                  file_name(l, c.file), wasm::reloc_name(reloc.type),
                  text_length(shown), shown.p);
            s = &l->symbols[id];
        }
        if (symbol_is_undefined(*s) && !symbol_is_weak(*s) &&
            s->state != Definition::Lazy)
            undefined_report(l, c.file, id);
    }
}

void relocations_scan(Link *l)
{
    for (uint32_t file : l->objects) {
        for (uint32_t i = 0; i < l->files[file].functions.size(); i++)
            chunk_scan(l, l->files[file].functions[i]);
        for (uint32_t i = 0; i < l->files[file].segments.size(); i++)
            chunk_scan(l, l->files[file].segments[i]);
        for (uint32_t i = 0; i < l->files[file].customs.size(); i++)
            chunk_scan(l, l->files[file].customs[i]);
    }
}

void function_table_finalize(Link *l)
{
    uint32_t table = l->known.function_table;
    if (table == none)
        return;
    if (should_import(l, l->symbols[table]))
        import_add(l, table);
    l->table_minimum = l->options.table_base + l->table_entries.size();
    l->table_maximum = 0;
    l->table_limit_flags = 0;
    if (symbol_is_defined(l->symbols[table]) && !l->options.growable_table) {
        l->table_limit_flags |= wasm::limits_has_max;
        l->table_maximum = l->table_minimum;
    }
    if (l->options.is_64)
        l->table_limit_flags |= wasm::limits_is_64;
    if (symbol_is_defined(l->symbols[table])) {
        Table *t = &l->tables[l->symbols[table].element];
        t->limit_flags = l->table_limit_flags;
        t->minimum = l->table_minimum;
        t->maximum = l->table_maximum;
    }
}

/* ---------------- the linker's own functions ---------------- */

void put(common::Buffer *b, uint8_t byte)
{
    common::buffer_append(b, &byte, 1);
}

void put_uleb(common::Buffer *b, uint64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_unsigned_store(scratch.data(), value);
    common::buffer_append(b, scratch.data(), n);
}

void put_sleb(common::Buffer *b, int64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_signed_store(scratch.data(), value);
    common::buffer_append(b, scratch.data(), n);
}

void put_i32_const(common::Buffer *b, int64_t value)
{
    put(b, wasm::op_i32_const);
    put_sleb(b, value);
}

void put_number_const(common::Buffer *b, bool is_64, uint64_t value)
{
    if (is_64) {
        put(b, wasm::op_i64_const);
        put_sleb(b, static_cast<int64_t>(value));
    } else {
        put(b, wasm::op_i32_const);
        put_sleb(b, static_cast<int32_t>(static_cast<uint32_t>(value)));
    }
}

void put_pointer_const(Link *l, common::Buffer *b, uint64_t value)
{
    put_number_const(b, l->options.is_64, value);
}

void put_memory_operand(common::Buffer *b)
{
    put_uleb(b, 2); /* aligned to 4 bytes */
    put_uleb(b, 0);
}

inline constexpr uint8_t op_block = 0x02;
inline constexpr uint8_t op_br = 0x0c;
inline constexpr uint8_t op_br_table = 0x0e;
inline constexpr uint8_t op_drop = 0x1a;
inline constexpr uint8_t op_local_get = 0x20;
inline constexpr uint8_t op_local_set = 0x21;
inline constexpr uint8_t op_local_tee = 0x22;
inline constexpr uint8_t op_i32_store = 0x36;
inline constexpr uint8_t op_i64_store = 0x37;
inline constexpr uint8_t op_i32_add = 0x6a;
inline constexpr uint8_t op_i64_add = 0x7c;
inline constexpr uint8_t op_misc_prefix = 0xfc;
inline constexpr uint8_t op_atomics_prefix = 0xfe;
inline constexpr uint8_t misc_memory_init = 0x08;
inline constexpr uint8_t misc_data_drop = 0x09;
inline constexpr uint8_t misc_memory_fill = 0x0b;
inline constexpr uint8_t atomic_notify = 0x00;
inline constexpr uint8_t atomic_wait32 = 0x01;
inline constexpr uint8_t atomic_store32 = 0x17;
inline constexpr uint8_t atomic_cmpxchg32 = 0x48;

uint32_t global_index_of(Link *l, uint32_t symbol)
{
    const Symbol &s = l->symbols[symbol];
    if (symbol_is_defined(s))
        return l->globals[s.element].index;
    return s.index;
}

void put_add(common::Buffer *b, bool is_64)
{
    if (is_64)
        put(b, op_i64_add);
    else
        put(b, op_i32_add);
}

void put_global_get(Link *l, common::Buffer *b, uint32_t symbol)
{
    put(b, wasm::op_global_get);
    put_uleb(b, global_index_of(l, symbol));
}

/* Instructions that store the addresses the chunk's data holds, where the
   loader decides them (wasm-ld's generateRelocationCode); whether there are
   any */
bool data_relocs_write(Link *l, uint32_t chunk, common::Buffer *b)
{
    const Known &k = l->known;
    const Chunk c = l->chunks[chunk];
    const bool in_tls = c.output != none && l->segments[c.output].tls;
    bool written = false;

    for (uint32_t i = 0; c.file != none && i < c.relocation_count; i++) {
        const Relocation reloc = l->relocations[c.relocations + i];
        if (reloc.type == wasm::Reloc::TypeIndexLeb)
            continue;
        const Symbol &s = l->symbols[l->files[c.file].symbols[reloc.index]];
        /* (the module's own globals are numbered after the data's code) */
        const bool in_global =
            s.got_imported || (s.got_index != none && s.got_index);
        if (!l->options.is_pic && !in_global)
            continue;
        const bool of_table = reloc.type == wasm::Reloc::TableIndexI32 ||
                              reloc.type == wasm::Reloc::TableIndexI64;
        const bool wide = reloc.type == wasm::Reloc::TableIndexI64 ||
                          reloc.type == wasm::Reloc::MemoryAddrI64;
        if (!of_table && !wide && reloc.type != wasm::Reloc::MemoryAddrI32) {
            error(l, "invalid runtime relocation type in data section: %s",
                  wasm::reloc_name(reloc.type));
            continue;
        }
        uint64_t at = chunk_address(l, chunk, reloc.offset);
        if (l->options.is_pic && l->options.shared_memory && in_tls)
            at = chunk_offset(l, chunk, reloc.offset);
        put_pointer_const(l, b, at);
        if (l->options.is_pic) {
            uint32_t base = k.memory_base;
            if (in_tls)
                base = k.tls_base;
            put_global_get(l, b, base);
            put_add(b, l->options.is_64);
        }
        if (in_global) {
            put(b, wasm::op_global_get);
            put_uleb(b, s.got_index);
            if (reloc.addend) {
                put_number_const(b, wide, static_cast<uint64_t>(reloc.addend));
                put_add(b, wide);
            }
        } else {
            uint32_t base = k.memory_base;
            if (of_table)
                base = k.table_base;
            else if (s.flags & wasm::symbol_tls)
                base = k.tls_base;
            put_global_get(l, b, base);
            put_number_const(b, wide, relocation_value(l, chunk, reloc));
            put_add(b, wide);
        }
        if (wide)
            put(b, op_i64_store);
        else
            put(b, op_i32_store);
        put_memory_operand(b);
        written = true;
    }
    return written;
}

/* __wasm_apply_data_relocs, which the loader calls before the constructors */
void data_relocs_function_create(Link *l)
{
    Known *k = &l->known;
    common::Buffer body = {};
    bool written = false;

    put_uleb(&body, 0);
    for (uint32_t i = 0; i < l->segments.size(); i++) {
        if (l->options.shared_memory && l->segments[i].tls)
            continue;
        for (uint32_t j = 0; j < l->segments[i].chunks.size(); j++)
            if (data_relocs_write(l, l->segments[i].chunks[j], &body))
                written = true;
    }
    if (written) {
        put(&body, wasm::op_end);
        k->apply_data_relocs =
            synthetic_function_add(l, "__wasm_apply_data_relocs",
                                   wasm::symbol_exported, null_signature(l));
        symbol_mark_live(l, k->apply_data_relocs);
        function_body_set(l, l->symbols[k->apply_data_relocs].chunk, body);
    }
    common::buffer_release(&body);
}

/* what each thread runs once it has its thread-local data */
void thread_functions_create(Link *l)
{
    Known *k = &l->known;
    /* a thread's copies of the addresses of its thread-local data */
    bool tls_globals = false;
    for (uint32_t id : l->got_symbols)
        tls_globals = tls_globals || (l->symbols[id].flags & wasm::symbol_tls);
    if (tls_globals) {
        k->apply_global_tls_relocs =
            synthetic_function_add(l, "__wasm_apply_global_tls_relocs",
                                   wasm::symbol_hidden, null_signature(l));
        symbol_mark_live(l, k->apply_global_tls_relocs);
        symbol_mark_live(l, k->tls_base);
    }
    bool tls_relocations = false;
    for (const OutputSegment &s : l->segments)
        for (uint32_t chunk : s.chunks)
            tls_relocations =
                tls_relocations || (s.tls && l->chunks[chunk].relocation_count);
    if (tls_relocations) {
        k->apply_tls_relocs =
            synthetic_function_add(l, "__wasm_apply_tls_relocs",
                                   wasm::symbol_hidden, null_signature(l));
        symbol_mark_live(l, k->apply_tls_relocs);
    }
    /* __wasm_init_tls sets __tls_base */
    if (symbol_is_live(l, l->symbols[k->init_tls]))
        symbol_mark_live(l, k->tls_base);
}

void synthetic_init_functions_create(Link *l)
{
    Known *k = &l->known;
    bool passive = false;
    data_relocs_function_create(l);
    for (const OutputSegment &s : l->segments)
        passive = passive || segment_needs_passive_init(l, s);
    if (passive) {
        k->init_memory = synthetic_function_add(
            l, "__wasm_init_memory", wasm::symbol_hidden, null_signature(l));
        symbol_mark_live(l, k->init_memory);
        if (l->options.shared_memory)
            symbol_mark_live(l, k->tls_base);
        k->start_function = k->init_memory;
    }
    if (l->options.shared_memory)
        thread_functions_create(l);
    /* the module's own globals of addresses, where a constant expression
       cannot add */
    bool globals = false;
    for (uint32_t id : l->got_symbols)
        globals = globals || !(l->symbols[id].flags & wasm::symbol_tls);
    if (!l->options.is_pic || l->extended_const || !globals)
        return;
    k->apply_global_relocs =
        synthetic_function_add(l, "__wasm_apply_global_relocs",
                               wasm::symbol_hidden, null_signature(l));
    symbol_mark_live(l, k->apply_global_relocs);
    k->start_function = k->apply_global_relocs;
    if (k->init_memory == none)
        return;
    k->start_function = synthetic_function_add(
        l, "__wasm_start", wasm::symbol_hidden, null_signature(l));
    symbol_mark_live(l, k->start_function);
}

void function_add(Link *l, uint32_t chunk)
{
    Chunk *c = &l->chunks[chunk];
    if (!c->live || c->index != none)
        return;
    c->index = l->imported_functions + l->functions.size();
    l->functions.push_back(chunk);
}

void indexes_assign(Link *l)
{
    for (uint32_t i = 0; i < l->synthetic_functions.size(); i++)
        function_add(l, l->synthetic_functions[i]);
    for (uint32_t file : l->objects)
        for (uint32_t chunk : l->files[file].functions)
            function_add(l, chunk);
    auto global_take = [l](uint32_t global) {
        Global *g = &l->globals[global];
        if (!g->live)
            return;
        g->index = l->imported_globals + l->output_globals.size();
        l->output_globals.push_back(global);
    };
    for (uint32_t global : l->synthetic_globals)
        global_take(global);
    for (uint32_t file : l->objects)
        for (uint32_t global : l->files[file].globals)
            global_take(global);
    for (uint32_t i = 0; i < l->got_symbols.size(); i++)
        l->symbols[l->got_symbols[i]].got_index =
            l->imported_globals + l->output_globals.size() + i;
    for (uint32_t file : l->objects) {
        for (uint32_t tag : l->files[file].tags) {
            Tag *t = &l->tags[tag];
            if (!t->live)
                continue;
            t->index = l->imported_tags + l->output_tags.size();
            l->output_tags.push_back(tag);
        }
    }
    for (uint32_t file : l->objects)
        for (uint32_t table : l->files[file].tables)
            if (l->tables[table].live)
                l->output_tables.push_back(table);
    for (uint32_t table : l->synthetic_tables) {
        if (!l->tables[table].live)
            continue;
        /* objects older than table numbers call through table 0 */
        if (l->legacy_function_table)
            l->output_tables.insert(l->output_tables.begin(), table);
        else
            l->output_tables.push_back(table);
    }
    for (uint32_t i = 0; i < l->output_tables.size(); i++)
        l->tables[l->output_tables[i]].number = l->imported_tables + i;
}

void init_functions_calculate(Link *l)
{
    if (!symbol_is_live(l, l->symbols[l->known.call_ctors]))
        return;
    for (uint32_t file : l->objects) {
        for (uint32_t i = 0; i < l->files[file].init_functions.size(); i++) {
            InitFunction init = l->files[file].init_functions[i];
            uint32_t id = l->files[file].symbols[init.symbol];
            Symbol s = l->symbols[id];
            if (symbol_is_discarded(l, s) || !symbol_is_live(l, s) ||
                !symbol_is_defined(s))
                continue;
            if (s.signature != none && l->signatures[s.signature].parameters) {
                Text shown = symbol_display(l, s.name);
                error(l, "constructor functions cannot take arguments: %.*s",
                      text_length(shown), shown.p);
            }
            l->init_functions.push_back({.priority = init.priority,
                                         .symbol = id,
                                         .order = l->init_functions.size()});
        }
    }
    std::sort(l->init_functions.begin(), l->init_functions.end(),
              [](const InitFunction &a, const InitFunction &b) {
                  if (a.priority != b.priority)
                      return a.priority < b.priority;
                  return a.order < b.order;
              });
}

/* wasm-ld's createInitMemoryFunction: the passive segments copied in once,
   by the first thread to come, the others waiting for it */
void init_memory_function_write(Link *l)
{
    Known *k = &l->known;
    if (k->init_memory == none)
        return;
    bool shared = l->options.shared_memory;
    uint64_t flag = 0;
    if (shared && k->init_memory_flag != none)
        flag = l->symbols[k->init_memory_flag].value;
    common::Buffer body = {};
    common::Buffer *b = &body;
    const bool pic = l->options.is_pic;
    /* a module whose addresses are no constants keeps two of them */
    constexpr uint32_t flag_local = 0;
    constexpr uint32_t tls_local = 1;
    if (pic && shared) {
        put_uleb(b, 1);
        put_uleb(b, 2);
        put(b, pointer_type(l));
    } else {
        put_uleb(b, 0);
    }
    auto put_flag_address = [&]() {
        if (pic) {
            put(b, op_local_get);
            put_uleb(b, flag_local);
        } else {
            put_pointer_const(l, b, flag);
        }
    };
    if (shared && pic) {
        put_global_get(l, b, k->memory_base);
        put_pointer_const(l, b, flag);
        put_add(b, l->options.is_64);
        put(b, op_local_set);
        put_uleb(b, flag_local);
    }
    if (shared) {
        for (int i = 0; i < 3; i++) {
            put(b, op_block);
            put(b, wasm::type_void);
        }
        put_flag_address();
        put_i32_const(b, 0);
        put_i32_const(b, 1);
        put(b, op_atomics_prefix);
        put_uleb(b, atomic_cmpxchg32);
        put_memory_operand(b);
        put(b, op_br_table);
        put_uleb(b, 2);
        put_uleb(b, 0);
        put_uleb(b, 1);
        put_uleb(b, 2);
        put(b, wasm::op_end);
    }
    for (const OutputSegment &s : l->segments) {
        if (!segment_needs_passive_init(l, s))
            continue;
        put_pointer_const(l, b, s.start);
        if (pic) {
            put_global_get(l, b, k->memory_base);
            put_add(b, l->options.is_64);
        }
        if (shared && s.tls) {
            /* the first thread uses the segment itself as its copy */
            if (pic) {
                put(b, op_local_tee);
                put_uleb(b, tls_local);
            } else {
                put_pointer_const(l, b, s.start);
            }
            put(b, wasm::op_global_set);
            put_uleb(b, global_index_of(l, k->tls_base));
            if (pic) {
                put(b, op_local_get);
                put_uleb(b, tls_local);
            }
        }
        put_i32_const(b, 0);
        if (s.bss) {
            put_pointer_const(l, b, s.size);
            put(b, op_misc_prefix);
            put_uleb(b, misc_memory_fill);
            put(b, 0);
        } else {
            put_i32_const(b, static_cast<int64_t>(s.size));
            put(b, op_misc_prefix);
            put_uleb(b, misc_memory_init);
            put_uleb(b, s.index);
            put(b, 0);
        }
    }
    if (shared) {
        put_flag_address();
        put_i32_const(b, 2);
        put(b, op_atomics_prefix);
        put_uleb(b, atomic_store32);
        put_memory_operand(b);
        put_flag_address();
        put_i32_const(b, -1);
        put(b, op_atomics_prefix);
        put_uleb(b, atomic_notify);
        put_memory_operand(b);
        put(b, op_drop);
        put(b, op_br);
        put_uleb(b, 1);
        put(b, wasm::op_end);
        put_flag_address();
        put_i32_const(b, 1);
        put(b, wasm::op_i64_const);
        put_sleb(b, -1);
        put(b, op_atomics_prefix);
        put_uleb(b, atomic_wait32);
        put_memory_operand(b);
        put(b, op_drop);
        put(b, wasm::op_end);
        /* (a thread's TLS is copied from its segment later) */
        for (const OutputSegment &s : l->segments) {
            if (!segment_needs_passive_init(l, s) || s.bss || s.tls)
                continue;
            put(b, op_misc_prefix);
            put_uleb(b, misc_data_drop);
            put_uleb(b, s.index);
        }
    }
    put(b, wasm::op_end);
    function_body_set(l, l->symbols[k->init_memory].chunk, body);
    common::buffer_release(&body);
}

void call_ctors_function_write(Link *l)
{
    const Symbol &ctors = l->symbols[l->known.call_ctors];
    if (!symbol_is_live(l, ctors))
        return;
    common::Buffer body = {};
    put_uleb(&body, 0);
    for (const InitFunction &init : l->init_functions) {
        const Symbol &s = l->symbols[init.symbol];
        put(&body, wasm::op_call);
        put_uleb(&body, function_index_of(l, s));
        uint32_t results = 0;
        if (s.signature != none)
            results = l->signatures[s.signature].results;
        for (uint32_t i = 0; i < results; i++)
            put(&body, op_drop);
    }
    put(&body, wasm::op_end);
    function_body_set(l, ctors.chunk, body);
    common::buffer_release(&body);
}

/* A module with constructors that nothing calls is a command: each export
   runs them first (wasm-ld's createCommandExportWrappers). */
void command_export_wrappers_create(Link *l)
{
    Known *k = &l->known;
    const Symbol &ctors = l->symbols[k->call_ctors];
    if (l->options.is_pic || ctors.used_in_object ||
        symbol_is_exported(l, ctors))
        return;
    if (l->init_functions.empty() && k->call_dtors == none)
        return;
    common::vector<uint32_t> wrap = {};
    for (uint32_t id : l->symbol_order) {
        const Symbol &s = l->symbols[id];
        if (symbol_is_exported(l, s) && s.kind == wasm::SymbolKind::Function &&
            s.chunk != none)
            wrap.push_back(id);
    }
    for (uint32_t id : wrap) {
        Symbol s = l->symbols[id];
        Text name = text_format(l, "%.*s.command_export", text_length(s.name),
                                s.name.p);
        uint32_t flags =
            (s.flags | wasm::symbol_exported) & ~wasm::symbol_hidden;
        uint32_t wrapper =
            synthetic_function_add(l, name.p, flags, s.signature);
        uint32_t chunk = l->symbols[wrapper].chunk;
        Chunk *c = &l->chunks[chunk];
        c->name = name;
        c->has_export_name = true;
        c->export_name = s.name;
        if (l->chunks[s.chunk].has_export_name)
            c->export_name = l->chunks[s.chunk].export_name;
        c->live = true;
        l->symbols[wrapper].name = name;
        l->symbols[wrapper].force_export = s.force_export;
        l->symbols[wrapper].referenced = true;
        Symbol *old = &l->symbols[id];
        old->flags =
            (old->flags | wasm::symbol_hidden) & ~wasm::symbol_exported;
        old->force_export = false;
        function_add(l, chunk);
        common::Buffer body = {};
        put_uleb(&body, 0);
        if (symbol_is_live(l, l->symbols[k->call_ctors])) {
            put(&body, wasm::op_call);
            put_uleb(&body, function_index_of(l, l->symbols[k->call_ctors]));
        }
        uint32_t parameters = 0;
        if (s.signature != none)
            parameters = l->signatures[s.signature].parameters;
        for (uint32_t i = 0; i < parameters; i++) {
            put(&body, op_local_get);
            put_uleb(&body, i);
        }
        put(&body, wasm::op_call);
        put_uleb(&body, function_index_of(l, l->symbols[id]));
        if (k->call_dtors != none) {
            put(&body, wasm::op_call);
            put_uleb(&body, function_index_of(l, l->symbols[k->call_dtors]));
        }
        put(&body, wasm::op_end);
        function_body_set(l, chunk, body);
        common::buffer_release(&body);
    }
    wrap.release();
}

void init_tls_function_write(Link *l)
{
    Known *k = &l->known;
    if (k->init_tls == none || !symbol_is_live(l, l->symbols[k->init_tls]))
        return;
    common::Buffer body = {};
    common::Buffer *b = &body;
    put_uleb(b, 0);
    for (const OutputSegment &s : l->segments) {
        if (!s.tls)
            continue;
        put(b, op_local_get);
        put_uleb(b, 0);
        put(b, wasm::op_global_set);
        put_uleb(b, global_index_of(l, k->tls_base));
        put(b, op_local_get);
        put_uleb(b, 0);
        put_i32_const(b, 0);
        put_i32_const(b, static_cast<int64_t>(s.size));
        put(b, op_misc_prefix);
        put_uleb(b, misc_memory_init);
        put_uleb(b, s.index);
        put(b, 0);
        break;
    }
    if (k->apply_tls_relocs != none) {
        put(b, wasm::op_call);
        put_uleb(b, function_index_of(l, l->symbols[k->apply_tls_relocs]));
    }
    if (k->apply_global_tls_relocs != none) {
        put(b, wasm::op_call);
        put_uleb(b,
                 function_index_of(l, l->symbols[k->apply_global_tls_relocs]));
    }
    put(b, wasm::op_end);
    function_body_set(l, l->symbols[k->init_tls].chunk, body);
    common::buffer_release(&body);
}

/* each GOT global of a thread-local symbol: __tls_base + its offset */
void apply_global_tls_relocs_function_write(Link *l)
{
    Known *k = &l->known;
    if (k->apply_global_tls_relocs == none)
        return;
    common::Buffer body = {};
    common::Buffer *b = &body;
    put_uleb(b, 0);
    for (uint32_t id : l->got_symbols) {
        const Symbol &s = l->symbols[id];
        if (!(s.flags & wasm::symbol_tls) || !symbol_is_defined(s))
            continue;
        put(b, wasm::op_global_get);
        put_uleb(b, global_index_of(l, k->tls_base));
        put_pointer_const(l, b, data_symbol_address(l, s));
        put_add(b, l->options.is_64);
        put(b, wasm::op_global_set);
        put_uleb(b, s.got_index);
    }
    put(b, wasm::op_end);
    function_body_set(l, l->symbols[k->apply_global_tls_relocs].chunk, body);
    common::buffer_release(&body);
}

void apply_tls_relocs_function_write(Link *l)
{
    if (l->known.apply_tls_relocs == none)
        return;
    common::Buffer body = {};
    put_uleb(&body, 0);
    for (uint32_t i = 0; i < l->segments.size(); i++)
        for (uint32_t j = 0;
             l->segments[i].tls && j < l->segments[i].chunks.size(); j++)
            data_relocs_write(l, l->segments[i].chunks[j], &body);
    put(&body, wasm::op_end);
    function_body_set(l, l->symbols[l->known.apply_tls_relocs].chunk, body);
    common::buffer_release(&body);
}

/* the module's own globals of addresses: a base and the place above it */
void apply_global_relocs_function_write(Link *l)
{
    const Known &k = l->known;
    if (k.apply_global_relocs == none)
        return;
    common::Buffer body = {};
    common::Buffer *b = &body;
    put_uleb(b, 0);
    for (uint32_t id : l->got_symbols) {
        const Symbol &s = l->symbols[id];
        if ((s.flags & wasm::symbol_tls) || !symbol_is_defined(s) || s.is_stub)
            continue;
        if (s.kind == wasm::SymbolKind::Function) {
            put_global_get(l, b, k.table_base);
            put_pointer_const(l, b, table_index_of(l, s));
        } else {
            put_global_get(l, b, k.memory_base);
            put_pointer_const(l, b, data_symbol_address(l, s));
        }
        put_add(b, l->options.is_64);
        put(b, wasm::op_global_set);
        put_uleb(b, s.got_index);
    }
    put(b, wasm::op_end);
    function_body_set(l, l->symbols[k.apply_global_relocs].chunk, body);
    common::buffer_release(&body);
}

void start_function_write(Link *l)
{
    const Known &k = l->known;
    if (k.apply_global_relocs == none || k.init_memory == none)
        return;
    common::Buffer body = {};
    put_uleb(&body, 0);
    for (uint32_t symbol : {k.apply_global_relocs, k.init_memory}) {
        put(&body, wasm::op_call);
        put_uleb(&body, function_index_of(l, l->symbols[symbol]));
    }
    put(&body, wasm::op_end);
    function_body_set(l, l->symbols[k.start_function].chunk, body);
    common::buffer_release(&body);
}

/* ---------------- types, exports ---------------- */

void types_calculate(Link *l)
{
    for (uint32_t file : l->objects) {
        File *f = &l->files[file];
        for (uint32_t i = 0; i < f->types.size(); i++)
            if (f->type_used[i])
                f->type_map[i] = type_register(l, f->types[i]);
    }
    for (uint32_t id : l->imports) {
        const Symbol &s = l->symbols[id];
        if (s.kind == wasm::SymbolKind::Function ||
            s.kind == wasm::SymbolKind::Tag)
            type_register(l, s.signature);
    }
    for (uint32_t chunk : l->functions)
        type_register(l, l->chunks[chunk].signature);
    for (uint32_t tag : l->output_tags)
        type_register(l, l->tags[tag].signature);
}

void exports_calculate(Link *l)
{
    if (l->options.export_memory)
        l->exports.push_back({.name = l->options.memory_export_name,
                              .kind = wasm::external_memory,
                              .index = 0});
    uint32_t global_index =
        l->imported_globals + l->output_globals.size() + l->got_symbols.size();
    for (uint32_t id : l->symbol_order) {
        const Symbol &s = l->symbols[id];
        if (!symbol_is_exported(l, s) || !symbol_is_live(l, s))
            continue;
        Export e = {.name = s.name, .kind = 0, .index = 0};
        switch (s.kind) {
        case wasm::SymbolKind::Function:
            if (l->chunks[s.chunk].has_export_name)
                e.name = l->chunks[s.chunk].export_name;
            e.kind = wasm::external_function;
            e.index = l->chunks[s.chunk].index;
            break;
        case wasm::SymbolKind::Global:
            /* (the linker's own mutable globals stay inside unless asked
               for by name) */
            if (l->globals[s.element].is_mutable && s.file == none &&
                !s.force_export && !feature_allowed(l, "mutable-globals"))
                continue;
            e.kind = wasm::external_global;
            e.index = l->globals[s.element].index;
            break;
        case wasm::SymbolKind::Tag:
            e.kind = wasm::external_tag;
            e.index = l->tags[s.element].index;
            break;
        case wasm::SymbolKind::Data:
            l->address_globals.push_back(id);
            e.kind = wasm::external_global;
            e.index = global_index++;
            break;
        case wasm::SymbolKind::Table:
            e.kind = wasm::external_table;
            e.index = l->tables[s.element].number;
            break;
        default:
            continue;
        }
        l->exports.push_back(e);
    }
}

} // namespace

bool segment_in_data_section(Link *l, const OutputSegment &s)
{
    return !s.bss || l->emit_bss;
}

bool segment_needs_passive_init(Link *l, const OutputSegment &s)
{
    if (l->options.import_memory && !segment_in_data_section(l, s))
        return true;
    return s.passive;
}

uint32_t type_register(Link *l, uint32_t signature)
{
    while (l->type_of_signature.size() < l->signatures.size())
        l->type_of_signature.push_back(none);
    if (l->type_of_signature[signature] == none) {
        l->type_of_signature[signature] = l->types.size();
        l->types.push_back(signature);
    }
    return l->type_of_signature[signature];
}

uint32_t type_index_of(Link *l, uint32_t signature)
{
    return type_register(l, signature);
}

uint64_t chunk_offset(Link *l, uint32_t chunk, uint64_t offset)
{
    const Chunk &c = l->chunks[chunk];
    if (!c.merge || c.parent == none || !c.piece_count)
        return c.output_offset + offset;
    /* the string that holds the offset, moved with it */
    uint32_t low = 0;
    uint32_t high = c.piece_count;
    while (high - low > 1) {
        uint32_t middle = low + (high - low) / 2;
        if (l->pieces[c.pieces + middle].input_offset <= offset)
            low = middle;
        else
            high = middle;
    }
    const Piece &piece = l->pieces[c.pieces + low];
    return l->chunks[c.parent].output_offset + piece.output_offset +
           (offset - piece.input_offset);
}

uint64_t chunk_address(Link *l, uint32_t chunk, uint64_t offset)
{
    const Chunk &c = l->chunks[chunk];
    uint64_t start = 0;
    if (c.output != none && c.kind == ChunkKind::Segment)
        start = l->segments[c.output].start;
    return start + chunk_offset(l, chunk, offset);
}

uint64_t data_symbol_address(Link *l, const Symbol &s)
{
    if (s.chunk == none)
        return s.value;
    /* a TLS symbol is where it is in its thread's block */
    if (s.flags & wasm::symbol_tls)
        return chunk_offset(l, s.chunk, s.value);
    return chunk_address(l, s.chunk, s.value);
}

uint32_t table_index_of(Link *l, const Symbol &s)
{
    if (symbol_is_defined(s) && s.chunk != none)
        return l->chunks[s.chunk].table_index;
    return s.table_index;
}

uint32_t function_index_of(Link *l, const Symbol &s)
{
    /* (a weak function of a shared module is called through its import) */
    if (symbol_is_defined(s) && s.chunk != none && !s.has_index)
        return l->chunks[s.chunk].index;
    if (s.stub != none)
        return l->chunks[l->symbols[s.stub].chunk].index;
    return s.index;
}

void custom_sections_calculate(Link *l)
{
    bool strip = l->options.strip_debug || l->options.strip_all;
    for (uint32_t file : l->objects) {
        for (uint32_t k = 0; k < l->files[file].customs.size(); k++) {
            uint32_t chunk = l->files[file].customs[k];
            Chunk c = l->chunks[chunk];
            if (c.discarded || !c.size)
                continue;
            if (text_is(c.name, ".llvmbc") || text_is(c.name, ".llvmcmd"))
                continue;
            if (strip && text_starts_with(c.name, ".debug_"))
                continue;
            uint32_t custom = none;
            for (uint32_t i = 0; i < l->customs.size(); i++)
                if (text_equal(l->customs[i].name, c.name))
                    custom = i;
            if (custom == none) {
                OutputCustom o = {};
                o.name = c.name;
                l->customs.push_back(o);
                custom = l->customs.size() - 1;
            }
            l->customs[custom].chunks.push_back(chunk);
            l->chunks[chunk].output = custom;
        }
    }
    for (uint32_t i = 0; i < l->customs.size(); i++) {
        common::vector<uint32_t> old = l->customs[i].chunks;
        common::vector<uint32_t> chunks = {};
        common::vector<uint32_t> members = {};
        uint32_t merged = none;
        for (uint32_t chunk : old) {
            if (!l->chunks[chunk].merge) {
                chunks.push_back(chunk);
                continue;
            }
            if (merged == none) {
                merged = chunk_add(
                    l, merged_chunk_new(ChunkKind::Custom, l->customs[i].name,
                                        0, wasm::segment_strings, i));
                chunks.push_back(merged);
            }
            members.push_back(chunk);
        }
        if (merged != none)
            strings_merge(l, merged, members);
        OutputCustom *o = &l->customs[i];
        o->size = 0;
        for (uint32_t chunk : chunks) {
            l->chunks[chunk].output_offset = o->size;
            o->size += l->chunks[chunk].size;
        }
        old.release();
        members.release();
        o->chunks = chunks;
    }
}

/* (__start_NAME and __stop_NAME are defined after the live symbols were
   marked: an option that exports one is its only use) */
static void exported_symbol_mark(Link *l, uint32_t symbol)
{
    Symbol *s = &l->symbols[symbol];
    s->force_export = true;
    if (s->chunk == none && s->element == none)
        s->referenced = true;
}

void layout_run(Link *l)
{
    Known *k = &l->known;
    global_set(l, k->table_base, l->options.table_base);
    output_segments_create(l);
    memory_lay_out(l);
    for (Text name : l->options.exports) {
        uint32_t symbol = symbol_find(l, name);
        if (symbol != none && symbol_is_defined(l->symbols[symbol]))
            exported_symbol_mark(l, symbol);
    }
    for (Text name : l->options.required_exports) {
        uint32_t symbol = symbol_find(l, name);
        if (symbol != none && symbol_is_defined(l->symbols[symbol]))
            continue;
        if (l->options.unresolved == Unresolved::Error)
            error(l, "symbol exported via --export not found: %.*s",
                  text_length(name), name.p);
        else if (l->options.unresolved == Unresolved::Warn)
            warning(l, "symbol exported via --export not found: %.*s",
                    text_length(name), name.p);
    }
    features_populate(l);
    if (l->errors)
        return;
    if (l->options.is_pic && !l->extended_const)
        segments_combine(l);
    imports_calculate(l);
    relocations_scan(l);
    function_table_finalize(l);
    synthetic_init_functions_create(l);
    indexes_assign(l);
    init_functions_calculate(l);
    if (l->errors)
        return;
    apply_global_relocs_function_write(l);
    init_memory_function_write(l);
    start_function_write(l);
    call_ctors_function_write(l);
    command_export_wrappers_create(l);
    apply_global_tls_relocs_function_write(l);
    apply_tls_relocs_function_write(l);
    init_tls_function_write(l);
    types_calculate(l);
    exports_calculate(l);
    custom_sections_calculate(l);
}

} // namespace ld::wasmlink
