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
Unit *ast_builder_open(pp::Context *p, const Options *o);
/* a pragma says that code may read or change the floating-point environment: no operation that
   reads it is merged with another or moved past a call */
void ast_builder_floating_environment(Unit *unit);
/* the AST to read (the first member of cc) */
Ast *ast_builder_ast(Unit *unit);
/* the unit symbol table, built from the symbols the front end made, when it
   has made them all: the back end reads them there (SymbolInfo::of) and not in
   the parser's.  codegen_built_unit_emit (codegen/emit.h) calls it */
void ast_builder_unit_symbols_build(Unit *unit);
/* the unit's tables as bytes, before ast_builder_unit_symbols_build; and read into a unit just opened with the
   same options, whose `ok` says whether they fit.  codegen_built_unit_write and _read (codegen/emit.h) call them */
void ast_builder_unit_write(Unit *unit, common::RecordWriter &stream);
void ast_builder_unit_read(Unit *unit, common::RecordReader &stream);
/* codegen_built_unit_close (codegen/emit.h) calls it */
void ast_builder_close(Unit *unit);

/* -Wpsabi (codegen/psabi-warnings.cpp).  The AST has no source locations, so
   the other front end notes one, in its own terms, for each site whose type
   ast_builder_psabi_wanted takes: a definition's result (key: the
   function's symbol), a parameter (its symbol) and a call of a named
   function, virtual ones included (the call node, location of the first
   such argument, else of the result).  The report is the other front end's:
   true if the warning is an error. */
/* a call in function caller (a front end that builds its calls apart from
   the AST) of callee (0: none named) whose argument, or result, has type t,
   a vector ast_builder_psabi_wanted takes */
void ast_builder_psabi_call(Unit *unit, uint32_t caller, uint32_t callee,
                            uint32_t location, AstQualifiedType t, bool result);
bool ast_builder_psabi_wanted(Unit *unit, AstQualifiedType t);
void ast_builder_psabi_site(Unit *unit, PsabiSiteKind kind, uint32_t key,
                            uint32_t location);
void ast_builder_psabi_reporter(Unit *unit,
                                bool (*report)(void *context, uint32_t location,
                                               const char *text),
                                void *context);

/* whether -Wframe-larger-than= is given */
bool ast_builder_warns_of_frames(const Unit *unit);
/* -Wframe-larger-than= (codegen/frame-size-warnings.cpp): where the warning of
   function s is, a location of pp's, and its name there */
void ast_builder_frame_site(Unit *unit, uint32_t s, uint32_t location,
                            std::string_view name);

/* -g: the other front end's source locations, in its own terms, as the nodes
   hold them for codegen's line table, and how codegen reads one (false:
   none).  Without a describer the two setters below do nothing. */
void ast_builder_location_describer(
    Unit *unit,
    bool (*describe)(void *context, uint32_t location, const char **name,
                     uint32_t *line, uint32_t *column),
    void *context);
/* the location the nodes ast_builder_node makes from now on get; returns the
   one before */
uint32_t ast_builder_location(Unit *unit, uint32_t location);
/* whether there is a describer: the debug setters do something */
bool ast_builder_debugging(Unit *unit);
/* the source's identifier of a symbol named by its linkage name, for the
   function's debug entry */
void ast_builder_symbol_debug_kind(Unit *unit, uint32_t s, AstDebugKind kind);
/* a static local of the function whose symbol is function */
void ast_builder_symbol_debug_owner(Unit *unit, uint32_t s, uint32_t function);
/* a member function or static data member of the class whose struct is record */
void ast_builder_symbol_debug_class(Unit *unit, uint32_t s,
                                    AstQualifiedType record);
/* -g, where C's type of a declaration lost what C++'s says (an enumeration
   lowered to its underlying type): the type a debugger is told instead, of a
   variable, a function's result or a field */
void ast_builder_symbol_debug_type(Unit *unit, uint32_t s, AstQualifiedType t);
void ast_builder_type_record_debug_type(Unit *unit, AstQualifiedType record,
                                        uint32_t field, AstQualifiedType t);
/* an enumeration for -g alone, its enumerators made with
   ast_builder_debug_enumerator; scoped: enum class */
AstQualifiedType ast_builder_type_debug_enum(Unit *unit, const char *name,
                                             size_t length, const char *scope,
                                             size_t scope_length,
                                             AstQualifiedType underlying,
                                             const uint32_t *enumerators,
                                             uint32_t count, bool scoped);
uint32_t ast_builder_debug_enumerator(Unit *unit, const char *name,
                                      size_t length, int64_t value);
/* the namespaces a symbol is in, outermost first, "a::b"; an unnamed one is
   "?", an inline one has a "+" before its name */
void ast_builder_symbol_debug_scope(Unit *unit, uint32_t s, const char *scope,
                                    size_t length);
/* a class's direct virtual bases: count pairs of (the base's struct, the
   bytes below the virtual table's address point where its offset is) */
void ast_builder_type_record_debug_virtual_bases(Unit *unit,
                                                 AstQualifiedType record,
                                                 const uint32_t *pairs,
                                                 uint32_t count);
/* a type char32_t or the like, distinct from `underlying`, for -g alone */
AstQualifiedType ast_builder_type_debug_character(Unit *unit, const char *name,
                                                  size_t length,
                                                  AstQualifiedType underlying);
/* a string for an AstDebugChild */
uint32_t ast_builder_debug_string(Unit *unit, const char *text, size_t length);
void ast_builder_type_record_debug_children(Unit *unit, AstQualifiedType record,
                                            const AstDebugChild *children,
                                            uint32_t count);
/* a class's name with its template arguments, and its namespaces */
void ast_builder_type_record_debug_name(Unit *unit, AstQualifiedType record,
                                        const char *name, size_t length,
                                        const char *scope, size_t scope_length);
void ast_builder_type_record_debug_kind(Unit *unit, AstQualifiedType record,
                                        uint32_t field, AstDebugKind kind,
                                        AstQualifiedType base);
void ast_builder_symbol_debug_name(Unit *unit, uint32_t s, const char *name,
                                   size_t length);

/* ---- types ---- */
AstQualifiedType ast_builder_type_basic(AstTypeKind kind);
AstQualifiedType ast_builder_type_qualified(Unit *unit, AstQualifiedType t,
                                            int qualifiers);
AstQualifiedType ast_builder_type_pointer(Unit *unit, AstQualifiedType to);
/* _Atomic(value), with C11's layout: a record may still be incomplete when its size is set */
AstQualifiedType ast_builder_type_atomic(Unit *unit, AstQualifiedType value);
/* _Complex of a floating-point element */
AstQualifiedType ast_builder_type_complex(Unit *unit, AstQualifiedType element);
/* clang's ext_vector_type(count) of element (bool: a bit per element) */
AstQualifiedType ast_builder_type_ext_vector(Unit *unit,
                                             AstQualifiedType element,
                                             uint64_t count);
/* GNU vector_size of count elements of element (an arithmetic type, not bool) */
AstQualifiedType ast_builder_type_vector(Unit *unit, AstQualifiedType element,
                                         uint64_t count);
/* known false: an array of unknown bound */
AstQualifiedType ast_builder_type_array(Unit *unit, AstQualifiedType element,
                                        uint64_t count, bool known);
/* GNU C's variable length array of element: its bound is the expression
   size (a node of integer type, evaluated where the array's variable is
   declared and converted to size_t); the type is one per call, and sizes
   are captured once per declaration */
AstQualifiedType ast_builder_type_vla(Unit *unit, AstQualifiedType element,
                                      uint32_t size);
AstQualifiedType ast_builder_type_function(Unit *unit, AstQualifiedType result,
                                           const AstQualifiedType *parameters,
                                           uint32_t count, bool variadic);
/* ... of no parameters, not variadic */
inline AstQualifiedType ast_builder_type_function(Unit *unit,
                                                  AstQualifiedType result)
{
    return ast_builder_type_function(unit, result, {}, 0, false);
}
AstQualifiedType ast_builder_type_ptrdiff(Unit *unit);
/* the target's __builtin_va_list */
AstQualifiedType ast_builder_type_va_list(Unit *unit);
/* x86-64 System V: the element of the array that is __builtin_va_list */
AstQualifiedType ast_builder_type_va_list_tag(Unit *unit);
/* the target's size of t in bytes */
uint64_t ast_builder_type_size(Unit *unit, AstQualifiedType t);
/* a struct (a union if is_union) named name, incomplete until
   ast_builder_type_record_complete gives its fields (so that a field can
   point to it) */
AstQualifiedType ast_builder_type_record(Unit *unit, const char *name,
                                         size_t length, bool is_union);
/* aligned() on the record itself, before it is completed: raises its
   alignment and size, not the alignment AAPCS64 passes it by */
void ast_builder_type_record_aligned(Unit *unit, AstQualifiedType record,
                                     uint32_t alignment);
/* the record's fields in order, laid out by C's rules; names[i] and
   lengths[i] name field i, aligned[i] is its aligned attribute's
   alignment in bytes (0: none), packed[i] whether it has the packed
   attribute, widths[i] its width if it is a bit-field (-1: it is not) */
/* a C++ class non-trivial for the purposes of calls: returned through the
   result address (x8 on AArch64, memory on x86-64) whatever its size */
void ast_builder_type_record_in_memory(Unit *unit, AstQualifiedType record);
/* a C++ empty class, one byte of C's layout without a value: x86-64 passes
   and returns it in nothing, as C's empty struct */
void ast_builder_type_record_no_data(Unit *unit, AstQualifiedType record);
void ast_builder_type_record_complete(
    Unit *unit, AstQualifiedType record, const AstQualifiedType *fields,
    const char *const *names, const size_t *lengths, const uint32_t *aligned,
    const uint8_t *packed, const int32_t *widths, uint32_t count);
/* ... in bits (a bit-field's first bit) */
uint64_t ast_builder_type_record_bit_offset(Unit *unit, AstQualifiedType record,
                                            uint32_t field);
void ast_builder_type_record_set_offset(Unit *unit, AstQualifiedType record,
                                        uint32_t field, uint64_t bit_offset);
void ast_builder_type_record_set_size(Unit *unit, AstQualifiedType record,
                                      uint64_t size, uint32_t align);

/* the value of node n if it is an integer constant */
bool ast_builder_integer_value(Unit *unit, uint32_t n, uint64_t *value);

/* ---- symbols ---- */
/* flags AstSymbolFlag*; depth
   0 for file scope */
uint32_t ast_builder_symbol(Unit *unit, AstSymbolKind kind, const char *name,
                            size_t length, AstQualifiedType t,
                            AstStorageClass storage, uint32_t flags,
                            uint32_t depth);
void ast_builder_symbol_assembler_name(Unit *unit, uint32_t s, const char *name,
                                       size_t length);
/* emitted though nothing refers to it (attribute used); a static local
   is then a top-level symbol too */
void ast_builder_symbol_keep(Unit *unit, uint32_t s);
/* a static local emitted with its function, referenced or not (an inline
   function's: where the function is); its declaration node is in the
   function's body */
void ast_builder_symbol_with_function(Unit *unit, uint32_t s,
                                      uint32_t function);
/* the symbol's type, replacing the one it was made with */
void ast_builder_symbol_retype(Unit *unit, uint32_t s, AstQualifiedType type);
/* a function the program's start runs (.init_array; the default
   priority): GNU C's __attribute__((constructor)) */
void ast_builder_symbol_constructor(Unit *unit, uint32_t s);
/* ... or after main returns (.fini_array): __attribute__((destructor)) */
void ast_builder_symbol_destructor(Unit *unit, uint32_t s);
/* the functions so marked are run in the order of `place`, from 1 on (else a
   constructor in the order of the symbols) */
void ast_builder_symbol_start_order(Unit *unit, uint32_t s, uint32_t place);
/* the priority of a constructor or destructor (0: the default; a smaller
   number runs first, a destructor's last) */
void ast_builder_symbol_priority(Unit *unit, uint32_t s, uint32_t priority);
/* GNU C's __attribute__((cleanup(function))) on a local variable: the
   function is called with the variable's address when its scope ends */
void ast_builder_symbol_cleanup(Unit *unit, uint32_t s, uint32_t function);
void ast_builder_symbol_flags_add(Unit *unit, uint32_t s, uint32_t flags);
/* written weak: another definition may replace this one, also one that would else be a copy of it */
void ast_builder_symbol_weak(Unit *unit, uint32_t s);
/* GNU C's __attribute__((pure)) on a function, or __attribute__((const)) */
void ast_builder_symbol_purity(Unit *unit, uint32_t s, bool is_const);
/* clang's preserve_most or preserve_all on a function */
void ast_builder_symbol_preserve(Unit *unit, uint32_t s, AstPreserve preserve);
/* With options->eh: the run-time symbols the landing pads of cleanup variables call (_Unwind_Resume;
   C++: __cxa_begin_catch and std::terminate, C: abort, for a cleanup that throws) and the personality
   routine (C++: __gxx_personality_v0, C: __gcc_personality_v0, as clang).  Once per TU, before a
   function with a cleanup variable is emitted; no effect without options->eh (doc/PLAN-vir-eh.md). */
void ast_builder_exceptions_ready(Unit *unit, bool cxx);
/* ... with a personality routine of the unit's own */
void ast_builder_exceptions_ready_with(Unit *unit, uint32_t personality);
/* after ast_builder_exceptions_ready(c, true): the personality routine,
   __cxa_begin_catch and std::terminate */
void ast_builder_exception_symbols(const Unit *unit, uint32_t *personality,
                                   uint32_t *begin_catch, uint32_t *terminate);
/* label l has its address taken (&&label), which is
   codegen_label_reference(l) (codegen/emit.h) */
void ast_builder_label_address_taken(Unit *unit, uint32_t l);
const Options *ast_builder_options(const Unit *unit);
/* whether the x86 feature NAME is enabled in the function SYMBOL (its target
   attribute and the command line) */
bool ast_builder_symbol_has_x86_feature(const Unit *unit, uint32_t symbol,
                                        const char *name);
/* caller has all the x86 features that callee has (true for another target) */
bool ast_builder_x86_features_within(const Unit *unit, uint32_t callee,
                                     uint32_t caller);
/* try/catch (doc/PLAN-vir-eh.md E3).  A handler's catch type is a symbol (the _ZTI object of the type,
   AST_SYMBOL_VARIABLE) or 0 for catch (...). */
struct AstBuilderCatch {
    uint32_t type; /* _ZTI symbol, 0: catch (...) */
    uint32_t body; /* the handler's statement */
};
/* whether the translation unit has exceptions (landing pads are made) */
bool ast_builder_exceptions_enabled(Unit *unit);
/* the bytes of function s's widest vector register (x86-64: AVX, AVX-512) */
uint32_t ast_builder_vector_bytes(Unit *unit, uint32_t s);
uint32_t ast_builder_integer_vector_bytes(Unit *unit, uint32_t s);
/* whether the target is WebAssembly with `feature` (arch/wasm/features.h) */
bool ast_builder_has_wasm_feature(const Unit *unit, uint32_t feature);
/* whether function s may pick a register's bytes by a table (x86-64: pshufb, SSSE3) */
bool ast_builder_has_byte_shuffle(Unit *unit, uint32_t s);
/* __builtin_cpu_supports(name), or _is: the runtime table's name (empty: a
   feature that reads as 0), the word in it and the bit or the value; false:
   no such feature */
struct AstCpuQuery {
    const char *table = {};
    int word = 0, value = 0;
};
bool ast_builder_x86_cpu_query(const char *name, bool is, AstCpuQuery *out);
/* void __cxa_end_catch(void *): the cleanup function of a handler's variable (it ignores the argument) */
uint32_t ast_builder_end_catch_function(Unit *unit);
/* GNU C's __attribute__((section(name))): the section the symbol is
   placed in */
/* s is an alias of the symbol named name (alias("name")) */
void ast_builder_symbol_alias(Unit *unit, uint32_t s, const char *name,
                              size_t length, bool is_ifunc);
/* s's COMDAT group (ELF) is named name instead of s */
void ast_builder_symbol_comdat(Unit *unit, uint32_t s, const char *name,
                               size_t length);
void ast_builder_symbol_section(Unit *unit, uint32_t s, const char *name,
                                size_t length);
/* WebAssembly's import_module, import_name and export_name of a function: a
   null one is not said */
void ast_builder_symbol_wasm_names(Unit *unit, uint32_t s,
                                   std::string_view import_module,
                                   std::string_view import_name,
                                   std::string_view export_name);
/* GNU C's __attribute__((target(features))) on a function (x86-64): the
   instructions its code may use */
void ast_builder_symbol_target(Unit *unit, uint32_t s, const char *features,
                               size_t length);
/* GNU C's __attribute__((visibility(name))): "hidden", "protected" */
/* -flto: a symbol that was this unit's alone, or emitted only where it is used, is for other units too: under
   this name, hidden; or as it is */
void ast_builder_symbol_globalize(Unit *unit, uint32_t s, const char *name,
                                  size_t length);
void ast_builder_symbol_emit_always(Unit *unit, uint32_t s);
void ast_builder_symbol_visibility(Unit *unit, uint32_t s, const char *name,
                                   size_t length);
/* GNU C's __attribute__((aligned(alignment))) on a variable: its least
   alignment in bytes */
void ast_builder_symbol_align(Unit *unit, uint32_t s, uint32_t alignment);
/* CcAttributeFlag* added to the symbol's attributes */
/* Windows' dllimport: reached through the import table's __imp_NAME */
void ast_builder_symbol_imported(Unit *unit, uint32_t s);
void ast_builder_symbol_attribute_flags_add(Unit *unit, uint32_t s,
                                            uint32_t flags);
/* tls_model: set, and read */
void ast_builder_symbol_tls_model(Unit *unit, uint32_t s, TlsModel model);
TlsModel ast_builder_symbol_tls_model(const Unit *unit, uint32_t s);
/* s is a function defined by a front end that builds its code apart (as
   VIR): its parameter symbols and the location of its definition (0: none) */
void ast_builder_symbol_define(Unit *unit, uint32_t s,
                               const uint32_t *parameters, uint32_t count,
                               uint32_t location = 0);
/* ... with no parameters */
inline void ast_builder_symbol_define(Unit *unit, uint32_t s)
{
    const uint32_t none = 0;
    ast_builder_symbol_define(unit, s, &none, 0);
}
/* s is defined as another symbol is, with the same parameters and place (a
   constructor's complete object variant built from the base one's body) */
bool ast_builder_symbol_is_defined(Unit *unit, uint32_t s);
/* one that was declared is a static of this unit */
void ast_builder_symbol_make_static(Unit *unit, uint32_t s);
void ast_builder_symbol_define_as(Unit *unit, uint32_t s, uint32_t like);
/* the next definition or declaration of file scope, in order */
void ast_builder_toplevel(Unit *unit, uint32_t s);

/* ---- nodes ---- */
uint32_t ast_builder_node(Unit *unit, AstNodeKind op, AstQualifiedType t,
                          uint32_t a, uint32_t b, uint32_t c_, uint16_t aux,
                          uint8_t flags);
uint32_t ast_builder_list(Unit *unit, const uint32_t *items, uint32_t count);

/* a builtin of the C front end's table named so (name[0..length)): its
   signature in the table's letters (the result, then the parameters), or
   NULL; ast_builder_builtin_call is its call of type t, the arguments
   converted to the parameters' types (0 if there is no such builtin) */
const char *ast_builder_builtin_signature(const char *name, size_t length);
uint32_t ast_builder_builtin_call(Unit *unit, const char *name, size_t length,
                                  AstQualifiedType t, const uint32_t *args,
                                  uint32_t count);
/* ... of no arguments */
inline uint32_t ast_builder_builtin_call(Unit *unit, const char *name,
                                         size_t length, AstQualifiedType t)
{
    return ast_builder_builtin_call(unit, name, length, t, {}, 0);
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
uint32_t ast_builder_x86_generic(Unit *unit, const char *name,
                                 const uint32_t *values, uint32_t n);
/* an operand of an x86 builtin whose code is a stencil: a constant (its
   value) or a value, which stands for itself by its type */
struct AstBuilderOperand {
    AstQualifiedType type = 0;
    bool constant = false;
    int64_t value = 0;
};
/* the builtin name[0..length) of result type t over such operands, or the
   type-generic builtin name over them; 0 if it is not one a stencil does */
uint32_t ast_builder_x86_operands_call(Unit *unit, const char *name,
                                       size_t length, AstQualifiedType t,
                                       const AstBuilderOperand *operands,
                                       uint32_t count);
uint32_t ast_builder_x86_generic_operands(Unit *unit, const char *name,
                                          const AstBuilderOperand *operands,
                                          uint32_t count);
/* value: the constant's 64 bits, sign-extended for a signed type and
   zero-extended for an unsigned one (unsigned __int128 included) */
uint32_t ast_builder_integer(Unit *unit, AstQualifiedType t, int64_t value);
/* a string literal of count elements of size bytes each, terminator
   included (bytes has them all); kind LEX_TOKEN_STRING .. */
uint32_t ast_builder_string(Unit *unit, AstQualifiedType element,
                            const void *bytes, uint32_t count, uint8_t size,
                            uint8_t kind);
/* the bytes of variable s (size of them, the rest of its type zero) and the
   addresses stored in them, with no initializer tree; `before`:
   RawData::before */
void ast_builder_symbol_raw_data(Unit *unit, uint32_t s, const uint8_t *bytes,
                                 uint32_t size,
                                 const RawRelocation *relocations,
                                 uint32_t relocation_count,
                                 uint32_t before = 0);
/* ... with no addresses */
inline void ast_builder_symbol_raw_data(Unit *unit, uint32_t s,
                                        const uint8_t *bytes, uint32_t size)
{
    ast_builder_symbol_raw_data(unit, s, bytes, size, {}, 0);
}

/* the bytes of the variable or string literal the code generator's number r
   names; false: they are not known here (a variable of zeros, an external
   one) */
bool ast_builder_data(const Unit *unit, uint32_t r, RawData *out);
/* HACK */
struct HackUnit { uint32_t symbols, strings, toplevel_count; uint32_t *toplevel; };
HackUnit ast_builder_hack(Unit *unit);
bool ast_builder_hack_variable(const Unit *unit, uint32_t s);
std::string_view ast_builder_symbol_name(const Unit *unit, uint32_t s);

/* the same string with no node: the code generator's number of the string
   (the direct C++ builder, which refers to it by number) */
uint32_t ast_builder_string_data(Unit *unit, const void *bytes, uint32_t count,
                                 uint8_t size, uint8_t kind);
/* the code generator's number of the string node ast_builder_string made */
uint32_t ast_builder_string_index(const Unit *unit, uint32_t node);
/* a label (AST_NODE_LABEL's a, AST_NODE_GOTO's a); defined by the
   AST_NODE_LABEL node made with ast_builder_label_define */
uint32_t ast_builder_label(Unit *unit, const char *name, size_t length);

/* GNU asm: a string (the template, a constraint, a clobber) after its
   escape sequences, text[0..length) */
struct AstBuilderAsmText {
    const char *text = {};
    size_t length = 0;
};
/* one operand: its [symbolic name] (text NULL: none), its constraint and
   the expression's node (an lvalue for an output) */
struct AstBuilderAsmOperand {
    AstBuilderAsmText name, constraint;
    uint32_t expr = 0;
    /* the operand's type, when no node stands for it (expr 0) */
    uint32_t type = 0;
};
/* a file-scope asm("...") of the translation unit */
void ast_builder_file_asm(Unit *unit, AstBuilderAsmText tmpl);
/* AST_NODE_ASM of an asm statement: operands[0 .. outputs) are the
   outputs, the rest inputs; extended is false for basic asm (no colon) */
uint32_t ast_builder_asm(Unit *unit, AstBuilderAsmText tmpl, bool is_volatile,
                         bool is_inline, bool extended,
                         const AstBuilderAsmOperand *operands, uint32_t outputs,
                         uint32_t count, const AstBuilderAsmText *clobbers = {},
                         uint32_t clobber_count = 0,
                         const uint32_t *labels = {}, uint32_t label_count = 0);

} // namespace cc
#endif
