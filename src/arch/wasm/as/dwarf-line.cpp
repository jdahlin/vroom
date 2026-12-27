/*
 * The WebAssembly assembler's line table: the `.file` and `.loc` directives
 * of the text as a .debug_line section (and, for DWARF 5, .debug_line_str),
 * the bytes LLVM MC's MCDwarfLineTable writes: one sequence per function
 * section, DW_LNE_set_address with a relocation at its start, special
 * opcodes by MC's rules after it.
 */
#include <string.h>
#include "common/leb128.h"
#include "was.h"

namespace wasm
{

namespace
{

/* DWARF's line number program */
inline constexpr uint8_t lns_copy = 1;
inline constexpr uint8_t lns_advance_pc = 2;
inline constexpr uint8_t lns_advance_line = 3;
inline constexpr uint8_t lns_set_file = 4;
inline constexpr uint8_t lns_set_column = 5;
inline constexpr uint8_t lns_negate_stmt = 6;
inline constexpr uint8_t lns_set_basic_block = 7;
inline constexpr uint8_t lns_const_add_pc = 8;
inline constexpr uint8_t lns_set_prologue_end = 10;
inline constexpr uint8_t lns_set_epilogue_begin = 11;
inline constexpr uint8_t lns_set_isa = 12;
inline constexpr uint8_t lne_end_sequence = 1;
inline constexpr uint8_t lne_set_address = 2;
inline constexpr uint8_t lne_set_discriminator = 4;
inline constexpr int64_t line_base = -5;
inline constexpr int64_t line_range = 14;
inline constexpr int64_t opcode_base = 13;
inline constexpr int64_t end_sequence = INT64_MAX;

inline constexpr uint8_t lnct_path = 1;
inline constexpr uint8_t lnct_directory_index = 2;
inline constexpr uint8_t lnct_md5 = 5;
inline constexpr uint8_t form_udata = 0x0f;
inline constexpr uint8_t form_data16 = 0x1e;
inline constexpr uint8_t form_line_strp = 0x1f;

struct Table {
    Module *m{};
    Section *out{};             /* .debug_line */
    uint32_t strings_section{}; /* .debug_line_str, or none */
    common::Buffer strings{};
    common::vector<Name> directories;
    uint32_t address_size{};
};

bool same(Name a, Name b)
{
    return a.length == b.length &&
           (!a.length || !memcmp(a.text, b.text, a.length));
}

void put(Table *t, uint8_t byte)
{
    common::buffer_append(&t->out->bytes, &byte, 1);
}

void put_uleb(Table *t, uint64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_unsigned_store(scratch.data(), value);
    common::buffer_append(&t->out->bytes, scratch.data(), n);
}

void put_sleb(Table *t, int64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_signed_store(scratch.data(), value);
    common::buffer_append(&t->out->bytes, scratch.data(), n);
}

void put_u32(Table *t, uint32_t value)
{
    common::buffer_append(&t->out->bytes, &value, 4);
}

void patch_u32(Table *t, size_t at, uint32_t value)
{
    memcpy(t->out->bytes.p + at, &value, 4);
}

/* a field that is `symbol + addend`, relocated */
void put_reference(Table *t, uint32_t symbol, int64_t addend, uint32_t size)
{
    Fixup f = {};
    f.offset = static_cast<uint32_t>(t->out->bytes.n);
    f.pieces_before = t->out->pieces.size();
    f.kind = FixupKind::Data4;
    if (size == 8)
        f.kind = FixupKind::Data8;
    f.value.a = symbol;
    f.value.constant = addend;
    t->out->fixups.push_back(f);
    static const std::array<uint8_t, 8> zeros = {};
    common::buffer_append(&t->out->bytes, zeros.data(), size);
}

/* a string of .debug_line_str: its offset, one copy of each */
void put_string_reference(Table *t, Name text)
{
    Module *m = t->m;
    size_t offset = 0;
    bool found = false;
    while (offset < t->strings.n) {
        size_t n = strlen(t->strings.p + offset);
        if (n == text.length && !memcmp(t->strings.p + offset, text.text, n)) {
            found = true;
            break;
        }
        offset += n + 1;
    }
    if (!found) {
        offset = t->strings.n;
        common::buffer_append(&t->strings, text.text, text.length);
        common::buffer_append(&t->strings, "", 1);
    }
    uint32_t begin = m->sections[t->strings_section].begin_symbol;
    symbol_register(m, begin);
    put_reference(t, begin, static_cast<int64_t>(offset), 4);
}

/* MCDwarfLineAddr::encode */
void advance(Table *t, int64_t line_delta, uint64_t address_delta)
{
    const uint64_t max_special = (255 - opcode_base) / line_range;
    if (line_delta == end_sequence) {
        if (address_delta == max_special) {
            put(t, lns_const_add_pc);
        } else if (address_delta) {
            put(t, lns_advance_pc);
            put_uleb(t, address_delta);
        }
        put(t, 0);
        put(t, 1);
        put(t, lne_end_sequence);
        return;
    }
    int64_t biased = line_delta - line_base;
    bool need_copy = false;
    if (biased < 0 || biased >= line_range || biased + opcode_base > 255) {
        put(t, lns_advance_line);
        put_sleb(t, line_delta);
        line_delta = 0;
        biased = 0 - line_base;
        need_copy = true;
    }
    if (line_delta == 0 && address_delta == 0) {
        put(t, lns_copy);
        return;
    }
    biased += opcode_base;
    if (address_delta < 256 + max_special) {
        uint64_t opcode = static_cast<uint64_t>(biased) +
                          address_delta * static_cast<uint64_t>(line_range);
        if (opcode <= 255) {
            put(t, static_cast<uint8_t>(opcode));
            return;
        }
        opcode =
            static_cast<uint64_t>(biased) +
            (address_delta - max_special) * static_cast<uint64_t>(line_range);
        if (opcode <= 255) {
            put(t, lns_const_add_pc);
            put(t, static_cast<uint8_t>(opcode));
            return;
        }
    }
    put(t, lns_advance_pc);
    put_uleb(t, address_delta);
    if (need_copy)
        put(t, lns_copy);
    else
        put(t, static_cast<uint8_t>(biased));
}

/* a label of the line program: an unnamed symbol at a section's offset */
uint32_t label_make(Module *m, uint32_t section, uint32_t offset)
{
    Symbol s = {};
    s.name = {.text = "", .length = 0};
    s.kind = SymbolKind::None;
    s.temporary = true;
    s.signature = none;
    s.defined = true;
    s.section = section;
    s.offset = offset;
    s.symbol_index = none;
    s.wasm_index = none;
    m->symbols.push_back(s);
    return m->symbols.size() - 1;
}

/* MCDwarfLineTable::emitOne: the rows of one section, a sequence */
void sequence_emit(Table *t, uint32_t section)
{
    Module *m = t->m;
    uint32_t file = 1;
    uint32_t last_line = 1;
    uint32_t column = 0;
    uint32_t isa = 0;
    uint32_t discriminator = 0;
    uint8_t flags = line_is_stmt;
    bool first = true;
    uint32_t last_offset = 0;
    for (uint32_t i = 0; i < m->line_rows.size(); i++) {
        LineRow row = m->line_rows[i];
        if (row.section != section)
            continue;
        int64_t line_delta = static_cast<int64_t>(row.line) - last_line;
        if (file != row.file) {
            file = row.file;
            put(t, lns_set_file);
            put_uleb(t, file);
        }
        if (column != row.column) {
            column = row.column;
            put(t, lns_set_column);
            put_uleb(t, column);
        }
        if (discriminator != row.discriminator && m->dwarf_version >= 4) {
            discriminator = row.discriminator;
            put(t, 0);
            put_uleb(t, common::leb128_unsigned_length(discriminator) + 1);
            put(t, lne_set_discriminator);
            put_uleb(t, discriminator);
        }
        if (isa != row.isa) {
            isa = row.isa;
            put(t, lns_set_isa);
            put_uleb(t, isa);
        }
        if ((row.flags ^ flags) & line_is_stmt) {
            flags = row.flags;
            put(t, lns_negate_stmt);
        }
        if (row.flags & line_basic_block)
            put(t, lns_set_basic_block);
        if (row.flags & line_prologue_end)
            put(t, lns_set_prologue_end);
        if (row.flags & line_epilogue_begin)
            put(t, lns_set_epilogue_begin);
        if (first) {
            put(t, 0);
            put_uleb(t, t->address_size + 1);
            put(t, lne_set_address);
            put_reference(t, label_make(m, section, row.offset), 0,
                          t->address_size);
            advance(t, line_delta, 0);
        } else {
            advance(t, line_delta, row.offset - last_offset);
        }
        discriminator = 0;
        last_line = row.line;
        last_offset = row.offset;
        first = false;
    }
    if (!first)
        advance(t, end_sequence, m->sections[section].bytes.n - last_offset);
}

/* MCDwarfLineTableHeader::tryGetFile: the directory and the name of a file */
void file_place(Table *t, LineFile *file)
{
    Module *m = t->m;
    Name directory = file->directory_name;
    if (same(directory, m->root_directory))
        directory.length = 0;
    if (!directory.length) {
        /* the directory part of the name, when it has one */
        uint32_t slash = file->name.length;
        while (slash && file->name.text[slash - 1] != '/')
            slash--;
        if (slash && slash < file->name.length) {
            directory = {.text = file->name.text, .length = slash - 1};
            if (slash == 1)
                directory.length = 1;
            file->name = {.text = file->name.text + slash,
                          .length = file->name.length - slash};
        }
    }
    file->directory = 0;
    if (!directory.length)
        return;
    for (uint32_t i = 0; i < t->directories.size(); i++)
        if (same(t->directories[i], directory)) {
            file->directory = i + 1;
            return;
        }
    t->directories.push_back(directory);
    file->directory = t->directories.size();
}

void file_entry_v5(Table *t, const LineFile &file, bool md5)
{
    put_string_reference(t, file.name);
    put_uleb(t, file.directory);
    if (md5)
        common::buffer_append(&t->out->bytes, file.md5.data(), 16);
}

bool tables_emit(Table *t)
{
    Module *m = t->m;
    bool all_md5 = true;
    bool root_is_set = !m->line_files.empty() && m->line_files[0].used;
    for (uint32_t i = 0; i < m->line_files.size(); i++) {
        LineFile *file = &m->line_files[i];
        if (!file->used)
            continue;
        if (file->has_source)
            return error(m, "'.file' with source is not supported");
        all_md5 = all_md5 && file->has_md5;
        if (i)
            file_place(t, file);
    }
    for (uint32_t i = 1; i < m->line_files.size(); i++)
        if (!m->line_files[i].used)
            return error(m, "file number %u is not assigned", i);
    if (m->dwarf_version < 5) {
        for (Name directory : t->directories) {
            common::buffer_append(&t->out->bytes, directory.text,
                                  directory.length);
            put(t, 0);
        }
        put(t, 0);
        for (uint32_t i = 1; i < m->line_files.size(); i++) {
            const LineFile &file = m->line_files[i];
            common::buffer_append(&t->out->bytes, file.name.text,
                                  file.name.length);
            put(t, 0);
            put_uleb(t, file.directory);
            put_uleb(t, 0);
            put_uleb(t, 0);
        }
        put(t, 0);
        return true;
    }
    put(t, 1);
    put_uleb(t, lnct_path);
    put_uleb(t, form_line_strp);
    put_uleb(t, t->directories.size() + 1);
    put_string_reference(t, m->root_directory);
    for (Name directory : t->directories)
        put_string_reference(t, directory);
    uint8_t entries = 2;
    if (all_md5)
        entries++;
    put(t, entries);
    put_uleb(t, lnct_path);
    put_uleb(t, form_line_strp);
    put_uleb(t, lnct_directory_index);
    put_uleb(t, form_udata);
    if (all_md5) {
        put_uleb(t, lnct_md5);
        put_uleb(t, form_data16);
    }
    put_uleb(t, std::max<uint32_t>(m->line_files.size(), 1));
    if (root_is_set) {
        LineFile root = m->line_files[0];
        root.directory = 0;
        file_entry_v5(t, root, all_md5);
    } else if (m->line_files.size() > 1) {
        file_entry_v5(t, m->line_files[1], all_md5);
    }
    for (uint32_t i = 1; i < m->line_files.size(); i++)
        file_entry_v5(t, m->line_files[i], all_md5);
    return true;
}

} // namespace

bool line_table_emit(Module *m)
{
    Table table = {};
    Table *t = &table;
    t->m = m;
    t->address_size = 8;
    if (m->options.wasm32)
        t->address_size = 4;
    uint32_t line_section =
        section_get(m, {.text = ".debug_line", .length = 11},
                    SectionKind::Metadata, 0, none);
    symbol_register(m, m->sections[line_section].begin_symbol);
    t->strings_section = none;
    if (m->dwarf_version >= 5)
        t->strings_section =
            section_get(m, {.text = ".debug_line_str", .length = 15},
                        SectionKind::Metadata, 0, none);
    t->out = &m->sections[line_section];
    /* (an alignment at a section's start takes no bytes; a later one or a
       symbolic LEB would make the address deltas MC's fixups) */
    for (const LineRow &row : m->line_rows)
        for (const Piece &piece : m->sections[row.section].pieces)
            if (piece.at || piece.kind != PieceKind::Align)
                return error(m, "'.loc' in a section with alignments");

    size_t unit_at = t->out->bytes.n;
    put_u32(t, 0);
    size_t unit_start = t->out->bytes.n;
    put(t, static_cast<uint8_t>(m->dwarf_version));
    put(t, 0);
    if (m->dwarf_version >= 5) {
        put(t, static_cast<uint8_t>(t->address_size));
        put(t, 0);
    }
    size_t prologue_at = t->out->bytes.n;
    put_u32(t, 0);
    size_t prologue_start = t->out->bytes.n;
    put(t, 1);
    if (m->dwarf_version >= 4)
        put(t, 1);
    put(t, 1);
    put(t, static_cast<uint8_t>(line_base));
    put(t, static_cast<uint8_t>(line_range));
    put(t, static_cast<uint8_t>(opcode_base));
    static const std::array<uint8_t, 12> lengths = {0, 1, 1, 1, 1, 0,
                                                    0, 0, 1, 0, 0, 1};
    common::buffer_append(&t->out->bytes, lengths.data(), lengths.size());
    bool ok = tables_emit(t);
    if (ok) {
        patch_u32(t, prologue_at,
                  static_cast<uint32_t>(t->out->bytes.n - prologue_start));
        /* a sequence per section, in the order of their first rows */
        for (uint32_t i = 0; i < m->line_rows.size(); i++) {
            uint32_t section = m->line_rows[i].section;
            bool seen = false;
            for (uint32_t j = 0; j < i && !seen; j++)
                seen = m->line_rows[j].section == section;
            if (!seen)
                sequence_emit(t, section);
        }
        patch_u32(t, unit_at,
                  static_cast<uint32_t>(t->out->bytes.n - unit_start));
        if (t->strings_section != none) {
            Section *strings = &m->sections[t->strings_section];
            symbol_register(m, strings->begin_symbol);
            common::buffer_append(&strings->bytes, t->strings.p, t->strings.n);
        }
    }
    common::buffer_release(&t->strings);
    t->directories.release();
    return ok;
}

} // namespace wasm
