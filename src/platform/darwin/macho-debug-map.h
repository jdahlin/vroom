/* macho-debug-map.h: what vlink's debug map says of an object: the source file and the directory of its
 * compile unit.  The linker leaves the DWARF in the objects; its symbol table names each object and where
 * its functions and variables went (N_OSO, N_FUN, N_GSYM, N_STSYM), which lldb and dsymutil follow. */
#pragma once
#include <stdint.h>
#include <string_view>

namespace ld
{

/* the stab types of the map (<mach-o/stab.h>) */
inline constexpr uint8_t StabGlobal = 0x20;        /* N_GSYM */
inline constexpr uint8_t StabFunction = 0x24;      /* N_FUN */
inline constexpr uint8_t StabStatic = 0x26;        /* N_STSYM */
inline constexpr uint8_t StabFunctionBegin = 0x2e; /* N_BNSYM */
inline constexpr uint8_t StabFunctionEnd = 0x4e;   /* N_ENSYM */
inline constexpr uint8_t StabSource = 0x64;        /* N_SO */
inline constexpr uint8_t StabObject = 0x66;        /* N_OSO */

/* an object's debug sections, empty when it has them not */
struct DebugSections {
    std::string_view info, abbrev, str, line_str, str_offsets;
};

/* the first compile unit's DW_AT_name and DW_AT_comp_dir */
struct CompileUnit {
    std::string_view name, directory;
};

/* false: there is no compile unit, or its entry is malformed */
bool compile_unit_read(const DebugSections &sections, CompileUnit *unit);

} // namespace ld
