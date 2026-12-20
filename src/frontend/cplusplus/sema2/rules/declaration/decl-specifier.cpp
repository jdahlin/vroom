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
DeclarationRules::decl_specifier_seq(syntax::DeclSpecifierSeq written,
                                     bool declarators)
{
    SimpleTypeKeywords keywords;
    /* a class type: a class-specifier, an elaborated-type-specifier, or a
       type-name ([dcl.type.simple]) */
    Optional<Type> named;
    for (SyntaxElement specifier : written.elements()) {
        if (specifier.is_node()) {
            using namespace syntax;
            auto specified = DeclSpecifier(specifier).visit(Overloaded{
                [&](DeclSpecifier s) -> Analysed<Class> {
                    return context.not_yet(s, syntax_kind_subclause(s.kind()),
                                           syntax_kind_name(s.kind()));
                },
                [&](ClassSpecifier s) -> Analysed<Class> {
                    return class_specifier(s);
                },
                [&](ElaboratedClassSpecifier s) -> Analysed<Class> {
                    return elaborated_class(s, !declarators);
                },
            });
            if (!specified)
                return none_value;
            named = Type::of_class(*specified);
            continue;
        }
        if (specifier.is_identifier()) {
            named = type_name(specifier);
            if (!named)
                return none_value;
            continue;
        }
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
    /* (the parser gives no keyword beside a class: [dcl.type]/2) */
    if (named)
        return named;
    auto type = keywords.type();
    if (!type)
        return context.not_yet(written, "dcl.spec.auto",
                               "a declaration without a type-specifier");
    return Type::fundamental(*type);
}

/* [dcl.type.simple]/1: a type-name, an identifier; [class.name]/1: a
   class-name, found by unqualified name lookup ([basic.lookup.unqual]/1) */
Analysed<Type> DeclarationRules::type_name(SyntaxElement identifier)
{
    auto found = context.lookup(context.name(identifier));
    if (!found)
        return context.ill_formed(identifier, "basic.lookup.unqual",
                                  "a type-name that names nothing declared");
    if (found->as_class())
        return Type::of_class(*found);
    if (found->as_template())
        return context.not_yet(identifier, "temp.names",
                               "a template-name as a type");
    return context.ill_formed(identifier, "dcl.type.simple",
                              "a type-name that names no type");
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
    using enum Keyword;
    static constexpr struct {
        StandardKeyword keyword;
        Keyword counted;
        /* the row of a keyword counted as Alone */
        FundamentalType alone;
    } rows[] = {
        {StandardKeyword::Signed, Signed, FundamentalType::None},
        {StandardKeyword::Unsigned, Unsigned, FundamentalType::None},
        {StandardKeyword::Short, Short, FundamentalType::None},
        {StandardKeyword::Long, Long, FundamentalType::None},
        {StandardKeyword::Int, Int, FundamentalType::None},
        {StandardKeyword::Char, Char, FundamentalType::None},
        {StandardKeyword::Double, Double, FundamentalType::None},
        {StandardKeyword::Bool, Alone, FundamentalType::Bool},
        {StandardKeyword::Float, Alone, FundamentalType::Float},
        {StandardKeyword::Void, Alone, FundamentalType::Void},
        {StandardKeyword::WcharT, Alone, FundamentalType::WcharT},
        {StandardKeyword::Char8T, Alone, FundamentalType::Char8T},
        {StandardKeyword::Char16T, Alone, FundamentalType::Char16T},
        {StandardKeyword::Char32T, Alone, FundamentalType::Char32T},
    };
    for (const auto &row : rows)
        if (row.keyword == keyword) {
            counts[static_cast<size_t>(row.counted)]++;
            if (row.counted == Alone)
                alone_type = row.alone;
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
    using enum Keyword;
    uint32_t keywords = 0;
    for (uint8_t n : counts)
        keywords += n;
    if (keywords == 0)
        return none_value;
    /* bool, float, void, wchar_t, char8_t, char16_t, char32_t: a row of
       their own */
    if (count(Alone)) {
        if (keywords != 1)
            return none_value;
        return alone_type;
    }
    if (count(Signed) + count(Unsigned) > 1 ||
        count(Short) + count(Char) + count(Double) > 1 || count(Int) > 1 ||
        (count(Int) && (count(Char) || count(Double))) || count(Long) > 2 ||
        (count(Short) && count(Long)) || (count(Char) && count(Long)) ||
        (count(Double) && count(Long) > 1))
        return none_value;
    if (count(Double)) {
        if (count(Signed) || count(Unsigned))
            return none_value;
        if (count(Long))
            return FundamentalType::LongDouble;
        return FundamentalType::Double;
    }
    /* [basic.fundamental]/7: char, signed char and unsigned char are three
       distinct types */
    if (count(Char)) {
        if (count(Signed))
            return FundamentalType::SignedChar;
        if (count(Unsigned))
            return FundamentalType::UnsignedChar;
        return FundamentalType::Char;
    }
    if (count(Short)) {
        if (count(Unsigned))
            return FundamentalType::UnsignedShortInt;
        return FundamentalType::ShortInt;
    }
    if (count(Long) == 2) {
        if (count(Unsigned))
            return FundamentalType::UnsignedLongLongInt;
        return FundamentalType::LongLongInt;
    }
    if (count(Long) == 1) {
        if (count(Unsigned))
            return FundamentalType::UnsignedLongInt;
        return FundamentalType::LongInt;
    }
    /* int, signed, unsigned, with or without int */
    if (count(Unsigned))
        return FundamentalType::UnsignedInt;
    return FundamentalType::Int;
}

} // namespace cplusplus::sema2
