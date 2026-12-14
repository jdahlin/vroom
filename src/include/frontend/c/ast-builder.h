#ifndef VCC_FRONTEND_C_AST_BUILDER_H
#define VCC_FRONTEND_C_AST_BUILDER_H
/*
 * ast-builder.h: the AST that code generation reads (frontend/ast.h, the
 * records of frontend/c/cc.h), built by another front end: the C++ front
 * end's lowering (frontend/cplusplus/lower/, doc/PLAN-cxx-sema.md S1d).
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
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "codegen/gen.h"
#include "frontend/ast.h"

namespace cc
{

/* a translation unit's AST, its tables made as C's are for o's target; p
   receives codegen's diagnostics and gives -g's lines */
cc::Context *ast_builder_open(pp::Context *p, const cc::Options *o);
/* the AST to read (the first member of cc) */
Ast *ast_builder_ast(cc::Context *c);
/* generate code for the symbols added with ast_builder_toplevel (as
   o->emit says); the number of errors */
int ast_builder_emit(cc::Context *c);
void ast_builder_close(cc::Context *c);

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
void ast_builder_psabi_call(cc::Context *c, uint32_t caller, uint32_t callee,
                            uint32_t location, cc::AstQualifiedType t,
                            bool result);
bool ast_builder_psabi_wanted(cc::Context *c, cc::AstQualifiedType t);
void ast_builder_psabi_site(cc::Context *c, int kind, uint32_t key,
                            uint32_t location);
void ast_builder_psabi_reporter(cc::Context *c,
                                bool (*report)(void *context, uint32_t location,
                                               const char *text),
                                void *context);

/* -g: the other front end's source locations, in its own terms, as the nodes
   hold them for codegen's line table, and how codegen reads one (false:
   none).  Without a describer the two setters below do nothing. */
void ast_builder_location_describer(
    cc::Context *c,
    bool (*describe)(void *context, uint32_t location, const char **name,
                     uint32_t *line, uint32_t *column),
    void *context);
/* the location the nodes ast_builder_node makes from now on get; returns the
   one before */
uint32_t ast_builder_location(cc::Context *c, uint32_t location);
/* whether there is a describer: the debug setters do something */
bool ast_builder_debugging(cc::Context *c);
/* one node's */
void ast_builder_node_location(cc::Context *c, uint32_t n, uint32_t location);
/* the source's identifier of a symbol named by its linkage name, for the
   function's debug entry */
void ast_builder_symbol_debug_kind(cc::Context *c, uint32_t s, int kind);
/* a static local of the function whose symbol is function */
void ast_builder_symbol_debug_owner(cc::Context *c, uint32_t s,
                                    uint32_t function);
/* a member function or static data member of the class whose struct is record */
void ast_builder_symbol_debug_class(cc::Context *c, uint32_t s,
                                    cc::AstQualifiedType record);
/* -g, where C's type of a declaration lost what C++'s says (an enumeration
   lowered to its underlying type): the type a debugger is told instead, of a
   variable, a function's result or a field */
void ast_builder_symbol_debug_type(cc::Context *c, uint32_t s,
                                   cc::AstQualifiedType t);
void ast_builder_type_record_debug_type(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field, cc::AstQualifiedType t);
/* an enumeration for -g alone, its enumerators made with
   ast_builder_debug_enumerator; scoped: enum class */
cc::AstQualifiedType ast_builder_type_debug_enum(
    cc::Context *c, const char *name, size_t length, const char *scope,
    size_t scope_length, cc::AstQualifiedType underlying,
    const uint32_t *enumerators, uint32_t count, bool scoped);
uint32_t ast_builder_debug_enumerator(cc::Context *c, const char *name,
                                      size_t length, int64_t value);
/* the namespaces a symbol is in, outermost first, "a::b"; an unnamed one is
   "?" */
void ast_builder_symbol_debug_scope(cc::Context *c, uint32_t s,
                                    const char *scope, size_t length);
/* a class's direct virtual bases: count pairs of (the base's struct, the
   bytes below the virtual table's address point where its offset is) */
void ast_builder_type_record_debug_virtual_bases(cc::Context *c,
                                                 cc::AstQualifiedType record,
                                                 const uint32_t *pairs,
                                                 uint32_t count);
/* a class's name with its template arguments, and its namespaces */
void ast_builder_type_record_debug_name(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        const char *name, size_t length,
                                        const char *scope, size_t scope_length);
void ast_builder_type_record_debug_kind(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field, int kind,
                                        cc::AstQualifiedType base);
void ast_builder_symbol_debug_name(cc::Context *c, uint32_t s, const char *name,
                                   size_t length);

/* ---- types ---- */
cc::AstQualifiedType ast_builder_type_basic(int kind); /* AST_TYPE_VOID .. */
cc::AstQualifiedType ast_builder_type_qualified(cc::Context *c,
                                                cc::AstQualifiedType t,
                                                int qualifiers);
cc::AstQualifiedType ast_builder_type_pointer(cc::Context *c,
                                              cc::AstQualifiedType to);
/* _Atomic(value), with C11's layout */
cc::AstQualifiedType ast_builder_type_atomic(cc::Context *c,
                                             cc::AstQualifiedType value);
/* _Complex of a floating-point element */
cc::AstQualifiedType ast_builder_type_complex(cc::Context *c,
                                              cc::AstQualifiedType element);
/* clang's ext_vector_type(count) of element (bool: a bit per element) */
cc::AstQualifiedType ast_builder_type_ext_vector(cc::Context *c,
                                                 cc::AstQualifiedType element,
                                                 uint64_t count);
/* GNU vector_size of count elements of element (an arithmetic type, not bool) */
cc::AstQualifiedType ast_builder_type_vector(cc::Context *c,
                                             cc::AstQualifiedType element,
                                             uint64_t count);
/* known false: an array of unknown bound */
cc::AstQualifiedType ast_builder_type_array(cc::Context *c,
                                            cc::AstQualifiedType element,
                                            uint64_t count, bool known);
/* GNU C's variable length array of element: its bound is the expression
   size (a node of integer type, evaluated where the array's variable is
   declared and converted to size_t); the type is one per call, and sizes
   are captured once per declaration */
cc::AstQualifiedType ast_builder_type_vla(cc::Context *c,
                                          cc::AstQualifiedType element,
                                          uint32_t size);
/* value, after the bounds of the variable length arrays t has (it or what
   it points to) are evaluated and kept for t's later uses */
uint32_t ast_builder_vla_bounds_evaluated(cc::Context *c,
                                          cc::AstQualifiedType t,
                                          uint32_t value);
/* sizeof of the variable length array type t: a size_t read at run time */
uint32_t ast_builder_sizeof_vla(cc::Context *c, cc::AstQualifiedType t);
cc::AstQualifiedType
ast_builder_type_function(cc::Context *c, cc::AstQualifiedType result,
                          const cc::AstQualifiedType *parameters,
                          uint32_t count, bool variadic);
/* ... of no parameters, not variadic */
inline cc::AstQualifiedType
ast_builder_type_function(cc::Context *c, cc::AstQualifiedType result)
{
    return ast_builder_type_function(c, result, nullptr, 0, false);
}
cc::AstQualifiedType ast_builder_type_ptrdiff(cc::Context *c);
/* the target's __builtin_va_list */
cc::AstQualifiedType ast_builder_type_va_list(cc::Context *c);
/* x86-64 System V: the element of the array that is __builtin_va_list */
cc::AstQualifiedType ast_builder_type_va_list_tag(cc::Context *c);
/* the target's size of t in bytes */
uint64_t ast_builder_type_size(cc::Context *c, cc::AstQualifiedType t);
/* a struct (a union if is_union) named name, incomplete until
   ast_builder_type_record_complete gives its fields (so that a field can
   point to it) */
cc::AstQualifiedType ast_builder_type_record(cc::Context *c, const char *name,
                                             size_t length, bool is_union);
/* aligned() on the record itself, before it is completed: raises its
   alignment and size, not the alignment AAPCS64 passes it by */
void ast_builder_type_record_aligned(cc::Context *c,
                                     cc::AstQualifiedType record,
                                     uint32_t alignment);
/* the record's fields in order, laid out by C's rules; names[i] and
   lengths[i] name field i, aligned[i] is its aligned attribute's
   alignment in bytes (0: none), packed[i] whether it has the packed
   attribute, widths[i] its width if it is a bit-field (-1: it is not) */
/* a C++ class non-trivial for the purposes of calls: returned through the
   result address (x8 on AArch64, memory on x86-64) whatever its size */
void ast_builder_type_record_in_memory(cc::Context *c,
                                       cc::AstQualifiedType record);
/* a C++ empty class, one byte of C's layout without a value: x86-64 passes
   and returns it in nothing, as C's empty struct */
void ast_builder_type_record_no_data(cc::Context *c,
                                     cc::AstQualifiedType record);
void ast_builder_type_record_complete(
    cc::Context *c, cc::AstQualifiedType record,
    const cc::AstQualifiedType *fields, const char *const *names,
    const size_t *lengths, const uint32_t *aligned, const uint8_t *packed,
    const int32_t *widths, uint32_t count);
/* the offset of field i of a complete record, in bytes */
uint64_t ast_builder_type_record_offset(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field);
/* ... in bits (a bit-field's first bit) */
uint64_t ast_builder_type_record_bit_offset(cc::Context *c,
                                            cc::AstQualifiedType record,
                                            uint32_t field);
void ast_builder_type_record_set_offset(cc::Context *c,
                                        cc::AstQualifiedType record,
                                        uint32_t field, uint64_t bit_offset);
void ast_builder_type_record_set_size(cc::Context *c,
                                      cc::AstQualifiedType record,
                                      uint64_t size, uint32_t align);

/* the value of node n if it is an integer constant */
bool ast_builder_integer_value(cc::Context *c, uint32_t n, uint64_t *value);

/* ---- symbols ---- */
/* kind AST_SYMBOL_*, storage AST_STORAGE_*, flags AST_SYMBOL_FLAG_*; depth
   0 for file scope */
uint32_t ast_builder_symbol(cc::Context *c, int kind, const char *name,
                            size_t length, cc::AstQualifiedType t, int storage,
                            uint32_t flags, uint32_t depth);
void ast_builder_symbol_assembler_name(cc::Context *c, uint32_t s,
                                       const char *name, size_t length);
/* emitted though nothing refers to it (attribute used); a static local
   is then a top-level symbol too */
void ast_builder_symbol_keep(cc::Context *c, uint32_t s);
/* a static local emitted with its function, referenced or not (an inline
   function's: where the function is); its declaration node is in the
   function's body */
void ast_builder_symbol_with_function(cc::Context *c, uint32_t s);
/* a function the program's start runs (.init_array; the default
   priority): GNU C's __attribute__((constructor)) */
void ast_builder_symbol_constructor(cc::Context *c, uint32_t s);
/* ... or after main returns (.fini_array): __attribute__((destructor)) */
void ast_builder_symbol_destructor(cc::Context *c, uint32_t s);
/* the priority of a constructor or destructor (0: the default; a smaller
   number runs first, a destructor's last) */
void ast_builder_symbol_priority(cc::Context *c, uint32_t s, uint32_t priority);
/* GNU C's __attribute__((cleanup(function))) on a local variable: the
   function is called with the variable's address when its scope ends */
void ast_builder_symbol_cleanup(cc::Context *c, uint32_t s, uint32_t function);
void ast_builder_symbol_flags_add(cc::Context *c, uint32_t s, uint32_t flags);
/* clang's preserve_most or preserve_all on a function */
void ast_builder_symbol_preserve(cc::Context *c, uint32_t s,
                                 AstPreserve preserve);
/* With options->eh: the run-time symbols the landing pads of cleanup variables call (_Unwind_Resume;
   C++: __cxa_begin_catch and std::terminate, C: abort, for a cleanup that throws) and the personality
   routine (C++: __gxx_personality_v0, C: __gcc_personality_v0, as clang).  Once per TU, before a
   function with a cleanup variable is emitted; no effect without options->eh (doc/PLAN-vir-eh.md). */
void ast_builder_exceptions_ready(cc::Context *c, bool cxx);
/* after ast_builder_exceptions_ready(c, true): the personality routine,
   __cxa_begin_catch and std::terminate */
void ast_builder_exception_symbols(const cc::Context *c, uint32_t *personality,
                                   uint32_t *begin_catch, uint32_t *terminate);
/* the functions built as VIR in place of their symbols' bodies
   (doc/PLAN-cxx-vir.md), made at the first call */
/* the code generator's reference to label l's address, 0 if it is not
   taken */
uint32_t ast_builder_label_reference(cc::Context *c, uint32_t l);
/* the same, for a label whose address is taken now (&&label): marked so */
uint32_t ast_builder_label_address_taken(cc::Context *c, uint32_t l);
codegen::gen::PrebuiltFunctions *
ast_builder_prebuilt_functions(cc::Context *c, vir::Target target);
const cc::Options *ast_builder_options(const cc::Context *c);
/* whether the x86 feature NAME is enabled in the function SYMBOL (its target
   attribute and the command line) */
bool ast_builder_symbol_has_x86_feature(const cc::Context *c, uint32_t symbol,
                                        const char *name);
/* try/catch (doc/PLAN-vir-eh.md E3).  A handler's catch type is a symbol (the _ZTI object of the type,
   AST_SYMBOL_VARIABLE) or 0 for catch (...). */
struct AstBuilderCatch {
    uint32_t type; /* _ZTI symbol, 0: catch (...) */
    uint32_t body; /* the handler's statement */
};
/* A try statement: body, then the handlers.  `exception` is a void * local the builder declares in the
   statement's own block (the caller does not): when a handler is entered it holds the pointer the
   unwinder delivered, the operand of __cxa_begin_catch.  The statement the handler runs to its end
   continues after the try; a call in `body` that unwinds is matched against the handlers in order
   (the selector against the type table, as [except.handle]), cleanup variables in between run, and none
   matching continues the unwinding.  The back end matches types only through the LSDA: the handler's
   body calls __cxa_begin_catch(exception) itself and keeps __cxa_end_catch on every exit by a
   cleanup variable whose function is ast_builder_end_catch_function (the call [except.handle]
   describes).  Returns the statement. */
uint32_t ast_builder_try(cc::Context *c, uint32_t body, uint32_t exception,
                         const cc::AstBuilderCatch *handlers, uint32_t count);
/* A handler type that is a filter of the types (_ZTI symbols): the handler is entered, with a negative
   selector, when an exception none of the types matches reaches it, and no handler outside it is
   searched; one any type matches unwinds on (an LSDA filter, Itanium C++ ABI 2.5.3; a dynamic
   exception specification, whose handler calls __cxa_call_unexpected).  The handler must be the last
   of the outermost try of the function. */
uint32_t ast_builder_catch_filter(cc::Context *c, const uint32_t *types,
                                  uint32_t count);
/* whether the translation unit has exceptions (landing pads are made) */
bool ast_builder_exceptions_enabled(cc::Context *c);
bool ast_builder_exceptions_ms(cc::Context *c);
bool ast_builder_exceptions_itanium(cc::Context *c);
/* whether function s may use a population count instruction: false for
   x86-64 without POPCNT */
bool ast_builder_has_popcount(cc::Context *c, uint32_t s);
/* the bytes of function s's widest vector register (x86-64: AVX, AVX-512) */
uint32_t ast_builder_vector_bytes(cc::Context *c, uint32_t s);
uint32_t ast_builder_integer_vector_bytes(cc::Context *c, uint32_t s);
/* __builtin_cpu_supports(name), or _is: the runtime table's name (empty: a
   feature that reads as 0), the word in it and the bit or the value; false:
   no such feature */
struct AstCpuQuery {
    const char *table = nullptr;
    int word = 0, value = 0;
};
bool ast_builder_x86_cpu_query(const char *name, bool is, AstCpuQuery *out);
/* void __cxa_end_catch(void *): the cleanup function of a handler's variable (it ignores the argument) */
uint32_t ast_builder_end_catch_function(cc::Context *c);
/* GNU C's __attribute__((section(name))): the section the symbol is
   placed in */
/* s is an alias of the symbol named name (alias("name")) */
void ast_builder_symbol_alias(cc::Context *c, uint32_t s, const char *name,
                              size_t length);
/* s's COMDAT group (ELF) is named name instead of s */
void ast_builder_symbol_comdat(cc::Context *c, uint32_t s, const char *name,
                               size_t length);
void ast_builder_symbol_section(cc::Context *c, uint32_t s, const char *name,
                                size_t length);
/* GNU C's __attribute__((target(features))) on a function (x86-64): the
   instructions its code may use */
void ast_builder_symbol_target(cc::Context *c, uint32_t s, const char *features,
                               size_t length);
/* GNU C's __attribute__((visibility(name))): "hidden", "protected" */
void ast_builder_symbol_visibility(cc::Context *c, uint32_t s, const char *name,
                                   size_t length);
/* GNU C's __attribute__((aligned(alignment))) on a variable: its least
   alignment in bytes */
void ast_builder_symbol_align(cc::Context *c, uint32_t s, uint32_t alignment);
/* a function's body block, or a variable's initializer */
void ast_builder_symbol_body(cc::Context *c, uint32_t s, uint32_t node);
/* s is a function defined by a front end that builds its code apart (as
   VIR): its parameter symbols and the location of its definition (0: none) */
void ast_builder_symbol_define(cc::Context *c, uint32_t s,
                               const uint32_t *parameters, uint32_t count,
                               uint32_t location = 0);
/* ... with no parameters */
inline void ast_builder_symbol_define(cc::Context *c, uint32_t s)
{
    const uint32_t none = 0;
    ast_builder_symbol_define(c, s, &none, 0);
}
/* s is defined as another symbol is, with the same parameters and place (a
   constructor's complete object variant built from the base one's body) */
void ast_builder_symbol_define_as(cc::Context *c, uint32_t s, uint32_t like);
/* the next definition or declaration of file scope, in order */
void ast_builder_toplevel(cc::Context *c, uint32_t s);

/* ---- nodes ---- */
uint32_t ast_builder_node(cc::Context *c, int op, cc::AstQualifiedType t,
                          uint32_t a, uint32_t b, uint32_t c_, uint16_t aux,
                          uint8_t flags);
uint32_t ast_builder_list(cc::Context *c, const uint32_t *items,
                          uint32_t count);
/* musttail.cpp: mark the call a return statement's operand is (false: none) */
bool ast_builder_musttail(cc::Context *c, uint32_t value);

/* whether node n is a call (what AST_NODE_CALL_INTO takes) */
bool ast_builder_node_is_call(cc::Context *c, uint32_t n);
/* a builtin of the C front end's table named so (name[0..length)): its
   signature in the table's letters (the result, then the parameters), or
   NULL; ast_builder_builtin_call is its call of type t, the arguments
   converted to the parameters' types (0 if there is no such builtin) */
const char *ast_builder_builtin_signature(const char *name, size_t length);
uint32_t ast_builder_builtin_call(cc::Context *c, const char *name,
                                  size_t length, cc::AstQualifiedType t,
                                  const uint32_t *args, uint32_t count);
/* ... of no arguments */
inline uint32_t ast_builder_builtin_call(cc::Context *c, const char *name,
                                         size_t length, cc::AstQualifiedType t)
{
    return ast_builder_builtin_call(c, name, length, t, nullptr, 0);
}
/* x86-64: the instruction a call of the header-declared function
   name[0..length) with C linkage and no definition is (_mm_pause, __rdtsc,
   ...); 0 if it is not one */
/* the parameters of the one name[0..length) is, -1 if it is none */
int ast_builder_x86_header_params(const char *name, size_t length);
uint32_t ast_builder_x86_header_call(cc::Context *c, const char *name,
                                     size_t length, const uint32_t *args,
                                     uint32_t n);
/* abs, labs or llabs (name[0..length)) of an argument of its type, as an
   expression; 0 if it is not one, and with -fno-builtin unless `builtin`
   (the __builtin_ name was called) */
uint32_t ast_builder_abs_call(cc::Context *c, const char *name, size_t length,
                              uint32_t arg, bool builtin);
/* the call `call` of sqrt, fmin or fmax computed in place; 0 as for
   ast_builder_abs_call */
uint32_t ast_builder_math_call(cc::Context *c, const char *name, size_t length,
                               uint32_t call, bool builtin);
/* a library call written as what the front end computes (creal, bzero,
   strlen of a literal, ...); 0 as for ast_builder_abs_call */
uint32_t ast_builder_library_forward(cc::Context *c, const char *name,
                                     size_t length, cc::AstQualifiedType result,
                                     const uint32_t *args, uint32_t n);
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
/* __builtin_convertvector(vector, t): each element of vector converted
   to the element type of t, a vector type of as many elements */
/* __builtin_shufflevector(a, b, indices...): lanes of a then b, -1 any */
uint32_t ast_builder_shuffle_vector(cc::Context *c, cc::AstQualifiedType t,
                                    uint32_t a, uint32_t b,
                                    const int32_t *indices, uint32_t count);
/* __builtin_elementwise_min / _max of two vectors of one integer type */
/* ... _add_sat / _sub_sat */
uint32_t ast_builder_vector_saturate(cc::Context *c, bool sub, uint32_t a,
                                     uint32_t b);
uint32_t ast_builder_vector_minmax(cc::Context *c, bool max, uint32_t a,
                                   uint32_t b);
uint32_t ast_builder_vector_abs(cc::Context *c, uint32_t a);
uint32_t ast_builder_vector_reduce(cc::Context *c, int op, uint32_t a);
uint32_t ast_builder_x86_generic(cc::Context *c, const char *name,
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
uint32_t ast_builder_x86_operands_call(cc::Context *c, const char *name,
                                       size_t length, cc::AstQualifiedType t,
                                       const AstBuilderOperand *operands,
                                       uint32_t count);
uint32_t ast_builder_x86_generic_operands(cc::Context *c, const char *name,
                                          const AstBuilderOperand *operands,
                                          uint32_t count);
uint32_t ast_builder_complex(cc::Context *c, cc::AstQualifiedType t,
                             uint32_t re, uint32_t im);
uint32_t ast_builder_complex_part(cc::Context *c, uint32_t v, int op);
uint32_t ast_builder_convert_vector(cc::Context *c, cc::AstQualifiedType t,
                                    uint32_t vector);
/* __atomic_load_n(pointer, order): a load of type t, pointer a node of
   type t * */
uint32_t ast_builder_atomic_load(cc::Context *c, cc::AstQualifiedType t,
                                 uint32_t pointer, uint32_t order);
/* field `field` of object, a node of record type: an lvalue if object is
   one */
uint32_t ast_builder_member(cc::Context *c, uint32_t object, uint32_t field,
                            cc::AstQualifiedType t);
/* value: the constant's 64 bits, sign-extended for a signed type and
   zero-extended for an unsigned one (unsigned __int128 included) */
uint32_t ast_builder_integer(cc::Context *c, cc::AstQualifiedType t,
                             int64_t value);
uint32_t ast_builder_floating(cc::Context *c, cc::AstQualifiedType t,
                              double value);
uint32_t ast_builder_floating_literal(cc::Context *c, cc::AstQualifiedType t,
                                      const char *spelling, size_t length);
/* a string literal of count elements of size bytes each, terminator
   included (bytes has them all); kind LEX_TOKEN_STRING .. */
uint32_t ast_builder_string(cc::Context *c, cc::AstQualifiedType element,
                            const void *bytes, uint32_t count, uint8_t size,
                            uint8_t kind);
/* the bytes of variable s (size of them, the rest of its type zero) and the
   addresses stored in them, with no initializer tree */
void ast_builder_symbol_raw_data(cc::Context *c, uint32_t s,
                                 const uint8_t *bytes, uint32_t size,
                                 const cc::RawRelocation *relocations,
                                 uint32_t relocation_count);
/* ... with no addresses */
inline void ast_builder_symbol_raw_data(cc::Context *c, uint32_t s,
                                        const uint8_t *bytes, uint32_t size)
{
    ast_builder_symbol_raw_data(c, s, bytes, size, nullptr, 0);
}

/* the same string with no node: the code generator's number of the string
   (the direct C++ builder, which refers to it by number) */
uint32_t ast_builder_string_data(cc::Context *c, const void *bytes,
                                 uint32_t count, uint8_t size, uint8_t kind);
/* the code generator's number of the string node ast_builder_string made */
uint32_t ast_builder_string_index(const cc::Context *c, uint32_t node);
/* a label (AST_NODE_LABEL's a, AST_NODE_GOTO's a); defined by the
   AST_NODE_LABEL node made with ast_builder_label_define */
uint32_t ast_builder_label(cc::Context *c, const char *name, size_t length);
uint32_t ast_builder_label_define(cc::Context *c, uint32_t label,
                                  uint32_t statement);
/* &&label (GNU): an AST_NODE_LABEL_ADDRESS of type void *; the label's
   address is taken, so a computed goto may reach it */
uint32_t ast_builder_label_address(cc::Context *c, uint32_t label);
/* goto *address; (GNU): address a void * node */
uint32_t ast_builder_goto_indirect(cc::Context *c, uint32_t address);
/* AST_NODE_CASE for value (or GNU case range lo ... hi), its statement s */
uint32_t ast_builder_case(cc::Context *c, int64_t value, uint32_t s);
uint32_t ast_builder_case_range(cc::Context *c, int64_t lo, int64_t hi,
                                uint32_t s);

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
void ast_builder_file_asm(cc::Context *c, cc::AstBuilderAsmText tmpl);
/* AST_NODE_ASM of an asm statement: operands[0 .. outputs) are the
   outputs, the rest inputs; extended is false for basic asm (no colon) */
uint32_t ast_builder_asm(cc::Context *c, cc::AstBuilderAsmText tmpl,
                         bool is_volatile, bool is_inline, bool extended,
                         const cc::AstBuilderAsmOperand *operands,
                         uint32_t outputs, uint32_t count,
                         const cc::AstBuilderAsmText *clobbers = nullptr,
                         uint32_t clobber_count = 0,
                         const uint32_t *labels = nullptr,
                         uint32_t label_count = 0);

} // namespace cc
#endif
