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
#include <string_view>
#include <time.h>
#include <type_traits>
#include <utility>

module cc:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "frontend/cplusplus/c/unit.h"
#include "common/asan.h"
#include "port/intern.h"
#include "common/vector.h"
#include "frontend/lex/keywords.h"
#include "port/jump.h"
#include "common/indexed-table.h"
#include "common/attributes.h"
#include "common/literal.h"
#include "port/stack-guard.h"
#include "port/job-regions.h"
#include "common/softfloat.h"
#include "common/span.h"
#include "common/keep-extremum.h"
#include "common/buffer.h"
#include "arch/wasm/features.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "common/hash.h"
#include "common/hash-table.h"
#include "port/sync.h"
#include "common/int128.h"
#include "common/format.h"
#include "common/bigint.h"
#include "frontend/builtin-fold.h"
#include "frontend/cplusplus/c/os-log.h"
#include "common/fail.h"
#include "common/startup.h"
#include "frontend/cplusplus/c/builtin-stubs.h"
#include "frontend/cplusplus/c/target-builtins.h"
#include "frontend/integer-builtins.h"
#include "frontend/stdc-builtins.h"
#include "frontend/wasm-builtins.h"
#include "frontend/x86-instructions.h"
#include "frontend/x86-stencil-names.h"
#include "common/nonzero-or.h"
#include "frontend/cplusplus/c/cpu-supports.h"
#include "frontend/cplusplus/c/constant-operations.h"
#include "port/memory.h"
#include "frontend/assembly-constraint.h"
#include "frontend/vector-layout.h"
#include "port/cpu.h"
#include "port/file.h"
#include "frontend/microsoft-long-double.h"
#include "frontend/itanium/writer.h"
#include "common/bytes.h"
#include "common/record-stream.h"

/*
 * The C front end's state of one translation unit, the parser's and the analysis's.
 * No other module includes it: they have cc::Unit (frontend/cplusplus/c/unit.h).
 */

/* ---------------- per-TU state ---------------- */

inline constexpr auto CC_DIRECTORY_BITS = 11;
inline constexpr uint32_t CC_DIRECTORY_PAGE = 1u << CC_DIRECTORY_BITS;
inline constexpr uint32_t CC_DIRECTORY_COUNT =
    (1u << VINTERN_ID_BITS) >> CC_DIRECTORY_BITS;

namespace cc
{

/*
 * Lazy function bodies: a static function defined in a header keeps its
 * body as tokens (lztok, spellings of non-identifiers in lzs) and is parsed
 * after the TU only if something names it (AST_SYMBOL_FLAG_REFERENCED), like clang's deferred
 * emission one step earlier.  Most of a kernel TU's tokens are such bodies.
 */
struct LazyToken {
    uint32_t loc;
    uint32_t
        v; /* LEX_TOKEN_IDENTIFIER: interned id; otherwise: offset of the spelling in lzs */
    uint32_t len;
    uint8_t kind, flags;
    uint16_t _pad;
};

struct LazyFunction {
    uint32_t sym;
    uint32_t tk, ntk; /* its tokens in lzt, '{' to '}' */
    uint32_t
        wm; /* nsym at the definition: later file-scope syms are not visible */
    uint32_t name, loc, psyms, npsyms, plb,
        ple; /* the declarator, for cc_function_definition_parse */
    uint8_t done;
    uint8_t hc; /* the tokens are z's, in a header cache entry (ntk 0) */
    pp::Lazy z;
    uint32_t
        pack; /* #pragma pack in force at the definition (bytes, 0: none): its local records */
    uint8_t fp_state; /* cc_context.fp_state at the definition */
};

/* a tag whose body is being parsed, on the parser's stack: C11 6.7.2.3p6, no nested body */
struct OpenTag {
    uint32_t tag;
    cc::OpenTag *outer;
};

struct Pweak {
    uint32_t key, alias, loc, sym;
    /* #pragma redefine_extname key alias, not weak */
    bool renames;
    /* #pragma weak after a use of the symbol key: weak if it is defined,
       which its uses alone are not */
    bool when_defined;
};

struct NodeParentheses {
    uint16_t l, r;
};

struct SwitchCase {
    I128 lo, hi;
    uint32_t loc;
};

/* what tells one direct call site from another */
struct PsabiCall {
    uint32_t caller, location, type, result;
    friend bool operator==(const PsabiCall &, const PsabiCall &) = default;
    uint64_t hashed() const
    {
        return common::pair_key(caller, location);
    }
};

/* the previous token's loc, kind, flags (PP_TOKEN_FLAG_FROM_MACRO: diagnostics), as ptok lays
   them out: next() copies the 8 bytes with one load and one store */
struct PreviousToken {
    uint32_t loc;
    uint8_t kind, flags;
    uint16_t ctr;
};

struct DeclarationCacheState;
struct DeclaratorOperation;
struct RecoveryPoint;
struct TypeName;
/* the parser's and the analysis's state; what code generation is given of it is
   its base (frontend/cplusplus/c/unit.h) */
struct Context : cc::Unit {
    struct TypeName *
        tyb; /* tyname/tyname_sugar: 8 buffers in rotation (allocated at the first) */
    unsigned tyk;
    struct RecoveryPoint *
        rec; /* the innermost parser recovery point (diag.c), NULL: errors end the TU */
    bool
        for_head; /* parsing a for (...;...;...) header: clang's form of "expected ';'" */
    int ibr; /* initializer '{'s open: after an error the skip closes them first */
    const char *
        dbug; /* the first delayed bug: an error was due, and must have come by the end */
    uint32_t dbug_loc;
    uint32_t
        ntypo; /* typo corrections tried (clang's -fspell-checking-limit) */
    uint32_t miss_loc; /* where the last "expected ')'" was: one per place */
    uint32_t decl_name, decl_loc,
        decl_depth; /* the last declarator's name, where, at which scope depth */

    /* tokens: tk[0] is the current one */
    pp::Ptok tk[4];
    int ntk;
    PreviousToken previous;
    uint32_t
        dead; /* inside if (0) ... (and the like): no runtime-behaviour warnings */
    uint8_t
        defer_rt; /* parsing a static initializer: -Wdivision-by-zero waits (clang's DiagRuntimeBehavior) */
    uint8_t ndefer;
    struct {
        uint32_t loc;
        diag::Span r;
        uint8_t rem;
    } defer[8];
    uint32_t unk_loc; /* the last unknown token given -Winvalid-pp-token */
    uint8_t
        se_direct; /* the next statement is one of a statement expression's body */
    uint8_t
        uv_any; /* -Wuninitialized: 1 the body declares a tracked variable without an initializer, 2 a self-reference, 4 a read before an assignment, 8 a goto or case after a tracked declaration */
    uint8_t nuv;
    uint16_t cnd;
    uint32_t in_proto;
    uint32_t
        param_prefer; /* the last parameter list's pass_object_size and enable_if count: its function's overload preference */
    uint32_t
        nconv; /* conversion errors (clang's DefaultError warnings): later checks still run */
    uint32_t
        constexpr_init; /* symbol being initialized as a C23 constant object, 0 otherwise */
    bool
        sie; /* cc_initializer_static_is_ok looks through AST_NODE_FLAG_ERROR (after such an error) */
    uint32_t tn_tdef; /* the last cc_type_name_parse's typedef (sym), 0: none */
    /* the direct calls among psabi_sites, and the list's first site they
       include (a restore of the list empties them) */
    common::unordered_set<cc::PsabiCall, common::hash<cc::PsabiCall>,
                          common::equal_to<cc::PsabiCall>,
                          cc::HeapTableAllocator>
        psabi_calls;
    const cc::PsabiSite *psabi_calls_seen;
    common::vector<uint32_t, cc::HeapTableAllocator> prototype_tags;
    /* tags declared in the outermost parameter list: a definition's body sees them */ /* parameter declarations being parsed: a new tag there is -Wvisibility */
    uint32_t uv_asg;
    /* the variable an '=' being parsed assigns */ /* if/loop/switch bodies being parsed */
    uint32_t uv[64];
    uint16_t uvc[64]; /* ... cnd at the declaration */ /* ... those variables */
    bool
        after_amp; /* the unary * being parsed is the operand of & (no -Wvoid-ptr-dereference) */
    uint8_t
        cv_what; /* context of the conversion being checked: CX_* (diagnostics) */
    uint32_t cv_loc, cv_fn, cv_arg, cv_callee;
    /* cv_callee: CC_CONVERSION_CONTEXT_ARGUMENT: the callee expression's first location */ /* CC_CONVERSION_CONTEXT_ARGUMENT: the callee's sym (0: unknown) and the argument */

    /* the types by content; a function type, whose key has its parameters, is
       in its own */
    cc::HeapIndex type_index, function_type_index;
    uint32_t *
        ptrc; /* qty -> type index of a pointer to it (a cache, checked on use) */
    uint32_t
        ptr_lo; /* ptrc entries below are not used (1; a recorded region: its first type) */

    uint32_t cplx
        [cc::AstTypeKindCount]; /* _Complex <kind>: its record type (0: not made yet) */
    diag::Span *
        span; /* per node: first and last token (start locations), 0: unknown */
    cc::NodeParentheses *
        paren; /* per node: its outermost parentheses, bytes before span.b / after span.e (0: none) */

    char *heap, *hp, *hend; /* bump allocator for everything else */
#if VCC_ASAN
    char *heap_poisoned; /* [hp, heap_poisoned) is poisoned (common/asan.h) */
#endif
    struct DeclaratorOperation
        *dops; /* declarator op stack (frontend/cplusplus/c/declarator.cpp) */
    uint32_t ndops, capdops;

    /* scopes: identifier id -> innermost binding (sym index) */
    uint32_t *odir[CC_DIRECTORY_COUNT], *tdir[CC_DIRECTORY_COUNT],
        *ldir[CC_DIRECTORY_COUNT];
    uint32_t *sstack; /* syms bound in open scopes */
    uint32_t nsstack;
    uint32_t smark[4096];
    uint32_t depth;

    /* the function being parsed */
    uint32_t fn;        /* sym */
    uint32_t fn_labels; /* first label of this function */
    uint32_t *
        switch_cases; /* AST_NODE_CASE/AST_NODE_DEFAULT nodes of the innermost switch */
    int in_loop, in_switch, in_stmtexpr;
    int in_body;     /* parsing a builtin's C body (builtin-body.cpp) */
    bool sw_default; /* the innermost switch has a default label */
    common::vector<cc::SwitchCase> cases; /* the open switches' case labels */
    uint32_t case_base;
    cc::AstQualifiedType switch_ty;
    int unevaluated; /* sizeof / typeof / alignof operand */
    int cexpr;
    uint32_t *utd,
        nutd; /* block-scope typedefs never named: -Wunused-local-typedef at the TU's end */
    uint32_t
        args_rp; /* cc_builtin_arguments_parse's ')' (where it was expected, if missing) */
    uint32_t fnconv; /* nconv when the function's body began */
    int fnerr; /* errors when the function's body began: none since, its unused-variable warnings */
    common::vector<diag::Record *>
        rtq; /* clang's DiagRuntimeBehavior in a function: emitted at the body's end */
    bool has_depr_tag;
    uint32_t nnparam; /* parameters declared nonnull so far */
    const char *next_k
        [16]; /* cc_extension_is_enabled's cache: flag (a literal), whether it is on (this TU's options) */
    bool next_v[16];
    uint32_t next_n;
    const char *
        dms; /* the next record's diagnosed token, spelled, if a macro may hold it (set just before) */
    diag::Fixit
        dfx; /* ... and a fix-it for it (s != NULL; machine-applicable), as dms */
    int8_t
        ext_off; /* 1: no extension warning is on (command line); -1: not known yet */
    const uint32_t *
        nenable; /* pp's "#pragma diagnostic warning|error" count (ext_off holds while 0) */
    int in_extension; /* in what an __extension__ is before: no extension warnings */
    int bcp; /* in __builtin_constant_p's argument: unevaluated, but its names are used */
    Attrs pend;            /* attributes before a block-scope declaration */
    uint32_t musttail_loc; /* musttail before the return statement to come */
    bool in_musttail;      /* its operand: calls are not turned into builtins */
    int in_struct;         /* parsing a struct/union body */
    int in_tyname; /* parsing a type name (clang's DSC_type_specifier) */
    int undecl_ty; /* cc_declaration_specifiers_unknown_type_report: say clang's "use of undeclared identifier" (cc_compound_statement_item_parse's "size_t n = 1;") */
    bool has_pend;
    uint32_t pack[64];   /* #pragma pack stack (bytes, 0: none) */
    uint64_t packid[64]; /* labels (token.c cc_pragma_pack_parse) */
    int npack;
    uint32_t visstk
        [16]; /* #pragma GCC visibility push: the visibilities (string + 1), innermost last */
    int nvis;
    /* #pragma clang attribute push: how many are open; the one whose target("...") the functions
       declared now have (the outermost that has one, as in clang; 0: none) and its features */
    int attribute_regions, target_region;
    X86Features target_region_features;
    bool ms_struct; /* #pragma ms_struct on/off/reset */
    /* #pragma STDC FP_CONTRACT and FENV_ACCESS (cc::AstBodyFlag*): in force here; in force
       anywhere in the function so far; at each statement of it so far; and what the function's
       body gets, of the block that ended last */
    uint8_t fp_state, fp_state_seen, fp_state_throughout, fp_state_block;
    struct cc::OpenTag *open_tags; /* the tags whose bodies are being parsed */
    /* #pragma weak and redefine_extname: waiting for key's declaration (alias: 0, or the weak alias of key) */
    common::vector<cc::Pweak>
        pweak; /* (the done aliases, sym set, stay for the end-of-TU check) */
    /* builtin types */
    uint32_t valist_tag;
    uint32_t id_func, id_function, id_pretty, id_main;
    uint32_t
        id_ms_va_start; /* MSVC's __va_start intrinsic, which vadefs.h also declares */
    uint32_t id_int128_t, id_uint128_t, id_valist;
    uint32_t
        id_null[4]; /* _Nonnull _Nullable _Null_unspecified _Nullable_result */
    uint32_t func_name_sym;
    uint32_t ndiag; /* diagnostics reported */
    struct cc::DeclarationCacheState
        *dc; /* declaration cache (declaration-cache.h), NULL: off */

    /* lazy bodies */
    cc::LazyToken *lzt;
    uint32_t nlzt;
    cc::LazyFunction *lzf;
    uint32_t nlzf;
    char *lzs;
    uint32_t nlzs;
    bool
        lz_on; /* tokens come from lzt[lzc, lze) or lzz (lz_hc), then LEX_TOKEN_EOF */
    bool lz_hc;
    uint32_t lzc, lze;
    pp::Lazy lzz;
    uint32_t
        lz_wm; /* parsing a lazy body: file-scope syms from here on are hidden (0: none) */

    /* VCC_DRCOV: delivered positions of file-scope declaration starts (UINT64_MAX: lookahead) */
    common::vector<uint64_t> drb;
    /* VCC_DR / VCC_DRREC: per-region declaration replay (frontend/cplusplus/c/replay.cpp) */
    struct Drrec *dr;
    uint8_t dr_on; /* a region is being recorded: the hooks log */
    /* ast-builder.cpp: the location its nodes get (0: none) */
    uint32_t builder_location;
};

/* the front end's state of a unit that its public functions are given */
inline cc::Context *context_of(cc::Unit *unit)
{
    return static_cast<cc::Context *>(unit);
}
inline const cc::Context *context_of(const cc::Unit *unit)
{
    return static_cast<const cc::Context *>(unit);
}
void replay_restored(cc::Context *c);

} // namespace cc

/*
 * declaration-cache.h: the declaration cache's interface: the parser's state after a TU's leading headers,
 * kept and restored (frontend/cplusplus/c/declaration-cache.cpp has the model).
 *
 * The front end calls declaration_cache_begin and declaration_cache_end once per TU (frontend/cplusplus/c/translation-unit.cpp) and
 * declaration_cache_boundary at each file-scope declaration boundary; a boundary where the preprocessor has
 * reported a new top-level region is the slow path (declaration_cache_boundary_slow), which may restore a
 * snapshot instead of parsing the region again.  The state is "stale" while a restore is pending,
 * and anything that needs the real state first calls declaration_cache_materialize (token.c, before a pragma
 * acts); declaration_cache_kill turns the cache off for the rest of the TU (after an error, or a pending weak
 * pragma), since later snapshots would be wrong.  Per-TU state is struct DeclarationCacheState (cc->dc); the
 * snapshots are shared by the TUs of the process.  declaration_cache_statistics_format (cc.h) prints the counters.
 */

namespace cc
{

struct SnapshotNode;

struct DeclarationCacheState {
    cc::SnapshotNode *node; /* the chain so far */
    cc::SnapshotNode
        *target;       /* stale: the node whose snapshot is the real state */
    uint64_t position; /* where the next region must start */
    uint32_t events;   /* events consumed */
    uint32_t location_base;    /* location base of the chain's first region */
    pp::Topev open_event;      /* a region started, not ended */
    bool is_open, dead, stale; /* stale: a restore is pending */
};

void declaration_cache_begin(cc::Context *c);
void declaration_cache_end(cc::Context *c);
void declaration_cache_boundary_slow(cc::Context *c);
void declaration_cache_materialize(cc::Context *c);
void declaration_cache_kill(cc::Context *c);
/* frontend/cplusplus/c/token.cpp: the next token, pragmas applied */
void token_fetch_out_of_line(cc::Context *c, pp::Ptok *t);

/* at a file-scope declaration boundary (tk[0] fetched, nothing parsed of it) */
inline void declaration_cache_boundary(cc::Context *c)
{
    cc::DeclarationCacheState *d = c->dc;
    uint32_t n = 0;

    if (!d || d->dead) [[likely]]
        return;
    if (pp::top_events(c->p, &n) && n == d->events && !d->stale)
        return;
    cc::declaration_cache_boundary_slow(c);
}

inline bool declaration_cache_is_stale(const cc::Context *c)
{
    return c->dc && c->dc->stale;
}

} // namespace cc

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



namespace cc
{

/* a TU's tables */
void translation_unit_init(cc::Context *c, pp::Context *p,
                                      const cc::Options *o);
void translation_unit_free(cc::Context *c);
cc::Context *translation_unit_open(pp::Context *p,
                                              const cc::Options *o);
void translation_unit_close(cc::Context *c);

/* ---------------- types ---------------- */

struct BasicTypeLayout {
    uint8_t size, align;
};

/* ---------------- tokens ---------------- */

/* per keyword id: a keyword in gnu11, starts a type name, starts a declaration */
enum {
    CcKeywordClassKeyword = 1,
    CcKeywordClassStartsType = 2,
    CcKeywordClassStartsDeclaration = 4
};

/* ordinary identifiers and tags; the sym's kind tells which */
enum { CcSymbolNamespaceTag = 16 };

/* node i of the unit */
inline cc::Node *node_at(cc::Unit *c, uint32_t i)
{
    return &c->nodes[i];
}
inline const cc::Node *node_at(const cc::Unit *c, uint32_t i)
{
    return &c->nodes[i];
}
/* the type t without its qualifiers, and its kind */
inline cc::Ctype *type_at(cc::Unit *c, cc::AstQualifiedType t)
{
    return &c->types.ty[cc::ast_type_index(t)];
}
inline const cc::Ctype *type_at(const cc::Unit *c, cc::AstQualifiedType t)
{
    return &c->types.ty[cc::ast_type_index(t)];
}
inline int type_kind(const cc::Unit *c, cc::AstQualifiedType t)
{
    return cc::type_at(c, t)->kind;
}
/* an error node: say nothing more about it */
inline bool node_is_error(const cc::Unit *c, uint32_t n)
{
    return cc::node_at(c, n)->flags & cc::AstNodeFlagError;
}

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

const cc::Builtin *builtin_table_get();
uint32_t builtin_atomic_lock_free_build(cc::Context *c,
                                                   const cc::Builtin *b,
                                                   uint32_t loc);
uint32_t builtin_atomic_lock_free_apply(cc::Context *c,
                                                   const cc::Builtin *b,
                                                   cc::IdList *argument_list,
                                                   uint32_t loc);
uint32_t builtin_atomic_build(cc::Context *c, const cc::Builtin *b,
                                         uint32_t loc);
uint32_t builtin_atomic_apply(cc::Context *c, const cc::Builtin *b,
                                         cc::IdList *argument_list,
                                         uint32_t loc);
bool builtin_is_atomic(const cc::Builtin *b);
void builtin_atomic_shape(const cc::Builtin *b, int *written,
                                     int *result);
uint32_t builtin_rotate_build(cc::Context *c, const cc::Builtin *b,
                                         uint32_t loc);
uint32_t builtin_bit_count_generic(cc::Context *c, int id,
                                              uint32_t loc);
uint32_t builtin_bit_count_lower(cc::Context *c, int id, uint32_t x,
                                            uint32_t fb, uint32_t loc);
bool builtin_object_size_pointer_bound(cc::Context *c, uint32_t n,
                                                  cc::ObjectBound *b,
                                                  unsigned depth,
                                                  unsigned mode);
uint32_t builtin_os_log_build(cc::Context *c, int id, uint32_t loc);
void builtin_arity_check(cc::Context *c, uint32_t loc, unsigned want,
                                    const cc::IdList *args);
cc::AstQualifiedType builtin_signature_type(cc::Context *c, char ch);
cc::AstQualifiedType builtin_signature_next(cc::Context *c,
                                                       const char **s);
uint32_t builtin_stencil_row(const cc::Builtin *b);
const cc::Builtin *builtin_stencil_named(const char *name);
cc::AstQualifiedType builtin_type(cc::Context *c,
                                             const cc::Builtin *b);
uint32_t vector_wasm_operator(cc::Context *c, const char *name,
                                         const uint32_t *values, uint32_t n,
                                         cc::AstQualifiedType vt, uint32_t loc);
uint32_t vector_saturate(cc::Context *c, bool sub, uint32_t a,
                                    uint32_t b, uint32_t loc);
bool builtin_x86_sse2_build(cc::Context *c, const char *name,
                                       cc::IdList *args,
                                       cc::AstQualifiedType rt, uint32_t loc,
                                       uint32_t *out);
uint32_t vector_convert_node(cc::Context *c, cc::AstQualifiedType rt,
                             uint32_t a, uint32_t loc);
uint32_t vector_minmax(cc::Context *c, bool max, uint32_t a,
                                  uint32_t b, uint32_t loc);
uint32_t builtin_elementwise_minmax_build(cc::Context *c,
                                                     const cc::Builtin *b,
                                                     uint32_t loc);
uint32_t vector_abs(cc::Context *c, uint32_t arg, uint32_t loc);
uint32_t vector_reduce(cc::Context *c, int op, uint32_t arg,
                                  uint32_t loc);
uint32_t lane_generic_build(cc::Context *c, const char *name,
                                       const uint32_t *values, uint32_t n,
                                       uint32_t loc);
uint32_t builtin_elementwise_abs_build(cc::Context *c,
                                                  const cc::Builtin *b,
                                                  uint32_t loc);
bool builtin_has_effects(cc::Context *c, uint32_t n, bool load);
uint32_t builtin_x86_addcarry_build(cc::Context *c,
                                               const cc::Builtin *b,
                                               const cc::IdList *args,
                                               uint32_t loc);
uint32_t builtin_x86_cpu_build(cc::Context *c, const cc::Builtin *b,
                                          cc::IdList *args, uint32_t loc);
uint32_t builtin_x86_pcmpstr_build(cc::Context *c,
                                              const cc::Builtin *b,
                                              cc::IdList *args,
                                              cc::AstQualifiedType rt,
                                              uint32_t loc);
uint32_t builtin_x86_instruction_build(cc::Context *c,
                                                  const cc::Builtin *b,
                                                  cc::IdList *args,
                                                  cc::AstQualifiedType rt,
                                                  uint32_t loc);
bool builtin_is_noreturn(const cc::Context *c, const cc::Node *x);
uint32_t builtin_wasm_function_test_build(cc::Context *c,
                                                     cc::IdList *args,
                                                     cc::AstQualifiedType rt,
                                                     uint32_t loc);
uint32_t builtin_wasm_build(cc::Context *c, const cc::Builtin *b,
                                       cc::IdList *args,
                                       cc::AstQualifiedType rt, uint32_t loc);
uint32_t builtin_x86_stencil_build(cc::Context *c,
                                              const cc::Builtin *b,
                                              cc::IdList *args,
                                              cc::AstQualifiedType rt,
                                              uint32_t loc);
uint32_t builtin_x86_simd_build(cc::Context *c, const cc::Builtin *b,
                                           cc::IdList *args,
                                           cc::AstQualifiedType rt,
                                           uint32_t loc);
uint32_t lowering_local_new(cc::Context *c, cc::IdList *body,
                                       cc::AstQualifiedType t, uint32_t init,
                                       uint32_t loc);
void lowering_statement_append(cc::Context *c, cc::IdList *body,
                                          uint32_t n, uint32_t loc);
uint32_t builtin_vector_lane(cc::Context *c, uint32_t v,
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
/* nested anonymous members cc_member_find follows */
inline constexpr int CC_MEMBER_FIND_DEPTH_MAX = 256;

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
void *heap_allocate(cc::Context *c, size_t n);
void psabi_site_note(cc::Context *c, int kind, uint32_t key,
                                uint32_t loc);
void replay_coverage_boundary(cc::Context *c);
void replay_coverage_finish(cc::Context *c);
void replay_coverage_init();
bool replay_coverage_is_active();
/* replay.c */
void replay_symbol_read(cc::Context *c, int ns, uint32_t id,
                                   uint32_t s);
uint32_t replay_type_intern(cc::Context *c, const cc::Ctype *t);
void replay_pragma_log(cc::Context *c, int kind);
bool replay_boundary(cc::Context *c);
void replay_region_close(cc::Context *c);
cc::AstQualifiedType
replay_type_function(cc::Context *c, cc::AstQualifiedType ret,
                     const cc::AstQualifiedType *par, uint32_t n, int flags);
void replay_type_new_log(cc::Context *c, uint32_t idx);
void replay_tag_write_log(cc::Context *c, uint32_t ti);
/* a write to tag ti (or its record type) after its creation: replay.c's provenance must see it */
inline void replay_tag_write(cc::Context *c, uint32_t ti)
{
    if (c->dr) [[unlikely]]
        cc::replay_tag_write_log(c, ti);
}
void replay_region_begin(cc::Context *c);
void replay_region_end(cc::Context *c);
/* diag.c */
void report_error_limit(cc::Context *c);
void diag(cc::Context *c, uint32_t loc, const char *what,
                     const char *fmt, va_list ap);
VFORMAT(3, 4) void report_error(cc::Context *c, uint32_t loc,
                                           const char *fmt, ...);
VFORMAT(3, 4) VNORETURN
    void report_fatal(cc::Context *c, uint32_t loc, const char *fmt, ...);
VFORMAT(8, 9) void report(cc::Context *c, const char *what,
                                     uint32_t loc, const diag::Span *r, int nr,
                                     const diag::Fixit *fx, int nfx,
                                     const char *fmt, ...);
VFORMAT(3, 4) void report_note(cc::Context *c, uint32_t loc,
                                          const char *fmt, ...);
extern const char *const warning_group_all[];
bool extension_enabled_slow(cc::Context *c, const char *flag,
                                       const char *const *groups);
/* is extension warning flag (one of diag.c's cc_extension_flags) on: one test in the common case */
inline bool extension_is_enabled(cc::Context *c, const char *flag,
                                        const char *const *groups)
{
    if ((c->ext_off > 0) && !*c->nenable) [[likely]]
        return false;
    if (c->in_extension) /* (GCC manual, Alternate Keywords) */
        return false;
    return cc::extension_enabled_slow(c, flag, groups);
}
VFORMAT(5, 6) void report_extension(cc::Context *c, const char *flag,
                                               const char *const *groups,
                                               uint32_t loc, const char *fmt,
                                               ...);
extern const char *const warning_group_gnu[];      /* { "gnu", "pedantic" } */
extern const char *const warning_group_pedantic[]; /* { "pedantic" } */
/* the context, for a report_extension at a token spelled `spelling` (from a macro: the caret at the invocation, the
   notes at the body) */
inline cc::Context *at_token(cc::Context *c, const char *spelling)
{
    c->dms = spelling;
    return c;
}
void report_flag_error(cc::Context *c, const char *flag,
                                  const char *const *groups, uint32_t loc,
                                  const diag::Span *r, int nr, const char *fmt,
                                  ...) VFORMAT(7, 8);
VFORMAT(6, 7) diag::Record *report_warning_begin(
    cc::Context *c, const char *flag, bool on, const char *const *groups,
    uint32_t loc, const char *fmt, ...);
extern const char *const warning_group_conversion[];
extern const char *const warning_group_self_assign[];
void report_runtime_defer(cc::Context *c, const char *flag,
                                     const char *const *groups, uint32_t loc,
                                     const diag::Span *r, int nr,
                                     const char *ms, uint32_t mlen,
                                     const char *fmt, ...) VFORMAT(9, 10);
void report_runtime_flush(cc::Context *c);
void report_runtime(cc::Context *c, diag::Record *d);
void unused_value_check(cc::Context *c, uint32_t e, bool comma);
bool unused_comparison_check(cc::Context *c, uint32_t e);
void unused_set_only_check(cc::Context *c, uint32_t e);
VFORMAT(10,
                   11) bool report_warning(cc::Context *c, const char *flag,
                                           bool on, const char *const *groups,
                                           uint32_t loc, const diag::Span *r,
                                           int nr, const diag::Fixit *fx,
                                           int nfx, const char *fmt, ...);
const char *identifier_name(uint32_t id, int *len);
int identifier_length(uint32_t id);
const char *identifier_string(uint32_t id);
/* ... of a keyword, whose number is its identifier */
inline std::string_view identifier_text(uint32_t id)
{
    return {cc::identifier_string(id),
            static_cast<size_t>(cc::identifier_length(id))};
}
inline int identifier_length(int keyword)
{
    return cc::identifier_length(static_cast<uint32_t>(keyword));
}
inline const char *identifier_string(int keyword)
{
    return cc::identifier_string(static_cast<uint32_t>(keyword));
}
/* type.c */
extern const common::IndexedTable<cc::BasicTypeLayout, cc::AstTypePointer>
    basic_types;
inline bool type_kind_is_integer(int k);
inline bool type_kind_is_float(int k);
bool type_is_integer(cc::Context *c, cc::AstQualifiedType t);
bool type_is_bitint(cc::Context *c, cc::AstQualifiedType t);
uint32_t bitint_float_cast_build(cc::Context *, uint32_t,
                                            cc::AstQualifiedType);
uint32_t builtin_bit_count_bitint(cc::Context *, int, uint32_t,
                                             uint32_t, unsigned, uint32_t);
bool bitint_conversion_is_exact(cc::Context *, const cc::Value *,
                                           cc::AstQualifiedType,
                                           cc::AstQualifiedType);
char *bitint_value_format(cc::Context *, const cc::Value *,
                                     cc::AstQualifiedType);
uint32_t bitint_node_new_words(cc::Context *, const uint32_t *,
                                          cc::AstQualifiedType, uint32_t);
uint32_t bitint_node_new_integer(cc::Context *, I128,
                                            cc::AstQualifiedType, uint32_t);
uint32_t bitint_literal_parse(cc::Context *, const char *, size_t,
                                         unsigned, bool, uint32_t);
bool bitint_read_eval(cc::Context *, uint32_t, cc::Value *);
bool bitint_value_is_nonzero(cc::Context *, const cc::Value *);
uint32_t bitint_node_fold(cc::Context *, uint32_t);

bool type_is_float(cc::Context *c, cc::AstQualifiedType t);
bool type_is_arithmetic(cc::Context *c, cc::AstQualifiedType t);
bool type_is_pointer(cc::Context *c, cc::AstQualifiedType t);
bool type_is_scalar(cc::Context *c, cc::AstQualifiedType t);
bool type_is_void(cc::Context *c, cc::AstQualifiedType t);
bool type_is_array(cc::Context *c, cc::AstQualifiedType t);
bool type_is_function(cc::Context *c, cc::AstQualifiedType t);
bool type_is_record(cc::Context *c, cc::AstQualifiedType t);
bool type_is_vector(cc::Context *c, cc::AstQualifiedType t);
bool type_is_bool_vector(cc::Context *c, cc::AstQualifiedType t);
bool type_is_complex(cc::Context *c, cc::AstQualifiedType t);
bool type_is_initializer_aggregate(cc::Context *c,
                                              cc::AstQualifiedType t);
cc::AstQualifiedType canon(cc::Context *c, cc::AstQualifiedType t);
bool type_is_signed(cc::Context *c, cc::AstQualifiedType t);
uint32_t type_hash(const cc::Ctype *t);
bool type_equal(const cc::Ctype *a, const cc::Ctype *b);
/* whether the function type x is this one */
bool type_is_function(const cc::Context *c, uint32_t x,
                                 cc::AstQualifiedType ret,
                                 const cc::AstQualifiedType *par, uint32_t n,
                                 int flags);
uint32_t type_function_hash(cc::AstQualifiedType ret,
                                       const cc::AstQualifiedType *par,
                                       uint32_t n, int flags);
uint32_t type_intern(cc::Context *c, const cc::Ctype *t);
uint32_t type_new(cc::Context *c, int kind);
cc::AstQualifiedType type_bitint(cc::Context *c, unsigned bits,
                                            bool unsign);
unsigned type_integer_bits(cc::Context *c, cc::AstQualifiedType t);
cc::AstQualifiedType type_pointer(cc::Context *c,
                                             cc::AstQualifiedType base);
cc::AstQualifiedType
type_array(cc::Context *c, cc::AstQualifiedType elem, uint64_t n, int flags);
uint64_t type_array_length(cc::Context *c, cc::AstQualifiedType t);
cc::AstQualifiedType
type_vla(cc::Context *c, cc::AstQualifiedType elem, uint32_t sizenode);
cc::AstQualifiedType type_qualify(cc::Context *c,
                                             cc::AstQualifiedType t, int q);
cc::AstQualifiedType
type_function(cc::Context *c, cc::AstQualifiedType ret,
              const cc::AstQualifiedType *par, uint32_t n,
              int flags); /* flags: TF_*, | CC_FNABI_* << 8 */
cc::AstQualifiedType ty_fnabi(cc::Context *c, cc::AstQualifiedType t,
                                         int conv);
/* WebAssembly's __externref_t */
cc::AstQualifiedType type_externref(cc::Context *c);
bool type_is_externref(cc::Context *c, cc::AstQualifiedType t);
cc::AstQualifiedType
type_vector(cc::Context *c, cc::AstQualifiedType elem, uint32_t size);
cc::AstQualifiedType
type_aligned(cc::Context *c, cc::AstQualifiedType t, uint32_t align);
cc::AstQualifiedType type_atomic_of(cc::Context *c, cc::AstQualifiedType t);
cc::AstQualifiedType
type_atomic(cc::Context *c, cc::AstQualifiedType t, uint32_t loc);
inline cc::AstQualifiedType type_unatomic(cc::Context *c,
                                                 cc::AstQualifiedType t);
uint64_t type_size(cc::Context *c, cc::AstQualifiedType t);
uint64_t pointer_element_size(cc::Context *c,
                                         cc::AstQualifiedType ptr);
uint32_t type_alignment(cc::Context *c, cc::AstQualifiedType t);
bool type_complete(cc::Context *c, cc::AstQualifiedType t);
int type_rank(cc::Context *c, cc::AstQualifiedType t);
cc::AstQualifiedType type_basic(int k);
cc::AstQualifiedType type_unsigned(cc::Context *c,
                                              cc::AstQualifiedType t);
cc::AstQualifiedType type_vector_mask(cc::Context *c,
                                                 cc::AstQualifiedType v);
cc::AstQualifiedType type_promote(cc::Context *c,
                                             cc::AstQualifiedType t);
cc::AstQualifiedType
type_arithmetic_conversion(cc::Context *c, cc::AstQualifiedType a,
                           cc::AstQualifiedType b);
bool type_is_compatible(cc::Context *c, cc::AstQualifiedType a,
                                   cc::AstQualifiedType b);
cc::AstQualifiedType
type_composite(cc::Context *c, cc::AstQualifiedType a, cc::AstQualifiedType b);
/* record-layout.c */
void layout_record(cc::Context *c, cc::Tag *r, const uint32_t *fa,
                              const uint8_t *fp);
/* token.c */
extern uint8_t keyword_class[cc::KwEnd];
/* identifier id -> the keyword it is in this TU (0: none): C23 spellings map to the
 * GNU ones (bool -> _Bool...), so only -std=c23/gnu23 TUs see them (cc_translation_unit_run sets it) */
extern thread_local constinit const uint16_t *keyword_map;
extern uint16_t keyword_map_gnu[cc::KwEnd], keyword_map_c23[cc::KwEnd],
    keyword_map_iso[cc::KwEnd], keyword_map_gnu89[cc::KwEnd],
    keyword_map_c89[cc::KwEnd];
void keyword_table_init();
inline int token_keyword(const pp::Ptok *t);
VNOINLINE void token_fetch_directive(cc::Context *c, pp::Ptok *t);
VNOINLINE void token_fetch_lazy(cc::Context *c, pp::Ptok *t);
inline VALWAYS_INLINE void token_fetch(cc::Context *c, pp::Ptok *t);
inline pp::Ptok *tok(cc::Context *c);
inline bool token_is_nullability(const cc::Context *c,
                                        const pp::Ptok *t);
pp::Ptok *token_peek(cc::Context *c, int k);
VNOINLINE void token_next_shift(cc::Context *c);
inline VALWAYS_INLINE void next(cc::Context *c);
inline bool token_is(cc::Context *c, int kind);
inline bool token_is_keyword(cc::Context *c, int kw);
inline VALWAYS_INLINE bool token_accept(cc::Context *c, int kind);
const char *token_spelling(const pp::Ptok *t, char *buf, size_t cap);
VNOINLINE VCOLD VNORETURN void token_expect_fail(cc::Context *c,
                                                            const char *what);
VNOINLINE VCOLD VNORETURN void
token_expect_left_paren_fail(cc::Context *c, const char *kw);
VNOINLINE VCOLD VNORETURN void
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
void recovery_save(cc::Context *c, cc::RecoveryPoint *r);
void recovery_skip_statement(cc::Context *c, bool top);
void recovery_skip_semicolon(cc::Context *c);
VNORETURN void recovery_jump(cc::Context *c);
VNOINLINE VCOLD void
recovery_expect_match_fail(cc::Context *c, int kind, uint32_t open);
void recovery_skip_close(cc::Context *c, int kind);
inline VALWAYS_INLINE void token_expect_match(cc::Context *c, int k,
                                                     uint32_t open);
enum { CcRecoveryBlock, CcRecoveryTopLevel, CcRecoveryForHead };
void recovery_restore(cc::Context *c, cc::RecoveryPoint *r,
                                 int mode);
inline void recovery_pop(cc::Context *c, const cc::RecoveryPoint *r)
{
    c->rec = r->prev;
}
inline VALWAYS_INLINE void token_expect(cc::Context *c, int kind,
                                               const char *what);
bool token_expect_semicolon(cc::Context *c, const char *after);
bool token_is_not_expression_start(cc::Context *c,
                                              const pp::Ptok *t);
bool declaration_comma_typo(cc::Context *c);
void pragma_parse(cc::Context *c, const pp::Ptok *t);
/* scope.c, node.c, typo-correction.c, unused-declaration.c */
uint32_t *scope_slot(cc::Context *c, uint32_t **dir, uint32_t id);
inline uint32_t scope_get(uint32_t **dir, uint32_t id);
void scope_open(cc::Context *c);
void scope_close(cc::Context *c);
void scope_close_prototype(cc::Context *c);
void scope_prototype_bindings_save(cc::Context *c, uint32_t s);
void unused_statics_report(cc::Context *c);
void unused_typedefs_report(cc::Context *c);
void
lint_naming_report(cc::Context *c); /* naming-lint.c: v++ --lint */
uint32_t symbol_new(cc::Context *c, int kind, uint32_t name,
                               cc::AstQualifiedType ty, uint32_t loc);
void symbol_bind(cc::Context *c, uint32_t s);
uint32_t symbol_lookup(cc::Context *c, uint32_t id);
uint32_t tag_lookup(cc::Context *c, uint32_t id);
inline bool symbol_is_typedef_identifier(cc::Context *c, uint32_t id);
enum {
    CcTypoKeywordsType = 1,
    CcTypoKeywordsStatement = 2
}; /* keywords offered as typo corrections */
uint32_t undeclared_report(cc::Context *c, const char *msg,
                                      uint32_t id, uint32_t loc, bool types,
                                      int kws, uint32_t *kw);
uint32_t typo_keyword_find(cc::Context *c, uint32_t id, int kws);
bool token_is_typedef_name(cc::Context *c, const pp::Ptok *t);
uint32_t node_new(cc::Context *c, int op, cc::AstQualifiedType ty,
                             uint32_t loc);
inline void node_span_set(cc::Context *c, uint32_t n, uint32_t b);
diag::Span node_range(cc::Context *c, uint32_t n);
/* musttail.cpp */
void musttail_attribute_note(cc::Context *c, const Attrs *a);
void musttail_return_check(cc::Context *c, uint32_t e, uint32_t loc,
                                      uint32_t attribute_loc);
diag::Span node_range_bare(cc::Context *c,
                                      uint32_t n); /* without the parentheses */
void report_forward_note(cc::Context *c, cc::AstQualifiedType t);
uint32_t node_new_operands(cc::Context *c, int op,
                                      cc::AstQualifiedType ty, uint32_t loc,
                                      uint32_t a, uint32_t b);
void id_list_init(cc::Context *c, cc::IdList *v);
void id_list_append(cc::IdList *v, uint32_t x);
uint32_t id_list_freeze(cc::Context *c, const cc::IdList *v);
uint32_t node_integer_new(cc::Context *c, I128 v,
                                     cc::AstQualifiedType ty, uint32_t loc);
uint32_t node_error_new(cc::Context *c, uint32_t loc);
/* rustc's delay_bug: code that goes quiet because an error was
   reported (an error node, an invalid declaration) says so; a TU that ends
   with no error reports "internal error" instead of compiling wrongly */
VNOINLINE VCOLD void report_delayed_bug(cc::Context *c, uint32_t loc,
                                                   const char *what);
void report_delayed_bug_check(cc::Context *c);
uint32_t node_float_new(cc::Context *c, double v,
                                   cc::AstQualifiedType ty, uint32_t loc);
uint32_t node_float128_new(cc::Context *c, U128 q,
                                      cc::AstQualifiedType ty, uint32_t loc);
void unused_variables_report(cc::Context *c, uint32_t m);
/* literal.c */
uint32_t literal_number_parse(cc::Context *c, const pp::Ptok *t);
bool token_kind_is_string(int k);
uint32_t literal_string_parse(cc::Context *c);
uint32_t literal_string_build(
    cc::Context *c, common::VspanRange<const pp::Ptok> tokens, uint32_t loc);
uint32_t literal_character_build(cc::Context *c);
I128 literal_character_value(cc::Context *c, const pp::Ptok *t,
                                        cc::AstQualifiedType *ty);
/* constant-eval.c, object-representation.c */
I128 constant_truncate(cc::Context *c, I128 v,
                                  cc::AstQualifiedType t);
bool report_runtime_is_quiet(const cc::Context *c);
void format_i128(char *b, size_t n, I128 v);
const cc::Field *node_member_field(cc::Context *c,
                                              const cc::Node *x);
int count_leading_zeros_128(U128 x, unsigned bits);
bool constant_eval(cc::Context *c, uint32_t n, cc::Value *v);
/* the format of the floating type t */
common::FloatFormat constant_float_format(cc::Context *c,
                                          cc::AstQualifiedType t);
uint32_t bit_cast_build(cc::Context *c, uint32_t loc);
bool bit_cast_value(cc::Context *c, uint32_t n, cc::Value *v);
bool bit_cast_is_constant(cc::Context *c, uint32_t n);
bool bit_cast_vector_is_constant(cc::Context *c, uint32_t n);
bool expression_is_null_pointer_constant(cc::Context *c, uint32_t n);
bool constant_integer(cc::Context *c, uint32_t n, I128 *out);
/* conversion.c, conversion-warnings.c, array-bounds.c */
uint32_t cast_insert(cc::Context *c, uint32_t n,
                                cc::AstQualifiedType to, int kind);
VNOINLINE uint32_t conversion_decay_slow(cc::Context *c, uint32_t n,
                                                    cc::AstQualifiedType t,
                                                    int k);
inline uint32_t conversion_decay(cc::Context *c, uint32_t n);
const cc::Field *node_bitfield(cc::Context *c, uint32_t n);
void conversion_bitfield_constant_check(cc::Context *c,
                                                   const cc::Field *f,
                                                   uint32_t v, uint32_t op);
bool constexpr_initializer_is_ok(cc::Context *c, uint32_t n);
void constexpr_conversion_check(cc::Context *c, uint32_t n,
                                           cc::AstQualifiedType to);
bool constexpr_type_is_valid(cc::Context *c, cc::AstQualifiedType t);
bool initializer_static_is_ok(cc::Context *c,
                                         cc::AstQualifiedType ty, uint32_t init,
                                         uint32_t *bad);
void deprecated_use_report(cc::Context *c, uint32_t loc,
                                      uint32_t name, const Attrs *a,
                                      uint32_t dloc);
void tag_deprecate(cc::Context *c, uint32_t ti, const Attrs *a);
uint32_t attribute_new(cc::Context *c, const Attrs *a);
void unused_result_check(cc::Context *c, uint32_t e, bool last);
uint32_t expression_location(cc::Context *c, uint32_t n);
cc::AstQualifiedType node_promoted_type(cc::Context *c, uint32_t n);
int conversion_cast_kind(cc::Context *c, cc::AstQualifiedType from,
                                    cc::AstQualifiedType to, uint32_t n);
bool conversion_is_union_target(cc::Context *c,
                                           cc::AstQualifiedType u, uint32_t n);
bool expression_has_side_effects(cc::Context *c, uint32_t n);
uint32_t conversion_apply_as(cc::Context *c, uint32_t n,
                                        cc::AstQualifiedType to, int what,
                                        uint32_t loc);
VNOINLINE uint32_t conversion_apply_slow(cc::Context *c, uint32_t n,
                                                    cc::AstQualifiedType to);
void array_bounds_warn(cc::Context *c, uint32_t n, bool addr);
inline uint32_t conversion_apply(cc::Context *c, uint32_t n,
                                        cc::AstQualifiedType to);
uint32_t node_rvalue(cc::Context *c, uint32_t n);
void node_require_scalar(cc::Context *c, uint32_t n,
                                    const char *what);
bool node_require_lvalue(cc::Context *c, uint32_t n, uint32_t loc);
uint32_t node_binary_new(cc::Context *c, int op,
                                    cc::AstQualifiedType ty, uint32_t a,
                                    uint32_t b, uint32_t loc);
void conversion_invalid_report(cc::Context *c, uint32_t n,
                                          cc::AstQualifiedType to);
uint32_t conversion_check(cc::Context *c, uint32_t n,
                                     cc::AstQualifiedType to);
void conversion_constant_check(cc::Context *c, uint32_t n,
                                          cc::AstQualifiedType to);
const char *type_array_name(cc::Context *c, cc::AstQualifiedType t);
/* complex.c, lowering.c */
cc::AstQualifiedType complex_element_type(cc::Context *c,
                                                     cc::AstQualifiedType t);
cc::AstQualifiedType type_complex(cc::Context *c,
                                             cc::AstQualifiedType et);
uint32_t complex_node_new(cc::Context *c, cc::AstQualifiedType t,
                                     uint32_t re, uint32_t im, uint32_t loc);
uint32_t lowering_zero(cc::Context *c, cc::AstQualifiedType t,
                                  uint32_t loc);
uint32_t lowering_once(cc::Context *c, uint32_t n, uint32_t *pre);
uint32_t lowering_save(cc::Context *c, uint32_t n, uint32_t *pre);
uint32_t lowering_sequence(cc::Context *c, uint32_t pre, uint32_t n);
uint32_t complex_part(cc::Context *c, uint32_t n, int k);
uint32_t complex_convert(cc::Context *c, uint32_t n,
                                    cc::AstQualifiedType t);
uint32_t complex_to_bool(cc::Context *c, uint32_t n);
uint32_t condition_scalar(cc::Context *c, uint32_t n,
                                     const char *what);
uint32_t neg(cc::Context *c, uint32_t n);
void operands_invalid_report(cc::Context *c, int op, uint32_t l,
                                        uint32_t r, uint32_t loc);
const char *punctuator_spelling(int k);
uint32_t complex_binary(cc::Context *c, int op, uint32_t l,
                                   uint32_t r, uint32_t loc,
                                   bool in_place = false);
uint32_t atomic_wide_lock_free_runtime_build(cc::Context *c,
                                                        cc::IdList *args,
                                                        uint32_t loc);
bool atomic_wide_type_is_wide(cc::Context *c,
                                         cc::AstQualifiedType t);
uint32_t atomic_wide_load_build(cc::Context *c, uint32_t n);
uint32_t atomic_wide_assignment_build(cc::Context *c, uint32_t lhs,
                                                 uint32_t rhs, int op,
                                                 bool post, uint32_t loc);
uint32_t atomic_wide_builtin_build(cc::Context *c, int id,
                                              cc::AstQualifiedType t,
                                              const cc::IdList *input,
                                              uint32_t loc);
uint32_t complex_increment(cc::Context *c, uint32_t n, int op,
                                      uint32_t loc);
uint32_t complex_unary(cc::Context *c, int op, uint32_t n,
                                  uint32_t loc);
bool lowering_is_pure(cc::Context *c, uint32_t n, int d);
/* expression.c */
uint32_t binary_build(cc::Context *c, int op, uint32_t l, uint32_t r,
                                 uint32_t loc);
uint32_t assignment_build(cc::Context *c, int op, uint32_t l,
                                     uint32_t r, uint32_t loc);
uint32_t conditional_build(cc::Context *c, uint32_t cond, uint32_t a,
                                      uint32_t b, uint32_t loc);
int member_find(cc::Context *c, uint32_t ti, uint32_t name,
                           uint32_t *path, int depth);
uint32_t member(cc::Context *c, uint32_t base, uint32_t name,
                           uint32_t loc);
uint32_t dereference_build(cc::Context *c, uint32_t p, uint32_t loc);
uint32_t address_of_build(cc::Context *c, uint32_t n, uint32_t loc);
/* builtin.c */
void builtin_table_init();
const cc::Builtin *builtin_lookup(uint32_t id);
bool builtin_stub_known(cc::Context *c, uint32_t id);
bool builtin_fold(cc::Context *c, const cc::Node *x, cc::Value *v);
bool builtin_is_pure(unsigned id);
uint32_t builtin_arguments_parse(cc::Context *c, cc::IdList *args);
/* builtin-body.cpp: builtins written as C over other builtins */
struct BodyBinding;
const struct cc::BodyBinding *
builtin_body_find(const cc::Context *c, const cc::Builtin *b);
uint32_t builtin_abs_build(cc::Context *c, const char *name,
                                      size_t length, uint32_t arg,
                                      uint32_t loc);
/* a call of the library function the builtin `name` names, with its
   arguments converted to the parameters' types */
uint32_t library_call_build(cc::Context *c, const char *name,
                                       common::VspanRange<const uint32_t> args,
                                       uint32_t loc);
/* clang: with Microsoft's extensions _alloca is __builtin_alloca, declared
   (<malloc.h>) or not, -fno-builtin too */
bool is_microsoft_alloca(const cc::Context *c, uint32_t id);
/* void *(size_t), or without a prototype */
bool has_type_of_alloca(cc::Context *c, cc::AstQualifiedType t);
uint32_t library_forward_build(cc::Context *c, const char *name,
                                          size_t length,
                                          cc::AstQualifiedType result,
                                          const uint32_t *args, uint32_t n,
                                          uint32_t loc);
uint32_t x86_pcmpstr_body_build(cc::Context *c, unsigned kind,
                                           unsigned imm, const uint32_t *args,
                                           cc::AstQualifiedType result,
                                           uint32_t loc);
uint32_t lanes_body_build(cc::Context *c, const char *op,
                                     const uint32_t *args, uint32_t n,
                                     unsigned lanes, unsigned bytes,
                                     bool integer, cc::AstQualifiedType result,
                                     uint32_t loc);
uint32_t arm_rsr_body_build(cc::Context *c, uint32_t arg,
                                       cc::AstQualifiedType result,
                                       uint32_t loc);
uint32_t flt_rounds_body_build(cc::Context *c,
                                          cc::AstQualifiedType result,
                                          uint32_t loc);
uint32_t thread_pointer_body_build(cc::Context *c,
                                              cc::AstQualifiedType result,
                                              uint32_t loc);
uint32_t cycle_counter_body_build(cc::Context *c,
                                             cc::AstQualifiedType result,
                                             uint32_t loc);
uint32_t builtin_isfpclass_build(cc::Context *c,
                                            const cc::Builtin *b,
                                            const uint32_t *argv, uint32_t loc);
uint32_t builtin_library_call_build(cc::Context *c,
                                               const cc::Builtin *b,
                                               cc::AstQualifiedType ft,
                                               cc::AstQualifiedType rt,
                                               cc::IdList *args, uint32_t loc);
int x86_header_body_params(const char *name, size_t length);
uint32_t x86_header_call_build(cc::Context *c, const char *name,
                                          size_t length, const uint32_t *args,
                                          uint32_t n, uint32_t loc);
uint32_t builtin_body_apply(cc::Context *c,
                                       const struct cc::BodyBinding *k,
                                       const cc::Builtin *b,
                                       const uint32_t *args, uint32_t n,
                                       uint32_t loc);
unsigned builtin_body_arity(const struct cc::BodyBinding *k);
uint32_t builtin_pointer_argument(cc::Context *c, uint32_t a,
                                             cc::AstQualifiedType pointee,
                                             uint32_t index, uint32_t loc);
uint32_t fpclassify_build(cc::Context *c, const uint32_t *v,
                                     uint32_t loc);
uint32_t builtin_node_new(cc::Context *c, int id,
                                     cc::AstQualifiedType ty, uint32_t loc,
                                     const cc::IdList *args);
uint32_t builtin_vector_build(cc::Context *c, bool shuffle,
                                         uint32_t loc);
uint32_t builtin_offsetof_build(cc::Context *c, uint32_t loc);
uint32_t builtin_fast_math_build(cc::Context *c, const char *name,
                                            size_t len, cc::AstQualifiedType ft,
                                            const cc::IdList *args,
                                            uint32_t loc);
uint32_t builtin_fp_sign_build(cc::Context *c, const char *name,
                                          size_t len, cc::AstQualifiedType ft,
                                          const cc::IdList *args, uint32_t loc);
uint32_t builtin_narrow_math_build(cc::Context *c, const char *name,
                                              size_t len, uint32_t arg,
                                              uint32_t loc);
uint32_t builtin_call_build(cc::Context *c, const cc::Builtin *b,
                                       uint32_t loc);
uint32_t builtin_math_call_build(cc::Context *c,
                                            const cc::Builtin *b, uint32_t loc,
                                            bool *handled);
/* expression.c, call.c */
uint32_t parenthesized_parse(cc::Context *c, uint32_t loc);
uint32_t primary_postfix_parse(cc::Context *c, uint32_t begin);
VNOINLINE uint32_t postfix_operators_parse(cc::Context *c,
                                                      uint32_t n);
inline uint32_t postfix_parse(cc::Context *c, uint32_t n);
VNOINLINE uint32_t overload_pick(cc::Context *c, uint32_t head,
                                            const cc::IdList *args,
                                            uint32_t loc);
VNOINLINE uint32_t call(cc::Context *c, uint32_t fn, uint32_t loc);
/* expression-parse.c, expression-warnings.c */
uint32_t vla_bounds_capture(cc::Context *c, cc::AstQualifiedType ty,
                                       uint32_t first, uint32_t value,
                                       uint32_t loc);
uint32_t cast_expression_parse(cc::Context *c);
uint32_t conditional_parse(cc::Context *c);
uint32_t assignment_parse(cc::Context *c);
uint32_t expr(cc::Context *c);
bool constant_expression_parse(cc::Context *c, I128 *v,
                                          uint32_t *np);
void expression_runtime_warn(cc::Context *c, int op, uint32_t l,
                                        uint32_t r, uint32_t loc);
uint32_t node_without_implicit(cc::Context *c, uint32_t n);
bool expression_is_same_reference(cc::Context *c, uint32_t a,
                                             uint32_t b, int depth);
VCOLD VNOINLINE void expression_self_compare_warn(cc::Context *c,
                                                             int op, uint32_t l,
                                                             uint32_t r,
                                                             uint32_t loc);
VCOLD VNOINLINE void
expression_null_compare_warn(cc::Context *c, int op, uint32_t x, uint32_t nul);
VCOLD VNOINLINE void
expression_range_compare_warn(cc::Context *c, uint32_t n, int nk, uint32_t loc);
void expression_logical_constant_check(cc::Context *c, int op,
                                                  uint32_t l, uint32_t r,
                                                  uint32_t loc);
void expression_overflow_warn(cc::Context *c, int op, uint32_t n,
                                         uint32_t loc, uint32_t sub0,
                                         uint32_t sub1);
void expression_self_assign_warn(cc::Context *c, uint32_t l,
                                            uint32_t r, uint32_t loc);
/* attr.c */
void attribute_table_init();
uint32_t token_skip_balanced(cc::Context *c);
uint32_t attribute_string_parse(cc::Context *c, uint32_t attr);
int attribute_mode_kind(cc::Context *c, uint32_t id, bool sgn);
inline bool token_at_attribute(cc::Context *c);
inline bool token_at_standard_attribute(cc::Context *c);
VNOINLINE void attribute_list_parse_slow(cc::Context *c, Attrs *a);
inline void attribute_list_parse(cc::Context *c, Attrs *a);
inline bool attribute_is_empty(const Attrs *a);
/* the data model: LP64, but ILP32 for wasm32 (long and pointers 4 bytes) and
   LLP64 for Windows (long 4 bytes, pointers 8: size_t is unsigned long long) */
inline bool target_is_ilp32(const cc::Unit *c)
{
    return c->o->target == pp::PpWasm32;
}
inline bool target_is_llp64(const cc::Unit *c)
{
    return pp::target_is_windows(c->o->target);
}
inline bool long_is_4_bytes(const cc::Unit *c)
{
    return cc::target_is_ilp32(c) || cc::target_is_llp64(c);
}
inline uint32_t pointer_size(const cc::Unit *c)
{
    return cc::target_is_ilp32(c) ? 4 : 8;
}
/* WebAssembly, either width */
inline bool target_is_wasm(const cc::Unit *c)
{
    return pp::target_is_wasm(c->o->target);
}
/* the 64-bit integer type: long, or long long where long is 32 bits */
inline int integer_64_kind(const cc::Unit *c, bool is_unsigned)
{
    if (cc::long_is_4_bytes(c))
        return is_unsigned ? cc::AstTypeUnsignedLongLong : cc::AstTypeLongLong;
    return is_unsigned ? cc::AstTypeUnsignedLong : cc::AstTypeLong;
}
/* the integer type as wide as a pointer (intptr_t; size_t and ptrdiff_t are c->t_size, c->t_ptrdiff) */
inline int integer_pointer_kind(const cc::Unit *c, bool is_unsigned)
{
    if (cc::target_is_llp64(c))
        return is_unsigned ? cc::AstTypeUnsignedLongLong : cc::AstTypeLongLong;
    return is_unsigned ? cc::AstTypeUnsignedLong : cc::AstTypeLong;
}
/* the x86-64 CPU (x86-64 Linux or Windows x64): builtins, target attributes, x87 long double */
inline bool target_is_x86_64(const cc::Unit *c)
{
    return pp::target_is_x86_64(c->o->target);
}
/* Windows x64 (MinGW-w64): the OS and its ABI defaults (ms_abi, MS bit-fields, va_list char *) */
inline bool target_is_windows(const cc::Unit *c)
{
    return pp::target_is_windows(c->o->target);
}
void attribute_merge(Attrs *to, const Attrs *from);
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
int reach_condition_constant(cc::ReachState *f, uint32_t n);
bool reach_is_noreturn(cc::ReachState *f, uint32_t e);
bool reach_case_matches(cc::ReachState *f, uint32_t n, I128 v);
bool reach_has_default(cc::ReachState *f, uint32_t n);
int reach_body_falls_off(cc::Context *c, uint32_t body,
                                    uint32_t first_label);
void uninitialized_check(cc::Context *c, uint32_t body,
                                    uint32_t first_label);
/* fmt.c */
uint32_t format_check_attribute(cc::Context *c, uint32_t fs);
uint32_t typedef_sugar_expression(cc::Context *c, uint32_t n);
void format_check(cc::Context *c, uint32_t fs, const uint32_t *args,
                             const cc::AstQualifiedType *aty,
                             const uint32_t *atd, uint32_t nargs);
void typo_c23_word_help(cc::Context *c, diag::Record *d,
                                   uint32_t id);
uint32_t asm_label_parse(cc::Context *c, Attrs *a);
bool asm_register_name_is_known(cc::Context *c, const char *s);
uint32_t asm_register_word(cc::Context *c, uint32_t word);
void x86_target_attribute_parse(cc::Context *c, Attrs *a,
                                           uint32_t str, uint32_t loc);
/* declspec.c */
void declaration_specifiers_unknown_type_report(
    cc::Context *c, cc::DeclarationSpecifiers *ds, bool allow_sc);
bool token_is_type_start(cc::Context *c, const pp::Ptok *t);
bool token_is_declaration_start(cc::Context *c, const pp::Ptok *t);
uint32_t tag_new(cc::Context *c, int kind, uint32_t name,
                            uint32_t loc);
void static_assert_parse(cc::Context *c);
bool declaration_specifiers_parse(cc::Context *c,
                                             cc::DeclarationSpecifiers *ds,
                                             bool allow_sc);
/* declarator.c */
void declarator_parse(cc::Context *c, cc::Declarator *d,
                                 bool abstract_ok, uint32_t *first,
                                 uint32_t *nops);
cc::AstQualifiedType
declarator_vector_attribute_apply(cc::Context *c, cc::AstQualifiedType t,
                                  uint32_t size, uint32_t loc);
cc::AstQualifiedType declarator_apply(cc::Context *c,
                                                 cc::AstQualifiedType t,
                                                 uint32_t first, uint32_t nops);
cc::AstQualifiedType type_name_parse(cc::Context *c);
/* record-parse.c */
extern thread_local constinit cc::RecordScratch record_scratch_thread;
VNOINLINE void record_body_parse(cc::Context *c, uint32_t ti);
void enum_body_parse(cc::Context *c, uint32_t ti, Attrs *after,
                                uint32_t loc);
/* init.c */
uint32_t initializer_parse(cc::Context *c, cc::AstQualifiedType *ty,
                                      bool st);
/* decl.c */
void attribute_apply_symbol(cc::Context *c, cc::Sym *s,
                                       const Attrs *a);
uint32_t library_builtin_declare(cc::Context *c, uint32_t id,
                                            uint32_t loc);
bool library_builtin_is_known(const char *n);
const char *library_builtin_signature(const char *n);
const char *library_builtin_symbol(const char *n, size_t length);
/* mangle.c */
void mangle_overload_name_set(cc::Context *c, uint32_t s);
/* decl.c */
uint32_t symbol_file_scope_find(cc::Context *c, uint32_t name);
void pragma_weak_parse(cc::Context *c, const char *s, const char *e,
                                  const char *base, uint32_t loc, bool renames);
void pragma_weak_declared(cc::Context *c, uint32_t s);
const char *conversion_char_signedness(cc::Context *c,
                                                  cc::AstQualifiedType t);
int token_semicolon_approximate(cc::Context *c);
void pragma_weak_finish(cc::Context *c);
uint32_t implicit_function_declare(cc::Context *c, uint32_t id,
                                              uint32_t loc);
uint32_t library_function_declare(cc::Context *c, uint32_t id,
                                             uint32_t loc);
const char *library_header(cc::Context *c, uint32_t id);
void library_include_fixit(cc::Context *c, diag::Record *d,
                                      uint32_t loc, const char *hdr);
cc::AstQualifiedType library_implicit_type(cc::Context *c,
                                                      uint32_t id);
uint32_t library_implicit_declare(cc::Context *c, uint32_t id,
                                             uint32_t loc,
                                             cc::AstQualifiedType t);
cc::AstQualifiedType
builtin_signature_function_type(cc::Context *c, const char *sig);
uint32_t builtin_strncmp_zero_fold(cc::Context *c,
                                              const cc::IdList *args,
                                              uint32_t loc);
void declaration_parse(cc::Context *c, cc::IdList *out, bool file);
uint32_t declaration_bind(cc::Context *c,
                                     const cc::DeclarationSpecifiers *ds,
                                     cc::Declarator *d, cc::AstQualifiedType t,
                                     bool file);
/* stmt.c */
uint32_t label_reference(cc::Context *c, uint32_t name,
                                    uint32_t loc);
bool library_builtin_is_disabled(const cc::Options *o,
                                            const char *name, size_t len);
uint32_t statement_new(cc::Context *c, int op, uint32_t loc,
                                  uint32_t a, uint32_t b, uint32_t cc_);
uint32_t asm_statement_parse(cc::Context *c, bool toplevel);
bool token_at_asm(cc::Context *c);
uint32_t compound_statement_parse(cc::Context *c,
                                             cc::AstQualifiedType *last);
uint32_t statement_parse(cc::Context *c);
void return_stack_address_check(cc::Context *c, uint32_t e,
                                           bool addr);
/* lazy.c */
bool lazy_body_eligible(cc::Context *c, uint32_t s,
                                   const cc::Declarator *d);
void lazy_body_token_append(cc::Context *c, const pp::Ptok *t);
void lazy_body_capture(cc::Context *c, uint32_t s,
                                  const cc::Declarator *d);
void
lazy_body_replayed(common::VspanRange<const cc::LazyFunction> lazy_function);
void lazy_body_closure(cc::Context *c);
/* func.c */
void function_definition_parse(cc::Context *c, uint32_t s,
                                          const cc::Declarator *d);
void translation_unit_parse(cc::Context *c);
uint32_t instrument_functions(cc::Context *c, uint32_t fn,
                                         uint32_t body);
void function_object_size_locals(cc::Context *c, uint32_t sym0,
                                            uint32_t node0);
void function_body_fold(cc::Context *c, uint32_t sym0,
                                   uint32_t node0);
void return_type_check(cc::Context *c, uint32_t s, uint32_t body,
                                  uint32_t rbrace, uint32_t lab0, int k);
bool switch_is_enum_covered(cc::Context *c, const cc::Node *sw);
/* type-name.c, layout-check.c */
const char *tyname(cc::Context *c, cc::AstQualifiedType t);
void layout_check(cc::Context *c);
const char *type_integer_name(int k);
} // namespace cc
namespace common
{
struct Buffer;
} // namespace common
namespace cc
{
void type_spell(cc::Context *c, cc::AstQualifiedType t,
                           const char *inner, common::Buffer *out, bool *ok);

inline bool type_kind_is_integer(int k)
{
    return (k >= cc::AstTypeBool && k <= cc::AstTypeUint128) ||
           k == cc::AstTypeBitint || k == cc::AstTypeUnsignedBitint;
}
inline bool type_kind_is_float(int k)
{
    return k >= cc::AstTypeBfloat16 && k <= cc::AstTypeFloat128;
}
/* long double as binary128 (aarch64 Linux; Apple's is double) or x87 extended (x86-64), in
   binary128's layout (include/common/softfloat.h) */
inline bool type_is_float128(cc::Context *c, cc::AstQualifiedType t)
{
    return (cc::type_kind(c, t) == cc::AstTypeLongDouble &&
            c->types.ty[cc::ast_type_index(t)].size == 16) ||
           cc::type_kind(c, t) == cc::AstTypeFloat128;
}
/* Fraction bits for long double: binary64 on Darwin and MSVC, x87 on
   x86-64 MinGW and Linux, binary128 on arm64 Linux. */
inline int float_precision_bits(cc::Context *c, cc::AstQualifiedType t)
{
    if (cc::type_kind(c, t) == cc::AstTypeLongDouble &&
        c->types.ty[cc::ast_type_index(t)].size == 8)
        return 52;
    return cc::target_is_x86_64(c) &&
                   cc::type_kind(c, t) == cc::AstTypeLongDouble
               ? VSOFTFLOAT_X87_80
               : 112;
}
/* the binary128 bits of a 16-byte long double constant: the two pool slots after its double */
inline void float_pool_append_float128(cc::Context *c, U128 q)
{
    memcpy(&c->fpool[c->nfpool], &q, 16);
    c->nfpool += 2;
}
inline U128 float_pool_float128(const cc::Context *c, uint32_t a)
{
    U128 q = 0;
    memcpy(&q, &c->fpool[a + 1], 16);
    return q;
}

inline int token_keyword(const pp::Ptok *t)
{
    if (t->kind == lex::LexTokenIdentifier && t->id < cc::KwEnd) {
        return static_cast<int>(cc::keyword_map[t->id]);
    }
    return 0;
}

/* inline at every token consumer: a call to pp_token_next and a test; the rest out of line */
inline VALWAYS_INLINE void token_fetch(cc::Context *c, pp::Ptok *t)
{
    if (c->lz_on) [[unlikely]]
        cc::token_fetch_lazy(c, t);
    else
        pp::token_next(c->p, t);
    if (t->kind == pp::PpTokenKindDirectiveLine) [[unlikely]]
        cc::token_fetch_directive(c, t);
}

inline pp::Ptok *tok(cc::Context *c)
{
    return &c->tk[0];
}
/* at_token for the current token, with a fix-it removing it when it is from the source, not a macro */
inline cc::Context *at_removable_token(cc::Context *c, const char *spelling)
{
    const pp::Ptok *token = cc::tok(c);
    if (!(token->flags & pp::PpTokenFlagFromMacro))
        c->dfx =
            VCC_LITERAL(diag::Fixit, token->loc,
                        token->loc + static_cast<uint32_t>(strlen(spelling)),
                        "", diag::ApplicabilityMachine);
    return cc::at_token(c, spelling);
}

/* clang's nullability qualifiers: no meaning for code generation */
inline bool token_is_nullability(const cc::Context *c, const pp::Ptok *t)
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
static_assert(offsetof(cc::PreviousToken, flags) == 5 &&
                  sizeof(cc::PreviousToken) == 8,
              "next(): cc's previous token");

inline VALWAYS_INLINE void next(cc::Context *c)
{
    memcpy(&c->previous, &c->tk[0].loc, 8);
    if (c->ntk > 1) [[unlikely]]
        cc::token_next_shift(c);
    else
        cc::token_fetch(c, &c->tk[0]);
}

inline bool token_is(cc::Context *c, int kind)
{
    return c->tk[0].kind == kind;
}
inline bool token_is_keyword(cc::Context *c, int kw)
{
    return cc::token_keyword(&c->tk[0]) == kw;
}

inline VALWAYS_INLINE bool token_accept(cc::Context *c, int kind)
{
    if (c->tk[0].kind != kind)
        return false;
    cc::next(c);
    return true;
}

inline VALWAYS_INLINE void token_expect(cc::Context *c, int kind,
                                               const char *what)
{
    if (c->tk[0].kind != kind) [[unlikely]]
        cc::token_expect_fail(c, what);
    cc::next(c);
}

/* an opening '(' whose ')' is cc_token_expect_match'ed: its location */
inline VALWAYS_INLINE uint32_t token_expect_left_paren(cc::Context *c)
{
    uint32_t l = c->tk[0].loc;

    cc::token_expect(c, lex::LexTokenLeftParen, "'('");
    return l;
}

/* a ')' clang diagnoses at the token, without the note (the builtins' closers) */
inline VALWAYS_INLINE void token_expect_here(cc::Context *c, int kind,
                                                    const char *what)
{
    if (c->tk[0].kind != kind) [[unlikely]]
        cc::token_expect_here_fail(c, what);
    cc::next(c);
}

/* a closing ')' ']' '}' for the opening one at open (clang's "to match this" note) */
inline VALWAYS_INLINE void token_expect_match(cc::Context *c, int k,
                                                     uint32_t open)
{
    if (c->tk[0].kind != k) [[unlikely]]
        cc::recovery_expect_match_fail(c, k, open);
    else
        cc::next(c);
}

/* the same after the expression e: when e is invalid, the skip is silent (clang) */
inline VALWAYS_INLINE void token_expect_close(cc::Context *c, int k,
                                                     uint32_t open, uint32_t e)
{
    if (c->tk[0].kind == k) [[likely]]
        cc::next(c);
    else if (cc::node_is_error(c, e))
        cc::recovery_skip_close(c, k);
    else
        cc::recovery_expect_match_fail(c, k, open);
}

inline uint32_t scope_get(uint32_t **dir, uint32_t id)
{
    uint32_t *pg = dir[id >> CC_DIRECTORY_BITS];

    if (pg) {
        return pg[id & (CC_DIRECTORY_PAGE - 1)];
    }
    return 0;
}

bool ms_valist_typedef(cc::Context *c, uint32_t id);

/* an identifier (not a keyword) */
inline bool symbol_is_typedef_identifier(cc::Context *c, uint32_t id)
{
    uint32_t s = cc::symbol_lookup(c, id);

    if (s) {
        return c->syms[s].kind == cc::AstSymbolTypedef;
    }
    return (port::intern_ents[id].len == 20) && cc::ms_valist_typedef(c, id);
}

/* the source range of node n began at token loc b and ends at the previous token */
inline void node_span_set(cc::Context *c, uint32_t n, uint32_t b)
{
    if (!n)
        return;
    diag::Span *span = &c->span[n];
    if (!span->e) {
        span->b = b;
        span->e = c->previous.loc;
    }
}

/* the tracked variable s is assigned inside an if/loop/switch nested deeper than its declaration */
inline bool uninitialized_is_assigned_deeper(cc::Context *c, uint32_t s)
{
    for (uint32_t i = 0; i < c->nuv; i++)
        if (c->uv[i] == s)
            return c->cnd > c->uvc[i];
    return false;
}

/* -Wuninitialized tracks it (clang's isTrackedVar: scalar or vector, not _Atomic) */
inline bool uninitialized_is_tracked(cc::Context *c,
                                            cc::AstQualifiedType t)
{
    t = cc::canon(c, t);
    if (cc::type_at(c, t)->flags & cc::AstTypeFlagAtomic)
        return false;
    /* (records: clang tracks them in C, not an empty one) */
    return cc::type_is_scalar(c, t) ||
           cc::type_kind(c, t) == cc::AstTypeVector ||
           (cc::type_is_record(c, t) && cc::type_complete(c, t) &&
            cc::type_size(c, t) > 0);
}

inline uint32_t conversion_decay(cc::Context *c, uint32_t n)
{
    cc::AstQualifiedType t = cc::node_at(c, n)->ty;
    int k = cc::type_kind(c, t);

    if (cc::node_at(c, n)->op == cc::AstNodeIndex) [[unlikely]]
        cc::array_bounds_warn(c, n,
                              false); /* returns at once for anything else */

    if (k != cc::AstTypeArray && k != cc::AstTypeFunction &&
        !(cc::type_at(c, t)->flags & cc::AstTypeFlagAtomic)) [[likely]]
        return n;
    return cc::conversion_decay_slow(c, n, t, k);
}

/* the value type of an _Atomic(T) (T, qualifiers kept); anything else unchanged */
inline cc::AstQualifiedType type_unatomic(cc::Context *c,
                                                 cc::AstQualifiedType t)
{
    const cc::Ctype *x = cc::type_at(c, t);

    if (x->flags & cc::AstTypeFlagAtomic) {
        return cc::ast_qualified_type(x->n, cc::ast_type_qualifiers(t));
    }
    return t;
}

inline uint32_t conversion_apply(cc::Context *c, uint32_t n,
                                        cc::AstQualifiedType to)
{
    if ((cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue) &&
        (cc::type_at(c, cc::node_at(c, n)->ty)->flags &
         cc::AstTypeFlagAtomic) &&
        cc::atomic_wide_type_is_wide(c, cc::node_at(c, n)->ty))
        n = cc::atomic_wide_load_build(c, n);
    to = cc::ast_type_unqualified(to);
    if (cc::ast_type_index(cc::canon(c, cc::node_at(c, n)->ty)) ==
            cc::ast_type_index(cc::canon(c, to)) &&
        !cc::node_bitfield(c, n))
        return n;
    return cc::conversion_apply_slow(c, n, to);
}

inline bool token_starts_postfix(uint8_t kind)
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

inline uint32_t postfix_parse(cc::Context *c, uint32_t n)
{
    if (!cc::token_starts_postfix(cc::tok(c)->kind)) [[likely]]
        return n;
    return cc::postfix_operators_parse(c, n);
}

inline bool token_at_attribute(cc::Context *c)
{
    int kw = cc::token_keyword(cc::tok(c));

    return kw == cc::KW___attribute__ || kw == cc::KW___attribute;
}

/* C23 "[[" starts an attribute specifier */
inline bool token_at_standard_attribute(cc::Context *c)
{
    return cc::token_is(c, lex::LexTokenLeftSquare) &&
           cc::token_peek(c, 1)->kind == lex::LexTokenLeftSquare;
}

/* most declarators have none: keep the check inline */
inline void attribute_list_parse(cc::Context *c, Attrs *a)
{
    if (cc::token_at_attribute(c) || cc::token_at_standard_attribute(c))
        cc::attribute_list_parse_slow(c, a);
}

/* no attribute at all (padding excluded) */
/* the u32 fields then the 0/1 flag bytes packed .. noinstr (attr.c asserts the layout) */
/* the typedef a declaration records (sym/field tdef, read by -Wformat): the declared type, or the
   one level below it (a function's result, an array's element, a pointer's target) when that is it */
inline uint32_t typedef_sugar_declared(cc::Context *c, uint32_t td,
                                              cc::AstQualifiedType dsty,
                                              cc::AstQualifiedType t)
{
    int k = 0;

    if (!td || cc::ast_type_unqualified(t) == cc::ast_type_unqualified(dsty))
        return td;
    k = cc::type_kind(c, t);
    if ((k == cc::AstTypeFunction || k == cc::AstTypeArray ||
         k == cc::AstTypePointer) &&
        cc::ast_type_unqualified(cc::type_at(c, t)->base) ==
            cc::ast_type_unqualified(dsty))
        return td;
    return 0;
}

inline bool attribute_is_empty(const Attrs *a)
{
    const auto *p = reinterpret_cast<const unsigned char *>(a);
    unsigned o = a->prio | a->tlsmodel | a->fmtarg | a->enable_if;

    for (size_t i = 0; i <= offsetof(Attrs, unavail); i++)
        o |= p[i];
    return !o;
}

} // namespace cc

} // extern "C++"
