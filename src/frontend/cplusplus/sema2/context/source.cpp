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

} // namespace cplusplus::sema2
