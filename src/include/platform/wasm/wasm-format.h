/*
 * The WebAssembly binary format and its object-file conventions
 * (tool-conventions Linking.md): section ids, value types, the linking
 * section's subsections, symbol kinds and flags, relocation types.  Shared by
 * the assembler (arch/wasm/as), the object writer (platform/wasm/wasm.cpp)
 * and the linker (ld/wasmld.cpp).
 */
#ifndef VCC_PLATFORM_WASM_FORMAT_H
#define VCC_PLATFORM_WASM_FORMAT_H

#include <array>
#include <stddef.h>
#include <stdint.h>

namespace wasm
{

inline constexpr uint32_t page_size = 65536;
inline constexpr uint32_t linking_version = 2;

/* section ids */
enum class SectionId : uint8_t {
    Custom = 0,
    Type = 1,
    Import = 2,
    Function = 3,
    Table = 4,
    Memory = 5,
    Global = 6,
    Export = 7,
    Start = 8,
    Elem = 9,
    Code = 10,
    Data = 11,
    DataCount = 12,
    Tag = 13,
};

/* value types */
inline constexpr uint8_t type_i32 = 0x7f;
inline constexpr uint8_t type_i64 = 0x7e;
inline constexpr uint8_t type_f32 = 0x7d;
inline constexpr uint8_t type_f64 = 0x7c;
inline constexpr uint8_t type_v128 = 0x7b;
inline constexpr uint8_t type_funcref = 0x70;
inline constexpr uint8_t type_externref = 0x6f;
inline constexpr uint8_t type_exnref = 0x69;
inline constexpr uint8_t type_func = 0x60;
inline constexpr uint8_t type_void = 0x40;

/* import and export kinds */
inline constexpr uint8_t external_function = 0;
inline constexpr uint8_t external_table = 1;
inline constexpr uint8_t external_memory = 2;
inline constexpr uint8_t external_global = 3;
inline constexpr uint8_t external_tag = 4;

/* limits flags */
inline constexpr uint8_t limits_has_max = 1;
inline constexpr uint8_t limits_shared = 2;
inline constexpr uint8_t limits_is_64 = 4;

/* opcodes the writer and the linker emit themselves */
inline constexpr uint8_t op_unreachable = 0x00;
inline constexpr uint8_t op_end = 0x0b;
inline constexpr uint8_t op_call = 0x10;
inline constexpr uint8_t op_global_get = 0x23;
inline constexpr uint8_t op_global_set = 0x24;
inline constexpr uint8_t op_i32_const = 0x41;
inline constexpr uint8_t op_i64_const = 0x42;
inline constexpr uint8_t op_f32_const = 0x43;
inline constexpr uint8_t op_f64_const = 0x44;
inline constexpr uint8_t op_ref_null = 0xd0;
inline constexpr uint8_t op_ref_func = 0xd2;

/* data segment flags (the binary format's) */
inline constexpr uint32_t data_passive = 1;
inline constexpr uint32_t data_has_memory_index = 2;

/* segment flags (the linking section's) */
inline constexpr uint32_t segment_strings = 1;
inline constexpr uint32_t segment_tls = 2;
inline constexpr uint32_t segment_retain = 4;

/* subsections of the "linking" section */
inline constexpr uint8_t linking_segment_info = 5;
inline constexpr uint8_t linking_init_funcs = 6;
inline constexpr uint8_t linking_comdat_info = 7;
inline constexpr uint8_t linking_symbol_table = 8;

/* comdat entry kinds */
inline constexpr uint8_t comdat_data = 0;
inline constexpr uint8_t comdat_function = 1;
inline constexpr uint8_t comdat_section = 5;

/* symbol kinds */
enum class SymbolKind : uint8_t {
    Function = 0,
    Data = 1,
    Global = 2,
    Section = 3,
    Tag = 4,
    Table = 5,
    None = 255, /* not said yet: data when it is written */
};

/* symbol flags */
inline constexpr uint32_t symbol_weak = 0x1;
inline constexpr uint32_t symbol_local = 0x2;
inline constexpr uint32_t symbol_hidden = 0x4;
inline constexpr uint32_t symbol_undefined = 0x10;
inline constexpr uint32_t symbol_exported = 0x20;
inline constexpr uint32_t symbol_explicit_name = 0x40;
inline constexpr uint32_t symbol_no_strip = 0x80;
inline constexpr uint32_t symbol_tls = 0x100;
inline constexpr uint32_t symbol_absolute = 0x200;
inline constexpr uint32_t symbol_binding_mask = 0x3;
inline constexpr uint32_t symbol_visibility_mask = 0x4;

/* relocation types */
enum class Reloc : uint8_t {
    FunctionIndexLeb = 0,
    TableIndexSleb = 1,
    TableIndexI32 = 2,
    MemoryAddrLeb = 3,
    MemoryAddrSleb = 4,
    MemoryAddrI32 = 5,
    TypeIndexLeb = 6,
    GlobalIndexLeb = 7,
    FunctionOffsetI32 = 8,
    SectionOffsetI32 = 9,
    TagIndexLeb = 10,
    MemoryAddrRelSleb = 11,
    TableIndexRelSleb = 12,
    GlobalIndexI32 = 13,
    MemoryAddrLeb64 = 14,
    MemoryAddrSleb64 = 15,
    MemoryAddrI64 = 16,
    MemoryAddrRelSleb64 = 17,
    TableIndexSleb64 = 18,
    TableIndexI64 = 19,
    TableNumberLeb = 20,
    MemoryAddrTlsSleb = 21,
    FunctionOffsetI64 = 22,
    MemoryAddrLocrelI32 = 23,
    TableIndexRelSleb64 = 24,
    MemoryAddrTlsSleb64 = 25,
    FunctionIndexI32 = 26,
    Count = 27,
};

/* the name tool-conventions gives a relocation type */
constexpr const char *reloc_name(Reloc type)
{
    constexpr std::array<const char *, 27> names = {
        "R_WASM_FUNCTION_INDEX_LEB",     "R_WASM_TABLE_INDEX_SLEB",
        "R_WASM_TABLE_INDEX_I32",        "R_WASM_MEMORY_ADDR_LEB",
        "R_WASM_MEMORY_ADDR_SLEB",       "R_WASM_MEMORY_ADDR_I32",
        "R_WASM_TYPE_INDEX_LEB",         "R_WASM_GLOBAL_INDEX_LEB",
        "R_WASM_FUNCTION_OFFSET_I32",    "R_WASM_SECTION_OFFSET_I32",
        "R_WASM_TAG_INDEX_LEB",          "R_WASM_MEMORY_ADDR_REL_SLEB",
        "R_WASM_TABLE_INDEX_REL_SLEB",   "R_WASM_GLOBAL_INDEX_I32",
        "R_WASM_MEMORY_ADDR_LEB64",      "R_WASM_MEMORY_ADDR_SLEB64",
        "R_WASM_MEMORY_ADDR_I64",        "R_WASM_MEMORY_ADDR_REL_SLEB64",
        "R_WASM_TABLE_INDEX_SLEB64",     "R_WASM_TABLE_INDEX_I64",
        "R_WASM_TABLE_NUMBER_LEB",       "R_WASM_MEMORY_ADDR_TLS_SLEB",
        "R_WASM_FUNCTION_OFFSET_I64",    "R_WASM_MEMORY_ADDR_LOCREL_I32",
        "R_WASM_TABLE_INDEX_REL_SLEB64", "R_WASM_MEMORY_ADDR_TLS_SLEB64",
        "R_WASM_FUNCTION_INDEX_I32",
    };
    auto index = static_cast<size_t>(type);
    if (index >= names.size())
        return "R_WASM_UNKNOWN";
    return names[index];
}

/* the record of a relocation of this type ends in an addend */
constexpr bool reloc_has_addend(Reloc type)
{
    switch (type) {
    case Reloc::MemoryAddrLeb:
    case Reloc::MemoryAddrSleb:
    case Reloc::MemoryAddrI32:
    case Reloc::MemoryAddrRelSleb:
    case Reloc::MemoryAddrLeb64:
    case Reloc::MemoryAddrSleb64:
    case Reloc::MemoryAddrI64:
    case Reloc::MemoryAddrRelSleb64:
    case Reloc::MemoryAddrTlsSleb:
    case Reloc::MemoryAddrTlsSleb64:
    case Reloc::MemoryAddrLocrelI32:
    case Reloc::FunctionOffsetI32:
    case Reloc::FunctionOffsetI64:
    case Reloc::SectionOffsetI32:
        return true;
    default:
        return false;
    }
}

/* how many bytes the relocated field has, and how it is written */
enum class RelocField : uint8_t { Leb5, Sleb5, Leb10, Sleb10, I32, I64 };

constexpr RelocField reloc_field(Reloc type)
{
    switch (type) {
    case Reloc::TableIndexSleb:
    case Reloc::MemoryAddrSleb:
    case Reloc::MemoryAddrRelSleb:
    case Reloc::TableIndexRelSleb:
    case Reloc::MemoryAddrTlsSleb:
        return RelocField::Sleb5;
    case Reloc::TableIndexI32:
    case Reloc::MemoryAddrI32:
    case Reloc::FunctionOffsetI32:
    case Reloc::SectionOffsetI32:
    case Reloc::GlobalIndexI32:
    case Reloc::MemoryAddrLocrelI32:
    case Reloc::FunctionIndexI32:
        return RelocField::I32;
    case Reloc::MemoryAddrLeb64:
        return RelocField::Leb10;
    case Reloc::MemoryAddrSleb64:
    case Reloc::MemoryAddrRelSleb64:
    case Reloc::TableIndexSleb64:
    case Reloc::TableIndexRelSleb64:
    case Reloc::MemoryAddrTlsSleb64:
        return RelocField::Sleb10;
    case Reloc::MemoryAddrI64:
    case Reloc::TableIndexI64:
    case Reloc::FunctionOffsetI64:
        return RelocField::I64;
    default:
        return RelocField::Leb5;
    }
}

constexpr uint32_t reloc_field_size(RelocField field)
{
    switch (field) {
    case RelocField::Leb5:
    case RelocField::Sleb5:
        return 5;
    case RelocField::Leb10:
    case RelocField::Sleb10:
        return 10;
    case RelocField::I32:
        return 4;
    case RelocField::I64:
        return 8;
    }
    return 0;
}

} // namespace wasm
#endif
