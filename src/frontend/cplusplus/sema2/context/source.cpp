/*
 * source.cpp: the translation unit as written: the lexer's answers.
 */
#include "source.h"

#include <array>
#include <string.h>

#include "common/buffer.h"

namespace cplusplus::sema2
{

SourcePosition SourceReader::position(Location at) const
{
    return tokens.position(at.token);
}

const char *SourceReader::spelling(Name name, size_t *length) const
{
    /* (the table's number is one less than the token's, 0 being none) */
    return tokens.files.identifiers.spelling(name.identifier - 1, length);
}

bool SourceReader::is_reserved(Name name) const
{
    size_t length = 0;
    const char *text = spelling(name, &length);
    if (length >= 2 && text[0] == '_' && text[1] >= 'A' && text[1] <= 'Z')
        return true;
    for (size_t i = 0; i + 1 < length; i++)
        if (text[i] == '_' && text[i + 1] == '_')
            return true;
    return false;
}

Location SourceReader::location(SyntaxElement written) const
{
    if (written.is_token())
        return Location(written.token());
    return Location(written.first_token());
}

Location SourceReader::location(SyntaxRef written) const
{
    return Location(written.first_token());
}

Location SourceReader::location_after(SyntaxRef written) const
{
    return Location(written.end_token());
}

Name SourceReader::name(SyntaxElement identifier)
{
    return Name(tokens.identifier(identifier.token()));
}

bool SourceReader::spells(SyntaxElement identifier, const char *text)
{
    std::array<char, 256> storage_text{};
    common::Buffer spelling{};
    buffer_fixed(&spelling, storage_text.data(), storage_text.size());
    size_t n = tokens.spelling(identifier.token(), &spelling);
    return !spelling.failed && n == strlen(text) &&
           !memcmp(spelling.p, text, n);
}

LiteralKind SourceReader::literal_kind(SyntaxElement literal)
{
    return tokens[literal.token()].literal;
}

Type SourceReader::integer_literal_type(SyntaxElement literal)
{
    return Type::fundamental(tokens[literal.token()].type);
}

uint64_t SourceReader::integer_literal_value(SyntaxElement literal)
{
    return tokens.files.value_of(tokens[literal.token()]).value;
}

/* [basic.fundamental]/1, /2: the standard integer types' widths are
   the target's, at least those of Table 11; char and its signed and
   unsigned types and char8_t have 8 bits ([basic.fundamental]/7, /9),
   char16_t and char32_t those of uint_least16_t and uint_least32_t, and
   wchar_t's is the target's (/8); bool has one value bit (/10:
   [impl.clang] its width).  (A switch on the target's data: no table
   to load, nothing allocated; called for each conversion decided.) */
unsigned SourceReader::width(FundamentalType type) const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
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
    case FundamentalType::Char16T:
        return 16;
    case FundamentalType::Char32T:
        return 32;
    case FundamentalType::WcharT:
        return target.wchar_t_width;
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
        return target.int_width;
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
        return target.long_width;
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        return target.long_long_width;
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
        return 128;
    default:
        return 0;
    }
}

/* [basic.fundamental]/1: the signed integer types; /7: whether char is
   signed is the implementation's; /8: wchar_t's underlying type */
bool SourceReader::is_signed(FundamentalType type) const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    switch (type) {
    case FundamentalType::Char:
        return target.plain_char_is_signed;
    case FundamentalType::WcharT:
        return target.wchar_t_is_signed;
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

uint64_t SourceReader::integral_value(uint64_t value, FundamentalType to) const
{
    if (to == FundamentalType::Bool)
        return value != 0;
    unsigned bits = width(to);
    if (bits >= 64)
        return value;
    uint64_t mask = (uint64_t{1} << bits) - 1;
    value &= mask;
    /* (a negative value of a signed type: its sign bit extended) */
    if (is_signed(to) && (value >> (bits - 1)) != 0)
        value |= ~mask;
    return value;
}

} // namespace cplusplus::sema2
