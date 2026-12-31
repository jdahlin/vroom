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

enum class BodyTypeSource : uint8_t {
    Result, /* __T: the builtin's result type (the signature's first letter) */
    Argument, /* __T: the first argument's type, unqualified; __N: its precision in bits (an int constant) */
    Both, /* ... and __T is the result's type too, whatever the signature says */
};

/* params, one letter per parameter:
 *   T  the argument converted to __T
 *   F  a floating argument
 *   U  an unsigned integer argument (__T is its type)
 *   S  the argument converted to the signature's type for it
 *   I  an integer argument (__T is its type)
 *   P  a pointer to __T, converted as an argument to a parameter of that type
 * stores: the body writes through a pointer, so only constants are substituted.
 * a64_native: the arm64 code generators lower it themselves, in one adds/adcs;
 * the body is not used there. */
struct BodyBinding {
    const char *spelling;
    const char *params;
    const char *names; /* the parameters' names in the body, space separated */
    const char *text;  /* one expression; a statement expression for more */
    BodyTypeSource type;
    bool stores;
    bool a64_native;
};

/* x + y + carry-in; the carry out is that of either addition (clang's two uadd.with.overflow) */
static constexpr const char *body_addc =
    "({ __T __r = (__T)(__x + __y); __T __s = (__T)(__r + __ci); "
    "*__co = (__T)((__r < __x) | (__s < __r)); __s; })";
static constexpr const char *body_subc =
    "({ __T __r = (__T)(__x - __y); __T __s = (__T)(__r - __ci); "
    "*__co = (__T)((__x < __y) | (__r < __ci)); __s; })";
static constexpr BodyBinding body_carry(const char *spelling, const char *text)
{
    return {.spelling = spelling,
            .params = "TTTP",
            .names = "__x __y __ci __co",
            .text = text,
            .type = BodyTypeSource::Result,
            .stores = true,
            .a64_native = true};
}

/* arm64's CRC32 instructions (<arm_acle.h>'s __crc32b ... in clang's headers) */
static constexpr BodyBinding body_crc32(const char *spelling, const char *text)
{
    return {.spelling = spelling,
            .params = "SS",
            .names = "__x __y",
            .text = text,
            .type = BodyTypeSource::Result,
            .stores = false,
            .a64_native = false};
}

/* a function of an integer's bits, its one argument __x */
static constexpr BodyBinding
body_bits(const char *spelling, const char *text,
          BodyTypeSource type = BodyTypeSource::Argument,
          const char *params = "U")
{
    return {.spelling = spelling,
            .params = params,
            .names = "__x",
            .text = text,
            .type = type,
            .stores = false,
            .a64_native = false};
}

static const auto body_bindings = std::to_array<const BodyBinding>({
    body_carry("__builtin_addcb", body_addc),
    body_carry("__builtin_addcs", body_addc),
    body_carry("__builtin_addc", body_addc),
    body_carry("__builtin_addcl", body_addc),
    body_carry("__builtin_addcll", body_addc),
    body_carry("__builtin_subcb", body_subc),
    body_carry("__builtin_subcs", body_subc),
    body_carry("__builtin_subc", body_subc),
    body_carry("__builtin_subcl", body_subc),
    body_carry("__builtin_subcll", body_subc),
    /* (a -Wfloat-equal, if vcc gets one, must stay quiet for the text of a body) */
    {.spelling = "__builtin_iszero",
     .params = "F",
     .names = "__x",
     .text = "__x == 0",
     .type = BodyTypeSource::Argument,
     .stores = false,
     .a64_native = false},
    body_bits("__builtin_stdc_leading_zeros",
              "(unsigned)__builtin_clzg(__x, __N)"),
    body_bits("__builtin_stdc_leading_ones",
              "(unsigned)__builtin_clzg((__T)~__x, __N)"),
    body_bits("__builtin_stdc_trailing_zeros",
              "(unsigned)__builtin_ctzg(__x, __N)"),
    body_bits("__builtin_stdc_trailing_ones",
              "(unsigned)__builtin_ctzg((__T)~__x, __N)"),
    /* (one more than the bit's index, 0 for none) */
    body_bits("__builtin_stdc_first_leading_zero",
              "(unsigned)__builtin_clzg((__T)~__x, -1) + 1"),
    body_bits("__builtin_stdc_first_leading_one",
              "(unsigned)__builtin_clzg(__x, -1) + 1"),
    body_bits("__builtin_stdc_first_trailing_zero",
              "(unsigned)__builtin_ctzg((__T)~__x, -1) + 1"),
    body_bits("__builtin_stdc_first_trailing_one",
              "(unsigned)__builtin_ctzg(__x, -1) + 1"),
    body_bits("__builtin_stdc_count_zeros",
              "(unsigned)__builtin_popcountg((__T)~__x)"),
    body_bits("__builtin_stdc_count_ones",
              "(unsigned)__builtin_popcountg(__x)"),
    body_bits("__builtin_stdc_has_single_bit", "__builtin_popcountg(__x) == 1"),
    body_bits("__builtin_stdc_bit_width",
              "(unsigned)(__N - __builtin_clzg(__x, __N))"),
    body_bits("__builtin_stdc_bit_floor",
              "__x ? (__T)((__T)1 << (__N - 1 - __builtin_clzg(__x, 0))) : "
              "(__T)0",
              BodyTypeSource::Both),
    /* (shifted twice: past the width it is 0) */
    body_bits("__builtin_stdc_bit_ceil",
              "__x <= 1 ? (__T)1 : (__T)((__T)((__T)1 << (__N - 1 - "
              "__builtin_clzg((__T)(__x - 1), 0))) << 1)",
              BodyTypeSource::Both),
    /* the 64-bit or 128-bit number's upper bits; a wider _BitInt's by turns */
    body_bits(
        "__builtin_bitreverseg",
        "__builtin_choose_expr(__N <= 32, (__T)(__builtin_bitreverse32("
        "(unsigned)__x) >> (32 - __N & 31)), __builtin_choose_expr(__N <= 64, "
        "(__T)(__builtin_bitreverse64((unsigned long long)__x) >> (64 - __N & "
        "63)), __builtin_choose_expr(__N <= 128, (__T)(((unsigned __int128)"
        "__builtin_bitreverse64((unsigned long long)__x) << 64 | "
        "__builtin_bitreverse64((unsigned long long)((unsigned __int128)__x >> "
        "64))) >> (128 - __N & 127)), ({ __T __v = __x, __r = 0; for (int __i "
        "= 0; __i < __N; __i++) { __r = (__T)(__r << 1 | (__v & 1)); __v >>= "
        "1; } __r; }))))",
        BodyTypeSource::Both, "I"),
    body_bits(
        "__builtin_bswapg",
        "__builtin_choose_expr(__N <= 8, __x, __builtin_choose_expr(__N <= 32, "
        "(__T)(__builtin_bswap32((unsigned)__x) >> (32 - __N & 31)), "
        "__builtin_choose_expr(__N <= 64, (__T)(__builtin_bswap64((unsigned "
        "long long)__x) >> (64 - __N & 63)), __builtin_choose_expr(__N <= 128, "
        "(__T)(((unsigned __int128)__builtin_bswap64((unsigned long long)__x) "
        "<< 64 | __builtin_bswap64((unsigned long long)((unsigned __int128)__x "
        ">> 64))) >> (128 - __N & 127)), ({ __T __v = __x, __r = 0; for (int "
        "__i = 0; __i < __N; __i += 8) { __r = (__T)(__r << 8 | (__v & 255)); "
        "__v >>= 8; } __r; })))))",
        BodyTypeSource::Both, "I"),
    {.spelling = "__builtin_issubnormal",
     .params = "F",
     .names = "__x",
     .text = "__x != 0 && __builtin_isfinite(__x) && !__builtin_isnormal(__x)",
     .type = BodyTypeSource::Argument,
     .stores = false,
     .a64_native = false},
    body_crc32("__builtin_arm_crc32b",
               "({ unsigned __r; __asm__(\"crc32b %w0, %w1, %w2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
    body_crc32("__builtin_arm_crc32h",
               "({ unsigned __r; __asm__(\"crc32h %w0, %w1, %w2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
    body_crc32("__builtin_arm_crc32w",
               "({ unsigned __r; __asm__(\"crc32w %w0, %w1, %w2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
    body_crc32("__builtin_arm_crc32d",
               "({ unsigned __r; __asm__(\"crc32x %w0, %w1, %x2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
    body_crc32("__builtin_arm_crc32cb",
               "({ unsigned __r; __asm__(\"crc32cb %w0, %w1, %w2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
    body_crc32("__builtin_arm_crc32ch",
               "({ unsigned __r; __asm__(\"crc32ch %w0, %w1, %w2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
    body_crc32("__builtin_arm_crc32cw",
               "({ unsigned __r; __asm__(\"crc32cw %w0, %w1, %w2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
    body_crc32("__builtin_arm_crc32cd",
               "({ unsigned __r; __asm__(\"crc32cx %w0, %w1, %x2\" : "
               "\"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"),
});

const BodyBinding *builtin_body_find(const Context *c, const Builtin *b)
{
    if (!b->body)
        return {};
    for (const auto &entry : body_bindings) {
        const BodyBinding *k = &entry;

        if (strcmp(k->spelling, b->name))
            continue;
        if (k->a64_native && pp::target_is_arm64(c->o->target))
            return {};
        return k;
    }
    return {};
}

unsigned builtin_body_arity(const BodyBinding *k)
{
    return static_cast<unsigned>(strlen(k->params));
}

static constexpr int BodyParamsMax = 6;

/* the body's tokens, appended to the lazy-body token array: [*first, c->nlzt) */
static void body_tokens_append(Context *c, const char *text, uint32_t loc,
                               uint32_t *first)
{
    /* (a longer body, lanes_body_build's: on the heap) */
    LocalArray<char, 512> source;
    LocalArray<lex::Token, 512> tokens;
    LocalArray<uint64_t, 512> scratch;
    size_t n = strlen(text);

    source.resize(n + 160);
    tokens.resize_for_overwrite(n + 2);
    scratch.resize_for_overwrite(lex::scratch_size(n) / sizeof(uint64_t) + 1);
    char *src = source.data();
    memcpy(src, text, n);
    /* src is this frame's: the intern table keeps the pointer of the first
       spelling it sees, so identifiers are interned as copies */
    int not_interned = lex::identifiers_not_interned;

    lex::identifiers_not_interned = 1;
    uint32_t count = lex::tokenize(src, n, tokens.data(), scratch.data());
    lex::identifiers_not_interned = not_interned;
    for (auto &token : common::vspan(tokens.data(), count))
        if (token.kind == lex::LexTokenIdentifier)
            token.id = port::intern_copy(src + token.off, token.len);
    *first = c->nlzt;
    for (const auto &token : common::vspan(tokens.data(), count)) {
        pp::Ptok t{};

        memset(&t, 0, sizeof t);
        t.s = src + token.off;
        t.len = token.len;
        t.id = token.id;
        t.loc = loc;
        t.kind = token.kind;
        t.flags = token.flags & static_cast<uint8_t>(~lex::LexTokenFlagSpliced);
        lazy_body_token_append(c, &t);
    }
}

/* the body's expression, parsed in the scope the caller made */
static uint32_t body_parse(Context *c, const char *text, uint32_t loc)
{
    std::array<pp::Ptok, 4> saved;
    int ntk = c->ntk;
    uint32_t prevloc = c->previous.loc, first = 0, n = 0;
    uint8_t prevflags = c->previous.flags;
    bool lz_on = c->lz_on, lz_hc = c->lz_hc;
    uint32_t lzc = c->lzc, lze = c->lze;
    pp::Lazy lzz = c->lzz;
    RecoveryPoint *rec = c->rec;

    uint32_t fn = c->fn;

    body_tokens_append(c, text, loc, &first);
    memcpy(saved.data(), c->tk.data(), sizeof saved);
    if (!fn) {
        /* the C++ front end lowers with no function being parsed; a statement
           expression wants one */
        c->fn = symbol_new(c, AstSymbolKind::Function, 0,
                           type_basic(AstTypeKind::Void), loc);
    }
    c->in_body++;
    c->lz_on = true;
    c->lz_hc = false;
    c->lzc = first;
    c->lze = c->nlzt;
    c->rec = {}; /* another token stream: no recovery outside the body */
    token_fetch(c, &c->tk[0]);
    c->ntk = 1;
    n = expr(c);
    c->in_body--;
    c->fn = fn;
    if (!token_is(c, lex::LexTokenEof))
        report_error(c, loc,
                     "internal error: builtin body '%s' is not one expression",
                     text);
    c->rec = rec;
    c->lz_on = lz_on;
    c->lz_hc = lz_hc;
    c->lzc = lzc;
    c->lze = lze;
    c->lzz = lzz;
    memcpy(c->tk.data(), saved.data(), sizeof saved);
    c->ntk = ntk;
    c->previous.loc = prevloc;
    c->previous.flags = prevflags;
    return n;
}

/* argument n where it is a constant, an integer as its number: a body names
   it as often as it likes, and is a constant too; 0: it is none */
static uint32_t body_constant(Context *c, uint32_t n)
{
    Value value{};
    if (!constant_eval(c, n, &value))
        return 0;
    if (value.kind != ValueKind::Integer ||
        !type_is_integer(c, node_at(c, n)->ty))
        return n;
    return node_integer_new(c, value.i, node_at(c, n)->ty, node_at(c, n)->loc);
}

uint32_t body_call_build(Context *c, const char *text,
                         common::VspanRange<const BodyArgument> args,
                         AstQualifiedType result, uint32_t loc)
{
    std::array<uint32_t, BodyParamsMax> pre = {};
    uint32_t n = 0;
    scope_open(c);
    for (const BodyArgument &arg : args) {
        uint32_t value = conversion_decay(c, arg.value);
        const uint32_t constant = arg.is_operand ? 0 : body_constant(c, value);
        if (constant)
            value = constant;
        else
            value = lowering_save(c, value, &pre[n]);
        n++;
        uint32_t s =
            symbol_new(c, AstSymbolKind::BodyArgument,
                       port::intern_cstr(arg.name), node_at(c, value)->ty, loc);
        c->syms[s].body = value;
        symbol_bind(c, s);
    }
    uint32_t e = body_parse(c, text, loc);
    scope_close_prototype(c);
    if (!node_is_error(c, e))
        e = conversion_apply(c, node_rvalue(c, e), result);
    while (n > 0) /* (in the arguments' order) */
        e = lowering_sequence(c, pre[--n], e);
    return e;
}

static const char *body_ordinal(uint32_t i)
{
    static std::array<const char *const, BodyParamsMax> names = {
        "1st", "2nd", "3rd", "4th", "5th", "6th"};

    return names[i];
}

/* argument `index` of a builtin whose parameter there is `pointee *`: the
   conversion and diagnostics of an argument to a parameter of that type
   (clang: incompatible pointer types are an error, a discarded qualifier a
   warning).  Also the carry-out of addc/subc where a code generator lowers
   them itself. */
uint32_t builtin_pointer_argument(Context *c, uint32_t a,
                                  AstQualifiedType pointee, uint32_t index,
                                  uint32_t loc)
{
    a = conversion_decay(c, a);
    c->cv_fn = 0;
    c->cv_arg = index;
    c->cv_callee = loc;
    return conversion_apply_as(c, a, type_pointer(c, pointee),
                               ConversionContext::Argument, loc);
}

/* argument a, parameter i's, is of the integer type its letter asks for */
static bool body_integer_check(Context *c, const BodyBinding *k, uint32_t a,
                               uint32_t i)
{
    const AstQualifiedType t = node_at(c, a)->ty;
    const bool any = k->params[i] == 'I';
    const AstTypeKind kind = type_kind(c, t);
    if (!any && (kind == AstTypeKind::Bool || kind == AstTypeKind::Enum)) {
        report_error(c, node_range(c, a).b,
                     "%s argument must not be a boolean or enumeration type "
                     "(was '%s')",
                     body_ordinal(i), tyname(c, t));
        return false;
    }
    if (!type_is_integer(c, t) || (!any && type_is_signed(c, t))) {
        report_error(c, node_range(c, a).b,
                     "%s argument must be a scalar %sinteger type (was '%s')",
                     body_ordinal(i), any ? "" : "unsigned ", tyname(c, t));
        return false;
    }
    /* (clang looks through no typedef here; the bytes swap in pairs) */
    const uint32_t bits = type_integer_bits(c, t);
    if (!strcmp(k->spelling, "__builtin_bswapg") &&
        (type_is_bitint(c, t) || type_at(c, t)->n) && bits > 8 && bits % 16) {
        report_error(c, node_range(c, a).b,
                     "_BitInt type '%s' (%u bits) must be a multiple of 16 "
                     "bits for byte swapping",
                     tyname(c, t), bits);
        return false;
    }
    return true;
}

uint32_t builtin_body_apply(Context *c, const BodyBinding *k, const Builtin *b,
                            const uint32_t *args, uint32_t n, uint32_t loc)
{
    AstQualifiedType result = builtin_signature_type(c, b->sig[0]), t = 0;
    std::array<uint32_t, BodyParamsMax> value;
    std::array<uint32_t, BodyParamsMax> pre;
    unsigned np = builtin_body_arity(k);
    const char *name = k->names;

    if (n != np || n > BodyParamsMax) {
        report_delayed_bug(c, loc, "builtin body: argument count");
        return node_error_new(c, loc);
    }
    for (uint32_t i = 0; i < n; i++)
        if (node_is_error(c, args[i]))
            return node_error_new(c, loc);
    t = result;
    if (k->type != BodyTypeSource::Result)
        t = ast_type_unqualified(node_at(c, conversion_decay(c, args[0]))->ty);
    if (k->type == BodyTypeSource::Both)
        result = t;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = conversion_decay(c, args[i]);

        switch (k->params[i]) {
        case 'F':
            if (!type_is_float(c, node_at(c, a)->ty)) {
                report_error(c, node_at(c, a)->loc,
                             "floating point classification requires "
                             "argument of floating point type (passed in "
                             "'%s')",
                             tyname(c, node_at(c, a)->ty));
                return node_error_new(c, loc);
            }
            break;
        case 'I':
        case 'U':
            if (!body_integer_check(c, k, a, i))
                return node_error_new(c, loc);
            break;
        case 'P':
            a = builtin_pointer_argument(c, a, t, i, loc);
            if (node_is_error(c, a))
                return node_error_new(c, loc);
            break;
        default:
            c->cv_fn = 0;
            c->cv_arg = i;
            c->cv_callee = loc;
            a = conversion_apply_as(
                c, a,
                k->params[i] == 'S' ? builtin_signature_type(c, b->sig[i + 1])
                                    : t,
                ConversionContext::Argument, loc);
            break;
        }
        /* once, in order: a constant as it is, a name that cannot change
           (no store in the body) as it is, anything else in a temporary */
        pre[i] = 0;
        value[i] = body_constant(c, a);
        if (value[i])
            continue;
        value[i] = a;
        if (k->stores || !lowering_is_pure(c, a, 0))
            value[i] = lowering_save(c, a, &pre[i]);
    }
    scope_open(c);
    {
        uint32_t s = symbol_new(c, AstSymbolKind::Typedef,
                                port::intern_cstr("__T"), t, loc);

        c->syms[s].sc = AstStorageClass::Typedef;
        c->syms[s].flags |=
            AstSymbolFlagReferenced; /* (no -Wunused-local-typedef) */
        symbol_bind(c, s);
    }
    if (k->type != BodyTypeSource::Result && type_is_integer(c, t)) {
        uint32_t s =
            symbol_new(c, AstSymbolKind::BodyArgument, port::intern_cstr("__N"),
                       type_basic(AstTypeKind::Int), loc);

        c->syms[s].body = node_integer_new(c, type_integer_bits(c, t),
                                           type_basic(AstTypeKind::Int), loc);
        symbol_bind(c, s);
    }
    for (uint32_t i = 0; i < n; i++) {
        std::array<char, 16> word;
        size_t len = 0;

        while (name[len] && name[len] != ' ')
            len++;
        if (len >= sizeof word)
            VBUG("a builtin body parameter name is too long");
        memcpy(word.data(), name, len);
        word[len] = 0;
        name += len + (name[len] == ' ');
        uint32_t s = symbol_new(c, AstSymbolKind::BodyArgument,
                                port::intern_cstr(word.data()),
                                node_at(c, value[i])->ty, loc);
        c->syms[s].body = value[i];
        symbol_bind(c, s);
    }
    uint32_t e = body_parse(c, k->text, loc);
    scope_close_prototype(c);
    if (!node_is_error(c, e))
        e = conversion_apply(c, node_rvalue(c, e), result);
    for (int i = static_cast<int>(n) - 1; i >= 0; i--)
        e = lowering_sequence(c, pre[static_cast<size_t>(i)], e);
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

static const auto x86_header_bodies = std::to_array<const X86HeaderBody>({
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
     .text = R"(({ __asm__ __volatile__("lfence" ::: "memory"); }))",
     .result = 'v',
     .params = 0},
    {.name = "_mm_mfence",
     .text = R"(({ __asm__ __volatile__("mfence" ::: "memory"); }))",
     .result = 'v',
     .params = 0},
    {.name = "__builtin_ia32_pause",
     .text = R"(({ __asm__ __volatile__("pause" ::: "memory"); }))",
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
    {.name = "_mm_pause",
     .text = R"(({ __asm__ __volatile__("pause" ::: "memory"); }))",
     .result = 'v',
     .params = 0},
    {.name = "_mm_setcsr",
     .text = R"(({ __asm__ __volatile__("ldmxcsr %0" :: "m"(__x)); }))",
     .result = 'v',
     .params = 1},
    {.name = "_mm_sfence",
     .text = R"(({ __asm__ __volatile__("sfence" ::: "memory"); }))",
     .result = 'v',
     .params = 0},
});

int x86_header_body_params(const char *name, size_t length)
{
    for (const auto &body : x86_header_bodies)
        if (strlen(body.name) == length && !memcmp(body.name, name, length))
            return body.params;
    return -1;
}

uint32_t x86_header_call_build(Context *c, const char *name, size_t length,
                               const uint32_t *args, uint32_t n, uint32_t loc)
{
    const X86HeaderBody *k = {};

    if (!target_is_x86_64(c) || length < 7 || name[0] != '_')
        return 0;
    for (const auto &body : x86_header_bodies) {
        const X86HeaderBody *b = &body;

        if (strlen(b->name) == length && !memcmp(b->name, name, length)) {
            k = b;
            break;
        }
    }
    /* (declared with another number of parameters: the program's function) */
    if (!k || n != k->params || (n && node_is_error(c, args[0])))
        return 0;

    /* ldmxcsr's memory operand wants an lvalue: always a temporary */
    BodyArgument arg = {.name = "__x", .value = 0, .is_operand = true};
    if (n)
        arg.value = args[0];
    return body_call_build(c, k->text, common::vspan(&arg, n),
                           builtin_signature_type(c, k->result), loc);
}

} // namespace cc

namespace cc
{
/* SSE4.2's string compares (__builtin_ia32_pcmp[ie]str*128): kind 0 the
 * index in ecx, 1 the mask in xmm0, 2-6 a flag (above, carry, overflow,
 * sign, zero), 8 the explicit-length form (lengths in eax and edx); imm the
 * constant control.  A call is an asm body of the instruction, each operand
 * evaluated once. */
uint32_t x86_pcmpstr_body_build(Context *c, unsigned kind, unsigned imm,
                                const uint32_t *args, AstQualifiedType result,
                                uint32_t loc)
{
    static std::array<const char *const, 7> sets = {
        "", "", "seta", "setc", "seto", "sets", "setz"};
    unsigned what = kind & 7;
    const char *letter = "i";
    const char *lengths = "";
    std::array<BodyArgument, 4> bound = {
        {{.name = "__a", .value = args[0], .is_operand = true},
         {.name = "__b", .value = args[1], .is_operand = true}}};
    uint32_t n = 2;

    if (kind & 8) {
        letter = "e";
        lengths = R"(, "a"(__la), "d"(__lb))";
        bound = {{{.name = "__a", .value = args[0], .is_operand = true},
                  {.name = "__la", .value = args[1], .is_operand = true},
                  {.name = "__b", .value = args[2], .is_operand = true},
                  {.name = "__lb", .value = args[3], .is_operand = true}}};
        n = 4;
    }
    std::array<char, 512> text;
    if (what == 0) {
        snprintf(text.data(), sizeof text,
                 "({ int __r; __asm__(\"pcmp%sstri $%u, %%2, %%1\" : "
                 "\"=c\"(__r) : \"x\"(__a), \"x\"(__b)%s : \"cc\"); __r; })",
                 letter, imm, lengths);
    } else if (what == 1) {
        snprintf(text.data(), sizeof text,
                 "({ __typeof__(__a) __r; __asm__(\"pcmp%sstrm $%u, %%2, "
                 "%%1\\n\\tmovdqa %%%%xmm0, %%0\" : \"=x\"(__r) : \"x\"(__a), "
                 "\"x\"(__b)%s : \"xmm0\", \"cc\"); __r; })",
                 letter, imm, lengths);
    } else {
        snprintf(text.data(), sizeof text,
                 "({ unsigned char __r; __asm__(\"pcmp%sstri $%u, %%2, "
                 "%%1\\n\\t%s %%0\" : \"=q\"(__r) : \"x\"(__a), \"x\"(__b)%s "
                 ": \"ecx\", \"cc\"); (int)__r; })",
                 letter, imm, sets[what], lengths);
    }
    return body_call_build(c, text.data(), common::vspan(bound.data(), n),
                           result, loc);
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
uint32_t lanes_body_build(Context *c, const char *op, const uint32_t *args,
                          uint32_t n, unsigned lanes, unsigned bytes,
                          bool integer, AstQualifiedType result, uint32_t loc)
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
    common::Owned<common::vector<char>> body;
    body.resize(64 * 256 + 256);
    char *text = body.data();
    size_t at = 0;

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
                 bytes < 16 && !target_is_x86_64(c) &&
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
        if (w < 0)
            return 0;
        memcpy(text + at, lane.data(), static_cast<size_t>(w));
        at += static_cast<size_t>(w);
    }
    if (lanes && !reduce) {
        memcpy(text + at, "})", 3);
    } else {
        memcpy(text + at, "))", 3);
    }
    std::array<BodyArgument, 3> bound = {};
    for (unsigned i = 0; i < n; i++)
        bound[i] = {.name = names[i], .value = args[i], .is_operand = true};
    return body_call_build(c, text, common::vspan(bound.data(), n), result,
                           loc);
}
} // namespace cc

namespace cc
{
/* __builtin_arm_rsr64("REG"): an asm body of mrs, as clang's
   llvm.read_register; the register named by a string literal of letters,
   digits and '_' (s1_0_c0_c0_0 forms too); anything else an error, as
   clang's. */
uint32_t arm_rsr_body_build(Context *c, uint32_t arg, AstQualifiedType result,
                            uint32_t loc)
{
    uint32_t m = arg;
    while (node_at(c, m)->op == AstNodeKind::Cast ||
           node_at(c, m)->op == AstNodeKind::Address)
        m = node_at(c, m)->a;
    if (node_at(c, m)->op != AstNodeKind::String) {
        report_error(c, loc, "expression is not a string literal");
        return node_error_new(c, loc);
    }
    const Cstr *name = &c->strs[node_at(c, m)->a];
    bool ok = name->esz == 1 && name->n >= 2 && name->n <= 64;
    for (size_t i = 0; ok && i + 1 < name->n; i++) {
        char ch = name->s[i];
        ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
             (ch >= '0' && ch <= '9') || ch == '_';
    }
    if (!ok) {
        report_error(c, loc, "invalid special register for builtin");
        return node_error_new(c, loc);
    }
    std::array<char, 160> text;
    snprintf(text.data(), sizeof text,
             "({ unsigned long long __r; __asm__ __volatile__(\"mrs %%0, %s\" "
             ": \"=r\"(__r)); __r; })",
             name->s);
    uint32_t e = body_parse(c, text.data(), loc);
    if (!node_is_error(c, e))
        e = conversion_apply(c, node_rvalue(c, e), result);
    return e;
}

/* __builtin_thread_pointer(): the thread pointer as clang's
   llvm.thread.pointer lowers it, movq %fs:0 on x86-64 Linux and mrs
   TPIDR_EL0 on arm64 Linux and macOS; elsewhere clang has none either
   ("cannot compile this __builtin_thread_pointer yet") */
uint32_t thread_pointer_body_build(Context *c, AstQualifiedType result,
                                   uint32_t loc)
{
    const char *text = {};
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
        report_error(c, loc,
                     "cannot compile this __builtin_thread_pointer yet");
        return node_error_new(c, loc);
    }
    uint32_t e = body_parse(c, text, loc);
    if (!node_is_error(c, e))
        e = conversion_apply(c, node_rvalue(c, e), result);
    return e;
}

/* __builtin_flt_rounds() on x86-64: the x87 control word's RC (nearest, down,
   up, zero) as C's 1, 3, 2, 0, as clang reads it (the C++ front end's is
   Lowering::rounding_mode); without x87, C's 1 (nearest), as clang */
uint32_t flt_rounds_body_build(Context *c, AstQualifiedType result,
                               uint32_t loc)
{
    if (!x86_feature_has(x86_features_get(c, c->fn), X86_FEATURE_X87))
        return node_integer_new(c, 1, result, loc);
    uint32_t e = body_parse(
        c,
        "({ unsigned short __w; __asm__ __volatile__(\"fnstcw %0\" : "
        "\"=m\"(__w)); 0x2d >> (__w >> 10 & 3) * 2 & 3; })",
        loc);
    if (!node_is_error(c, e))
        e = conversion_apply(c, node_rvalue(c, e), result);
    return e;
}

/* __builtin_readcyclecounter() as clang's llvm.readcyclecounter lowers it:
   rdtsc on x86-64, the virtual counter on arm64, 0 on WebAssembly */
uint32_t cycle_counter_body_build(Context *c, AstQualifiedType result,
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
    uint32_t e = body_parse(c, text, loc);
    if (!node_is_error(c, e))
        e = conversion_apply(c, node_rvalue(c, e), result);
    return e;
}
} // namespace cc

} // extern "C++"
