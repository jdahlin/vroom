/*
 * vlink's PE/COFF linker: the model shared by pe-*.c (one TU, pe-linker.c).
 *
 * The model is lld's COFF linker (lld-link in its MinGW mode, driven through
 * ld.lld -m i386pep), because the output is compared with lld's byte for
 * byte: input files own chunks (a section of an object, a COMMON symbol, or
 * a synthetic piece the linker makes: an import directory, a thunk, a base
 * relocation block, ...); chunks go to partial sections keyed by
 * (name, characteristics), partial sections to output sections; symbols are
 * one record per global name that is overwritten as resolution proceeds
 * (lld's replaceSymbol), plus one record per static symbol of an object.
 */
#ifndef VCC_PE_LINKER_INTERNAL_H
#define VCC_PE_LINKER_INTERNAL_H
#include "common/archive-reader.h"
#include "common/buffer.h"
#include "port/file.h"
#include "port/path.h"
#include "port/process.h"
#include "port/msvc-toolchain.h"
#include "port/strings.h"
#include "platform/win/coff-format.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace ld
{

struct PeChunk;
struct PeSymbol;
struct PeFile;
struct PeArchive;
struct PeOutput;

/* ---------------- chunks ---------------- */

inline constexpr int
    PeChunkSection = 0, /* a section of an object file */
    PeChunkCommon = 1,  /* a COMMON symbol's storage */
    /* synthetic chunks */
    PeChunkImportDirectory = 2,   /* one import directory entry (20 bytes) */
    PeChunkNull = 3,              /* zeros without data (lld's NullChunk) */
    PeChunkLookup = 4,            /* ILT/IAT entry: RVA of a hint/name chunk */
    PeChunkOrdinalOnly = 5,       /* ILT/IAT entry by ordinal */
    PeChunkHintName = 6,          /* hint + name, even size */
    PeChunkString = 7,            /* a NUL-terminated string */
    PeChunkImportThunk = 8,       /* jmp *__imp_X(%rip) */
    PeChunkAbsolutePointer = 9,   /* a constant pointer-sized value */
    PeChunkPseudoRelocTable = 10, /* MinGW runtime pseudo relocations, v2 */
    PeChunkEmpty = 11,            /* size 0 (a label) */
    PeChunkDebugDirectory = 12,
    PeChunkCodeviewRecord = 13, /* RSDS + build id */
    PeChunkBaserelBlock = 14,
    PeChunkLocalImport =
        15, /* __imp_X for a locally defined X: a pointer to it */
    PeChunkExportDirectory = 16, PeChunkExportAddressTable = 17,
    PeChunkExportNamePointers = 18, PeChunkExportOrdinals = 19;

struct PeChunk {
    uint8_t kind;
    bool live;
    bool has_data;
    bool is_comdat;
    bool is_dwarf;     /* .debug_*: not traversed by --gc-sections */
    uint8_t selection; /* COMDAT selection of a section chunk */
    uint32_t align;
    uint32_t chars; /* output characteristics (type and permission bits) */
    uint32_t header_chars; /* the input section's full characteristics */
    const char *name;      /* section name (partial section key) */
    uint32_t size;
    uint32_t rva;
    uint32_t order; /* creation order (stable sorts) */
    ld::PeOutput *os;
    ld::PeFile *file;
    /* section chunks */
    const uint8_t *data;   /* contents (NULL when !has_data) */
    const uint8_t *relocs; /* COFF relocation records */
    uint32_t nrelocs;
    uint32_t section_index;
    ld::PeChunk *assoc_first, *assoc_next; /* associative children */
    ld::PeSymbol *leader;                  /* COMDAT leader */
    /* synthetic payload */
    ld::PeSymbol *
        sym; /* thunk: the __imp_ symbol; local import: the target; common: its symbol */
    ld::PeChunk *
        target; /* lookup: its hint/name chunk; import directory: lookup table */
    ld::PeChunk *target2; /* import directory: address table */
    ld::PeChunk *target3; /* import directory: the DLL name */
    uint64_t value;       /* absolute pointer value; ordinal; hint */
    const char *str;      /* string, hint/name name */
    uint8_t
        *bytes; /* prebuilt contents (base relocation block, export tables) */
    void *aux;  /* pseudo relocation list, debug records, export model */
    uint32_t aux_count;
};

/* ---------------- symbols ---------------- */

inline constexpr int
    PeSymUndefined = 0,
    PeSymLazyArchive = 1, /* a member of an archive defines it */
    PeSymRegular = 2,     /* defined in a section chunk */
    PeSymCommon = 3, PeSymAbsolute = 4,
    PeSymSynthetic =
        5, /* defined by the linker in a synthetic chunk (or at RVA 0) */
    PeSymImportData = 6,  /* __imp_X: the IAT slot */
    PeSymImportThunk = 7, /* X: the jmp through the IAT slot */
    PeSymLocalImport = 8; /* __imp_X for a defined X */

struct PeSymbol {
    const char *name;
    uint32_t name_len;
    uint8_t kind;
    bool external;  /* a global (in the symbol table), not an object's static */
    bool is_comdat; /* a COMDAT leader */
    bool pending_load; /* an archive member load is queued for it */
    bool gc_root;
    bool written;              /* in the output symbol table already */
    bool runtime_pseudo_reloc; /* auto-imported: points at the IAT slot */
    bool
        used_in_regular; /* referenced or defined by an object (lld isUsedInRegularObj) */
    bool weak_anti_dependency;
    bool can_inline;
    uint8_t
        storage_class; /* of the defining COFF symbol (or 0: not a COFF definition) */
    uint16_t type;
    uint64_t value; /* offset in chunk; absolute VA; common size */
    ld::PeChunk *chunk;
    ld::PeFile *file;         /* defining (or referencing) file */
    ld::PeSymbol *weak_alias; /* undefined: the weak external's default */
    ld::PeArchive *archive;   /* lazy: where */
    uint32_t member_offset;
    ld::PeSymbol *wrapped; /* import thunk: the __imp_ symbol */
};

/* ---------------- files ---------------- */

inline constexpr int PeFileObject = 0, PeFileImport = 1;

struct PeExport {
    const char *name;        /* exported name */
    const char *symbol_name; /* the symbol it refers to */
    const char *forward_to;
    ld::PeSymbol *sym;
    ld::PeChunk *forward_chunk;
    uint16_t ordinal;
    uint16_t
        given_ordinal; /* as written (.def @N, -export:,@N): the import library's hint */
    bool data, private_, no_name, constant, from_directive;
};

struct PeFile {
    uint8_t kind;
    bool live; /* import file: has an IAT entry */
    bool thunk_live;
    const char *path;   /* the file itself, or the member name */
    const char *parent; /* the archive (NULL when not a member) */
    const uint8_t *data;
    size_t size;
    uint32_t order;
    /* objects */
    uint32_t nsections;
    obj::CoffSectionHeader *sections; /* [1..nsections] */
    const char **
        secnames; /* [1..nsections]: full names (long ones from the string table) */
    const uint8_t *symtab;
    uint32_t nsyms;
    const char *strtab;
    uint32_t strtab_size;
    ld::PeChunk **
        sparse; /* per section: its chunk, NULL (discarded) or PE_PENDING_COMDAT */
    ld::PeSymbol **syms; /* per symbol index */
    common::vector<ld::PeChunk *> chunks;
    const char *directives;
    size_t directives_len;
    uint32_t feat00;
    /* import members */
    const char *dll_name;
    const char *external_name;
    uint16_t hint;
    uint8_t import_type;
    uint8_t name_type;
    ld::PeSymbol *imp_sym, *thunk_sym;
    ld::PeChunk *location; /* the IAT slot (address table entry) */
};

/* a symbol of an archive's table: the header of the member that defines it */
struct PeArchiveSymbol {
    const char *name;
    uint32_t offset;
};

struct PeArchive {
    const char *path{};
    const uint8_t *data{};
    size_t size{};
    common::ArchiveCursor
        cursor{}; /* past the special members, with the long names */
    common::unordered_set<uint32_t> seen; /* member offsets loaded */
    ld::PeArchiveSymbol *symbols{};
    uint32_t nsymbols{};
};

/* ---------------- output ---------------- */

struct PePartial {
    const char *name{};
    uint32_t chars{};
    common::vector<ld::PeChunk *> chunks;
};

struct PeOutput {
    const char *name{};
    uint32_t chars{}; /* characteristics written to the header */
    common::vector<ld::PeChunk *> chunks;
    uint32_t rva{}, virtual_size{}, raw_size{}, file_offset{};
    uint32_t index{};         /* 1-based once assigned */
    uint32_t strtab_offset{}; /* long name of a discardable section, or 0 */
    int32_t str{};            /* its string (pe-write.c), or -1 */
    bool removed{};
};

/* ---------------- configuration ---------------- */

struct PeConfig {
    const char *output{};
    bool dll{};
    uint64_t image_base{};
    bool image_base_set{};
    uint16_t subsystem{};
    uint16_t major_subsystem{}, minor_subsystem{};
    bool subsystem_version_set{};
    uint16_t major_os{}, minor_os{}, major_image{}, minor_image{};
    uint64_t stack_reserve{}, stack_commit{}, heap_reserve{}, heap_commit{};
    uint32_t file_align{}, section_align{};
    bool dynamic_base{}, high_entropy_va{}, nx_compat{}, ts_aware{},
        large_address_aware{}, no_seh{};
    bool appcontainer{}, integrity_check{}, relocatable{}, no_isolation{},
        no_bind{};
    bool gc{};
    bool msvc_gc_set{}; /* /OPT or /DEBUG decided cfg.gc */
    bool
        force_unresolved{}; /* /FORCE:UNRESOLVED: undefined symbols are warnings, bound to the image base */
    int debug{}; /* 0: -s, 1: -S (symbol table only), 2: DWARF and symbol table */
    bool build_id{};
    bool insert_timestamp{};
    const char *entry{};
    bool no_entry{};
    const char *implib{};
    bool export_all{}, export_all_set{}, exclude_all{};
    bool auto_import{}, pseudo_relocs{};
    bool allow_multiple{};
    const char *map_file{};
    bool verbose{};
    bool kill_at{};
    bool demangle{};
    bool fatal_warnings{};
    bool allow_duplicate_weak{};
    const char *output_def{};
    common::vector<const char *>
        includes; /* --require-defined, -include: GC roots that must resolve */
    common::vector<const char *>
        optional_includes; /* -u: GC roots, may stay undefined */
    common::vector<const char *> exclude_libs;
    bool exclude_libs_all{};
    common::vector<const char *> exclude_symbols;
    common::vector<ld::PeExport> exports;
    struct AlignCommon {
        const char *name;
        uint32_t align;
    };
    common::vector<AlignCommon> align_comm;
    struct Rename {
        const char *from, *to;
    };
    common::vector<Rename> alternate_names;
    common::vector<Rename> merges;
};

/* stands for the chunk of a COMDAT section whose symbol is not read yet */
inline PeChunk pe_pending_comdat_chunk;
inline constexpr PeChunk *PE_PENDING_COMDAT = &pe_pending_comdat_chunk;

} // namespace ld
#endif
