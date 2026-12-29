#ifndef VCC_FRONTEND_C_CC_INTERNAL_H
#define VCC_FRONTEND_C_CC_INTERNAL_H
/* the files of vcc/cc/ share this header: what one of them defines and another uses */
/*
 * vcc front end: parser + sema (see cc.h).
 *
 * One pass, recursive descent, pulling macro-expanded tokens from frontend/pp/.
 * Types, records, symbols and nodes are 32-bit indices into per-TU arrays
 * that are reserved (not committed) up front, so nothing is reallocated or
 * copied while parsing.  Semantic analysis is done as each construct is
 * parsed: expression types, implicit conversions (explicit AST_NODE_CAST nodes),
 * lvalue-ness, and constant evaluation on demand.
 *
 * clang is the reference for every rule that is not plain C11: GNU
 * extensions, record layout (ported from ItaniumRecordLayoutBuilder for
 * the AArch64 target), integer constant expressions vs. foldable ones (null
 * pointer constants depend on the difference: __is_constexpr), and the
 * types of builtins.
 */
#include "port/jump.h"
#include "common/indexed-table.h"
#include "common/attributes.h"
#include "common/literal.h"
#include "port/stack-guard.h"
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "context.h"
#include "declaration-cache.h"
#include "port/job-regions.h"
#include "common/softfloat.h"
#include "common/span.h"

/* functions one file defines and another calls (external: each file compiles alone) */
#ifndef CC_PRIVATE
#define CC_PRIVATE
#endif

#define CC_IDENTIFIER(id)                                                      \
    cc::identifier_length((uint32_t)(id)), cc::identifier_string((uint32_t)(id))

namespace cc
{

/* a TU's tables */
CC_PRIVATE void translation_unit_init(cc::Context *c, pp::Context *p,
                                      const cc::Options *o);
CC_PRIVATE void translation_unit_free(cc::Context *c);
CC_PRIVATE cc::Context *translation_unit_open(pp::Context *p,
                                              const cc::Options *o);
CC_PRIVATE void translation_unit_close(cc::Context *c);

/* ---------------- types ---------------- */

struct BasicTypeLayout {
    uint8_t size, align;
};

#define AST_TYPE(c, t) (&(c)->types.ty[AST_QUALIFIED_TYPE_INDEX(t)])
#define AST_TYPE_KIND(c, t) ((c)->types.ty[AST_QUALIFIED_TYPE_INDEX(t)].kind)

/* ---------------- tokens ---------------- */

/* per keyword id: a keyword in gnu11, starts a type name, starts a declaration */
enum {
    CcKeywordClassKeyword = 1,
    CcKeywordClassStartsType = 2,
    CcKeywordClassStartsDeclaration = 4
};

/* ordinary identifiers and tags; the sym's kind tells which */
enum { CcSymbolNamespaceTag = 16 };

#define AST_NODE(i) (&c->nodes[i])
#define AST_NODE_IS_ERROR(n)                                                   \
    (AST_NODE(n)->flags &                                                      \
     cc::AstNodeFlagError) /* an error node: say nothing more about it */

/* lists: append to a temporary vector, then freeze into c->lists */
using IdList =
    common::vector<uint32_t,
                   common::InlineAllocator<64, cc::HeapTableAllocator>>;

/* ---------------- builtins ---------------- */

struct Builtin {
    const char *name;
    uint8_t id;
    uint8_t flags; /* bit 0: constexpr; upper bits: CC_LIB_* kind */
    const char
        *sig;     /* return type then parameters; '.' variadic (see sigtype) */
    uint8_t body; /* 1: a C body is bound to the spelling (builtin-body.cpp) */
};

struct ObjectBound {
    I128 offset, whole, sub;
    cc::AstQualifiedType storage;
};

CC_PRIVATE const cc::Builtin *builtin_table_get();
CC_PRIVATE uint32_t builtin_atomic_lock_free_build(cc::Context *c,
                                                   const cc::Builtin *b,
                                                   uint32_t loc);
CC_PRIVATE uint32_t builtin_atomic_lock_free_apply(cc::Context *c,
                                                   const cc::Builtin *b,
                                                   cc::IdList *argument_list,
                                                   uint32_t loc);
CC_PRIVATE uint32_t builtin_atomic_build(cc::Context *c, const cc::Builtin *b,
                                         uint32_t loc);
CC_PRIVATE uint32_t builtin_atomic_apply(cc::Context *c, const cc::Builtin *b,
                                         cc::IdList *argument_list,
                                         uint32_t loc);
CC_PRIVATE bool builtin_is_atomic(const cc::Builtin *b);
CC_PRIVATE void builtin_atomic_shape(const cc::Builtin *b, int *written,
                                     int *result);
CC_PRIVATE uint32_t builtin_rotate_build(cc::Context *c, const cc::Builtin *b,
                                         uint32_t loc);
CC_PRIVATE uint32_t builtin_bit_count_generic(cc::Context *c, int id,
                                              uint32_t loc);
CC_PRIVATE uint32_t builtin_bit_count_lower(cc::Context *c, int id, uint32_t x,
                                            uint32_t fb, uint32_t loc);
CC_PRIVATE bool builtin_object_size_pointer_bound(cc::Context *c, uint32_t n,
                                                  cc::ObjectBound *b,
                                                  unsigned depth,
                                                  unsigned mode);
CC_PRIVATE uint32_t builtin_os_log_build(cc::Context *c, int id, uint32_t loc);
CC_PRIVATE void builtin_arity_check(cc::Context *c, uint32_t loc, unsigned want,
                                    const cc::IdList *args);
CC_PRIVATE cc::AstQualifiedType builtin_signature_type(cc::Context *c, char ch);
CC_PRIVATE cc::AstQualifiedType builtin_signature_next(cc::Context *c,
                                                       const char **s);
CC_PRIVATE uint32_t builtin_stencil_row(const cc::Builtin *b);
CC_PRIVATE const cc::Builtin *builtin_stencil_named(const char *name);
CC_PRIVATE cc::AstQualifiedType builtin_type(cc::Context *c,
                                             const cc::Builtin *b);
CC_PRIVATE uint32_t vector_wasm_operator(cc::Context *c, const char *name,
                                         const uint32_t *values, uint32_t n,
                                         cc::AstQualifiedType vt, uint32_t loc);
CC_PRIVATE uint32_t vector_saturate(cc::Context *c, bool sub, uint32_t a,
                                    uint32_t b, uint32_t loc);
CC_PRIVATE bool builtin_x86_sse2_build(cc::Context *c, const char *name,
                                       cc::IdList *args,
                                       cc::AstQualifiedType rt, uint32_t loc,
                                       uint32_t *out);
uint32_t vector_convert_node(cc::Context *c, cc::AstQualifiedType rt,
                             uint32_t a, uint32_t loc);
CC_PRIVATE uint32_t vector_minmax(cc::Context *c, bool max, uint32_t a,
                                  uint32_t b, uint32_t loc);
CC_PRIVATE uint32_t builtin_elementwise_minmax_build(cc::Context *c,
                                                     const cc::Builtin *b,
                                                     uint32_t loc);
CC_PRIVATE uint32_t vector_abs(cc::Context *c, uint32_t arg, uint32_t loc);
CC_PRIVATE uint32_t vector_reduce(cc::Context *c, int op, uint32_t arg,
                                  uint32_t loc);
CC_PRIVATE uint32_t lane_generic_build(cc::Context *c, const char *name,
                                       const uint32_t *values, uint32_t n,
                                       uint32_t loc);
CC_PRIVATE uint32_t builtin_elementwise_abs_build(cc::Context *c,
                                                  const cc::Builtin *b,
                                                  uint32_t loc);
CC_PRIVATE bool builtin_has_effects(cc::Context *c, uint32_t n, bool load);
CC_PRIVATE uint32_t builtin_x86_addcarry_build(cc::Context *c,
                                               const cc::Builtin *b,
                                               const cc::IdList *args,
                                               uint32_t loc);
CC_PRIVATE uint32_t builtin_x86_cpu_build(cc::Context *c, const cc::Builtin *b,
                                          cc::IdList *args, uint32_t loc);
CC_PRIVATE uint32_t builtin_x86_pcmpstr_build(cc::Context *c,
                                              const cc::Builtin *b,
                                              cc::IdList *args,
                                              cc::AstQualifiedType rt,
                                              uint32_t loc);
CC_PRIVATE uint32_t builtin_x86_instruction_build(cc::Context *c,
                                                  const cc::Builtin *b,
                                                  cc::IdList *args,
                                                  cc::AstQualifiedType rt,
                                                  uint32_t loc);
CC_PRIVATE bool builtin_is_noreturn(const cc::Context *c, const cc::Node *x);
CC_PRIVATE uint32_t builtin_wasm_function_test_build(cc::Context *c,
                                                     cc::IdList *args,
                                                     cc::AstQualifiedType rt,
                                                     uint32_t loc);
CC_PRIVATE uint32_t builtin_wasm_build(cc::Context *c, const cc::Builtin *b,
                                       cc::IdList *args,
                                       cc::AstQualifiedType rt, uint32_t loc);
CC_PRIVATE uint32_t builtin_x86_stencil_build(cc::Context *c,
                                              const cc::Builtin *b,
                                              cc::IdList *args,
                                              cc::AstQualifiedType rt,
                                              uint32_t loc);
CC_PRIVATE uint32_t builtin_x86_simd_build(cc::Context *c, const cc::Builtin *b,
                                           cc::IdList *args,
                                           cc::AstQualifiedType rt,
                                           uint32_t loc);
CC_PRIVATE uint32_t lowering_local_new(cc::Context *c, cc::IdList *body,
                                       cc::AstQualifiedType t, uint32_t init,
                                       uint32_t loc);
CC_PRIVATE void lowering_statement_append(cc::Context *c, cc::IdList *body,
                                          uint32_t n, uint32_t loc);
CC_PRIVATE uint32_t builtin_vector_lane(cc::Context *c, uint32_t v,
                                        cc::AstQualifiedType et, unsigned i,
                                        uint32_t loc);

/* implicit conversion of an rvalue (already decayed) to type to */
enum {
    CcConversionContextNone,
    CcConversionContextInitializer,
    CcConversionContextArgument,
    CcConversionContextReturn,
    CcConversionContextAssignment
};

/* ---------------- declaration specifiers ---------------- */

struct DeclarationSpecifiers {
    cc::AstQualifiedType ty;
    int sc;
    bool inline_, noreturn, thread, auto_type, has_type, constexpr_;
    bool invalid;  /* an unknown type name stands for the type (int) */
    uint16_t sckw; /* the storage-class keyword, if any */
    uint32_t sgnloc, longloc,
        baseloc; /* signed/unsigned, the first long, short: for clang's errors */
    Attrs at;
    uint32_t align; /* alignas */
    uint32_t loc;
    uint32_t tagdecl;  /* struct/union/enum defined or declared here: its tag */
    uint32_t tdef;     /* the typedef name the type came from (sym), 0: none */
    uint32_t tdef_loc; /* ... and where it is written */
    bool
        tag_bare; /* "struct S" with no body (a reference or forward declaration) */
    uint32_t
        tds; /* the typedef the type was named by (its sym, 0: none), for diagnostics */
};

struct DeclaratorOperation {
    uint8_t kind; /* 0 ptr, 1 array, 2 func */
    uint8_t q;    /* ptr quals / array param quals */
    uint16_t fl;  /* array: TF_*; func: TF_* */
    uint32_t a,
        b; /* array: length lo/hi or vla node; func: params start, count */
    uint32_t
        np; /* func: parameter syms (after the types; K&R: no types); array: the size's location */
    uint32_t loc; /* array: opening bracket for element-type diagnostics */
    bool kr;      /* func: K&R identifier list */
};

struct Declarator {
    uint32_t name, loc;
    Attrs at;
    uint32_t psyms,
        npsyms; /* the outermost function declarator's parameter syms (list) */
    uint32_t plb, ple; /* ... its parameter list: first token, the ')' */
    bool kr; /* ... from a K&R identifier list (types follow the declarator) */
    bool has_func;
    bool invalid; /* declare reported its type (a void variable) */
};

/* the declarator op stack (shared, nested declarators push and pop) */
inline constexpr auto CC_DECLARATOR_OPERATIONS_MAX = 1u << 20;
#define CC_MEMBER_FIND_DEPTH_MAX                                               \
    256 /* nested anonymous members cc_member_find follows */

/* ---------------- struct / union / enum bodies ---------------- */

/* member scratch for cc_record_body_parse, per thread and kept across TUs: a stack
 * (a nested body pushes its members above the enclosing one's) */
struct RecordScratch {
    common::vector<cc::Field> fs;
    common::vector<uint32_t> fa; /* aligned() per member */
    common::vector<uint8_t> fp;  /* packed per member */
    uint32_t n{};                /* the members on the stack */
};

/* ---------------- across files ---------------- */

/* tu.c */
CC_PRIVATE void *heap_allocate(cc::Context *c, size_t n);
CC_PRIVATE void psabi_site_note(cc::Context *c, int kind, uint32_t key,
                                uint32_t loc);
CC_PRIVATE void replay_coverage_boundary(cc::Context *c);
CC_PRIVATE void replay_coverage_finish(cc::Context *c);
CC_PRIVATE void replay_coverage_init();
CC_PRIVATE bool replay_coverage_is_active();
/* replay.c */
CC_PRIVATE void replay_symbol_read(cc::Context *c, int ns, uint32_t id,
                                   uint32_t s);
CC_PRIVATE uint32_t replay_type_intern(cc::Context *c, const cc::Ctype *t);
CC_PRIVATE void replay_pragma_log(cc::Context *c, int kind);
CC_PRIVATE bool replay_boundary(cc::Context *c);
CC_PRIVATE void replay_region_close(cc::Context *c);
CC_PRIVATE cc::AstQualifiedType
replay_type_function(cc::Context *c, cc::AstQualifiedType ret,
                     const cc::AstQualifiedType *par, uint32_t n, int flags);
CC_PRIVATE void replay_type_new_log(cc::Context *c, uint32_t idx);
CC_PRIVATE void replay_tag_write_log(cc::Context *c, uint32_t ti);
/* a write to tag ti (or its record type) after its creation: replay.c's provenance must see it */
#define CC_REPLAY_TAG_WRITE_LOG(c, ti)                                         \
    do {                                                                       \
        if (c->dr != NULL) [[unlikely]]                                        \
            cc::replay_tag_write_log((c), (ti));                               \
    } while (0)
CC_PRIVATE void replay_region_begin(cc::Context *c);
CC_PRIVATE void replay_region_end(cc::Context *c);
/* diag.c */
CC_PRIVATE void report_error_limit(cc::Context *c);
CC_PRIVATE void diag(cc::Context *c, uint32_t loc, const char *what,
                     const char *fmt, va_list ap);
CC_PRIVATE VFORMAT(3, 4) void report_error(cc::Context *c, uint32_t loc,
                                           const char *fmt, ...);
CC_PRIVATE VFORMAT(3, 4) VNORETURN
    void report_fatal(cc::Context *c, uint32_t loc, const char *fmt, ...);
CC_PRIVATE VFORMAT(8, 9) void report(cc::Context *c, const char *what,
                                     uint32_t loc, const diag::Span *r, int nr,
                                     const diag::Fixit *fx, int nfx,
                                     const char *fmt, ...);
CC_PRIVATE VFORMAT(3, 4) void report_note(cc::Context *c, uint32_t loc,
                                          const char *fmt, ...);
extern const char *const warning_group_all[];
CC_PRIVATE bool extension_enabled_slow(cc::Context *c, const char *flag,
                                       const char *const *groups);
/* is extension warning flag (one of diag.c's cc_extension_flags) on: one test in the common case */
static inline bool extension_is_enabled(cc::Context *c, const char *flag,
                                        const char *const *groups)
{
    if ((c->ext_off > 0) && !*c->nenable) [[likely]]
        return false;
    if (c->in_extension) /* (GCC manual, Alternate Keywords) */
        return false;
    return cc::extension_enabled_slow(c, flag, groups);
}
CC_PRIVATE VFORMAT(5, 6) void report_extension(cc::Context *c, const char *flag,
                                               const char *const *groups,
                                               uint32_t loc, const char *fmt,
                                               ...);
extern const char *const warning_group_gnu[];      /* { "gnu", "pedantic" } */
extern const char *const warning_group_pedantic[]; /* { "pedantic" } */
/* an cc_report_extension that costs a load and a test while it is off */
#define CC_REPORT_EXTENSION(c, flag, groups, loc, ...)                         \
    do {                                                                       \
        if (cc::extension_is_enabled(c, flag, groups)) [[unlikely]]            \
            cc::report_extension((c), (flag), (groups), (loc), __VA_ARGS__);   \
    } while (0)
/* ... at a token spelled ms (from a macro: the caret at the invocation, the notes at the body) */
#define CC_REPORT_EXTENSION_MICROSOFT(c, ms, flag, groups, loc, ...)           \
    do {                                                                       \
        if (cc::extension_is_enabled(c, flag, groups)) [[unlikely]] {          \
            (c)->dms = (ms);                                                   \
            cc::report_extension((c), (flag), (groups), (loc), __VA_ARGS__);   \
        }                                                                      \
    } while (0)
/* ... the token at loc (from the source, not a macro: tf its flags) with a fix-it removing it */
#define CC_REPORT_EXTENSION_DELETE(c, ms, tf, flag, groups, loc, ...)          \
    do {                                                                       \
        if (cc::extension_is_enabled(c, flag, groups)) [[unlikely]] {          \
            (c)->dms = (ms);                                                   \
            if (!((tf) & pp::PpTokenFlagFromMacro))                            \
                (c)->dfx = VCC_LITERAL(diag::Fixit, (loc),                     \
                                       (loc) + (uint32_t)strlen(ms), "",       \
                                       diag::ApplicabilityMachine);            \
            cc::report_extension((c), (flag), (groups), (loc), __VA_ARGS__);   \
        }                                                                      \
    } while (0)
CC_PRIVATE void report_flag_error(cc::Context *c, const char *flag,
                                  const char *const *groups, uint32_t loc,
                                  const diag::Span *r, int nr, const char *fmt,
                                  ...) VFORMAT(7, 8);
CC_PRIVATE VFORMAT(6, 7) diag::Record *report_warning_begin(
    cc::Context *c, const char *flag, bool on, const char *const *groups,
    uint32_t loc, const char *fmt, ...);
extern const char *const warning_group_conversion[];
extern const char *const warning_group_self_assign[];
CC_PRIVATE void report_runtime_defer(cc::Context *c, const char *flag,
                                     const char *const *groups, uint32_t loc,
                                     const diag::Span *r, int nr,
                                     const char *ms, uint32_t mlen,
                                     const char *fmt, ...) VFORMAT(9, 10);
CC_PRIVATE void report_runtime_flush(cc::Context *c);
CC_PRIVATE void report_runtime(cc::Context *c, diag::Record *d);
CC_PRIVATE void unused_value_check(cc::Context *c, uint32_t e, bool comma);
CC_PRIVATE bool unused_comparison_check(cc::Context *c, uint32_t e);
CC_PRIVATE void unused_set_only_check(cc::Context *c, uint32_t e);
CC_PRIVATE VFORMAT(10,
                   11) bool report_warning(cc::Context *c, const char *flag,
                                           bool on, const char *const *groups,
                                           uint32_t loc, const diag::Span *r,
                                           int nr, const diag::Fixit *fx,
                                           int nfx, const char *fmt, ...);
CC_PRIVATE const char *identifier_name(uint32_t id, int *len);
CC_PRIVATE int identifier_length(uint32_t id);
CC_PRIVATE const char *identifier_string(uint32_t id);
/* type.c */
extern const common::IndexedTable<cc::BasicTypeLayout, cc::AstTypePointer>
    basic_types;
static inline bool type_kind_is_integer(int k);
static inline bool type_kind_is_float(int k);
CC_PRIVATE bool type_is_integer(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_bitint(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE uint32_t bitint_float_cast_build(cc::Context *, uint32_t,
                                            cc::AstQualifiedType);
CC_PRIVATE uint32_t builtin_bit_count_bitint(cc::Context *, int, uint32_t,
                                             uint32_t, unsigned, uint32_t);
CC_PRIVATE bool bitint_conversion_is_exact(cc::Context *, const cc::Value *,
                                           cc::AstQualifiedType,
                                           cc::AstQualifiedType);
CC_PRIVATE char *bitint_value_format(cc::Context *, const cc::Value *,
                                     cc::AstQualifiedType);
CC_PRIVATE uint32_t bitint_node_new_words(cc::Context *, const uint32_t *,
                                          cc::AstQualifiedType, uint32_t);
CC_PRIVATE uint32_t bitint_node_new_integer(cc::Context *, I128,
                                            cc::AstQualifiedType, uint32_t);
CC_PRIVATE uint32_t bitint_literal_parse(cc::Context *, const char *, size_t,
                                         unsigned, bool, uint32_t);
CC_PRIVATE bool bitint_read_eval(cc::Context *, uint32_t, cc::Value *);
CC_PRIVATE bool bitint_value_is_nonzero(cc::Context *, const cc::Value *);
CC_PRIVATE uint32_t bitint_node_fold(cc::Context *, uint32_t);

CC_PRIVATE bool type_is_float(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_arithmetic(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_pointer(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_scalar(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_void(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_array(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_function(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_record(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_vector(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_bool_vector(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_complex(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_initializer_aggregate(cc::Context *c,
                                              cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType canon(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_is_signed(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE uint32_t type_hash(const cc::Ctype *t);
CC_PRIVATE bool type_equal(const cc::Ctype *a, const cc::Ctype *b);
/* whether the function type x is this one */
CC_PRIVATE bool type_is_function(const cc::Context *c, uint32_t x,
                                 cc::AstQualifiedType ret,
                                 const cc::AstQualifiedType *par, uint32_t n,
                                 int flags);
CC_PRIVATE uint32_t type_function_hash(cc::AstQualifiedType ret,
                                       const cc::AstQualifiedType *par,
                                       uint32_t n, int flags);
CC_PRIVATE uint32_t type_intern(cc::Context *c, const cc::Ctype *t);
CC_PRIVATE uint32_t type_new(cc::Context *c, int kind);
CC_PRIVATE cc::AstQualifiedType type_bitint(cc::Context *c, unsigned bits,
                                            bool unsign);
CC_PRIVATE unsigned type_integer_bits(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType type_pointer(cc::Context *c,
                                             cc::AstQualifiedType base);
CC_PRIVATE cc::AstQualifiedType
type_array(cc::Context *c, cc::AstQualifiedType elem, uint64_t n, int flags);
CC_PRIVATE uint64_t type_array_length(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType
type_vla(cc::Context *c, cc::AstQualifiedType elem, uint32_t sizenode);
CC_PRIVATE cc::AstQualifiedType type_qualify(cc::Context *c,
                                             cc::AstQualifiedType t, int q);
CC_PRIVATE cc::AstQualifiedType
type_function(cc::Context *c, cc::AstQualifiedType ret,
              const cc::AstQualifiedType *par, uint32_t n,
              int flags); /* flags: TF_*, | CC_FNABI_* << 8 */
CC_PRIVATE cc::AstQualifiedType ty_fnabi(cc::Context *c, cc::AstQualifiedType t,
                                         int conv);
/* WebAssembly's __externref_t */
CC_PRIVATE cc::AstQualifiedType type_externref(cc::Context *c);
CC_PRIVATE bool type_is_externref(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType
type_vector(cc::Context *c, cc::AstQualifiedType elem, uint32_t size);
CC_PRIVATE cc::AstQualifiedType
type_aligned(cc::Context *c, cc::AstQualifiedType t, uint32_t align);
CC_PRIVATE cc::AstQualifiedType type_atomic_of(cc::Context *c,
                                               cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType
type_atomic(cc::Context *c, cc::AstQualifiedType t, uint32_t loc);
static inline cc::AstQualifiedType type_unatomic(cc::Context *c,
                                                 cc::AstQualifiedType t);
CC_PRIVATE uint64_t type_size(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE uint64_t pointer_element_size(cc::Context *c,
                                         cc::AstQualifiedType ptr);
CC_PRIVATE uint32_t type_alignment(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool type_complete(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE int type_rank(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType type_basic(int k);
CC_PRIVATE cc::AstQualifiedType type_unsigned(cc::Context *c,
                                              cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType type_vector_mask(cc::Context *c,
                                                 cc::AstQualifiedType v);
CC_PRIVATE cc::AstQualifiedType type_promote(cc::Context *c,
                                             cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType
type_arithmetic_conversion(cc::Context *c, cc::AstQualifiedType a,
                           cc::AstQualifiedType b);
CC_PRIVATE bool type_is_compatible(cc::Context *c, cc::AstQualifiedType a,
                                   cc::AstQualifiedType b);
CC_PRIVATE cc::AstQualifiedType
type_composite(cc::Context *c, cc::AstQualifiedType a, cc::AstQualifiedType b);
/* record-layout.c */
CC_PRIVATE void layout_record(cc::Context *c, cc::Tag *r, const uint32_t *fa,
                              const uint8_t *fp);
/* token.c */
extern uint8_t keyword_class[cc::KwEnd];
/* identifier id -> the keyword it is in this TU (0: none): C23 spellings map to the
 * GNU ones (bool -> _Bool...), so only -std=c23/gnu23 TUs see them (cc_translation_unit_run sets it) */
extern thread_local const uint16_t *keyword_map;
extern uint16_t keyword_map_gnu[cc::KwEnd], keyword_map_c23[cc::KwEnd],
    keyword_map_iso[cc::KwEnd], keyword_map_gnu89[cc::KwEnd],
    keyword_map_c89[cc::KwEnd];
CC_PRIVATE void keyword_table_init();
static inline int token_keyword(const pp::Ptok *t);
CC_PRIVATE VNOINLINE void token_fetch_directive(cc::Context *c, pp::Ptok *t);
CC_PRIVATE VNOINLINE void token_fetch_lazy(cc::Context *c, pp::Ptok *t);
static inline VALWAYS_INLINE void token_fetch(cc::Context *c, pp::Ptok *t);
static inline pp::Ptok *tok(cc::Context *c);
static inline bool token_is_nullability(const cc::Context *c,
                                        const pp::Ptok *t);
CC_PRIVATE pp::Ptok *token_peek(cc::Context *c, int k);
CC_PRIVATE VNOINLINE void token_next_shift(cc::Context *c);
static inline VALWAYS_INLINE void next(cc::Context *c);
static inline bool token_is(cc::Context *c, int kind);
static inline bool token_is_keyword(cc::Context *c, int kw);
static inline VALWAYS_INLINE bool token_accept(cc::Context *c, int kind);
CC_PRIVATE const char *token_spelling(const pp::Ptok *t, char *buf, size_t cap);
CC_PRIVATE VNOINLINE VCOLD VNORETURN void token_expect_fail(cc::Context *c,
                                                            const char *what);
CC_PRIVATE VNOINLINE VCOLD VNORETURN void
token_expect_left_paren_fail(cc::Context *c, const char *kw);
CC_PRIVATE VNOINLINE VCOLD VNORETURN void
token_expect_here_fail(cc::Context *c, const char *what);
/* diag.c: parser recovery.  A recovery point in a block, a struct body or at file
   scope: a parse error (fatal, a failed expect) reports, jumps back to the innermost
   one, which restores the parser's state and skips to the end of the statement or
   declaration (GCC's c_parser_skip_to_end_of_block_or_statement); parsing goes on.
   One _setjmp per block, none per statement.  CC_RECOVERY_ARM is true after a jump. */
struct RecoveryPoint {
    jmp_buf jb;
    cc::RecoveryPoint *prev;
    uint32_t depth, ndops, ncase, case_base, dead, fn, constexpr_init;
    int in_loop, in_switch, in_stmtexpr, unevaluated, in_struct, ibr, in_tyname,
        in_extension;
    uint32_t *switch_cases;
    cc::AstQualifiedType switch_ty;
    bool sw_default, has_pend, for_head;
    uint32_t
        again; /* the token of the last recovery: an error there again skips it */
    uint8_t fp_state;
    cc::OpenTag *open_tags;
};
CC_PRIVATE void recovery_save(cc::Context *c, cc::RecoveryPoint *r);
CC_PRIVATE void recovery_skip_statement(cc::Context *c, bool top);
CC_PRIVATE void recovery_skip_semicolon(cc::Context *c);
CC_PRIVATE VNORETURN void recovery_jump(cc::Context *c);
CC_PRIVATE VNOINLINE VCOLD void
recovery_expect_match_fail(cc::Context *c, int kind, uint32_t open);
CC_PRIVATE void recovery_skip_close(cc::Context *c, int kind);
static inline VALWAYS_INLINE void token_expect_match(cc::Context *c, int k,
                                                     uint32_t open);
enum { CcRecoveryBlock, CcRecoveryTopLevel, CcRecoveryForHead };
CC_PRIVATE void recovery_restore(cc::Context *c, cc::RecoveryPoint *r,
                                 int mode);
#define CC_RECOVERY_ARM(c, r) (cc::recovery_save(c, r), VSETJMP((r)->jb))
#define CC_RECOVERY_POP(c, r) ((c)->rec = (r)->prev)
static inline VALWAYS_INLINE void token_expect(cc::Context *c, int kind,
                                               const char *what);
CC_PRIVATE bool token_expect_semicolon(cc::Context *c, const char *after);
CC_PRIVATE bool token_is_not_expression_start(cc::Context *c,
                                              const pp::Ptok *t);
CC_PRIVATE bool declaration_comma_typo(cc::Context *c);
CC_PRIVATE void pragma_parse(cc::Context *c, const pp::Ptok *t);
/* scope.c, node.c, typo-correction.c, unused-declaration.c */
CC_PRIVATE uint32_t *scope_slot(cc::Context *c, uint32_t **dir, uint32_t id);
static inline uint32_t scope_get(uint32_t **dir, uint32_t id);
CC_PRIVATE void scope_open(cc::Context *c);
CC_PRIVATE void scope_close(cc::Context *c);
CC_PRIVATE void scope_close_prototype(cc::Context *c);
CC_PRIVATE void scope_prototype_bindings_save(cc::Context *c, uint32_t s);
CC_PRIVATE void unused_statics_report(cc::Context *c);
CC_PRIVATE void unused_typedefs_report(cc::Context *c);
CC_PRIVATE void
lint_naming_report(cc::Context *c); /* naming-lint.c: v++ --lint */
CC_PRIVATE uint32_t symbol_new(cc::Context *c, int kind, uint32_t name,
                               cc::AstQualifiedType ty, uint32_t loc);
CC_PRIVATE void symbol_bind(cc::Context *c, uint32_t s);
CC_PRIVATE uint32_t symbol_lookup(cc::Context *c, uint32_t id);
CC_PRIVATE uint32_t tag_lookup(cc::Context *c, uint32_t id);
static inline bool symbol_is_typedef_identifier(cc::Context *c, uint32_t id);
enum {
    CcTypoKeywordsType = 1,
    CcTypoKeywordsStatement = 2
}; /* keywords offered as typo corrections */
CC_PRIVATE uint32_t undeclared_report(cc::Context *c, const char *msg,
                                      uint32_t id, uint32_t loc, bool types,
                                      int kws, uint32_t *kw);
CC_PRIVATE uint32_t typo_keyword_find(cc::Context *c, uint32_t id, int kws);
CC_PRIVATE bool token_is_typedef_name(cc::Context *c, const pp::Ptok *t);
CC_PRIVATE uint32_t node_new(cc::Context *c, int op, cc::AstQualifiedType ty,
                             uint32_t loc);
static inline void node_span_set(cc::Context *c, uint32_t n, uint32_t b);
CC_PRIVATE diag::Span node_range(cc::Context *c, uint32_t n);
/* musttail.cpp */
CC_PRIVATE void musttail_attribute_note(cc::Context *c, const Attrs *a);
CC_PRIVATE void musttail_return_check(cc::Context *c, uint32_t e, uint32_t loc,
                                      uint32_t attribute_loc);
CC_PRIVATE diag::Span node_range_bare(cc::Context *c,
                                      uint32_t n); /* without the parentheses */
CC_PRIVATE void report_forward_note(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE uint32_t node_new_operands(cc::Context *c, int op,
                                      cc::AstQualifiedType ty, uint32_t loc,
                                      uint32_t a, uint32_t b);
CC_PRIVATE void id_list_init(cc::Context *c, cc::IdList *v);
CC_PRIVATE void id_list_append(cc::IdList *v, uint32_t x);
CC_PRIVATE uint32_t id_list_freeze(cc::Context *c, const cc::IdList *v);
CC_PRIVATE uint32_t node_integer_new(cc::Context *c, I128 v,
                                     cc::AstQualifiedType ty, uint32_t loc);
CC_PRIVATE uint32_t node_error_new(cc::Context *c, uint32_t loc);
/* rustc's delay_bug: code that goes quiet because an error was
   reported (an error node, an invalid declaration) says so; a TU that ends
   with no error reports "internal error" instead of compiling wrongly */
CC_PRIVATE VNOINLINE VCOLD void report_delayed_bug(cc::Context *c, uint32_t loc,
                                                   const char *what);
CC_PRIVATE void report_delayed_bug_check(cc::Context *c);
CC_PRIVATE uint32_t node_float_new(cc::Context *c, double v,
                                   cc::AstQualifiedType ty, uint32_t loc);
CC_PRIVATE uint32_t node_float128_new(cc::Context *c, U128 q,
                                      cc::AstQualifiedType ty, uint32_t loc);
CC_PRIVATE void unused_variables_report(cc::Context *c, uint32_t m);
/* literal.c */
CC_PRIVATE uint32_t literal_number_parse(cc::Context *c, const pp::Ptok *t);
CC_PRIVATE bool token_kind_is_string(int k);
CC_PRIVATE uint32_t literal_string_parse(cc::Context *c);
CC_PRIVATE uint32_t literal_string_build(
    cc::Context *c, common::VspanRange<const pp::Ptok> tokens, uint32_t loc);
CC_PRIVATE uint32_t literal_character_build(cc::Context *c);
CC_PRIVATE I128 literal_character_value(cc::Context *c, const pp::Ptok *t,
                                        cc::AstQualifiedType *ty);
/* constant-eval.c, object-representation.c */
CC_PRIVATE I128 constant_truncate(cc::Context *c, I128 v,
                                  cc::AstQualifiedType t);
CC_PRIVATE bool report_runtime_is_quiet(const cc::Context *c);
CC_PRIVATE void format_i128(char *b, size_t n, I128 v);
CC_PRIVATE const cc::Field *node_member_field(cc::Context *c,
                                              const cc::Node *x);
CC_PRIVATE int count_leading_zeros_128(U128 x, unsigned bits);
CC_PRIVATE bool constant_eval(cc::Context *c, uint32_t n, cc::Value *v);
CC_PRIVATE uint32_t bit_cast_build(cc::Context *c, uint32_t loc);
CC_PRIVATE bool bit_cast_value(cc::Context *c, uint32_t n, cc::Value *v);
CC_PRIVATE bool bit_cast_is_constant(cc::Context *c, uint32_t n);
CC_PRIVATE bool bit_cast_vector_is_constant(cc::Context *c, uint32_t n);
CC_PRIVATE bool expression_is_null_pointer_constant(cc::Context *c, uint32_t n);
CC_PRIVATE bool constant_integer(cc::Context *c, uint32_t n, I128 *out);
/* conversion.c, conversion-warnings.c, array-bounds.c */
CC_PRIVATE uint32_t cast_insert(cc::Context *c, uint32_t n,
                                cc::AstQualifiedType to, int kind);
CC_PRIVATE VNOINLINE uint32_t conversion_decay_slow(cc::Context *c, uint32_t n,
                                                    cc::AstQualifiedType t,
                                                    int k);
static inline uint32_t conversion_decay(cc::Context *c, uint32_t n);
CC_PRIVATE const cc::Field *node_bitfield(cc::Context *c, uint32_t n);
CC_PRIVATE void conversion_bitfield_constant_check(cc::Context *c,
                                                   const cc::Field *f,
                                                   uint32_t v, uint32_t op);
CC_PRIVATE bool constexpr_initializer_is_ok(cc::Context *c, uint32_t n);
CC_PRIVATE void constexpr_conversion_check(cc::Context *c, uint32_t n,
                                           cc::AstQualifiedType to);
CC_PRIVATE bool constexpr_type_is_valid(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE bool initializer_static_is_ok(cc::Context *c,
                                         cc::AstQualifiedType ty, uint32_t init,
                                         uint32_t *bad);
CC_PRIVATE void deprecated_use_report(cc::Context *c, uint32_t loc,
                                      uint32_t name, const Attrs *a,
                                      uint32_t dloc);
CC_PRIVATE void tag_deprecate(cc::Context *c, uint32_t ti, const Attrs *a);
CC_PRIVATE uint32_t attribute_new(cc::Context *c, const Attrs *a);
CC_PRIVATE void unused_result_check(cc::Context *c, uint32_t e, bool last);
CC_PRIVATE uint32_t expression_location(cc::Context *c, uint32_t n);
CC_PRIVATE cc::AstQualifiedType node_promoted_type(cc::Context *c, uint32_t n);
CC_PRIVATE int conversion_cast_kind(cc::Context *c, cc::AstQualifiedType from,
                                    cc::AstQualifiedType to, uint32_t n);
CC_PRIVATE bool conversion_is_union_target(cc::Context *c,
                                           cc::AstQualifiedType u, uint32_t n);
CC_PRIVATE bool expression_has_side_effects(cc::Context *c, uint32_t n);
CC_PRIVATE uint32_t conversion_apply_as(cc::Context *c, uint32_t n,
                                        cc::AstQualifiedType to, int what,
                                        uint32_t loc);
CC_PRIVATE VNOINLINE uint32_t conversion_apply_slow(cc::Context *c, uint32_t n,
                                                    cc::AstQualifiedType to);
CC_PRIVATE void array_bounds_warn(cc::Context *c, uint32_t n, bool addr);
static inline uint32_t conversion_apply(cc::Context *c, uint32_t n,
                                        cc::AstQualifiedType to);
CC_PRIVATE uint32_t node_rvalue(cc::Context *c, uint32_t n);
CC_PRIVATE void node_require_scalar(cc::Context *c, uint32_t n,
                                    const char *what);
CC_PRIVATE bool node_require_lvalue(cc::Context *c, uint32_t n, uint32_t loc);
CC_PRIVATE uint32_t node_binary_new(cc::Context *c, int op,
                                    cc::AstQualifiedType ty, uint32_t a,
                                    uint32_t b, uint32_t loc);
CC_PRIVATE void conversion_invalid_report(cc::Context *c, uint32_t n,
                                          cc::AstQualifiedType to);
CC_PRIVATE uint32_t conversion_check(cc::Context *c, uint32_t n,
                                     cc::AstQualifiedType to);
CC_PRIVATE void conversion_constant_check(cc::Context *c, uint32_t n,
                                          cc::AstQualifiedType to);
CC_PRIVATE const char *type_array_name(cc::Context *c, cc::AstQualifiedType t);
/* complex.c, lowering.c */
CC_PRIVATE cc::AstQualifiedType complex_element_type(cc::Context *c,
                                                     cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType type_complex(cc::Context *c,
                                             cc::AstQualifiedType et);
CC_PRIVATE uint32_t complex_node_new(cc::Context *c, cc::AstQualifiedType t,
                                     uint32_t re, uint32_t im, uint32_t loc);
CC_PRIVATE uint32_t lowering_zero(cc::Context *c, cc::AstQualifiedType t,
                                  uint32_t loc);
CC_PRIVATE uint32_t lowering_once(cc::Context *c, uint32_t n, uint32_t *pre);
CC_PRIVATE uint32_t lowering_save(cc::Context *c, uint32_t n, uint32_t *pre);
CC_PRIVATE uint32_t lowering_sequence(cc::Context *c, uint32_t pre, uint32_t n);
CC_PRIVATE uint32_t complex_part(cc::Context *c, uint32_t n, int k);
CC_PRIVATE uint32_t complex_convert(cc::Context *c, uint32_t n,
                                    cc::AstQualifiedType t);
CC_PRIVATE uint32_t complex_to_bool(cc::Context *c, uint32_t n);
CC_PRIVATE uint32_t condition_scalar(cc::Context *c, uint32_t n,
                                     const char *what);
CC_PRIVATE uint32_t neg(cc::Context *c, uint32_t n);
CC_PRIVATE void operands_invalid_report(cc::Context *c, int op, uint32_t l,
                                        uint32_t r, uint32_t loc);
CC_PRIVATE const char *punctuator_spelling(int k);
CC_PRIVATE uint32_t complex_binary(cc::Context *c, int op, uint32_t l,
                                   uint32_t r, uint32_t loc,
                                   bool in_place = false);
CC_PRIVATE uint32_t atomic_wide_lock_free_runtime_build(cc::Context *c,
                                                        cc::IdList *args,
                                                        uint32_t loc);
CC_PRIVATE bool atomic_wide_type_is_wide(cc::Context *c,
                                         cc::AstQualifiedType t);
CC_PRIVATE uint32_t atomic_wide_load_build(cc::Context *c, uint32_t n);
CC_PRIVATE uint32_t atomic_wide_assignment_build(cc::Context *c, uint32_t lhs,
                                                 uint32_t rhs, int op,
                                                 bool post, uint32_t loc);
CC_PRIVATE uint32_t atomic_wide_builtin_build(cc::Context *c, int id,
                                              cc::AstQualifiedType t,
                                              const cc::IdList *input,
                                              uint32_t loc);
CC_PRIVATE uint32_t complex_increment(cc::Context *c, uint32_t n, int op,
                                      uint32_t loc);
CC_PRIVATE uint32_t complex_unary(cc::Context *c, int op, uint32_t n,
                                  uint32_t loc);
CC_PRIVATE bool lowering_is_pure(cc::Context *c, uint32_t n, int d);
/* expression.c */
CC_PRIVATE uint32_t binary_build(cc::Context *c, int op, uint32_t l, uint32_t r,
                                 uint32_t loc);
CC_PRIVATE uint32_t assignment_build(cc::Context *c, int op, uint32_t l,
                                     uint32_t r, uint32_t loc);
CC_PRIVATE uint32_t conditional_build(cc::Context *c, uint32_t cond, uint32_t a,
                                      uint32_t b, uint32_t loc);
CC_PRIVATE int member_find(cc::Context *c, uint32_t ti, uint32_t name,
                           uint32_t *path, int depth);
CC_PRIVATE uint32_t member(cc::Context *c, uint32_t base, uint32_t name,
                           uint32_t loc);
CC_PRIVATE uint32_t dereference_build(cc::Context *c, uint32_t p, uint32_t loc);
CC_PRIVATE uint32_t address_of_build(cc::Context *c, uint32_t n, uint32_t loc);
/* builtin.c */
CC_PRIVATE void builtin_table_init();
CC_PRIVATE const cc::Builtin *builtin_lookup(uint32_t id);
CC_PRIVATE bool builtin_stub_known(cc::Context *c, uint32_t id);
CC_PRIVATE bool builtin_fold(cc::Context *c, const cc::Node *x, cc::Value *v);
CC_PRIVATE bool builtin_is_pure(unsigned id);
CC_PRIVATE uint32_t builtin_arguments_parse(cc::Context *c, cc::IdList *args);
/* builtin-body.cpp: builtins written as C over other builtins */
struct BodyBinding;
CC_PRIVATE const struct cc::BodyBinding *
builtin_body_find(const cc::Context *c, const cc::Builtin *b);
CC_PRIVATE uint32_t builtin_abs_build(cc::Context *c, const char *name,
                                      size_t length, uint32_t arg,
                                      uint32_t loc);
/* a call of the library function the builtin `name` names, with its
   arguments converted to the parameters' types */
CC_PRIVATE uint32_t library_call_build(cc::Context *c, const char *name,
                                       common::VspanRange<const uint32_t> args,
                                       uint32_t loc);
/* clang: with Microsoft's extensions _alloca is __builtin_alloca, declared
   (<malloc.h>) or not, -fno-builtin too */
CC_PRIVATE bool is_microsoft_alloca(const cc::Context *c, uint32_t id);
/* void *(size_t), or without a prototype */
CC_PRIVATE bool has_type_of_alloca(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE uint32_t library_forward_build(cc::Context *c, const char *name,
                                          size_t length,
                                          cc::AstQualifiedType result,
                                          const uint32_t *args, uint32_t n,
                                          uint32_t loc);
CC_PRIVATE uint32_t x86_pcmpstr_body_build(cc::Context *c, unsigned kind,
                                           unsigned imm, const uint32_t *args,
                                           cc::AstQualifiedType result,
                                           uint32_t loc);
CC_PRIVATE uint32_t lanes_body_build(cc::Context *c, const char *op,
                                     const uint32_t *args, uint32_t n,
                                     unsigned lanes, unsigned bytes,
                                     bool integer, cc::AstQualifiedType result,
                                     uint32_t loc);
CC_PRIVATE uint32_t arm_rsr_body_build(cc::Context *c, uint32_t arg,
                                       cc::AstQualifiedType result,
                                       uint32_t loc);
CC_PRIVATE uint32_t flt_rounds_body_build(cc::Context *c,
                                          cc::AstQualifiedType result,
                                          uint32_t loc);
CC_PRIVATE uint32_t thread_pointer_body_build(cc::Context *c,
                                              cc::AstQualifiedType result,
                                              uint32_t loc);
CC_PRIVATE uint32_t cycle_counter_body_build(cc::Context *c,
                                             cc::AstQualifiedType result,
                                             uint32_t loc);
CC_PRIVATE uint32_t builtin_isfpclass_build(cc::Context *c,
                                            const cc::Builtin *b,
                                            const uint32_t *argv, uint32_t loc);
CC_PRIVATE uint32_t builtin_library_call_build(cc::Context *c,
                                               const cc::Builtin *b,
                                               cc::AstQualifiedType ft,
                                               cc::AstQualifiedType rt,
                                               cc::IdList *args, uint32_t loc);
CC_PRIVATE int x86_header_body_params(const char *name, size_t length);
CC_PRIVATE uint32_t x86_header_call_build(cc::Context *c, const char *name,
                                          size_t length, const uint32_t *args,
                                          uint32_t n, uint32_t loc);
CC_PRIVATE uint32_t builtin_body_apply(cc::Context *c,
                                       const struct cc::BodyBinding *k,
                                       const cc::Builtin *b,
                                       const uint32_t *args, uint32_t n,
                                       uint32_t loc);
CC_PRIVATE unsigned builtin_body_arity(const struct cc::BodyBinding *k);
CC_PRIVATE uint32_t builtin_pointer_argument(cc::Context *c, uint32_t a,
                                             cc::AstQualifiedType pointee,
                                             uint32_t index, uint32_t loc);
CC_PRIVATE uint32_t fpclassify_build(cc::Context *c, const uint32_t *v,
                                     uint32_t loc);
CC_PRIVATE uint32_t builtin_node_new(cc::Context *c, int id,
                                     cc::AstQualifiedType ty, uint32_t loc,
                                     const cc::IdList *args);
CC_PRIVATE uint32_t builtin_vector_build(cc::Context *c, bool shuffle,
                                         uint32_t loc);
CC_PRIVATE uint32_t builtin_offsetof_build(cc::Context *c, uint32_t loc);
CC_PRIVATE uint32_t builtin_fast_math_build(cc::Context *c, const char *name,
                                            size_t len, cc::AstQualifiedType ft,
                                            const cc::IdList *args,
                                            uint32_t loc);
CC_PRIVATE uint32_t builtin_fp_sign_build(cc::Context *c, const char *name,
                                          size_t len, cc::AstQualifiedType ft,
                                          const cc::IdList *args, uint32_t loc);
CC_PRIVATE uint32_t builtin_narrow_math_build(cc::Context *c, const char *name,
                                              size_t len, uint32_t arg,
                                              uint32_t loc);
CC_PRIVATE uint32_t builtin_call_build(cc::Context *c, const cc::Builtin *b,
                                       uint32_t loc);
CC_PRIVATE uint32_t builtin_math_call_build(cc::Context *c,
                                            const cc::Builtin *b, uint32_t loc,
                                            bool *handled);
/* expression.c, call.c */
CC_PRIVATE uint32_t parenthesized_parse(cc::Context *c, uint32_t loc);
CC_PRIVATE uint32_t primary_postfix_parse(cc::Context *c, uint32_t begin);
CC_PRIVATE VNOINLINE uint32_t postfix_operators_parse(cc::Context *c,
                                                      uint32_t n);
static inline uint32_t postfix_parse(cc::Context *c, uint32_t n);
CC_PRIVATE VNOINLINE uint32_t overload_pick(cc::Context *c, uint32_t head,
                                            const cc::IdList *args,
                                            uint32_t loc);
CC_PRIVATE VNOINLINE uint32_t call(cc::Context *c, uint32_t fn, uint32_t loc);
/* expression-parse.c, expression-warnings.c */
CC_PRIVATE uint32_t vla_bounds_capture(cc::Context *c, cc::AstQualifiedType ty,
                                       uint32_t first, uint32_t value,
                                       uint32_t loc);
CC_PRIVATE uint32_t cast_expression_parse(cc::Context *c);
CC_PRIVATE uint32_t conditional_parse(cc::Context *c);
CC_PRIVATE uint32_t assignment_parse(cc::Context *c);
CC_PRIVATE uint32_t expr(cc::Context *c);
CC_PRIVATE bool constant_expression_parse(cc::Context *c, I128 *v,
                                          uint32_t *np);
CC_PRIVATE void expression_runtime_warn(cc::Context *c, int op, uint32_t l,
                                        uint32_t r, uint32_t loc);
CC_PRIVATE uint32_t node_without_implicit(cc::Context *c, uint32_t n);
CC_PRIVATE bool expression_is_same_reference(cc::Context *c, uint32_t a,
                                             uint32_t b, int depth);
CC_PRIVATE VCOLD VNOINLINE void expression_self_compare_warn(cc::Context *c,
                                                             int op, uint32_t l,
                                                             uint32_t r,
                                                             uint32_t loc);
CC_PRIVATE VCOLD VNOINLINE void
expression_null_compare_warn(cc::Context *c, int op, uint32_t x, uint32_t nul);
CC_PRIVATE VCOLD VNOINLINE void
expression_range_compare_warn(cc::Context *c, uint32_t n, int nk, uint32_t loc);
CC_PRIVATE void expression_logical_constant_check(cc::Context *c, int op,
                                                  uint32_t l, uint32_t r,
                                                  uint32_t loc);
CC_PRIVATE void expression_overflow_warn(cc::Context *c, int op, uint32_t n,
                                         uint32_t loc, uint32_t sub0,
                                         uint32_t sub1);
CC_PRIVATE void expression_self_assign_warn(cc::Context *c, uint32_t l,
                                            uint32_t r, uint32_t loc);
/* attr.c */
CC_PRIVATE void attribute_table_init();
CC_PRIVATE uint32_t token_skip_balanced(cc::Context *c);
CC_PRIVATE uint32_t attribute_string_parse(cc::Context *c, uint32_t attr);
CC_PRIVATE int attribute_mode_kind(cc::Context *c, uint32_t id, bool sgn);
static inline bool token_at_attribute(cc::Context *c);
static inline bool token_at_standard_attribute(cc::Context *c);
CC_PRIVATE VNOINLINE void attribute_list_parse_slow(cc::Context *c, Attrs *a);
static inline void attribute_list_parse(cc::Context *c, Attrs *a);
static inline bool attribute_is_empty(const Attrs *a);
/* the data model: LP64, but ILP32 for wasm32 (long and pointers 4 bytes) and
   LLP64 for Windows (long 4 bytes, pointers 8: size_t is unsigned long long) */
#define CC_ILP32(c) ((c)->o->target == pp::PpWasm32)
#define CC_LLP64(c) pp::target_is_windows((c)->o->target)
#define CC_LONG32(c) (CC_ILP32(c) || CC_LLP64(c)) /* long is 4 bytes */
#define CC_PTRSIZE(c) (CC_ILP32(c) ? 4u : 8u)
/* WebAssembly, either width */
#define CC_WASM(c) pp::target_is_wasm((c)->o->target)
/* the 64-bit integer type: long, or long long where long is 32 bits */
#define CC_I64(c, uns)                                                         \
    (CC_LONG32(c)                                                              \
         ? ((uns) ? cc::AstTypeUnsignedLongLong : cc::AstTypeLongLong)         \
         : ((uns) ? cc::AstTypeUnsignedLong : cc::AstTypeLong))
/* the integer type as wide as a pointer (intptr_t; size_t and ptrdiff_t are c->t_size, c->t_ptrdiff) */
#define CC_INTPTR(c, uns)                                                      \
    (CC_LLP64(c) ? ((uns) ? cc::AstTypeUnsignedLongLong : cc::AstTypeLongLong) \
                 : ((uns) ? cc::AstTypeUnsignedLong : cc::AstTypeLong))
/* the x86-64 CPU (x86-64 Linux or Windows x64): builtins, target attributes, x87 long double */
#define CC_X86_64(c) PP_IS_X86_64((c)->o->target)
/* Windows, either CPU: the OS and its ABI defaults (ms_abi, MS bit-fields, va_list char *) */
#define CC_WINDOWS(c) pp::target_is_windows((c)->o->target)
CC_PRIVATE void attribute_merge(Attrs *to, const Attrs *from);
/* flow.c: reach.c */
struct ReachState {
    cc::Context *c;
    uint8_t *lab; /* label reached, from first */
    uint32_t first, nlab;
    bool changed;
    bool brk, cont; /* the innermost loop/switch: reached by break/continue */
    bool sw_in;     /* the innermost switch: its condition reached */
    bool sw_const;  /* ... with a constant condition */
    I128 sw_val;
    bool sw_hit;         /* ... that some case matches */
    bool live_ret, fake; /* a reachable return; a reachable noreturn call */
};
CC_PRIVATE int reach_condition_constant(cc::ReachState *f, uint32_t n);
CC_PRIVATE bool reach_is_noreturn(cc::ReachState *f, uint32_t e);
CC_PRIVATE bool reach_case_matches(cc::ReachState *f, uint32_t n, I128 v);
CC_PRIVATE bool reach_has_default(cc::ReachState *f, uint32_t n);
CC_PRIVATE int reach_body_falls_off(cc::Context *c, uint32_t body,
                                    uint32_t first_label);
CC_PRIVATE void uninitialized_check(cc::Context *c, uint32_t body,
                                    uint32_t first_label);
/* fmt.c */
CC_PRIVATE uint32_t format_check_attribute(cc::Context *c, uint32_t fs);
CC_PRIVATE uint32_t typedef_sugar_expression(cc::Context *c, uint32_t n);
CC_PRIVATE void format_check(cc::Context *c, uint32_t fs, const uint32_t *args,
                             const cc::AstQualifiedType *aty,
                             const uint32_t *atd, uint32_t nargs);
CC_PRIVATE void typo_c23_word_help(cc::Context *c, diag::Record *d,
                                   uint32_t id);
CC_PRIVATE uint32_t asm_label_parse(cc::Context *c, Attrs *a);
CC_PRIVATE bool asm_register_name_is_known(cc::Context *c, const char *s);
CC_PRIVATE uint32_t asm_register_word(cc::Context *c, uint32_t word);
CC_PRIVATE void x86_target_attribute_parse(cc::Context *c, Attrs *a,
                                           uint32_t str, uint32_t loc);
/* declspec.c */
CC_PRIVATE void declaration_specifiers_unknown_type_report(
    cc::Context *c, cc::DeclarationSpecifiers *ds, bool allow_sc);
CC_PRIVATE bool token_is_type_start(cc::Context *c, const pp::Ptok *t);
CC_PRIVATE bool token_is_declaration_start(cc::Context *c, const pp::Ptok *t);
CC_PRIVATE uint32_t tag_new(cc::Context *c, int kind, uint32_t name,
                            uint32_t loc);
CC_PRIVATE void static_assert_parse(cc::Context *c);
CC_PRIVATE bool declaration_specifiers_parse(cc::Context *c,
                                             cc::DeclarationSpecifiers *ds,
                                             bool allow_sc);
/* declarator.c */
CC_PRIVATE void declarator_parse(cc::Context *c, cc::Declarator *d,
                                 bool abstract_ok, uint32_t *first,
                                 uint32_t *nops);
CC_PRIVATE cc::AstQualifiedType
declarator_vector_attribute_apply(cc::Context *c, cc::AstQualifiedType t,
                                  uint32_t size, uint32_t loc);
CC_PRIVATE cc::AstQualifiedType declarator_apply(cc::Context *c,
                                                 cc::AstQualifiedType t,
                                                 uint32_t first, uint32_t nops);
CC_PRIVATE cc::AstQualifiedType type_name_parse(cc::Context *c);
/* record-parse.c */
extern thread_local cc::RecordScratch record_scratch_thread;
CC_PRIVATE VNOINLINE void record_body_parse(cc::Context *c, uint32_t ti);
CC_PRIVATE void enum_body_parse(cc::Context *c, uint32_t ti, Attrs *after,
                                uint32_t loc);
/* init.c */
CC_PRIVATE uint32_t initializer_parse(cc::Context *c, cc::AstQualifiedType *ty,
                                      bool st);
/* decl.c */
CC_PRIVATE void attribute_apply_symbol(cc::Context *c, cc::Sym *s,
                                       const Attrs *a);
CC_PRIVATE uint32_t library_builtin_declare(cc::Context *c, uint32_t id,
                                            uint32_t loc);
CC_PRIVATE bool library_builtin_is_known(const char *n);
CC_PRIVATE const char *library_builtin_signature(const char *n);
CC_PRIVATE const char *library_builtin_symbol(const char *n, size_t length);
/* mangle.c */
CC_PRIVATE void mangle_overload_name_set(cc::Context *c, uint32_t s);
/* decl.c */
CC_PRIVATE uint32_t symbol_file_scope_find(cc::Context *c, uint32_t name);
CC_PRIVATE void pragma_weak_parse(cc::Context *c, const char *s, const char *e,
                                  const char *base, uint32_t loc, bool renames);
CC_PRIVATE void pragma_weak_declared(cc::Context *c, uint32_t s);
CC_PRIVATE const char *conversion_char_signedness(cc::Context *c,
                                                  cc::AstQualifiedType t);
CC_PRIVATE int token_semicolon_approximate(cc::Context *c);
CC_PRIVATE void pragma_weak_finish(cc::Context *c);
CC_PRIVATE uint32_t implicit_function_declare(cc::Context *c, uint32_t id,
                                              uint32_t loc);
CC_PRIVATE uint32_t library_function_declare(cc::Context *c, uint32_t id,
                                             uint32_t loc);
CC_PRIVATE const char *library_header(cc::Context *c, uint32_t id);
CC_PRIVATE void library_include_fixit(cc::Context *c, diag::Record *d,
                                      uint32_t loc, const char *hdr);
CC_PRIVATE cc::AstQualifiedType library_implicit_type(cc::Context *c,
                                                      uint32_t id);
CC_PRIVATE uint32_t library_implicit_declare(cc::Context *c, uint32_t id,
                                             uint32_t loc,
                                             cc::AstQualifiedType t);
CC_PRIVATE cc::AstQualifiedType
builtin_signature_function_type(cc::Context *c, const char *sig);
CC_PRIVATE uint32_t builtin_strncmp_zero_fold(cc::Context *c,
                                              const cc::IdList *args,
                                              uint32_t loc);
CC_PRIVATE void declaration_parse(cc::Context *c, cc::IdList *out, bool file);
CC_PRIVATE uint32_t declaration_bind(cc::Context *c,
                                     const cc::DeclarationSpecifiers *ds,
                                     cc::Declarator *d, cc::AstQualifiedType t,
                                     bool file);
/* stmt.c */
CC_PRIVATE uint32_t label_reference(cc::Context *c, uint32_t name,
                                    uint32_t loc);
CC_PRIVATE bool library_builtin_is_disabled(const cc::Options *o,
                                            const char *name, size_t len);
CC_PRIVATE uint32_t statement_new(cc::Context *c, int op, uint32_t loc,
                                  uint32_t a, uint32_t b, uint32_t cc_);
CC_PRIVATE uint32_t asm_statement_parse(cc::Context *c, bool toplevel);
CC_PRIVATE bool token_at_asm(cc::Context *c);
CC_PRIVATE uint32_t compound_statement_parse(cc::Context *c,
                                             cc::AstQualifiedType *last);
CC_PRIVATE uint32_t statement_parse(cc::Context *c);
CC_PRIVATE void return_stack_address_check(cc::Context *c, uint32_t e,
                                           bool addr);
/* lazy.c */
CC_PRIVATE bool lazy_body_eligible(cc::Context *c, uint32_t s,
                                   const cc::Declarator *d);
CC_PRIVATE void lazy_body_token_append(cc::Context *c, const pp::Ptok *t);
CC_PRIVATE void lazy_body_capture(cc::Context *c, uint32_t s,
                                  const cc::Declarator *d);
CC_PRIVATE void
lazy_body_replayed(common::VspanRange<const cc::LazyFunction> lazy_function);
CC_PRIVATE void lazy_body_closure(cc::Context *c);
/* func.c */
CC_PRIVATE void function_definition_parse(cc::Context *c, uint32_t s,
                                          const cc::Declarator *d);
CC_PRIVATE void translation_unit_parse(cc::Context *c);
CC_PRIVATE uint32_t instrument_functions(cc::Context *c, uint32_t fn,
                                         uint32_t body);
CC_PRIVATE void function_object_size_locals(cc::Context *c, uint32_t sym0,
                                            uint32_t node0);
CC_PRIVATE void function_body_fold(cc::Context *c, uint32_t sym0,
                                   uint32_t node0);
CC_PRIVATE void return_type_check(cc::Context *c, uint32_t s, uint32_t body,
                                  uint32_t rbrace, uint32_t lab0, int k);
CC_PRIVATE bool switch_is_enum_covered(cc::Context *c, const cc::Node *sw);
/* type-name.c, layout-check.c */
CC_PRIVATE const char *tyname(cc::Context *c, cc::AstQualifiedType t);
CC_PRIVATE void layout_check(cc::Context *c);
CC_PRIVATE const char *type_integer_name(int k);
} // namespace cc
namespace common
{
struct Buffer;
} // namespace common
namespace cc
{
CC_PRIVATE void type_spell(cc::Context *c, cc::AstQualifiedType t,
                           const char *inner, common::Buffer *out, bool *ok);

static inline bool type_kind_is_integer(int k)
{
    return (k >= cc::AstTypeBool && k <= cc::AstTypeUint128) ||
           k == cc::AstTypeBitint || k == cc::AstTypeUnsignedBitint;
}
static inline bool type_kind_is_float(int k)
{
    return k >= cc::AstTypeBfloat16 && k <= cc::AstTypeFloat128;
}
/* long double as binary128 (aarch64 Linux; Apple's is double) or x87 extended (x86-64), in
   binary128's layout (include/common/softfloat.h) */
static inline bool type_is_float128(cc::Context *c, cc::AstQualifiedType t)
{
    return (AST_TYPE_KIND(c, t) == cc::AstTypeLongDouble &&
            c->types.ty[AST_QUALIFIED_TYPE_INDEX(t)].size == 16) ||
           AST_TYPE_KIND(c, t) == cc::AstTypeFloat128;
}
/* Fraction bits for long double: binary64 on Darwin and MSVC, x87 on
   x86-64 MinGW and Linux, binary128 on arm64 Linux. */
static inline int float_precision_bits(cc::Context *c, cc::AstQualifiedType t)
{
    if (AST_TYPE_KIND(c, t) == cc::AstTypeLongDouble &&
        c->types.ty[AST_QUALIFIED_TYPE_INDEX(t)].size == 8)
        return 52;
    return CC_X86_64(c) && AST_TYPE_KIND(c, t) == cc::AstTypeLongDouble
               ? VSOFTFLOAT_X87_80
               : 112;
}
/* the binary128 bits of a 16-byte long double constant: the two pool slots after its double */
static inline void float_pool_append_float128(cc::Context *c, U128 q)
{
    memcpy(&c->fpool[c->nfpool], &q, 16);
    c->nfpool += 2;
}
static inline U128 float_pool_float128(const cc::Context *c, uint32_t a)
{
    U128 q = 0;
    memcpy(&q, &c->fpool[a + 1], 16);
    return q;
}

static inline int token_keyword(const pp::Ptok *t)
{
    if (t->kind == lex::LexTokenIdentifier && t->id < cc::KwEnd) {
        return static_cast<int>(cc::keyword_map[t->id]);
    }
    return 0;
}

/* inline at every token consumer: a call to pp_token_next and a test; the rest out of line */
static inline VALWAYS_INLINE void token_fetch(cc::Context *c, pp::Ptok *t)
{
    if (c->lz_on) [[unlikely]]
        cc::token_fetch_lazy(c, t);
    else
        pp::token_next(c->p, t);
    if (t->kind == pp::PpTokenKindDirectiveLine) [[unlikely]]
        cc::token_fetch_directive(c, t);
}

static inline pp::Ptok *tok(cc::Context *c)
{
    return &c->tk[0];
}

/* clang's nullability qualifiers: no meaning for code generation */
static inline bool token_is_nullability(const cc::Context *c, const pp::Ptok *t)
{
    return t->kind == lex::LexTokenIdentifier &&
           (t->id == c->id_null[0] || t->id == c->id_null[1] ||
            t->id == c->id_null[2] || t->id == c->id_null[3]);
}

static_assert(offsetof(pp::Ptok, kind) == offsetof(pp::Ptok, loc) + 4 &&
                  offsetof(pp::Ptok, flags) == offsetof(pp::Ptok, loc) + 5 &&
                  offsetof(pp::Ptok, ctr) == offsetof(pp::Ptok, loc) + 6 &&
                  offsetof(pp::Ptok, loc) % 8 == 0,
              "next(): ptok's loc..ctr");
static_assert(offsetof(cc::Context, prevflags) ==
                  offsetof(cc::Context, prevloc) + 5,
              "next(): cc's prev*");

static inline VALWAYS_INLINE void next(cc::Context *c)
{
    memcpy(&c->prev8, &c->tk[0].loc, 8);
    if (c->ntk > 1) [[unlikely]]
        cc::token_next_shift(c);
    else
        cc::token_fetch(c, &c->tk[0]);
}

static inline bool token_is(cc::Context *c, int kind)
{
    return c->tk[0].kind == kind;
}
static inline bool token_is_keyword(cc::Context *c, int kw)
{
    return cc::token_keyword(&c->tk[0]) == kw;
}

static inline VALWAYS_INLINE bool token_accept(cc::Context *c, int kind)
{
    if (c->tk[0].kind != kind)
        return false;
    cc::next(c);
    return true;
}

static inline VALWAYS_INLINE void token_expect(cc::Context *c, int kind,
                                               const char *what)
{
    if (c->tk[0].kind != kind) [[unlikely]]
        cc::token_expect_fail(c, what);
    cc::next(c);
}

/* an opening '(' whose ')' is cc_token_expect_match'ed: its location */
static inline VALWAYS_INLINE uint32_t token_expect_left_paren(cc::Context *c)
{
    uint32_t l = c->tk[0].loc;

    cc::token_expect(c, lex::LexTokenLeftParen, "'('");
    return l;
}

/* a ')' clang diagnoses at the token, without the note (the builtins' closers) */
static inline VALWAYS_INLINE void token_expect_here(cc::Context *c, int kind,
                                                    const char *what)
{
    if (c->tk[0].kind != kind) [[unlikely]]
        cc::token_expect_here_fail(c, what);
    cc::next(c);
}

/* a closing ')' ']' '}' for the opening one at open (clang's "to match this" note) */
static inline VALWAYS_INLINE void token_expect_match(cc::Context *c, int k,
                                                     uint32_t open)
{
    if (c->tk[0].kind != k) [[unlikely]]
        cc::recovery_expect_match_fail(c, k, open);
    else
        cc::next(c);
}

/* the same after the expression e: when e is invalid, the skip is silent (clang) */
static inline VALWAYS_INLINE void token_expect_close(cc::Context *c, int k,
                                                     uint32_t open, uint32_t e)
{
    if (c->tk[0].kind == k) [[likely]]
        cc::next(c);
    else if (AST_NODE_IS_ERROR(e))
        cc::recovery_skip_close(c, k);
    else
        cc::recovery_expect_match_fail(c, k, open);
}

static inline uint32_t scope_get(uint32_t **dir, uint32_t id)
{
    uint32_t *pg = dir[id >> CC_DIRECTORY_BITS];

    if (pg) {
        return pg[id & (CC_DIRECTORY_PAGE - 1)];
    }
    return 0;
}

CC_PRIVATE bool ms_valist_typedef(cc::Context *c, uint32_t id);

/* an identifier (not a keyword) */
static inline bool symbol_is_typedef_identifier(cc::Context *c, uint32_t id)
{
    uint32_t s = cc::symbol_lookup(c, id);

    if (s) {
        return c->syms[s].kind == cc::AstSymbolTypedef;
    }
    return (port::intern_ents[id].len == 20) && cc::ms_valist_typedef(c, id);
}

/* the source range of node n began at token loc b and ends at the previous token */
static inline void node_span_set(cc::Context *c, uint32_t n, uint32_t b)
{
    if (!n)
        return;
    diag::Span *span = &c->span[n];
    if (!span->e) {
        span->b = b;
        span->e = c->prevloc;
    }
}

/* the tracked variable s is assigned inside an if/loop/switch nested deeper than its declaration */
static inline bool uninitialized_is_assigned_deeper(cc::Context *c, uint32_t s)
{
    for (uint32_t i = 0; i < c->nuv; i++)
        if (c->uv[i] == s)
            return c->cnd > c->uvc[i];
    return false;
}

/* -Wuninitialized tracks it (clang's isTrackedVar: scalar or vector, not _Atomic) */
static inline bool uninitialized_is_tracked(cc::Context *c,
                                            cc::AstQualifiedType t)
{
    t = cc::canon(c, t);
    if (AST_TYPE(c, t)->flags & cc::AstTypeFlagAtomic)
        return false;
    /* (records: clang tracks them in C, not an empty one) */
    return cc::type_is_scalar(c, t) ||
           AST_TYPE_KIND(c, t) == cc::AstTypeVector ||
           (cc::type_is_record(c, t) && cc::type_complete(c, t) &&
            cc::type_size(c, t) > 0);
}

static inline uint32_t conversion_decay(cc::Context *c, uint32_t n)
{
    cc::AstQualifiedType t = AST_NODE(n)->ty;
    int k = AST_TYPE_KIND(c, t);

    if (AST_NODE(n)->op == cc::AstNodeIndex) [[unlikely]]
        cc::array_bounds_warn(c, n,
                              false); /* returns at once for anything else */

    if (k != cc::AstTypeArray && k != cc::AstTypeFunction &&
        !(AST_TYPE(c, t)->flags & cc::AstTypeFlagAtomic)) [[likely]]
        return n;
    return cc::conversion_decay_slow(c, n, t, k);
}

/* the value type of an _Atomic(AST_TYPE) (AST_TYPE, qualifiers kept); anything else unchanged */
static inline cc::AstQualifiedType type_unatomic(cc::Context *c,
                                                 cc::AstQualifiedType t)
{
    const cc::Ctype *x = AST_TYPE(c, t);

    if (x->flags & cc::AstTypeFlagAtomic) {
        return AST_QUALIFIED_TYPE(x->n, AST_QUALIFIED_TYPE_QUALIFIERS(t));
    }
    return t;
}

static inline uint32_t conversion_apply(cc::Context *c, uint32_t n,
                                        cc::AstQualifiedType to)
{
    if ((AST_NODE(n)->flags & cc::AstNodeFlagLvalue) &&
        (AST_TYPE(c, AST_NODE(n)->ty)->flags & cc::AstTypeFlagAtomic) &&
        cc::atomic_wide_type_is_wide(c, AST_NODE(n)->ty))
        n = cc::atomic_wide_load_build(c, n);
    to = AST_QUALIFIED_TYPE_UNQUALIFIED(to);
    if (AST_QUALIFIED_TYPE_INDEX(cc::canon(c, AST_NODE(n)->ty)) ==
            AST_QUALIFIED_TYPE_INDEX(cc::canon(c, to)) &&
        !cc::node_bitfield(c, n))
        return n;
    return cc::conversion_apply_slow(c, n, to);
}

static inline bool token_starts_postfix(uint8_t kind)
{
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto starts =
        common::indexed_table<uint8_t, 256>({{lex::LexTokenLeftSquare, 1},
                                             {lex::LexTokenLeftParen, 1},
                                             {lex::LexTokenPeriod, 1},
                                             {lex::LexTokenArrow, 1},
                                             {lex::LexTokenPlusPlus, 1},
                                             {lex::LexTokenMinusMinus, 1}});
    return starts[kind];
}

static inline uint32_t postfix_parse(cc::Context *c, uint32_t n)
{
    if (!cc::token_starts_postfix(cc::tok(c)->kind)) [[likely]]
        return n;
    return cc::postfix_operators_parse(c, n);
}

static inline bool token_at_attribute(cc::Context *c)
{
    int kw = cc::token_keyword(cc::tok(c));

    return kw == cc::KW___attribute__ || kw == cc::KW___attribute;
}

/* C23 "[[" starts an attribute specifier */
static inline bool token_at_standard_attribute(cc::Context *c)
{
    return cc::token_is(c, lex::LexTokenLeftSquare) &&
           cc::token_peek(c, 1)->kind == lex::LexTokenLeftSquare;
}

/* most declarators have none: keep the check inline */
static inline void attribute_list_parse(cc::Context *c, Attrs *a)
{
    if (cc::token_at_attribute(c) || cc::token_at_standard_attribute(c))
        cc::attribute_list_parse_slow(c, a);
}

/* no attribute at all (padding excluded) */
/* the u32 fields then the 0/1 flag bytes packed .. noinstr (attr.c asserts the layout) */
/* the typedef a declaration records (sym/field tdef, read by -Wformat): the declared type, or the
   one level below it (a function's result, an array's element, a pointer's target) when that is it */
static inline uint32_t typedef_sugar_declared(cc::Context *c, uint32_t td,
                                              cc::AstQualifiedType dsty,
                                              cc::AstQualifiedType t)
{
    int k = 0;

    if (!td || AST_QUALIFIED_TYPE_UNQUALIFIED(t) ==
                   AST_QUALIFIED_TYPE_UNQUALIFIED(dsty))
        return td;
    k = AST_TYPE_KIND(c, t);
    if ((k == cc::AstTypeFunction || k == cc::AstTypeArray ||
         k == cc::AstTypePointer) &&
        AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, t)->base) ==
            AST_QUALIFIED_TYPE_UNQUALIFIED(dsty))
        return td;
    return 0;
}

static inline bool attribute_is_empty(const Attrs *a)
{
    const auto *p = reinterpret_cast<const unsigned char *>(a);
    unsigned o = a->prio | a->tlsmodel | a->fmtarg | a->enable_if;

    for (size_t i = 0; i <= offsetof(Attrs, unavail); i++)
        o |= p[i];
    return !o;
}

} // namespace cc
#endif
