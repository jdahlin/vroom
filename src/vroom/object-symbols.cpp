/* object-symbols.cpp: ELF, Mach-O, COFF and WebAssembly (object-symbols.h). */
#include "object-symbols.h"

#include "common/bytes.h"
#include "common/leb128.h"

namespace vroom
{

using Names = common::Owned<common::vector<std::string_view>>;

namespace
{
/* a file read by offsets; what is outside of it reads as 0 and is remembered */
class Bytes
{
  public:
    explicit Bytes(std::string_view its_file) : file(its_file)
    {
    }

    bool has(uint64_t offset, uint64_t size)
    {
        if (offset <= file.size() && size <= file.size() - offset)
            return true;
        is_damaged = true;
        return false;
    }
    uint8_t u8(uint64_t offset)
    {
        return has(offset, 1) ? static_cast<uint8_t>(file[offset]) : 0;
    }
    uint16_t u16(uint64_t offset)
    {
        return has(offset, 2) ? common::vbytes_load_u16(file.data() + offset)
                              : 0;
    }
    uint32_t u32(uint64_t offset)
    {
        return has(offset, 4) ? common::vbytes_load_u32(file.data() + offset)
                              : 0;
    }
    uint64_t u64(uint64_t offset)
    {
        return has(offset, 8) ? common::vbytes_load_u64(file.data() + offset)
                              : 0;
    }
    std::string_view part(uint64_t offset, uint64_t size)
    {
        return has(offset, size) ? std::string_view(file.data() + offset, size)
                                 : std::string_view();
    }
    /* up to a zero byte, which has to come before `end` */
    std::string_view text(uint64_t offset, uint64_t end)
    {
        if (offset > end || !has(offset, end - offset))
            return {};
        std::string_view name(file.data() + offset, end - offset);
        const size_t size = name.find('\0');
        if (size == name.npos) {
            is_damaged = true;
            return {};
        }
        name.remove_suffix(name.size() - size);
        return name;
    }
    ObjectReading ended() const
    {
        return is_damaged ? ObjectReading::Damaged : ObjectReading::Read;
    }

    std::string_view file;

  private:
    bool is_damaged = false;
};
} // namespace

/* ---- ELF, 64 bits and little-endian ---- */

static ObjectReading elf_read(Bytes &file, Names &to)
{
    static constexpr uint32_t symbol_table = 2, section_size = 64,
                              symbol_size = 24;
    static constexpr uint8_t section_type = 3, file_type = 4;
    if (file.u8(4) != 2 || file.u8(5) != 1)
        return ObjectReading::Unsupported;
    const uint64_t sections = file.u64(40);
    uint64_t count = file.u16(60);
    if (!sections)
        return file.ended();
    if (!count) /* more than its field holds */
        count = file.u64(sections + 32);
    if (count > file.file.size() / section_size)
        return ObjectReading::Damaged;
    for (uint64_t i = 0; i < count; i++) {
        const uint64_t section = sections + i * section_size;
        if (file.u32(section + 4) != symbol_table)
            continue;
        const uint64_t symbols = file.u64(section + 24);
        const uint64_t size = file.u64(section + 32);
        const uint64_t link = file.u32(section + 40);
        if (link >= count || !file.has(symbols, size))
            return ObjectReading::Damaged;
        const uint64_t names = file.u64(sections + link * section_size + 24);
        const uint64_t names_size =
            file.u64(sections + link * section_size + 32);
        if (!file.has(names, names_size))
            return ObjectReading::Damaged;
        for (uint64_t at = symbol_size; at + symbol_size <= size;
             at += symbol_size) {
            const uint64_t symbol = symbols + at;
            const uint8_t info = file.u8(symbol + 4);
            const uint8_t type = info & 15;
            const bool is_local = !(info >> 4);
            const bool is_defined = file.u16(symbol + 6) != 0;
            if (is_local || !is_defined || type == section_type ||
                type == file_type)
                continue;
            to.push_back(
                file.text(names + file.u32(symbol), names + names_size));
        }
    }
    return file.ended();
}

/* ---- Mach-O, 64 bits ---- */

static ObjectReading mach_read(Bytes &file, Names &to)
{
    static constexpr uint32_t symbol_table = 2, symbol_size = 16;
    static constexpr uint8_t debugging = 0xe0, type_mask = 0x0e, external = 1;
    const uint32_t count = file.u32(16);
    uint64_t command = 32;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t size = file.u32(command + 4);
        if (size < 8)
            return ObjectReading::Damaged;
        if (file.u32(command) == symbol_table) {
            const uint64_t symbols = file.u32(command + 8);
            const uint32_t symbol_count = file.u32(command + 12);
            const uint64_t names = file.u32(command + 16);
            const uint64_t names_end = names + file.u32(command + 20);
            if (!file.has(symbols, uint64_t{symbol_count} * symbol_size))
                return ObjectReading::Damaged;
            for (uint32_t s = 0; s < symbol_count; s++) {
                const uint64_t symbol = symbols + uint64_t{s} * symbol_size;
                const uint8_t type = file.u8(symbol + 4);
                /* (an undefined one with a value is a common symbol) */
                const bool is_defined =
                    (type & type_mask) || file.u64(symbol + 8);
                if ((type & debugging) || !(type & external) || !is_defined)
                    continue;
                to.push_back(file.text(names + file.u32(symbol), names_end));
            }
        }
        command += size;
    }
    return file.ended();
}

/* ---- COFF ---- */

/* one function or variable of a DLL, in an import library */
static ObjectReading import_read(Bytes &file, Storage &storage, Names &to)
{
    static constexpr uint32_t header_size = 20;
    static constexpr uint16_t type_mask = 3, data = 1;
    const std::string_view name = file.text(header_size, file.file.size());
    if (file.ended() != ObjectReading::Read)
        return file.ended();
    to.push_back(storage.text_join({"__imp_", name}));
    if ((file.u16(18) & type_mask) != data)
        to.push_back(name);
    return ObjectReading::Read;
}

static ObjectReading coff_read(Bytes &file, bool is_big, Names &to)
{
    static constexpr uint8_t external = 2, weak_external = 105;
    static constexpr uint32_t search_alias = 3;
    const uint64_t symbols = file.u32(is_big ? 48 : 8);
    const uint64_t count = file.u32(is_big ? 52 : 12);
    const uint32_t symbol_size = is_big ? 20 : 18;
    if (!symbols || !count)
        return file.ended();
    const uint64_t names = symbols + count * symbol_size;
    if (!file.has(symbols, count * symbol_size))
        return ObjectReading::Damaged;
    const uint64_t names_end = names + file.u32(names);
    for (uint64_t i = 0; i < count; i++) {
        const uint64_t symbol = symbols + i * symbol_size;
        const uint64_t after_section = symbol + (is_big ? 16 : 14);
        const uint32_t section =
            is_big ? file.u32(symbol + 12) : file.u16(symbol + 12);
        const uint8_t storage_class = file.u8(after_section + 2);
        i += file.u8(after_section + 3); /* what belongs to this one */
        /* (section 0 with a value is a common symbol) */
        bool is_defined = section || file.u32(symbol + 8);
        if (storage_class == weak_external && !is_defined)
            is_defined = file.u32(symbol + symbol_size + 4) == search_alias;
        if ((storage_class != external && storage_class != weak_external) ||
            !is_defined)
            continue;
        if (file.u32(symbol)) {
            std::string_view name = file.part(symbol, 8);
            const size_t size = name.find('\0');
            if (size != name.npos)
                name.remove_suffix(name.size() - size);
            to.push_back(name);
        } else {
            to.push_back(file.text(names + file.u32(symbol + 4), names_end));
        }
    }
    return file.ended();
}

/* ---- WebAssembly ---- */

namespace
{
/* read from front to back; after its end all numbers are 0 */
class WasmReader
{
  public:
    explicit WasmReader(std::string_view text)
        : at(bytes_of(text)), end(at + text.size())
    {
    }
    uint64_t number()
    {
        uint64_t value = 0;
        if (is_damaged || !common::leb128_unsigned_load(&at, end, &value)) {
            is_damaged = true;
            return 0;
        }
        return value;
    }
    std::string_view part(uint64_t size)
    {
        if (is_damaged || size > static_cast<uint64_t>(end - at)) {
            is_damaged = true;
            return {};
        }
        const void *begin = at;
        at += size;
        return {static_cast<const char *>(begin), size};
    }
    std::string_view name()
    {
        return part(number());
    }
    bool goes_on() const
    {
        return !is_damaged && at < end;
    }
    bool damaged() const
    {
        return is_damaged;
    }

  private:
    static const uint8_t *bytes_of(std::string_view text)
    {
        const void *begin = text.data();
        return static_cast<const uint8_t *>(begin);
    }
    const uint8_t *at;
    const uint8_t *end;
    bool is_damaged = false;
};
} // namespace

static bool wasm_symbols_read(std::string_view table, Names &to)
{
    static constexpr uint64_t binding_local = 2, undefined = 16,
                              explicit_name = 64;
    static constexpr uint64_t data = 1, section = 3;
    WasmReader reader(table);
    const uint64_t count = reader.number();
    for (uint64_t i = 0; i < count && !reader.damaged(); i++) {
        const uint64_t kind = reader.number();
        const uint64_t flags = reader.number();
        std::string_view name;
        if (kind == data) {
            name = reader.name();
            if (!(flags & undefined)) {
                reader.number(); /* its segment, offset and size */
                reader.number();
                reader.number();
            }
        } else {
            reader.number(); /* its index */
            if (kind != section &&
                (!(flags & undefined) || (flags & explicit_name)))
                name = reader.name();
        }
        if (kind != section && !(flags & (undefined | binding_local)) &&
            !reader.damaged())
            to.push_back(name);
    }
    return !reader.damaged();
}

static ObjectReading wasm_read(std::string_view file, Names &to)
{
    static constexpr uint64_t custom = 0, symbol_table = 8;
    WasmReader sections(file);
    sections.part(8);
    while (sections.goes_on()) {
        const uint64_t kind = sections.number();
        WasmReader section(sections.name());
        if (kind != custom || section.name() != "linking")
            continue;
        section.number(); /* its version */
        while (section.goes_on()) {
            const uint64_t part = section.number();
            const std::string_view contents = section.name();
            if (part == symbol_table && !wasm_symbols_read(contents, to))
                return ObjectReading::Damaged;
        }
        if (section.damaged())
            return ObjectReading::Damaged;
    }
    return sections.damaged() ? ObjectReading::Damaged : ObjectReading::Read;
}

/* ---- which ---- */

ObjectReading object_symbols_read(std::string_view file, Storage &storage,
                                  Names &to)
{
    using std::string_view_literals::operator""sv;
    Bytes bytes(file);
    if (file.starts_with("\x7f"
                         "ELF"sv))
        return elf_read(bytes, to);
    if (file.starts_with("\xcf\xfa\xed\xfe"sv))
        return mach_read(bytes, to);
    if (file.starts_with("\0asm"sv))
        return wasm_read(file, to);
    /* Mach-O of 32 bits and of several processors, and LLVM's own format */
    for (const std::string_view start :
         {"\xce\xfa\xed\xfe"sv, "\xca\xfe\xba\xbe"sv, "\xca\xfe\xba\xbf"sv,
          "BC\xc0\xde"sv, "\xde\xc0\x17\x0b"sv})
        if (file.starts_with(start))
            return ObjectReading::Unsupported;
    if (file.starts_with("\0\0\xff\xff"sv)) {
        if (bytes.u16(4))
            return coff_read(bytes, true, to);
        return import_read(bytes, storage, to);
    }
    /* COFF begins with the processor: x86-64, arm64, x86 */
    if (file.size() >= 20 &&
        (file.starts_with("\x64\x86"sv) || file.starts_with("\x64\xaa"sv) ||
         file.starts_with("\x4c\x01"sv)))
        return coff_read(bytes, false, to);
    return ObjectReading::NoObject;
}

} // namespace vroom
