/* macho-debug-map.cpp: an object's compile unit, read from its DWARF (versions 2 to 5, 32-bit format, as
 * clang and vcc write it for Mach-O).  Only the first unit's own entry is read: its name and directory. */
#include "macho-debug-map.h"
#include "common/dwarf.h"
#include "common/leb128.h"
#include "macho-library.h"

#include <string.h>

namespace ld
{

namespace
{

/* a cursor in a section; past the end everything reads as 0 and `ok` is false */
struct Reader {
    std::string_view bytes;
    size_t at = 0;
    bool ok = true;

    bool has(uint64_t n)
    {
        ok = ok && at <= bytes.size() && n <= bytes.size() - at;
        return ok;
    }
    uint64_t fixed(size_t n)
    {
        uint64_t value = 0;
        if (!has(n))
            return 0;
        memcpy(&value, bytes.data() + at, n);
        at += n;
        return value;
    }
    uint64_t uleb()
    {
        const auto *from = static_cast<const uint8_t *>(
            static_cast<const void *>(bytes.data()));
        const uint8_t *p = from + at;
        uint64_t value = 0;
        ok = ok && at <= bytes.size() &&
             common::leb128_unsigned_load(&p, from + bytes.size(), &value);
        if (ok)
            at = static_cast<size_t>(p - from);
        return value;
    }
    void skip(uint64_t n)
    {
        if (has(n))
            at += n;
    }
    std::string_view string()
    {
        if (!has(1))
            return {};
        size_t end = bytes.find('\0', at);
        ok = end != std::string_view::npos;
        if (!ok)
            return {};
        std::string_view text = text_part(bytes, at, end - at);
        at = end + 1;
        return text;
    }
};

std::string_view string_at(std::string_view section, uint64_t offset)
{
    Reader reader{.bytes = section, .at = offset};
    return reader.string();
}

/* DWARF5 7.26: the unit's string INDEX, the first contribution's (its header is 8 bytes) */
std::string_view indexed_string(const DebugSections &sections, uint64_t index)
{
    constexpr uint64_t header = 8;
    if (index > sections.str_offsets.size())
        return {};
    Reader offsets{.bytes = sections.str_offsets, .at = header + 4 * index};
    uint64_t offset = offsets.fixed(4);
    if (!offsets.ok)
        return {};
    return string_at(sections.str, offset);
}

/* reads past one attribute's value (DWARF5 7.5.6); a string's text */
std::string_view attribute_read(const DebugSections &sections, Reader *info,
                                uint64_t form, unsigned address_size)
{
    switch (form) {
    case dwarf::DW_FORM_string:
        return info->string();
    case dwarf::DW_FORM_strp:
        return string_at(sections.str, info->fixed(4));
    case dwarf::DW_FORM_line_strp:
        return string_at(sections.line_str, info->fixed(4));
    case dwarf::DW_FORM_strx:
        return indexed_string(sections, info->uleb());
    case dwarf::DW_FORM_strx1:
    case dwarf::DW_FORM_strx2:
    case dwarf::DW_FORM_strx3:
    case dwarf::DW_FORM_strx4:
        return indexed_string(sections,
                              info->fixed(form - dwarf::DW_FORM_strx1 + 1));
    case dwarf::DW_FORM_addr:
        info->skip(address_size);
        break;
    case dwarf::DW_FORM_data1:
    case dwarf::DW_FORM_flag:
        info->skip(1);
        break;
    case dwarf::DW_FORM_data2:
        info->skip(2);
        break;
    case dwarf::DW_FORM_data4:
    case dwarf::DW_FORM_sec_offset:
        info->skip(4);
        break;
    case dwarf::DW_FORM_data8:
        info->skip(8);
        break;
    case dwarf::DW_FORM_data16:
        info->skip(16);
        break;
    case dwarf::DW_FORM_sdata:
    case dwarf::DW_FORM_udata:
    case dwarf::DW_FORM_addrx:
    case dwarf::DW_FORM_loclistx:
    case dwarf::DW_FORM_rnglistx:
        info->uleb();
        break;
    case dwarf::DW_FORM_block1:
        info->skip(info->fixed(1));
        break;
    case dwarf::DW_FORM_block2:
        info->skip(info->fixed(2));
        break;
    case dwarf::DW_FORM_block4:
        info->skip(info->fixed(4));
        break;
    case dwarf::DW_FORM_block:
    case dwarf::DW_FORM_exprloc:
        info->skip(info->uleb());
        break;
    case dwarf::DW_FORM_flag_present:
    case dwarf::DW_FORM_implicit_const:
        break;
    default:
        if (form >= dwarf::DW_FORM_addrx1 && form <= dwarf::DW_FORM_addrx4)
            info->skip(form - dwarf::DW_FORM_addrx1 + 1);
        else
            info->ok = false;
    }
    return {};
}

/* to the attributes of the declaration CODE in the table AT the offset (DWARF5 7.5.3) */
bool abbreviation_find(Reader *table, uint64_t code)
{
    while (uint64_t here = table->uleb()) {
        table->uleb(); /* the tag */
        table->skip(1);
        if (!table->ok || here == code)
            return table->ok;
        for (bool more = true; more && table->ok;) {
            uint64_t attribute = table->uleb(), form = table->uleb();
            if (form == dwarf::DW_FORM_implicit_const)
                table->uleb();
            more = attribute || form;
        }
    }
    return false;
}

} // namespace

bool compile_unit_read(const DebugSections &sections, CompileUnit *unit)
{
    /* DWARF5 7.5.1.1: the unit's header */
    Reader info{.bytes = sections.info};
    constexpr uint64_t dwarf64 = 0xffffffff;
    if (info.fixed(4) >= dwarf64)
        return false;
    uint64_t version = info.fixed(2);
    uint64_t table_offset = 0;
    unsigned address_size = 0;
    if (version >= 5) {
        info.skip(1);
        address_size = static_cast<unsigned>(info.fixed(1));
        table_offset = info.fixed(4);
    } else {
        table_offset = info.fixed(4);
        address_size = static_cast<unsigned>(info.fixed(1));
    }
    uint64_t code = info.uleb();
    Reader table{.bytes = sections.abbrev, .at = table_offset};
    if (!info.ok || !code || !abbreviation_find(&table, code))
        return false;
    for (;;) {
        uint64_t attribute = table.uleb(), form = table.uleb();
        if (form == dwarf::DW_FORM_implicit_const)
            table.uleb();
        if (!table.ok || (!attribute && !form))
            break;
        std::string_view text =
            attribute_read(sections, &info, form, address_size);
        if (!info.ok)
            break;
        if (attribute == dwarf::DW_AT_name)
            unit->name = text;
        if (attribute == dwarf::DW_AT_comp_dir)
            unit->directory = text;
    }
    return !unit->name.empty();
}

} // namespace ld
