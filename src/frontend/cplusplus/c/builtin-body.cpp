/* vcc front end: builtins with a C body (doc/PLAN-builtins.md, "Executable builtin bodies").
 *
 * A builtin whose behaviour is ordinary C over other builtins has no id of its own, no case in the
 * front end and no arm in any code generator: its body is C text here, bound to its spellings below.
 * A call is replaced by the typed AST of the body, parsed with the C parser at the call (the
 * tokens go through the lazy-body token window, so nothing is preprocessed and a user's macros
 * cannot reach the body), before constant evaluation and optimization.  A translation unit that
 * does not call such a builtin pays nothing: the text is lexed and parsed only at a call.
 *
 * The parameters are names the parser resolves to AST_SYMBOL_BODY_ARGUMENT symbols; each
 * stands for the call's argument, converted to the parameter's type.  An argument that is a
 * constant (or, when the body writes through a pointer, only a constant) is substituted as it is;
 * anything else is evaluated once, in order, into a temporary before the body (the sequences of
 * cc_lowering_once), so a call on constants folds as the body's expression does.  The type name
 * `__T` in a body is the type the binding fixes (the builtin's result type, or the type of the first
 * argument), so one body serves the typed variants (addc, addcl, addcll ...) and the generic ones. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/fail.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

enum {
    BodyTResult, /* __T: the builtin's result type (the signature's first letter) */
    BodyTArgument /* __T: the first argument's type, unqualified; __N: its precision in bits (an int constant) */
};

/* params, one letter per parameter:
 *   T  the argument converted to __T
 *   F  a floating argument
 *   U  an unsigned integer argument (__T is its type)
 *   P  a pointer to __T, converted as an argument to a parameter of that type
 * stores: the body writes through a pointer, so only constants are substituted.
 * a64_native: the arm64 code generators lower it themselves, in one adds/adcs;
 * the body is not used there. */
struct BodyBinding {
    const char *spelling;
    const char *params;
    const char *names; /* the parameters' names in the body, space separated */
    const char *text;  /* one expression; a statement expression for more */
    uint8_t type;      /* BODY_T_* */
    bool stores;
    bool a64_native;
};

/* x + y + carry-in; the carry out is that of either addition (clang's two uadd.with.overflow) */
#define BODY_ADDC                                                              \
    "({ __T __r = (__T)(__x + __y); __T __s = (__T)(__r + __ci); "             \
    "*__co = (__T)((__r < __x) | (__s < __r)); __s; })"
#define BODY_SUBC                                                              \
    "({ __T __r = (__T)(__x - __y); __T __s = (__T)(__r - __ci); "             \
    "*__co = (__T)((__x < __y) | (__r < __ci)); __s; })"
/* (a -Wfloat-equal, if vcc gets one, must stay quiet for the text of a body) */
#define BODY_ISZERO "__x == 0"
#define BODY_COUNT_ONES "(unsigned)__builtin_popcountg(__x)"
#define BODY_TRAILING_ZEROS "(unsigned)__builtin_ctzg(__x, __N)"
#define BODY_ISSUBNORMAL                                                       \
    "__x != 0 && __builtin_isfinite(__x) && !__builtin_isnormal(__x)"

#define ADDC(name)                                                             \
    {name, "TTTP", "__x __y __ci __co", BODY_ADDC, cc::BodyTResult, true, true}
#define SUBC(name)                                                             \
    {name, "TTTP", "__x __y __ci __co", BODY_SUBC, cc::BodyTResult, true, true}

static const auto body_bindings = std::to_array<const cc::BodyBinding>({
    ADDC("__builtin_addcb"),
    ADDC("__builtin_addcs"),
    ADDC("__builtin_addc"),
    ADDC("__builtin_addcl"),
    ADDC("__builtin_addcll"),
    SUBC("__builtin_subcb"),
    SUBC("__builtin_subcs"),
    SUBC("__builtin_subc"),
    SUBC("__builtin_subcl"),
    SUBC("__builtin_subcll"),
    {.spelling = "__builtin_iszero",
     .params = "F",
     .names = "__x",
     .text = BODY_ISZERO,
     .type = cc::BodyTArgument,
     .stores = false,
     .a64_native = false},
    {.spelling = "__builtin_stdc_count_ones",
     .params = "U",
     .names = "__x",
     .text = BODY_COUNT_ONES,
     .type = cc::BodyTArgument,
     .stores = false,
     .a64_native = false},
    {.spelling = "__builtin_stdc_trailing_zeros",
     .params = "U",
     .names = "__x",
     .text = BODY_TRAILING_ZEROS,
     .type = cc::BodyTArgument,
     .stores = false,
     .a64_native = false},
    {.spelling = "__builtin_issubnormal",
     .params = "F",
     .names = "__x",
     .text = BODY_ISSUBNORMAL,
     .type = cc::BodyTArgument,
     .stores = false,
     .a64_native = false},
});

const cc::BodyBinding *builtin_body_find(const cc::Context *c,
                                         const cc::Builtin *b)
{
    if (!b->body)
        return nullptr;
    for (const auto &entry : cc::body_bindings) {
        const cc::BodyBinding *k = &entry;

        if (strcmp(k->spelling, b->name))
            continue;
        if (k->a64_native && pp::target_is_arm64(c->o->target))
            return nullptr;
        return k;
    }
    return nullptr;
}

unsigned builtin_body_arity(const cc::BodyBinding *k)
{
    return static_cast<unsigned>(strlen(k->params));
}

enum { BodyTextMax = 400, BodyParamsMax = 6 };

/* the body's tokens, appended to the lazy-body token array: [*first, c->nlzt) */
static void body_tokens_append(cc::Context *c, const char *text, uint32_t loc,
                               uint32_t *first)
{
    char small_src[cc::BodyTextMax + 160];
    lex::Token small_toks[cc::BodyTextMax + 2];
    uint64_t small_scratch[512];
    char *src = small_src;
    lex::Token *toks = small_toks;
    uint64_t *scratch = small_scratch;
    size_t n = strlen(text);
    uint32_t count = 0;

    /* (a longer body, lanes_body_build's: on the heap) */
    if (n >= cc::BodyTextMax || lex::scratch_size(n) > sizeof small_scratch) {
        src = static_cast<char *>(calloc(n + 160, 1));
        toks = static_cast<lex::Token *>(calloc(n + 2, sizeof *toks));
        scratch = static_cast<uint64_t *>(calloc(
            lex::scratch_size(n) / sizeof(uint64_t) + 1, sizeof(uint64_t)));
        if (!src || !toks || !scratch)
            common::out_of_memory();
    } else {
        memset(small_src, 0, sizeof small_src);
    }
    memcpy(src, text, n);
    /* src is this frame's: the intern table keeps the pointer of the first
       spelling it sees, so identifiers are interned as copies */
    int not_interned = lex::identifiers_not_interned;

    lex::identifiers_not_interned = 1;
    count = lex::tokenize(src, n, toks, scratch);
    lex::identifiers_not_interned = not_interned;
    for (auto &token : common::vspan(toks, count))
        if (token.kind == lex::LexTokenIdentifier)
            token.id = port::intern_copy(src + token.off, token.len);
    *first = c->nlzt;
    for (const auto &token : common::vspan(toks, count)) {
        pp::Ptok t{};

        memset(&t, 0, sizeof t);
        t.s = src + token.off;
        t.len = token.len;
        t.id = token.id;
        t.loc = loc;
        t.kind = token.kind;
        t.flags = token.flags & static_cast<uint8_t>(~lex::LexTokenFlagSpliced);
        cc::lazy_body_token_append(c, &t);
    }
    if (src != small_src) {
        free(src);
        free(toks);
        free(scratch);
    }
}

/* the body's expression, parsed in the scope the caller made */
static uint32_t body_parse(cc::Context *c, const char *text, uint32_t loc)
{
    std::array<pp::Ptok, 4> saved;
    int ntk = c->ntk;
    uint32_t prevloc = c->previous.loc, first = 0, n = 0;
    uint8_t prevflags = c->previous.flags;
    bool lz_on = c->lz_on, lz_hc = c->lz_hc;
    uint32_t lzc = c->lzc, lze = c->lze;
    pp::Lazy lzz = c->lzz;
    cc::RecoveryPoint *rec = c->rec;

    uint32_t fn = c->fn;

    cc::body_tokens_append(c, text, loc, &first);
    memcpy(saved.data(), c->tk, sizeof saved);
    if (!fn) {
        /* the C++ front end lowers with no function being parsed; a statement
           expression wants one */
        c->fn = cc::symbol_new(c, cc::AstSymbolFunction, 0,
                               cc::type_basic(cc::AstTypeVoid), loc);
    }
    c->in_body++;
    c->lz_on = true;
    c->lz_hc = false;
    c->lzc = first;
    c->lze = c->nlzt;
    c->rec = nullptr; /* another token stream: no recovery outside the body */
    cc::token_fetch(c, &c->tk[0]);
    c->ntk = 1;
    n = cc::expr(c);
    c->in_body--;
    c->fn = fn;
    if (!cc::token_is(c, lex::LexTokenEof))
        cc::report_error(
            c, loc, "internal error: builtin body '%s' is not one expression",
            text);
    c->rec = rec;
    c->lz_on = lz_on;
    c->lz_hc = lz_hc;
    c->lzc = lzc;
    c->lze = lze;
    c->lzz = lzz;
    memcpy(c->tk, saved.data(), sizeof saved);
    c->ntk = ntk;
    c->previous.loc = prevloc;
    c->previous.flags = prevflags;
    return n;
}

static const char *body_ordinal(uint32_t i)
{
    static std::array<const char *const, cc::BodyParamsMax> names = {
        "1st", "2nd", "3rd", "4th", "5th", "6th"};

    return names[i];
}

/* argument `index` of a builtin whose parameter there is `pointee *`: the
   conversion and diagnostics of an argument to a parameter of that type
   (clang: incompatible pointer types are an error, a discarded qualifier a
   warning).  Also the carry-out of addc/subc where a code generator lowers
   them itself. */
uint32_t builtin_pointer_argument(cc::Context *c, uint32_t a,
                                  cc::AstQualifiedType pointee, uint32_t index,
                                  uint32_t loc)
{
    a = cc::conversion_decay(c, a);
    c->cv_fn = 0;
    c->cv_arg = index;
    c->cv_callee = loc;
    return cc::conversion_apply_as(c, a, cc::type_pointer(c, pointee),
                                   cc::CcConversionContextArgument, loc);
}

static bool body_is_constant(cc::Context *c, uint32_t n)
{
    const cc::Node *x = cc::node_at(c, n);

    if (x->op == cc::AstNodeNumber || x->op == cc::AstNodeFloatNumber)
        return true;
    return x->op == cc::AstNodeCast && x->a && cc::body_is_constant(c, x->a);
}

uint32_t builtin_body_apply(cc::Context *c, const cc::BodyBinding *k,
                            const cc::Builtin *b, const uint32_t *args,
                            uint32_t n, uint32_t loc)
{
    cc::AstQualifiedType result = cc::builtin_signature_type(c, b->sig[0]),
                         t = 0;
    std::array<uint32_t, cc::BodyParamsMax> value;
    std::array<uint32_t, cc::BodyParamsMax> pre;
    uint32_t e = 0;
    unsigned np = cc::builtin_body_arity(k);
    const char *name = k->names;

    if (n != np || n > cc::BodyParamsMax) {
        cc::report_delayed_bug(c, loc, "builtin body: argument count");
        return cc::node_error_new(c, loc);
    }
    for (uint32_t i = 0; i < n; i++)
        if (cc::node_is_error(c, args[i]))
            return cc::node_error_new(c, loc);
    t = result;
    if (k->type == cc::BodyTArgument)
        t = cc::ast_type_unqualified(
            cc::node_at(c, cc::conversion_decay(c, args[0]))->ty);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = cc::conversion_decay(c, args[i]);

        switch (k->params[i]) {
        case 'F':
            if (!cc::type_is_float(c, cc::node_at(c, a)->ty)) {
                cc::report_error(c, cc::node_at(c, a)->loc,
                                 "floating point classification requires "
                                 "argument of floating point type (passed in "
                                 "'%s')",
                                 cc::tyname(c, cc::node_at(c, a)->ty));
                return cc::node_error_new(c, loc);
            }
            break;
        case 'U':
            if (!cc::type_is_integer(c, cc::node_at(c, a)->ty) ||
                cc::type_is_signed(c, cc::node_at(c, a)->ty) ||
                cc::type_kind(c, cc::node_at(c, a)->ty) == cc::AstTypeBool ||
                cc::type_kind(c, cc::node_at(c, a)->ty) == cc::AstTypeEnum) {
                cc::report_error(
                    c, cc::node_at(c, a)->loc,
                    "%s argument must be a scalar unsigned integer type",
                    cc::body_ordinal(i));
                return cc::node_error_new(c, loc);
            }
            break;
        case 'P':
            a = cc::builtin_pointer_argument(c, a, t, i, loc);
            if (cc::node_is_error(c, a))
                return cc::node_error_new(c, loc);
            break;
        default:
            c->cv_fn = 0;
            c->cv_arg = i;
            c->cv_callee = loc;
            a = cc::conversion_apply_as(c, a, t,
                                        cc::CcConversionContextArgument, loc);
            break;
        }
        /* once, in order: a constant as it is, a name that cannot change
           (no store in the body) as it is, anything else in a temporary */
        pre[i] = 0;
        value[i] = a;
        if (!cc::body_is_constant(c, a) &&
            (k->stores || !cc::lowering_is_pure(c, a, 0)))
            value[i] = cc::lowering_save(c, a, &pre[i]);
    }
    cc::scope_open(c);
    {
        uint32_t s = cc::symbol_new(c, cc::AstSymbolTypedef,
                                    port::intern_cstr("__T"), t, loc);

        c->syms[s].sc = cc::AstStorageTypedef;
        c->syms[s].flags |=
            cc::AstSymbolFlagReferenced; /* (no -Wunused-local-typedef) */
        cc::symbol_bind(c, s);
    }
    if (k->type == cc::BodyTArgument && cc::type_is_integer(c, t)) {
        uint32_t s = cc::symbol_new(c, cc::AstSymbolBodyArgument,
                                    port::intern_cstr("__N"),
                                    cc::type_basic(cc::AstTypeInt), loc);

        c->syms[s].body =
            cc::node_integer_new(c, cc::type_integer_bits(c, t),
                                 cc::type_basic(cc::AstTypeInt), loc);
        cc::symbol_bind(c, s);
    }
    for (uint32_t i = 0; i < n; i++) {
        std::array<char, 16> word;
        size_t len = 0;
        uint32_t s = 0;

        while (name[len] && name[len] != ' ')
            len++;
        if (len >= sizeof word)
            VBUG("a builtin body parameter name is too long");
        memcpy(word.data(), name, len);
        word[len] = 0;
        name += len + (name[len] == ' ');
        s = cc::symbol_new(c, cc::AstSymbolBodyArgument,
                           port::intern_cstr(word.data()),
                           cc::node_at(c, value[i])->ty, loc);
        c->syms[s].body = value[i];
        cc::symbol_bind(c, s);
    }
    e = cc::body_parse(c, k->text, loc);
    cc::scope_close_prototype(c);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    for (int i = static_cast<int>(n) - 1; i >= 0; i--)
        e = cc::lowering_sequence(c, pre[static_cast<size_t>(i)], e);
    return e;
}

/*
 * x86-64: functions clang's <emmintrin.h>, <xmmintrin.h> and <prfchwintrin.h>
 * only declare (TARGET_HEADER_BUILTIN), and __rdtsc, which no header declares:
 * a call is the instruction.  __builtin_ia32_rdtscp too (builtins-x86.cpp).  A program's own definition (vcc's headers for
 * Windows) is called as any function.
 */
struct X86HeaderBody {
    const char *name;
    const char *text; /* __x: the parameter */
    char result;      /* a signature letter */
    uint8_t params;   /* 0 or 1 */
};

#define X86_ASM(text) "({ __asm__ __volatile__(\"" text "\" ::: \"memory\"); })"

static const auto x86_header_bodies = std::to_array<const cc::X86HeaderBody>({
    {.name = "__rdtsc",
     .text =
         "({ unsigned __l, __h; __asm__ __volatile__(\"rdtsc\" : \"=a\"(__l), "
         "\"=d\"(__h)); (unsigned long long)__h << 32 | __l; })",
     .result = 'W',
     .params = 0},
    {.name = "__builtin_ia32_rdtscp",
     .text = "({ unsigned __l, __h, __a; __asm__ __volatile__(\"rdtscp\" : "
             "\"=a\"(__l), \"=d\"(__h), \"=c\"(__a)); *__x = __a; "
             "(unsigned long long)__h << 32 | __l; })",
     .result = 'W',
     .params = 1},
    {.name = "_m_prefetch",
     .text = "__builtin_prefetch(__x, 0, 3)",
     .result = 'v',
     .params = 1},
    {.name = "_m_prefetchw",
     .text = "__builtin_prefetch((const void *)__x, 1, 3)",
     .result = 'v',
     .params = 1},
    {.name = "_mm_clflush",
     .text = "({ __asm__ __volatile__(\"clflush %0\" :: "
             "\"m\"(*(const volatile char *)__x) : \"memory\"); })",
     .result = 'v',
     .params = 1},
    {.name = "_mm_getcsr",
     .text =
         "({ unsigned __r; __asm__ __volatile__(\"stmxcsr %0\" : \"=m\"(__r)); "
         "__r; })",
     .result = 'u',
     .params = 0},
    {.name = "_mm_lfence",
     .text = X86_ASM("lfence"),
     .result = 'v',
     .params = 0},
    {.name = "_mm_mfence",
     .text = X86_ASM("mfence"),
     .result = 'v',
     .params = 0},
    {.name = "__builtin_ia32_pause",
     .text = X86_ASM("pause"),
     .result = 'v',
     .params = 0},
    {.name = "__builtin_ia32_clflush",
     .text = "({ __asm__ __volatile__(\"clflush %0\" :: "
             "\"m\"(*(const volatile char *)__x) : \"memory\"); })",
     .result = 'v',
     .params = 1},
    {.name = "__builtin_ia32_rdtsc",
     .text =
         "({ unsigned __a, __d; __asm__ __volatile__(\"rdtsc\" : \"=a\"(__a), "
         "\"=d\"(__d)); ((unsigned long long)__d << 32) | __a; })",
     .result = 'W',
     .params = 0},
    {.name = "_mm_pause", .text = X86_ASM("pause"), .result = 'v', .params = 0},
    {.name = "_mm_setcsr",
     .text = R"(({ __asm__ __volatile__("ldmxcsr %0" :: "m"(__x)); }))",
     .result = 'v',
     .params = 1},
    {.name = "_mm_sfence",
     .text = X86_ASM("sfence"),
     .result = 'v',
     .params = 0},
});

#undef X86_ASM

int x86_header_body_params(const char *name, size_t length)
{
    for (const auto &body : cc::x86_header_bodies)
        if (strlen(body.name) == length && !memcmp(body.name, name, length))
            return body.params;
    return -1;
}

uint32_t x86_header_call_build(cc::Context *c, const char *name, size_t length,
                               const uint32_t *args, uint32_t n, uint32_t loc)
{
    const cc::X86HeaderBody *k = nullptr;

    if (!cc::target_is_x86_64(c) || length < 7 || name[0] != '_')
        return 0;
    for (const auto &body : cc::x86_header_bodies) {
        const cc::X86HeaderBody *b = &body;

        if (strlen(b->name) == length && !memcmp(b->name, name, length)) {
            k = b;
            break;
        }
    }
    /* (declared with another number of parameters: the program's function) */
    if (!k || n != k->params || (n && cc::node_is_error(c, args[0])))
        return 0;

    cc::AstQualifiedType result = cc::builtin_signature_type(c, k->result);
    uint32_t pre = 0, value = 0, e = 0;

    if (n) {
        value = cc::conversion_decay(c, args[0]);
        /* ldmxcsr's memory operand wants an lvalue: always a temporary */
        value = cc::lowering_save(c, value, &pre);
    }
    cc::scope_open(c);
    if (n) {
        uint32_t s = cc::symbol_new(c, cc::AstSymbolBodyArgument,
                                    port::intern_cstr("__x"),
                                    cc::node_at(c, value)->ty, loc);

        c->syms[s].body = value;
        cc::symbol_bind(c, s);
    }
    e = cc::body_parse(c, k->text, loc);
    cc::scope_close_prototype(c);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    if (pre)
        e = cc::lowering_sequence(c, pre, e);
    return e;
}

} // namespace cc

namespace cc
{
/* SSE4.2's string compares (__builtin_ia32_pcmp[ie]str*128): kind 0 the
 * index in ecx, 1 the mask in xmm0, 2-6 a flag (above, carry, overflow,
 * sign, zero), 8 the explicit-length form (lengths in eax and edx); imm the
 * constant control.  A call is an asm body of the instruction, each operand
 * evaluated once. */
uint32_t x86_pcmpstr_body_build(cc::Context *c, unsigned kind, unsigned imm,
                                const uint32_t *args,
                                cc::AstQualifiedType result, uint32_t loc)
{
    static std::array<const char *const, 4> names = {"__a", "__la", "__b",
                                                     "__lb"};
    static std::array<const char *const, 7> sets = {
        "", "", "seta", "setc", "seto", "sets", "setz"};
    unsigned what = kind & 7;
    const char *letter = "i";
    const char *lengths = "";
    std::array<uint32_t, 4> pre = {0, 0, 0, 0};
    uint32_t bound[4] = {args[0], 0, args[1], 0};

    if (kind & 8) {
        letter = "e";
        lengths = R"(, "a"(__la), "d"(__lb))";
        for (unsigned i = 0; i < 4; i++)
            bound[i] = args[i];
    }
    char text[512];
    if (what == 0) {
        snprintf(text, sizeof text,
                 "({ int __r; __asm__(\"pcmp%sstri $%u, %%2, %%1\" : "
                 "\"=c\"(__r) : \"x\"(__a), \"x\"(__b)%s : \"cc\"); __r; })",
                 letter, imm, lengths);
    } else if (what == 1) {
        snprintf(text, sizeof text,
                 "({ __typeof__(__a) __r; __asm__(\"pcmp%sstrm $%u, %%2, "
                 "%%1\\n\\tmovdqa %%%%xmm0, %%0\" : \"=x\"(__r) : \"x\"(__a), "
                 "\"x\"(__b)%s : \"xmm0\", \"cc\"); __r; })",
                 letter, imm, lengths);
    } else {
        snprintf(text, sizeof text,
                 "({ unsigned char __r; __asm__(\"pcmp%sstri $%u, %%2, "
                 "%%1\\n\\t%s %%0\" : \"=q\"(__r) : \"x\"(__a), \"x\"(__b)%s "
                 ": \"ecx\", \"cc\"); (int)__r; })",
                 letter, imm, sets[what], lengths);
    }
    cc::scope_open(c);
    for (unsigned i = 0; i < 4; i++) {
        if (!bound[i])
            continue;
        uint32_t value = cc::conversion_decay(c, bound[i]);
        value = cc::lowering_save(c, value, &pre[i]);
        uint32_t s = cc::symbol_new(c, cc::AstSymbolBodyArgument,
                                    port::intern_cstr(names[i]),
                                    cc::node_at(c, value)->ty, loc);
        c->syms[s].body = value;
        cc::symbol_bind(c, s);
    }
    uint32_t e = cc::body_parse(c, text, loc);
    cc::scope_close_prototype(c);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    for (unsigned i = 4; i-- > 0;) /* (in the arguments' order) */
        e = cc::lowering_sequence(c, pre[i], e);
    return e;
}
} // namespace cc

namespace cc
{
/* clang's type-generic vector builtins with no instruction of their own in the
 * code generator (__builtin_elementwise_popcount, bitreverse, clzg, ctzg, fshl,
 * fshr, fma, sqrt; __builtin_reduce_mul): a body of one scalar operation per
 * lane, an integer's in the lane's unsigned type, as LLVM expands them.  op
 * names the builtin without its prefix; args[0] is a vector of lanes lanes of
 * bytes bytes, or with no lanes one scalar; 0 when op is none of them. */
uint32_t lanes_body_build(cc::Context *c, const char *op, const uint32_t *args,
                          uint32_t n, unsigned lanes, unsigned bytes,
                          bool integer, cc::AstQualifiedType result,
                          uint32_t loc)
{
    static std::array<const char *const, 3> names = {"__a", "__b", "__c"};
    static std::array<const char *const, 9> unsigned_types = {
        "", "unsigned char",     "unsigned short", "", "unsigned int", "", "",
        "", "unsigned long long"};
    if (n > 3 || lanes > 64)
        return 0;
    /* the C library's suffix of the lane's floating type */
    const char *suffix = "";
    const char *u = "";
    if (integer) {
        if (bytes > 8 || !unsigned_types[bytes][0])
            return 0;
        u = unsigned_types[bytes];
    } else if (bytes == 4) {
        suffix = "f";
    } else if (bytes == 16) {
        suffix = "l";
    } else if (bytes != 8) {
        return 0;
    }
    const char *reg = "d";
    if (bytes == 4)
        reg = "s";
    unsigned bits = 8 * bytes;
    bool reduce = !strcmp(op, "reduce_mul");
    if (reduce && !lanes)
        return 0;
    std::array<char, 256> lane;
    char *text = static_cast<char *>(malloc(64 * 256 + 256));
    size_t at = 0;

    if (!text)
        return 0;
    if (reduce)
        at += static_cast<size_t>(
            snprintf(text, 256, "((__typeof__(__a[0]))(1ull"));
    else if (lanes)
        at += static_cast<size_t>(snprintf(text, 256, "((__typeof__(__a)){"));
    else
        at += static_cast<size_t>(snprintf(text, 256, "((__typeof__(__a))("));
    unsigned count = lanes;
    if (!lanes)
        count = 1;
    for (unsigned i = 0; i < count; i++) {
        int w = -1;
        /* the lane of each argument */
        std::array<char, 8> x = {};
        if (lanes)
            snprintf(x.data(), x.size(), "[%u]", i);
        const char *l = x.data();
        if (i && !reduce)
            text[at++] = ',';
        if (reduce)
            w = snprintf(lane.data(), sizeof lane, " * (%s)__a%s", u, l);
        else if (!integer && !strcmp(op, "elementwise_fma") && n == 3 &&
                 bytes < 16 && !cc::target_is_x86_64(c) &&
                 !pp::target_is_wasm(c->o->target))
            /* (arm64's instruction: the program needs no libm for it) */
            w = snprintf(lane.data(), sizeof lane,
                         "({ __typeof__(__a%s + 0) __r; __asm__(\"fmadd "
                         "%%%s0, %%%s1, %%%s2, %%%s3\" : \"=w\"(__r) : "
                         "\"w\"(__a%s), \"w\"(__b%s), \"w\"(__c%s)); __r; })",
                         l, reg, reg, reg, reg, l, l, l);
        else if (!integer && !strcmp(op, "elementwise_fma") && n == 3)
            w = snprintf(lane.data(), sizeof lane,
                         "__builtin_fma%s(__a%s, __b%s, __c%s)", suffix, l, l,
                         l);
        else if (!integer && !strcmp(op, "elementwise_sqrt") && n == 1 &&
                 !lanes && bytes == 16)
            w = snprintf(lane.data(), sizeof lane, "__builtin_sqrtl(__a)");
        else if (!integer && !strcmp(op, "elementwise_sqrt") && n == 1 && lanes)
            w = snprintf(lane.data(), sizeof lane,
                         "__builtin_elementwise_sqrt(__a%s)", l);
        else if (!integer)
            w = -1;
        else if (!strcmp(op, "elementwise_popcount") && n == 1)
            w = snprintf(lane.data(), sizeof lane,
                         "__builtin_popcountll((%s)__a%s)", u, l);
        else if (!strcmp(op, "elementwise_bitreverse") && n == 1)
            w = snprintf(lane.data(), sizeof lane,
                         "__builtin_bitreverse%u((%s)__a%s)", bits, u, l);
        else if (!strcmp(op, "elementwise_clzg") && n == 1)
            w = snprintf(lane.data(), sizeof lane,
                         "(%s)__a%s ? __builtin_clzll((%s)__a%s) - %u : %u", u,
                         l, u, l, 64 - bits, bits);
        else if (!strcmp(op, "elementwise_clzg") && n == 2)
            w = snprintf(lane.data(), sizeof lane,
                         "(%s)__a%s ? __builtin_clzll((%s)__a%s) - %u : __b%s",
                         u, l, u, l, 64 - bits, l);
        else if (!strcmp(op, "elementwise_ctzg") && n == 1)
            w = snprintf(lane.data(), sizeof lane,
                         "(%s)__a%s ? __builtin_ctzll((%s)__a%s) : %u", u, l, u,
                         l, bits);
        else if (!strcmp(op, "elementwise_ctzg") && n == 2)
            w = snprintf(lane.data(), sizeof lane,
                         "(%s)__a%s ? __builtin_ctzll((%s)__a%s) : __b%s", u, l,
                         u, l, l);
        else if (!strcmp(op, "elementwise_fshl") && n == 3)
            w = snprintf(lane.data(), sizeof lane,
                         "(%s)__c%s %% %u ? (%s)((%s)__a%s << (%s)__c%s "
                         "%% %u | (%s)__b%s >> (%u - (%s)__c%s %% %u)) : __a%s",
                         u, l, bits, u, u, l, u, l, bits, u, l, bits, u, l,
                         bits, l);
        else if (!strcmp(op, "elementwise_fshr") && n == 3)
            w = snprintf(lane.data(), sizeof lane,
                         "(%s)__c%s %% %u ? (%s)((%s)__b%s >> (%s)__c%s "
                         "%% %u | (%s)__a%s << (%u - (%s)__c%s %% %u)) : __b%s",
                         u, l, bits, u, u, l, u, l, bits, u, l, bits, u, l,
                         bits, l);
        if (w < 0) {
            free(text);
            return 0;
        }
        memcpy(text + at, lane.data(), static_cast<size_t>(w));
        at += static_cast<size_t>(w);
    }
    if (lanes && !reduce) {
        memcpy(text + at, "})", 3);
    } else {
        memcpy(text + at, "))", 3);
    }
    std::array<uint32_t, 3> pre = {0, 0, 0};
    cc::scope_open(c);
    for (unsigned i = 0; i < n; i++) {
        uint32_t value = cc::lowering_save(c, args[i], &pre[i]);
        uint32_t s = cc::symbol_new(c, cc::AstSymbolBodyArgument,
                                    port::intern_cstr(names[i]),
                                    cc::node_at(c, value)->ty, loc);
        c->syms[s].body = value;
        cc::symbol_bind(c, s);
    }
    uint32_t e = cc::body_parse(c, text, loc);
    free(text);
    cc::scope_close_prototype(c);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    for (unsigned i = n; i-- > 0;) /* (in the arguments' order) */
        e = cc::lowering_sequence(c, pre[i], e);
    return e;
}
} // namespace cc

namespace cc
{
/* __builtin_arm_rsr64("REG"): an asm body of mrs, as clang's
   llvm.read_register; the register named by a string literal of letters,
   digits and '_' (s1_0_c0_c0_0 forms too); anything else an error, as
   clang's. */
uint32_t arm_rsr_body_build(cc::Context *c, uint32_t arg,
                            cc::AstQualifiedType result, uint32_t loc)
{
    uint32_t m = arg;
    while (cc::node_at(c, m)->op == cc::AstNodeCast ||
           cc::node_at(c, m)->op == cc::AstNodeAddress)
        m = cc::node_at(c, m)->a;
    if (cc::node_at(c, m)->op != cc::AstNodeString) {
        cc::report_error(c, loc, "expression is not a string literal");
        return cc::node_error_new(c, loc);
    }
    const Cstr *name = &c->strs[cc::node_at(c, m)->a];
    bool ok = name->esz == 1 && name->n >= 2 && name->n <= 64;
    for (size_t i = 0; ok && i + 1 < name->n; i++) {
        char ch = name->s[i];
        ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
             (ch >= '0' && ch <= '9') || ch == '_';
    }
    if (!ok) {
        cc::report_error(c, loc, "invalid special register for builtin");
        return cc::node_error_new(c, loc);
    }
    char text[160];
    snprintf(text, sizeof text,
             "({ unsigned long long __r; __asm__ __volatile__(\"mrs %%0, %s\" "
             ": \"=r\"(__r)); __r; })",
             name->s);
    uint32_t e = cc::body_parse(c, text, loc);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    return e;
}

/* __builtin_thread_pointer(): the thread pointer as clang's
   llvm.thread.pointer lowers it, movq %fs:0 on x86-64 Linux and mrs
   TPIDR_EL0 on arm64 Linux and macOS; elsewhere clang has none either
   ("cannot compile this __builtin_thread_pointer yet") */
uint32_t thread_pointer_body_build(cc::Context *c, cc::AstQualifiedType result,
                                   uint32_t loc)
{
    const char *text = nullptr;
    if (c->o->target == pp::PpLinuxX8664)
        text = "({ void *__r; __asm__(\"movq %%fs:0, %0\" : \"=r\"(__r)); "
               "__r; })";
    else if (c->o->target == pp::PpWinArm64) /* (the TEB) */
        text = "({ void *__r; __asm__(\"mov %0, x18\" : \"=r\"(__r)); "
               "__r; })";
    else if (pp::target_is_arm64(c->o->target))
        text = "({ void *__r; __asm__(\"mrs %0, TPIDR_EL0\" : \"=r\"(__r)); "
               "__r; })";
    if (pp::target_is_wasm(c->o->target))
        text =
            "({ __typeof__(sizeof 0) __r; __asm__(\"global.get __tls_base\\n\\t"
            "local.set %0\" : \"=r\"(__r)); (void *)__r; })";
    if (!text) {
        cc::report_error(c, loc,
                         "cannot compile this __builtin_thread_pointer yet");
        return cc::node_error_new(c, loc);
    }
    uint32_t e = cc::body_parse(c, text, loc);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    return e;
}

/* __builtin_flt_rounds() on x86-64: the x87 control word's RC (nearest, down,
   up, zero) as C's 1, 3, 2, 0, as clang reads it (the C++ front end's is
   Lowering::rounding_mode); without x87, C's 1 (nearest), as clang */
uint32_t flt_rounds_body_build(cc::Context *c, cc::AstQualifiedType result,
                               uint32_t loc)
{
    if (!x86_feature_has(cc::x86_features_get(c, c->fn), X86_FEATURE_X87))
        return cc::node_integer_new(c, 1, result, loc);
    uint32_t e = cc::body_parse(
        c,
        "({ unsigned short __w; __asm__ __volatile__(\"fnstcw %0\" : "
        "\"=m\"(__w)); 0x2d >> (__w >> 10 & 3) * 2 & 3; })",
        loc);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    return e;
}

/* __builtin_readcyclecounter() as clang's llvm.readcyclecounter lowers it:
   rdtsc on x86-64, the virtual counter on arm64, 0 on WebAssembly */
uint32_t cycle_counter_body_build(cc::Context *c, cc::AstQualifiedType result,
                                  uint32_t loc)
{
    const char *text =
        "({ unsigned long long __r; __asm__ __volatile__(\"mrs %0, "
        "CNTVCT_EL0\" : \"=r\"(__r)); __r; })";
    if (pp::target_is_x86_64(c->o->target))
        text = "({ unsigned __l, __h; __asm__ __volatile__(\"rdtsc\" : "
               "\"=a\"(__l), \"=d\"(__h)); (unsigned long long)__h << 32 | "
               "__l; })";
    else if (pp::target_is_wasm(c->o->target))
        text = "(0ULL)";
    uint32_t e = cc::body_parse(c, text, loc);
    if (!cc::node_is_error(c, e))
        e = cc::conversion_apply(c, cc::node_rvalue(c, e), result);
    return e;
}
} // namespace cc

} // extern "C++"
