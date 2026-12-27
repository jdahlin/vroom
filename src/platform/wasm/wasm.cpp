/*
 * The WebAssembly object writer: the assembler's model (arch/wasm/as/was.h)
 * laid out and written as a relocatable object (tool-conventions
 * Linking.md).  The layout is LLVM MC's WasmObjectWriter's, step for step
 * and in its order, because the bytes are compared with clang -c's: types in
 * the order their symbols were registered, imports before definitions, one
 * code entry per function section, one data segment per data section, the
 * custom sections, "linking" with the symbol table, then the reloc.*
 * sections and the producers and target_features sections last.  Every
 * section size and every relocated LEB128 is padded to 5 bytes (10 for a
 * 64-bit address).
 */
#include <algorithm>
#include <bit>
#include <stdlib.h>
#include <string.h>
#include "common/bytes.h"
#include "common/leb128.h"
#include "../../arch/wasm/as/was.h"

namespace wasm
{

namespace
{

struct Import {
    Name module, field;
    uint8_t kind;
    uint32_t signature;   /* function, tag: a type index */
    uint8_t value_type;   /* global, table */
    bool global_mutable;  /* global */
    uint8_t limits_flags; /* table, memory */
};

struct Export {
    Name name;
    uint8_t kind;
    uint32_t index;
};

struct ComdatEntry {
    Name group;
    uint8_t kind;
    uint32_t index;
    uint32_t order;
};

struct DataLocation {
    uint32_t segment;
    uint64_t offset, size;
};

struct SymbolInfo {
    uint32_t symbol;
    uint32_t flags;
};

struct Writer {
    Module *m{};
    common::Buffer *out{};
    bool is_64{};
    /* signature of the model -> type index, and the types in order */
    common::vector<uint32_t> type_of_signature;
    common::vector<uint32_t> types;
    common::vector<Import> imports;
    uint32_t function_imports{}, global_imports{}, tag_imports{},
        table_imports{};
    common::vector<uint32_t> functions; /* function symbols */
    common::vector<uint32_t> globals;   /* defined globals */
    common::vector<uint32_t> tables;    /* defined tables */
    common::vector<uint32_t> tags;      /* defined tags */
    common::vector<Export> exports;
    common::vector<uint32_t> segments;        /* data sections */
    common::vector<uint32_t> custom_sections; /* metadata sections */
    uint32_t producers{}, target_features{};  /* sections, or none */
    common::vector<ComdatEntry> comdats;
    common::vector<DataLocation> data_locations; /* per symbol */
    common::vector<SymbolInfo> symbol_infos;
    common::vector<uint32_t> table_elements;
    common::vector<InitFunction> init_functions;
    common::vector<uint32_t> section_function; /* per section */
    uint64_t data_size{};
    uint32_t section_count{};
    uint32_t code_section_index{}, data_section_index{};
    uint64_t code_contents{}, data_contents{};
};

void put_byte(Writer *w, uint8_t byte)
{
    common::buffer_append(w->out, &byte, 1);
}

void put_uleb(Writer *w, uint64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_unsigned_store(scratch.data(), value);
    common::buffer_append(w->out, scratch.data(), n);
}

void put_sleb(Writer *w, int64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_signed_store(scratch.data(), value);
    common::buffer_append(w->out, scratch.data(), n);
}

void put_name(Writer *w, Name name)
{
    put_uleb(w, name.length);
    common::buffer_append(w->out, name.text, name.length);
}

uint8_t *bytes_of(common::Buffer *b)
{
    return static_cast<uint8_t *>(static_cast<void *>(b->p));
}

/* a section's header: its size is a padded LEB128 set by section_end */
struct OpenSection {
    size_t size_at;
    size_t contents;
    uint32_t index;
};

OpenSection section_start(Writer *w, SectionId id)
{
    put_byte(w, static_cast<uint8_t>(id));
    OpenSection s = {};
    s.size_at = w->out->n;
    static const std::array<uint8_t, 5> zeros = {};
    common::buffer_append(w->out, zeros.data(), 5);
    s.contents = w->out->n;
    s.index = w->section_count++;
    return s;
}

OpenSection custom_start(Writer *w, Name name)
{
    OpenSection s = section_start(w, SectionId::Custom);
    put_name(w, name);
    s.contents = w->out->n;
    return s;
}

void section_end(Writer *w, const OpenSection &s)
{
    common::leb128_unsigned_store_padded(bytes_of(w->out) + s.size_at,
                                         w->out->n - s.size_at - 5, 5);
}

bool name_starts_with(Name name, const char *text)
{
    size_t n = strlen(text);
    return name.length >= n && !memcmp(name.text, text, n);
}

bool name_is(Name name, const char *text)
{
    return name.length == strlen(text) && name_starts_with(name, text);
}

/* ---------------- layout ---------------- */

/* a piece's size where it now stands; false when a value has no constant */
bool piece_size(Module *m, Section *s, const Piece &piece, uint32_t position,
                uint32_t *size)
{
    if (piece.kind == PieceKind::Align) {
        uint32_t padding =
            (piece.alignment - position % piece.alignment) % piece.alignment;
        if (piece.max_bytes && padding > piece.max_bytes)
            padding = 0;
        *size = padding;
        return true;
    }
    int64_t value = 0;
    if (!expression_evaluate(m, piece.value, &value)) {
        *size = piece.size;
        return true; /* (reported once the layout is stable) */
    }
    size_t n = 0;
    if (piece.kind == PieceKind::Uleb)
        n = common::leb128_unsigned_length(static_cast<uint64_t>(value));
    else
        n = common::leb128_signed_length(value);
    /* a LEB128 never shrinks again (as MC's relaxation) */
    *size = std::max(piece.size, static_cast<uint32_t>(n));
    static_cast<void>(s);
    return true;
}

uint64_t address_in(const Section &s, uint32_t offset, uint32_t pieces_before)
{
    if (!pieces_before)
        return offset;
    const Piece &last = s.pieces[pieces_before - 1];
    return uint64_t{offset} + last.before + last.size;
}

/* the base symbol of an alias chain and the offset from it; false for a cycle */
bool alias_resolve(Module *m, uint32_t symbol, uint32_t *base, int64_t *offset)
{
    int64_t total = 0;
    for (int depth = 0; depth < 64; depth++) {
        const Symbol &s = m->symbols[symbol];
        if (!s.variable) {
            *base = symbol;
            *offset = total;
            return true;
        }
        if (s.alias.a == none || s.alias.b != none)
            return false;
        total += s.alias.constant;
        symbol = s.alias.a;
    }
    return false;
}

void addresses_assign(Module *m)
{
    for (Symbol &s : m->symbols)
        if (s.defined && !s.variable)
            s.address =
                address_in(m->sections[s.section], s.offset, s.pieces_before);
    for (uint32_t i = 0; i < m->symbols.size(); i++) {
        Symbol *s = &m->symbols[i];
        if (!s->variable)
            continue;
        uint32_t base = 0;
        int64_t offset = 0;
        s->defined = false;
        if (!alias_resolve(m, i, &base, &offset))
            continue;
        const Symbol &target = m->symbols[base];
        if (!target.defined)
            continue;
        s->defined = true;
        s->section = target.section;
        s->address = target.address + static_cast<uint64_t>(offset);
    }
}

bool sections_lay_out(Module *m)
{
    bool has_pieces = false;
    for (Section &s : m->sections)
        has_pieces = has_pieces || !s.pieces.empty();
    addresses_assign(m);
    for (int round = 0; has_pieces && round < 64; round++) {
        bool changed = false;
        for (Section &s : m->sections) {
            uint32_t added = 0;
            for (Piece &piece : s.pieces) {
                uint32_t size = 0;
                piece_size(m, &s, piece, piece.at + added, &size);
                changed = changed || size != piece.size;
                piece.size = size;
                piece.before = added;
                added += size;
            }
        }
        addresses_assign(m);
        if (!changed)
            break;
    }
    for (Section &s : m->sections) {
        size_t copied = 0;
        for (const Piece &piece : s.pieces) {
            common::buffer_append(&s.contents, s.bytes.p + copied,
                                  piece.at - copied);
            copied = piece.at;
            std::array<uint8_t, 16> scratch = {};
            if (piece.kind == PieceKind::Align) {
                for (uint32_t i = 0; i < piece.size; i++)
                    common::buffer_append(&s.contents, &piece.fill, 1);
            } else {
                int64_t value = 0;
                m->line = piece.line;
                if (!expression_evaluate(m, piece.value, &value))
                    return error(m, "expected an absolute expression");
                if (piece.kind == PieceKind::Uleb)
                    common::leb128_unsigned_store_padded(
                        scratch.data(), static_cast<uint64_t>(value),
                        piece.size);
                else
                    common::leb128_signed_store_padded(scratch.data(), value,
                                                       piece.size);
                common::buffer_append(&s.contents, scratch.data(), piece.size);
            }
        }
        common::buffer_append(&s.contents, s.bytes.p + copied,
                              s.bytes.n - copied);
    }
    m->line = 0;
    return true;
}

/* ---------------- relocations ---------------- */

Reloc reloc_type_of(Writer *w, const Section &section, const Fixup &f,
                    const Symbol &a, bool locrel)
{
    switch (static_cast<Modifier>(f.value.modifier)) {
    case Modifier::Got:
    case Modifier::GotTls:
        return Reloc::GlobalIndexLeb;
    case Modifier::Tbrel:
        if (w->is_64)
            return Reloc::TableIndexRelSleb64;
        return Reloc::TableIndexRelSleb;
    case Modifier::Tlsrel:
        if (w->is_64)
            return Reloc::MemoryAddrTlsSleb64;
        return Reloc::MemoryAddrTlsSleb;
    case Modifier::Mbrel:
        if (w->is_64)
            return Reloc::MemoryAddrRelSleb64;
        return Reloc::MemoryAddrRelSleb;
    case Modifier::Typeindex:
        return Reloc::TypeIndexLeb;
    case Modifier::Funcindex:
        return Reloc::FunctionIndexI32;
    case Modifier::None:
        break;
    }
    bool is_function = a.kind == SymbolKind::Function;
    /* the kind of the section the symbol is defined in */
    bool in_text = false;
    bool in_metadata = false;
    if (a.defined) {
        SectionKind kind = w->m->sections[a.section].kind;
        in_text = kind == SectionKind::Text;
        in_metadata = kind == SectionKind::Metadata;
    }
    switch (f.kind) {
    case FixupKind::Sleb32:
        if (is_function)
            return Reloc::TableIndexSleb;
        return Reloc::MemoryAddrSleb;
    case FixupKind::Sleb64:
        if (is_function)
            return Reloc::TableIndexSleb64;
        return Reloc::MemoryAddrSleb64;
    case FixupKind::Uleb32:
        if (a.kind == SymbolKind::Global)
            return Reloc::GlobalIndexLeb;
        if (is_function)
            return Reloc::FunctionIndexLeb;
        if (a.kind == SymbolKind::Tag)
            return Reloc::TagIndexLeb;
        if (a.kind == SymbolKind::Table)
            return Reloc::TableNumberLeb;
        return Reloc::MemoryAddrLeb;
    case FixupKind::Uleb64:
        return Reloc::MemoryAddrLeb64;
    case FixupKind::Data4:
        if (is_function) {
            if (section.kind == SectionKind::Metadata)
                return Reloc::FunctionOffsetI32;
            return Reloc::TableIndexI32;
        }
        if (a.kind == SymbolKind::Global)
            return Reloc::GlobalIndexI32;
        if (in_text)
            return Reloc::FunctionOffsetI32;
        if (in_metadata)
            return Reloc::SectionOffsetI32;
        if (locrel)
            return Reloc::MemoryAddrLocrelI32;
        return Reloc::MemoryAddrI32;
    case FixupKind::Data8:
        if (is_function) {
            if (section.kind == SectionKind::Metadata)
                return Reloc::FunctionOffsetI64;
            return Reloc::TableIndexI64;
        }
        if (in_text)
            return Reloc::FunctionOffsetI64;
        return Reloc::MemoryAddrI64;
    case FixupKind::Data1:
    case FixupKind::Data2:
        break;
    }
    return Reloc::Count;
}

void field_store(uint8_t *p, FixupKind kind, uint64_t value)
{
    switch (kind) {
    case FixupKind::Uleb32:
        common::leb128_unsigned_store_padded(p, value, 5);
        break;
    case FixupKind::Sleb32:
        common::leb128_signed_store_padded(p, static_cast<int64_t>(value), 5);
        break;
    case FixupKind::Uleb64:
        common::leb128_unsigned_store_padded(p, value, 10);
        break;
    case FixupKind::Sleb64:
        common::leb128_signed_store_padded(p, static_cast<int64_t>(value), 10);
        break;
    case FixupKind::Data1:
        p[0] = static_cast<uint8_t>(value);
        break;
    case FixupKind::Data2:
        common::bytes_store(p, value, 2);
        break;
    case FixupKind::Data4:
        common::bytes_store(p, value, 4);
        break;
    case FixupKind::Data8:
        common::bytes_store(p, value, 8);
        break;
    }
}

bool is_table_index(Reloc type)
{
    return type == Reloc::TableIndexI32 || type == Reloc::TableIndexI64 ||
           type == Reloc::TableIndexSleb || type == Reloc::TableIndexSleb64 ||
           type == Reloc::TableIndexRelSleb ||
           type == Reloc::TableIndexRelSleb64;
}

/* MC's recordRelocation for one fixup */
bool fixup_record(Writer *w, uint32_t section_index, const Fixup &f)
{
    Module *m = w->m;
    Section *section = &m->sections[section_index];
    uint64_t offset = address_in(*section, f.offset, f.pieces_before);
    m->line = f.line;
    int64_t constant = 0;
    if (expression_evaluate(m, f.value, &constant)) {
        field_store(bytes_of(&section->contents) + offset, f.kind,
                    static_cast<uint64_t>(constant));
        return true;
    }
    uint32_t a = f.value.a;
    int64_t addend = f.value.constant;
    if (section->init_array) {
        m->symbols[a].used_in_init_array = true;
        return true;
    }
    bool locrel = false;
    if (f.value.b != none) {
        const Symbol &b = m->symbols[f.value.b];
        if (section->kind == SectionKind::Text)
            return error(m,
                         "symbol '%.*s' unsupported subtraction expression "
                         "used in relocation in code section.",
                         static_cast<int>(b.name.length), b.name.text);
        if (!b.defined)
            return error(m,
                         "symbol '%.*s' can not be undefined in a subtraction "
                         "expression",
                         static_cast<int>(b.name.length), b.name.text);
        if (b.section != section_index)
            return error(m,
                         "symbol '%.*s' can not be placed in a different "
                         "section",
                         static_cast<int>(b.name.length), b.name.text);
        locrel = true;
        addend += static_cast<int64_t>(offset - b.address);
    }
    if (f.kind == FixupKind::Data1 || f.kind == FixupKind::Data2)
        return error(m, "a relocation needs a field of 4 or 8 bytes");
    Reloc type = reloc_type_of(w, *section, f, m->symbols[a], locrel);
    if ((type == Reloc::FunctionOffsetI32 || type == Reloc::FunctionOffsetI64 ||
         type == Reloc::SectionOffsetI32) &&
        m->symbols[a].defined) {
        if (section->kind != SectionKind::Metadata)
            return error(m, "relocations for function or section offsets are "
                            "only supported in metadata sections");
        const Symbol &symbol = m->symbols[a];
        const Section &target = m->sections[symbol.section];
        uint32_t section_symbol = target.begin_symbol;
        if (target.kind == SectionKind::Text) {
            section_symbol = w->section_function[symbol.section];
            if (section_symbol == none)
                return error(m, "section doesn't have defining symbol");
        }
        addend += static_cast<int64_t>(symbol.address);
        a = section_symbol;
    }
    if (is_table_index(type)) {
        uint32_t table = symbol_get(m, "__indirect_function_table", 25);
        m->symbols[table].no_strip = true;
        symbol_register(m, table);
    }
    if (type != Reloc::TypeIndexLeb) {
        if (!m->symbols[a].name.length)
            return error(m, "relocations against un-named temporaries are "
                            "not yet supported by wasm");
        m->symbols[a].used_in_reloc = true;
    }
    if (f.value.modifier == static_cast<uint8_t>(Modifier::Got) ||
        f.value.modifier == static_cast<uint8_t>(Modifier::GotTls))
        m->symbols[a].used_in_got = true;
    /* (WebAssemblyWasmObjectWriter::getRelocType) */
    if (f.value.modifier == static_cast<uint8_t>(Modifier::Tlsrel) ||
        f.value.modifier == static_cast<uint8_t>(Modifier::GotTls))
        m->symbols[a].tls = true;
    section->relocations.push_back(
        {.offset = offset, .type = type, .symbol = a, .addend = addend});
    return true;
}

/* ---------------- the model's tables ---------------- */

bool in_symbol_table(const Symbol &s)
{
    if (s.used_in_reloc || s.used_in_init_array)
        return true;
    if (s.comdat && !s.defined)
        return false;
    if (s.temporary)
        return false;
    if (s.kind == SymbolKind::Section)
        return false;
    if (s.variable && s.alias.a == none && s.alias.b == none)
        return false; /* a constant */
    return !s.omit_from_linking;
}

uint32_t type_register(Writer *w, uint32_t signature)
{
    while (w->type_of_signature.size() <= signature)
        w->type_of_signature.push_back(none);
    if (w->type_of_signature[signature] == none) {
        w->type_of_signature[signature] = w->types.size();
        w->types.push_back(signature);
    }
    return w->type_of_signature[signature];
}

/* the symbol whose signature an alias has */
uint32_t base_of(Module *m, uint32_t symbol)
{
    uint32_t base = symbol;
    int64_t offset = 0;
    if (!alias_resolve(m, symbol, &base, &offset))
        return symbol;
    return base;
}

bool signature_of(Writer *w, uint32_t symbol, uint32_t *type)
{
    Module *m = w->m;
    const Symbol &s = m->symbols[base_of(m, symbol)];
    if (s.signature == none)
        return error(m, "function symbol '%.*s' has no signature (.functype)",
                     static_cast<int>(s.name.length), s.name.text);
    *type = type_register(w, s.signature);
    return true;
}

Name import_field(const Symbol &s)
{
    if (s.import_name.text)
        return s.import_name;
    return s.name;
}

Name import_module(const Symbol &s)
{
    if (s.import_module.text)
        return s.import_module;
    return {.text = "env", .length = 3};
}

uint8_t table_limits(Writer *w, const Symbol &s)
{
    uint8_t flags = 0;
    if (s.table_has_max)
        flags |= limits_has_max;
    if (w->is_64)
        flags |= limits_is_64;
    return flags;
}

bool imports_collect(Writer *w)
{
    Module *m = w->m;
    Import memory = {};
    memory.module = {.text = "env", .length = 3};
    memory.field = {.text = "__linear_memory", .length = 15};
    memory.kind = external_memory;
    if (w->is_64)
        memory.limits_flags = limits_is_64;
    w->imports.push_back(memory);
    for (uint32_t index : m->registered) {
        const Symbol &s = m->symbols[index];
        uint32_t type = 0;
        if (s.kind == SymbolKind::Function && !signature_of(w, index, &type))
            return false;
        if (s.kind == SymbolKind::Tag) {
            if (s.signature == none)
                return error(m, "tag symbol '%.*s' has no type (.tagtype)",
                             static_cast<int>(s.name.length), s.name.text);
            type = type_register(w, s.signature);
        }
        if (s.temporary)
            continue;
        if (s.defined || s.variable || s.comdat)
            continue;
        Import import = {};
        import.module = import_module(s);
        import.field = import_field(s);
        if (s.kind == SymbolKind::Function) {
            import.kind = external_function;
            import.signature = type;
            m->symbols[index].wasm_index = w->function_imports++;
        } else if (s.kind == SymbolKind::Global) {
            if (s.weak)
                return error(m, "undefined global symbol cannot be weak");
            import.kind = external_global;
            import.value_type = s.value_type;
            import.global_mutable = s.global_mutable;
            m->symbols[index].wasm_index = w->global_imports++;
        } else if (s.kind == SymbolKind::Tag) {
            if (s.weak)
                return error(m, "undefined tag symbol cannot be weak");
            import.kind = external_tag;
            import.signature = type;
            m->symbols[index].wasm_index = w->tag_imports++;
        } else if (s.kind == SymbolKind::Table) {
            if (s.weak)
                return error(m, "undefined table symbol cannot be weak");
            import.kind = external_table;
            import.value_type = s.value_type;
            import.limits_flags = table_limits(w, s);
            m->symbols[index].wasm_index = w->table_imports++;
        } else {
            continue;
        }
        w->imports.push_back(import);
    }
    /* the GOT's globals */
    for (uint32_t index : m->registered) {
        Symbol *s = &m->symbols[index];
        if (!s->used_in_got)
            continue;
        Import import = {};
        import.module = {.text = "GOT.mem", .length = 7};
        if (s->kind == SymbolKind::Function)
            import.module = {.text = "GOT.func", .length = 8};
        import.field = s->name;
        import.kind = external_global;
        import.value_type = type_i32; /* (MC: on wasm64 too) */
        import.global_mutable = true;
        w->imports.push_back(import);
        s->got_index = w->global_imports++;
    }
    return true;
}

void comdat_add(Writer *w, uint32_t group, uint8_t kind, uint32_t index)
{
    w->comdats.push_back({.group = w->m->symbols[group].name,
                          .kind = kind,
                          .index = index,
                          .order = w->comdats.size()});
}

void sections_collect(Writer *w)
{
    Module *m = w->m;
    for (uint32_t i = 0; i < m->sections.size(); i++) {
        Section *s = &m->sections[i];
        if (s->init_array || s->kind == SectionKind::Text)
            continue;
        if (s->kind == SectionKind::Data) {
            s->segment = w->segments.size();
            w->data_size =
                (w->data_size + s->alignment - 1) / s->alignment * s->alignment;
            s->address = w->data_size;
            w->data_size += s->contents.n;
            w->segments.push_back(i);
            if (s->group != none)
                comdat_add(w, s->group, comdat_data, s->segment);
            continue;
        }
        Name name = s->name;
        if (name_starts_with(name, ".custom_section.")) {
            name.text += 16;
            name.length -= 16;
        }
        m->symbols[s->begin_symbol].wasm_index = w->custom_sections.size();
        if (name_is(name, "producers")) {
            w->producers = i;
            continue;
        }
        if (name_is(name, "target_features")) {
            w->target_features = i;
            continue;
        }
        if (s->group != none)
            comdat_add(w, s->group, comdat_section, w->custom_sections.size());
        s->custom_index = w->custom_sections.size();
        w->custom_sections.push_back(i);
    }
}

bool definitions_collect(Writer *w)
{
    Module *m = w->m;
    while (w->data_locations.size() < m->symbols.size())
        w->data_locations.push_back({});
    for (uint32_t index : m->registered) {
        Symbol *s = &m->symbols[index];
        if (s->temporary && !s->name.length)
            continue;
        if (s->variable || (s->comdat && !s->defined))
            continue;
        m->line = s->line;
        if (s->kind == SymbolKind::Function) {
            if (!s->defined)
                continue;
            if (s->address != 0)
                return error(m, "function sections must contain one function "
                                "each");
            uint32_t type = 0;
            if (!signature_of(w, index, &type))
                return false;
            s->wasm_index = w->function_imports + w->functions.size();
            w->functions.push_back(index);
            const Section &section = m->sections[s->section];
            if (section.group != none)
                comdat_add(w, section.group, comdat_function, s->wasm_index);
            if (s->export_name.text)
                w->exports.push_back({.name = s->export_name,
                                      .kind = external_function,
                                      .index = s->wasm_index});
        } else if (s->kind == SymbolKind::Data || s->kind == SymbolKind::None) {
            if (!in_symbol_table(*s) || !s->defined)
                continue;
            if (!s->has_size)
                return error(m,
                             "data symbols must have a size set with .size: "
                             "%.*s",
                             static_cast<int>(s->name.length), s->name.text);
            int64_t size = 0;
            if (!expression_evaluate(m, s->size, &size))
                return error(m, ".size expression must be evaluatable");
            const Section &section = m->sections[s->section];
            if (section.kind != SectionKind::Data || section.init_array)
                return error(m,
                             "data symbols must live in a data section: %.*s",
                             static_cast<int>(s->name.length), s->name.text);
            w->data_locations[index] = {.segment = section.segment,
                                        .offset = s->address,
                                        .size = static_cast<uint64_t>(size)};
        } else if (s->kind == SymbolKind::Global) {
            if (s->defined) {
                s->wasm_index = w->global_imports + w->globals.size();
                w->globals.push_back(index);
            }
        } else if (s->kind == SymbolKind::Table) {
            if (s->defined) {
                s->wasm_index = w->table_imports + w->tables.size();
                w->tables.push_back(index);
            }
        } else if (s->kind == SymbolKind::Tag) {
            if (s->defined) {
                s->wasm_index = w->tag_imports + w->tags.size();
                w->tags.push_back(index);
            }
        }
    }
    /* aliases, once what they name has its index */
    for (uint32_t index : m->registered) {
        Symbol *s = &m->symbols[index];
        if (!s->variable)
            continue;
        int64_t absolute = 0;
        if (absolute_value(m, index, &absolute))
            continue; /* a constant: no symbol of the object */
        m->line = s->line;
        uint32_t base_index = base_of(m, index);
        const Symbol &base = m->symbols[base_index];
        if (!s->defined)
            return error(m, "alias '%.*s' of an undefined symbol",
                         static_cast<int>(s->name.length), s->name.text);
        if (base.kind == SymbolKind::Function) {
            s->wasm_index = base.wasm_index;
        } else if (base.kind == SymbolKind::Data ||
                   base.kind == SymbolKind::None) {
            const Section &section = m->sections[s->section];
            int64_t size = 0;
            if (section.kind != SectionKind::Data || !base.has_size ||
                !expression_evaluate(m, base.size, &size))
                return error(m, ".size expression must be evaluatable");
            uint64_t room = 0;
            if (section.contents.n > s->address)
                room = section.contents.n - s->address;
            w->data_locations[index] = {
                .segment = section.segment,
                .offset = static_cast<uint32_t>(s->address),
                .size = static_cast<uint32_t>(
                    std::min<uint64_t>(static_cast<uint64_t>(size), room))};
        } else {
            return error(m, "don't yet support global/tag aliases");
        }
    }
    m->line = 0;
    return true;
}

void symbol_table_collect(Writer *w)
{
    Module *m = w->m;
    for (uint32_t index : m->registered) {
        Symbol *s = &m->symbols[index];
        if (!in_symbol_table(*s)) {
            s->symbol_index = none;
            continue;
        }
        uint32_t flags = 0;
        if (s->weak)
            flags |= symbol_weak;
        if (s->hidden)
            flags |= symbol_hidden;
        if (!s->external && s->defined)
            flags |= symbol_local;
        if (!s->defined)
            flags |= symbol_undefined;
        if (s->no_strip) {
            flags |= symbol_no_strip;
            if (m->options.emscripten)
                flags |= symbol_exported;
        }
        if (s->import_name.text)
            flags |= symbol_explicit_name;
        if (s->export_name.text)
            flags |= symbol_exported;
        if (s->tls)
            flags |= symbol_tls;
        s->symbol_index = w->symbol_infos.size();
        w->symbol_infos.push_back({.symbol = index, .flags = flags});
    }
}

/* a function a table relocation names gets a slot (for the provisional values) */
void table_elements_collect(Writer *w, SectionKind kind)
{
    Module *m = w->m;
    for (Section &section : m->sections) {
        if (section.kind != kind)
            continue;
        for (const Relocation &r : section.relocations) {
            if (!is_table_index(r.type))
                continue;
            uint32_t base = base_of(m, r.symbol);
            Symbol *s = &m->symbols[base];
            if (s->table_index)
                continue;
            s->table_index = w->table_elements.size() + 1;
            w->table_elements.push_back(s->wasm_index);
        }
    }
}

bool init_functions_collect(Writer *w)
{
    Module *m = w->m;
    for (const Section &section : m->sections) {
        if (name_starts_with(section.name, ".fini_array"))
            return error(m, ".fini_array sections are unsupported");
        if (!section.init_array || !section.contents.n)
            continue;
        uint32_t priority = 0xffff;
        if (section.name.length > 11) {
            if (section.name.text[11] != '.')
                return error(m, ".init_array section priority should start "
                                "with '.'");
            uint64_t value = 0;
            if (section.name.length == 12)
                return error(m, "invalid .init_array section priority");
            for (uint32_t i = 12; i < section.name.length; i++) {
                char ch = section.name.text[i];
                if (ch < '0' || ch > '9' || value > 0xffff)
                    return error(m, "invalid .init_array section priority");
                value = value * 10 + static_cast<uint64_t>(ch - '0');
            }
            if (value > 0xffff)
                return error(m, "invalid .init_array section priority");
            priority = static_cast<uint32_t>(value);
        }
        for (size_t i = 0; i < section.contents.n; i++)
            if (section.contents.p[i])
                return error(m, "non-symbolic data in .init_array section");
        for (const Fixup &f : section.fixups) {
            m->line = f.line;
            if (f.value.a == none || f.value.b != none || f.value.constant)
                return error(m, "fixups in .init_array should be symbol "
                                "references");
            const Symbol &s = m->symbols[f.value.a];
            if (s.symbol_index == none)
                return error(m, "symbols in .init_array should exist in "
                                "symtab");
            if (s.kind != SymbolKind::Function)
                return error(m, "symbols in .init_array should be for "
                                "functions");
            w->init_functions.push_back({.priority = priority,
                                         .symbol = s.symbol_index,
                                         .order = w->init_functions.size()});
        }
    }
    /* (std::stable_sort allocates: the order is a key) */
    std::sort(w->init_functions.begin(), w->init_functions.end(),
              [](const InitFunction &a, const InitFunction &b) {
                  if (a.priority != b.priority)
                      return a.priority < b.priority;
                  return a.order < b.order;
              });
    m->line = 0;
    return true;
}

/* ---------------- writing ---------------- */

void types_write(Writer *w)
{
    Module *m = w->m;
    if (w->types.empty())
        return;
    OpenSection s = section_start(w, SectionId::Type);
    put_uleb(w, w->types.size());
    for (uint32_t signature : w->types) {
        const Signature &sig = m->signatures[signature];
        const uint8_t *types = m->signature_types.data() + sig.at;
        put_byte(w, type_func);
        put_uleb(w, sig.params);
        common::buffer_append(w->out, types, sig.params);
        put_uleb(w, sig.results);
        common::buffer_append(w->out, types + sig.params, sig.results);
    }
    section_end(w, s);
}

void imports_write(Writer *w)
{
    if (w->imports.empty())
        return;
    uint64_t pages = (w->data_size + page_size - 1) / page_size;
    OpenSection s = section_start(w, SectionId::Import);
    put_uleb(w, w->imports.size());
    for (const Import &import : w->imports) {
        put_name(w, import.module);
        put_name(w, import.field);
        put_byte(w, import.kind);
        switch (import.kind) {
        case external_function:
            put_uleb(w, import.signature);
            break;
        case external_global:
            put_byte(w, import.value_type);
            put_byte(w, static_cast<uint8_t>(import.global_mutable));
            break;
        case external_memory:
            put_uleb(w, import.limits_flags);
            put_uleb(w, pages);
            break;
        case external_table:
            put_byte(w, import.value_type);
            put_uleb(w, import.limits_flags);
            put_uleb(w, w->table_elements.size());
            break;
        default:
            put_byte(w, 0);
            put_uleb(w, import.signature);
            break;
        }
    }
    section_end(w, s);
}

void functions_write(Writer *w)
{
    Module *m = w->m;
    if (w->functions.empty())
        return;
    OpenSection s = section_start(w, SectionId::Function);
    put_uleb(w, w->functions.size());
    for (uint32_t function : w->functions)
        put_uleb(
            w,
            w->type_of_signature[m->symbols[base_of(m, function)].signature]);
    section_end(w, s);
}

void tables_write(Writer *w)
{
    Module *m = w->m;
    if (w->tables.empty())
        return;
    OpenSection s = section_start(w, SectionId::Table);
    put_uleb(w, w->tables.size());
    for (uint32_t table : w->tables) {
        const Symbol &symbol = m->symbols[table];
        put_byte(w, symbol.value_type);
        put_uleb(w, table_limits(w, symbol));
        put_uleb(w, symbol.table_min);
        if (symbol.table_has_max)
            put_uleb(w, symbol.table_max);
    }
    section_end(w, s);
}

void tags_write(Writer *w)
{
    Module *m = w->m;
    if (w->tags.empty())
        return;
    OpenSection s = section_start(w, SectionId::Tag);
    put_uleb(w, w->tags.size());
    for (uint32_t tag : w->tags) {
        put_uleb(w, 0);
        put_uleb(w, w->type_of_signature[m->symbols[tag].signature]);
    }
    section_end(w, s);
}

void globals_write(Writer *w)
{
    Module *m = w->m;
    if (w->globals.empty())
        return;
    OpenSection s = section_start(w, SectionId::Global);
    put_uleb(w, w->globals.size());
    for (uint32_t global : w->globals) {
        const Symbol &symbol = m->symbols[global];
        put_byte(w, symbol.value_type);
        put_byte(w, static_cast<uint8_t>(symbol.global_mutable));
        static const std::array<uint8_t, 8> zeros = {};
        switch (symbol.value_type) {
        case type_i32:
            put_byte(w, op_i32_const);
            put_sleb(w, 0);
            break;
        case type_i64:
            put_byte(w, op_i64_const);
            put_sleb(w, 0);
            break;
        case type_f32:
            put_byte(w, op_f32_const);
            common::buffer_append(w->out, zeros.data(), 4);
            break;
        case type_f64:
            put_byte(w, op_f64_const);
            common::buffer_append(w->out, zeros.data(), 8);
            break;
        default:
            put_byte(w, op_ref_null);
            put_byte(w, symbol.value_type);
            break;
        }
        put_byte(w, op_end);
    }
    section_end(w, s);
}

void exports_write(Writer *w)
{
    if (w->exports.empty())
        return;
    OpenSection s = section_start(w, SectionId::Export);
    put_uleb(w, w->exports.size());
    for (const Export &e : w->exports) {
        put_name(w, e.name);
        put_byte(w, e.kind);
        put_uleb(w, e.index);
    }
    section_end(w, s);
}

void elements_write(Writer *w)
{
    Module *m = w->m;
    if (w->table_elements.empty())
        return;
    uint32_t table = symbol_get(m, "__indirect_function_table", 25);
    uint32_t table_number = m->symbols[table].wasm_index;
    if (table_number == none)
        table_number = 0;
    OpenSection s = section_start(w, SectionId::Elem);
    put_uleb(w, 1);
    uint32_t flags = 0;
    if (table_number)
        flags |= 2;
    put_uleb(w, flags);
    if (flags & 2)
        put_uleb(w, table_number);
    if (w->is_64)
        put_byte(w, op_i64_const);
    else
        put_byte(w, op_i32_const);
    put_sleb(w, 1);
    put_byte(w, op_end);
    if (flags & 2)
        put_byte(w, 0);
    put_uleb(w, w->table_elements.size());
    for (uint32_t element : w->table_elements)
        put_uleb(w, element);
    section_end(w, s);
}

void data_count_write(Writer *w)
{
    if (w->segments.empty())
        return;
    OpenSection s = section_start(w, SectionId::DataCount);
    put_uleb(w, w->segments.size());
    section_end(w, s);
}

/* the value a relocated field holds in the object */
uint64_t provisional_value(Writer *w, const Relocation &r)
{
    Module *m = w->m;
    const Symbol &s = m->symbols[r.symbol];
    if ((r.type == Reloc::GlobalIndexLeb || r.type == Reloc::GlobalIndexI32) &&
        s.kind != SymbolKind::Global)
        return s.got_index;
    switch (r.type) {
    case Reloc::TableIndexRelSleb:
    case Reloc::TableIndexRelSleb64:
        return m->symbols[base_of(m, r.symbol)].table_index - 1;
    case Reloc::TableIndexSleb:
    case Reloc::TableIndexSleb64:
    case Reloc::TableIndexI32:
    case Reloc::TableIndexI64:
        return m->symbols[base_of(m, r.symbol)].table_index;
    case Reloc::TypeIndexLeb:
        return w->type_of_signature[s.signature];
    case Reloc::FunctionIndexLeb:
    case Reloc::FunctionIndexI32:
    case Reloc::GlobalIndexLeb:
    case Reloc::GlobalIndexI32:
    case Reloc::TagIndexLeb:
    case Reloc::TableNumberLeb:
        return s.wasm_index;
    case Reloc::FunctionOffsetI32:
    case Reloc::FunctionOffsetI64:
    case Reloc::SectionOffsetI32:
        if (!s.defined)
            return 0;
        return m->sections[s.section].section_offset +
               static_cast<uint64_t>(r.addend);
    default:
        if (!s.defined)
            return 0;
        return m->sections[w->segments[w->data_locations[r.symbol].segment]]
                   .address +
               w->data_locations[r.symbol].offset +
               static_cast<uint64_t>(r.addend);
    }
}

void relocations_apply(Writer *w, const Section &section, uint64_t contents)
{
    for (const Relocation &r : section.relocations) {
        uint8_t *p =
            bytes_of(w->out) + contents + section.section_offset + r.offset;
        uint64_t value = provisional_value(w, r);
        switch (reloc_field(r.type)) {
        case RelocField::Leb5:
            common::leb128_unsigned_store_padded(p, value, 5);
            break;
        case RelocField::Sleb5:
            common::leb128_signed_store_padded(p, static_cast<int32_t>(value),
                                               5);
            break;
        case RelocField::Leb10:
            common::leb128_unsigned_store_padded(p, value, 10);
            break;
        case RelocField::Sleb10:
            common::leb128_signed_store_padded(p, static_cast<int64_t>(value),
                                               10);
            break;
        case RelocField::I32:
            field_store(p, FixupKind::Data4, value);
            break;
        case RelocField::I64:
            field_store(p, FixupKind::Data8, value);
            break;
        }
    }
}

void code_write(Writer *w)
{
    Module *m = w->m;
    if (w->functions.empty())
        return;
    OpenSection s = section_start(w, SectionId::Code);
    w->code_section_index = s.index;
    w->code_contents = s.contents;
    put_uleb(w, w->functions.size());
    for (uint32_t function : w->functions) {
        Section *section = &m->sections[m->symbols[function].section];
        put_uleb(w, section->contents.n);
        section->section_offset = w->out->n - s.contents;
        common::buffer_append(w->out, section->contents.p, section->contents.n);
    }
    section_end(w, s);
}

void data_write(Writer *w)
{
    Module *m = w->m;
    if (w->segments.empty())
        return;
    OpenSection s = section_start(w, SectionId::Data);
    w->data_section_index = s.index;
    w->data_contents = s.contents;
    put_uleb(w, w->segments.size());
    for (uint32_t index : w->segments) {
        Section *section = &m->sections[index];
        uint32_t flags = 0;
        if (section->passive)
            flags = data_passive;
        put_uleb(w, flags);
        if (!section->passive) {
            if (w->is_64)
                put_byte(w, op_i64_const);
            else
                put_byte(w, op_i32_const);
            put_sleb(w, static_cast<int64_t>(section->address));
            put_byte(w, op_end);
        }
        put_uleb(w, section->contents.n);
        section->section_offset = w->out->n - s.contents;
        common::buffer_append(w->out, section->contents.p, section->contents.n);
    }
    section_end(w, s);
}

void custom_write(Writer *w, uint32_t index)
{
    Module *m = w->m;
    Section *section = &m->sections[index];
    Name name = section->name;
    if (name_starts_with(name, ".custom_section.")) {
        name.text += 16;
        name.length -= 16;
    }
    OpenSection s = custom_start(w, name);
    section->section_offset = 0;
    section->output_index = s.index;
    common::buffer_append(w->out, section->contents.p, section->contents.n);
    section_end(w, s);
    relocations_apply(w, *section, s.contents);
}

void linking_write(Writer *w)
{
    Module *m = w->m;
    OpenSection s = custom_start(w, {.text = "linking", .length = 7});
    put_uleb(w, linking_version);
    auto subsection_start = [&](uint8_t type) {
        put_byte(w, type);
        size_t at = w->out->n;
        static const std::array<uint8_t, 5> zeros = {};
        common::buffer_append(w->out, zeros.data(), 5);
        return at;
    };
    auto subsection_end = [&](size_t at) {
        common::leb128_unsigned_store_padded(bytes_of(w->out) + at,
                                             w->out->n - at - 5, 5);
    };
    if (!w->symbol_infos.empty()) {
        size_t at = subsection_start(linking_symbol_table);
        put_uleb(w, w->symbol_infos.size());
        for (const SymbolInfo &info : w->symbol_infos) {
            const Symbol &symbol = m->symbols[info.symbol];
            SymbolKind kind = symbol.kind;
            if (kind == SymbolKind::None)
                kind = SymbolKind::Data;
            put_byte(w, static_cast<uint8_t>(kind));
            put_uleb(w, info.flags);
            switch (kind) {
            case SymbolKind::Function:
            case SymbolKind::Global:
            case SymbolKind::Tag:
            case SymbolKind::Table:
                put_uleb(w, symbol.wasm_index);
                if (!(info.flags & symbol_undefined) ||
                    (info.flags & symbol_explicit_name))
                    put_name(w, symbol.name);
                break;
            case SymbolKind::Data:
                put_name(w, symbol.name);
                if (!(info.flags & symbol_undefined)) {
                    const DataLocation &where = w->data_locations[info.symbol];
                    put_uleb(w, where.segment);
                    put_uleb(w, where.offset);
                    put_uleb(w, where.size);
                }
                break;
            default:
                put_uleb(w, m->sections[w->custom_sections[symbol.wasm_index]]
                                .output_index);
                break;
            }
        }
        subsection_end(at);
    }
    if (!w->segments.empty()) {
        size_t at = subsection_start(linking_segment_info);
        put_uleb(w, w->segments.size());
        for (uint32_t index : w->segments) {
            const Section &section = m->sections[index];
            put_name(w, section.name);
            put_uleb(
                w, static_cast<uint32_t>(std::countr_zero(section.alignment)));
            put_uleb(w, section.segment_flags);
        }
        subsection_end(at);
    }
    if (!w->init_functions.empty()) {
        size_t at = subsection_start(linking_init_funcs);
        put_uleb(w, w->init_functions.size());
        for (const InitFunction &f : w->init_functions) {
            put_uleb(w, f.priority);
            put_uleb(w, f.symbol);
        }
        subsection_end(at);
    }
    if (!w->comdats.empty()) {
        /* by group name (MC keeps them in a std::map) */
        std::sort(w->comdats.begin(), w->comdats.end(),
                  [](const ComdatEntry &a, const ComdatEntry &b) {
                      int order =
                          memcmp(a.group.text, b.group.text,
                                 std::min(a.group.length, b.group.length));
                      if (order)
                          return order < 0;
                      if (a.group.length != b.group.length)
                          return a.group.length < b.group.length;
                      return a.order < b.order;
                  });
        uint32_t groups = 0;
        for (uint32_t i = 0; i < w->comdats.size(); i++)
            if (!i ||
                w->comdats[i].group.length != w->comdats[i - 1].group.length ||
                memcmp(w->comdats[i].group.text, w->comdats[i - 1].group.text,
                       w->comdats[i].group.length))
                groups++;
        size_t at = subsection_start(linking_comdat_info);
        put_uleb(w, groups);
        for (uint32_t i = 0; i < w->comdats.size();) {
            uint32_t j = i;
            while (j < w->comdats.size() &&
                   w->comdats[j].group.length == w->comdats[i].group.length &&
                   !memcmp(w->comdats[j].group.text, w->comdats[i].group.text,
                           w->comdats[i].group.length))
                j++;
            put_name(w, w->comdats[i].group);
            put_uleb(w, 0);
            put_uleb(w, j - i);
            for (uint32_t k = i; k < j; k++) {
                put_byte(w, w->comdats[k].kind);
                uint32_t index = w->comdats[k].index;
                if (w->comdats[k].kind == comdat_section)
                    index = m->sections[w->custom_sections[index]].output_index;
                put_uleb(w, index);
            }
            i = j;
        }
        subsection_end(at);
    }
    section_end(w, s);
}

struct OutputRelocation {
    uint64_t offset;
    Reloc type;
    uint32_t index;
    int64_t addend;
    uint32_t order;
};

void relocations_write(Writer *w, uint32_t section_index, const char *name,
                       common::vector<OutputRelocation> *relocations)
{
    if (relocations->empty())
        return;
    std::sort(relocations->begin(), relocations->end(),
              [](const OutputRelocation &a, const OutputRelocation &b) {
                  if (a.offset != b.offset)
                      return a.offset < b.offset;
                  return a.order < b.order;
              });
    common::Buffer section_name = {};
    common::buffer_format_append(&section_name, "reloc.%s", name);
    OpenSection s =
        custom_start(w, {.text = section_name.p,
                         .length = static_cast<uint32_t>(section_name.n)});
    common::buffer_release(&section_name);
    put_uleb(w, section_index);
    put_uleb(w, relocations->size());
    for (const OutputRelocation &r : *relocations) {
        put_byte(w, static_cast<uint8_t>(r.type));
        put_uleb(w, r.offset);
        put_uleb(w, r.index);
        if (reloc_has_addend(r.type))
            put_sleb(w, r.addend);
    }
    section_end(w, s);
}

void relocations_gather(Writer *w, const Section &section,
                        common::vector<OutputRelocation> *out)
{
    Module *m = w->m;
    for (const Relocation &r : section.relocations) {
        uint32_t index = 0;
        if (r.type == Reloc::TypeIndexLeb)
            index = w->type_of_signature[m->symbols[r.symbol].signature];
        else
            index = m->symbols[r.symbol].symbol_index;
        out->push_back({.offset = r.offset + section.section_offset,
                        .type = r.type,
                        .index = index,
                        .addend = r.addend,
                        .order = out->size()});
    }
}

void writer_release(Writer *w)
{
    w->type_of_signature.release();
    w->types.release();
    w->imports.release();
    w->functions.release();
    w->globals.release();
    w->tables.release();
    w->tags.release();
    w->exports.release();
    w->segments.release();
    w->custom_sections.release();
    w->comdats.release();
    w->data_locations.release();
    w->symbol_infos.release();
    w->table_elements.release();
    w->init_functions.release();
    w->section_function.release();
}

bool object_build(Writer *w)
{
    Module *m = w->m;
    if (!sections_lay_out(m))
        return false;
    /* MC's executePostLayoutBinding */
    uint32_t table = symbol_get(m, "__indirect_function_table", 25);
    if (m->symbols[table].no_strip)
        symbol_register(m, table);
    for (uint32_t i = 0; i < m->sections.size(); i++)
        w->section_function.push_back(none);
    for (uint32_t index : m->registered) {
        const Symbol &s = m->symbols[index];
        if (!s.defined || s.variable || s.kind != SymbolKind::Function)
            continue;
        if (w->section_function[s.section] != none)
            return error(m, "section already has a defining function: %.*s",
                         static_cast<int>(m->sections[s.section].name.length),
                         m->sections[s.section].name.text);
        w->section_function[s.section] = index;
    }
    for (uint32_t i = 0; i < m->sections.size(); i++)
        for (uint32_t j = 0; j < m->sections[i].fixups.size(); j++) {
            Fixup f = m->sections[i].fixups[j];
            if (!fixup_record(w, i, f))
                return false;
        }
    m->line = 0;
    if (!imports_collect(w))
        return false;
    sections_collect(w);
    if (!definitions_collect(w))
        return false;
    symbol_table_collect(w);
    table_elements_collect(w, SectionKind::Text);
    table_elements_collect(w, SectionKind::Data);
    if (!init_functions_collect(w))
        return false;

    static const std::array<uint8_t, 8> header = {0, 'a', 's', 'm', 1, 0, 0, 0};
    common::buffer_append(w->out, header.data(), header.size());
    types_write(w);
    imports_write(w);
    functions_write(w);
    tables_write(w);
    tags_write(w);
    globals_write(w);
    exports_write(w);
    elements_write(w);
    data_count_write(w);
    code_write(w);
    data_write(w);
    for (uint32_t function : w->functions)
        relocations_apply(w, m->sections[m->symbols[function].section],
                          w->code_contents);
    for (uint32_t index : w->segments)
        relocations_apply(w, m->sections[index], w->data_contents);
    for (uint32_t index : w->custom_sections)
        custom_write(w, index);
    linking_write(w);
    common::vector<OutputRelocation> relocations = {};
    for (uint32_t function : w->functions)
        relocations_gather(w, m->sections[m->symbols[function].section],
                           &relocations);
    relocations_write(w, w->code_section_index, "CODE", &relocations);
    relocations.clear();
    for (uint32_t index : w->segments)
        relocations_gather(w, m->sections[index], &relocations);
    relocations_write(w, w->data_section_index, "DATA", &relocations);
    for (uint32_t index : w->custom_sections) {
        const Section &section = m->sections[index];
        relocations.clear();
        relocations_gather(w, section, &relocations);
        Name name = section.name;
        if (name_starts_with(name, ".custom_section.")) {
            name.text += 16;
            name.length -= 16;
        }
        Name copy = name_copy(m, name.text, name.length);
        relocations_write(w, section.output_index, copy.text, &relocations);
    }
    relocations.release();
    if (w->producers != none)
        custom_write(w, w->producers);
    if (w->target_features != none)
        custom_write(w, w->target_features);
    return !m->failed;
}

} // namespace

/* the value of a symbol set to a constant (`.set NAME, 3`), also through
   other such symbols */
bool absolute_value(Module *m, uint32_t symbol, int64_t *value)
{
    int64_t total = 0;
    for (int depth = 0; depth < 64; depth++) {
        const Symbol &s = m->symbols[symbol];
        if (!s.variable || s.alias.b != none || s.alias.modifier)
            return false;
        total += s.alias.constant;
        if (s.alias.a == none) {
            *value = total;
            return true;
        }
        symbol = s.alias.a;
    }
    return false;
}

/* a - b + constant when that is a constant: no symbol, or two of one section;
   a symbol set to a constant counts as that constant */
bool expression_evaluate(Module *m, const Expression &given, int64_t *value)
{
    Expression e = given;
    int64_t absolute = 0;
    if (e.a != none && !e.modifier && absolute_value(m, e.a, &absolute)) {
        e.constant += absolute;
        e.a = none;
    }
    if (e.b != none && absolute_value(m, e.b, &absolute)) {
        e.constant -= absolute;
        e.b = none;
    }
    if (e.a == none && e.b == none) {
        *value = e.constant;
        return true;
    }
    if (e.a == none || e.b == none || e.modifier)
        return false;
    const Symbol &a = m->symbols[e.a];
    const Symbol &b = m->symbols[e.b];
    if (!a.defined || !b.defined || a.section != b.section)
        return false;
    *value = static_cast<int64_t>(a.address - b.address) + e.constant;
    return true;
}

bool object_write(Module *m, common::Buffer *out)
{
    Writer writer = {};
    writer.m = m;
    writer.out = out;
    writer.is_64 = !m->options.wasm32;
    writer.producers = none;
    writer.target_features = none;
    bool ok = object_build(&writer);
    writer_release(&writer);
    return ok;
}

} // namespace wasm
