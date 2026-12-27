/*
 * The WebAssembly assembler's model (doc/PLAN-wasm.md, W1): what as.cpp
 * builds from LLVM's wasm `.s` text and platform/wasm/wasm.cpp lays out as a
 * relocatable object (tool-conventions Linking.md), the way LLVM MC's
 * WasmObjectWriter does, so that the bytes are clang -c's for the same text.
 *
 * The model follows MC's: sections in the order the text first switches to
 * them, each with its bytes, its fixups and the pieces whose size is only
 * known at layout (alignments, LEB128 values of label differences); symbols
 * in the order MC registers them (a label, an attribute directive, a use in
 * an instruction or in data), which is the order of the symbol table.
 */
#ifndef VCC_WAS_H
#define VCC_WAS_H

#include <stddef.h>
#include <stdint.h>
#include <array>
#include "arch/wasm/as/wasmas.h"
#include "common/attributes.h"
#include "common/block-arena.h"
#include "common/buffer.h"
#include "common/hash-table.h"
#include "common/vector.h"
#include "platform/wasm/wasm-format.h"

namespace wasm
{

inline constexpr uint32_t none = 0xffffffff;

/* a name: bytes of the input text or of the module's arena */
struct Name {
    const char *text;
    uint32_t length;
};

/* a function signature: params then results in Module::signature_types */
struct Signature {
    uint32_t at;
    uint32_t params, results;
};

/* a value that may need symbols: a - b + constant */
struct Expression {
    uint32_t a = none, b = none; /* symbols */
    int64_t constant = 0;
    uint8_t modifier = 0; /* a Modifier, of `a` */
};

/* sym@MODIFIER */
enum class Modifier : uint8_t {
    None,
    Got,
    GotTls,
    Tbrel,
    Tlsrel,
    Mbrel,
    Typeindex,
    Funcindex,
};

/* what a fixup's field is */
enum class FixupKind : uint8_t {
    Uleb32, /* 5 bytes */
    Sleb32,
    Uleb64, /* 10 bytes */
    Sleb64,
    Data1,
    Data2,
    Data4,
    Data8,
};

struct Fixup {
    uint32_t offset;        /* in the section's fixed bytes */
    uint32_t pieces_before; /* the section's pieces that precede it */
    FixupKind kind;
    Expression value;
    uint32_t line;
};

/* a piece of a section whose size the layout decides */
enum class PieceKind : uint8_t { Align, Uleb, Sleb };

struct Piece {
    uint32_t at{}; /* before the fixed byte at this offset */
    PieceKind kind{};
    uint8_t fill{};       /* Align */
    uint32_t alignment{}; /* Align: bytes */
    uint32_t max_bytes{}; /* Align: at most this many, 0 none */
    Expression value;     /* Uleb, Sleb */
    uint32_t size{};      /* as laid out */
    uint32_t before{};    /* the sizes of the pieces before it */
    uint32_t line{};
};

enum class SectionKind : uint8_t { Text, Data, Metadata };

/* a relocation as recorded: offsets are final ones in the section */
struct Relocation {
    uint64_t offset;
    Reloc type;
    uint32_t symbol; /* or the signature of a TypeIndexLeb */
    int64_t addend;
};

struct Section {
    Name name{};
    SectionKind kind{};
    bool passive{};
    bool init_array{};
    uint32_t segment_flags{};
    uint32_t group{};        /* the comdat's symbol, or none */
    uint32_t begin_symbol{}; /* the section symbol */
    uint32_t alignment{};    /* bytes */
    common::Buffer bytes{};  /* the fixed bytes */
    common::vector<Fixup> fixups;
    common::vector<Piece> pieces;
    /* layout */
    common::Buffer contents{}; /* fixed bytes and pieces */
    common::vector<Relocation> relocations;
    uint32_t function{};       /* Text: the function symbol that defines it */
    uint64_t section_offset{}; /* in the output section's contents */
    uint32_t segment{};        /* Data: its segment's index */
    uint64_t address{};        /* Data: the segment's provisional address */
    uint32_t output_index{};   /* Metadata: its section's index in the object */
    uint32_t custom_index{}; /* Metadata: its index among the custom sections */
};

struct Symbol {
    Name name{};
    SymbolKind kind{};
    bool registered{}, temporary{};
    bool external{}, weak{}, hidden{}, no_strip{}, tls{}, comdat{};
    bool used_in_reloc{}, used_in_init_array{}, used_in_got{},
        omit_from_linking{};
    bool defined{}, variable{};
    bool global_mutable{};
    bool has_size{};
    bool table_has_max{};
    uint8_t value_type{}; /* Global: its type; Table: its element type */
    uint32_t signature{}; /* Function, Tag: none until .functype or .tagtype */
    uint32_t section{};   /* defined: where */
    uint32_t offset{};    /* defined: in the section's fixed bytes */
    uint32_t pieces_before{}; /* the section's pieces that precede it */
    Expression size;          /* .size */
    Expression alias;         /* variable: `a = b + n` */
    uint64_t table_min{}, table_max{};
    Name import_module{}, import_name{}, export_name{};
    uint32_t line{};
    /* layout */
    uint64_t address{};      /* defined: final offset in its section */
    uint32_t wasm_index{};   /* function, global, table or tag index */
    uint32_t symbol_index{}; /* in the symbol table, or none */
    uint32_t table_index{};  /* Function: its slot in the table, 0 none */
    uint32_t got_index{};
};

struct InitFunction {
    uint32_t priority;
    uint32_t symbol;
    uint32_t order;
};

/* one row of the line table: `.loc` at an offset of a function's section */
struct LineRow {
    uint32_t section;
    uint32_t offset;
    uint32_t pieces_before;
    uint32_t file, line, column;
    uint32_t isa, discriminator;
    uint8_t flags; /* line_* */
};
inline constexpr uint8_t line_is_stmt = 1;
inline constexpr uint8_t line_basic_block = 2;
inline constexpr uint8_t line_prologue_end = 4;
inline constexpr uint8_t line_epilogue_begin = 8;

struct LineFile {
    Name directory_name; /* as written: for DWARF 5 */
    Name name;
    uint32_t directory;
    bool used;
    bool has_md5;
    std::array<uint8_t, 16> md5;
    bool has_source;
    Name source;
};

struct Module {
    AssembleOptions options;
    common::BlockArena<> memory;
    common::vector<Symbol> symbols;
    common::unordered_map<common::StringKey, uint32_t> symbol_index;
    common::vector<uint32_t> registered; /* symbols in MC's order */
    common::vector<Section> sections;
    common::unordered_map<common::StringKey, uint32_t> section_index;
    common::vector<Signature> signatures;
    common::vector<uint8_t> signature_types;
    /* .file/.loc */
    common::vector<LineRow> line_rows;
    common::vector<LineFile> line_files;
    common::vector<Name> line_directories;
    uint32_t dwarf_version{};
    bool has_line_table{};
    Name root_directory{}; /* .file 0 */
    /* errors */
    char *error{};
    size_t error_capacity{};
    uint32_t line{};
    bool failed{};
};

/* as.cpp */
VFORMAT(2, 3) bool error(Module *m, const char *fmt, ...);
uint32_t symbol_get(Module *m, const char *text, size_t length);
void symbol_register(Module *m, uint32_t symbol);
uint32_t signature_intern(Module *m, const uint8_t *params, uint32_t nparams,
                          const uint8_t *results, uint32_t nresults);
uint32_t section_get(Module *m, Name name, SectionKind kind, uint32_t flags,
                     uint32_t group);
Name name_copy(Module *m, const char *text, size_t length);

/* the text being read */
struct Cursor {
    const char *p;
    const char *end;
};

/* where the statements go */
struct Parser {
    Module *m;
    uint32_t section;  /* the current one */
    uint32_t function; /* the function whose body is being read, or none */
    bool
        function_label; /* a function's label was read: .functype starts its body */
    bool locals_pending; /* the body has no locals declaration yet */
    uint32_t last_label;
    /* .loc: what lasts from one to the next, and the row the next bytes get */
    uint32_t loc_isa;
    bool loc_is_stmt;
    bool loc_pending;
    LineRow loc;
};

/* as.cpp: lexing */
void space_skip(Cursor *c);
bool at_end(Cursor *c);
bool accept(Cursor *c, char ch);
bool identifier_parse(Cursor *c, Name *name);
bool integer_parse(Module *m, Cursor *c, int64_t *value);
bool expression_parse(Module *m, Cursor *c, Expression *e);
bool value_type_parse(Name name, uint8_t *type);
/* `(T, ...) -> (T, ...)` */
bool signature_parse(Module *m, Cursor *c, uint32_t *signature);

/* as.cpp: output to the current section */
Section *section_current(Parser *parser);
void byte_emit(Parser *parser, uint8_t byte);
void bytes_emit(Parser *parser, const void *bytes, size_t n);
void uleb_emit(Parser *parser, uint64_t value);
void sleb_emit(Parser *parser, int64_t value);
/* a fixup's field, zeros until the layout, and its symbols registered */
void fixup_emit(Parser *parser, FixupKind kind, const Expression &value);
/* the locals declaration of a body that has none yet */
void locals_ensure(Parser *parser);
/* a function-typed temporary for a signature operand, registered */
uint32_t type_symbol_make(Module *m, uint32_t signature);

/* instructions.cpp: one instruction, its operands at the cursor */
bool instruction_assemble(Parser *parser, Name mnemonic, Cursor *c);

/* dwarf-line.cpp: the .debug_line section from the .file and .loc rows */
bool line_table_emit(Module *m);

/* platform/wasm/wasm.cpp */
bool object_write(Module *m, common::Buffer *out);

/* layout helpers the writer and the line table share (as.cpp) */
bool absolute_value(Module *m, uint32_t symbol, int64_t *value);
bool expression_evaluate(Module *m, const Expression &given, int64_t *value);

} // namespace wasm
#endif
