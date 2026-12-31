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
#include "common/print.h"
#include "arch/wasm/features.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "common/hash.h"
#include "common/hash-table.h"
#include "port/sync.h"
#include "common/int128.h"
#include "common/format.h"
#include "common/bigint.h"
#include "frontend/atomic-builtins.h"
#include "frontend/builtin-arguments.h"
#include "frontend/builtin-bodies.h"
#include "frontend/builtin-fold.h"
#include "frontend/cplusplus/c/os-log.h"
#include "common/fail.h"
#include "common/startup.h"
#include "frontend/cplusplus/c/builtin-stubs.h"
#include "frontend/cplusplus/c/target-builtins.h"
#include "frontend/integer-builtins.h"
#include "frontend/lane-builtins.h"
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

/* a place in a heap kept in place of a pointer into it, in state that another
   unit's heap gets: 1 + the offset, and 0 for no pointer */
template <typename T> T *heap_offset_pointer(uintptr_t offset_plus_one)
{
    /* reinterpret_cast: a number, never followed as a pointer */
    return reinterpret_cast<T *>(offset_plus_one);
}
inline uintptr_t heap_offset_value(const void *coded)
{
    /* reinterpret_cast: the number heap_offset_pointer() made a pointer */
    return reinterpret_cast<uintptr_t>(coded);
}
/* the T that is at the bytes `at` of a heap */
template <typename T> T *heap_object(char *at)
{
    return static_cast<T *>(static_cast<void *>(at));
}
template <typename T> const T *heap_object(const char *at)
{
    return static_cast<const T *>(static_cast<const void *>(at));
}

/* an array of a function's own: the first Count elements in its frame, more on the heap */
template <typename T, size_t Count>
using LocalArray = common::Owned<
    common::vector<T, common::InlineAllocator<Count * sizeof(T)>>>;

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
    OpenTag *outer;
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
/* the next of the TU's 8 type-name buffers (per TU) */
struct TypeName {
    common::Buffer buffer;
    std::array<char, 4096> bytes;
};
/* the parser's and the analysis's state; what code generation is given of it is
   its base (frontend/cplusplus/c/unit.h) */
/* what an implicit conversion is for */
enum class ConversionContext : uint8_t {
    None,
    Initializer,
    Argument,
    Return,
    Assignment
};

struct Context : Unit {
    TypeName *tyb; /* tyname/tyname_sugar: 8 buffers in rotation */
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
    common::IndexedTable<pp::Ptok, 4> tk;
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
    common::unordered_set<PsabiCall, common::hash<PsabiCall>,
                          common::equal_to<PsabiCall>, HeapTableAllocator>
        psabi_calls;
    const PsabiSite *psabi_calls_seen;
    common::vector<uint32_t, HeapTableAllocator> prototype_tags;
    /* tags declared in the outermost parameter list: a definition's body sees them */ /* parameter declarations being parsed: a new tag there is -Wvisibility */
    uint32_t uv_asg;
    /* the variable an '=' being parsed assigns */ /* if/loop/switch bodies being parsed */
    common::IndexedTable<uint32_t, 64> uv;
    common::IndexedTable<uint16_t, 64> uvc;
    /* ... cnd at the declaration */ /* ... those variables */
    bool
        after_amp; /* the unary * being parsed is the operand of & (no -Wvoid-ptr-dereference) */
    /* the conversion being checked (diagnostics) */
    ConversionContext cv_what;
    uint32_t cv_loc, cv_fn, cv_arg, cv_callee;
    /* cv_callee: CC_CONVERSION_CONTEXT_ARGUMENT: the callee expression's first location */ /* CC_CONVERSION_CONTEXT_ARGUMENT: the callee's sym (0: unknown) and the argument */

    /* the types by content; a function type, whose key has its parameters, is
       in its own */
    HeapIndex type_index, function_type_index;
    uint32_t *
        ptrc; /* qty -> type index of a pointer to it (a cache, checked on use) */
    uint32_t
        ptr_lo; /* ptrc entries below are not used (1; a recorded region: its first type) */

    common::IndexedTable<uint32_t, AstTypeKindCount>
        cplx; /* _Complex <kind>: its record type (0: not made yet) */
    diag::Span *
        span; /* per node: first and last token (start locations), 0: unknown */
    NodeParentheses *
        paren; /* per node: its outermost parentheses, bytes before span.b / after span.e (0: none) */

    char *heap, *hp, *hend; /* bump allocator for everything else */
#if VCC_ASAN
    char *heap_poisoned; /* [hp, heap_poisoned) is poisoned (common/asan.h) */
#endif
    struct DeclaratorOperation
        *dops; /* declarator op stack (frontend/cplusplus/c/declarator.cpp) */
    uint32_t ndops, capdops;

    /* scopes: identifier id -> innermost binding (sym index) */
    common::IndexedTable<uint32_t *, CC_DIRECTORY_COUNT> odir, tdir, ldir;
    uint32_t *sstack; /* syms bound in open scopes */
    uint32_t nsstack;
    common::IndexedTable<uint32_t, 4096> smark;
    uint32_t depth;

    /* the function being parsed */
    uint32_t fn;        /* sym */
    uint32_t fn_labels; /* first label of this function */
    uint32_t *
        switch_cases; /* AST_NODE_CASE/AST_NODE_DEFAULT nodes of the innermost switch */
    int in_loop, in_switch, in_stmtexpr;
    int in_body;     /* parsing a builtin's C body (builtin-body.cpp) */
    bool sw_default; /* the innermost switch has a default label */
    common::vector<SwitchCase> cases; /* the open switches' case labels */
    uint32_t case_base;
    AstQualifiedType switch_ty;
    int unevaluated; /* sizeof / typeof / alignof operand */
    int cexpr;
    uint32_t
        args_rp; /* cc_builtin_arguments_parse's ')' (where it was expected, if missing) */
    uint32_t fnconv; /* nconv when the function's body began */
    int fnerr; /* errors when the function's body began: none since, its unused-variable warnings */
    common::vector<diag::Record *>
        rtq; /* clang's DiagRuntimeBehavior in a function: emitted at the body's end */
    bool has_depr_tag;
    uint32_t nnparam; /* parameters declared nonnull so far */
    common::IndexedTable<const char *, 16>
        next_k; /* cc_extension_is_enabled's cache: flag (a literal), whether it is on (this TU's options) */
    common::IndexedTable<bool, 16> next_v;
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
    common::IndexedTable<uint32_t, 64>
        pack; /* #pragma pack stack (bytes, 0: none) */
    common::IndexedTable<uint64_t, 64>
        packid; /* labels (token.c cc_pragma_pack_parse) */
    int npack;
    uint32_t visstk
        [16]; /* #pragma GCC visibility push: the visibilities (string + 1), innermost last */
    int nvis;
    /* #pragma clang attribute push: how many are open; the one whose target("...") the functions
       declared now have (the outermost that has one, as in clang; 0: none) and its features */
    int attribute_regions, target_region;
    X86Features target_region_features;
    bool ms_struct; /* #pragma ms_struct on/off/reset */
    /* #pragma STDC FP_CONTRACT and FENV_ACCESS (AstBodyFlag*): in force here; in force
       anywhere in the function so far; at each statement of it so far; and what the function's
       body gets, of the block that ended last */
    uint8_t fp_state, fp_state_seen, fp_state_throughout, fp_state_block;
    struct OpenTag *open_tags; /* the tags whose bodies are being parsed */
    /* #pragma weak and redefine_extname: waiting for key's declaration (alias: 0, or the weak alias of key) */
    common::vector<Pweak>
        pweak; /* (the done aliases, sym set, stay for the end-of-TU check) */
    /* builtin types */
    uint32_t valist_tag;
    uint32_t id_func, id_function, id_pretty, id_main;
    uint32_t
        id_ms_va_start; /* MSVC's __va_start intrinsic, which vadefs.h also declares */
    uint32_t id_int128_t, id_uint128_t, id_valist;
    common::IndexedTable<uint32_t, 4>
        id_null; /* _Nonnull _Nullable _Null_unspecified _Nullable_result */
    uint32_t func_name_sym;
    uint32_t ndiag; /* diagnostics reported */
    struct DeclarationCacheState
        *dc; /* declaration cache (declaration-cache.h), NULL: off */

    /* lazy bodies */
    LazyToken *lzt;
    uint32_t nlzt;
    LazyFunction *lzf;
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

    /* ast-builder.cpp: the location its nodes get (0: none) */
    uint32_t builder_location;
};

/* the front end's state of a unit that its public functions are given */
inline Context *context_of(Unit *unit)
{
    return static_cast<Context *>(unit);
}
inline const Context *context_of(const Unit *unit)
{
    return static_cast<const Context *>(unit);
}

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
    SnapshotNode *node;   /* the chain so far */
    SnapshotNode *target; /* stale: the node whose snapshot is the real state */
    uint64_t position;    /* where the next region must start */
    uint32_t events;      /* events consumed */
    uint32_t location_base;    /* location base of the chain's first region */
    pp::Topev open_event;      /* a region started, not ended */
    bool is_open, dead, stale; /* stale: a restore is pending */
};

void declaration_cache_begin(Context *c);
void declaration_cache_end(Context *c);
void declaration_cache_boundary_slow(Context *c);
void declaration_cache_materialize(Context *c);
void declaration_cache_kill(Context *c);
/* frontend/cplusplus/c/token.cpp: the next token, pragmas applied */
void token_fetch_out_of_line(Context *c, pp::Ptok *t);

/* at a file-scope declaration boundary (tk[0] fetched, nothing parsed of it) */
inline void declaration_cache_boundary(Context *c)
{
    DeclarationCacheState *d = c->dc;
    uint32_t n = 0;

    if (!d || d->dead) [[likely]]
        return;
    if (pp::top_events(c->p, &n) && n == d->events && !d->stale)
        return;
    declaration_cache_boundary_slow(c);
}

inline bool declaration_cache_is_stale(const Context *c)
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
void translation_unit_init(Context *c, pp::Context *p, const Options *o);
void translation_unit_free(Context *c);
Context *translation_unit_open(pp::Context *p, const Options *o);
void translation_unit_close(Context *c);

/* ---------------- types ---------------- */

struct BasicTypeLayout {
    uint8_t size, align;
};

/* ---------------- tokens ---------------- */

/* per keyword id: a keyword in gnu11, starts a type name, starts a declaration */
inline constexpr int CcKeywordClassKeyword = 1;
inline constexpr int CcKeywordClassStartsType = 2;
inline constexpr int CcKeywordClassStartsDeclaration = 4;

/* ordinary identifiers and tags; the sym's kind tells which */

/* node i of the unit */
inline Node *node_at(Unit *c, uint32_t i)
{
    return &c->nodes[i];
}
inline const Node *node_at(const Unit *c, uint32_t i)
{
    return &c->nodes[i];
}
/* a symbol's attributes, null when it has none */
inline const Attrs *symbol_attributes(const Context *c, const Sym *y)
{
    if (!y->attrs)
        return {};
    return &c->attr[y->attrs];
}
/* the type t without its qualifiers, and its kind */
inline Ctype *type_at(Unit *c, AstQualifiedType t)
{
    return &c->types.ty[ast_type_index(t)];
}
inline const Ctype *type_at(const Unit *c, AstQualifiedType t)
{
    return &c->types.ty[ast_type_index(t)];
}
inline AstTypeKind type_kind(const Unit *c, AstQualifiedType t)
{
    return type_at(c, t)->kind;
}
/* an error node: say nothing more about it */
inline bool node_is_error(const Unit *c, uint32_t n)
{
    return node_at(c, n)->flags & AstNodeFlagError;
}

/* lists: append to a temporary vector, then freeze into c->lists */
using IdList =
    common::vector<uint32_t, common::InlineAllocator<64, HeapTableAllocator>>;

/* ---------------- builtins ---------------- */

struct Builtin {
    const char *name;
    BuiltinId id;
    uint8_t flags; /* bit 0: constexpr; upper bits: library_flags */
    const char
        *sig;     /* return type then parameters; '.' variadic (see sigtype) */
    uint8_t body; /* 1: a C body is bound to the spelling (builtin-body.cpp) */
};

struct ObjectBound {
    I128 offset, whole, sub;
    AstQualifiedType storage;
};

/* a library function in Builtin::flags */
constexpr uint8_t library_flags(LibraryKind kind)
{
    return static_cast<uint8_t>(static_cast<int>(kind) << 1);
}

const Builtin *builtin_table_get();
uint32_t builtin_atomic_lock_free_build(Context *c, const Builtin *b,
                                        uint32_t loc);
uint32_t builtin_atomic_lock_free_apply(Context *c, const Builtin *b,
                                        IdList *argument_list, uint32_t loc);
uint32_t builtin_atomic_build(Context *c, const Builtin *b, uint32_t loc);
uint32_t builtin_atomic_apply(Context *c, const Builtin *b,
                              IdList *argument_list, uint32_t loc);
bool builtin_is_atomic(const Builtin *b);
void builtin_atomic_shape(const Builtin *b, int *written, int *result);
uint32_t builtin_rotate_build(Context *c, const Builtin *b, uint32_t loc);
uint32_t builtin_bit_count_generic(Context *c, BuiltinId id, uint32_t loc);
uint32_t builtin_bit_count_lower(Context *c, BuiltinId id, uint32_t x,
                                 uint32_t fb, uint32_t loc);
bool builtin_object_size_pointer_bound(Context *c, uint32_t n, ObjectBound *b,
                                       unsigned depth, unsigned mode);
uint32_t builtin_os_log_build(Context *c, BuiltinId id, uint32_t loc);
/* (`bound`: "at least " or "at most ", of a builtin that takes a range) */
void builtin_arity_check(Context *c, uint32_t loc, unsigned want,
                         const IdList *args, const char *bound = "");
AstQualifiedType builtin_signature_type(Context *c, char ch);
AstQualifiedType builtin_signature_next(Context *c, const char **s);
uint32_t builtin_stencil_row(const Builtin *b);
const Builtin *builtin_stencil_named(const char *name);
AstQualifiedType builtin_type(Context *c, const Builtin *b);
uint32_t vector_wasm_operator(Context *c, const char *name,
                              const uint32_t *values, uint32_t n,
                              AstQualifiedType vt, uint32_t loc);
uint32_t vector_saturate(Context *c, bool sub, uint32_t a, uint32_t b,
                         uint32_t loc);
bool builtin_x86_sse2_build(Context *c, const char *name, IdList *args,
                            AstQualifiedType rt, uint32_t loc, uint32_t *out);
uint32_t vector_convert_node(Context *c, AstQualifiedType rt, uint32_t a,
                             uint32_t loc);
uint32_t vector_minmax(Context *c, bool max, uint32_t a, uint32_t b,
                       uint32_t loc);
uint32_t builtin_elementwise_minmax_build(Context *c, const Builtin *b,
                                          uint32_t loc);
uint32_t vector_abs(Context *c, uint32_t arg, uint32_t loc);
uint32_t vector_reduce(Context *c, int op, uint32_t arg, uint32_t loc);
uint32_t lane_generic_build(Context *c, const char *name,
                            const uint32_t *values, uint32_t n, uint32_t loc);
uint32_t builtin_elementwise_abs_build(Context *c, const Builtin *b,
                                       uint32_t loc);
bool builtin_has_effects(Context *c, uint32_t n, bool load);
uint32_t builtin_x86_addcarry_build(Context *c, const Builtin *b,
                                    const IdList *args, uint32_t loc);
uint32_t builtin_x86_cpu_build(Context *c, const Builtin *b, IdList *args,
                               uint32_t loc);
uint32_t builtin_x86_pcmpstr_build(Context *c, const Builtin *b, IdList *args,
                                   AstQualifiedType rt, uint32_t loc);
uint32_t builtin_x86_instruction_build(Context *c, const Builtin *b,
                                       IdList *args, AstQualifiedType rt,
                                       uint32_t loc);
bool builtin_is_noreturn(const Context *c, const Node *x);
uint32_t builtin_wasm_function_test_build(Context *c, IdList *args,
                                          AstQualifiedType rt, uint32_t loc);
uint32_t builtin_wasm_build(Context *c, const Builtin *b, IdList *args,
                            AstQualifiedType rt, uint32_t loc);
uint32_t builtin_x86_stencil_build(Context *c, const Builtin *b, IdList *args,
                                   AstQualifiedType rt, uint32_t loc);
uint32_t builtin_x86_simd_build(Context *c, const Builtin *b, IdList *args,
                                AstQualifiedType rt, uint32_t loc);
uint32_t lowering_local_new(Context *c, IdList *body, AstQualifiedType t,
                            uint32_t init, uint32_t loc);
void lowering_statement_append(Context *c, IdList *body, uint32_t n,
                               uint32_t loc);
uint32_t builtin_vector_lane(Context *c, uint32_t v, AstQualifiedType et,
                             unsigned i, uint32_t loc);

/* implicit conversion of an rvalue (already decayed) to type to */

/* ---------------- declaration specifiers ---------------- */

struct DeclarationSpecifiers {
    AstQualifiedType ty;
    AstStorageClass sc;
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
    common::vector<Field> fs;
    common::vector<uint32_t> fa; /* aligned() per member */
    common::vector<uint8_t> fp;  /* packed per member */
    uint32_t n{};                /* the members on the stack */
};

/* ---------------- across files ---------------- */

/* tu.c */
void *heap_allocate(Context *c, size_t n);
void psabi_site_note(Context *c, PsabiSiteKind kind, uint32_t key,
                     uint32_t loc);
/* diag.c */
/* the groups of clang's warnings that several files name */
inline constexpr std::array<const char *, 2> warning_group_all = {"all",
                                                                  "most"};
inline constexpr std::array<const char *, 1> warning_group_conversion = {
    "conversion"};
inline constexpr std::array<const char *, 2> warning_group_gnu = {"gnu",
                                                                  "pedantic"};
inline constexpr std::array<const char *, 1> warning_group_pedantic = {
    "pedantic"};
void report_error_limit(Context *c);
void diag(Context *c, uint32_t loc, const char *what, const char *fmt,
          va_list ap);
VFORMAT(3, 4) void report_error(Context *c, uint32_t loc, const char *fmt, ...);
VFORMAT(3, 4)
VNORETURN void report_fatal(Context *c, uint32_t loc, const char *fmt, ...);
VFORMAT(6, 7)
void report(Context *c, const char *what, uint32_t loc, diag::Spans r,
            diag::Fixits fx, const char *fmt, ...);
VFORMAT(3, 4) void report_note(Context *c, uint32_t loc, const char *fmt, ...);
bool extension_enabled_slow(Context *c, const char *flag,
                            diag::WarningGroups groups);
/* is extension warning flag (one of diag.c's cc_extension_flags) on: one test in the common case */
inline bool extension_is_enabled(Context *c, const char *flag,
                                 diag::WarningGroups groups)
{
    if ((c->ext_off > 0) && !*c->nenable) [[likely]]
        return false;
    if (c->in_extension) /* (GCC manual, Alternate Keywords) */
        return false;
    return extension_enabled_slow(c, flag, groups);
}
VFORMAT(5, 6)
void report_extension(Context *c, const char *flag, diag::WarningGroups groups,
                      uint32_t loc, const char *fmt, ...);
/* the context, for a report_extension at a token spelled `spelling` (from a macro: the caret at the invocation, the
   notes at the body) */
inline Context *at_token(Context *c, const char *spelling)
{
    c->dms = spelling;
    return c;
}
void report_flag_error(Context *c, const char *flag, diag::WarningGroups groups,
                       uint32_t loc, diag::Spans r, const char *fmt, ...)
    VFORMAT(6, 7);
VFORMAT(6, 7)
diag::Record *report_warning_begin(Context *c, const char *flag, bool on,
                                   diag::WarningGroups groups, uint32_t loc,
                                   const char *fmt, ...);
void report_runtime_defer(Context *c, const char *flag,
                          diag::WarningGroups groups, uint32_t loc,
                          diag::Spans r, std::string_view macro_token,
                          const char *fmt, ...) VFORMAT(7, 8);
void report_runtime_flush(Context *c);
void report_runtime(Context *c, diag::Record *d);
void unused_value_check(Context *c, uint32_t e, bool comma);
bool unused_comparison_check(Context *c, uint32_t e);
void unused_set_only_check(Context *c, uint32_t e);
VFORMAT(8, 9)
bool report_warning(Context *c, const char *flag, bool on,
                    diag::WarningGroups groups, uint32_t loc, diag::Spans r,
                    diag::Fixits fx, const char *fmt, ...);
const char *identifier_name(uint32_t id, int *len);
int identifier_length(uint32_t id);
const char *identifier_string(uint32_t id);
/* ... of a keyword, whose number is its identifier */
inline std::string_view identifier_text(uint32_t id)
{
    return {identifier_string(id), static_cast<size_t>(identifier_length(id))};
}
inline int identifier_length(int keyword)
{
    return identifier_length(static_cast<uint32_t>(keyword));
}
inline const char *identifier_string(int keyword)
{
    return identifier_string(static_cast<uint32_t>(keyword));
}
/* type.c */
extern const common::IndexedTable<BasicTypeLayout, AstBasicTypeCount>
    basic_types;
inline bool type_kind_is_integer(AstTypeKind k);
inline bool type_kind_is_float(AstTypeKind k);
bool type_is_integer(Context *c, AstQualifiedType t);
bool type_is_bitint(Context *c, AstQualifiedType t);
uint32_t bitint_float_cast_build(Context *, uint32_t, AstQualifiedType);
uint32_t builtin_bit_count_bitint(Context *, BuiltinId, uint32_t, uint32_t,
                                  unsigned, uint32_t);
bool bitint_conversion_is_exact(Context *, const Value *, AstQualifiedType,
                                AstQualifiedType);
void bitint_value_format(Context *c, const Value *v, AstQualifiedType from,
                         common::Buffer *out);
uint32_t bitint_node_new_words(Context *, const uint32_t *, AstQualifiedType,
                               uint32_t);
uint32_t bitint_node_new_integer(Context *, I128, AstQualifiedType, uint32_t);
uint32_t bitint_literal_parse(Context *, const char *, size_t, unsigned, bool,
                              uint32_t);
bool bitint_read_eval(Context *, uint32_t, Value *);
bool bitint_value_is_nonzero(Context *, const Value *);
uint32_t bitint_node_fold(Context *, uint32_t);

bool type_is_float(Context *c, AstQualifiedType t);
bool type_is_arithmetic(Context *c, AstQualifiedType t);
bool type_is_pointer(Context *c, AstQualifiedType t);
bool type_is_scalar(Context *c, AstQualifiedType t);
bool type_is_void(Context *c, AstQualifiedType t);
bool type_is_array(Context *c, AstQualifiedType t);
bool type_is_function(Context *c, AstQualifiedType t);
bool type_is_record(Context *c, AstQualifiedType t);
bool type_is_vector(Context *c, AstQualifiedType t);
bool type_is_bool_vector(Context *c, AstQualifiedType t);
bool type_is_complex(Context *c, AstQualifiedType t);
bool type_is_initializer_aggregate(Context *c, AstQualifiedType t);
AstQualifiedType canon(Context *c, AstQualifiedType t);
bool type_is_signed(Context *c, AstQualifiedType t);
uint32_t type_hash(const Ctype *t);
/* whether the function type x is this one */
uint32_t type_intern(Context *c, const Ctype *t);
uint32_t type_new(Context *c, AstTypeKind kind);
AstQualifiedType type_bitint(Context *c, unsigned bits, bool unsign);
unsigned type_integer_bits(Context *c, AstQualifiedType t);
AstQualifiedType type_pointer(Context *c, AstQualifiedType base);
AstQualifiedType type_array(Context *c, AstQualifiedType elem, uint64_t n,
                            int flags);
uint64_t type_array_length(Context *c, AstQualifiedType t);
AstQualifiedType type_vla(Context *c, AstQualifiedType elem, uint32_t sizenode);
AstQualifiedType type_qualify(Context *c, AstQualifiedType t, int q);
AstQualifiedType type_function(Context *c, AstQualifiedType ret,
                               const AstQualifiedType *par, uint32_t n,
                               int flags); /* flags: TF_*, | FunctionAbi << 8 */
AstQualifiedType function_abi_type(Context *c, AstQualifiedType t,
                                   FunctionAbi conv);
/* WebAssembly's __externref_t */
AstQualifiedType type_externref(Context *c);
bool type_is_externref(Context *c, AstQualifiedType t);
AstQualifiedType type_vector(Context *c, AstQualifiedType elem, uint32_t size);
AstQualifiedType type_aligned(Context *c, AstQualifiedType t, uint32_t align);
AstQualifiedType type_atomic_of(Context *c, AstQualifiedType t);
AstQualifiedType type_atomic(Context *c, AstQualifiedType t, uint32_t loc);
inline AstQualifiedType type_unatomic(Context *c, AstQualifiedType t);
uint64_t type_size(Context *c, AstQualifiedType t);
uint64_t pointer_element_size(Context *c, AstQualifiedType ptr);
uint32_t type_alignment(Context *c, AstQualifiedType t);
bool type_complete(Context *c, AstQualifiedType t);
int type_rank(Context *c, AstQualifiedType t);
AstQualifiedType type_basic(AstTypeKind k);
AstQualifiedType type_unsigned(Context *c, AstQualifiedType t);
AstQualifiedType type_vector_mask(Context *c, AstQualifiedType v);
AstQualifiedType type_promote(Context *c, AstQualifiedType t);
AstQualifiedType type_arithmetic_conversion(Context *c, AstQualifiedType a,
                                            AstQualifiedType b);
bool type_is_compatible(Context *c, AstQualifiedType a, AstQualifiedType b);
AstQualifiedType type_composite(Context *c, AstQualifiedType a,
                                AstQualifiedType b);
/* record-layout.c */
void layout_record(Context *c, Tag *r, const uint32_t *fa = {},
                   const uint8_t *fp = {});
/* token.c */
extern std::array<uint8_t, KwEnd> keyword_class;
/* identifier id -> the keyword it is in this TU (0: none): C23 spellings map to the
 * GNU ones (bool -> _Bool...), so only -std=c23/gnu23 TUs see them (cc_translation_unit_run sets it) */
extern thread_local constinit const uint16_t *keyword_map;
extern std::array<uint16_t, KwEnd> keyword_map_gnu, keyword_map_c23,
    keyword_map_iso, keyword_map_gnu89, keyword_map_c89;
void keyword_table_init();
inline int token_keyword(const pp::Ptok *t);
VNOINLINE void token_fetch_directive(Context *c, pp::Ptok *t);
VNOINLINE void token_fetch_lazy(Context *c, pp::Ptok *t);
inline VALWAYS_INLINE void token_fetch(Context *c, pp::Ptok *t);
inline pp::Ptok *tok(Context *c);
inline bool token_is_nullability(const Context *c, const pp::Ptok *t);
pp::Ptok *token_peek(Context *c, int k);
VNOINLINE void token_next_shift(Context *c);
inline VALWAYS_INLINE void next(Context *c);
inline bool token_is(Context *c, int kind);
inline bool token_is_keyword(Context *c, int kw);
inline VALWAYS_INLINE bool token_accept(Context *c, int kind);
const char *token_spelling(const pp::Ptok *t, char *buf, size_t cap);
VNOINLINE VCOLD VNORETURN void token_expect_fail(Context *c, const char *what);
VNOINLINE VCOLD VNORETURN void token_expect_left_paren_fail(Context *c,
                                                            const char *kw);
VNOINLINE VCOLD VNORETURN void token_expect_here_fail(Context *c,
                                                      const char *what);
/* diag.c: parser recovery.  A recovery point in a block, a struct body or at file
   scope: a parse error (fatal, a failed expect) reports, jumps back to the innermost
   one, which restores the parser's state and skips to the end of the statement or
   declaration (GCC's c_parser_skip_to_end_of_block_or_statement); parsing goes on.
   One _setjmp per block, none per statement.  CC_RECOVERY_ARM is true after a jump. */
struct RecoveryPoint {
    jmp_buf jb;
    RecoveryPoint *prev;
    uint32_t depth, ndops, ncase, case_base, dead, fn, constexpr_init;
    int in_loop, in_switch, in_stmtexpr, unevaluated, in_struct, ibr, in_tyname,
        in_extension;
    uint32_t *switch_cases;
    AstQualifiedType switch_ty;
    bool sw_default, has_pend, for_head;
    uint32_t
        again; /* the token of the last recovery: an error there again skips it */
    uint8_t fp_state;
    OpenTag *open_tags;
};
void recovery_save(Context *c, RecoveryPoint *r);
void recovery_skip_statement(Context *c, bool top);
void recovery_skip_semicolon(Context *c);
VNORETURN void recovery_jump(Context *c);
VNOINLINE VCOLD void recovery_expect_match_fail(Context *c, int kind,
                                                uint32_t open);
void recovery_skip_close(Context *c, int kind);
inline VALWAYS_INLINE void token_expect_match(Context *c, int k, uint32_t open);
enum class RecoveryPlace : uint8_t { Block, TopLevel, ForHead };
void recovery_restore(Context *c, RecoveryPoint *r, RecoveryPlace mode);
inline void recovery_pop(Context *c, const RecoveryPoint *r)
{
    c->rec = r->prev;
}
inline VALWAYS_INLINE void token_expect(Context *c, int kind, const char *what);
bool token_expect_semicolon(Context *c, const char *after);
bool token_is_not_expression_start(Context *c, const pp::Ptok *t);
bool declaration_comma_typo(Context *c);
void pragma_parse(Context *c, const pp::Ptok *t);
/* scope.c, node.c, typo-correction.c, unused-declaration.c */
uint32_t *scope_slot(Context *c, uint32_t **dir, uint32_t id);
inline uint32_t scope_get(uint32_t **dir, uint32_t id);
void scope_open(Context *c);
void scope_close(Context *c);
void scope_close_prototype(Context *c);
void scope_prototype_bindings_save(Context *c, uint32_t s);
void unused_statics_report(Context *c);
void unused_typedefs_report(Context *c);
void lint_naming_report(Context *c); /* naming-lint.c: v++ --lint */
uint32_t symbol_new(Context *c, AstSymbolKind kind, uint32_t name,
                    AstQualifiedType ty, uint32_t loc);
void symbol_bind(Context *c, uint32_t s);
uint32_t symbol_lookup(Context *c, uint32_t id);
uint32_t tag_lookup(Context *c, uint32_t id);
inline VALWAYS_INLINE bool symbol_is_typedef_identifier(Context *c,
                                                        uint32_t id);
inline constexpr int CcTypoKeywordsType = 1;
/* keywords offered as typo corrections */
inline constexpr int CcTypoKeywordsStatement = 2;
uint32_t undeclared_report(Context *c, const char *msg, uint32_t id,
                           uint32_t loc, bool types, int kws, uint32_t *kw);
uint32_t typo_keyword_find(Context *c, uint32_t id, int kws);
bool token_is_typedef_name(Context *c, const pp::Ptok *t);
uint32_t node_new(Context *c, AstNodeKind op, AstQualifiedType ty,
                  uint32_t loc);
inline void node_span_set(Context *c, uint32_t n, uint32_t b);
diag::Span node_range(Context *c, uint32_t n);
/* musttail.cpp */
void musttail_attribute_note(Context *c, const Attrs *a);
void musttail_return_check(Context *c, uint32_t e, uint32_t loc,
                           uint32_t attribute_loc);
diag::Span node_range_bare(Context *c,
                           uint32_t n); /* without the parentheses */
void report_forward_note(Context *c, AstQualifiedType t);
uint32_t node_new_operands(Context *c, AstNodeKind op, AstQualifiedType ty,
                           uint32_t loc, uint32_t a, uint32_t b);
void id_list_init(Context *c, IdList *v);
void id_list_append(IdList *v, uint32_t x);
uint32_t id_list_freeze(Context *c, const IdList *v);
uint32_t node_integer_new(Context *c, I128 v, AstQualifiedType ty,
                          uint32_t loc);
uint32_t node_error_new(Context *c, uint32_t loc);
/* rustc's delay_bug: code that goes quiet because an error was
   reported (an error node, an invalid declaration) says so; a TU that ends
   with no error reports "internal error" instead of compiling wrongly */
VNOINLINE VCOLD void report_delayed_bug(Context *c, uint32_t loc,
                                        const char *what);
void report_delayed_bug_check(Context *c);
uint32_t node_float_new(Context *c, double v, AstQualifiedType ty,
                        uint32_t loc);
uint32_t node_float128_new(Context *c, U128 q, AstQualifiedType ty,
                           uint32_t loc);
void unused_variables_report(Context *c, uint32_t m);
/* literal.c */
uint32_t literal_number_parse(Context *c, const pp::Ptok *t);
bool token_kind_is_string(int k);
uint32_t literal_string_parse(Context *c);
uint32_t literal_string_build(Context *c,
                              common::VspanRange<const pp::Ptok> tokens,
                              uint32_t loc);
uint32_t literal_character_build(Context *c);
I128 literal_character_value(Context *c, const pp::Ptok *t,
                             AstQualifiedType *ty);
/* constant-eval.c, object-representation.c */
I128 constant_truncate(Context *c, I128 v, AstQualifiedType t);
bool report_runtime_is_quiet(const Context *c);
void format_i128(char *b, size_t n, I128 v);
const Field *node_member_field(Context *c, const Node *x);
int count_leading_zeros_128(U128 x, unsigned bits);
bool constant_eval(Context *c, uint32_t n, Value *v);
/* the format of the floating type t */
common::FloatFormat constant_float_format(Context *c, AstQualifiedType t);
/* a number in binary128 */
U128 constant_float128_get(const Value *v, bool sgn);
bool library_string_fold(Context *c, int op, const Node *x, Value *v);
bool constant_number_convert(Context *c, Value *v, AstQualifiedType from,
                             AstQualifiedType to);
uint32_t bit_cast_build(Context *c, uint32_t loc);
bool bit_cast_value(Context *c, uint32_t n, Value *v);
bool bit_cast_is_constant(Context *c, uint32_t n);
bool bit_cast_vector_is_constant(Context *c, uint32_t n);
bool expression_is_null_pointer_constant(Context *c, uint32_t n);
bool constant_integer(Context *c, uint32_t n, I128 *out);
/* conversion.c, conversion-warnings.c, array-bounds.c */
uint32_t cast_insert(Context *c, uint32_t n, AstQualifiedType to,
                     AstCastKind kind);
VNOINLINE uint32_t conversion_decay_slow(Context *c, uint32_t n,
                                         AstQualifiedType t, AstTypeKind k);
inline uint32_t conversion_decay(Context *c, uint32_t n);
const Field *node_bitfield(Context *c, uint32_t n);
void conversion_bitfield_constant_check(Context *c, const Field *f, uint32_t v,
                                        uint32_t op);
bool constexpr_initializer_is_ok(Context *c, uint32_t n);
void constexpr_conversion_check(Context *c, uint32_t n, AstQualifiedType to);
bool constexpr_type_is_valid(Context *c, AstQualifiedType t);
bool initializer_static_is_ok(Context *c, AstQualifiedType ty, uint32_t init,
                              uint32_t *bad);
void deprecated_use_report(Context *c, uint32_t loc, uint32_t name,
                           const Attrs *a, uint32_t dloc);
void tag_deprecate(Context *c, uint32_t ti, const Attrs *a);
uint32_t attribute_new(Context *c, const Attrs *a);
void unused_result_check(Context *c, uint32_t e, bool last);
uint32_t expression_location(Context *c, uint32_t n);
AstQualifiedType node_promoted_type(Context *c, uint32_t n);
AstCastKind conversion_cast_kind(Context *c, AstQualifiedType from,
                                 AstQualifiedType to, uint32_t n);
bool conversion_is_union_target(Context *c, AstQualifiedType u, uint32_t n);
bool expression_has_side_effects(Context *c, uint32_t n);
uint32_t conversion_apply_as(Context *c, uint32_t n, AstQualifiedType to,
                             ConversionContext what, uint32_t loc);
VNOINLINE uint32_t conversion_apply_slow(Context *c, uint32_t n,
                                         AstQualifiedType to);
void array_bounds_warn(Context *c, uint32_t n, bool addr);
inline uint32_t conversion_apply(Context *c, uint32_t n, AstQualifiedType to);
uint32_t node_rvalue(Context *c, uint32_t n);
void node_require_scalar(Context *c, uint32_t n, const char *what);
bool node_require_lvalue(Context *c, uint32_t n, uint32_t loc);
uint32_t node_binary_new(Context *c, int op, AstQualifiedType ty, uint32_t a,
                         uint32_t b, uint32_t loc);
void conversion_invalid_report(Context *c, uint32_t n, AstQualifiedType to);
uint32_t conversion_check(Context *c, uint32_t n, AstQualifiedType to);
void conversion_constant_check(Context *c, uint32_t n, AstQualifiedType to);
const char *type_array_name(Context *c, AstQualifiedType t);
/* complex.c, lowering.c */
AstQualifiedType complex_element_type(Context *c, AstQualifiedType t);
AstQualifiedType type_complex(Context *c, AstQualifiedType et);
uint32_t complex_node_new(Context *c, AstQualifiedType t, uint32_t re,
                          uint32_t im, uint32_t loc);
uint32_t lowering_zero(Context *c, AstQualifiedType t, uint32_t loc);
uint32_t lowering_once(Context *c, uint32_t n, uint32_t *pre);
uint32_t lowering_save(Context *c, uint32_t n, uint32_t *pre);
uint32_t lowering_sequence(Context *c, uint32_t pre, uint32_t n);
uint32_t complex_part(Context *c, uint32_t n, int k);
uint32_t complex_convert(Context *c, uint32_t n, AstQualifiedType t);
uint32_t complex_to_bool(Context *c, uint32_t n);
uint32_t condition_scalar(Context *c, uint32_t n, const char *what);
uint32_t neg(Context *c, uint32_t n);
void operands_invalid_report(Context *c, int op, uint32_t l, uint32_t r,
                             uint32_t loc);
const char *punctuator_spelling(int k);
uint32_t complex_binary(Context *c, int op, uint32_t l, uint32_t r,
                        uint32_t loc, bool in_place = false);
uint32_t atomic_wide_lock_free_runtime_build(Context *c, IdList *args,
                                             uint32_t loc);
bool atomic_wide_type_is_wide(Context *c, AstQualifiedType t);
uint32_t atomic_wide_load_build(Context *c, uint32_t n);
uint32_t atomic_wide_assignment_build(Context *c, uint32_t lhs, uint32_t rhs,
                                      int op, bool post, uint32_t loc);
uint32_t atomic_wide_builtin_build(Context *c, BuiltinId id, AstQualifiedType t,
                                   const IdList *input, uint32_t loc);
uint32_t complex_increment(Context *c, uint32_t n, AstNodeKind op,
                           uint32_t loc);
uint32_t complex_unary(Context *c, int op, uint32_t n, uint32_t loc);
bool lowering_is_pure(Context *c, uint32_t n, int d);
/* expression.c */
uint32_t binary_build(Context *c, int op, uint32_t l, uint32_t r, uint32_t loc);
uint32_t assignment_build(Context *c, int op, uint32_t l, uint32_t r,
                          uint32_t loc);
uint32_t conditional_build(Context *c, uint32_t cond, uint32_t a, uint32_t b,
                           uint32_t loc);
int member_find(Context *c, uint32_t ti, uint32_t name, uint32_t *path,
                int depth);
uint32_t member(Context *c, uint32_t base, uint32_t name, uint32_t loc);
uint32_t dereference_build(Context *c, uint32_t p, uint32_t loc);
uint32_t address_of_build(Context *c, uint32_t n, uint32_t loc);
/* builtin.c */
void builtin_table_init();
const Builtin *builtin_lookup(uint32_t id);
int builtin_is_known(const char *n);
bool builtin_stub_known(Context *c, uint32_t id);
bool builtin_stub_named(std::string_view whole, unsigned target);
bool builtin_fold(Context *c, const Node *x, Value *v);
bool builtin_is_pure(BuiltinId id);
uint32_t builtin_arguments_parse(Context *c, IdList *args);
/* builtin-body.cpp: builtins written as C over other builtins */
const frontend::BodyBinding *builtin_body_find(const Context *c,
                                               const Builtin *b);
/* `text`, one expression over the arguments' names; a constant stays one
   unless the text needs an object of it (an asm's operand) */
struct BodyArgument {
    const char *name;
    uint32_t value;
    bool is_operand;
};
uint32_t body_call_build(Context *c, const char *text,
                         common::VspanRange<const BodyArgument> args,
                         AstQualifiedType result, uint32_t loc);
bool constant_argument_check(Context *c, const Builtin *b, uint32_t at,
                             uint32_t argument, bool written, uint32_t loc);
/* builtins-float.cpp */
AstQualifiedType library_float128_type(Context *c, uint32_t id);
uint32_t builtin_sized_float_build(Context *c, uint32_t id, uint32_t loc);
/* builtins-masked.cpp */
/* the lanes of a vector type */
uint32_t vector_lanes(Context *c, AstQualifiedType t);
uint32_t builtin_masked_build(Context *c, const Builtin *b, uint32_t loc);
/* builtins-dump.cpp */
uint32_t builtin_dump_struct_build(Context *c, uint32_t loc);
/* builtins-pointer.cpp */
uint32_t builtin_align_build(Context *c, const Builtin *b, uint32_t loc);
uint32_t builtin_object_pointer_build(Context *c, const Builtin *b,
                                      uint32_t loc);
uint32_t builtin_alloca_aligned_build(Context *c, const Builtin *b,
                                      const uint32_t *args, uint32_t loc);
uint32_t type_object_alignment(Context *c, uint32_t e);
uint32_t builtin_abs_build(Context *c, const char *name, size_t length,
                           uint32_t arg, uint32_t loc);
/* a call of the library function the builtin `name` names, with its
   arguments converted to the parameters' types */
uint32_t library_call_build(Context *c, const char *name,
                            common::VspanRange<const uint32_t> args,
                            uint32_t loc);
/* clang: with Microsoft's extensions _alloca is __builtin_alloca, declared
   (<malloc.h>) or not, -fno-builtin too */
bool is_microsoft_alloca(const Context *c, uint32_t id);
/* void *(size_t), or without a prototype */
bool has_type_of_alloca(Context *c, AstQualifiedType t);
uint32_t library_forward_build(Context *c, const char *name, size_t length,
                               AstQualifiedType result, const uint32_t *args,
                               uint32_t n, uint32_t loc);
uint32_t x86_pcmpstr_body_build(Context *c, unsigned kind, unsigned imm,
                                const uint32_t *args, AstQualifiedType result,
                                uint32_t loc);
uint32_t lanes_body_build(Context *c, const frontend::LaneBuiltin &row,
                          common::VspanRange<const uint32_t> args,
                          AstQualifiedType result, uint32_t loc);
uint32_t arm_rsr_body_build(Context *c, uint32_t arg, AstQualifiedType result,
                            uint32_t loc);
uint32_t flt_rounds_body_build(Context *c, AstQualifiedType result,
                               uint32_t loc);
uint32_t thread_pointer_body_build(Context *c, AstQualifiedType result,
                                   uint32_t loc);
uint32_t cycle_counter_body_build(Context *c, AstQualifiedType result,
                                  uint32_t loc);
uint32_t builtin_isfpclass_build(Context *c, const Builtin *b,
                                 const uint32_t *argv, uint32_t loc);
uint32_t builtin_library_call_build(Context *c, const Builtin *b,
                                    AstQualifiedType ft, AstQualifiedType rt,
                                    IdList *args, uint32_t loc);
int x86_header_body_params(const char *name, size_t length);
uint32_t x86_header_call_build(Context *c, const char *name, size_t length,
                               const uint32_t *args, uint32_t n, uint32_t loc);
uint32_t builtin_body_apply(Context *c, const frontend::BodyBinding *k,
                            const Builtin *b, const uint32_t *args, uint32_t n,
                            uint32_t loc);
unsigned builtin_body_arity(const frontend::BodyBinding *k);
uint32_t builtin_pointer_argument(Context *c, uint32_t a,
                                  AstQualifiedType pointee, uint32_t index,
                                  uint32_t loc);
uint32_t fpclassify_build(Context *c, const uint32_t *v, uint32_t loc);
uint32_t builtin_node_new(Context *c, BuiltinId id, AstQualifiedType ty,
                          uint32_t loc, const IdList *args);
uint32_t builtin_vector_build(Context *c, bool shuffle, uint32_t loc);
uint32_t builtin_offsetof_build(Context *c, uint32_t loc);
uint32_t builtin_fast_math_build(Context *c, const char *name, size_t len,
                                 AstQualifiedType ft, const IdList *args,
                                 uint32_t loc);
uint32_t builtin_fp_sign_build(Context *c, const char *name, size_t len,
                               AstQualifiedType ft, const IdList *args,
                               uint32_t loc);
uint32_t builtin_narrow_math_build(Context *c, const char *name, size_t len,
                                   uint32_t arg, uint32_t loc);
uint32_t builtin_call_build(Context *c, const Builtin *b, uint32_t loc);
uint32_t builtin_math_call_build(Context *c, const Builtin *b, uint32_t loc,
                                 bool *handled);
/* expression.c, call.c */
uint32_t parenthesized_parse(Context *c, uint32_t loc);
uint32_t primary_postfix_parse(Context *c, uint32_t begin);
VNOINLINE uint32_t postfix_operators_parse(Context *c, uint32_t n);
inline uint32_t postfix_parse(Context *c, uint32_t n);
VNOINLINE uint32_t overload_pick(Context *c, uint32_t head, const IdList *args,
                                 uint32_t loc);
VNOINLINE uint32_t call(Context *c, uint32_t fn, uint32_t loc);
/* expression-parse.c, expression-warnings.c */
uint32_t vla_bounds_capture(Context *c, AstQualifiedType ty, uint32_t first,
                            uint32_t value, uint32_t loc);
uint32_t cast_expression_parse(Context *c);
uint32_t conditional_parse(Context *c);
uint32_t assignment_parse(Context *c);
uint32_t expr(Context *c);
bool constant_expression_parse(Context *c, I128 *v, uint32_t *np = {});
void expression_runtime_warn(Context *c, int op, uint32_t l, uint32_t r,
                             uint32_t loc);
uint32_t node_without_implicit(Context *c, uint32_t n);
bool expression_is_same_reference(Context *c, uint32_t a, uint32_t b,
                                  int depth);
VCOLD VNOINLINE void expression_self_compare_warn(Context *c, int op,
                                                  uint32_t l, uint32_t r,
                                                  uint32_t loc);
VCOLD VNOINLINE void expression_null_compare_warn(Context *c, int op,
                                                  uint32_t x, uint32_t nul);
VCOLD VNOINLINE void expression_range_compare_warn(Context *c, uint32_t n,
                                                   int nk, uint32_t loc);
void expression_logical_constant_check(Context *c, int op, uint32_t l,
                                       uint32_t r, uint32_t loc);
void expression_overflow_warn(Context *c, int op, uint32_t n, uint32_t loc,
                              uint32_t sub0, uint32_t sub1);
void expression_self_assign_warn(Context *c, uint32_t l, uint32_t r,
                                 uint32_t loc);
/* attr.c */
void attribute_table_init();
uint32_t token_skip_balanced(Context *c);
uint32_t attribute_string_parse(Context *c, uint32_t attr);
/* Void: no kind of that mode */
AstTypeKind attribute_mode_kind(Context *c, uint32_t id, bool sgn);
inline bool token_at_attribute(Context *c);
inline bool token_at_standard_attribute(Context *c);
VNOINLINE void attribute_list_parse_slow(Context *c, Attrs *a);
inline void attribute_list_parse(Context *c, Attrs *a);
inline bool attribute_is_empty(const Attrs *a);
/* the data model: LP64, but ILP32 for wasm32 (long and pointers 4 bytes) and
   LLP64 for Windows (long 4 bytes, pointers 8: size_t is unsigned long long) */
inline bool target_is_ilp32(const Unit *c)
{
    return c->o->target == pp::PpWasm32;
}
inline bool target_is_llp64(const Unit *c)
{
    return pp::target_is_windows(c->o->target);
}
inline bool long_is_4_bytes(const Unit *c)
{
    return target_is_ilp32(c) || target_is_llp64(c);
}
inline uint32_t pointer_size(const Unit *c)
{
    return target_is_ilp32(c) ? 4 : 8;
}
/* WebAssembly, either width */
inline bool target_is_wasm(const Unit *c)
{
    return pp::target_is_wasm(c->o->target);
}
/* the 64-bit integer type: long, or long long where long is 32 bits */
inline AstTypeKind integer_64_kind(const Unit *c, bool is_unsigned)
{
    if (long_is_4_bytes(c))
        return is_unsigned ? AstTypeKind::UnsignedLongLong
                           : AstTypeKind::LongLong;
    return is_unsigned ? AstTypeKind::UnsignedLong : AstTypeKind::Long;
}
/* the integer type as wide as a pointer (intptr_t; size_t and ptrdiff_t are c->t_size, c->t_ptrdiff) */
inline AstTypeKind integer_pointer_kind(const Unit *c, bool is_unsigned)
{
    if (target_is_llp64(c))
        return is_unsigned ? AstTypeKind::UnsignedLongLong
                           : AstTypeKind::LongLong;
    return is_unsigned ? AstTypeKind::UnsignedLong : AstTypeKind::Long;
}
/* the x86-64 CPU (x86-64 Linux or Windows x64): builtins, target attributes, x87 long double */
inline bool target_is_x86_64(const Unit *c)
{
    return pp::target_is_x86_64(c->o->target);
}
/* Windows x64 (MinGW-w64): the OS and its ABI defaults (ms_abi, MS bit-fields, va_list char *) */
inline bool target_is_windows(const Unit *c)
{
    return pp::target_is_windows(c->o->target);
}
void attribute_merge(Attrs *to, const Attrs *from);
/* flow.c: reach.c */
struct ReachState {
    Context *c;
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
int reach_condition_constant(ReachState *f, uint32_t n);
bool reach_is_noreturn(ReachState *f, uint32_t e);
bool reach_case_matches(ReachState *f, uint32_t n, I128 v);
bool reach_has_default(ReachState *f, uint32_t n);
int reach_body_falls_off(Context *c, uint32_t body, uint32_t first_label);
void uninitialized_check(Context *c, uint32_t body, uint32_t first_label);
/* fmt.c */
uint32_t format_check_attribute(Context *c, uint32_t fs);
uint32_t typedef_sugar_expression(Context *c, uint32_t n);
void format_check(Context *c, uint32_t fs, const uint32_t *args,
                  const AstQualifiedType *aty, const uint32_t *atd,
                  uint32_t nargs);
void typo_c23_word_help(Context *c, diag::Record *d, uint32_t id);
uint32_t asm_label_parse(Context *c, Attrs *a);
bool asm_register_name_is_known(Context *c, const char *s);
uint32_t asm_register_word(Context *c, uint32_t word);
void x86_target_attribute_parse(Context *c, Attrs *a, uint32_t str,
                                uint32_t loc);
/* declspec.c */
void declaration_specifiers_unknown_type_report(Context *c,
                                                DeclarationSpecifiers *ds,
                                                bool allow_sc);
bool token_is_type_start(Context *c, const pp::Ptok *t);
bool token_is_declaration_start(Context *c, const pp::Ptok *t);
uint32_t tag_new(Context *c, AstTypeKind kind, uint32_t name, uint32_t loc);
void static_assert_parse(Context *c);
bool declaration_specifiers_parse(Context *c, DeclarationSpecifiers *ds,
                                  bool allow_sc);
/* declarator.c */
void declarator_parse(Context *c, Declarator *d, bool abstract_ok,
                      uint32_t *first, uint32_t *nops);
AstQualifiedType declarator_vector_attribute_apply(Context *c,
                                                   AstQualifiedType t,
                                                   uint32_t size, uint32_t loc);
AstQualifiedType declarator_apply(Context *c, AstQualifiedType t,
                                  uint32_t first, uint32_t nops);
AstQualifiedType type_name_parse(Context *c);
/* record-parse.c */
extern thread_local constinit RecordScratch record_scratch_thread;
VNOINLINE void record_body_parse(Context *c, uint32_t ti);
void enum_body_parse(Context *c, uint32_t ti, Attrs *after, uint32_t loc);
/* init.c */
uint32_t initializer_parse(Context *c, AstQualifiedType *ty, bool st);
/* decl.c */
void attribute_apply_symbol(Context *c, Sym *s, const Attrs *a);
uint32_t library_builtin_declare(Context *c, uint32_t id, uint32_t loc);
bool library_builtin_is_known(const char *n);
const char *library_builtin_signature(const char *n);
const char *library_builtin_symbol(const char *n, size_t length);
/* mangle.c */
void mangle_overload_name_set(Context *c, uint32_t s);
/* decl.c */
uint32_t symbol_file_scope_find(Context *c, uint32_t name);
void pragma_weak_parse(Context *c, const char *s, const char *e,
                       const char *base, uint32_t loc, bool renames);
void pragma_weak_declared(Context *c, uint32_t s);
const char *conversion_char_signedness(Context *c, AstQualifiedType t);
int token_semicolon_approximate(Context *c);
void pragma_weak_finish(Context *c);
uint32_t implicit_function_declare(Context *c, uint32_t id, uint32_t loc);
uint32_t library_function_declare(Context *c, uint32_t id, uint32_t loc);
const char *library_header(Context *c, uint32_t id);
void library_include_fixit(Context *c, diag::Record *d, uint32_t loc,
                           const char *hdr);
AstQualifiedType library_implicit_type(Context *c, uint32_t id);
uint32_t library_implicit_declare(Context *c, uint32_t id, uint32_t loc,
                                  AstQualifiedType t);
AstQualifiedType builtin_signature_function_type(Context *c, const char *sig);
uint32_t builtin_strncmp_zero_fold(Context *c, const IdList *args,
                                   uint32_t loc);
void declaration_parse(Context *c, IdList *out, bool file);
uint32_t declaration_bind(Context *c, const DeclarationSpecifiers *ds,
                          Declarator *d, AstQualifiedType t, bool file);
/* stmt.c */
uint32_t label_reference(Context *c, uint32_t name, uint32_t loc);
bool library_builtin_is_disabled(const Options *o, const char *name,
                                 size_t len);
uint32_t statement_new(Context *c, AstNodeKind op, uint32_t loc, uint32_t a,
                       uint32_t b, uint32_t cc_);
uint32_t asm_statement_parse(Context *c, bool toplevel);
bool token_at_asm(Context *c);
uint32_t compound_statement_parse(Context *c, AstQualifiedType *last = {});
uint32_t statement_parse(Context *c);
void return_stack_address_check(Context *c, uint32_t e, bool addr);
/* lazy.c */
bool lazy_body_eligible(Context *c, uint32_t s, const Declarator *d);
void lazy_body_token_append(Context *c, const pp::Ptok *t);
void lazy_body_capture(Context *c, uint32_t s, const Declarator *d);
void lazy_body_closure(Context *c);
/* func.c */
void function_definition_parse(Context *c, uint32_t s, const Declarator *d);
void translation_unit_parse(Context *c);
uint32_t instrument_functions(Context *c, uint32_t fn, uint32_t body);
void function_object_size_locals(Context *c, uint32_t sym0, uint32_t node0);
void function_body_fold(Context *c, uint32_t sym0, uint32_t node0);
void return_type_check(Context *c, uint32_t s, uint32_t body, uint32_t rbrace,
                       uint32_t lab0, int k);
bool switch_is_enum_covered(Context *c, const Node *sw);
/* type-name.c, layout-check.c */
const char *tyname(Context *c, AstQualifiedType t);
void layout_check(Context *c);
const char *type_integer_name(AstTypeKind k);
} // namespace cc
namespace common
{
struct Buffer;
} // namespace common
namespace cc
{
void type_spell(Context *c, AstQualifiedType t, const char *inner,
                common::Buffer *out, bool *ok);

/* a signed integer kind's unsigned one, which follows it */
constexpr AstTypeKind type_kind_unsigned(AstTypeKind k)
{
    return static_cast<AstTypeKind>(static_cast<int>(k) + 1);
}
inline bool type_kind_is_integer(AstTypeKind k)
{
    return (k >= AstTypeKind::Bool && k <= AstTypeKind::Uint128) ||
           k == AstTypeKind::Bitint || k == AstTypeKind::UnsignedBitint;
}
inline bool type_kind_is_float(AstTypeKind k)
{
    return k >= AstTypeKind::Bfloat16 && k <= AstTypeKind::Float128;
}
/* long double as binary128 (aarch64 Linux; Apple's is double) or x87 extended (x86-64), in
   binary128's layout (include/common/softfloat.h) */
inline bool type_is_float128(Context *c, AstQualifiedType t)
{
    return (type_kind(c, t) == AstTypeKind::LongDouble &&
            c->types.ty[ast_type_index(t)].size == 16) ||
           type_kind(c, t) == AstTypeKind::Float128;
}
/* Fraction bits for long double: binary64 on Darwin and MSVC, x87 on
   x86-64 MinGW and Linux, binary128 on arm64 Linux. */
inline int float_precision_bits(Context *c, AstQualifiedType t)
{
    if (type_kind(c, t) == AstTypeKind::LongDouble &&
        c->types.ty[ast_type_index(t)].size == 8)
        return 52;
    return target_is_x86_64(c) && type_kind(c, t) == AstTypeKind::LongDouble
               ? VSOFTFLOAT_X87_80
               : 112;
}
/* the binary128 bits of a 16-byte long double constant: the two pool slots after its double */
inline void float_pool_append_float128(Context *c, U128 q)
{
    memcpy(&c->fpool[c->nfpool], &q, 16);
    c->nfpool += 2;
}
inline U128 float_pool_float128(const Context *c, uint32_t a)
{
    U128 q = 0;
    memcpy(&q, &c->fpool[a + 1], 16);
    return q;
}

inline int token_keyword(const pp::Ptok *t)
{
    if (t->kind == lex::LexTokenIdentifier && t->id < KwEnd) {
        return static_cast<int>(keyword_map[t->id]);
    }
    return 0;
}

/* inline at every token consumer: a call to pp_token_next and a test; the rest out of line */
inline VALWAYS_INLINE void token_fetch(Context *c, pp::Ptok *t)
{
    if (c->lz_on) [[unlikely]]
        token_fetch_lazy(c, t);
    else
        pp::token_next(c->p, t);
    if (t->kind == pp::PpTokenKindDirectiveLine) [[unlikely]]
        token_fetch_directive(c, t);
}

inline pp::Ptok *tok(Context *c)
{
    return &c->tk[0];
}
/* at_token for the current token, with a fix-it removing it when it is from the source, not a macro */
inline Context *at_removable_token(Context *c, const char *spelling)
{
    const pp::Ptok *token = tok(c);
    if (!(token->flags & pp::PpTokenFlagFromMacro))
        c->dfx =
            VCC_LITERAL(diag::Fixit, token->loc,
                        token->loc + static_cast<uint32_t>(strlen(spelling)),
                        "", diag::ApplicabilityMachine);
    return at_token(c, spelling);
}

/* clang's nullability qualifiers: no meaning for code generation */
inline bool token_is_nullability(const Context *c, const pp::Ptok *t)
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
static_assert(offsetof(PreviousToken, flags) == 5 && sizeof(PreviousToken) == 8,
              "next(): cc's previous token");

inline VALWAYS_INLINE void next(Context *c)
{
    memcpy(&c->previous, &c->tk[0].loc, 8);
    if (c->ntk > 1) [[unlikely]]
        token_next_shift(c);
    else
        token_fetch(c, &c->tk[0]);
}

inline bool token_is(Context *c, int kind)
{
    return c->tk[0].kind == kind;
}
inline bool token_is_keyword(Context *c, int kw)
{
    return token_keyword(&c->tk[0]) == kw;
}

inline VALWAYS_INLINE bool token_accept(Context *c, int kind)
{
    if (c->tk[0].kind != kind)
        return false;
    next(c);
    return true;
}

inline VALWAYS_INLINE void token_expect(Context *c, int kind, const char *what)
{
    if (c->tk[0].kind != kind) [[unlikely]]
        token_expect_fail(c, what);
    next(c);
}

/* an opening '(' whose ')' is cc_token_expect_match'ed: its location */
inline VALWAYS_INLINE uint32_t token_expect_left_paren(Context *c)
{
    uint32_t l = c->tk[0].loc;

    token_expect(c, lex::LexTokenLeftParen, "'('");
    return l;
}

/* a ')' clang diagnoses at the token, without the note (the builtins' closers) */
inline VALWAYS_INLINE void token_expect_here(Context *c, int kind,
                                             const char *what)
{
    if (c->tk[0].kind != kind) [[unlikely]]
        token_expect_here_fail(c, what);
    next(c);
}

/* a closing ')' ']' '}' for the opening one at open (clang's "to match this" note) */
inline VALWAYS_INLINE void token_expect_match(Context *c, int k, uint32_t open)
{
    if (c->tk[0].kind != k) [[unlikely]]
        recovery_expect_match_fail(c, k, open);
    else
        next(c);
}

/* the same after the expression e: when e is invalid, the skip is silent (clang) */
inline VALWAYS_INLINE void token_expect_close(Context *c, int k, uint32_t open,
                                              uint32_t e)
{
    if (c->tk[0].kind == k) [[likely]]
        next(c);
    else if (node_is_error(c, e))
        recovery_skip_close(c, k);
    else
        recovery_expect_match_fail(c, k, open);
}

inline uint32_t scope_get(uint32_t **dir, uint32_t id)
{
    uint32_t *pg = dir[id >> CC_DIRECTORY_BITS];

    if (pg) {
        return pg[id & (CC_DIRECTORY_PAGE - 1)];
    }
    return 0;
}

bool ms_valist_typedef(Context *c, uint32_t id);

/* an identifier (not a keyword) */
inline VALWAYS_INLINE bool symbol_is_typedef_identifier(Context *c, uint32_t id)
{
    uint32_t s = symbol_lookup(c, id);

    if (s) {
        return c->syms[s].kind == AstSymbolKind::Typedef;
    }
    return (port::intern_ents[id].len == 20) && ms_valist_typedef(c, id);
}

/* the source range of node n began at token loc b and ends at the previous token */
inline void node_span_set(Context *c, uint32_t n, uint32_t b)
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
inline bool uninitialized_is_assigned_deeper(Context *c, uint32_t s)
{
    for (uint32_t i = 0; i < c->nuv; i++)
        if (c->uv[i] == s)
            return c->cnd > c->uvc[i];
    return false;
}

/* -Wuninitialized tracks it (clang's isTrackedVar: scalar or vector, not _Atomic) */
inline bool uninitialized_is_tracked(Context *c, AstQualifiedType t)
{
    t = canon(c, t);
    if (type_at(c, t)->flags & AstTypeFlagAtomic)
        return false;
    /* (records: clang tracks them in C, not an empty one) */
    return type_is_scalar(c, t) || type_kind(c, t) == AstTypeKind::Vector ||
           (type_is_record(c, t) && type_complete(c, t) && type_size(c, t) > 0);
}

inline uint32_t conversion_decay(Context *c, uint32_t n)
{
    AstQualifiedType t = node_at(c, n)->ty;
    AstTypeKind k = type_kind(c, t);

    if (node_at(c, n)->op == AstNodeKind::Index) [[unlikely]]
        array_bounds_warn(c, n, false); /* returns at once for anything else */

    if (k != AstTypeKind::Array && k != AstTypeKind::Function &&
        !(type_at(c, t)->flags & AstTypeFlagAtomic)) [[likely]]
        return n;
    return conversion_decay_slow(c, n, t, k);
}

/* the value type of an _Atomic(T) (T, qualifiers kept); anything else unchanged */
inline AstQualifiedType type_unatomic(Context *c, AstQualifiedType t)
{
    const Ctype *x = type_at(c, t);

    if (x->flags & AstTypeFlagAtomic) {
        return ast_qualified_type(x->n, ast_type_qualifiers(t));
    }
    return t;
}

inline uint32_t conversion_apply(Context *c, uint32_t n, AstQualifiedType to)
{
    if ((node_at(c, n)->flags & AstNodeFlagLvalue) &&
        (type_at(c, node_at(c, n)->ty)->flags & AstTypeFlagAtomic) &&
        atomic_wide_type_is_wide(c, node_at(c, n)->ty))
        n = atomic_wide_load_build(c, n);
    to = ast_type_unqualified(to);
    if (ast_type_index(canon(c, node_at(c, n)->ty)) ==
            ast_type_index(canon(c, to)) &&
        !node_bitfield(c, n))
        return n;
    return conversion_apply_slow(c, n, to);
}

inline bool token_starts_postfix(uint8_t kind)
{
    static constexpr auto starts =
        common::indexed_table<uint8_t, 256>({{lex::LexTokenLeftSquare, 1},
                                             {lex::LexTokenLeftParen, 1},
                                             {lex::LexTokenPeriod, 1},
                                             {lex::LexTokenArrow, 1},
                                             {lex::LexTokenPlusPlus, 1},
                                             {lex::LexTokenMinusMinus, 1}});
    return starts[kind];
}

inline uint32_t postfix_parse(Context *c, uint32_t n)
{
    if (!token_starts_postfix(tok(c)->kind)) [[likely]]
        return n;
    return postfix_operators_parse(c, n);
}

inline bool token_at_attribute(Context *c)
{
    int kw = token_keyword(tok(c));

    return kw == KW___attribute__ || kw == KW___attribute;
}

/* C23 "[[" starts an attribute specifier */
inline bool token_at_standard_attribute(Context *c)
{
    return token_is(c, lex::LexTokenLeftSquare) &&
           token_peek(c, 1)->kind == lex::LexTokenLeftSquare;
}

/* most declarators have none: keep the check inline */
inline void attribute_list_parse(Context *c, Attrs *a)
{
    if (token_at_attribute(c) || token_at_standard_attribute(c))
        attribute_list_parse_slow(c, a);
}

/* no attribute at all (padding excluded) */
/* the u32 fields then the 0/1 flag bytes packed .. noinstr (attr.c asserts the layout) */
/* the typedef a declaration records (sym/field tdef, read by -Wformat): the declared type, or the
   one level below it (a function's result, an array's element, a pointer's target) when that is it */
inline uint32_t typedef_sugar_declared(Context *c, uint32_t td,
                                       AstQualifiedType dsty,
                                       AstQualifiedType t)
{
    if (!td || ast_type_unqualified(t) == ast_type_unqualified(dsty))
        return td;
    const AstTypeKind k = type_kind(c, t);
    if ((k == AstTypeKind::Function || k == AstTypeKind::Array ||
         k == AstTypeKind::Pointer) &&
        ast_type_unqualified(type_at(c, t)->base) == ast_type_unqualified(dsty))
        return td;
    return 0;
}

inline bool attribute_is_empty(const Attrs *a)
{
    const auto *p =
        static_cast<const unsigned char *>(static_cast<const void *>(a));
    unsigned o =
        a->prio | static_cast<unsigned>(a->tlsmodel) | a->fmtarg | a->enable_if;

    for (size_t i = 0; i <= offsetof(Attrs, unavail); i++)
        o |= p[i];
    return !o;
}

} // namespace cc

} // extern "C++"
