/*
 * simple-type-specifier.cpp: [dcl.type.simple] Simple type specifiers: the
 * types of the fundamental type keywords.  The grammar is in
 * decl-specifier.cpp.
 *
 * [dcl.type.simple]/3: "When multiple simple-type-specifiers are allowed,
 * they can be freely intermixed with other decl-specifiers in any order":
 * the keywords are counted (decl_specifier_seq) and the row of Table 14 is
 * found from the counts.  [ext:gnu_int128] adds a row of its own:
 *
 *     simple-type-specifier:
 *         __int128
 *
 * __int128 alone or with signed, and with unsigned, as GCC's types.
 * [ext:gnu_float128] adds a row:
 *
 *     simple-type-specifier:
 *         __float128
 *
 * the type alone.  [ext:clang_float16] adds two:
 *
 *     simple-type-specifier:
 *         _Float16
 *         __bf16
 *
 * each alone (16-bit floating-point types; no arithmetic is analysed for
 * __bf16, and only the types of a vector for either).  [ext:gnu_complex] adds _Complex (or __complex__,
 * __complex), a modifier that goes with float, double, long double and
 * __float128 in any order:
 *
 *     simple-type-specifier:
 *         _Complex
 *
 * alone it is _Complex double.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [ext:gnu_complex] (GCC manual 6.12): "_Complex float", "double _Complex"
 * and "long double _Complex"; _Complex alone is _Complex double, as clang
 * and GCC read it.  Of the integer types, int, long and long long.
 */
AnalysisResult SemanticAnalysis::complex_type(SyntaxRef seq,
                                              const SimpleTypeKeywords &k,
                                              unsigned keywords,
                                              TypeIndex &type)
{
    if (k.complex > 1)
        return ill_formed(seq, "_Complex appears at most once", "ext.gnu");
    FundamentalType t = FundamentalType::Double;
    if (k.double_ && k.long_ == 1 && keywords == 2)
        t = FundamentalType::LongDouble;
    else if (k.double_ && keywords == 1)
        t = FundamentalType::Double;
    else if (k.alone && keywords == 1 && k.alone_type == FundamentalType::Float)
        t = FundamentalType::Float;
    else if (k.float128 == 1 && keywords == 1)
        t = FundamentalType::Float128;
    else if (k.float16 == 1 && keywords == 1)
        t = FundamentalType::Float16;
    else if (k.int_ == 1 && keywords == 1)
        t = FundamentalType::Int;
    else if (k.long_ == 1 && k.int_ <= 1 && keywords == 1 + k.int_)
        t = FundamentalType::LongInt;
    else if (k.long_ == 2 && k.int_ <= 1 && keywords == 2 + k.int_)
        t = FundamentalType::LongLongInt;
    else if (keywords != 0)
        return not_supported_because(
            seq, "ext.gnu",
            "_Complex with this combination of type specifiers");
    type = type_table.complex_of(
        QualifiedType::make(type_table.fundamental(t), cv_none));
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.type]/2: "As a general rule, at most one defining-type-specifier is
 * allowed in the complete decl-specifier-seq of a declaration ... The only
 * exceptions to this rule are the following:
 *   - signed or unsigned can be combined with char, long, short, or int.
 *   - short or long can be combined with int.
 *   - long can be combined with double.
 *   - long can be combined with long."
 */
AnalysisResult SemanticAnalysis::simple_type(SyntaxRef seq,
                                             const SimpleTypeKeywords &k,
                                             TypeIndex &type)
{
    const char *rule = "at most one defining-type-specifier is allowed in the "
                       "complete decl-specifier-seq of a declaration, but "
                       "signed or unsigned can be combined with char, long, "
                       "short, or int, short or long with int, long with "
                       "double, and long with long";
    unsigned keywords = k.signed_ + k.unsigned_ + k.short_ + k.long_ + k.char_ +
                        k.int_ + k.double_ + k.alone + k.int128 + k.float128 +
                        k.float16 + k.bfloat16;
    if (k.float128 && tokens.files.behavior.long_double_fraction_bits != 63)
        /* clang: "__float128 is not supported on this target" (x86-64's) */
        return ill_formed(seq, "__float128 is not supported on this target",
                          "ext.gnu");
    if (k.complex)
        return complex_type(seq, k, keywords, type);
    FundamentalType t = FundamentalType::None;
    if (k.float16 || k.bfloat16) {
        /* [ext:clang_float16] each alone */
        if (k.float16 + k.bfloat16 != 1 || keywords != 1)
            return ill_formed(seq,
                              "_Float16 and __bf16 are not combined with "
                              "other type specifiers",
                              "ext.clang");
        FundamentalType half = FundamentalType::Bfloat16;
        if (k.float16)
            half = FundamentalType::Float16;
        type = type_table.fundamental(half);
        return AnalysisResult::WellFormed;
    }
    if (k.float128) {
        /* [ext:gnu_float128] (GCC manual 6.12): the type alone */
        if (k.float128 > 1 || keywords != k.float128)
            return ill_formed(seq,
                              "__float128 is not combined with other "
                              "type specifiers",
                              "ext.gnu");
        t = FundamentalType::Float128;
    } else if (k.int128) {
        /* [ext:gnu_int128] (GCC manual 6.9): "__int128 for signed 128-bit
           integers, and unsigned __int128 for unsigned 128-bit integers" */
        if (k.int128 > 1 || k.signed_ + k.unsigned_ > 1 ||
            keywords != k.int128 + k.signed_ + k.unsigned_)
            return ill_formed(seq,
                              "__int128 combined only with signed or "
                              "unsigned",
                              "ext.gnu");
        t = FundamentalType::Int128;
        if (k.unsigned_)
            t = FundamentalType::UnsignedInt128;
    } else if (k.alone) {
        /* bool, float, void, wchar_t, char8_t, char16_t, char32_t: a row of
           their own */
        if (keywords != 1)
            return ill_formed(seq, rule, "dcl.type");
        t = k.alone_type;
    } else if (k.signed_ + k.unsigned_ > 1 ||
               k.short_ + k.char_ + k.double_ > 1 || k.int_ > 1 ||
               (k.int_ && (k.char_ || k.double_)) || k.long_ > 2 ||
               (k.short_ && k.long_) || (k.char_ && k.long_) ||
               (k.double_ && k.long_ > 1)) {
        return ill_formed(seq, rule, "dcl.type");
    } else if (k.double_) {
        if (k.signed_ || k.unsigned_)
            return ill_formed(seq, rule, "dcl.type");
        t = FundamentalType::Double;
        if (k.long_)
            t = FundamentalType::LongDouble;
    } else if (k.char_) {
        /* char, unsigned char and signed char are three distinct types
           ([basic.fundamental]/7) */
        t = FundamentalType::Char;
        if (k.signed_)
            t = FundamentalType::SignedChar;
        if (k.unsigned_)
            t = FundamentalType::UnsignedChar;
    } else if (k.short_) {
        t = FundamentalType::ShortInt;
        if (k.unsigned_)
            t = FundamentalType::UnsignedShortInt;
    } else if (k.long_ == 2) {
        t = FundamentalType::LongLongInt;
        if (k.unsigned_)
            t = FundamentalType::UnsignedLongLongInt;
    } else if (k.long_ == 1) {
        t = FundamentalType::LongInt;
        if (k.unsigned_)
            t = FundamentalType::UnsignedLongInt;
    } else {
        /* int, signed, unsigned, with or without int */
        t = FundamentalType::Int;
        if (k.unsigned_)
            t = FundamentalType::UnsignedInt;
    }
    type = type_table.fundamental(t);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
