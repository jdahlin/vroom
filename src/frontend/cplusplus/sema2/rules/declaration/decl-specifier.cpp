/*
 * decl-specifier.cpp: [dcl.spec] Specifiers, [dcl.type.simple] Simple type
 * specifiers.
 *
 *     decl-specifier:
 *         storage-class-specifier
 *         defining-type-specifier
 *         function-specifier
 *         friend
 *         typedef
 *         constexpr
 *         consteval
 *         constinit
 *         inline
 */
#include "declarations.h"

namespace cplusplus::sema2
{

Analysed<Type>
DeclarationRules::decl_specifier_seq(syntax::DeclSpecifierSeq written)
{
    SimpleTypeKeywords keywords;
    for (SyntaxElement specifier : written.elements()) {
        if (specifier.is_node())
            return context.not_yet(specifier,
                                   syntax_kind_subclause(specifier.kind()),
                                   syntax_kind_name(specifier.kind()));
        switch (specifier.keyword()) {
        /* [dcl.stc] */
        case StandardKeyword::Static:
        case StandardKeyword::Extern:
        case StandardKeyword::ThreadLocal:
        case StandardKeyword::Mutable:
        case StandardKeyword::Register:
            return context.not_yet(specifier, "dcl.stc",
                                   "a storage-class-specifier");
        /* [dcl.fct.spec] */
        case StandardKeyword::Virtual:
        case StandardKeyword::Explicit:
            return context.not_yet(specifier, "dcl.fct.spec",
                                   "a function-specifier");
        case StandardKeyword::Friend:
            return context.not_yet(specifier, "class.friend", "friend");
        case StandardKeyword::Typedef:
            return context.not_yet(specifier, "dcl.typedef", "typedef");
        case StandardKeyword::Constexpr:
        case StandardKeyword::Consteval:
            return context.not_yet(specifier, "dcl.constexpr",
                                   "constexpr and consteval");
        case StandardKeyword::Constinit:
            return context.not_yet(specifier, "dcl.constinit", "constinit");
        case StandardKeyword::Inline:
            return context.not_yet(specifier, "dcl.inline", "inline");
        /* [dcl.type.cv] */
        case StandardKeyword::Const:
        case StandardKeyword::Volatile:
            return context.not_yet(specifier, "dcl.type.cv", "a cv-qualifier");
        default:
            break;
        }
        if (specifier.is(StandardKeyword::Auto))
            return context.not_yet(specifier, "dcl.spec.auto",
                                   "a placeholder type");
        if (!keywords.add(specifier.keyword()))
            return context.not_yet(specifier, "dcl.type.simple",
                                   "this type-specifier");
        /* [dcl.type]/2: each keyword must leave a row of Table 14 (every
           part of a row is one) */
        if (!keywords.type())
            return context.ill_formed(specifier, "dcl.type",
                                      "a type-specifier that cannot be "
                                      "combined with the ones before it");
    }
    auto type = keywords.type();
    if (!type)
        return context.not_yet(written, "dcl.spec.auto",
                               "a declaration without a type-specifier");
    return Type::fundamental(*type);
}

/*
 * [dcl.type.simple]/3: "When multiple simple-type-specifiers are allowed,
 * they can be freely intermixed with other decl-specifiers in any order":
 * the keywords are counted and Table 14's row found from the counts (the
 * old analysis's logic, sema/declaration/simple-type-specifier.cpp, without
 * its extensions).
 */
bool SimpleTypeKeywords::add(StandardKeyword keyword)
{
    switch (keyword) {
    case StandardKeyword::Signed:
        signed_++;
        return true;
    case StandardKeyword::Unsigned:
        unsigned_++;
        return true;
    case StandardKeyword::Short:
        short_++;
        return true;
    case StandardKeyword::Long:
        long_++;
        return true;
    case StandardKeyword::Int:
        int_++;
        return true;
    case StandardKeyword::Char:
        char_++;
        return true;
    case StandardKeyword::Double:
        double_++;
        return true;
    default:
        break;
    }
    /* the keywords that are a row of Table 14 alone */
    static constexpr struct {
        StandardKeyword keyword;
        FundamentalType type;
    } alone_rows[] = {
        {StandardKeyword::Bool, FundamentalType::Bool},
        {StandardKeyword::Float, FundamentalType::Float},
        {StandardKeyword::Void, FundamentalType::Void},
        {StandardKeyword::WcharT, FundamentalType::WcharT},
        {StandardKeyword::Char8T, FundamentalType::Char8T},
        {StandardKeyword::Char16T, FundamentalType::Char16T},
        {StandardKeyword::Char32T, FundamentalType::Char32T},
    };
    for (const auto &row : alone_rows)
        if (row.keyword == keyword) {
            alone++;
            alone_type = row.type;
            return true;
        }
    return false;
}

/*
 * [dcl.type]/2: "As a general rule, at most one defining-type-specifier is
 * allowed in the complete decl-specifier-seq of a declaration ... The only
 * exceptions to this rule are the following:
 *   - signed or unsigned can be combined with char, long, short, or int.
 *   - short or long can be combined with int.
 *   - long can be combined with double.
 *   - long can be combined with long."
 * The type of the keywords' row of Table 14, none when they make no row.
 */
Optional<FundamentalType> SimpleTypeKeywords::type() const
{
    uint32_t keywords =
        signed_ + unsigned_ + short_ + long_ + char_ + int_ + double_ + alone;
    if (keywords == 0)
        return none_value;
    /* bool, float, void, wchar_t, char8_t, char16_t, char32_t: a row of
       their own */
    if (alone) {
        if (keywords != 1)
            return none_value;
        return alone_type;
    }
    if (signed_ + unsigned_ > 1 || short_ + char_ + double_ > 1 || int_ > 1 ||
        (int_ && (char_ || double_)) || long_ > 2 || (short_ && long_) ||
        (char_ && long_) || (double_ && long_ > 1))
        return none_value;
    if (double_) {
        if (signed_ || unsigned_)
            return none_value;
        if (long_)
            return FundamentalType::LongDouble;
        return FundamentalType::Double;
    }
    /* [basic.fundamental]/7: char, signed char and unsigned char are three
       distinct types */
    if (char_) {
        if (signed_)
            return FundamentalType::SignedChar;
        if (unsigned_)
            return FundamentalType::UnsignedChar;
        return FundamentalType::Char;
    }
    if (short_) {
        if (unsigned_)
            return FundamentalType::UnsignedShortInt;
        return FundamentalType::ShortInt;
    }
    if (long_ == 2) {
        if (unsigned_)
            return FundamentalType::UnsignedLongLongInt;
        return FundamentalType::LongLongInt;
    }
    if (long_ == 1) {
        if (unsigned_)
            return FundamentalType::UnsignedLongInt;
        return FundamentalType::LongInt;
    }
    /* int, signed, unsigned, with or without int */
    if (unsigned_)
        return FundamentalType::UnsignedInt;
    return FundamentalType::Int;
}

} // namespace cplusplus::sema2
