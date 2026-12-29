/*
 * vlink's WebAssembly linker: what its files share.  The model follows
 * wasm-ld's (lld/wasm): objects are cut into chunks (a function, a data
 * segment, a custom section), symbols are resolved as each object is read,
 * live chunks are found from the roots, and the output module is laid out
 * and written in wasm-ld's order, so that a link gives the module wasm-ld
 * gives.
 *
 *   wasm-linker.cpp          options, the link's steps, the entry points
 *   wasm-linker-input.cpp    objects and archives, the symbol table
 *   wasm-linker-layout.cpp   live chunks, segments, indexes, the functions
 *                            the linker writes itself
 *   wasm-linker-write.cpp    relocations applied, the module's sections
 *
 * Everything of one link hangs off its Link: no state outlives it, and two
 * links may run at once.  Elements are named by index (`none` for absent):
 * the arrays grow while they are read.
 */
#ifndef VCC_PLATFORM_WASM_LINKER_INTERNAL_H
#define VCC_PLATFORM_WASM_LINKER_INTERNAL_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/attributes.h"
#include "common/block-arena.h"
#include "common/buffer.h"
#include "common/hash-table.h"
#include "common/leb128.h"
#include "common/vector.h"
#include "ld/link-host.h"
#include "ld/link-options.h"
#include "platform/wasm/wasm-format.h"
#include "port/fd.h"
#include "port/file.h"

namespace ld::wasmlink
{

inline constexpr uint32_t none = 0xffffffff;

/* bytes of an input file or of the link's arena; no terminator */
struct Text {
    const char *p;
    uint32_t n;
};

struct Relocation {
    uint32_t offset; /* in its chunk */
    uint32_t index;  /* a symbol of the file, or a type for TypeIndexLeb */
    int64_t addend;
    wasm::Reloc type;
};

/* one string of a section of strings */
struct Piece {
    uint32_t input_offset;
    uint32_t size; /* with its terminator */
    uint64_t output_offset;
    bool live;
};

enum class ChunkKind : uint8_t { Function, Segment, Custom };

/* A piece of input that is kept or dropped as a whole: a function with its
   size field, a data segment, a custom section.  The linker's own functions
   and the merged strings of a segment are chunks without a file. */
struct Chunk {
    ChunkKind kind;
    uint32_t file;
    Text name;
    const uint8_t *data;
    uint32_t size;
    uint32_t input_offset; /* in the contents of its section */
    uint32_t relocations;  /* first of Link::relocations */
    uint32_t relocation_count;
    uint32_t comdat; /* of the file, or none */
    bool live;
    bool discarded; /* in a comdat group another file gave */
    /* a function */
    uint32_t signature;
    uint32_t code_offset; /* the size field's length */
    Text debug_name;      /* for the name section, when not `name` */
    Text export_name;
    bool has_export_name;
    uint32_t index;       /* the function's, in the output */
    uint32_t table_index; /* its place in the function table, or none */
    /* a segment or a custom section */
    uint32_t alignment; /* log2 */
    uint32_t flags;     /* wasm::segment_* */
    bool merge;         /* cut into strings */
    bool merged;        /* the strings of several chunks, written here */
    uint32_t pieces;    /* first of Link::pieces */
    uint32_t piece_count;
    uint32_t parent;        /* the merged chunk its strings went to */
    uint32_t output;        /* the output segment or custom section */
    uint64_t output_offset; /* in it; a function's in the code section */
    uint32_t section_index; /* a custom section's, in its file */
};

/* (Shared: another module, given to the link, defines it) */
enum class Definition : uint8_t { Undefined, Lazy, Shared, Defined };

struct Symbol {
    Text name;
    wasm::SymbolKind kind;
    uint32_t flags; /* wasm::symbol_* */
    Definition state;
    uint32_t file;  /* that defines it, or first named it; none: the linker */
    uint32_t chunk; /* a function's, a data symbol's segment, a section's */
    uint64_t value; /* data: the offset in its segment, or the address */
    uint64_t size;
    uint32_t element;   /* a defined global, tag or table of the link */
    uint32_t signature; /* a function's or tag's; none when not known */
    uint8_t value_type; /* an undefined global's or table's */
    bool is_mutable;
    Text import_module;
    Text import_name;
    bool has_import_module;
    bool has_import_name;
    bool local;
    bool referenced; /* live, for a symbol without a chunk */
    bool used_in_object;
    bool force_export;
    bool force_import; /* a stub library names it */
    bool reported;     /* as undefined */
    bool is_stub;      /* never in the table: its address is null */
    uint32_t stub;     /* the function that stands for an undefined one */
    uint32_t index;    /* an import's index in its index space */
    bool has_index;
    uint32_t table_index;
    uint32_t got_index;
    bool got_imported;    /* the GOT entry is GOT.mem's or GOT.func's */
    bool called_directly; /* by a call instruction of an object */
    uint32_t lazy_file;   /* Lazy: the archive member that defines it */
};

struct Global {
    uint32_t file;
    Text name;
    uint8_t type;
    bool is_mutable;
    const uint8_t *init; /* an object's initializer with its end, or null */
    uint32_t init_size;
    uint64_t value; /* the linker's own: a constant */
    bool live;
    uint32_t index;
};

struct Tag {
    uint32_t file;
    Text name;
    uint32_t signature;
    bool live;
    uint32_t index;
};

struct Table {
    uint32_t file;
    Text name;
    uint8_t element_type;
    uint32_t limit_flags;
    uint64_t minimum;
    uint64_t maximum;
    bool live;
    uint32_t number;
};

struct InitFunction {
    uint32_t priority;
    uint32_t symbol; /* of the file, then of the link */
    uint32_t order;
};

struct Comdat {
    Text name;
    bool kept;
};

struct NamePair {
    Text name;
    Text value;
};

struct Feature {
    uint8_t prefix;
    Text name;
};

/* an import of an object, as far as a symbol needs it */
struct ObjectImport {
    Text module;
    Text field;
    uint32_t signature; /* function, tag */
    uint8_t value_type; /* global, table */
    bool is_mutable;
    uint32_t limit_flags;
    uint64_t minimum;
    uint64_t maximum;
};

struct File {
    Text name{}; /* as messages give it: PATH or ARCHIVE(MEMBER) */
    const uint8_t *data{};
    size_t size{};
    bool lazy{}; /* an archive member not taken yet */
    bool parsed{};
    bool live{};
    common::vector<uint32_t> types; /* signatures of the link */
    common::vector<uint8_t> type_used;
    common::vector<uint32_t> type_map; /* the output's type indexes */
    common::vector<uint32_t> symbols;  /* of the link */
    common::vector<uint32_t>
        functions; /* chunks, in the code section's order */
    common::vector<uint32_t> segments;
    common::vector<uint32_t> customs;
    common::vector<uint32_t> globals;
    common::vector<uint32_t> tags;
    common::vector<uint32_t> tables;
    common::vector<InitFunction> init_functions;
    common::vector<Comdat> comdats;
    common::vector<Feature> features;
    common::vector<NamePair> languages;
    common::vector<NamePair> tools;
    common::vector<NamePair> sdks;
    uint32_t table_symbols{};
    uint32_t table_imports{};
    ObjectImport table_import{};
};

/* a line of a stub library: a symbol the embedder gives, and what it needs
   the module to export */
struct StubEntry {
    const char *file;
    Text name;
    uint32_t dependencies; /* first of Link::stub_dependencies */
    uint32_t dependency_count;
};

/* the type one object gives a global function */
struct FunctionUse {
    uint32_t file;
    uint32_t index; /* in the file's symbols */
    uint32_t signature;
};

struct Signature {
    uint32_t at; /* in Link::signature_types: the parameters, the results */
    uint32_t parameters;
    uint32_t results;
};

struct OutputSegment {
    Text name{};
    uint32_t alignment{};
    uint64_t size{};
    uint64_t start{};
    bool bss{};
    bool passive{};
    bool tls{};
    uint32_t index{};
    common::vector<uint32_t> chunks;
};

struct OutputCustom {
    Text name{};
    uint64_t size{};
    common::vector<uint32_t> chunks;
};

struct Export {
    Text name;
    uint8_t kind;
    uint32_t index;
};

enum class Unresolved : uint8_t { Error, Warn, Ignore, ImportDynamic };

struct Options {
    const char *output{};
    const char *entry{};
    bool no_entry{};
    bool is_64{};
    bool has_width{};
    bool gc_sections{};
    bool merge_data_segments{};
    bool export_all{};
    bool export_dynamic{};
    bool has_export_dynamic{};
    bool export_table{};
    bool import_table{};
    bool growable_table{};
    bool import_memory{};
    Text memory_import_module{};
    Text memory_import_name{};
    bool export_memory{};
    bool has_export_memory{};
    Text memory_export_name{};
    bool shared_memory{};
    bool stack_first{};
    bool no_growable_memory{};
    bool shared{};
    bool pie{};
    bool symbolic{};             /* -Bsymbolic */
    bool any_shared_signature{}; /* --no-shlib-sigcheck */
    bool is_pic{}; /* shared or pie: the loader chooses the bases */
    bool import_undefined{};
    Unresolved unresolved{};
    bool strip_all{};
    bool strip_debug{};
    bool check_features{};
    bool has_features{};
    bool fatal_warnings{};
    bool demangle{};
    bool verbose{};
    bool whole_archive{};
    uint32_t optimize{};
    uint64_t global_base{};
    bool has_global_base{};
    uint64_t table_base{};
    uint64_t stack_size{};
    uint64_t initial_memory{};
    uint64_t initial_heap{};
    uint64_t max_memory{};
    common::vector<Text> exports; /* --export and --export-if-defined */
    common::vector<Text> optional_exports; /* --export-if-defined */
    common::vector<Text> required_exports; /* --export */
    common::vector<Text> undefined;        /* -u */
    common::vector<Text> allow_undefined;  /* --allow-undefined-file */
    common::vector<Text> features;
    common::vector<Text> extra_features;
    common::vector<Text> keep_sections;
    common::vector<const char *> search_paths;
    common::vector<Text> runtime_paths; /* -rpath */
};

/* the symbols the linker knows by name */
struct Known {
    uint32_t call_ctors;
    uint32_t call_dtors;
    uint32_t init_memory;
    uint32_t init_tls;
    uint32_t apply_data_relocs;
    uint32_t apply_global_relocs;
    uint32_t apply_tls_relocs;
    uint32_t apply_global_tls_relocs;
    uint32_t start_function;
    uint32_t stack_pointer;
    uint32_t tls_base;
    uint32_t tls_size;
    uint32_t tls_align;
    uint32_t dso_handle;
    uint32_t data_end;
    uint32_t rodata_start;
    uint32_t rodata_end;
    uint32_t stack_low;
    uint32_t stack_high;
    uint32_t global_base;
    uint32_t heap_base;
    uint32_t heap_end;
    uint32_t memory_base;
    uint32_t table_base;
    uint32_t first_page_end;
    uint32_t init_memory_flag;
    uint32_t function_table;
};

struct Link {
    Options options;
    FILE *err{};
    port::Dir directory{};
    const LinkHost *host{};
    const char *program{};
    uint32_t errors{};
    bool fatal{}; /* a fatal error was reported: the rest is silent */
    bool reported{};
    bool last_multiline{};
    uint32_t warnings{};
    common::BlockArena<> memory;
    common::vector<port::FileMapping> mappings;

    common::vector<File> files;
    common::vector<uint32_t> objects;      /* files taken, in wasm-ld's order */
    common::vector<uint32_t> shared_files; /* the modules the loader needs */
    common::vector<Chunk> chunks;
    common::vector<Relocation> relocations;
    common::vector<Piece> pieces;
    common::vector<Symbol> symbols;
    common::vector<uint32_t> symbol_order; /* the table's symbols as inserted */
    common::unordered_map<common::StringKey, uint32_t> symbol_index;
    common::unordered_map<common::StringKey, uint32_t> comdat_index;
    common::vector<Global> globals;
    common::vector<Tag> tags;
    common::vector<Table> tables;
    common::vector<Signature> signatures;
    common::vector<uint8_t> signature_types;
    common::vector<FunctionUse> function_uses;
    common::vector<uint32_t> synthetic_functions; /* chunks */
    common::vector<uint32_t> synthetic_globals;
    common::vector<uint32_t> synthetic_tables;
    common::vector<uint32_t> stub_functions; /* symbols, one a signature */
    uint32_t parse_depth{};
    common::vector<StubEntry> stubs;
    common::vector<Text> stub_dependencies;
    Known known{};
    bool legacy_function_table{};

    /* the output */
    common::vector<OutputSegment> segments;
    common::vector<OutputCustom> customs;
    common::vector<uint32_t>
        types; /* signatures, in the type section's order */
    common::vector<uint32_t> type_of_signature;
    uint32_t table_limit_flags{};
    uint64_t table_minimum{};
    uint64_t table_maximum{};
    common::vector<uint32_t> imports; /* symbols */
    uint32_t imported_functions{};
    uint32_t imported_globals{};
    uint32_t imported_tags{};
    uint32_t imported_tables{};
    common::vector<uint32_t> functions;       /* chunks, in index order */
    common::vector<uint32_t> output_globals;  /* globals */
    common::vector<uint32_t> got_symbols;     /* globals that hold an address */
    common::vector<uint32_t> got_imports;     /* symbols the loader finds */
    common::vector<uint32_t> address_globals; /* exported data symbols */
    common::vector<uint32_t> output_tags;
    common::vector<uint32_t> output_tables;
    common::vector<uint32_t> table_entries; /* function symbols */
    common::vector<InitFunction> init_functions;
    common::vector<Export> exports;
    common::vector<Text> allowed_features;
    bool emit_bss{};
    uint64_t memory_pages{};
    uint64_t max_memory_pages{};
    uint64_t code_size{};
    uint64_t static_size{};      /* of the data, for dylink.0 */
    uint32_t static_alignment{}; /* log2 */
    bool extended_const{};       /* constant expressions may add */
    common::Buffer out{};
};

/* ---- wasm-linker.cpp ---- */
VFORMAT(2, 3) void error(Link *l, const char *format, ...);
VFORMAT(2, 3) void warning(Link *l, const char *format, ...);
VFORMAT(2, 3) Text text_format(Link *l, const char *format, ...);
Text text_of(const char *text);
Text text_copy(Link *l, const char *text, size_t n);
bool text_equal(Text a, Text b);
bool text_is(Text a, const char *literal);
bool text_starts_with(Text a, const char *prefix);
int text_length(Text a);
const char *file_name(Link *l, uint32_t file);
/* a symbol's name as messages give it: demangled unless --no-demangle */
Text symbol_display(Link *l, Text name);

/* ---- wasm-linker-input.cpp ---- */
uint32_t signature_intern(Link *l, const uint8_t *parameters, uint32_t np,
                          const uint8_t *results, uint32_t nr);
Text signature_display(Link *l, uint32_t signature);
uint32_t symbol_find(Link *l, Text name);
/* the table's symbol of that name, made undefined-and-unnamed if new */
uint32_t symbol_insert(Link *l, Text name, bool *inserted);
Symbol symbol_blank(Text name);
uint32_t symbol_add_local(Link *l, const Symbol &symbol);
bool symbol_is_defined(const Symbol &s);
bool symbol_is_shared(const Symbol &s);
bool symbol_is_undefined(const Symbol &s);
bool symbol_is_weak(const Symbol &s);
bool symbol_is_hidden(const Symbol &s);
bool symbol_is_live(Link *l, const Symbol &s);
void symbol_mark_live(Link *l, uint32_t symbol);
uint32_t file_add(Link *l, Text name, const uint8_t *data, size_t size,
                  bool lazy);
/* reads an object and resolves its symbols; a lazy file is taken */
/* whether the bytes are a module made to be loaded (-shared) */
bool is_shared_module(const uint8_t *data, size_t size);
void shared_file_parse(Link *l, uint32_t file);
void object_parse(Link *l, uint32_t file);
/* the symbols a lazy member would define enter the table as lazy */
void object_parse_lazy(Link *l, uint32_t file);
void archive_add(Link *l, const char *path, const uint8_t *data, size_t size);
void symbol_extract(Link *l, uint32_t symbol);
uint32_t synthetic_function_add(Link *l, const char *name, uint32_t flags,
                                uint32_t signature);
void function_body_set(Link *l, uint32_t chunk, const common::Buffer &body);
uint32_t chunk_add(Link *l, const Chunk &chunk);

/* ---- wasm-linker-layout.cpp ---- */
void synthetic_symbols_create(Link *l);
void function_variants_resolve(Link *l);
void optional_symbols_create(Link *l);
void weak_undefined_handle(Link *l);
void lazy_symbols_demote(Link *l);
void strings_split(Link *l);
void live_mark(Link *l);
/* the function table's symbol; `required` where nothing names it yet */
void function_table_resolve(Link *l, bool required);
bool symbol_is_exported(Link *l, const Symbol &s);
/* everything between the live chunks and the bytes */
void layout_run(Link *l);
uint64_t chunk_offset(Link *l, uint32_t chunk, uint64_t offset);
uint64_t chunk_address(Link *l, uint32_t chunk, uint64_t offset);
uint64_t data_symbol_address(Link *l, const Symbol &s);
uint32_t function_index_of(Link *l, const Symbol &s);
/* where the function is in the table: the function's own, so that every
   name of it gives the same */
uint32_t table_index_of(Link *l, const Symbol &s);
uint32_t type_index_of(Link *l, uint32_t signature);
uint32_t type_register(Link *l, uint32_t signature);
void custom_sections_calculate(Link *l);
bool segment_in_data_section(Link *l, const OutputSegment &s);
bool segment_needs_passive_init(Link *l, const OutputSegment &s);

/* ---- wasm-linker-write.cpp ---- */
/* the number a relocation of the chunk stands for */
uint64_t relocation_value(Link *l, uint32_t chunk, const Relocation &reloc);
void module_write(Link *l);

} // namespace ld::wasmlink

#endif
