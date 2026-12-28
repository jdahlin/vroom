#ifndef VCC_FRONTEND_C_CONTEXT_H
#define VCC_FRONTEND_C_CONTEXT_H
/*
 * The C front end's state of one translation unit, the parser's and the analysis's.
 * No other module includes it: they have cc::Unit (frontend/c/unit.h).
 */
#include "frontend/c/unit.h"
#include "common/asan.h"
#include "port/intern.h"
#include "common/vector.h"
#include "frontend/lex/keywords.h"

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

struct DeclarationCacheState;
struct DeclaratorOperation;
struct RecoveryPoint;
struct TypeName;
/* the parser's and the analysis's state; what code generation is given of it is
   its base (frontend/c/unit.h) */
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
    /* the previous token's loc, kind, flags (PP_TOKEN_FLAG_FROM_MACRO: diagnostics), as ptok lays
	   them out: next() copies the 8 bytes with one load and one store */
    union {
        struct {
            uint32_t prevloc;
            uint8_t prevkind, prevflags;
            uint16_t prevctr;
        };
        uint64_t prev8;
    };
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
        *dops; /* declarator op stack (frontend/c/declarator.cpp) */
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
    /* VCC_DR / VCC_DRREC: per-region declaration replay (frontend/c/replay.cpp) */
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
#endif
