/*
 * builtin-bodies.h: the builtins whose behaviour is C over other builtins, as
 * text that both front ends parse.  C replaces a call by the body, parsed at
 * the call (frontend/cplusplus/c/builtin-body.cpp); a C++ translation unit
 * that names one gets its function, an always_inline one
 * (frontend/cplusplus/parser/builtin-definitions.cpp).  A unit that names
 * none pays nothing for them.
 */
#pragma once

#include <array>
#include <stdint.h>
#include <string_view>

namespace frontend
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
 *   B  ... or a bool
 *   I  an integer argument (__T is its type)
 *   P  a pointer to __T, converted as an argument to a parameter of that type
 * stores: the body writes through a pointer, so only constants are substituted.
 * a64_native: the arm64 code generators lower it themselves, in one adds/adcs;
 * the body is not used there. */
/* C++'s declaration of the function whose body returns the text: a template
   for a type-generic one.  Without `returns` C++ has the builtin some other
   way */
struct CxxDeclaration {
    const char *returns = "";
    const char *parameters = "";
    const char *template_head = "";
    const char *check = ""; /* what is asserted of the template's arguments */
    bool constant = false;  /* a function constant expressions call */
};

struct BodyBinding {
    const char *spelling;
    /* C's (Builtin::sig), the result's type first; "": the builtin has more to
       check, and a row of its own (c/builtins-registry.cpp) */
    const char *signature = "";
    bool constant = false; /* a constant expression in C */
    const char *params;
    const char *names; /* the parameters' names in the body, space separated */
    const char *text;  /* one expression; a statement expression for more */
    BodyTypeSource type;
    bool stores;
    bool a64_native;
    /* on arm64, where that is not `text`; "": clang has none there.  A body
       with one is of the processor, and no other target's. */
    const char *arm64 = {};
    CxxDeclaration cxx = {};
};

/* x + y + carry-in; the carry out is that of either addition (clang's two uadd.with.overflow) */
inline constexpr const char *body_addc =
    "({ __T __r = (__T)(__x + __y); __T __s = (__T)(__r + __ci); "
    "*__co = (__T)((__r < __x) | (__s < __r)); __s; })";
inline constexpr const char *body_subc =
    "({ __T __r = (__T)(__x - __y); __T __s = (__T)(__r - __ci); "
    "*__co = (__T)((__x < __y) | (__r < __ci)); __s; })";
inline constexpr BodyBinding body_carry(const char *spelling,
                                        const char *signature, const char *text)
{
    return {.spelling = spelling,
            .signature = signature,
            .params = "TTTP",
            .names = "__x __y __ci __co",
            .text = text,
            .type = BodyTypeSource::Result,
            .stores = true,
            .a64_native = true};
}

/* a function of an integer's bits, its one argument __x */
inline constexpr BodyBinding
body_bits(const char *spelling, const char *text,
          BodyTypeSource type = BodyTypeSource::Argument,
          const char *params = "U", CxxDeclaration cxx = {})
{
    return {.spelling = spelling,
            .signature = "u.",
            .constant = true,
            .params = params,
            .names = "__x",
            .text = text,
            .type = type,
            .stores = false,
            .a64_native = false,
            .cxx = cxx};
}

/* C23 7.18's functions of an unsigned integer, which return `returns` */
inline constexpr BodyBinding body_stdc(const char *spelling, const char *text,
                                       const char *returns = "unsigned")
{
    BodyTypeSource type = BodyTypeSource::Argument;
    if (std::string_view(returns) == "__T")
        type = BodyTypeSource::Both;
    BodyBinding body = body_bits(
        spelling, text, type, "U",
        {.returns = returns,
         .parameters = "__T __x",
         .template_head = "class __T, int __N = __builtin_popcountg((__T)-1)",
         .constant = true});
    if (std::string_view(returns) == "bool")
        body.signature = "b.";
    return body;
}

/* C23 7.18.15 and 7.18.16: __x turned by __y, any integer; a negative count
   turns the other way.  (The count of a width that is a power of two is its low
   bits.)  C++ has code of its own: its -O0 calls no function for it. */
#define ROTATE_BY                                                              \
    "(__N & (__N - 1) ? ((int)(__y % __N) + __N) % __N "                       \
    ": (int)(__y & (__N - 1)))"
#define ROTATE_BACK                                                            \
    "(__N & (__N - 1) ? (__N - " ROTATE_BY ") % __N "                          \
    ": -(int)(__y & (__N - 1)) & (__N - 1))"
inline constexpr BodyBinding body_rotate(const char *spelling, const char *text)
{
    return {.spelling = spelling,
            .signature = "u..",
            .constant = true,
            .params = "BI",
            .names = "__x __y",
            .text = text,
            .type = BodyTypeSource::Both,
            .stores = false,
            .a64_native = false};
}

/* a function of the signature's types, its arguments __x, __y and __z */
inline constexpr BodyBinding
body_function(const char *spelling, const char *signature, const char *params,
              const char *text, const char *arm64 = {}, CxxDeclaration cxx = {})
{
    return {.spelling = spelling,
            .signature = signature,
            .params = params,
            .names = "__x __y __z",
            .text = text,
            .type = BodyTypeSource::Result,
            .stores = false,
            .a64_native = false,
            .arm64 = arm64,
            .cxx = cxx};
}

/* arm64's CRC32 instructions (<arm_acle.h>'s __crc32b ... in clang's headers;
   C++ has them as instructions) */
inline constexpr BodyBinding body_crc32(const char *spelling,
                                        const char *signature, const char *text)
{
    return {.spelling = spelling,
            .signature = signature,
            .params = "SS",
            .names = "__x __y",
            .text = text,
            .type = BodyTypeSource::Result,
            .stores = false,
            .a64_native = false};
}
#define CRC32(instruction)                                                     \
    "({ unsigned __r; __asm__(\"" instruction                                  \
    "\" : \"=r\"(__r) : \"r\"(__x), \"r\"(__y)); __r; })"

/* `each` is done for each lane __k the mask __m has */
#define MASKED_LANES(each)                                                     \
    "int __k = 0; for (; __k < (int)__builtin_vectorelements(__m); __k++) "    \
    "if (__m[__k]) " each "; "
inline constexpr const char *masked_load =
    "({ __typeof__(__e) __r = __e; " MASKED_LANES(
        "__r[__k] = __p[__k]") "__r; })";
inline constexpr const char *masked_expand_load =
    "({ __typeof__(__e) __r = __e; int __n = 0; " MASKED_LANES(
        "__r[__k] = __p[__n++]") "__r; })";
inline constexpr const char *masked_gather =
    "({ __typeof__(__e) __r = __e; " MASKED_LANES(
        "__r[__k] = __p[__i[__k]]") "__r; })";
inline constexpr const char *masked_store =
    "({ " MASKED_LANES("__p[__k] = __v[__k]") "(void)0; })";
inline constexpr const char *masked_compress_store =
    "({ int __n = 0; " MASKED_LANES("__p[__n++] = __v[__k]") "(void)0; })";
inline constexpr const char *masked_scatter =
    "({ " MASKED_LANES("__p[__i[__k]] = __v[__k]") "(void)0; })";
#undef MASKED_LANES
/* ... and what C++ asserts of the types: V's lanes are ... */
#define MASKED_LANE(V) "__remove_cvref(decltype(" V "()[0]))"
#define MASKED_CHECK_MASK "__is_same(" MASKED_LANE("__M") ", bool)"
#define MASKED_CHECK_INDEX                                                     \
    " && __is_integral(" MASKED_LANE("__I") ") && "                            \
                                            "__builtin_vectorelements(__I) "   \
                                            "== __builtin_vectorelements(__M)"
#define MASKED_CHECK_VALUE                                                     \
    " && __is_same(" MASKED_LANE("__V") ", __P) && "                           \
                                        "__builtin_vectorelements(__V) == "    \
                                        "__builtin_vectorelements(__M)"
/* (E, the other lanes' vector: ext_vector_type's alone, as in clang) */
#define MASKED_CHECK_OTHERS                                                    \
    " && __is_same(__E, __P __attribute__((ext_vector_type("                   \
    "__builtin_vectorelements(__M)))))"
inline constexpr const char *masked_others =
    MASKED_CHECK_MASK MASKED_CHECK_OTHERS
    ", \"the mask must be a vector of boolean types and the 3rd argument one "
    "of "
    "as many of what the pointer points to\"";
inline constexpr const char *masked_index_others =
    MASKED_CHECK_MASK MASKED_CHECK_INDEX MASKED_CHECK_OTHERS
    ", \"the mask must be a vector of boolean types, the index one of as many "
    "integers and the 4th argument one of as many of what the pointer points "
    "to\"";
inline constexpr const char *masked_value = MASKED_CHECK_MASK MASKED_CHECK_VALUE
    ", \"the mask must be a vector of boolean types and the value one of as "
    "many of what the pointer points to\"";
inline constexpr const char *masked_index_value =
    MASKED_CHECK_MASK MASKED_CHECK_INDEX MASKED_CHECK_VALUE
    ", \"the mask must be a vector of boolean types, the index one of as many "
    "integers and the value one of as many of what the pointer points to\"";
#undef MASKED_LANE
#undef MASKED_CHECK_MASK
#undef MASKED_CHECK_INDEX
#undef MASKED_CHECK_VALUE
#undef MASKED_CHECK_OTHERS
inline constexpr const char *masked_load_head =
    "class __M, class __P, class __E = __P "
    "__attribute__((ext_vector_type(__builtin_vectorelements(__M))))";
inline constexpr const char *masked_gather_head =
    "class __M, class __I, class __P, class __E = __P "
    "__attribute__((ext_vector_type(__builtin_vectorelements(__M))))";
constexpr BodyBinding body_masked(const char *spelling, const char *text,
                                  CxxDeclaration cxx)
{
    return {.spelling = spelling,
            .params = "",
            .names = "",
            .text = text,
            .type = BodyTypeSource::Result,
            .stores = false,
            .a64_native = false,
            .cxx = cxx};
}

inline constexpr auto body_bindings = std::to_array<BodyBinding>({
    body_carry("__builtin_addcb", "CCCC.", body_addc),
    body_carry("__builtin_addcs", "hhhh.", body_addc),
    body_carry("__builtin_addc", "uuuu.", body_addc),
    body_carry("__builtin_addcl", "LLLL.", body_addc),
    body_carry("__builtin_addcll", "WWWW.", body_addc),
    body_carry("__builtin_subcb", "CCCC.", body_subc),
    body_carry("__builtin_subcs", "hhhh.", body_subc),
    body_carry("__builtin_subc", "uuuu.", body_subc),
    body_carry("__builtin_subcl", "LLLL.", body_subc),
    body_carry("__builtin_subcll", "WWWW.", body_subc),
    /* (a -Wfloat-equal, if vcc gets one, must stay quiet for the text of a body) */
    {.spelling = "__builtin_iszero",
     .signature = "i.",
     .constant = true,
     .params = "F",
     .names = "__x",
     .text = "__x == 0",
     .type = BodyTypeSource::Argument,
     .stores = false,
     .a64_native = false},
    body_stdc("__builtin_stdc_leading_zeros",
              "(unsigned)__builtin_clzg(__x, __N)"),
    body_stdc("__builtin_stdc_leading_ones",
              "(unsigned)__builtin_clzg((__T)~__x, __N)"),
    body_stdc("__builtin_stdc_trailing_zeros",
              "(unsigned)__builtin_ctzg(__x, __N)"),
    body_stdc("__builtin_stdc_trailing_ones",
              "(unsigned)__builtin_ctzg((__T)~__x, __N)"),
    /* (one more than the bit's index, 0 for none) */
    body_stdc("__builtin_stdc_first_leading_zero",
              "(unsigned)__builtin_clzg((__T)~__x, -1) + 1"),
    body_stdc("__builtin_stdc_first_leading_one",
              "(unsigned)__builtin_clzg(__x, -1) + 1"),
    body_stdc("__builtin_stdc_first_trailing_zero",
              "(unsigned)__builtin_ctzg((__T)~__x, -1) + 1"),
    body_stdc("__builtin_stdc_first_trailing_one",
              "(unsigned)__builtin_ctzg(__x, -1) + 1"),
    body_stdc("__builtin_stdc_count_zeros",
              "(unsigned)__builtin_popcountg((__T)~__x)"),
    body_stdc("__builtin_stdc_count_ones",
              "(unsigned)__builtin_popcountg(__x)"),
    body_stdc("__builtin_stdc_has_single_bit", "__builtin_popcountg(__x) == 1",
              "bool"),
    body_stdc("__builtin_stdc_bit_width",
              "(unsigned)(__N - __builtin_clzg(__x, __N))"),
    body_stdc("__builtin_stdc_bit_floor",
              "__x ? (__T)((__T)1 << (__N - 1 - __builtin_clzg(__x, 0))) : "
              "(__T)0",
              "__T"),
    /* (shifted twice: past the width it is 0) */
    body_stdc("__builtin_stdc_bit_ceil",
              "__x <= 1 ? (__T)1 : (__T)((__T)((__T)1 << (__N - 1 - "
              "__builtin_clzg((__T)(__x - 1), 0))) << 1)",
              "__T"),
    body_rotate("__builtin_stdc_rotate_left",
                "(__T)((__x + 0u) << " ROTATE_BY " | (__x + 0u) >> " ROTATE_BACK
                ")"),
    body_rotate("__builtin_stdc_rotate_right",
                "(__T)((__x + 0u) >> " ROTATE_BY " | (__x + 0u) << " ROTATE_BACK
                ")"),
    /* (the sum's carry, or that of the carry in; C++ has code of its own, for
       constant expressions) */
    {.spelling = "__builtin_ia32_addcarryx_u64",
     .signature = "CCWWR",
     .params = "SSSS",
     .names = "__c __x __y __p",
     .text = "({ unsigned long long __s = __x + __y, __r = __s + (__c != 0); "
             "*__p = __r; (unsigned char)(__s < __x | __r < __s); })",
     .type = BodyTypeSource::Result,
     .stores = true,
     .a64_native = false,
     .arm64 = ""},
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
    body_function("__builtin_assume_dereferenceable", "vPz", "SS", "(void)0"),
    body_function("__builtin_canonicalize", "dd", "S", "__x * 1"),
    body_function("__builtin_canonicalizef", "ff", "S", "__x * 1"),
    body_function("__builtin_canonicalizel", "DD", "S", "__x * 1"),
    body_function("__builtin_char_memchr", "sSiz", "SSS",
                  "(char *)__builtin_memchr(__x, __y, __z)"),
    body_function("__builtin_clzs", "ih", "S", "__builtin_clz(__x) - 16"),
    body_function("__builtin_ctzs", "ih", "S", "__builtin_ctz(__x)"),
    body_function("__builtin_memcpy_inline", "vpPz", "SSS",
                  "(void)__builtin_memcpy(__x, __y, __z)"),
    body_function("__builtin_memset_inline", "vpiz", "SSS",
                  "(void)__builtin_memset(__x, __y, __z)"),
    body_function("__builtin_verbose_trap", "vSS", "SS", "__builtin_trap()"),
    /* (clang's passes ask them, and without one the answers are these) */
    body_function("__builtin_allow_runtime_check", "bS", "L", "1", {},
                  {.returns = "bool", .parameters = "const char *"}),
    body_function("__builtin_allow_sanitize_check", "bS", "L", "0", {},
                  {.returns = "bool", .parameters = "const char *"}),
    {.spelling = "__builtin_annotation",
     .signature = "i.S",
     .params = "IL",
     .names = "__x __y",
     .text = "__x",
     .type = BodyTypeSource::Both,
     .stores = false,
     .a64_native = false,
     .cxx = {.returns = "__T",
             .parameters = "__T __x, const char (&)[__K]",
             .template_head = "class __T, __typeof__(sizeof(0)) __K",
             .check = "__is_integral(__T), \"first argument to "
                      "__builtin_annotation must be an integer\""}},
    body_function("__builtin_extend_pointer", "Wp", "S",
                  "(unsigned long long)(__typeof__(sizeof(0)))__x", {},
                  {.returns = "unsigned long long", .parameters = "void *__x"}),
    body_function("__builtin_frob_return_addr", "pp", "S", "__x", {},
                  {.returns = "void *", .parameters = "void *__x"}),
    body_function("__builtin_readsteadycounter", "W", "", "0", {},
                  {.returns = "unsigned long long", .parameters = ""}),
    /* the unwinder's: the frame's address after the call that made it, the
       stack pointer's DWARF number, and the registers' sizes by number */
    body_function("__builtin_dwarf_cfa", "p", "",
                  "(char *)__builtin_frame_address(0) + 16", "",
                  {.returns = "void *", .parameters = ""}),
    body_function("__builtin_dwarf_sp_column", "u", "", "7", "31",
                  {.returns = "unsigned", .parameters = ""}),
    body_function("__builtin_init_dwarf_reg_size_table", "vp", "S",
                  "(void)__builtin_memset(__x, 8, 17)", "",
                  {.returns = "void", .parameters = "void *__x"}),
    /* every register a call preserves is saved in the frame */
    body_function("__builtin_unwind_init", "v", "",
                  "({ __asm__ __volatile__(\"\" : : : \"rbx\", \"r12\", "
                  "\"r13\", \"r14\", \"r15\"); })",
                  "({ __asm__ __volatile__(\"\" : : : \"x19\", \"x20\", "
                  "\"x21\", \"x22\", \"x23\", \"x24\", \"x25\", \"x26\", "
                  "\"x27\", \"x28\", \"v8\", \"v9\", \"v10\", \"v11\", "
                  "\"v12\", \"v13\", \"v14\", \"v15\"); })",
                  {.returns = "void", .parameters = ""}),
    /* FLT_ROUNDS' numbers into the x87's and SSE's control words, or FPCR */
    body_function(
        "__builtin_set_flt_rounds", "vi", "S",
        "({ unsigned short __w; unsigned __m, __r = 201u << (__x * 2 + 4) & "
        "0xc00; __asm__ __volatile__(\"fnstcw %0\" : \"=m\"(__w)); __w = "
        "(unsigned short)((__w & ~0xc00u) | __r); __asm__ "
        "__volatile__(\"fldcw %0\" : : \"m\"(__w)); __asm__ "
        "__volatile__(\"stmxcsr %0\" : \"=m\"(__m)); __m = (__m & ~0x6000u) | "
        "__r << 3; __asm__ __volatile__(\"ldmxcsr %0\" : : \"m\"(__m)); })",
        "({ unsigned long __r; __asm__ __volatile__(\"mrs %0, fpcr\" : "
        "\"=r\"(__r)); __r = (__r & ~0xc00000ul) | (__x - 1ul & 3) << 22; "
        "__asm__ __volatile__(\"msr fpcr, %0\" : : \"r\"(__r)); })",
        {.returns = "void", .parameters = "int __x"}),
    {.spelling = "__builtin_issubnormal",
     .signature = "i.",
     .constant = true,
     .params = "F",
     .names = "__x",
     .text = "__x != 0 && __builtin_isfinite(__x) && !__builtin_isnormal(__x)",
     .type = BodyTypeSource::Argument,
     .stores = false,
     .a64_native = false},
    /* the lanes a mask has (C's checks: c/builtins-masked.cpp).  __e: what a
       load gives for the others */
    body_masked("__builtin_masked_load", masked_load,
                {.returns = "__E",
                 .parameters = "__M __m, const __P *__p, __E __e = {}",
                 .template_head = masked_load_head,
                 .check = masked_others}),
    body_masked("__builtin_masked_expand_load", masked_expand_load,
                {.returns = "__E",
                 .parameters = "__M __m, const __P *__p, __E __e = {}",
                 .template_head = masked_load_head,
                 .check = masked_others}),
    body_masked("__builtin_masked_gather", masked_gather,
                {.returns = "__E",
                 .parameters = "__M __m, __I __i, const __P *__p, __E __e = {}",
                 .template_head = masked_gather_head,
                 .check = masked_index_others}),
    body_masked("__builtin_masked_store", masked_store,
                {.returns = "void",
                 .parameters = "__M __m, __V __v, __P *__p",
                 .template_head = "class __M, class __V, class __P",
                 .check = masked_value}),
    body_masked("__builtin_masked_compress_store", masked_compress_store,
                {.returns = "void",
                 .parameters = "__M __m, __V __v, __P *__p",
                 .template_head = "class __M, class __V, class __P",
                 .check = masked_value}),
    body_masked("__builtin_masked_scatter", masked_scatter,
                {.returns = "void",
                 .parameters = "__M __m, __I __i, __V __v, __P *__p",
                 .template_head = "class __M, class __I, class __V, class __P",
                 .check = masked_index_value}),
    /* (a memset of no bytes, in glibc's macros: nothing, as in clang) */
    {.spelling = "__warn_memset_zero_len",
     .signature = "v",
     .params = "",
     .names = "",
     .text = "(void)0",
     .type = BodyTypeSource::Result,
     .stores = false,
     .a64_native = false,
     .cxx = {.returns = "void"}},
    body_crc32("__builtin_arm_crc32b", "uuC", CRC32("crc32b %w0, %w1, %w2")),
    body_crc32("__builtin_arm_crc32h", "uuh", CRC32("crc32h %w0, %w1, %w2")),
    body_crc32("__builtin_arm_crc32w", "uuu", CRC32("crc32w %w0, %w1, %w2")),
    body_crc32("__builtin_arm_crc32d", "uuW", CRC32("crc32x %w0, %w1, %x2")),
    body_crc32("__builtin_arm_crc32cb", "uuC", CRC32("crc32cb %w0, %w1, %w2")),
    body_crc32("__builtin_arm_crc32ch", "uuh", CRC32("crc32ch %w0, %w1, %w2")),
    body_crc32("__builtin_arm_crc32cw", "uuu", CRC32("crc32cw %w0, %w1, %w2")),
    body_crc32("__builtin_arm_crc32cd", "uuW", CRC32("crc32cx %w0, %w1, %x2")),
});
#undef CRC32

constexpr const BodyBinding *builtin_body(std::string_view spelling)
{
    for (const BodyBinding &row : body_bindings)
        if (row.spelling == spelling)
            return &row;
    return {};
}

} // namespace frontend
