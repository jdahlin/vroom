/*
 * COFF and PE constants and on-disk layouts (the Microsoft PE/COFF
 * specification), shared by the COFF object writer (platform/win/coff.cpp, in
 * the obj module) and vlink's PE linker (platform/win/pe-*.c).  Only
 * fixed-width fields; files are read with the pe_rd* helpers, never by
 * casting, because input objects need not be aligned.
 */
#ifndef VCC_PLATFORM_WIN_COFF_FORMAT_H
#define VCC_PLATFORM_WIN_COFF_FORMAT_H
#include <stdint.h>
#include <string.h>

enum {
    IMAGE_FILE_MACHINE_UNKNOWN = 0,
    IMAGE_FILE_MACHINE_AMD64 = 0x8664,
    IMAGE_FILE_MACHINE_I386 = 0x14c,
    IMAGE_FILE_MACHINE_ARM64 = 0xaa64,

    /* file header characteristics */
    IMAGE_FILE_RELOCS_STRIPPED = 0x0001,
    IMAGE_FILE_EXECUTABLE_IMAGE = 0x0002,
    IMAGE_FILE_LARGE_ADDRESS_AWARE = 0x0020,
    IMAGE_FILE_DEBUG_STRIPPED = 0x0200,
    IMAGE_FILE_DLL = 0x2000,

    /* section characteristics */
    IMAGE_SCN_TYPE_NO_PAD = 0x00000008,
    IMAGE_SCN_CNT_CODE = 0x00000020,
    IMAGE_SCN_CNT_INITIALIZED_DATA = 0x00000040,
    IMAGE_SCN_CNT_UNINITIALIZED_DATA = 0x00000080,
    IMAGE_SCN_LNK_OTHER = 0x00000100,
    IMAGE_SCN_LNK_INFO = 0x00000200,
    IMAGE_SCN_LNK_REMOVE = 0x00000800,
    IMAGE_SCN_LNK_COMDAT = 0x00001000,
    IMAGE_SCN_GPREL = 0x00008000,
    IMAGE_SCN_ALIGN_1BYTES = 0x00100000,
    IMAGE_SCN_ALIGN_2BYTES = 0x00200000,
    IMAGE_SCN_ALIGN_4BYTES = 0x00300000,
    IMAGE_SCN_ALIGN_8BYTES = 0x00400000,
    IMAGE_SCN_ALIGN_16BYTES = 0x00500000,
    IMAGE_SCN_ALIGN_MASK = 0x00f00000,
    IMAGE_SCN_LNK_NRELOC_OVFL = 0x01000000,
    IMAGE_SCN_MEM_DISCARDABLE = 0x02000000,
    IMAGE_SCN_MEM_NOT_CACHED = 0x04000000,
    IMAGE_SCN_MEM_NOT_PAGED = 0x08000000,
    IMAGE_SCN_MEM_SHARED = 0x10000000,
    IMAGE_SCN_MEM_EXECUTE = 0x20000000,
    IMAGE_SCN_MEM_READ = 0x40000000,
    IMAGE_SCN_MEM_WRITE = 0x80000000,

    /* symbols */
    IMAGE_SYM_UNDEFINED = 0,
    IMAGE_SYM_ABSOLUTE = -1,
    IMAGE_SYM_DEBUG = -2,
    IMAGE_SYM_CLASS_EXTERNAL = 2,
    IMAGE_SYM_CLASS_STATIC = 3,
    IMAGE_SYM_CLASS_LABEL = 6,
    IMAGE_SYM_CLASS_FUNCTION = 101,
    IMAGE_SYM_CLASS_FILE = 103,
    IMAGE_SYM_CLASS_SECTION = 104,
    IMAGE_SYM_CLASS_WEAK_EXTERNAL = 105,
    IMAGE_SYM_DTYPE_FUNCTION = 2,
    IMAGE_SYM_TYPE_NULL = 0,
    IMAGE_WEAK_EXTERN_SEARCH_NOLIBRARY = 1,
    IMAGE_WEAK_EXTERN_SEARCH_LIBRARY = 2,
    IMAGE_WEAK_EXTERN_SEARCH_ALIAS = 3,
    IMAGE_WEAK_EXTERN_ANTI_DEPENDENCY = 4,

    /* COMDAT selection */
    IMAGE_COMDAT_SELECT_NODUPLICATES = 1,
    IMAGE_COMDAT_SELECT_ANY = 2,
    IMAGE_COMDAT_SELECT_SAME_SIZE = 3,
    IMAGE_COMDAT_SELECT_EXACT_MATCH = 4,
    IMAGE_COMDAT_SELECT_ASSOCIATIVE = 5,
    IMAGE_COMDAT_SELECT_LARGEST = 6,
    IMAGE_COMDAT_SELECT_NEWEST = 7,

    /* x86-64 relocations */
    IMAGE_REL_AMD64_ABSOLUTE = 0,
    IMAGE_REL_AMD64_ADDR64 = 1,
    IMAGE_REL_AMD64_ADDR32 = 2,
    IMAGE_REL_AMD64_ADDR32NB = 3,
    IMAGE_REL_AMD64_REL32 = 4,
    IMAGE_REL_AMD64_REL32_1 = 5,
    IMAGE_REL_AMD64_REL32_2 = 6,
    IMAGE_REL_AMD64_REL32_3 = 7,
    IMAGE_REL_AMD64_REL32_4 = 8,
    IMAGE_REL_AMD64_REL32_5 = 9,
    IMAGE_REL_AMD64_SECTION = 10,
    IMAGE_REL_AMD64_SECREL = 11,
    IMAGE_REL_AMD64_SECREL7 = 12,
    IMAGE_REL_AMD64_TOKEN = 13,
    IMAGE_REL_AMD64_SREL32 = 14,
    IMAGE_REL_AMD64_PAIR = 15,
    IMAGE_REL_AMD64_SSPAN32 = 16,

    /* base relocations */
    IMAGE_REL_BASED_ABSOLUTE = 0,
    IMAGE_REL_BASED_HIGHLOW = 3,
    IMAGE_REL_BASED_DIR64 = 10,

    /* optional header */
    PE32PLUS_MAGIC = 0x20b,
    IMAGE_SUBSYSTEM_UNKNOWN = 0,
    IMAGE_SUBSYSTEM_NATIVE = 1,
    IMAGE_SUBSYSTEM_WINDOWS_GUI = 2,
    IMAGE_SUBSYSTEM_WINDOWS_CUI = 3,
    IMAGE_SUBSYSTEM_POSIX_CUI = 7,
    IMAGE_SUBSYSTEM_WINDOWS_CE_GUI = 9,
    IMAGE_SUBSYSTEM_EFI_APPLICATION = 10,
    IMAGE_SUBSYSTEM_EFI_BOOT_SERVICE_DRIVER = 11,
    IMAGE_SUBSYSTEM_EFI_RUNTIME_DRIVER = 12,
    IMAGE_SUBSYSTEM_EFI_ROM = 13,
    IMAGE_SUBSYSTEM_XBOX = 14,
    IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION = 16,
    IMAGE_DLL_CHARACTERISTICS_HIGH_ENTROPY_VA = 0x0020,
    IMAGE_DLL_CHARACTERISTICS_DYNAMIC_BASE = 0x0040,
    IMAGE_DLL_CHARACTERISTICS_FORCE_INTEGRITY = 0x0080,
    IMAGE_DLL_CHARACTERISTICS_NX_COMPAT = 0x0100,
    IMAGE_DLL_CHARACTERISTICS_NO_ISOLATION = 0x0200,
    IMAGE_DLL_CHARACTERISTICS_NO_SEH = 0x0400,
    IMAGE_DLL_CHARACTERISTICS_NO_BIND = 0x0800,
    IMAGE_DLL_CHARACTERISTICS_APPCONTAINER = 0x1000,
    IMAGE_DLL_CHARACTERISTICS_GUARD_CF = 0x4000,
    IMAGE_DLL_CHARACTERISTICS_TERMINAL_SERVER_AWARE = 0x8000,

    /* data directories */
    PE_DIR_EXPORT = 0,
    PE_DIR_IMPORT = 1,
    PE_DIR_RESOURCE = 2,
    PE_DIR_EXCEPTION = 3,
    PE_DIR_CERTIFICATE = 4,
    PE_DIR_BASERELOC = 5,
    PE_DIR_DEBUG = 6,
    PE_DIR_ARCHITECTURE = 7,
    PE_DIR_GLOBALPTR = 8,
    PE_DIR_TLS = 9,
    PE_DIR_LOAD_CONFIG = 10,
    PE_DIR_BOUND_IMPORT = 11,
    PE_DIR_IAT = 12,
    PE_DIR_DELAY_IMPORT = 13,
    PE_DIR_CLR = 14,
    PE_DIR_COUNT = 16,

    IMAGE_DEBUG_TYPE_CODEVIEW = 2,

    /* short import records (import libraries) */
    IMPORT_OBJECT_HDR_SIG2 = 0xffff,
    IMPORT_CODE = 0,
    IMPORT_DATA = 1,
    IMPORT_CONST = 2,
    IMPORT_ORDINAL = 0,
    IMPORT_NAME = 1,
    IMPORT_NAME_NOPREFIX = 2,
    IMPORT_NAME_UNDECORATE = 3,
    IMPORT_NAME_EXPORTAS = 4,
};

/* sizes of the on-disk records */
enum {
    COFF_FILE_HEADER_SIZE = 20,
    COFF_SECTION_HEADER_SIZE = 40,
    COFF_SYMBOL_SIZE = 18,
    COFF_RELOCATION_SIZE = 10,
    COFF_IMPORT_HEADER_SIZE = 20,
    PE_DOS_HEADER_SIZE = 64,
    PE32PLUS_OPTIONAL_HEADER_SIZE = 240,
    PE_IMPORT_DIRECTORY_SIZE = 20,
    PE_EXPORT_DIRECTORY_SIZE = 40,
    PE_DEBUG_DIRECTORY_SIZE = 28,
    PE_TLS_DIRECTORY64_SIZE = 40,
};

static inline uint16_t pe_rd16(const void *p)
{
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}
static inline uint32_t pe_rd32(const void *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
static inline uint64_t pe_rd64(const void *p)
{
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
}
static inline void pe_wr16(void *p, uint16_t v)
{
    memcpy(p, &v, 2);
}
static inline void pe_wr32(void *p, uint32_t v)
{
    memcpy(p, &v, 4);
}
static inline void pe_wr64(void *p, uint64_t v)
{
    memcpy(p, &v, 8);
}

/* a COFF section header, decoded */
struct coff_section_header {
    char name
        [9]; /* the 8 bytes, NUL-terminated (a /N long name is resolved by the reader) */
    uint32_t virtual_size, virtual_address, size_of_raw_data,
        pointer_to_raw_data;
    uint32_t pointer_to_relocations, pointer_to_linenumbers;
    uint32_t
        number_of_relocations; /* the 16-bit field, or the overflow count */
    uint16_t number_of_linenumbers;
    uint32_t characteristics;
};

/* alignment of a section from its characteristics (llvm::object::coff_section::getAlignment) */
static inline uint32_t coff_section_alignment(uint32_t characteristics)
{
    if (characteristics & IMAGE_SCN_TYPE_NO_PAD)
        return 1;
    uint32_t shift = (characteristics >> 20) & 0xf;
    if (shift) {
        return 1u << (shift - 1);
    } else {
        return 16;
    }
}

#endif
