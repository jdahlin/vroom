#ifndef VCC_FRONTEND_C_AST_BUILDER_H
#define VCC_FRONTEND_C_AST_BUILDER_H
/*
 * ast-builder.h: the AST that code generation reads (frontend/ast.h, the
 * records of frontend/cplusplus/c/cc.h), built by another front end: the C++ front
 * end's lowering (frontend/cplusplus/lower/).
 *
 * The builder is compiled in C's module and makes every record through
 * the C front end's own constructors, so the side tables codegen reads
 * (spans, interned types, pools) are as C's parser leaves them.  The AST's
 * conventions are C's:
 *
 *   - an lvalue node (AST_NODE_FLAG_LVALUE) used as a value is read by
 *     codegen: there is no load node; every other conversion is a CAST;
 *   - a function's body is an AST_NODE_BLOCK whose a/aux are the list and
 *     count of its parameter symbols (every parameter has one, name 0 if
 *     unnamed); an automatic variable is an AST_NODE_DECLARATION (a: sym,
 *     b: initializer), a static local only its symbol (body: initializer);
 *   - a label, case or default node's c is its statement;
 *   - AST_NODE_FOR's c is the list [step, body];
 *   - a pointer plus an integer has the pointer first and the integer
 *     converted to ptrdiff_t; comparisons and logical operators are int.
 *
 * Names are the symbol's: a symbol of file scope is named by its symbol
 * name (codegen adds Darwin's underscore), a static local by its assembler
 * name (ast_builder_symbol_assembler_name), which is written as given.
 */
#include <string_view>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frontend/ast.h"

namespace common
{
struct RecordReader;
struct RecordWriter;
} // namespace common

namespace cc
{

/* a translation unit's AST, its tables made as C's are for o's target; p
   receives codegen's diagnostics and gives -g's lines */
cc::Unit *ast_builder_open(pp::Context *p, const cc::Options *o);
/* a pragma says that code may read or change the floating-point environment: no operation that
   reads it is merged with another or moved past a call */
void ast_builder_floating_environment(cc::Unit *unit);
/* the AST to read (the first member of cc) */
Ast *ast_builder_ast(cc::Unit *unit);
/* the unit symbol table, built from the symbols the front end made, when it
   has made them all: the back end reads them there (SymbolInfo::of) and not in
   the parser's.  codegen_built_unit_emit (codegen/emit.h) calls it */
void ast_builder_unit_symbols_build(cc::Unit *unit);
/* the unit's tables as bytes, before ast_builder_unit_symbols_build; and read into a unit just opened with the
   same options, whose `ok` says whether they fit.  codegen_built_unit_write and _read (codegen/emit.h) call them */
void ast_builder_unit_write(cc::Unit *unit, common::RecordWriter &stream);
void ast_builder_unit_read(cc::Unit *unit, common::RecordReader &stream);
/* codegen_built_unit_close (codegen/emit.h) calls it */
void ast_builder_close(cc::Unit *unit);

/* -Wpsabi (codegen/psabi-warnings.cpp).  The AST has no source locations, so
   the other front end notes one, in its own terms, for each site whose type
   ast_builder_psabi_wanted takes: a definition's result (key: the
   function's symbol), a parameter (its symbol) and a call of a named
   function, virtual ones included (the call node, location of the first
   such argument, else of the result).  The report is the other front end's:
   true if the warning is an error. */
enum {
    AstBuilderPsabiResult,
    AstBuilderPsabiParameter,
    AstBuilderPsabiCall,
    AstBuilderPsabiDirectCall
};
/* a call in function caller (a front end that builds its calls apart from
   the AST) of callee (0: none named) whose argument, or result, has type t,
   a vector ast_builder_psabi_wanted takes */
void ast_builder_psabi_call(cc::Unit *unit, uint32_t caller, uint32_t callee,
                            uint32_t location, cc::AstQualifiedType t,
                            bool result);
bool ast_builder_psabi_wanted(cc::Unit *unit, cc::AstQualifiedType t);
void ast_builder_psabi_site(cc::Unit *unit, int kind, uint32_t key,
                            uint32_t location);
void ast_builder_psabi_reporter(cc::Unit *unit,
                                bool (*report)(void *context, uint32_t location,
                                               const char *text),
                                void *context);

/* whether -Wframe-larger-than= is given */
bool ast_builder_warns_of_frames(const cc::Unit *unit);
/* -Wframe-larger-than= (codegen/frame-size-warnings.cpp): where the warning of
   function s is, a location of pp's, and its name there */
void ast_builder_frame_site(cc::Unit *unit, uint32_t s, uint32_t location,
                            std::string_view name);

/* -g: the other front end's source locations, in its own terms, as the nodes
   hold them for codegen's line table, and how codegen reads one (false:
   none).  Without a describer the two setters below do nothing. */
void ast_builder_location_describer(
    cc::Unit *unit,
    bool (*describe)(void *context, uint32_t location, const char **name,
                     uint32_t *line, uint32_t *column),
    void *context);
/* the location the nodes ast_builder_node makes from now on get; returns the
   one before */
uint32_t ast_builder_location(cc::Unit *unit, uint32_t location);
/* whether there is a describer: the debug setters do something */
bool ast_builder_debugging(cc::Unit *unit);
/* the source's identifier of a symbol named by its linkage name, for the
   function's debug entry */
void ast_builder_symbol_debug_kind(cc::Unit *unit, uint32_t s, int kind);
/* a static local of the function whose symbol is function */
void ast_builder_symbol_debug_owner(cc::Unit *unit, uint32_t s,
                                    uint32_t function);
/* a member function or static data member of the class whose struct is record */
void ast_builder_symbol_debug_class(cc::Unit *unit, uint32_t s,
                                    cc::AstQualifiedType record);
/* -g, where C's type of a declaration lost what C++'s says (an enumeration
   lowered to its underlying type): the type a debugger is told instead, of a
   variable, a function's result or a field */
void ast_builder_symbol_debug_type(cc::Unit *unit, uint32_t s,
                                   cc::AstQualifiedType t);
void ast_builder_type_record_debug_type(cc::Unit *unit,
                                        cc::AstQualifiedType record,
                                        uint32_t field, cc::AstQualifiedType t);
/* an enumeration for -g alone, its enumerators made with
   ast_builder_debug_enumerator; scoped: enum class */
cc::AstQualifiedType ast_builder_type_debug_enum(
    cc::Unit *unit, const char *name, size_t length, const char *scope,
    size_t scope_length, cc::AstQualifiedType underlying,
    const uint32_t *enumerators, uint32_t count, bool scoped);
uint32_t ast_builder_debug_enumerator(cc::Unit *unit, const char *name,
                                      size_t length, int64_t value);
/* the namespaces a symbol is in, outermost first, "a::b"; an unnamed one is
   "?", an inline one has a "+" before its name */
void ast_builder_symbol_debug_scope(cc::Unit *unit, uint32_t s,
                                    const char *scope, size_t length);
/* a class's direct virtual bases: count pairs of (the base's struct, the
   bytes below the virtual table's address point where its offset is) */
void ast_builder_type_record_debug_virtual_bases(cc::Unit *unit,
                                                 cc::AstQualifiedType record,
                                                 const uint32_t *pairs,
                                                 uint32_t count);
/* a type char32_t or the like, distinct from `underlying`, for -g alone */
cc::AstQualifiedType
ast_builder_type_debug_character(cc::Unit *unit, const char *name,
                                 size_t length,
                                 cc::AstQualifiedType underlying);
/* a string for an AstDebugChild */
uint32_t ast_builder_debug_string(cc::Unit *unit, const char *text,
                                  size_t length);
void ast_builder_type_record_debug_children(cc::Unit *unit,
                                            cc::AstQualifiedType record,
                                            const cc::AstDebugChild *children,
                                            uint32_t count);
/* a class's name with its template arguments, and its namespaces */
void ast_builder_type_record_debug_name(cc::Unit *unit,
                                        cc::AstQualifiedType record,
                                        const char *name, size_t length,
                                        const char *scope, size_t scope_length);
void ast_builder_type_record_debug_kind(cc::Unit *unit,
                                        cc::AstQualifiedType record,
                                        uint32_t field, int kind,
                                        cc::AstQualifiedType base);
void ast_builder_symbol_debug_name(cc::Unit *unit, uint32_t s, const char *name,
                                   size_t length);

/* ---- types ---- */
cc::AstQualifiedType ast_builder_type_basic(int kind); /* AST_TYPE_VOID .. */
cc::AstQualifiedType ast_builder_type_qualified(cc::Unit *unit,
                                                cc::AstQualifiedType t,
                                                int qualifiers);
cc::AstQualifiedType ast_builder_type_pointer(cc::Unit *unit,
                                              cc::AstQualifiedType to);
/* _Atomic(value), with C11's layout: a record may still be incomplete when its size is set */
cc::AstQualifiedType ast_builder_type_atomic(cc::Unit *unit,
                                             cc::AstQualifiedType value);
/* _Complex of a floating-point element */
cc::AstQualifiedType ast_builder_type_complex(cc::Unit *unit,
                                              cc::AstQualifiedType element);
/* clang's ext_vector_type(count) of element (bool: a bit per element) */
cc::AstQualifiedType ast_builder_type_ext_vector(cc::Unit *unit,
                                                 cc::AstQualifiedType element,
                                                 uint64_t count);
/* GNU vector_size of count elements of element (an arithmetic type, not bool) */
cc::AstQualifiedType ast_builder_type_vector(cc::Unit *unit,
                                             cc::AstQualifiedType element,
                                             uint64_t count);
/* known false: an array of unknown bound */
cc::AstQualifiedType ast_builder_type_array(cc::Unit *unit,
                                            cc::AstQualifiedType element,
                                            uint64_t count, bool known);
/* GNU C's variable length array of element: its bound is the expression
   size (a node of integer type, evaluated where the array's variable is
   declared and converted to size_t); the type is one per call, and sizes
   are captured once per declaration */
cc::AstQualifiedType ast_builder_type_vla(cc::Unit *unit,
                                          cc::AstQualifiedType element,
                                          uint32_t size);
cc::AstQualifiedType
ast_builder_type_function(cc::Unit *unit, cc::AstQualifiedType result,
                          const cc::AstQualifiedType *parameters,
                          uint32_t count, bool variadic);
/* ... of no parameters, not variadic */
inline cc::AstQualifiedType
ast_builder_type_function(cc::Unit *unit, cc::AstQualifiedType result)
{
    return ast_builder_type_function(unit, result, nullptr, 0, false);
}
cc::AstQualifiedType ast_builder_type_ptrdiff(cc::Unit *unit);
/* the target's __builtin_va_list */
cc::AstQualifiedType ast_builder_type_va_list(cc::Unit *unit);
/* x86-64 System V: the element of the array that is __builtin_va_list */
cc::AstQualifiedType ast_builder_type_va_list_tag(cc::Unit *unit);
/* the target's size of t in bytes */
uint64_t ast_builder_type_size(cc::Unit *unit, cc::AstQualifiedType t);
/* a struct (a union if is_union) named name, incomplete until
   ast_builder_type_record_complete gives its fields (so that a field can
   point to it) */
cc::AstQualifiedType ast_builder_type_record(cc::Unit *unit, const char *name,
                                             size_t length, bool is_union);
/* aligned() on the record itself, before it is completed: raises its
   alignment and size, not the alignment AAPCS64 passes it by */
void ast_builder_type_record_aligned(cc::Unit *unit,
                                     cc::AstQualifiedType record,
                                     uint32_t alignment);
/* the record's fields in order, laid out by C's rules; names[i] and
   lengths[i] name field i, aligned[i] is its aligned attribute's
   alignment in bytes (0: none), packed[i] whether it has the packed
   attribute, widths[i] its width if it is a bit-field (-1: it is not) */
/* a C++ class non-trivial for the purposes of calls: returned through the
   result address (x8 on AArch64, memory on x86-64) whatever its size */
void ast_builder_type_record_in_memory(cc::Unit *unit,
                                       cc::AstQualifiedType record);
/* a C++ empty class, one byte of C's layout without a value: x86-64 passes
   and returns it in nothing, as C's empty struct */
void ast_builder_type_record_no_data(cc::Unit *unit,
                                     cc::AstQualifiedType record);
void ast_builder_type_record_complete(
    cc::Unit *unit, cc::AstQualifiedType record,
    const cc::AstQualifiedType *fields, const char *const *names,
    const size_t *lengths, const uint32_t *aligned, const uint8_t *packed,
    const int32_t *widths, uint32_t count);
/* ... in bits (a bit-field's first bit) */
uint64_t ast_builder_type_record_bit_offset(cc::Unit *unit,
                                            cc::AstQualifiedType record,
                                            uint32_t field);
void ast_builder_type_record_set_offset(cc::Unit *unit,
                                        cc::AstQualifiedType record,
                                        uint32_t field, uint64_t bit_offset);
void ast_builder_type_record_set_size(cc::Unit *unit,
                                      cc::AstQualifiedType record,
                                      uint64_t size, uint32_t align);

/* the value of node n if it is an integer constant */
bool ast_builder_integer_value(cc::Unit *unit, uint32_t n, uint64_t *value);

/* ---- symbols ---- */
/* kind AST_SYMBOL_*, storage AST_STORAGE_*, flags AST_SYMBOL_FLAG_*; depth
   0 for file scope */
uint32_t ast_builder_symbol(cc::Unit *unit, int kind, const char *name,
                            size_t length, cc::AstQualifiedType t, int storage,
                            uint32_t flags, uint32_t depth);
void ast_builder_symbol_assembler_name(cc::Unit *unit, uint32_t s,
                                       const char *name, size_t length);
/* emitted though nothing refers to it (attribute used); a static local
   is then a top-level symbol too */
void ast_builder_symbol_keep(cc::Unit *unit, uint32_t s);
/* a static local emitted with its function, referenced or not (an inline
   function's: where the function is); its declaration node is in the
   function's body */
void ast_builder_symbol_with_function(cc::Unit *unit, uint32_t s,
                                      uint32_t function);
/* the symbol's type, replacing the one it was made with */
void ast_builder_symbol_retype(cc::Unit *unit, uint32_t s,
                               cc::AstQualifiedType type);
/* a function the program's start runs (.init_array; the default
   priority): GNU C's __attribute__((constructor)) */
void ast_builder_symbol_constructor(cc::Unit *unit, uint32_t s);
/* ... or after main returns (.fini_array): __attribute__((destructor)) */
void ast_builder_symbol_destructor(cc::Unit *unit, uint32_t s);
/* the functions so marked are run in the order of `place`, from 1 on (else a
   constructor in the order of the symbols) */
void ast_builder_symbol_start_order(cc::Unit *unit, uint32_t s, uint32_t place);
/* the priority of a constructor or destructor (0: the default; a smaller
   number runs first, a destructor's last) */
void ast_builder_symbol_priority(cc::Unit *unit, uint32_t s, uint32_t priority);
/* GNU C's __attribute__((cleanup(function))) on a local variable: the
   function is called with the variable's address when its scope ends */
void ast_builder_symbol_cleanup(cc::Unit *unit, uint32_t s, uint32_t function);
void ast_builder_symbol_flags_add(cc::Unit *unit, uint32_t s, uint32_t flags);
/* written weak: another definition may replace this one, also one that would else be a copy of it */
void ast_builder_symbol_weak(cc::Unit *unit, uint32_t s);
/* GNU C's __attribute__((pure)) on a function, or __attribute__((const)) */
void ast_builder_symbol_purity(cc::Unit *unit, uint32_t s, bool is_const);
/* clang's preserve_most or preserve_all on a function */
void ast_builder_symbol_preserve(cc::Unit *unit, uint32_t s,
                                 AstPreserve preserve);
/* With options->eh: the run-time symbols the landing pads of cleanup variables call (_Unwind_Resume;
   C++: __cxa_begin_catch and std::terminate, C: abort, for a cleanup that throws) and the personality
   routine (C++: __gxx_personality_v0, C: __gcc_personality_v0, as clang).  Once per TU, before a
   function with a cleanup variable is emitted; no effect without options->eh (doc/PLAN-vir-eh.md). */
void ast_builder_exceptions_ready(cc::Unit *unit, bool cxx);
/* ... with a personality routine of the unit's own */
void ast_builder_exceptions_ready_with(cc::Unit *unit, uint32_t personality);
/* after ast_builder_exceptions_ready(c, true): the personality routine,
   __cxa_begin_catch and std::terminate */
void ast_builder_exception_symbols(const cc::Unit *unit, uint32_t *personality,
                                   uint32_t *begin_catch, uint32_t *terminate);
/* label l has its address taken (&&label), which is
   codegen_label_reference(l) (codegen/emit.h) */
void ast_builder_label_address_taken(cc::Unit *unit, uint32_t l);
const cc::Options *ast_builder_options(const cc::Unit *unit);
/* whether the x86 feature NAME is enabled in the function SYMBOL (its target
   attribute and the command line) */
bool ast_builder_symbol_has_x86_feature(const cc::Unit *unit, uint32_t symbol,
                                        const char *name);
/* caller has all the x86 features that callee has (true for another target) */
bool ast_builder_x86_features_within(const cc::Unit *unit, uint32_t callee,
                                     uint32_t caller);
/* try/catch (doc/PLAN-vir-eh.md E3).  A handler's catch type is a symbol (the _ZTI object of the type,
   AST_SYMBOL_VARIABLE) or 0 for catch (...). */
struct AstBuilderCatch {
    uint32_t type; /* _ZTI symbol, 0: catch (...) */
    uint32_t body; /* the handler's statement */
};
/* whether the translation unit has exceptions (landing pads are made) */
bool ast_builder_exceptions_enabled(cc::Unit *unit);
/* the bytes of function s's widest vector register (x86-64: AVX, AVX-512) */
uint32_t ast_builder_vector_bytes(cc::Unit *unit, uint32_t s);
uint32_t ast_builder_integer_vector_bytes(cc::Unit *unit, uint32_t s);
/* whether the target is WebAssembly with `feature` (arch/wasm/features.h) */
bool ast_builder_has_wasm_feature(const cc::Unit *unit, uint32_t feature);
/* whether function s may pick a register's bytes by a table (x86-64: pshufb, SSSE3) */
bool ast_builder_has_byte_shuffle(cc::Unit *unit, uint32_t s);
/* __builtin_cpu_supports(name), or _is: the runtime table's name (empty: a
   feature that reads as 0), the word in it and the bit or the value; false:
   no such feature */
struct AstCpuQuery {
    const char *table = nullptr;
    int word = 0, value = 0;
};
bool ast_builder_x86_cpu_query(const char *name, bool is, AstCpuQuery *out);
/* void __cxa_end_catch(void *): the cleanup function of a handler's variable (it ignores the argument) */
uint32_t ast_builder_end_catch_function(cc::Unit *unit);
/* GNU C's __attribute__((section(name))): the section the symbol is
   placed in */
/* s is an alias of the symbol named name (alias("name")) */
void ast_builder_symbol_alias(cc::Unit *unit, uint32_t s, const char *name,
                              size_t length);
/* s's COMDAT group (ELF) is named name instead of s */
void ast_builder_symbol_comdat(cc::Unit *unit, uint32_t s, const char *name,
                               size_t length);
void ast_builder_symbol_section(cc::Unit *unit, uint32_t s, const char *name,
                                size_t length);
/* WebAssembly's import_module, import_name and export_name of a function: a
   null one is not said */
void ast_builder_symbol_wasm_names(cc::Unit *unit, uint32_t s,
                                   std::string_view import_module,
                                   std::string_view import_name,
                                   std::string_view export_name);
/* GNU C's __attribute__((target(features))) on a function (x86-64): the
   instructions its code may use */
void ast_builder_symbol_target(cc::Unit *unit, uint32_t s, const char *features,
                               size_t length);
/* GNU C's __attribute__((visibility(name))): "hidden", "protected" */
/* -flto: a symbol that was this unit's alone, or emitted only where it is used, is for other units too: under
   this name, hidden; or as it is */
void ast_builder_symbol_globalize(cc::Unit *unit, uint32_t s, const char *name,
                                  size_t length);
void ast_builder_symbol_emit_always(cc::Unit *unit, uint32_t s);
void ast_builder_symbol_visibility(cc::Unit *unit, uint32_t s, const char *name,
                                   size_t length);
/* GNU C's __attribute__((aligned(alignment))) on a variable: its least
   alignment in bytes */
void ast_builder_symbol_align(cc::Unit *unit, uint32_t s, uint32_t alignment);
/* CcAttributeFlag* added to the symbol's attributes */
/* Windows' dllimport: reached through the import table's __imp_NAME */
void ast_builder_symbol_imported(cc::Unit *unit, uint32_t s);
void ast_builder_symbol_attribute_flags_add(cc::Unit *unit, uint32_t s,
                                            uint32_t flags);
/* tls_model: CcTls* (0: none) set, and read */
void ast_builder_symbol_tls_model(cc::Unit *unit, uint32_t s, int model);
int ast_builder_symbol_tls_model(const cc::Unit *unit, uint32_t s);
/* s is a function defined by a front end that builds its code apart (as
   VIR): its parameter symbols and the location of its definition (0: none) */
void ast_builder_symbol_define(cc::Unit *unit, uint32_t s,
                               const uint32_t *parameters, uint32_t count,
                               uint32_t location = 0);
/* ... with no parameters */
inline void ast_builder_symbol_define(cc::Unit *unit, uint32_t s)
{
    const uint32_t none = 0;
    ast_builder_symbol_define(unit, s, &none, 0);
}
/* s is defined as another symbol is, with the same parameters and place (a
   constructor's complete object variant built from the base one's body) */
bool ast_builder_symbol_is_defined(cc::Unit *unit, uint32_t s);
void ast_builder_symbol_define_as(cc::Unit *unit, uint32_t s, uint32_t like);
/* the next definition or declaration of file scope, in order */
void ast_builder_toplevel(cc::Unit *unit, uint32_t s);

/* ---- nodes ---- */
uint32_t ast_builder_node(cc::Unit *unit, int op, cc::AstQualifiedType t,
                          uint32_t a, uint32_t b, uint32_t c_, uint16_t aux,
                          uint8_t flags);
uint32_t ast_builder_list(cc::Unit *unit, const uint32_t *items,
                          uint32_t count);

/* a builtin of the C front end's table named so (name[0..length)): its
   signature in the table's letters (the result, then the parameters), or
   NULL; ast_builder_builtin_call is its call of type t, the arguments
   converted to the parameters' types (0 if there is no such builtin) */
const char *ast_builder_builtin_signature(const char *name, size_t length);
uint32_t ast_builder_builtin_call(cc::Unit *unit, const char *name,
                                  size_t length, cc::AstQualifiedType t,
                                  const uint32_t *args, uint32_t count);
/* ... of no arguments */
inline uint32_t ast_builder_builtin_call(cc::Unit *unit, const char *name,
                                         size_t length, cc::AstQualifiedType t)
{
    return ast_builder_builtin_call(unit, name, length, t, nullptr, 0);
}
/* x86-64: the instruction a call of the header-declared function
   name[0..length) with C linkage and no definition is (_mm_pause, __rdtsc,
   ...); 0 if it is not one */
/* the parameters of the one name[0..length) is, -1 if it is none */
int ast_builder_x86_header_params(const char *name, size_t length);
/* the C library function the builtin __builtin_NAME (name[0..length) is
   NAME) declares implicitly, as clang does: its prototype in the front
   end's builtin table letters (*clang_encoding false) or in clang's
   Builtins.def encoding (true), and the symbol it calls, NULL if that is
   NAME; false if there is no such builtin */
bool ast_builder_library_builtin(const char *name, size_t length,
                                 const char **signature, bool *clang_encoding,
                                 const char **symbol);
/* whether name is one of the __atomic_*, __sync_* and __c11_atomic_* calls:
   the number of arguments as written (the orders a __sync_ call lacks not
   counted), and the result: 0 void, 1 bool, 2 the type the first argument
   points to, 3 int, 4 unsigned int */
bool ast_builder_atomic_shape(const char *name, size_t length, int *written,
                              int *result);
uint32_t ast_builder_x86_generic(cc::Unit *unit, const char *name,
                                 const uint32_t *values, uint32_t n);
/* an operand of an x86 builtin whose code is a stencil: a constant (its
   value) or a value, which stands for itself by its type */
struct AstBuilderOperand {
    cc::AstQualifiedType type = 0;
    bool constant = false;
    int64_t value = 0;
};
/* the builtin name[0..length) of result type t over such operands, or the
   type-generic builtin name over them; 0 if it is not one a stencil does */
uint32_t ast_builder_x86_operands_call(cc::Unit *unit, const char *name,
                                       size_t length, cc::AstQualifiedType t,
                                       const AstBuilderOperand *operands,
                                       uint32_t count);
uint32_t ast_builder_x86_generic_operands(cc::Unit *unit, const char *name,
                                          const AstBuilderOperand *operands,
                                          uint32_t count);
/* value: the constant's 64 bits, sign-extended for a signed type and
   zero-extended for an unsigned one (unsigned __int128 included) */
uint32_t ast_builder_integer(cc::Unit *unit, cc::AstQualifiedType t,
                             int64_t value);
/* a string literal of count elements of size bytes each, terminator
   included (bytes has them all); kind LEX_TOKEN_STRING .. */
uint32_t ast_builder_string(cc::Unit *unit, cc::AstQualifiedType element,
                            const void *bytes, uint32_t count, uint8_t size,
                            uint8_t kind);
/* the bytes of variable s (size of them, the rest of its type zero) and the
   addresses stored in them, with no initializer tree; `before`:
   RawData::before */
void ast_builder_symbol_raw_data(cc::Unit *unit, uint32_t s,
                                 const uint8_t *bytes, uint32_t size,
                                 const cc::RawRelocation *relocations,
                                 uint32_t relocation_count,
                                 uint32_t before = 0);
/* ... with no addresses */
inline void ast_builder_symbol_raw_data(cc::Unit *unit, uint32_t s,
                                        const uint8_t *bytes, uint32_t size)
{
    ast_builder_symbol_raw_data(unit, s, bytes, size, nullptr, 0);
}

/* the bytes of the variable or string literal the code generator's number r
   names; false: they are not known here (a variable of zeros, an external
   one) */
bool ast_builder_data(const cc::Unit *unit, uint32_t r, cc::RawData *out);
std::string_view ast_builder_symbol_name(const cc::Unit *unit, uint32_t s);

/* the same string with no node: the code generator's number of the string
   (the direct C++ builder, which refers to it by number) */
uint32_t ast_builder_string_data(cc::Unit *unit, const void *bytes,
                                 uint32_t count, uint8_t size, uint8_t kind);
/* the code generator's number of the string node ast_builder_string made */
uint32_t ast_builder_string_index(const cc::Unit *unit, uint32_t node);
/* a label (AST_NODE_LABEL's a, AST_NODE_GOTO's a); defined by the
   AST_NODE_LABEL node made with ast_builder_label_define */
uint32_t ast_builder_label(cc::Unit *unit, const char *name, size_t length);

/* GNU asm: a string (the template, a constraint, a clobber) after its
   escape sequences, text[0..length) */
struct AstBuilderAsmText {
    const char *text = nullptr;
    size_t length = 0;
};
/* one operand: its [symbolic name] (text NULL: none), its constraint and
   the expression's node (an lvalue for an output) */
struct AstBuilderAsmOperand {
    cc::AstBuilderAsmText name, constraint;
    uint32_t expr = 0;
    /* the operand's type, when no node stands for it (expr 0) */
    uint32_t type = 0;
};
/* a file-scope asm("...") of the translation unit */
void ast_builder_file_asm(cc::Unit *unit, cc::AstBuilderAsmText tmpl);
/* AST_NODE_ASM of an asm statement: operands[0 .. outputs) are the
   outputs, the rest inputs; extended is false for basic asm (no colon) */
uint32_t ast_builder_asm(cc::Unit *unit, cc::AstBuilderAsmText tmpl,
                         bool is_volatile, bool is_inline, bool extended,
                         const cc::AstBuilderAsmOperand *operands,
                         uint32_t outputs, uint32_t count,
                         const cc::AstBuilderAsmText *clobbers = nullptr,
                         uint32_t clobber_count = 0,
                         const uint32_t *labels = nullptr,
                         uint32_t label_count = 0);

} // namespace cc
#endif
