/*
 * fundamental-types.cpp: [basic.fundamental] Fundamental types, and the
 * implementation-defined choices ([intro.defs]) that fix their properties.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * The choices clang makes for -triple aarch64-unknown-linux-gnu: LP64
 * ([basic.fundamental]/1 leaves the widths to the implementation), unsigned
 * plain char and wchar_t (AAPCS64), '$' in identifiers, no Microsoft
 * extensions.
 */
ImplementationDefinedBehavior
ImplementationDefinedBehavior::for_edition(StandardEdition edition,
                                           bool gnu_extensions)
{
    ImplementationDefinedBehavior behavior;
    behavior.edition = edition;
    behavior.gnu_extensions = gnu_extensions;
    /* [diff.cpp14.lex]/1: "Removal of trigraph support as a required
       feature."  [impl.clang] clang keeps trigraphs in the strict modes before
       C++17. */
    behavior.trigraphs =
        !gnu_extensions && behavior.has(LanguageFeature::Trigraphs);
    behavior.char8_t_keyword = behavior.has(LanguageFeature::Char8TType);
    return behavior;
}

const ImplementationDefinedBehavior &SemanticAnalysis::behavior() const
{
    return tokens.files.behavior;
}

const char *fundamental_type_name(FundamentalType type)
{
    static constexpr auto names = enum_table<FundamentalType, const char *>({
#define FUNDAMENTAL_TYPE(name, spelling) spelling,
#include "../../parser/basic/fundamental-types.inc"
#undef FUNDAMENTAL_TYPE
    });
    return names[type];
}

/* [basic.fundamental]/4: the width is the number of value bits plus the sign
   bit; [basic.fundamental]/1 leaves the standard integer types' widths to the
   implementation within the minimums of Table 12 */
unsigned fundamental_type_width(const ImplementationDefinedBehavior &behavior,
                                FundamentalType type)
{
    switch (type) {
    case FundamentalType::Bool:
        return 1;
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
        return 8;
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
        return 16;
    case FundamentalType::Char16T:
        return 16;
    case FundamentalType::Char32T:
        return 32;
    case FundamentalType::WcharT:
        return behavior.wchar_t_width;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
        return behavior.int_width;
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
        return behavior.long_width;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        return behavior.long_long_width;
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
        return 128;
    default:
        return 0;
    }
}

bool fundamental_type_is_signed(const ImplementationDefinedBehavior &behavior,
                                FundamentalType type)
{
    switch (type) {
    case FundamentalType::Char:
        /* [basic.fundamental]/7: "It is implementation-defined whether a char
           object can hold negative values." */
        return behavior.plain_char_is_signed;
    case FundamentalType::WcharT:
        return behavior.wchar_t_is_signed;
    case FundamentalType::SignedChar:
    case FundamentalType::ShortInt:
    case FundamentalType::Int:
    case FundamentalType::LongInt:
    case FundamentalType::LongLongInt:
    case FundamentalType::Int128:
        return true;
    default:
        return false;
    }
}

} // namespace cplusplus
