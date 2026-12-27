/*
 * vlink's WebAssembly linker: the output module.  Relocations are applied
 * to copies of the live chunks (wasm-ld's ObjFile::calcNewValue) and the
 * sections are written in wasm-ld's order: type, import, function, table,
 * memory, tag, global, export, start, element, data count, code, data, the
 * custom sections, name, producers, target_features.
 */
#include <algorithm>
#include <array>
#include "common/bytes.h"
#include "wasm-linker-internal.h"

namespace ld::wasmlink
{

namespace
{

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

void put_text(common::Buffer *b, Text text)
{
    put_uleb(b, text.n);
    common::buffer_append(b, text.p, text.n);
}

void put_pointer_const(Link *l, common::Buffer *b, uint64_t value)
{
    if (l->options.is_64) {
        put(b, wasm::op_i64_const);
        put_sleb(b, static_cast<int64_t>(value));
    } else {
        put(b, wasm::op_i32_const);
        put_sleb(b, static_cast<int32_t>(static_cast<uint32_t>(value)));
    }
    put(b, wasm::op_end);
}

/* a constant expression: so far above __memory_base or __table_base; the
   place itself in a module at a known address */
void put_based_const(Link *l, common::Buffer *b, uint32_t base, uint64_t value)
{
    if (!l->options.is_pic) {
        put_pointer_const(l, b, value);
        return;
    }
    put(b, wasm::op_global_get);
    put_uleb(b, l->symbols[base].index);
    if (value) {
        /* (needs extended-const; without it `value` is 0) */
        if (l->options.is_64) {
            put(b, wasm::op_i64_const);
            put_sleb(b, static_cast<int64_t>(value));
            put(b, 0x7c); /* i64.add */
        } else {
            put(b, wasm::op_i32_const);
            put_sleb(b, static_cast<int32_t>(static_cast<uint32_t>(value)));
            put(b, 0x6a); /* i32.add */
        }
    }
    put(b, wasm::op_end);
}

void put_limits(common::Buffer *b, uint32_t flags, uint64_t minimum,
                uint64_t maximum)
{
    put_uleb(b, flags);
    put_uleb(b, minimum);
    if (flags & wasm::limits_has_max)
        put_uleb(b, maximum);
}

void section_emit(Link *l, wasm::SectionId id, const common::Buffer &body)
{
    put(&l->out, static_cast<uint8_t>(id));
    put_uleb(&l->out, body.n);
    common::buffer_append(&l->out, body.p, body.n);
}

void custom_emit(Link *l, Text name, const common::Buffer &body)
{
    put(&l->out, static_cast<uint8_t>(wasm::SectionId::Custom));
    put_uleb(&l->out, common::leb128_unsigned_length(name.n) + name.n + body.n);
    put_text(&l->out, name);
    common::buffer_append(&l->out, body.p, body.n);
}

void subsection_emit(common::Buffer *to, uint8_t id, const common::Buffer &body)
{
    put(to, id);
    put_uleb(to, body.n);
    common::buffer_append(to, body.p, body.n);
}

/* ---------------- relocations ---------------- */

/* what a relocation in a section of debug information gets when its symbol
   is gone */
uint64_t tombstone_of(const Chunk &c)
{
    if (c.kind != ChunkKind::Custom)
        return 0;
    if (text_starts_with(c.name, ".debug_ranges") ||
        text_starts_with(c.name, ".debug_loc"))
        return ~uint64_t{0} - 1;
    if (text_starts_with(c.name, ".debug_"))
        return ~uint64_t{0};
    return 0;
}

uint32_t element_index_of(Link *l, const Symbol &s)
{
    if (symbol_is_defined(s) && s.element != none) {
        switch (s.kind) {
        case wasm::SymbolKind::Global:
            return l->globals[s.element].index;
        case wasm::SymbolKind::Tag:
            return l->tags[s.element].index;
        case wasm::SymbolKind::Table:
            return l->tables[s.element].number;
        default:
            break;
        }
    }
    if (s.has_index)
        return s.index;
    return 0;
}

} // namespace

uint64_t relocation_value(Link *l, uint32_t chunk, const Relocation &reloc)
{
    const Chunk &c = l->chunks[chunk];
    const File &f = l->files[c.file];
    if (reloc.type == wasm::Reloc::TypeIndexLeb)
        return f.type_map[reloc.index];
    const Symbol &s = l->symbols[f.symbols[reloc.index]];
    uint64_t tombstone = tombstone_of(c);
    if (tombstone && !symbol_is_live(l, s))
        return tombstone;
    auto addend = static_cast<uint64_t>(reloc.addend);
    switch (reloc.type) {
    case wasm::Reloc::TableIndexI32:
    case wasm::Reloc::TableIndexI64:
    case wasm::Reloc::TableIndexSleb:
    case wasm::Reloc::TableIndexSleb64:
        if (table_index_of(l, s) == none)
            return 0;
        return table_index_of(l, s);
    case wasm::Reloc::TableIndexRelSleb:
    case wasm::Reloc::TableIndexRelSleb64:
        if (table_index_of(l, s) == none)
            return 0;
        return table_index_of(l, s) - l->options.table_base;
    case wasm::Reloc::MemoryAddrLeb:
    case wasm::Reloc::MemoryAddrLeb64:
    case wasm::Reloc::MemoryAddrSleb:
    case wasm::Reloc::MemoryAddrSleb64:
    case wasm::Reloc::MemoryAddrRelSleb:
    case wasm::Reloc::MemoryAddrRelSleb64:
    case wasm::Reloc::MemoryAddrI32:
    case wasm::Reloc::MemoryAddrI64:
        if (!symbol_is_defined(s))
            return 0;
        return data_symbol_address(l, s) + addend;
    case wasm::Reloc::MemoryAddrTlsSleb:
    case wasm::Reloc::MemoryAddrTlsSleb64:
        if (!symbol_is_defined(s))
            return 0;
        if (s.chunk == none)
            return s.value + addend;
        /* from the start of the thread's block */
        return chunk_offset(l, s.chunk, s.value) + addend;
    case wasm::Reloc::MemoryAddrLocrelI32:
        if (!symbol_is_defined(s))
            return 0;
        return data_symbol_address(l, s) + addend -
               chunk_address(l, chunk, reloc.offset);
    case wasm::Reloc::GlobalIndexLeb:
    case wasm::Reloc::GlobalIndexI32:
        if (s.kind != wasm::SymbolKind::Global)
            return s.got_index;
        return element_index_of(l, s);
    case wasm::Reloc::TagIndexLeb:
    case wasm::Reloc::TableNumberLeb:
        return element_index_of(l, s);
    case wasm::Reloc::FunctionIndexLeb:
    case wasm::Reloc::FunctionIndexI32: {
        uint32_t index = function_index_of(l, s);
        if (index == none)
            return 0;
        return index;
    }
    case wasm::Reloc::FunctionOffsetI32:
    case wasm::Reloc::FunctionOffsetI64: {
        if (!symbol_is_defined(s) || s.chunk == none) {
            if (tombstone)
                return tombstone;
            return addend;
        }
        const Chunk &function = l->chunks[s.chunk];
        return function.output_offset + function.code_offset + addend;
    }
    case wasm::Reloc::SectionOffsetI32:
        return chunk_offset(l, s.chunk, addend);
    default:
        return 0;
    }
}

namespace
{

/* the chunk's bytes at `to`, relocated */
void chunk_write(Link *l, uint32_t chunk, uint8_t *to)
{
    const Chunk &c = l->chunks[chunk];
    if (c.size)
        memcpy(to, c.data, c.size);
    if (c.file == none)
        return;
    for (uint32_t i = 0; i < c.relocation_count; i++) {
        const Relocation &reloc = l->relocations[c.relocations + i];
        uint64_t value = relocation_value(l, chunk, reloc);
        uint8_t *at = to + reloc.offset;
        switch (wasm::reloc_field(reloc.type)) {
        case wasm::RelocField::Leb5:
            common::leb128_unsigned_store_padded(
                at, static_cast<uint32_t>(value), 5);
            break;
        case wasm::RelocField::Sleb5:
            common::leb128_signed_store_padded(
                at, static_cast<int32_t>(static_cast<uint32_t>(value)), 5);
            break;
        case wasm::RelocField::Leb10:
            common::leb128_unsigned_store_padded(at, value, 10);
            break;
        case wasm::RelocField::Sleb10:
            common::leb128_signed_store_padded(at, static_cast<int64_t>(value),
                                               10);
            break;
        case wasm::RelocField::I32:
            common::bytes_store(at, static_cast<uint32_t>(value), 4);
            break;
        case wasm::RelocField::I64:
            common::bytes_store(at, value, 8);
            break;
        }
    }
}

/* ---------------- sections ---------------- */

uint32_t memory_flags(Link *l)
{
    uint32_t flags = 0;
    if (l->max_memory_pages)
        flags |= wasm::limits_has_max;
    if (l->options.shared_memory)
        flags |= wasm::limits_shared;
    if (l->options.is_64)
        flags |= wasm::limits_is_64;
    return flags;
}

/* "dylink.0", the first section: what the loader has to know
   (tool-conventions, DynamicLinking.md) */
void dylink_section_write(Link *l)
{
    if (!l->options.is_pic && l->shared_files.empty() &&
        l->options.unresolved != Unresolved::ImportDynamic)
        return;
    common::Buffer b = {};
    common::Buffer part = {};
    put_uleb(&part, l->static_size);
    put_uleb(&part, l->static_alignment);
    put_uleb(&part, l->table_entries.size());
    put_uleb(&part, 0);
    subsection_emit(&b, 1, part);
    if (!l->shared_files.empty()) {
        part.n = 0;
        put_uleb(&part, l->shared_files.size());
        for (uint32_t file : l->shared_files) {
            Text name = l->files[file].name;
            for (uint32_t i = name.n; i; i--)
                if (name.p[i - 1] == '/') {
                    name.p += i;
                    name.n -= i;
                    break;
                }
            put_text(&part, name);
        }
        subsection_emit(&b, 2, part);
    }
    /* thread-local exports, whose value is above __tls_base, and weak
       imports, which may stay undefined */
    common::Buffer exported = {};
    common::Buffer imported = {};
    uint32_t export_count = 0;
    uint32_t import_count = 0;
    for (uint32_t id : l->symbol_order) {
        const Symbol &s = l->symbols[id];
        if (!symbol_is_live(l, s))
            continue;
        if (s.kind == wasm::SymbolKind::Data && symbol_is_exported(l, s) &&
            (s.flags & wasm::symbol_tls)) {
            put_text(&exported, s.name);
            put_uleb(&exported, s.flags);
            export_count++;
        }
        if (symbol_is_undefined(s) && symbol_is_weak(s)) {
            Text module = text_of("env");
            Text name = s.name;
            if (s.has_import_module)
                module = s.import_module;
            if (s.has_import_name)
                name = s.import_name;
            put_text(&imported, module);
            put_text(&imported, name);
            put_uleb(&imported, s.flags);
            import_count++;
        }
    }
    if (export_count) {
        part.n = 0;
        put_uleb(&part, export_count);
        common::buffer_append(&part, exported.p, exported.n);
        subsection_emit(&b, 3, part);
    }
    if (import_count) {
        part.n = 0;
        put_uleb(&part, import_count);
        common::buffer_append(&part, imported.p, imported.n);
        subsection_emit(&b, 4, part);
    }
    if (!l->options.runtime_paths.empty()) {
        part.n = 0;
        put_uleb(&part, l->options.runtime_paths.size());
        for (const Text &path : l->options.runtime_paths)
            put_text(&part, path);
        subsection_emit(&b, 5, part);
    }
    custom_emit(l, text_of("dylink.0"), b);
    common::buffer_release(&imported);
    common::buffer_release(&exported);
    common::buffer_release(&part);
    common::buffer_release(&b);
}

void type_section_write(Link *l)
{
    if (l->types.empty())
        return;
    common::Buffer b = {};
    put_uleb(&b, l->types.size());
    for (uint32_t signature : l->types) {
        const Signature &s = l->signatures[signature];
        const uint8_t *types = l->signature_types.data() + s.at;
        put(&b, wasm::type_func);
        put_uleb(&b, s.parameters);
        common::buffer_append(&b, types, s.parameters);
        put_uleb(&b, s.results);
        common::buffer_append(&b, types + s.parameters, s.results);
    }
    section_emit(l, wasm::SectionId::Type, b);
    common::buffer_release(&b);
}

void import_section_write(Link *l)
{
    uint32_t count = l->imports.size() + l->got_imports.size();
    if (l->options.import_memory)
        count++;
    if (!count)
        return;
    common::Buffer b = {};
    put_uleb(&b, count);
    if (l->options.import_memory) {
        put_text(&b, l->options.memory_import_module);
        put_text(&b, l->options.memory_import_name);
        put(&b, wasm::external_memory);
        put_limits(&b, memory_flags(l), l->memory_pages, l->max_memory_pages);
    }
    for (uint32_t id : l->imports) {
        const Symbol &s = l->symbols[id];
        Text module = text_of("env");
        if (s.has_import_module)
            module = s.import_module;
        Text name = s.name;
        if (s.has_import_name)
            name = s.import_name;
        put_text(&b, module);
        put_text(&b, name);
        switch (s.kind) {
        case wasm::SymbolKind::Function:
            put(&b, wasm::external_function);
            put_uleb(&b, type_index_of(l, s.signature));
            break;
        case wasm::SymbolKind::Global:
            put(&b, wasm::external_global);
            put(&b, s.value_type);
            put(&b, static_cast<uint8_t>(s.is_mutable));
            break;
        case wasm::SymbolKind::Tag:
            put(&b, wasm::external_tag);
            put(&b, 0);
            put_uleb(&b, type_index_of(l, s.signature));
            break;
        default: {
            put(&b, wasm::external_table);
            uint8_t type = s.value_type;
            if (!type)
                type = wasm::type_funcref;
            put(&b, type);
            uint64_t minimum = 0;
            uint32_t flags = 0;
            if (id == l->known.function_table) {
                minimum = l->table_minimum;
                flags = l->table_limit_flags;
            }
            put_limits(&b, flags, minimum, 0);
            break;
        }
        }
    }
    for (uint32_t id : l->got_imports) {
        const Symbol &s = l->symbols[id];
        const char *module = "GOT.mem";
        if (s.kind == wasm::SymbolKind::Function)
            module = "GOT.func";
        put_text(&b, text_of(module));
        put_text(&b, s.name);
        put(&b, wasm::external_global);
        if (l->options.is_64)
            put(&b, wasm::type_i64);
        else
            put(&b, wasm::type_i32);
        put(&b, 1); /* mutable: the loader sets it once it knows */
    }
    section_emit(l, wasm::SectionId::Import, b);
    common::buffer_release(&b);
}

void function_section_write(Link *l)
{
    if (l->functions.empty())
        return;
    common::Buffer b = {};
    put_uleb(&b, l->functions.size());
    for (uint32_t chunk : l->functions)
        put_uleb(&b, type_index_of(l, l->chunks[chunk].signature));
    section_emit(l, wasm::SectionId::Function, b);
    common::buffer_release(&b);
}

void table_section_write(Link *l)
{
    if (l->output_tables.empty())
        return;
    common::Buffer b = {};
    put_uleb(&b, l->output_tables.size());
    for (uint32_t table : l->output_tables) {
        const Table &t = l->tables[table];
        put(&b, t.element_type);
        put_limits(&b, t.limit_flags, t.minimum, t.maximum);
    }
    section_emit(l, wasm::SectionId::Table, b);
    common::buffer_release(&b);
}

void memory_section_write(Link *l)
{
    if (l->options.import_memory)
        return;
    common::Buffer b = {};
    put_uleb(&b, 1);
    put_limits(&b, memory_flags(l), l->memory_pages, l->max_memory_pages);
    section_emit(l, wasm::SectionId::Memory, b);
    common::buffer_release(&b);
}

void tag_section_write(Link *l)
{
    if (l->output_tags.empty())
        return;
    common::Buffer b = {};
    put_uleb(&b, l->output_tags.size());
    for (uint32_t tag : l->output_tags) {
        put(&b, 0);
        put_uleb(&b, type_index_of(l, l->tags[tag].signature));
    }
    section_emit(l, wasm::SectionId::Tag, b);
    common::buffer_release(&b);
}

void global_section_write(Link *l)
{
    uint32_t count = l->output_globals.size() + l->got_symbols.size() +
                     l->address_globals.size();
    if (!count)
        return;
    common::Buffer b = {};
    put_uleb(&b, count);
    uint8_t pointer = wasm::type_i32;
    if (l->options.is_64)
        pointer = wasm::type_i64;
    for (uint32_t global : l->output_globals) {
        const Global &g = l->globals[global];
        put(&b, g.type);
        put(&b, static_cast<uint8_t>(g.is_mutable));
        if (g.init)
            common::buffer_append(&b, g.init, g.init_size);
        else
            put_pointer_const(l, &b, g.value);
    }
    for (uint32_t id : l->got_symbols) {
        const Symbol &s = l->symbols[id];
        bool tls = (s.flags & wasm::symbol_tls) != 0;
        put(&b, pointer);
        /* (a thread sets its own in __wasm_apply_global_tls_relocs, and
           __wasm_apply_global_relocs those above a base) */
        const bool is_function = s.kind == wasm::SymbolKind::Function;
        const bool based = l->options.is_pic && !tls && !s.is_stub &&
                           (is_function || symbol_is_defined(s));
        bool is_mutable = tls && l->options.shared_memory;
        if (l->options.is_pic && !tls && !l->extended_const)
            is_mutable = true;
        put(&b, static_cast<uint8_t>(is_mutable && !s.is_stub));
        uint64_t value = 0;
        if (s.kind == wasm::SymbolKind::Function) {
            if (table_index_of(l, s) != none)
                value = table_index_of(l, s);
        } else if (symbol_is_defined(s) && tls && l->options.shared_memory) {
            value = data_symbol_address(l, s);
        } else if (symbol_is_defined(s) && s.chunk != none) {
            /* (also of a TLS symbol: without threads there is one copy) */
            value = chunk_address(l, s.chunk, s.value);
        } else if (symbol_is_defined(s)) {
            value = s.value;
        }
        if (based && l->extended_const && is_function)
            put_based_const(l, &b, l->known.table_base, value);
        else if (based && l->extended_const)
            put_based_const(l, &b, l->known.memory_base, value);
        else
            put_pointer_const(l, &b, value);
    }
    for (uint32_t id : l->address_globals) {
        put(&b, pointer);
        put(&b, 0);
        put_pointer_const(l, &b, data_symbol_address(l, l->symbols[id]));
    }
    section_emit(l, wasm::SectionId::Global, b);
    common::buffer_release(&b);
}

void export_section_write(Link *l)
{
    if (l->exports.empty())
        return;
    common::Buffer b = {};
    put_uleb(&b, l->exports.size());
    for (const Export &e : l->exports) {
        put_text(&b, e.name);
        put(&b, e.kind);
        put_uleb(&b, e.index);
    }
    section_emit(l, wasm::SectionId::Export, b);
    common::buffer_release(&b);
}

void start_section_write(Link *l)
{
    if (l->known.start_function == none)
        return;
    common::Buffer b = {};
    put_uleb(&b, function_index_of(l, l->symbols[l->known.start_function]));
    section_emit(l, wasm::SectionId::Start, b);
    common::buffer_release(&b);
}

void element_section_write(Link *l)
{
    if (l->table_entries.empty() || l->known.function_table == none)
        return;
    common::Buffer b = {};
    put_uleb(&b, 1);
    uint32_t table = element_index_of(l, l->symbols[l->known.function_table]);
    if (table) {
        put_uleb(&b, 2); /* with a table number */
        put_uleb(&b, table);
    } else {
        put_uleb(&b, 0);
    }
    put_based_const(l, &b, l->known.table_base, l->options.table_base);
    if (table)
        put(&b, 0); /* the kind: function */
    put_uleb(&b, l->table_entries.size());
    for (uint32_t id : l->table_entries)
        put_uleb(&b, function_index_of(l, l->symbols[id]));
    section_emit(l, wasm::SectionId::Elem, b);
    common::buffer_release(&b);
}

uint32_t data_segment_count(Link *l)
{
    uint32_t count = 0;
    for (const OutputSegment &s : l->segments)
        if (segment_in_data_section(l, s))
            count++;
    return count;
}

void data_count_section_write(Link *l)
{
    uint32_t count = data_segment_count(l);
    bool passive = false;
    for (const OutputSegment &s : l->segments)
        passive = passive || s.passive;
    if (!count || !(passive || l->options.shared_memory))
        return;
    common::Buffer b = {};
    put_uleb(&b, count);
    section_emit(l, wasm::SectionId::DataCount, b);
    common::buffer_release(&b);
}

void code_section_write(Link *l)
{
    if (l->functions.empty())
        return;
    uint64_t size = common::leb128_unsigned_length(l->functions.size());
    for (uint32_t chunk : l->functions) {
        l->chunks[chunk].output_offset = size;
        size += l->chunks[chunk].size;
    }
    common::Buffer b = {};
    if (!common::buffer_reserve(&b, size + 1)) {
        error(l, "out of memory");
        return;
    }
    put_uleb(&b, l->functions.size());
    b.n = size;
    auto *bytes = static_cast<uint8_t *>(static_cast<void *>(b.p));
    for (uint32_t chunk : l->functions)
        chunk_write(l, chunk, bytes + l->chunks[chunk].output_offset);
    section_emit(l, wasm::SectionId::Code, b);
    common::buffer_release(&b);
}

void data_section_write(Link *l)
{
    uint32_t count = data_segment_count(l);
    if (!count)
        return;
    common::Buffer b = {};
    put_uleb(&b, count);
    for (const OutputSegment &s : l->segments) {
        if (!segment_in_data_section(l, s))
            continue;
        if (s.passive) {
            put_uleb(&b, wasm::data_passive);
        } else {
            put_uleb(&b, 0);
            put_based_const(l, &b, l->known.memory_base, s.start);
        }
        put_uleb(&b, s.size);
        size_t at = b.n;
        if (!common::buffer_reserve(&b, s.size + 1)) {
            error(l, "out of memory");
            break;
        }
        memset(b.p + at, 0, s.size);
        b.n = at + s.size;
        auto *bytes = static_cast<uint8_t *>(static_cast<void *>(b.p)) + at;
        for (uint32_t chunk : s.chunks)
            chunk_write(l, chunk, bytes + l->chunks[chunk].output_offset);
    }
    section_emit(l, wasm::SectionId::Data, b);
    common::buffer_release(&b);
}

void custom_sections_write(Link *l)
{
    for (const OutputCustom &custom : l->customs) {
        common::Buffer b = {};
        if (!common::buffer_reserve(&b, custom.size + 1)) {
            error(l, "out of memory");
            return;
        }
        b.n = custom.size;
        auto *bytes = static_cast<uint8_t *>(static_cast<void *>(b.p));
        for (uint32_t chunk : custom.chunks)
            chunk_write(l, chunk, bytes + l->chunks[chunk].output_offset);
        custom_emit(l, custom.name, b);
        common::buffer_release(&b);
    }
}

void name_subsection_emit(common::Buffer *to, uint8_t id, uint32_t count,
                          const common::Buffer &names)
{
    if (!count)
        return;
    put(to, id);
    put_uleb(to, common::leb128_unsigned_length(count) + names.n);
    put_uleb(to, count);
    common::buffer_append(to, names.p, names.n);
}

void name_section_write(Link *l)
{
    if (l->options.strip_all)
        return;
    common::Buffer section = {};
    common::Buffer names = {};
    uint32_t count = 0;
    /* the module is named after its file */
    const char *base = strrchr(l->options.output, '/');
    if (base)
        base++;
    else
        base = l->options.output;
    put(&section, 0);
    put_uleb(&section,
             common::leb128_unsigned_length(strlen(base)) + strlen(base));
    put_text(&section, text_of(base));
    for (uint32_t id : l->imports) {
        const Symbol &s = l->symbols[id];
        if (s.kind != wasm::SymbolKind::Function)
            continue;
        put_uleb(&names, s.index);
        put_text(&names, symbol_display(l, s.name));
        count++;
    }
    for (uint32_t chunk : l->functions) {
        Chunk c = l->chunks[chunk];
        if (!c.name.n)
            continue;
        put_uleb(&names, c.index);
        if (c.debug_name.n)
            put_text(&names, c.debug_name);
        else
            put_text(&names, symbol_display(l, c.name));
        count++;
    }
    name_subsection_emit(&section, 1, count, names);
    names.n = 0;
    count = 0;
    for (uint32_t id : l->imports) {
        const Symbol &s = l->symbols[id];
        if (s.kind != wasm::SymbolKind::Global)
            continue;
        put_uleb(&names, s.index);
        put_text(&names, symbol_display(l, s.name));
        count++;
    }
    for (uint32_t id : l->got_imports) {
        const Symbol &s = l->symbols[id];
        put_uleb(&names, s.got_index);
        put_text(&names, symbol_display(l, s.name));
        count++;
    }
    for (uint32_t global : l->output_globals) {
        Global g = l->globals[global];
        if (!g.name.n)
            continue;
        put_uleb(&names, g.index);
        put_text(&names, symbol_display(l, g.name));
        count++;
    }
    for (uint32_t id : l->got_symbols) {
        Symbol s = l->symbols[id];
        Text shown = symbol_display(l, s.name);
        if (s.kind == wasm::SymbolKind::Function && s.chunk != none &&
            l->chunks[s.chunk].debug_name.n)
            shown = l->chunks[s.chunk].debug_name;
        const char *prefix = "GOT.data.internal.";
        if (s.kind == wasm::SymbolKind::Function)
            prefix = "GOT.func.internal.";
        put_uleb(&names, s.got_index);
        put_text(&names,
                 text_format(l, "%s%.*s", prefix, text_length(shown), shown.p));
        count++;
    }
    name_subsection_emit(&section, 7, count, names);
    names.n = 0;
    count = 0;
    for (const OutputSegment &s : l->segments) {
        if (!segment_in_data_section(l, s) || !s.name.n)
            continue;
        put_uleb(&names, count);
        put_text(&names, s.name);
        count++;
    }
    name_subsection_emit(&section, 9, count, names);
    if (section.n)
        custom_emit(l, text_of("name"), section);
    common::buffer_release(&names);
    common::buffer_release(&section);
}

void producer_field_write(Link *l, common::Buffer *b, const char *field,
                          int which, uint32_t *fields)
{
    common::vector<NamePair> values = {};
    for (uint32_t file : l->objects) {
        const File &f = l->files[file];
        const common::vector<NamePair> *list = &f.languages;
        if (which == 1)
            list = &f.tools;
        if (which == 2)
            list = &f.sdks;
        for (const NamePair &pair : *list) {
            bool seen = false;
            for (const NamePair &have : values)
                seen = seen || text_equal(have.name, pair.name);
            if (!seen)
                values.push_back(pair);
        }
    }
    if (!values.empty()) {
        put_text(b, text_of(field));
        put_uleb(b, values.size());
        for (const NamePair &pair : values) {
            put_text(b, pair.name);
            put_text(b, pair.value);
        }
        (*fields)++;
    }
    values.release();
}

void producers_section_write(Link *l)
{
    if (l->options.strip_all)
        return;
    common::Buffer fields_text = {};
    uint32_t fields = 0;
    producer_field_write(l, &fields_text, "language", 0, &fields);
    producer_field_write(l, &fields_text, "processed-by", 1, &fields);
    producer_field_write(l, &fields_text, "sdk", 2, &fields);
    if (fields) {
        common::Buffer b = {};
        put_uleb(&b, fields);
        common::buffer_append(&b, fields_text.p, fields_text.n);
        custom_emit(l, text_of("producers"), b);
        common::buffer_release(&b);
    }
    common::buffer_release(&fields_text);
}

void features_section_write(Link *l)
{
    if (l->options.strip_all || l->allowed_features.empty())
        return;
    common::Buffer b = {};
    put_uleb(&b, l->allowed_features.size());
    for (Text feature : l->allowed_features) {
        put(&b, '+');
        put_text(&b, feature);
    }
    custom_emit(l, text_of("target_features"), b);
    common::buffer_release(&b);
}

} // namespace

void module_write(Link *l)
{
    const std::array<uint8_t, 8> header = {0, 'a', 's', 'm', 1, 0, 0, 0};
    common::buffer_append(&l->out, header.data(), header.size());
    dylink_section_write(l);
    type_section_write(l);
    import_section_write(l);
    function_section_write(l);
    table_section_write(l);
    memory_section_write(l);
    tag_section_write(l);
    global_section_write(l);
    export_section_write(l);
    start_section_write(l);
    element_section_write(l);
    data_count_section_write(l);
    code_section_write(l);
    data_section_write(l);
    custom_sections_write(l);
    name_section_write(l);
    producers_section_write(l);
    features_section_write(l);
    if (l->out.failed)
        error(l, "out of memory");
}

} // namespace ld::wasmlink
