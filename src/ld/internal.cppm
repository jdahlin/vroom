/*
 * What the parts of the ELF linker share: struct ld_context (one link's
 * state) and the types its fields need, the process-wide state, the
 * functions one part defines and another calls, and the small inline
 * helpers every part uses.
 *
 * Each part compiles alone and imports this partition.
 *
 * One link's state is the context, created by ld_main for each link
 * (ld_context_create in link-context.c), all zero but the fields named
 * there, and passed to every function that uses it.  Process-wide state:
 * the region allocator (region.c), the thread pool's width and the
 * standalone flag (thread-pool.c), ld_diagnostics_lock (diagnostics.c),
 * ld_link_lock (link-entry.c) and ld_keep_mappings (region.c); per-thread: the region
 * cursor and the symbol-table scratch.  One ELF link runs at a time
 * (ld_link_lock).
 */
module;

// (the standard library headers that the ones below include: [using.headers]/3)
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <ctype.h>
#include <errno.h>
#include <initializer_list>
#include <limits.h>
#include <limits>
#include <optional>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <type_traits>
#include <utility>

module ld:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "common/bytes.h"
#include "common/hash-table.h"
#include "common/indexed-table.h"
#include "common/attributes.h"
#include "arch/x64/reloc.h"
#include "common/archive-reader.h"
#include "common/buffer.h"
#include "common/itanium-demangle.h"
#include "common/scoped-cleanup.h"
#include "common/checked-arithmetic.h"
#include "common/vector.h"
#include "common/digest.h"
#include "port/file.h"
#include "port/performance-counters.h"
#include "common/span.h"
#include "port/task.h"
#include "elf-definitions.h"
#include "port/fd.h"
#include "common/literal.h"
#include "common/leb128.h"
#include "port/sync.h"
#include "common/keep-extremum.h"
#include "common/dwarf.h"
#include "port/response-files.h"
#include "common/cmdlib.h"
#include "port/memory.h"
#include "port/clock.h"
#include "port/resources.h"
#include "common/asan.h"
#include "common/block-arena.h"
#include "common/fail.h"
#include "ld/options-help.h"
#include "ld/ld.h"
#include "ld/usage.h"

inline constexpr auto LD_NONE = 0xffffffffu;

namespace ld
{

/* the tables whose memory is the link's (region.cpp), never given back alone */
struct RegionAllocator {
    static void *allocate(size_t bytes)
    {
        return allocate_zeroed(bytes);
    }
    static void *allocate_zeroed(size_t bytes);
    static void release(void *p, size_t bytes)
    {
        common::region_memory_release(p, bytes);
    }
};
template <typename Key, typename Value>
using RegionMap =
    common::unordered_map<Key, Value, common::hash<Key>, common::equal_to<Key>,
                          ld::RegionAllocator>;
template <typename T> using Vector = common::vector<T, ld::RegionAllocator>;
using RegionIndex =
    common::BasicHashIndex<common::IndexSlot, ld::RegionAllocator>;

/* ---- the command line (option-parse.c) ---- */
struct InputArgument {
    const char *path;
    bool whole;
    bool as_needed;
    bool static_only; /* named under -static or -Bstatic */
    bool binary;      /* named under -b binary: its content is data */
    const uint8_t *buf;
    size_t size;
};

struct Options {
    const char *output_path;
    const char *script;
    ld::Vector<const char *> version_scripts; /* --version-script, in order */
    ld::Vector<const char *> dynamic_lists;   /* --dynamic-list, in order */
    /* --export-dynamic-symbol, in order: a glob each */
    ld::Vector<const char *> dynamic_symbols;
    /* --exclude-libs: lists of archives, whose definitions are not exported */
    ld::Vector<const char *> excluded_archives;
    /* --wrap, in order */
    ld::Vector<const char *> wrapped;
    uint16_t machine;     /* -m's e_machine, or 0 */
    bool inputs_are_data; /* -b binary, for the inputs behind it */
    /* --sysroot: where the absolute names of a script below it are */
    const char *sysroot;
    const char *soname;
    const char *rpath; /* -rpath, ':'-separated: DT_RUNPATH */
    bool old_dtags;    /* --disable-new-dtags: DT_RPATH instead */
    bool fatal_warnings;
    const char *entry;
    int orphan_handling;
    /* --orphan-handling: 0 place, 1 warn, 2 error */ /* -e/--entry: over the script's ENTRY() */
    const char *comment;  /* .comment linker string */
    const char *build_id; /* NULL, "sha1", "md5", "fast" */
    const char *map;
    bool relocatable, shared, bsymbolic, bsymbolic_functions, notext,
        no_apply_dynamic_relocations, no_undefined;
    bool noinhibit_exec; /* --noinhibit-exec: an undefined symbol only warns */
    bool discard_locals, discard_all, strip_debug, pic_veneers, nmagic;
    bool emit_relocations; /* --emit-relocs */
    bool stubs;            /* define unresolved symbols as -O0 stubs */
    bool relax;
    uint64_t max_page_size;
    ld::Vector<ld::InputArgument> inputs;
    ld::Vector<const char *> library_directories;
    bool static_libraries_only;
    bool garbage_collect_sections,
        print_garbage_collected_sections; /* --gc-sections, --print-gc-sections */
    bool no_relro;                        /* -z norelro: no PT_GNU_RELRO */
    bool pie, no_dynlinker, as_needed, export_dynamic, znow, znodelete;
    const char *dynlinker;
    bool
        eh_frame_header; /* --eh-frame-hdr: .eh_frame_hdr and PT_GNU_EH_FRAME */
    port::Dir
        directory_fd; /* relative paths are relative to it (ld_main's dirfd) */
};

/* ---- the inputs: objects, input sections, merge inputs and merge sets, all addressed by index ---- */
struct Object {
    const char *path;    /* for diagnostics */
    const char *archive; /* it is a member of, or null */
    const uint8_t *file_bytes;
    size_t size;
    uint64_t ordinal; /* PendingMember::ordinal */
    bool is_made;     /* PendingMember::is_made */
    const ld::ElfSectionHeader *section_headers;
    uint32_t section_header_count;
    const ld::ElfSymbol *symbols;
    /* SHT_SYMTAB_SHNDX: the section of each symbol whose st_shndx is SHN_XINDEX
       (an object of 0xff00 sections or more), or none */
    const uint32_t *extended_section_indices;
    uint32_t symbol_count, first_global_index;
    bool versioned;           /* some global is a name@V or name@@V */
    const char *string_table; /* symbol string table */
    const char *section_name_table;
    uint32_t first_input_section; /* ISec id of section 0 */
    uint32_t *global_slots;       /* global slot of sym[firstg + i] */
    std::atomic<uint8_t> *
        local_needs_got; /* local k needs a .got slot (only when there is a .got) */
    uint32_t *local_got_index; /* its slot */
    std::atomic<uint8_t> *
        local_needs_tlsgd; /* local k is the target of a general-dynamic TLS access (shared objects) */
    uint32_t *local_tlsgd_index; /* its pair of .got slots, the first's index */
    std::atomic<uint8_t>
        *local_ifunc; /* local k is an ifunc a relocation names (ifunc.cpp) */
    uint32_t *local_ifunc_index; /* its PLT entry */
    uint32_t index;
    /* symbol table output */
    uint32_t kept_local_count,
        first_local_output_index; /* kept locals, first output index */
    std::array<uint32_t, 2> *kept_locals;   /* kept locals: symbol index, name length */
    uint64_t local_string_bytes;  /* strtab bytes of kept locals */
    uint64_t string_offset;
    bool mapped;
    /* the mapping, when file_bytes is a copy of it (CREL) */
    const uint8_t *mapping;
    size_t mapping_size;
};

/* not undefined, absolute or common */
inline bool symbol_is_in_section(const ld::ElfSymbol *y)
{
    return (y->st_shndx != ld::ShnUndef && y->st_shndx < ld::ShnLoreserve) ||
           y->st_shndx == ld::ShnXindex;
}

/* the section of `o` that its symbol `y`, one in a section, is defined in */
inline uint32_t symbol_section(const ld::Object *o, const ld::ElfSymbol *y)
{
    if (y->st_shndx == ld::ShnXindex) [[unlikely]]
        return o->extended_section_indices[y - o->symbols];
    return y->st_shndx;
}

/* an object in a form that is read once: did it get a copy in the usual one? */
enum class Rewritten : uint8_t { No, Yes, Invalid /* and said why */ };

enum {
    LdSectionKindNone,
    LdSectionKindNormal,
    LdSectionKindMergeInput,
    LdSectionKindMerge,
    LdSectionKindThunk,
    LdSectionKindDynamicRelocations,
    LdSectionKindBuildId,
    LdSectionKindSymbolTable,
    LdSectionKindStringTable,
    LdSectionKindSectionNameTable,
    LdSectionKindComment,
    LdSectionKindGot,
    LdSectionKindEhFrameHeader,
    LdSectionKindDynamicSymbols,
    LdSectionKindDynamicStrings,
    LdSectionKindHashTable,
    LdSectionKindGnuHashTable,
    LdSectionKindSymbolVersions,
    LdSectionKindVersionDefinitions,
    LdSectionKindDynamic,
    LdSectionKindInterpreter,
    LdSectionKindPlt,
    LdSectionKindGotPlt,
    LdSectionKindPltRelocations,
    LdSectionKindVersionRequirements
};

struct InputSection {
    const uint8_t *data;
    const char *name;
    uint64_t size, flags, offset;
    uint32_t type, alignment, entry_size;
    uint32_t object; /* owning object or LD_NONE */
    uint32_t section_header_index;
    uint32_t
        output_section; /* output section, LD_NONE, or LD_OUTPUT_SECTION_DISCARD */
    uint32_t input_description;
    const ld::ElfRela *rela;
    uint32_t rela_count;
    uint32_t
        auxiliary_index; /* LD_SECTION_KIND_MERGE_INPUT: MergeIn idx; LD_SECTION_KIND_MERGE: Merge idx; LD_SECTION_KIND_THUNK: ThunkSec idx */
    uint32_t dynamic_relocation_count; /* R_AARCH64_RELATIVE entries produced */
    uint32_t first_dynamic_relocation;
    uint8_t kind;
    bool
        thunked; /* some relocation has a a64_ld_thunk_relocation_record entry */
    bool dropped; /* member of a COMDAT group seen before */
    uint32_t
        next_group_member; /* next member of its section group + 1, 0: none */
    uint32_t
        eh_frame_cie_piece; /* .eh_frame FDE piece: its CIE piece + 1 (the CIE pointer is written) */
    uint32_t
        eh_frame_start; /* a .eh_frame input replaced by its records: the first one's section + 1 */

    /* the rela_count elements at rela */
    auto rela_range() const
    {
        return common::vspan(rela, rela_count);
    }
};

inline constexpr auto LD_OUTPUT_SECTION_DISCARD = 0xfffffffeu;

/* SHF_MERGE input split into pieces */
struct MergeInput {
    uint32_t input_section;
    uint32_t synthetic_section; /* merge synthetic ISec id */
    uint32_t piece_count;
    uint32_t *input_offsets;  /* piece input offsets */
    uint32_t *hash;           /* 31-bit hash */
    uint32_t *output_offsets; /* offset in the synthetic section */
};

struct MergeSection {
    uint32_t synthetic_section{}; /* the synthetic ISec */
    uint32_t output_section{};
    uint64_t flags{};
    uint32_t entry_size{}, alignment{};
    ld::Vector<uint32_t> members; /* MergeIn ids in order */
    uint64_t shard_offsets[32]{}, shard_sizes[32]{};
    /* piece lists per shard for writing: (mergein, piece) of unique pieces */
    ld::Vector<uint64_t> unique_pieces[32];
};

/* an archive member or object waiting to be loaded (input-mapping.c) */
/* the native object made of the unit in the input with this ordinal (link-units.cpp) */
struct MadeUnit {
    uint64_t ordinal;
    uint8_t *object; /* malloc'ed */
    size_t size;
    bool is_needed; /* LinkUnit::is_taken_from */
};

struct PendingMember {
    const char *path;
    const char *archive; /* it is a member of, or null */
    const uint8_t *file_bytes;
    size_t size;
    uint32_t marker; /* without a path: the shared object's index, or the end
                        of the archive's lazy candidates from size */
    uint64_t
        ordinal; /* the input's place, and the member's in it (pending_number) */
    bool is_needed; /* an archive's, in the link whatever refers to it */
    bool
        is_made; /* of a unit: what nothing reaches of it is dropped (section-gc.cpp) */
};
using PendingMemberVector = ld::Vector<ld::PendingMember>;

/* the lazy-archive pass (lazy-archive.c) */
enum {
    LdLazySymbolNone,
    LdLazySymbolUndefined,
    LdLazySymbolLazy,   /* in an archive's member, `candidate` */
    LdLazySymbolShared, /* in a shared object */
    LdLazySymbolDefined /* in an object */
};
struct LazySymbol {
    uint8_t state;
    bool weak;       /* undefined: the reference is weak */
    bool referenced; /* by an object, not only by shared objects */
    bool
        restricted; /* an object's reference is hidden or protected: no shared object defines it */
    uint32_t candidate;
};

/* ---- symbols (global-symbols.c) ---- */
struct ExpressionValue {
    uint8_t
        kind; /* LD_VALUE_KIND_ABSOLUTE / LD_VALUE_KIND_OUTPUT_SECTION / LD_VALUE_KIND_INPUT_SECTION */
    uint8_t force_absolute, type;
    uint32_t index;
    uint64_t value, alignment;
};
enum { LdValueKindAbsolute, LdValueKindOutputSection, LdValueKindInputSection };

enum { LdSymbolStateUndefined, LdSymbolStateObject, LdSymbolStateScript };

struct GlobalSymbol {
    std::atomic<uint64_t>
        definition; /* best definition: rank<<62 | obj<<32 | symidx (rank: 0 strong, 1 common, 2 weak) */
    std::atomic<uint64_t>
        first_occurrence; /* first occurrence, for symbol table order */
    std::atomic<uint8_t>
        visibility_rank; /* min visibility (rank, see ld_visibility_rank()) */
    uint8_t state, type, binding, visibility, hidden_by_script;
    uint8_t demoted, provide_is_live, defined_by_script, duplicate, common;
    /* undefined, and only what --gc-sections dropped refers to it */
    uint8_t reference_dropped;
    std::atomic<uint8_t>
        strong_reference; /* some non-weak undefined reference */
    std::atomic<uint8_t>
        variant_pcs; /* STO_AARCH64_VARIANT_PCS of some object's symbol, or 0 */
    uint32_t object;      /* defining object, LD_NONE for script */
    uint32_t symbol_index;
    uint32_t
        input_section; /* LD_SYMBOL_STATE_OBJECT: ISec id or LD_NONE (absolute) */
    uint64_t value, size;
    ld::ExpressionValue
        expression_value;  /* LD_SYMBOL_STATE_SCRIPT: section + offset */
    uint32_t order;        /* index among globals in insertion order */
    uint32_t output_index; /* index in the output .symtab */
    uint32_t thunk;
    uint64_t final_address; /* after layout: ld_global_symbol_address() */
    bool is_absolute,
        is_undefined; /* ld_global_symbol_is_absolute(); undefined or demoted */
    std::atomic<uint8_t> needs_got; /* some GOT relocation names it */
    uint32_t got_index;             /* its .got slot */
    std::atomic<uint8_t>
        needs_tlsgd; /* a general-dynamic TLS access names it (shared objects) */
    uint32_t tlsgd_index;   /* its pair of .got slots, the first's index */
    uint16_t version;       /* VERSION index: 0 local, 1 global, 2.. named; and
                         SymbolVersionHidden: name@V, not the default */
    uint32_t dynamic_index; /* index in .dynsym, 0 if not exported */
    uint32_t dso1, dsym, pltidx;
    std::atomic<uint8_t> needplt, needcopy, canon;
};

/* ---- the parsed linker script: expressions, input section descriptions, output sections, PHDRS, VERSION nodes and symbol assignments ---- */
struct Expression;
enum {
    LdExpressionNumber,
    LdExpressionSymbol,
    LdExpressionDot,
    LdExpressionAddress,
    LdExpressionLoadAddress,
    LdExpressionSizeof,
    LdExpressionAlignof,
    LdExpressionAlignOneArgument,
    LdExpressionAlignTwoArguments,
    LdExpressionAbsolute,
    LdExpressionBinary,
    LdExpressionNegate,
    LdExpressionBitwiseNot,
    LdExpressionLogicalNot,
    LdExpressionTernary,
    LdExpressionAssert,
    LdExpressionDefined,
    LdExpressionMax,
    LdExpressionMin,
    LdExpressionLog2ceil,
    LdExpressionSizeofHeaders,
};
struct Expression {
    uint8_t operation;
    char binary_operator[4];
    ld::Expression *first_operand, *second_operand, *third_operand;
    uint64_t number;
    uint32_t
        symbol; /* LD_EXPRESSION_SYMBOL/LD_EXPRESSION_DEFINED: global slot; LD_EXPRESSION_ADDRESS etc: osec */
    const char *message;
};

struct Pattern {
    const char **globs; /* section name globs */
    uint32_t glob_count;
    uint8_t sort; /* LD_SORT_NONE, LD_SORT_NAME, LD_SORT_ALIGNMENT */
};
enum { LdSortNone, LdSortName, LdSortAlignment };

struct InputSectionDescription {
    uint32_t output_section{};
    ld::Pattern *patterns{};
    uint32_t pattern_count{};
    bool keep{};
    ld::Vector<uint32_t> sections; /* ISec ids, in final order */
    uint32_t
        thunk_section{}; /* ISec of this ld_input_section_description's thunk section, or LD_NONE */
    uint64_t thunk_offset{}; /* pass-0 isecLimit */
    struct A64LdCall
        *calls{}; /* CALL26/JUMP26 relocations, built by thunk pass 0 */
    uint32_t call_count{};
};

enum {
    LdCommandAssignment,
    LdCommandOutputSection,
    LdCommandInputSectionDescription
};
struct Assignment {
    uint32_t symbol; /* LD_NONE for '.' */
    ld::Expression *expression;
    char operator_character; /* '=' or the operator of op= */
    bool provide, hidden;
    bool defined; /* shouldDefineSym() */
    bool is_assert;
};
struct Command {
    uint8_t kind;
    uint32_t
        index; /* LD_COMMAND_OUTPUT_SECTION: osec, LD_COMMAND_INPUT_SECTION_DESCRIPTION: isd */
    ld::Assignment *assignment;
};

struct OutputSection {
    const char *name{};
    ld::Expression *address_expression{}, *align_expression{},
        *load_address_expression{}, *subalign_expression{};
    ld::Vector<ld::Command> commands;
    bool not_allocated{}, noload{}, discard{}, used_in_expression{},
        has_input{}, live{}, type_set{};
    bool uses_symbols{}; /* expressionsUseSymbols */
    uint32_t type{}, address_alignment{}, entry_size{};
    uint64_t flags{};
    uint64_t address{}, size{}, offset{};
    uint32_t section_header_index{}, name_offset{};
    int load_segment{}; /* index into the context's program_headers, -1 */
    uint32_t link{}, info{};
    ld::Expression *fill{};                /* =fill */
    const char *program_header_names[4]{}; /* :phdr names */
    uint8_t program_header_name_count{};
    int orphan_rank{}; /* made for orphans: orphan_section_rank of them all, else 0 */
};

/* an output section allocated orphans go to: the flags and type of them all */
struct OrphanOutput {
    ld::OrphanOutput *next;
    const char *name;
    uint64_t flags;
    uint32_t type;
};

/* PHDRS */
struct ScriptSegment {
    const char *name;
    uint32_t type;
    ld::Expression *flags; /* FLAGS(expr) or NULL */
    bool file_header, program_headers;
};

/* how much a name of a version script or dynamic list says: the more exact one
   wins ("*" is weaker than any other glob) */
enum class NameKind : uint8_t { Exact, Glob, Everything };

struct NamePattern {
    const char *text;
    ld::NameKind kind;
    bool cxx; /* in extern "C++" { ... }: of the demangled name */
};

/* what the patterns are matched against: a symbol's name and, once a pattern
   asks, its demangled one */
struct PatternSubject {
    const char *name;
    bool demangled;
    common::Buffer cxx_name;
    common::ItaniumDemangler *demangler;
};

inline constexpr uint16_t SymbolVersionHidden = 0x8000; /* VERSYM_HIDDEN */

/* VERSION: named nodes get version indices 2.. in order (1 is the file) */
struct VersionNode {
    const char *name{}; /* "" for an anonymous node */
    uint16_t index{};   /* of the version its patterns' symbols have */
    ld::Vector<ld::NamePattern> patterns;
    ld::Vector<ld::NamePattern> locals;
};

/* names referenced by expressions, in parse order (lld referencedSymbols) */
struct Provide {
    uint32_t symbol{};
    ld::Vector<uint32_t> references;
};

inline constexpr auto LD_OUTPUT_SECTION_AETHER = 0xfffffffdu;

/* the first and last output section of a program header; hdr: FILEHDR/PHDRS */
struct SegmentSections {
    int first_output_section, last_output_section;
    bool load_address_set, includes_headers;
};

/* the VLD_TIME=1 phase timer (the diagnostics, struct ld_diagnostics, are in ld/ld.h) */
struct PhaseTiming {
    bool enabled;      /* VLD_TIME is set */
    double start_time; /* seconds, CLOCK_MONOTONIC, at the last phase */
    port::Perf
        start_counters; /* the main thread's counters at the last phase */
    long start_faults;  /* the process's minor faults at the last phase */
};

/* output section addresses, file offsets and program headers */
struct Layout {
    /* the address-assignment pass (lld's ExprValue state) */
    uint64_t dot; /* the script's location counter */
    uint32_t
        current_output_section; /* LD_OUTPUT_SECTION_AETHER or an output section */
    bool in_layout; /* undefined symbols in expressions are errors */
    uint64_t
        tbss_offset; /* lld: .tbss takes no address space; consecutive ones stack from here */

    /* matching input section names to the script */
    /* name -> its input section description or LD_NONE */
    ld::RegionMap<common::StringKey, uint32_t> name_cache;
    ld::Vector<uint32_t> orphans; /* input sections no script rule placed */
    ld::OrphanOutput *orphan_outputs;

    /* program headers and file offsets */
    ld::Vector<ld::ElfProgramHeader> program_headers;
    ld::Vector<ld::SegmentSections>
        program_header_sections; /* parallel to program_headers */
    ld::Vector<uint32_t>
        output_sections; /* live output sections in header order */
    ld::Vector<uint32_t>
        eh_frame_fdes; /* the FDE pieces in the output, for .eh_frame_hdr */
    uint64_t file_header_address; /* PHDRS FILEHDR: address of the ELF header */
    bool headers_loaded; /* the ELF headers would be in the first PT_LOAD */
    uint64_t section_header_offset;
    uint64_t file_size;

    /* TLS: arm64 variant 1, tp = the PT_TLS start - alignup(16, p_align);
	   x86-64 variant 2, tp at the block's end; tprel = va - tls_thread_pointer */
    bool has_tls;       /* the output has a PT_TLS */
    uint64_t tls_start; /* the PT_TLS start (dtpoff) */
    uint64_t tls_thread_pointer;
};

/* an arm64 range-extension thunk (arch/a64/ld/thunk-creation.cpp) */
struct A64LdThunk {
    uint32_t global_symbol; /* destination global (or LD_NONE) */
    uint32_t input_section; /* destination ISec for local/section targets */
    uint64_t value;
    int64_t addend;
    uint32_t thunk_section; /* thunk ISec */
    uint32_t offset;        /* offset in thunk section */
    uint32_t size;          /* 4 (b) or 12 (adrp/add/br) */
    bool is_long;           /* long form; sticky once chosen (lld) */
    const char *name;
};
struct A64LdThunkSection {
    ld::Vector<uint32_t> list;
};

/* a .got slot of a local symbol: object and symbol index */
struct GotLocation {
    uint32_t object_index, symbol_index;
};

/* a general-dynamic TLS pair in .got (shared objects): a global, a local
   (object and symbol) or the module's own (local dynamic) */
struct TlsGotEntry {
    uint32_t object_index, symbol_index, global;
    bool module;
};

/* a global symbol's place in .symtab */
struct GlobalSymbolOutput {
    uint32_t global_symbol;
    uint32_t index;
    uint64_t string_offset;
    bool is_local;
};

/* an output section of ld -r, grouped by name */
struct RelocatableSection {
    const char *name{};
    uint32_t hash{};
    uint32_t type{}, alignment{}, entry_size{};
    uint64_t flags{}, size{}, offset{};
    ld::Vector<uint32_t> sections;
    uint64_t rela_count{}, rela_offset{};
    uint32_t section_header_index{}, rela_section_header_index{}, name_offset{},
        rela_name_offset{};
    uint32_t section_symbol{};
    uint32_t group{}; /* a .group: its input SHT_GROUP ISec + 1 */
    bool
        is_group_member{}; /* a group member: its own output section, SHF_GROUP */
};

/* the relocation scan, thunks and the final addresses relocations read */
struct Relocations {
    bool pic; /* -shared or -pie: absolute relocations become RELATIVE */
    std::atomic<bool>
        got_seen; /* some relocation needs a .got slot (the GOT probe) */
    uint64_t *
        final_section_addresses; /* ld_input_section_address(s, 0), or UINT64_MAX: take ld_relocation_target_find */
    ld::ElfRela *rela_dyn_buffer; /* .rela.dyn in the output image */

    /* arm64 range-extension thunks */
    ld::Vector<ld::A64LdThunk> thunks;
    ld::Vector<ld::A64LdThunkSection> thunk_sections;
    /* thunk redirection: (input section, relocation index) -> thunk */
    ld::RegionMap<uint64_t, uint32_t> thunk_redirects;
};

/* ld -r: the relocatable output (relocatable-link.c) */
struct Relocatable {
    ld::Vector<ld::RelocatableSection> sections;
    ld::RegionIndex section_map; /* name -> sections */
    uint32_t **local_symbol_map; /* per object: local symbol -> output index */
    uint8_t *image;              /* the output file */
    uint64_t symtab_offset, strtab_offset, shstrtab_offset, shstrtab_size;
    uint64_t symbol_count, local_count;
    uint32_t symtab_index, strtab_index, shstrtab_index, section_header_count;
    uint64_t
        *local_string_offsets; /* per object: string offset of its locals */
    uint64_t
        *local_first_index; /* per object: symbol index of its first local */
};

/* the output image, the ids of the synthetic input sections and the .got */
/* --emit-relocs: a .rela section of the output, and an input section's part of it (emitted-relocations.cpp) */
struct EmittedRelocations {
    uint32_t output_section;
    uint32_t name_offset;
    uint64_t count, offset;
};
struct EmittedJob {
    uint32_t input_section;
    uint32_t emitted; /* index into Output::emitted */
    uint64_t first;   /* its first record there */
};

struct Output {
    uint8_t *image; /* the output file */
    /* image is the shared mapping of image_temporary (output_image_map), renamed to
       the output by output_file_write, removed by output_image_discard */
    bool image_mapped;
    int image_fd;
    uint64_t image_size;
    char *image_temporary;
    uint8_t *shstrtab;               /* .shstrtab's contents */
    uint64_t relative_count;         /* RELATIVE relocations */
    ld::Vector<uint32_t> write_jobs; /* input sections to write */
    ld::Vector<ld::EmittedRelocations> emitted;
    ld::Vector<ld::EmittedJob> emitted_jobs;

    /* synthetic input sections: LD_NONE until created (ld_context_init) */
    uint32_t rela_dyn_section, build_id_section, comment_section, got_section;
    uint32_t eh_frame_header_section; /* --eh-frame-hdr */
    uint32_t symtab_section, strtab_section, shstrtab_section;
    /* -shared: dynamic sections (lld's, for the vDSO; vmlinux discards them) */
    uint32_t dynsym_section, dynstr_section, hash_section, gnu_hash_section;
    uint32_t versym_section, verdef_section, dynamic_section;
    bool dynamic_live; /* .dynamic survived the script */

    ld::Vector<uint32_t>
        got_symbols; /* .got slot -> ld_global_symbol id (the globals, first) */
    ld::Vector<ld::GotLocation>
        got_locals; /* then the locals: slot got_symbols.size() + i */
    ld::Vector<ld::TlsGotEntry>
        got_tls; /* then the TLS pairs: slot got_symbols.size() + got_locals.size() + 2 i */
    std::atomic<uint8_t>
        tls_ld_needed;     /* a local-dynamic access exists (shared objects) */
    uint32_t tls_ld_index; /* the module's pair */
};

/* .symtab and .strtab (symbol-table-write.c) */
struct SymbolTable {
    ld::GlobalSymbolOutput *globals;
    uint32_t global_count;
    uint8_t *symtab, *strtab; /* in the output image (ld_symbol_table_fill) */
    uint64_t first_thunk_symbol, first_thunk_string;
    uint64_t symbol_count, string_size;
    uint32_t local_count;
};

/* -shared: .dynsym, .dynstr, the hash tables and .dynamic (dynamic-sections.c) */
struct Dynamic {
    ld::Vector<uint32_t>
        symbols; /* exported globals in .dynsym order (index i + 1) */
    uint32_t first_hashed_symbol; /* first symbol in .gnu.hash */
    uint32_t gnu_hash_buckets, gnu_hash_mask_words;
    uint32_t *symbol_hashes;  /* GNU hash per symbols entry */
    ld::Vector<char> strings; /* .dynstr */
    ld::Vector<uint32_t>
        string_offsets;     /* offsets of added strings (lld dedups) */
    uint32_t *symbol_names; /* .dynstr offset per symbols entry */
    uint32_t soname_offset, *version_name_offsets;
    uint32_t rpath_offset;
    uint32_t entry_count;
};

/* the objects, their sections and the merge sets, and the loading passes */
struct Inputs {
    /* the inputs are x86-64 (arch/x64/ld/relocation.cpp); set by object
       parses on the pool's threads, so atomic */
    std::atomic<bool> x86;
    std::atomic<uint16_t>
        machine; /* e_machine of the first object loaded (ld_object_parse) */
    ld::Vector<ld::Object *> objects;
    ld::Vector<ld::InputSection> sections;
    ld::Vector<ld::MergeInput> merge_inputs;
    ld::Vector<ld::MergeSection> merge_sections;
    uint32_t real_object_count;      /* objects excluding synthetic */
    ld::PendingMemberVector pending; /* archive members and objects to load */
    bool quiet; /* the sequential lazy-archive pass: no messages */
    /* the lazy-archive pass (its vectors are in the arena; the table is malloc'ed) */
    common::unordered_map<common::StringKey, ld::LazySymbol> lazy_symbols;
    ld::PendingMemberVector lazy_candidates, lazy_order;
    ld::Vector<uint8_t> lazy_taken;
};

/* the global symbol table and the symbols the script and the stub pass make */
struct Symbols {
    std::atomic<const char *> *slot_names; /* per slot */
    std::atomic<uint64_t>
        *slot_words; /* per slot: hash << 32 | id + 1, 0 until published */
    uint32_t slot_mask;
    const char **names;        /* per id */
    ld::GlobalSymbol *globals; /* per id */
    std::atomic<uint32_t> count;
    ld::Vector<uint32_t> order; /* ids in symbol table order */
    uint64_t script_order;
    ld::Vector<uint32_t>
        script_inserted; /* slots first inserted by the script, in order (and by --wrap) */
    const char **stub_names;
    uint32_t stub_count;
    ld::Vector<uint32_t>
        stop_symbols; /* __stop_X: the section size, after layout */
};

/* the parsed linker script and the parser's cursor */
struct Script {
    ld::Vector<ld::InputSectionDescription> input_descriptions;
    ld::Vector<ld::OutputSection> sections;
    ld::Vector<ld::Command> commands;       /* the top-level commands */
    const char *entry;                      /* ENTRY() */
    ld::Vector<ld::ScriptSegment> segments; /* PHDRS */
    bool has_phdrs;
    ld::Vector<ld::VersionNode> version_nodes;
    uint32_t dynamic_list_first; /* version nodes from here: --dynamic-list's */
    uint32_t version_definition_count; /* named nodes */
    ld::Vector<uint32_t>
        referenced_symbols; /* names referenced by expressions, in parse order (lld referencedSymbols) */
    ld::Vector<ld::Provide> provides;
    ld::Provide *current_provide;
    ld::Vector<const char *>
        assert_failures; /* recorded failures of the current pass */
    ld::Vector<const char *>
        address_errors;              /* errors of the current address pass */
    const char *cursor, *end, *file; /* the lexer */
};

} // namespace ld
/*
 * dso.h: a shared object vlink links against: its dynamic symbols,
 * versions and soname, read by dso.cpp.
 */

namespace ld
{
struct Dso {
    const char *path, *soname;
    const char *identity; /* DT_SONAME, else the path: read once in a link */
    const uint8_t *buf;
    size_t size;
    const ld::ElfSymbol *dsym;
    uint32_t ndsym;
    const char *dstr;
    uint64_t dstrsz;
    const uint16_t *versym; /* per .dynsym entry, or NULL */
    const char **vername;   /* verdef index -> name (NULL: none) */
    uint32_t nver;
    uint16_t machine; /* e_machine */
    bool as_needed;
    std::atomic<bool> used; /* some symbol resolved to it */
};

/* name -> first default-version definition among the shared objects */
struct DsoSym {
    uint32_t dso, idx;
};
struct DsoState {
    ld::Vector<ld::Dso *> dsos;
    ld::RegionMap<common::StringKey, ld::DsoSym> symbols;
};

using InputVector = ld::Vector<ld::InputArgument>;
struct Context;
void dso_add(ld::Context *, const char *, const uint8_t *, size_t, bool);
const ld::DsoSym *dso_lookup(ld::Context *, const char *);
const char *dso_vername(const ld::Dso *, uint32_t);
void input_expand(ld::Context *, ld::InputVector *, ld::InputArgument,
                        int);
const char *library_find(ld::Context *, const char *);

} // namespace ld
namespace ld
{

} // namespace ld
/*
 * dyn.h: the state of an x86-64 or arm64 dynamic executable's link: PLT, GOT,
 * .dynsym, .dynstr and versions (dynamic-executable.cpp).
 */
inline constexpr auto NRESERVED = 19;

namespace ld
{
struct NeedVer {
    uint32_t dso, name, hash;
    uint16_t other;
};
/* a symbol's type: its address is what a call of it returns (STT_GNU_IFUNC) */
inline constexpr uint8_t SYMBOL_TYPE_IFUNC = 10;
/* an ifunc defined in the link, with a PLT entry and an IRELATIVE relocation: a global (object LD_NONE, symbol its id) or a local of an object */
struct DynIfunc {
    uint32_t object, symbol;
};
/* Per-link x86-64 executable dynamic sections and import bookkeeping. */
struct DynamicExecutable {
    bool dynexe, deflayout;
    bool shlib; /* -shared without a script: dynexe's machinery,
                 * exported definitions preemptible */
    uint64_t image_base;
    uint32_t def_nph;
    uint32_t interp_isec, plt_isec, gotplt_isec, relaplt_isec, verneed_isec,
        copy_isec;
    ld::Vector<uint32_t> plts, xdsyms; /* PLT order and .dynsym order */
    ld::Vector<ld::DynIfunc> ifuncs;   /* PLT entries after plts' (ifunc.cpp) */
    uint32_t xsymndx, xgh_nb, xgh_mw;
    ld::Vector<char> xstr;        /* .dynstr bytes */
    common::HashIndex xstr_index; /* the strings' offsets in it, by content */
    uint32_t *xname, *xhash;
    uint16_t *xver;
    ld::Vector<ld::NeedVer> needvers;
    ld::Vector<uint32_t> needed;
    uint32_t nverneed, nxdyn;
    uint32_t rpath; /* the DT_RUNPATH string */
    uint8_t *xexport;
    uint32_t reserved_g[NRESERVED],
        dl_prev; /* linker symbols and layout predecessor */
};

} // namespace ld
namespace ld
{

struct Context {
    FILE *out; /* standard output of the link */
    bool
        finished; /* the arguments asked for nothing to link (--version): exit status 0 */
    bool
        restarts; /* units were compiled: the link starts again with made_units */
    common::vector<ld::MadeUnit> *made_units; /* the link's, over its starts */
    ld::DsoState dso;
    ld::Options options;
    ld::DynamicExecutable dyn;
    ld::Inputs inputs;
    ld::Symbols symbols;
    ld::Script script;
    ld::Diagnostics diagnostics;
    ld::PhaseTiming timing;
    ld::Layout layout;
    ld::Relocations relocations;
    ld::Relocatable relocatable;
    ld::Output output;
    ld::SymbolTable symbol_table;
    ld::Dynamic dynamic;
};

/* ---- shared by the parts: types and constants ---- */

/* the image and where the chunk hashes go, for ld_build_id_chunk_hash */
struct BuildIdJob {
    const uint8_t *image;
    uint64_t size;
    uint8_t *hashes;
};

/* an input .eh_frame split into CIE and FDE records (lld EhInputSection::split) */
struct EhFrameRecord {
    uint32_t offset, size, first_relocation, end_relocation, cie_offset;
    bool is_cie;
};

struct RelocationTarget {
    uint64_t address;        /* S + A, merge-aware */
    uint64_t symbol_address; /* S (without addend; for relaxation) */
    bool is_absolute;        /* target is absolute (no dynamic relocation) */
    bool is_undefined;
    bool discarded;
    uint32_t key; /* identity for ADRP relaxation */
    bool is_global;
};

enum {
    LdSectionOrderName,
    LdSectionOrderAlignmentDescending,
    LdSectionOrderAddress
};

using ParallelFunction = void (*)(void *arg, size_t i);

/* character classes of the script lexer (NUL behaves as strchr() made it) */
enum {
    LdCharacterNameEnd = 1,
    LdCharacterPatternEnd = 2,
    LdCharacterIdentifier = 4,
    LdCharacterWord = 8
};
inline constexpr auto LD_CHARACTER_ALPHANUMERIC =
    static_cast<uint8_t>(ld::LdCharacterIdentifier | ld::LdCharacterWord);

inline constexpr auto SHT_GNU_HASH = 0x6ffffff6u;
inline constexpr auto SHT_GNU_VERDEF = 0x6ffffffdu;
inline constexpr auto SHT_GNU_VERSYM = 0x6fffffffu;
enum {
    DtNull = 0,
    DtHash = 4,
    DtStrtab = 5,
    DtSymtab = 6,
    DtStrsz = 10,
    DtSyment = 11,
    DtSoname = 14,
    DtFlags = 30,
    DfSymbolic = 2,
};
inline constexpr auto DT_GNU_HASH = 0x6ffffef5u;
inline constexpr auto DT_VERSYM = 0x6ffffff0u;
inline constexpr auto DT_VERDEF = 0x6ffffffcu;
inline constexpr auto DT_VERDEFNUM = 0x6ffffffdu;

/* ---- process-wide state (defined in the file named) ---- */

extern int thread_count; /* thread-pool.c */
extern const common::IndexedTable<uint8_t, 256>
    script_character_classes; /* script-lexer.c */

/* ---- functions one part defines and another calls, by part ---- */

/* link-context.c */
ld::Context *context_create(FILE *error_stream, port::Dir directory_fd);
void context_destroy(ld::Context *ctx);
/* entry *at of .dynamic, whose bytes start at dynamic */
inline void dynamic_entry_append(uint8_t *dynamic, uint32_t *at, uint64_t tag,
                                 uint64_t value)
{
    uint8_t *entry = dynamic + 16 * static_cast<size_t>((*at)++);

    common::vbytes_store_u64(entry, tag);
    common::vbytes_store_u64(entry + 8, value);
}

/* diagnostics.c */
void error_report(ld::Context *ctx, const char *fmt, ...);
void warning_report(ld::Context *ctx, const char *fmt, ...);
/* phase-timing.c */
long minor_fault_count();
double clock_now();
void phase_time_report(ld::Context *ctx, const char *name);
/* region.c */
void region_unmap(const void *p, size_t n);
void *region_large_alloc(size_t n);
void *region_alloc(size_t n);
void regions_free();
char *region_string_duplicate(const char *s);
/* thread-pool.c */
void parallel_for(size_t n, ld::ParallelFunction fn, void *arg);
int parallel_default_width();
/* global-symbols.c */
uint32_t visibility_rank(uint8_t v);
uint8_t visibility_from_rank(uint32_t r);
void atomic_u64_min(std::atomic<uint64_t> *p, uint64_t v);
void atomic_u8_min(std::atomic<uint8_t> *p, uint8_t v);
} // namespace ld
/* dyn-api.h: the dynamic executable writer's functions the linker's parts share. */

namespace ld
{
/* Internal dynamic executable APIs. */
uint32_t xstr_add(ld::Context *ctx, const char *str);
const ld::ElfSymbol *g_dsosym(ld::Context *ctx,
                                    const ld::GlobalSymbol *s);
void dyn_add_sections(ld::Context *ctx);
void dyn_add_gotplt(ld::Context *ctx);
void define_reserved(ld::Context *ctx);
uint32_t osec_named(ld::Context *ctx, const char *n);
void patch_reserved(ld::Context *ctx);
ld::GlobalSymbol *dyn_imported(ld::Context *ctx, const ld::Object *o,
                                     uint32_t symi);
void reloc_where(ld::Context *ctx, const ld::Object *o,
                       const ld::InputSection *is, const ld::ElfRela *rl,
                       char *buf, size_t n);
uint32_t dyn_scan_reloc(ld::Context *ctx, const ld::Object *o,
                              const ld::InputSection *is, const ld::ElfRela *rl,
                              const ld::RelocationTarget *t);
void dyn_reloc64(ld::Context *ctx, const ld::Object *o,
                       const ld::InputSection *is, const ld::ElfRela *rl,
                       const ld::RelocationTarget *t, uint64_t p,
                       ld::ElfRela *dyn, uint32_t *nd);
/* the dynamic relocation types of the target (x86-64: R_X86_64_*, arm64: R_AARCH64_*) */
enum class DynRelocKind {
    Abs64,
    Relative,
    GlobDat,
    JumpSlot,
    Copy,
    Irelative,
    TpOffset, /* a TLS symbol's offset from the thread pointer */
    DtpMod,   /* a TLS module's id */
    DtpOff,   /* a TLS symbol's offset in its module's block */
    TlsDesc   /* arm64: a function that gives a TLS symbol's offset from the
                 thread pointer, and its argument (two slots) */
};
uint32_t dyn_reloc_type(ld::Context *ctx, ld::DynRelocKind kind);
/* a general-dynamic TLS pair of global G is filled by name (two dynamic relocations) */
bool tls_pair_is_symbolic(ld::Context *ctx, uint32_t g);
/* the offset in .plt of entry INDEX (after the header), and of .plt for COUNT entries */
uint64_t dyn_plt_offset(ld::Context *ctx, uint32_t index);
uint64_t dyn_plt_size(ld::Context *ctx, uint32_t count);
/* arch/a64/ld/dynamic.cpp: what arm64 adds to a dynamic executable */
uint32_t a64_dyn_scan_reloc(ld::Context *ctx, const ld::Object *o,
                                  const ld::InputSection *is,
                                  const ld::ElfRela *rl);
/* PLT entries: the imported functions', then the ifuncs' */
uint32_t dyn_plt_count(ld::Context *ctx);
/* ifunc.cpp: ifuncs defined in the link */
void ifunc_reference_note(ld::Context *ctx, const ld::Object *o,
                                uint32_t symi);
void ifunc_assign(ld::Context *ctx);
void ifunc_static_finish(ld::Context *ctx);
void ifunc_refuse(ld::Context *ctx);
uint64_t ifunc_plt_global(ld::Context *ctx, uint32_t g);
uint64_t ifunc_plt_local(ld::Context *ctx, const ld::Object *o,
                               uint32_t symi);
void ifunc_target_set(ld::Context *ctx, const ld::Object *o,
                            uint32_t symi, bool alloc, int64_t addend,
                            ld::RelocationTarget *t);
void ifunc_slot_write(ld::Context *ctx, const ld::DynIfunc &f,
                            uint8_t *data, uint64_t slot, ld::ElfRela *rela);
void a64_dyn_plt_write(ld::Context *ctx);
uint64_t dyn_plt_va(ld::Context *ctx, const ld::GlobalSymbol *s);
void drop_isec(ld::Context *ctx, uint32_t si);
void dyn_localize(ld::Context *ctx);
void executable_exports_match(ld::Context *ctx, uint8_t *exported);
void dyn_after_scan(ld::Context *ctx);
void dyn_shdrs(ld::Context *ctx);
void dyn_write_gotplt(ld::Context *ctx);
void dyn_write(ld::Context *ctx);
uint64_t deflayout_dot(ld::Context *ctx, uint32_t oi, uint64_t d);
uint32_t symbol_name_elf_hash(const char *n);
uint32_t symbol_name_gnu_hash(const char *n);
bool dso_sym_def(const ld::Dso *, uint32_t);
bool dso_sym_undefined(const ld::Dso *, uint32_t);
uint8_t *isec_out(ld::Context *ctx, uint32_t si);
bool output_section_is_relro(ld::Context *ctx, uint32_t oi);

} // namespace ld
namespace ld
{
uint32_t global_name_intern(ld::Context *ctx, const char *name);
uint32_t global_name_find(ld::Context *ctx, const char *name);
/* address-values.c */
uint64_t output_section_address(ld::Context *ctx, uint32_t o);
uint32_t output_section_header_index(ld::Context *ctx, uint32_t o);
uint32_t input_section_output_section(ld::Context *ctx, uint32_t s);
uint64_t input_section_address(ld::Context *ctx, uint32_t s,
                                     uint64_t off);
uint64_t expression_value_section_address(ld::Context *ctx,
                                                ld::ExpressionValue v);
uint64_t expression_value_resolve(ld::Context *ctx,
                                        ld::ExpressionValue v);
uint64_t expression_value_section_offset(ld::Context *ctx,
                                               ld::ExpressionValue v);
bool expression_value_is_absolute(ld::ExpressionValue v);
ld::ExpressionValue expression_value_absolute_make(uint64_t x);
ld::ExpressionValue
expression_value_in_section_make(ld::ExpressionValue a, bool fabs,
                                 uint64_t off);
ld::ExpressionValue global_symbol_expression_value(ld::Context *ctx,
                                                         uint32_t g);
uint64_t global_symbol_address(ld::Context *ctx, uint32_t g);
/* a symbol table's st_value: a TLS symbol's is its offset in the PT_TLS
   block, not its address */
uint64_t symbol_table_value(ld::Context *ctx, uint32_t type,
                                  uint64_t address);
bool global_symbol_is_absolute(ld::Context *ctx, uint32_t g);
/* expression-eval.c */
ld::ExpressionValue expression_value_add(ld::Context *ctx,
                                               ld::ExpressionValue a,
                                               ld::ExpressionValue b);
ld::ExpressionValue expression_value_subtract(ld::Context *ctx,
                                                    ld::ExpressionValue a,
                                                    ld::ExpressionValue b);
ld::ExpressionValue dot_expression_value(ld::Context *ctx);
ld::ExpressionValue expression_eval(ld::Context *ctx, ld::Expression *e);
/* script-lexer.c */
void script_whitespace_skip(ld::Context *ctx);
bool script_is_at_end(ld::Context *ctx);
bool script_character_peek(ld::Context *ctx, char c);
bool script_character_consume(ld::Context *ctx, char c);
void script_error_report(ld::Context *ctx, const char *what);
void script_character_expect(ld::Context *ctx, char c);
char *script_text_duplicate(const char *b, const char *e);
char *script_name_parse(ld::Context *ctx);
char *script_pattern_name_parse(ld::Context *ctx);
/* script-expression-parser.c */
ld::Expression *script_expression_create(uint8_t op);
int script_operator_peek(ld::Context *ctx, char out[4]);
ld::Expression *script_expression_parse(ld::Context *ctx);
ld::Expression *script_parenthesized_expression_parse(ld::Context *ctx);
ld::Expression *script_primary_expression_parse(ld::Context *ctx);
/* script-statements.c */
uint32_t output_section_find(ld::Context *ctx, const char *name);
void version_script_parse(ld::Context *ctx, const char *text, size_t len);
void dynamic_list_parse(ld::Context *ctx, const char *text, size_t len);
void script_parse(ld::Context *ctx, const char *text, size_t len);
/* glob-match.c */
bool glob_match(const char *p, const char *s);
void pattern_subject_set(ld::PatternSubject *subject, const char *name);
void pattern_subject_free(ld::PatternSubject *subject);
bool name_pattern_match(const ld::NamePattern &pattern,
                              ld::PatternSubject *subject);
bool pattern_match(const ld::Pattern *p, const char *name);
/* input-mapping.c */
/* the one ELF link's host (ld/link-host.h), null for vlink */
extern const LinkHost *files_given;
uint8_t *file_map(ld::Context *ctx, const char *path, size_t *size);
void file_map_record(const void *p, size_t n);
void archive_add(ld::Context *ctx, const char *path, const uint8_t *b,
                       size_t n);
/* object-validate.c */
bool object_is_valid(ld::Context *ctx, ld::Object *o,
                           const ld::ElfFileHeader *eh);
void object_parse(void *arg, size_t i);

/* compact-relocations.c */
ld::Rewritten compact_relocations_expand(ld::Context *ctx,
                                                ld::Object *o);
ld::ElfSectionHeader *object_copy(const ld::Object *o, uint8_t *copy);
void object_replace(ld::Object *o, const uint8_t *copy, size_t size);
/* compressed-sections.cpp */
ld::Rewritten compressed_sections_expand(ld::Context *ctx, ld::Object *o);
void object_unmap(ld::Object *o);
/* input-sections.c */
void input_sections_fill(void *arg, size_t i);
void gnu_property_drop(ld::Context *ctx);
/* symbol-resolution.c */
void comdat_groups_deduplicate(ld::Context *ctx);
void object_symbols_resolve(void *arg, size_t i);
void duplicate_symbols_check(void *arg, size_t i);
void global_symbol_finish(void *arg, size_t i);
/* relocation-target.c */
void relocation_target_find(ld::Context *ctx, const ld::Object *o,
                                  uint32_t symidx, int64_t addend,
                                  ld::RelocationTarget *t);
void discarded_reference_check(ld::Context *ctx, const ld::InputSection *is,
                               const ld::ElfRela &rela,
                               const ld::RelocationTarget &t);
std::optional<uint64_t>
dropped_target_value(const ld::InputSection *is, const ld::RelocationTarget &t);
void final_addresses_compute(ld::Context *ctx);
/* output-state.c */
uint32_t input_section_create(ld::Context *ctx, const char *name,
                                    uint8_t kind, uint32_t type, uint64_t flags,
                                    uint32_t align);
/* eh-frame.c */
bool eh_frame_is_input(ld::Context *ctx, const ld::InputSection *is);
/* none: not one record, or an error, which is reported */
common::vector<ld::EhFrameRecord> eh_frame_records_split(ld::Context *ctx,
                                                               uint32_t si);
uint32_t relocation_symbol_input_section(ld::Context *ctx,
                                               const ld::Object *o, uint32_t y);
void eh_frame_merge(ld::Context *ctx);
/* arch/a64/ld/thunk-model.cpp */
void a64_ld_thunk_relocation_record(ld::Context *ctx, uint32_t isec,
                                          uint32_t ri, uint32_t th);
uint32_t a64_ld_thunk_relocation_find(ld::Context *ctx, uint32_t isec,
                                            uint32_t ri);
uint64_t a64_ld_thunk_address(ld::Context *ctx, uint32_t t);
uint64_t a64_ld_thunk_destination(ld::Context *ctx, uint32_t t);
bool a64_ld_branch_is_in_range(uint64_t src, uint64_t dst);
/* section-placement.c */
uint64_t headers_size(ld::Context *ctx);
uint32_t input_section_description_match(ld::Context *ctx,
                                               const char *name);
void section_ids_sort(ld::Context *ctx, uint32_t *ids, uint32_t n,
                            int order);
void section_commit(ld::Context *ctx, ld::OutputSection *os,
                          ld::InputSection *is);
const char *default_output_section_name(const char *n);
bool dynamic_synthetic(ld::Context *ctx, const ld::InputSection *is);
bool section_name_is_relro(const char *name);
int orphan_section_rank(ld::Context *ctx, uint64_t flags, uint32_t type,
                              const char *name);
uint64_t orphan_section_key(ld::Context *ctx, const ld::InputSection *is,
                                  uint64_t flags, uint32_t type);
int rank_proximity(int a, int b);
int output_section_rank(ld::Context *ctx, uint32_t oi);
const char *start_stop_section_name(const char *n);
/* section-gc.c */
void sections_garbage_collect(ld::Context *ctx, const char *entry);
/* section-assignment.c */
void input_sections_assign(ld::Context *ctx);
/* string-merge.c */
void merges_finalize(ld::Context *ctx);
/* arch/a64/ld/relocation-scan.cpp */
void a64_ld_relocation_target_classify(ld::Context *ctx,
                                             const ld::Object *o,
                                             uint32_t symidx,
                                             ld::RelocationTarget *t);
/* how an arm64 relocation accesses a thread-local variable */
enum class TlsAccess : uint8_t { None, LocalExec, InitialExec, Descriptor };
inline TlsAccess a64_ld_tls_access(uint32_t type)
{
    switch (type) {
    case ld::RAarch64TlsleAddTprelHi12:
    case ld::RAarch64TlsleAddTprelLo12:
    case ld::RAarch64TlsleAddTprelLo12Nc:
        return TlsAccess::LocalExec;
    case ld::RAarch64TlsieAdrGottprelPage21:
    case ld::RAarch64TlsieLd64GottprelLo12Nc:
        return TlsAccess::InitialExec;
    case ld::RAarch64TlsdescAdrPage21:
    case ld::RAarch64TlsdescLd64Lo12:
    case ld::RAarch64TlsdescAddLo12:
    case ld::RAarch64TlsdescCall:
        return TlsAccess::Descriptor;
    default:
        return TlsAccess::None;
    }
}
void a64_ld_relocation_scan(void *arg, size_t i);
/* arch/a64/ld/thunk-creation.cpp */
bool a64_ld_thunks_create(ld::Context *ctx, int pass);
/* file-layout.c */
bool output_section_is_in_load_segment(ld::OutputSection *os);
uint32_t output_section_segment_flags(ld::OutputSection *os);
void segment_section_add(ld::Context *ctx, int ph, uint32_t oi);
int segment_create(ld::Context *ctx, uint32_t type, uint32_t flags);
void file_offsets_assign(ld::Context *ctx);
/* emitted-relocations.cpp */
void emitted_relocations_collect(ld::Context *ctx);
uint64_t emitted_relocations_place(ld::Context *ctx, uint64_t offset);
void emitted_relocations_headers_write(ld::Context *ctx,
                                             ld::ElfSectionHeader *d);
void section_symbols_write(ld::Context *ctx);
void emitted_relocations_write(void *arg, size_t j);
/* symbol-table-locals.c */
void local_symbols_count(void *arg, size_t i);
uint16_t symbol_section_index_of_input_section(ld::Context *ctx,
                                                     uint32_t sec);
void symbol_record_store(ld::ElfSymbol *d, uint8_t *strbuf,
                               uint64_t *stroff, const char *name, uint8_t info,
                               uint8_t other, uint16_t shndx, uint64_t val,
                               uint64_t size);
/* arch/a64/ld/relocation-apply.cpp */
int a64_ld_relocation_error_report(ld::Context *ctx, const ld::Object *o,
                                         const ld::InputSection *is,
                                         const ld::ElfRela *rl,
                                         const char *what, int64_t v);
bool value_fits_signed(int64_t v, int bits);
bool value_fits_signed_or_unsigned(int64_t v, int bits);
void a64_ld_input_section_relocate(ld::Context *ctx, uint32_t si,
                                         uint8_t *buf);
/* arch/x64/ld/relocation.cpp */
void x64_ld_got_find(void *arg, size_t i);
void x64_ld_relocation_scan(void *arg, size_t i);
void x64_ld_input_section_relocate(ld::Context *ctx, uint32_t si,
                                         uint8_t *buf);
/* section-write.c */
void input_section_write(void *arg, size_t j);
/* eh-frame-header.c */
void eh_frame_header_write(ld::Context *ctx);
/* stub-object.c */
bool string_before(const char *a, const char *b);
ld::Object *stub_object_create(ld::Context *ctx, const char **names,
                                     uint32_t n);
/* option-parse.c */
bool arguments_parse(ld::Context *ctx, int argc, char **argv);
/* request.c */
void request_apply(ld::Context *ctx, const LinkRequest &request);
/* what both share: the defaults; an input, a -l library or a -rpath behind those
   before it; what follows when all are read */
void options_reset(ld::Context *ctx);
void input_add(ld::Context *ctx, const char *path, bool whole);
void library_add(ld::Context *ctx, const char *name, bool whole);
void run_path_add(ld::Context *ctx, const char *path);
void options_finish(ld::Context *ctx);
/* lazy-archive.c */
void lazy_object_add(ld::Context *ctx, ld::PendingMember p);
void lazy_archive_process(ld::Context *ctx, uint32_t c0, uint32_t c1);
void lazy_name_reference(ld::Context *ctx, const char *name);
/* symbol-wrap.cpp */
void wrapped_symbols_extract(ld::Context *ctx);
void wrapped_symbols_redirect(ld::Context *ctx);
/* binary-input.cpp */
void binary_inputs_wrap(ld::Context *ctx);
/* input-load.c */
void lazy_dso_add(ld::Context *ctx, uint32_t d);
void inputs_load(ld::Context *ctx);
void input_sections_alloc(ld::Context *ctx, uint32_t from);
void global_table_init(ld::Context *ctx);
void global_table_free(ld::Context *ctx);
/* output-file-write.c */
int output_file_write(ld::Context *ctx);
uint8_t *output_image_map(ld::Context *ctx, uint64_t size);
void output_image_discard(ld::Context *ctx);
void build_id_chunk_hash(void *arg, size_t i);
/* script-address-assignment.c */
bool output_section_offsets_assign(ld::Context *ctx, uint32_t oi,
                                         bool *symchg);
bool addresses_assign(ld::Context *ctx);
void symbol_assignments_process(ld::Context *ctx);
/* output-section-adjust.c */
void output_sections_adjust(ld::Context *ctx);
/* program-headers.c */
void program_headers_create(ld::Context *ctx);
void program_headers_finish(ld::Context *ctx);
/* symbol-table-write.c */
bool global_symbol_is_in_symbol_table(ld::Context *ctx, uint32_t g);
bool global_symbol_is_local(ld::Context *ctx, uint32_t g);
void symbol_table_build(ld::Context *ctx);
void symbol_table_fill(ld::Context *ctx);
/* output-headers.c */
void section_name_table_build(ld::Context *ctx);
void headers_write(ld::Context *ctx);
void synthetic_sections_write(ld::Context *ctx);
void build_id_write(ld::Context *ctx);
/* dynamic-sections.c */
bool symbol_is_preemptible(ld::Context *ctx, const ld::GlobalSymbol *s);
bool got_slot_is_symbolic(ld::Context *ctx, uint32_t g);
void version_definitions_write(ld::Context *ctx, uint8_t *vd,
                                     uint32_t soname_offset,
                                     const uint32_t *name_offsets);
void symbol_versions_assign(ld::Context *ctx);
bool input_section_is_live(ld::Context *ctx, uint32_t isec);
void dynamic_symbol_define(ld::Context *ctx);
void dynamic_sections_build(ld::Context *ctx);
void dynamic_section_links_set(ld::Context *ctx);
void dynamic_sections_write(ld::Context *ctx);
const char *resolved_name(const ld::Context *ctx, const char *name);
/* script-program-headers.c */
void script_program_headers_create(ld::Context *ctx);
/* gap-fill.c */
void gap_fills_write(ld::Context *ctx);
/* got-probe.c */
bool got_is_needed(ld::Context *ctx);
/* common-symbols.c */
void common_symbols_replace(ld::Context *ctx);
/* synthetic-sections.c */
void synthetic_sections_add(ld::Context *ctx);
/* script-symbols.c */
void script_assignments_for_each(ld::Context *ctx,
                                       void (*fn)(ld::Context *,
                                                  ld::Assignment *));
bool global_symbol_is_referenced(ld::Context *ctx, uint32_t g);
bool global_symbol_is_defined_by_object(ld::Context *ctx, uint32_t g);
void script_symbols_declare(ld::Context *ctx);
/* stub-collection.c */
void stubs_collect(ld::Context *ctx);
void stub_list_write(ld::Context *ctx);
/* global-order.c */
void global_order_build(ld::Context *ctx);
/* undefined-report.c */
void undefined_symbols_report(ld::Context *ctx);
/* symbol-demote.c */
void symbols_demote(void *arg, size_t i);
void global_symbol_finish_task(void *arg, size_t i);
void start_stop_symbols_define(ld::Context *ctx);
/* link-run.c */
int link_run(ld::Context *ctx, int argc, char **argv);
int link_run(ld::Context *ctx, const LinkRequest &request);
/* link-units.cpp: the units among the resolved objects compiled into made_units; false: none, or an error */
bool units_replace(ld::Context *ctx);
/* the ordinals of what input `input` added to `pending` from `from` on, and the native objects made of its units */
void pending_number(ld::Context *ctx, uint32_t input, uint32_t from);
/* relocatable-link.c */
int relocatable_link(ld::Context *ctx);
/* macho-probe.c */
bool first_input_is_macho(int argc, char **argv, port::Dir dirfd);

/* ---- small helpers every part inlines ---- */

inline uint32_t name_hash(const char *s, size_t n)
{
    return static_cast<uint32_t>(common::digest_xxh3(s, n));
}

inline common::StringKey name_key(const char *s)
{
    size_t n = strlen(s);
    return {.text = s,
            .length = static_cast<uint32_t>(n),
            .hash = ld::name_hash(s, n)};
}

inline uint64_t key_load(std::atomic<uint64_t> *p)
{
    return ~std::atomic_load_explicit(p, std::memory_order_relaxed);
}

inline uint32_t visibility_load(std::atomic<uint8_t> *p)
{
    uint32_t r = static_cast<uint8_t>(
        ~std::atomic_load_explicit(p, std::memory_order_relaxed));
    if (r > 3) {
        return 3;
    }
    return r;
}

inline const char *global_name(ld::Context *ctx, uint32_t g)
{
    return ctx->symbols.names[g];
}

inline uint64_t symbol_key(uint32_t obj, uint32_t idx)
{
    return static_cast<uint64_t>(obj) << 32 | idx;
}

inline void relocation_target_final_find(ld::Context *ctx,
                                                const ld::Object *o,
                                                uint32_t symidx, int64_t addend,
                                                ld::RelocationTarget *t)
{
    if (symidx >= o->first_global_index) {
        uint32_t g = o->global_slots[symidx - o->first_global_index];
        const ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        if (!s->is_undefined) {
            t->is_undefined = t->discarded = false;
            t->key = g;
            t->is_global = true;
            t->is_absolute = s->is_absolute;
            t->symbol_address = s->final_address;
            t->address = s->final_address + static_cast<uint64_t>(addend);
            return;
        }
    } else {
        const ld::ElfSymbol *y = &o->symbols[symidx];
        if (ld::symbol_is_in_section(y)) {
            uint64_t b = ctx->relocations
                             .final_section_addresses[o->first_input_section +
                                                      ld::symbol_section(o, y)];
            if (b != UINT64_MAX) {
                t->is_undefined = t->discarded = false;
                t->key = symidx;
                t->is_global = false;
                t->is_absolute = false;
                t->symbol_address =
                    b + ((y->st_info & 15) == ld::SttSection ? 0 : y->st_value);
                t->address = t->symbol_address + static_cast<uint64_t>(addend);
                return;
            }
        }
    }
    ld::relocation_target_find(ctx, o, symidx, addend, t);
}

inline uint64_t merge_piece_length(ld::Context *ctx,
                                          const ld::MergeInput *m, uint32_t p)
{
    uint64_t end = 0;
    if (p + 1 < m->piece_count) {
        end = m->input_offsets[p + 1];
    } else {
        end = ctx->inputs.sections[m->input_section].size;
    }
    return end - m->input_offsets[p];
}

inline VALWAYS_INLINE bool script_word_consume(ld::Context *ctx,
                                                      const char *w)
{
    ld::script_whitespace_skip(ctx);
    size_t n = strlen(w);
    if (static_cast<size_t>(ctx->script.end - ctx->script.cursor) >= n &&
        !memcmp(ctx->script.cursor, w, n) &&
        (ctx->script.cursor + n == ctx->script.end ||
         !(ld::script_character_classes[static_cast<unsigned char>(
               ctx->script.cursor[n])] &
           ld::LdCharacterWord))) {
        ctx->script.cursor += n;
        return true;
    }
    return false;
}

} // namespace ld

} // extern "C++"
