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
#include <string_view>
#include "common/buffer.h"
#include "common/fail.h"
#include "common/print.h"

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
 *   S  the argument converted to the signature's type
 *   L  a string literal
 *   F  a floating argument
 *   U  an unsigned integer argument (__T is its type)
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
    /* on arm64, where that is not `text`; "": clang has none there.  A body
       with one is of the processor, and no other target's. */
    const char *arm64 = {};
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

/* a function of the signature's types, its arguments __x, __y and __z */
static constexpr BodyBinding body_function(const char *spelling,
                                           const char *params, const char *text,
                                           const char *arm64 = {})
{
    return {.spelling = spelling,
            .params = params,
            .names = "__x __y __z",
            .text = text,
            .type = BodyTypeSource::Result,
            .stores = false,
            .a64_native = false,
            .arm64 = arm64};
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
    body_function("__builtin_assume_dereferenceable", "SS", "(void)0"),
    body_function("__builtin_canonicalize", "S", "__x * 1"),
    body_function("__builtin_canonicalizef", "S", "__x * 1"),
    body_function("__builtin_canonicalizel", "S", "__x * 1"),
    body_function("__builtin_char_memchr", "SSS",
                  "(char *)__builtin_memchr(__x, __y, __z)"),
    body_function("__builtin_clzs", "S", "__builtin_clz(__x) - 16"),
    body_function("__builtin_ctzs", "S", "__builtin_ctz(__x)"),
    body_function("__builtin_memcpy_inline", "SSS",
                  "(void)__builtin_memcpy(__x, __y, __z)"),
    body_function("__builtin_memset_inline", "SSS",
                  "(void)__builtin_memset(__x, __y, __z)"),
    body_function("__builtin_verbose_trap", "SS", "__builtin_trap()"),
    /* (clang's passes ask them, and without one the answers are these) */
    body_function("__builtin_allow_runtime_check", "L", "1"),
    body_function("__builtin_allow_sanitize_check", "L", "0"),
    {.spelling = "__builtin_annotation",
     .params = "IL",
     .names = "__x __y",
     .text = "__x",
     .type = BodyTypeSource::Both,
     .stores = false,
     .a64_native = false},
    body_function("__builtin_extend_pointer", "S",
                  "(unsigned long long)(__typeof__(sizeof(0)))__x"),
    body_function("__builtin_frob_return_addr", "S", "__x"),
    body_function("__builtin_readsteadycounter", "", "0"),
    /* the unwinder's: the frame's address after the call that made it, the
       stack pointer's DWARF number, and the registers' sizes by number */
    body_function("__builtin_dwarf_cfa", "",
                  "(char *)__builtin_frame_address(0) + 16", ""),
    body_function("__builtin_dwarf_sp_column", "", "7", "31"),
    body_function("__builtin_init_dwarf_reg_size_table", "S",
                  "(void)__builtin_memset(__x, 8, 17)", ""),
    /* every register a call preserves is saved in the frame */
    body_function("__builtin_unwind_init", "",
                  "({ __asm__ __volatile__(\"\" : : : \"rbx\", \"r12\", "
                  "\"r13\", \"r14\", \"r15\"); })",
                  "({ __asm__ __volatile__(\"\" : : : \"x19\", \"x20\", "
                  "\"x21\", \"x22\", \"x23\", \"x24\", \"x25\", \"x26\", "
                  "\"x27\", \"x28\", \"v8\", \"v9\", \"v10\", \"v11\", "
                  "\"v12\", \"v13\", \"v14\", \"v15\"); })"),
    /* FLT_ROUNDS' numbers into the x87's and SSE's control words, or FPCR */
    body_function(
        "__builtin_set_flt_rounds", "S",
        "({ unsigned short __w; unsigned __m, __r = 201u << (__x * 2 + 4) & "
        "0xc00; __asm__ __volatile__(\"fnstcw %0\" : \"=m\"(__w)); __w = "
        "(unsigned short)((__w & ~0xc00u) | __r); __asm__ "
        "__volatile__(\"fldcw %0\" : : \"m\"(__w)); __asm__ "
        "__volatile__(\"stmxcsr %0\" : \"=m\"(__m)); __m = (__m & ~0x6000u) | "
        "__r << 3; __asm__ __volatile__(\"ldmxcsr %0\" : : \"m\"(__m)); })",
        "({ unsigned long __r; __asm__ __volatile__(\"mrs %0, fpcr\" : "
        "\"=r\"(__r)); __r = (__r & ~0xc00000ul) | (__x - 1ul & 3) << 22; "
        "__asm__ __volatile__(\"msr fpcr, %0\" : : \"r\"(__r)); })"),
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
    if (!type_is_integer(c, t) &&
        !strcmp(k->spelling, "__builtin_annotation")) {
        report_error(c, node_range(c, a).b,
                     "first argument to __builtin_annotation must be an "
                     "integer");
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

static bool body_string_check(Context *c, const BodyBinding *k, uint32_t a,
                              uint32_t loc)
{
    const bool annotates = !strcmp(k->spelling, "__builtin_annotation");
    uint32_t string = a;
    while (node_at(c, string)->op == AstNodeKind::Cast)
        string = node_at(c, string)->a;
    if (node_at(c, string)->op == AstNodeKind::String &&
        (!annotates || c->strs[node_at(c, string)->a].esz == 1))
        return true;
    if (annotates)
        report_error(c, node_range(c, a).b,
                     "second argument to __builtin_annotation must be a "
                     "non-wide string constant");
    else
        report_error(c, loc, "expression is not a string literal");
    return false;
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
    const char *text = k->text;
    if (k->arm64 && !target_is_x86_64(c)) {
        text = k->arm64;
        if (!pp::target_is_arm64(c->o->target) || !*text) {
            report_error(c, loc, "builtin is not supported on this target");
            return node_error_new(c, loc);
        }
    }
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
        case 'L':
            if (!body_string_check(c, k, a, loc))
                return node_error_new(c, loc);
            break;
        case 'P':
            a = builtin_pointer_argument(c, a, t, i, loc);
            if (node_is_error(c, a))
                return node_error_new(c, loc);
            break;
        default: {
            AstQualifiedType to = t;
            if (k->params[i] == 'S')
                to = builtin_signature_type(c, b->sig[1 + i]);
            c->cv_fn = 0;
            c->cv_arg = i;
            c->cv_callee = loc;
            a = conversion_apply_as(c, a, to, ConversionContext::Argument, loc);
            if (node_is_error(c, a) ||
                !constant_argument_check(c, b, i, a, false, loc))
                return node_error_new(c, loc);
            break;
        }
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
    uint32_t e = body_parse(c, text, loc);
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
/* a lane's text (frontend/lane-builtins.h) with its operands in it */
struct LaneText {
    const char *unsigned_type; /* of an integer lane */
    const char *suffix;        /* of a floating-point lane's functions */
    unsigned bits;
    bool second;
};

static void lane_append(common::Buffer *out, const char *lane,
                        const LaneText &of, std::string_view a,
                        std::string_view b, std::string_view index)
{
    for (; *lane; lane++) {
        if (*lane != '$') {
            common::buffer_append(out, lane, 1);
            continue;
        }
        char letter = *++lane;
        if (letter == 'z')
            letter = of.second ? 'b' : 'n';
        switch (letter) {
        case 'a':
            common::print(out, a, index);
            break;
        case 'b':
            common::print(out, b, index);
            break;
        case 'c':
            common::print(out, "__c", index);
            break;
        case 'u':
            common::print(out, of.unsigned_type);
            break;
        case 'n':
            common::print(out, of.bits);
            break;
        case 'f':
            common::print(out, of.suffix);
            break;
        default:
            VBUG("no such operand of a lane");
        }
    }
}

/* A type-generic vector builtin with no instruction of its own in the code
   generator: a scalar operation per lane, as LLVM expands them.  args[0] is a
   vector or, but for a reduction, a scalar; 0: a lane of this type has none */
uint32_t lanes_body_build(Context *c, const frontend::LaneBuiltin &row,
                          common::VspanRange<const uint32_t> args,
                          AstQualifiedType result, uint32_t loc)
{
    using Form = frontend::LaneForm;
    static constexpr std::array<const char *, 3> names = {"__a", "__b", "__c"};
    static constexpr std::array<const char *, 9> unsigned_types = {
        "", "unsigned char",     "unsigned short", "", "unsigned int", "", "",
        "", "unsigned long long"};
    AstQualifiedType element = ast_type_unqualified(node_at(c, args[0])->ty);
    uint64_t lanes = 0;
    if (type_is_vector(c, element)) {
        const uint64_t size = type_size(c, element);
        element = type_at(c, element)->base;
        lanes = size / type_size(c, element);
    }
    const uint64_t bytes = type_size(c, element);
    const bool integer = row.operand == frontend::LaneOperand::Integer;
    const AstTypeKind kind = type_kind(c, element);
    const std::string_view name = row.name;
    LaneText of = {.unsigned_type = "",
                   .suffix = "",
                   .bits = static_cast<unsigned>(8 * bytes),
                   .second = args.size() > 1};
    if (lanes > 64 || args.size() > names.size())
        return 0;
    if (integer) {
        if (bytes > 8 || !unsigned_types[bytes][0])
            return 0;
        of.unsigned_type = unsigned_types[bytes];
    } else if (kind == AstTypeKind::Float) {
        of.suffix = "f";
    } else if (kind == AstTypeKind::Float16) {
        of.suffix = "f16";
    } else if (kind == AstTypeKind::Float128) {
        of.suffix = "f128";
    } else if (kind == AstTypeKind::LongDouble) {
        of.suffix = "l";
    } else if (kind != AstTypeKind::Double) {
        return 0;
    }
    const char *lane = row.lane;
    if (name == "__builtin_elementwise_sqrt" && lanes && bytes < 16)
        lane = "__builtin_elementwise_sqrt($a)";
    /* (arm64's instruction: the program needs no libm for it) */
    const bool instruction = pp::target_is_arm64(c->o->target);
    if (name == "__builtin_elementwise_fma" && instruction && bytes == 4)
        lane = "({ float __r; __asm__(\"fmadd %s0, %s1, %s2, %s3\" : "
               "\"=w\"(__r) : \"w\"($a), \"w\"($b), \"w\"($c)); __r; })";
    else if (name == "__builtin_elementwise_fma" && instruction && bytes == 8)
        lane = "({ double __r; __asm__(\"fmadd %d0, %d1, %d2, %d3\" : "
               "\"=w\"(__r) : \"w\"($a), \"w\"($b), \"w\"($c)); __r; })";
    common::OwnedBuffer text;
    if (row.form == Form::Smallest) {
        common::print(text.get(), "({ __typeof__(__a[0]) __r = __a[0]; ");
        for (uint64_t i = 1; i < lanes; i++) {
            common::print(text.get(), "{ __typeof__(__r) __n = __a[", i,
                          "]; __r = ");
            lane_append(text.get(), lane, of, "__r", "__n", "");
            common::print(text.get(), "; } ");
        }
        common::print(text.get(), "__r; })");
    } else if (row.form == Form::Sum) {
        common::print(text.get(), "(__typeof__(__a[0]))(",
                      of.second ? "__b" : row.none);
        for (uint64_t i = 0; i < lanes; i++) {
            lane_append(text.get(), lane, of, "", "", "");
            common::print(text.get(), "__a[", i, "]");
        }
        common::print(text.get(), ")");
    } else if (lanes) {
        common::print(text.get(), "((__typeof__(__a)){");
        for (uint64_t i = 0; i < lanes; i++) {
            common::OwnedBuffer index;
            common::print(index.get(), "[", i, "]");
            if (i)
                common::print(text.get(), ",");
            lane_append(text.get(), lane, of, "__a", "__b",
                        {index.data(), index.size()});
        }
        common::print(text.get(), "})");
    } else {
        common::print(text.get(), "(__typeof__(__a))(");
        lane_append(text.get(), lane, of, "__a", "__b", "");
        common::print(text.get(), ")");
    }
    std::array<BodyArgument, 3> bound = {};
    uint32_t n = 0;
    for (const uint32_t arg : args) {
        bound[n] = {.name = names[n], .value = arg, .is_operand = true};
        n++;
    }
    return body_call_build(c, text.data(), common::vspan(bound.data(), n),
                           result, loc);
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
