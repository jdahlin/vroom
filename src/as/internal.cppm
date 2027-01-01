/* as-internal.h: what the files of the assembler module (as/ and arch/<cpu>/as/) share: as_context,
 * its record types, the character-class and hash helpers, and the prototypes of the functions
 * one file defines and another calls.  Nothing outside the module includes it (the public interface
 * is include/as/as.h).
 *
 * One as_context belongs to one thread and is never shared; its three regions (expansion text,
 * definitions, current statement) are reset per object by as_begin and everything allocated from them
 * (macro bodies, .set variables, frame descriptions, line rows ...) lives until the next as_begin.
 * All errors go through as_error_report: the first one is kept in a->messages, a->failed stops the statement
 * loop, and the caller sees -1 and as_message_get.  The per-CPU files are told apart by o->machine,
 * not by a second context type. */
module;

// (the standard library headers that the ones below include: [using.headers]/3)
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <errno.h>
#include <initializer_list>
#include <limits.h>
#include <limits>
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

module as:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "common/leb128.h"
#include "common/indexed-table.h"
#include "port/memory.h"
#include "common/attributes.h"
#include "port/job-regions.h"
#include "common/hash-table.h"
#include "common/vector.h"
#include "common/region.h"
#include "arch/a64/a64.h"
#include "common/bytes.h"
#include "common/literal.h"
#include "common/span.h"
#include "obj/obj.h"
#include "port/strings.h"
#include "common/format.h"
#include "common/hash.h"
#include "common/int128.h"
#include "port/fd.h"
#include "port/reserve.h"
#include "port/cpu.h"
#include "common/dwarf.h"
#include "common/digest.h"
#include "common/buffer.h"
#include "as/as.h"

inline constexpr auto AS_FRAMES_MAX = 512;
inline constexpr auto AS_CONDITIONS_MAX = 1024;
inline constexpr auto AS_SECTION_STACK_MAX = 256;
inline constexpr auto AS_OPERANDS_MAX = 8;

namespace as
{

struct Text {
    const char *text;
    uint32_t length;
};

struct MacroParameter {
    as::Text name, default_value;
    uint8_t is_required, is_variadic;
};

/* a body split at its substitutions: body[off, off + len), then k (-1 nothing,
 * -2 \@, -3 \+, >= 0 argument k) */
struct TemplatePiece {
    uint32_t offset, length;
    int32_t argument_index;
};
struct Template {
    as::TemplatePiece *pieces;
    uint32_t count;
};

struct Macro {
    as::Text name;
    as::MacroParameter *params;
    uint32_t parameter_count;
    as::Text body;
    uint32_t invocation_count;
    as::Template
        asm_template; /* compiled at the first instantiation (template.pieces == 0 before) */
};

struct Frame {
    const char *cursor, *end;
    uint8_t kind;          /* AS_FRAME_FILE, AS_FRAME_MACRO, AS_FRAME_LOOP */
    uint8_t at_line_start; /* at beginning of a line */
    uint32_t condition_count;
    size_t region_mark;
    uint32_t line;
    uint32_t statement_line; /* line of the current statement */
    uint32_t
        caller_line; /* the instantiating statement's line in the frame below */
};
enum { AsFrameFile, AsFrameMacro, AsFrameLoop };

struct Condition {
    uint8_t kind, is_met, is_ignored;
}; /* kind: 1 if, 2 elseif, 3 else */

template <typename T> using Vector = common::vector<T, common::RegionAllocator>;

/* .symver: symbol, its versioned name, and whether the plain one goes */
struct SymbolVersion {
    uint32_t orig, ver, rm;
};
struct RegisterName {
    uint32_t sym;
    char reg[8];
};

struct NumericLabel {
    uint32_t current, forward;
};

struct RegisterAlias {
    as::Text name;
    as::Text register_name;
    uint32_t older; /* the alias of this name it hides, index + 1, or 0 */
};

using Value = obj::ElfVal;

struct Variable {
    uint32_t symbol;
    obj::ElfVal value;
}; /* .set with a non-absolute value */

struct VariableItem {
    uint32_t fragment, end_symbol;
    uint8_t kind, log2_alignment, code, fill;
    uint64_t max, size;
    as::Value value;
};

struct FrameDescription {
    uint32_t start, end, first_instruction, instruction_count,
        return_address_register;
    uint8_t is_simple, is_signal, uses_b_key;
    /* .cfi_personality, .cfi_lsda: the personality routine and the language-specific data (C++ exceptions) */
    uint8_t has_personality, has_lsda, personality_encoding, lsda_encoding;
    as::Value personality, lsda;
};

struct DwarfRow {
    uint32_t fragment, file, line, column, discriminator, isa;
    uint64_t offset;
    uint8_t flags;
};

/* the recorded directives, each named after its .cfi_ directive; eh_frame_emit picks the
   DW_CFA_ instruction */
enum {
    AsCfiDefCfa,
    AsCfiDefCfaOffset,
    AsCfiDefCfaRegister,
    AsCfiAdjust,
    AsCfiOffset,
    AsCfiRelOffset,
    AsCfiRestore,
    AsCfiUndefined,
    AsCfiSame,
    AsCfiRegister,
    AsCfiRemember,
    AsCfiRestoreState,
    AsCfiEscape,
    AsCfiNegateRa
};

struct CfiInstruction {
    uint8_t operation;
    uint32_t register_first, register_second, label;
    int64_t offset;
    const uint8_t *escape_bytes;
};

struct DwarfFile {
    as::Text name;
    uint32_t directory;
    uint8_t md5[16];
    uint8_t is_set, has_md5;
};

struct GenLabel {
    as::Text name;
    uint32_t file, line, symbol;
};

struct GenName {
    as::Text name;
    uint32_t file;
};

struct Context {
    /* x86-64: the next instruction, a legacy SSE one, is encoded as VEX; this
     * is its extra source register + 1 (0: not derived) */
    int x64_vex_derived;
    int x64_encoding; /* 1 under {vex}, 2 under {evex} */
    /* ... and has a ymm operand: VEX.L (vunpcklpd %ymm9, %ymm8, %ymm12) */
    bool x64_vex_derived_256;
    /* x86: after .intel_syntax noprefix */
    bool x64_intel_syntax;
    obj::ElfObj *object;
    bool x64_intel_operand; /* an operand is read: its operators have Intel's precedence */
    const char
        *incbin_directory;     /* relative .incbin paths (NULL: process cwd) */
    bool omits_included_bytes; /* included_bytes_omit */
    as::Frame frames[AS_FRAMES_MAX];
    int frame_count;
    as::Condition conditions[AS_CONDITIONS_MAX];
    int condition_count;
    uint32_t fragment_current, fragment_previous; /* current/previous frag */
    uint32_t latest_head[4],
        latest_end
            [4]; /* as_fragment_latest: where a few chains of continuations ended (a walk resumes there) */
    struct {
        uint32_t cur, prev;
    } section_stack[AS_SECTION_STACK_MAX];
    int section_stack_count;
    common::Region expansion_text; /* expansion text stack */
    common::Region definitions;    /* macro definitions etc. (per run) */
    static constexpr size_t StatementBytes = size_t{1} << 24;
    char *statement_buffer; /* the current statement, StatementBytes */
    common::unordered_map<
        common::StringKey, as::Macro *, common::hash<common::StringKey>,
        common::equal_to<common::StringKey>, common::RegionAllocator>
        macros;
    /* by its number */
    common::unordered_map<uint32_t, as::NumericLabel, common::hash<uint32_t>,
                          common::equal_to<uint32_t>, common::RegionAllocator>
        numeric_labels;
    as::Vector<as::RegisterAlias> aliases;
    common::BasicHashIndex<common::IndexSlot, common::RegionAllocator>
        alias_index; /* the newest .req of each name, in any case */
    /* in the order they were first set, and by symbol */
    as::Vector<as::Variable> variables;
    common::BasicHashIndex<common::IndexSlot, common::RegionAllocator>
        variable_index;
    as::Vector<struct PoolS> literal_pools;
    uint32_t macro_instance_count; /* \@ */
    uint64_t statement_count,
        statement_bytes; /* statistics: statements and their bytes */
    const char *file_name;
    size_t ident_count; /* .ident directives seen (.comment's leading NUL) */
    int end_seen;       /* .end seen */
    int altmacro_mode;  /* .altmacro mode */
    uint32_t end_line; /* the line after the input's last (errors at the end) */
    /* .cfi_*: instructions of all FDEs, the FDEs, the open one */
    as::Vector<as::CfiInstruction> cfi_instructions;
    as::Vector<as::FrameDescription> frame_descriptions;
    int cfi_debug_frame_selected; /* .cfi_sections named .debug_frame */
    int in_frame_description,
        cfi_eh_frame_selected; /* inside .cfi_startproc; .cfi_sections without .eh_frame: 1 */
    as::Vector<as::SymbolVersion> symvers; /* .symver */
    as::Vector<uint32_t> addrsig_symbols;  /* .addrsig_sym */
    /* .file N / .loc: DWARF line table (MC's MCDwarfLineTable, version 4 or 5) */
    bool no_executable_stack; /* --noexecstack (no_executable_stack_set) */
    bool branch_targets_marked; /* -mmark-bti-property */
    int dwarf_version_option; /* -gdwarf-N (as_dwarf_version_set; 0: the target's default) */
    const char *
        debug_directory; /* -g: the compilation directory (as_debug_directory_set; NULL without -g) */
    common::VspanRange<const common::PathPrefix> debug_prefixes; /* theirs */
    int dwarf_version; /* this run's: the option, else 4 for COFF and 5 otherwise; .file 0 makes it 5 */
    as::Vector<as::DwarfFile> dwarf_files;  /* slots by number (0 = root) */
    as::Vector<as::Text> dwarf_directories; /* [0] is the root file's */
    as::Vector<as::DwarfRow> dwarf_rows;
    as::DwarfRow dwarf_row_pending;
    int dwarf_row_is_pending,
        dwarf_table_is_due; /* a .loc waits for its instruction; a table is due */
    /* -g on an assembler source (MC's GenDwarfForAssembly): on from as_begin while debug_directory is
	   set and no .file N was seen; a row per instruction and a DW_TAG_label per label in its sections */
    int is_coff; /* object->format == OBJ_COFF, set by as_begin: the per-statement tests read this one flag */
    int gen_dwarf; /* 0 off, 1 on, 2 on and the main file still to register (first snippet) */
    uint32_t gen_file; /* the file number of its rows and labels */
    as::Vector<uint32_t> gen_sections; /* in order: .text first */
    as::Vector<uint8_t>
        gen_section_code; /* per gen_sections entry: it has an instruction */
    as::Vector<as::GenLabel> gen_labels;
    as::Vector<as::GenName> gen_names; /* cpp files given a number */
    const char
        *cpp_file; /* the last cpp line marker's file (NULL: none seen) */
    int64_t
        cpp_line_delta; /* raw line - marker-adjusted line of the main file */
    const char *
        dwarf_producer; /* DW_AT_producer (as_dwarf_producer_set; NULL: "vcc") */
    /* variable-size items at the end of a split frag (.prefalign, alignment
	   after one, .uleb128/.sleb128 of a label difference), relaxed at the end */
    as::Vector<as::VariableItem> variable_items;
    uint32_t *variable_rank,
        variable_rank_count; /* section-order ranks during relaxation */
    uint64_t *variable_size_tree,
        *variable_offsets_previous; /* live sizes (Fenwick), previous-pass offsets */
    as::Vector<as::RegisterName>
        register_aliases; /* x86: name = %reg, the register by another name */
    uint32_t
        coff_symbol_definition; /* COFF: the symbol of the open .def, 0 none */
    int x64_lock_prefix,
        x64_operand_size; /* x86: "lock insn" on one line (after 0x66, as MC); the operation's size (a constant immediate is taken at it) */
    int x64_high_byte;    /* x86: the instruction names ah..bh (4..7), else 0 */
    char messages
        [4096]; /* the errors so far, one per line group (clang goes on after one) */
    uint32_t message_length, error_count;
    const common::MessageSink *sink;
    uint32_t error_text; /* the last error's, in `messages` */
    uint32_t error_line;
    bool error_in_macro;  /* error_line counts from the start of its body */
    bool error_is_untold; /* to the sink */
    int failed;
};

/* ---------------------------------------------------------------- utilities */

inline void *region_reserve(size_t n)
{
    return port::vreserve(n, "vcc: as: mmap");
}
/* ASCII classes without libc's locale lookups (hot in the scanner) */
enum {
    AsCharDigit = 1,
    AsCharHex = 2,
    AsCharAlpha = 4,
    AsCharSpace = 8,
    AsCharIdentifier = 16,
    AsCharBlank = 32,
    AsCharOperandStart = 64
}; /* AS_CHAR_BLANK: blanks ws() skips; AS_CHAR_OPERAND_START: starts an immediate operand */
// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
inline constexpr auto char_class = common::indexed_table<uint8_t, 256>(
    {{'0', '9',
      as::AsCharDigit | as::AsCharHex | as::AsCharIdentifier |
          as::AsCharOperandStart},
     {'#', as::AsCharOperandStart},
     {':', as::AsCharOperandStart},
     {'(', as::AsCharOperandStart},
     {'-', as::AsCharOperandStart},
     {'+', as::AsCharOperandStart},
     {'~', as::AsCharOperandStart},
     {'a', 'f', as::AsCharAlpha | as::AsCharHex | as::AsCharIdentifier},
     {'A', 'F', as::AsCharAlpha | as::AsCharHex | as::AsCharIdentifier},
     {'g', 'z', as::AsCharAlpha | as::AsCharIdentifier},
     {'G', 'Z', as::AsCharAlpha | as::AsCharIdentifier},
     {'_', as::AsCharIdentifier},
     {'.', as::AsCharIdentifier},
     {'$', as::AsCharIdentifier},
     {0x80, 0xff, as::AsCharIdentifier},
     /* UTF-8 in symbol names (LLVM's lexer takes any byte >= 0x80) */
     {' ', as::AsCharSpace | as::AsCharBlank},
     {'\t', as::AsCharSpace | as::AsCharBlank},
     {'\n', as::AsCharSpace},
     {'\v', as::AsCharSpace | as::AsCharBlank},
     {'\f', as::AsCharSpace | as::AsCharBlank},
     {'\r', as::AsCharSpace | as::AsCharBlank}});
inline int char_is_digit(int c)
{
    return static_cast<unsigned>(c) - '0' < 10;
}
inline int char_is_hex_digit(int c)
{
    return as::char_class[static_cast<uint8_t>(c)] & as::AsCharHex;
}
inline int char_to_lower(int c)
{
    if (static_cast<unsigned>(c) - 'A' < 26) {
        return c | 0x20;
    }
    return c;
}
inline int char_is_identifier(int c)
{
    return as::char_class[static_cast<uint8_t>(c)] & as::AsCharIdentifier;
}

inline int char_is_identifier_start(int c)
{
    return (as::char_class[static_cast<uint8_t>(c)] &
            (as::AsCharIdentifier | as::AsCharDigit)) == as::AsCharIdentifier;
} /* letter _ . $ */
inline const char *whitespace_skip(const char *p, const char *e)
{
    while (p < e &&
           (as::char_class[static_cast<uint8_t>(*p)] & as::AsCharBlank))
        p++;
    return p;
}
inline int text_equals(as::Text a, const char *s)
{
    size_t n = strlen(s);
    return a.length == n && !memcmp(a.text, s, n);
}
inline int text_equals_ignore_case(const char *p, size_t n,
                                          const char *s)
{
    if (!n || as::char_to_lower(static_cast<unsigned char>(p[0])) != s[0])
        return 0;
    size_t m = strlen(s);
    if (m != n)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (as::char_to_lower(static_cast<unsigned char>(p[i])) != s[i])
            return 0;
    return 1;
}

/* as.c */
as::Text text_duplicate(as::Context *a, const char *s, size_t n);
uint32_t line_current(as::Context *a);
VFORMAT(2, 3) int error_report(as::Context *a, const char *fmt, ...);
/* symbol.c */
uint32_t symbol_temporary(as::Context *a);
const char *register_alias_find(as::Context *a, uint32_t y);
/* expression.c */
void value_fold(as::Context *a, as::Value *v);
int expression_absolute_parse(as::Context *a, const char **pp,
                                    const char *e, int64_t *out);
int expression_value_parse(as::Context *a, const char **pp, const char *e,
                                 as::Value *v);
/* data-directives.c */
int value_emit(as::Context *a, int size, as::Value *v);
int value_emit_relocation(as::Context *a, int size, as::Value *v,
                                uint32_t type); /* with this fixup type */
/* coff-directives.c: a COFF object's directives (1: taken, the result in *rc) */
int directive_coff(as::Context *a, as::Text w, const char *p,
                         const char *e, int *rc);

/* COFF (AllowAtInName): '@' is part of a name unless what follows is a relocation specifier (sym@IMGREL) */
inline int at_is_specifier(const char *p, const char *e)
{
    static constexpr const char *const names[] = {
        "plt",       "gotpcrel",  "gotpcrel_norelax", "tpoff",    "gottpoff",
        "tlsgd",     "tlsld",     "tlsldm",           "dtpoff",   "ntpoff",
        "gotntpoff", "indntpoff", "gotoff",           "got",      "gotpc",
        "pltoff",    "size",      "imgrel",           "secrel32", "abs8"};
    const char *s = p;
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)) &&
           *p != '.' && *p != '$')
        p++;
    auto n = static_cast<size_t>(p - s);
    if (p < e && (*p == '@' || *p == '.' || *p == '$'))
        return 0;
    for (const auto *name : names)
        if (as::text_equals_ignore_case(s, n, name))
            return 1;
    return 0;
}
inline int names_have_at(const as::Context *a)
{
    return a->is_coff;
}
/* arch/<cpu>/as/parse.c */
/* the newest .req of the name (hash: alias_hash's), or common::no_index */
uint32_t alias_find(const as::Context *a, const char *s, size_t n);
int a64_as_pools_flush(as::Context *a);
int a64_as_pools_ltorg(as::Context *a);
int a64_as_instruction_assemble(as::Context *a, const char *p,
                                      const char *e, size_t wn);
/* dwarf-line-table.c */
void dwarf_line_row_append(as::Context *a);
void gen_dwarf_start(as::Context *a, const char *text, size_t len);
int gen_dwarf_instruction(as::Context *a);
void gen_dwarf_prefix(as::Context *a, as::Text w, const char *e);
void gen_dwarf_label(as::Context *a, const char *s, size_t n);
void gen_dwarf_section(as::Context *a, uint32_t sec);
void gen_dwarf_finish(as::Context *a);
/* arch/x64/as/asm.cpp (EM_X86_64 objects) */
int x64_as_instruction_assemble(as::Context *a, const char *p,
                                      const char *e, size_t wn);
/* variable-items.c: an x86-64 jump as a relaxed variable item (cc 16: jmp) */
int variable_item_label_branch_add(as::Context *a, int cc,
                                         uint32_t symbol);
int variable_item_branch_add(as::Context *a, int cc, as::Value v,
                                   int mod);

/* what the files of as/ define for each other, by the file that defines it */
enum {
    AsVariableItemPrefalign,
    AsVariableItemAlign,
    AsVariableItemUleb,
    AsVariableItemSleb,
    AsVariableItemX64Branch,
    AsVariableItemSkip
};
/* AS_VARIABLE_ITEM_SKIP: .skip v, fill with v settled by the layout */ /* AS_VARIABLE_ITEM_X64_BRANCH: jmp (code 16) / jcc (code cc) to v */
struct ByteSpan {
    uint8_t *p;
    size_t n;
};
/* LEB128 into a caller's bytes */
inline void leb128_unsigned_append(as::ByteSpan *b, uint64_t v)
{
    b->n += common::leb128_unsigned_store(b->p + b->n, v);
}
inline void leb128_signed_append(as::ByteSpan *b, int64_t v)
{
    b->n += common::leb128_signed_store(b->p + b->n, v);
}

/* as.c */
size_t statement_next(as::Context *a, as::Frame *f, const char **raw,
                            const char **s);
void frame_pop(as::Context *a);
int frame_push(as::Context *a, const char *p, size_t n, int kind,
                     size_t mark);
/* call-frame-information.c */
void eh_frame_emit(as::Context *a);
/* compact-unwind.cpp */
void compact_unwind_emit(as::Context *a);
int directive_cfi(as::Context *a, as::Text w, const char *p,
                        const char *e);
/* conditional.c */
int directive_conditional(as::Context *a, as::Text w, const char *p,
                                const char *e, int *rc);
int condition_is_ignored(as::Context *a);
as::Text text_trim(const char *p, const char *e);
/* data-directives.c */
int directive_align(as::Context *a, const char *p, const char *e, int p2);
int directive_align_width(as::Context *a, const char *p, const char *e,
                                int p2, int fsz);
int directive_ascii(as::Context *a, const char *p, const char *e, int z);
int directive_base64(as::Context *a, const char *p, const char *e);
int directive_comm(as::Context *a, const char *p, const char *e,
                         int local);
int directive_data(as::Context *a, const char *p, const char *e,
                         int size);
int directive_fill(as::Context *a, const char *p, const char *e);
int directive_float(as::Context *a, const char *p, const char *e,
                          int size);
int directive_incbin(as::Context *a, const char *p, const char *e);
int directive_inst(as::Context *a, const char *p, const char *e);
int directive_leb128(as::Context *a, const char *p, const char *e,
                           int sgn);
int directive_octa(as::Context *a, const char *p, const char *e);
int directive_org(as::Context *a, const char *p, const char *e);
int directive_reloc(as::Context *a, const char *p, const char *e);
int directive_space(as::Context *a, const char *p, const char *e);
int string_parse(as::Context *a, const char **pp, const char *e,
                       char *out, size_t *n);
/* dwarf-line-table.c */
int directive_file(as::Context *a, const char *p, const char *e);
int directive_loc(as::Context *a, const char *p, const char *e);
void dwarf_line_program_finish(as::Context *a);
void dwarf_paths_show(as::Context *a);
/* expression.c */
int value_is_deferrable(as::Context *a, const as::Value *v);
int value_is_absolute(as::Context *a, as::Value *v);
/* macro.c */
int directive_exitm(as::Context *a);
int directive_irp(as::Context *a, const char *p, const char *e,
                        int chars);
int directive_macro(as::Context *a, const char *p, const char *e);
int directive_purgem(as::Context *a, const char *p, const char *e);
int directive_rept(as::Context *a, const char *p, const char *e);
as::Macro *macro_find(as::Context *a, const char *s, size_t n);
as::Text text_first_word(const char *p, const char *e);
int macro_invoke(as::Context *a, as::Macro *m, const char *p,
                       const char *e);
/* variable-items.c */
int directive_prefalign(as::Context *a, const char *p, const char *e);
void fragment_offsets_cache(obj::ElfObj *o);
void variable_items_finish(as::Context *a);
as::VariableItem *variable_item_add(as::Context *a, int kind);
/* section.c */
int directive_section(as::Context *a, const char *p, const char *e,
                            int push);
int name_parse(as::Context *a, const char **pp, const char *e,
                     as::Text *out);
uint32_t section_standard_find(as::Context *a, const char *name);
void fragment_switch(as::Context *a, uint32_t frag);
/* symbol.c */
int directive_size(as::Context *a, const char *p, const char *e);
int directive_symbol_attribute(as::Context *a, const char *p,
                                     const char *e, int what);
int directive_symver(as::Context *a, const char *p, const char *e);
int directive_type(as::Context *a, const char *p, const char *e);
uint32_t label_temporary_define(as::Context *a);
uint32_t symbol_intern(as::Context *a, const char *s, size_t n);
void symver_finish(as::Context *a);
as::Variable *variable_slot_find(as::Context *a, uint32_t y, int create);
/* section.c */
uint32_t fragment_latest(as::Context *a, uint32_t frag);

} // namespace as

} // extern "C++"
