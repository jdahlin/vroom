#ifndef VCC_FRONTEND_C_CCINT_H
#define VCC_FRONTEND_C_CCINT_H
/*
 * vcc front end internals shared by frontend/c/ (parser + sema) and codegen/ (code
 * generator): the per-TU state and the AST side tables.
 */
#include <setjmp.h>
#include "frontend/c/cc.h"
#include "frontend/ast.h"
#include "common/asan.h"
#include "common/intern.h"
#include "frontend/c/keywords.h"

#define unlikely(x) __builtin_expect(!!(x), 0)
#define likely(x) __builtin_expect(!!(x), 1)

/* ---------------- per-TU state ---------------- */

inline constexpr auto CC_DIRECTORY_BITS = 11;
#define CC_DIRECTORY_PAGE (1u << CC_DIRECTORY_BITS)
#define CC_DIRECTORY_COUNT ((1u << VINTERN_ID_BITS) >> CC_DIRECTORY_BITS)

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
};

struct pweak {
    uint32_t key, alias, loc, sym;
};

struct NodeParentheses {
    uint16_t l, r;
};

struct SwitchCase {
    i128 lo, hi;
    uint32_t loc;
};

/* -Wpsabi: where a site with a vector over 16 bytes is written.  C notes a
   definition's result; C++'s lowering, whose AST has no locations, notes
   every site (frontend/c/ast-builder.h). */
struct PsabiSite {
    uint32_t kind, key, loc;
    cc::PsabiSite *next;
};

} // namespace cc
namespace driver
{
struct DeclarationCacheState;
}
namespace cc
{
struct DeclaratorOperation;
struct FieldUses;
struct RecoveryPoint;
struct TypeName;
struct Context {
    /* the AST code generation reads (frontend/ast.h), first: its per-node tables stay in reach of
	   a scaled load and of ldp (doc/quality/MEASURE-ast-split.md); c->syms and c->ast.syms are
	   the same field */
    union {
        struct ast ast;
        struct {
            AST_FIELDS
        };
    };
    struct TypeName *
        tyb; /* tyname/tyname_sugar: 8 buffers in rotation (allocated at the first) */
    unsigned tyk;
    uint32_t
        eh_resume_sym; /* C++ with exceptions: _Unwind_Resume, what a landing pad ends with (0: none yet) */
    uint32_t eh_end_catch_sym, eh_begin_catch_sym,
        eh_terminate_sym; /* ... __cxa_begin_catch (C: 0), std::terminate (C: abort): a cleanup that throws terminates */
    const char *
        eh_personality; /* __gxx_personality_v0 or C's __gcc_personality_v0 (0: no exceptions in the TU) */
    uint32_t eh_personality_sym; /* ... as a symbol (VIR's personality) */
    jmp_buf bail;
    int errors;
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
    struct FieldUses
        *field_uses; /* VCC_FIELD_USES (field-uses.c): NULL when off */
    uint32_t decl_name, decl_loc,
        decl_depth; /* the last declarator's name, where, at which scope depth */

    /* tokens: tk[0] is the current one */
    pp::ptok tk[4];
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
        pp::diag_span r;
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
        nconv; /* conversion errors (clang's DefaultError warnings): later checks still run */
    uint32_t
        constexpr_init; /* symbol being initialized as a C23 constant object, 0 otherwise */
    bool
        sie; /* cc_initializer_static_is_ok looks through AST_NODE_FLAG_ERROR (after such an error) */
    uint32_t tn_tdef; /* the last cc_type_name_parse's typedef (sym), 0: none */
    cc::PsabiSite *psabi_sites;
    bool built; /* made by ast_builder_open (C++'s lowering): no source
				   locations, no typedef names */
    /* C++'s diagnostics, for -Wpsabi (ast_builder_psabi_reporter) */
    bool (*psabi_report)(void *context, uint32_t location, const char *text);
    void *psabi_context;
    /* -g with C++: its source locations, which the nodes hold in place of
       pp's (ast_builder_location_describer) */
    bool (*describe_location)(void *context, uint32_t location,
                              const char **name, uint32_t *line,
                              uint32_t *column);
    void *describe_location_context;
    uint32_t *ptag, nptag, cptag;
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

    uint32_t *tyhash; /* interning, open addressing */
    uint32_t tyhcap;
    uint32_t *fnhash, fnhcap, nfn;
    uint32_t *
        ptrc; /* qty -> type index of a pointer to it (a cache, checked on use) */
    uint32_t
        ptr_lo; /* ptrc entries below are not used (1; a recorded region: its first type) */

    uint32_t cplx
        [cc::AST_TYPE_KIND_COUNT]; /* _Complex <kind>: its record type (0: not made yet) */
    pp::diag_span *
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
    int in_body;           /* parsing a builtin's C body (builtin-body.cpp) */
    bool sw_default;       /* the innermost switch has a default label */
    cc::SwitchCase *cases; /* the open switches' case labels */
    uint32_t ncase, capcase, case_base;
    cc::ast_qualified_type switch_ty;
    int unevaluated; /* sizeof / typeof / _Alignof operand */
    int cexpr;
    uint32_t *utd,
        nutd; /* block-scope typedefs never named: -Wunused-local-typedef at the TU's end */
    uint32_t
        args_rp; /* cc_builtin_arguments_parse's ')' (where it was expected, if missing) */
    uint32_t fnconv; /* nconv when the function's body began */
    int fnerr; /* errors when the function's body began: none since, its unused-variable warnings */
    pp::diag_record **
        rtq; /* clang's DiagRuntimeBehavior in a function: emitted at the body's end */
    uint32_t nrtq, rtqcap;
    bool has_depr_tag;
    uint32_t nnparam; /* parameters declared nonnull so far */
    const char *next_k
        [16]; /* cc_extension_is_enabled's cache: flag (a literal), whether it is on (this TU's options) */
    bool next_v[16];
    uint32_t next_n;
    const char *
        dms; /* the next record's diagnosed token, spelled, if a macro may hold it (set just before) */
    pp::diag_fixit
        dfx; /* ... and a fix-it for it (s != NULL; machine-applicable), as dms */
    int8_t
        ext_off; /* 1: no extension warning is on (command line); -1: not known yet */
    const uint32_t *
        nenable; /* pp's "#pragma diagnostic warning|error" count (ext_off holds while 0) */
    int bcp; /* in __builtin_constant_p's argument: unevaluated, but its names are used */
    attrs pend;            /* attributes before a block-scope declaration */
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
    bool ms_struct; /* #pragma ms_struct on/off/reset */
    /* #pragma weak (decl.c): waiting for key's declaration (alias: 0, or the weak alias of key) */
    struct cc::pweak *pweak;
    uint32_t npweak,
        cpweak; /* (the done aliases, sym set, stay for the end-of-TU check) */

    /* builtin types */
    uint32_t valist_tag;
    uint32_t id_func, id_FUNCTION, id_PRETTY, id_main;
    uint32_t id_int128_t, id_uint128_t, id_valist;
    uint32_t
        id_null[4]; /* _Nonnull _Nullable _Null_unspecified _Nullable_result */
    uint32_t func_name_sym;
    uint32_t ndiag; /* diagnostics reported */
    struct driver::DeclarationCacheState
        *dc; /* declaration cache (declaration-cache.c), NULL: off */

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
    uint64_t *drb;
    uint32_t ndrb, cdrb;
    /* VCC_DR / VCC_DRREC: per-region declaration replay (frontend/c/replay.cpp) */
    struct drrec *dr;
    uint8_t dr_on; /* a region is being recorded: the hooks log */
    /* ast-builder.cpp: the location its nodes get (0: none) */
    uint32_t builder_location;
};
_Static_assert(offsetof(struct cc::Context, ast) == 0,
               "struct ast is struct cc's first member");
_Static_assert(sizeof(ast) < 504, "struct ast stays within ldp's reach");

enum {
    CC_BUILTIN_NONE,
    /* special forms (own parsing) */
    CC_BUILTIN_CONSTANT_P,
    CC_BUILTIN_EXPECT,
    CC_BUILTIN_EXPECT_PROB,
    CC_BUILTIN_CHOOSE_EXPR,
    CC_BUILTIN_TYPES_COMPATIBLE,
    CC_BUILTIN_OFFSETOF,
    CC_BUILTIN_VA_START,
    CC_BUILTIN_VA_END,
    CC_BUILTIN_VA_COPY,
    CC_BUILTIN_VA_ARG,
    CC_BUILTIN_CLZ,
    CC_BUILTIN_CLZL,
    CC_BUILTIN_CLZLL,
    CC_BUILTIN_CTZ,
    CC_BUILTIN_CTZL,
    CC_BUILTIN_CTZLL,
    CC_BUILTIN_FFS,
    CC_BUILTIN_FFSL,
    CC_BUILTIN_FFSLL,
    CC_BUILTIN_POPCOUNT,
    CC_BUILTIN_POPCOUNTL,
    CC_BUILTIN_POPCOUNTLL,
    CC_BUILTIN_PARITY,
    CC_BUILTIN_PARITYL,
    CC_BUILTIN_PARITYLL,
    CC_BUILTIN_CLRSB,
    CC_BUILTIN_CLRSBL,
    CC_BUILTIN_CLRSBLL,
    CC_BUILTIN_CLZG,
    CC_BUILTIN_CTZG,
    CC_BUILTIN_POPCOUNTG,
    CC_BUILTIN_SHUFFLEVECTOR,
    CC_BUILTIN_CONVERTVECTOR,
    CC_BUILTIN_BSWAP16,
    CC_BUILTIN_BSWAP32,
    CC_BUILTIN_BSWAP64,
    CC_BUILTIN_BITREVERSE8,
    CC_BUILTIN_BITREVERSE16,
    CC_BUILTIN_BITREVERSE32,
    CC_BUILTIN_BITREVERSE64,
    CC_BUILTIN_UNREACHABLE,
    CC_BUILTIN_TRAP,
    CC_BUILTIN_DEBUGTRAP,
    CC_BUILTIN_RETURN_ADDRESS,
    CC_BUILTIN_FRAME_ADDRESS,
    CC_BUILTIN_STACK_ADDRESS,
    CC_BUILTIN_EXTRACT_RETURN_ADDRESS,
    CC_BUILTIN_EH_RETURN_DATA_REGNO,
    CC_BUILTIN_ADD_OVERFLOW,
    CC_BUILTIN_SUB_OVERFLOW,
    CC_BUILTIN_MUL_OVERFLOW,
    CC_BUILTIN_ADDC,
    CC_BUILTIN_SUBC,
    CC_BUILTIN_OBJECT_SIZE,
    CC_BUILTIN_DYNAMIC_OBJECT_SIZE,
    CC_BUILTIN_COUNTED_BY_REF,
    CC_BUILTIN_ALLOCA,
    CC_BUILTIN_ALLOCA_UNINITIALIZED,
    CC_BUILTIN_PREFETCH,
    CC_BUILTIN_ASSUME_ALIGNED,
    CC_BUILTIN_ASSUME,
    CC_BUILTIN_ASSUME_SEPARATE_STORAGE,
    CC_BUILTIN_CLASSIFY_TYPE,
    CC_BUILTIN_IS_CONSTANT_EVALUATED,
    CC_BUILTIN_STRLEN,
    CC_BUILTIN_HUGE_VAL,
    CC_BUILTIN_HUGE_VALF,
    CC_BUILTIN_INF,
    CC_BUILTIN_INFF,
    CC_BUILTIN_NAN,
    CC_BUILTIN_NANF,
    CC_BUILTIN_ISNAN,
    CC_BUILTIN_ISINF,
    CC_BUILTIN_ISFINITE,
    CC_BUILTIN_SIGNBIT,
    CC_BUILTIN_FPCLASSIFY,
    CC_BUILTIN_ISINF_SIGN,
    CC_BUILTIN_ISNORMAL,
    CC_BUILTIN_ISGREATER,
    CC_BUILTIN_ISGREATEREQUAL,
    CC_BUILTIN_ISLESS,
    CC_BUILTIN_ISLESSEQUAL,
    CC_BUILTIN_ISLESSGREATER,
    CC_BUILTIN_ISUNORDERED,
    /* x86-64's CPU queries, expanded by the front end into reads of the C
       runtime's tables (builtins-x86.cpp, frontend/c/cpu-supports.inc) */
    CC_BUILTIN_CPU_SUPPORTS,
    CC_BUILTIN_CPU_IS,
    CC_BUILTIN_CPU_INIT,
    CC_BUILTIN_ARM_RSR,
    CC_BUILTIN_THREAD_POINTER,
    CC_BUILTIN_FLT_ROUNDS,
    CC_BUILTIN_OS_LOG_FORMAT,
    CC_BUILTIN_OS_LOG_SIZE,
    /* GNU __atomic_* (memory orders are evaluated, the code is always seq_cst) */
    CC_BUILTIN_ATOMIC_LOAD_N,
    CC_BUILTIN_ATOMIC_STORE_N,
    CC_BUILTIN_ATOMIC_EXCHANGE_N,
    CC_BUILTIN_ATOMIC_CMPXCHG_N,
    CC_BUILTIN_ATOMIC_LOAD,
    CC_BUILTIN_ATOMIC_STORE,
    CC_BUILTIN_ATOMIC_EXCHANGE,
    CC_BUILTIN_ATOMIC_CMPXCHG,
    CC_BUILTIN_ATOMIC_FETCH_ADD,
    CC_BUILTIN_ATOMIC_FETCH_SUB,
    CC_BUILTIN_ATOMIC_FETCH_AND,
    CC_BUILTIN_ATOMIC_FETCH_OR,
    CC_BUILTIN_ATOMIC_FETCH_XOR,
    CC_BUILTIN_ATOMIC_FETCH_NAND,
    CC_BUILTIN_ATOMIC_FETCH_MAX,
    CC_BUILTIN_ATOMIC_FETCH_MIN, /* order as the _FETCH forms (emit: base) */
    CC_BUILTIN_ATOMIC_ADD_FETCH,
    CC_BUILTIN_ATOMIC_SUB_FETCH,
    CC_BUILTIN_ATOMIC_AND_FETCH,
    CC_BUILTIN_ATOMIC_OR_FETCH,
    CC_BUILTIN_ATOMIC_XOR_FETCH,
    CC_BUILTIN_ATOMIC_NAND_FETCH,
    CC_BUILTIN_ATOMIC_MAX_FETCH,
    CC_BUILTIN_ATOMIC_MIN_FETCH,
    CC_BUILTIN_ATOMIC_TEST_AND_SET,
    CC_BUILTIN_ATOMIC_CLEAR,
    CC_BUILTIN_ATOMIC_THREAD_FENCE,
    CC_BUILTIN_ATOMIC_SIGNAL_FENCE,
    CC_BUILTIN_ATOMIC_LOCK_FREE,
    /* legacy __sync_* without an __atomic_* form (the others map onto __atomic_*) */
    CC_BUILTIN_SYNC_VAL_CAS,
    CC_BUILTIN_SYNC_BOOL_CAS,
    CC_BUILTIN_SYNC_LOCK_RELEASE,
    CC_BUILTIN_SYNC_SYNCHRONIZE,
    CC_BUILTIN_CONJ,
    CC_BUILTIN_CREAL,
    CC_BUILTIN_CIMAG, /* complex parts (the element type is the signature's return) */
    CC_BUILTIN_ROTL8,
    CC_BUILTIN_ROTL16,
    CC_BUILTIN_ROTL32,
    CC_BUILTIN_ROTL64,
    CC_BUILTIN_ROTR8,
    CC_BUILTIN_ROTR16,
    CC_BUILTIN_ROTR32,
    CC_BUILTIN_ROTR64,
    /* ACLE hints and barriers (side effects: CC_BUILTIN_ARM_NOP..CC_BUILTIN_ARM_TRAP) */
    CC_BUILTIN_ARM_NOP,
    CC_BUILTIN_ARM_YIELD,
    CC_BUILTIN_ARM_WFE,
    CC_BUILTIN_ARM_WFI,
    CC_BUILTIN_ARM_SEV,
    CC_BUILTIN_ARM_SEVL,
    CC_BUILTIN_ARM_CLREX,
    CC_BUILTIN_ARM_ISB,
    CC_BUILTIN_ARM_DMB,
    CC_BUILTIN_ARM_DSB,
    CC_BUILTIN_ARM_TRAP,
    CC_BUILTIN_SETJMP,
    CC_BUILTIN_LONGJMP, /* GCC's __builtin_setjmp/__builtin_longjmp: buf[0] frame, [1] resume address, [2] sp */
    CC_BUILTIN_LIBRARY, /* plain library call with a prototype */
    CC_BUILTIN_NANS,
    CC_BUILTIN_ISSIGNALING,
    CC_BUILTIN_ISFPCLASS,
    CC_BUILTIN_BODY, /* has a C body (builtin-body.cpp): substituted at the call, never reaches a code generator */
    CC_BUILTIN_X86_SIMD,
    /* one instruction of frontend/x86-instructions.inc; a last argument,
       added here, is its row */
    CC_BUILTIN_X86_INSTRUCTION,
    CC_BUILTIN_X86_STENCIL,
    CC_BUILTIN_X86_GENERIC,
    CC_BUILTIN_NONDETERMINISTIC,
    CC_BUILTIN_NONTEMPORAL_STORE,
    CC_BUILTIN_NONTEMPORAL_LOAD,
    CC_BUILTIN_REDUCE_ADD, /* in cc_vector_reduce's order of operations */
    CC_BUILTIN_REDUCE_MAX,
    CC_BUILTIN_REDUCE_MIN,
    CC_BUILTIN_REDUCE_AND,
    CC_BUILTIN_REDUCE_OR,
    CC_BUILTIN_REDUCE_XOR,
    CC_BUILTIN_X86_PCMPSTR,
    CC_BUILTIN_X86_BLENDVB,
    CC_BUILTIN_X86_CRC32,
    CC_BUILTIN_X86_ADDCARRY,
    CC_BUILTIN_ARM_FP16_ADD,
    CC_BUILTIN_ARM_FP16_SUB,
    CC_BUILTIN_ELEMENTWISE_ABS,
    CC_BUILTIN_ELEMENTWISE_MIN,
    CC_BUILTIN_ELEMENTWISE_MAX,
    CC_BUILTIN_ELEMENTWISE_ADD_SAT,
    CC_BUILTIN_ELEMENTWISE_SUB_SAT,
    CC_BUILTIN_STDC_ROTL,
    CC_BUILTIN_STDC_ROTR,
    CC_BUILTIN_FAST_SQRT, /* internal hardware sqrt, full fast-math only */
    CC_BUILTIN_FAST_ROOT4, /* internal double sqrt(sqrt(x)), full fast-math only */
    CC_BUILTIN_COMPLEX,
    /* the address of the object an in-memory result is returned in (the
       hidden pointer the caller passed): the C++ front end constructs a
       returned object there; its function is not inlined */
    CC_BUILTIN_RESULT_ADDRESS,
    CC_BUILTIN_COUNT
};

enum {
    CC_VALUE_NONE,
    CC_VALUE_INTEGER,
    CC_VALUE_FLOAT,
    CC_VALUE_ADDRESS,
    CC_VALUE_BITINT
};

struct Value {
    int kind;
    uint32_t big,
        nbig; /* CC_VALUE_BITINT: immutable LE32 storage words in lists */
    bool ice; /* integer constant expression (C11 6.6p6, clang's rules) */
    i128 i;   /* CC_VALUE_INTEGER; CC_VALUE_ADDRESS: byte offset */
    double f; /* CC_VALUE_FLOAT; with ld, the nearest double of q */
    u128
        q; /* CC_VALUE_FLOAT with ld: the binary128 value (16-byte long double) */
    bool ld;
    uint32_t sym, str; /* CC_VALUE_ADDRESS base: sym or string literal */
    uint32_t label;    /* CC_VALUE_ADDRESS base: &&label */
    uint32_t
        sublabel; /* CC_VALUE_ADDRESS: minus &&sublabel (GNU label difference: a constant once laid out) */
};

#define AST_TYPE_OF(c, t) (&(c)->ty[AST_QUALIFIED_TYPE_INDEX(t)])
#define AST_TYPE_KIND_OF(c, t) ((c)->ty[AST_QUALIFIED_TYPE_INDEX(t)].kind)
#define AST_NODE_OF(c, i) (&(c)->nodes[i])

bool eval(cc::Context *c, uint32_t n, cc::Value *v);
bool initializer_subobject_find(cc::Context *c, uint32_t n, uint32_t *init);
/* Constant object representation, little-endian bytes plus a known-bit mask. */
bool bit_cast_object_read(cc::Context *c, uint32_t n, uint64_t off,
                          unsigned len, unsigned char *data,
                          unsigned char *known);
bool builtin_object_size(cc::Context *c, uint32_t pointer, unsigned mode,
                         i128 *size);
void replay_restored(cc::Context *c);
bool cc_is_signed(cc::Context *c, cc::ast_qualified_type t);
/* t as clang spells it in diagnostics (a buffer in rotation) */
const char *type_diagnostic_name(cc::Context *c, cc::ast_qualified_type t);
/* Kinds for library builtins that the emitter treats specially. Other
 * builtins retain their normal call path. */
enum {
    CC_LIBRARY_KIND_OTHER,
    CC_LIBRARY_KIND_MEMCPY,
    CC_LIBRARY_KIND_MEMMOVE,
    CC_LIBRARY_KIND_MEMSET,
    CC_LIBRARY_KIND_STRCMP,
    CC_LIBRARY_KIND_FABSL,
    CC_LIBRARY_KIND_CHECKED
};
int builtin_library_kind(int64_t i);
int64_t builtin_unchecked(int64_t i);
int64_t builtin_checked_simplify(int64_t bi, int na, bool osz_const,
                                 uint64_t osz, bool len_const, uint64_t len);
const char *builtin_name_get(int64_t i);
const char *builtin_library_signature(const char *name, int *clang_enc);
uint32_t symbol_global_find(cc::Context *c, const char *s);

/* A declaration's target state overrides the translation-unit default. */
static inline x86_features x86_features_get(const cc::Context *c, uint32_t fn)
{
    if (fn && c->syms[fn].attrs && c->attr[c->syms[fn].attrs].x86_target)
        return c->attr[c->syms[fn].attrs].x86_features;
    if (c->o->x86_features_set)
        return c->o->x86_features;
    x86_features features = {0};
    x86_cpu_features("x86-64", &features);
    return features;
}

/*
 * x86-64: the calling convention of function type t (or of the function a pointer type points to),
 * CC_FNABI_MS (Microsoft x64) or CC_FNABI_SYSV: the target's own unless ms_abi/sysv_abi said
 * otherwise (PLAN-win64.md WIN2).  Other targets: CC_FNABI_DEFAULT.
 */
static inline int func_abi(const cc::Context *c, cc::ast_qualified_type t)
{
    const cc::ctype *f = &c->ty[AST_QUALIFIED_TYPE_INDEX(t)];

    if (f->kind == cc::AST_TYPE_POINTER)
        f = &c->ty[AST_QUALIFIED_TYPE_INDEX(f->base)];
    if (!PP_IS_X86_64(c->o->target))
        return cc::CC_FNABI_DEFAULT;
    if (f->kind == cc::AST_TYPE_FUNCTION && f->ext)
        return f->ext;
    if (c->o->target == pp::PP_WIN64) {
        return cc::CC_FNABI_MS;
    } else {
        return cc::CC_FNABI_SYSV;
    }
}

/* x86-64: a va_list operand of type t (the va_start/va_copy/va_end argument, or va_arg's) is the
   Microsoft one (a char *: Windows' __builtin_va_list, or __builtin_ms_va_list), not System V's */
static inline bool valist_is_ms(const cc::Context *c, cc::ast_qualified_type t)
{
    const cc::ctype *p = &c->ty[AST_QUALIFIED_TYPE_INDEX(t)];

    if (!PP_IS_X86_64(c->o->target))
        return false;
    if (p->kind ==
        cc::AST_TYPE_ARRAY) /* (System V's struct __va_list_tag[1], not decayed) */
        return false;
    return p->kind == cc::AST_TYPE_POINTER &&
           c->ty[AST_QUALIFIED_TYPE_INDEX(p->base)].kind != cc::AST_TYPE_STRUCT;
}

} // namespace cc
#endif
