/* string-literal-data.cpp: the bytes of a string literal or a predefined name, from the analysis alone (string-literal-data.h) */
#include "frontend/cplusplus/string-literal-data.h"
#include "frontend/lex/lex.h"

namespace cplusplus
{

void string_literal_data(const SemanticNode &n, StringLiteralData &out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    const Type &array = analysis.type_table[n.type.unqualified()];
    const Type &element = analysis.type_table[array.operand.unqualified()];
    out.size = 1;
    out.kind = lex::LexTokenString;
    switch (element.fundamental) {
    case FundamentalType::Char16T:
        out.size = 2;
        out.kind = lex::LexTokenUtf16String;
        break;
    case FundamentalType::Char32T:
        out.size = 4;
        out.kind = lex::LexTokenUtf32String;
        break;
    case FundamentalType::WcharT:
        /* (2 bytes on Windows) */
        out.size = static_cast<uint8_t>(analysis.size_of_type(array.operand));
        out.kind = lex::LexTokenWideString;
        break;
    case FundamentalType::Char8T:
        out.kind = lex::LexTokenUtf8String;
        break;
    default:
        break;
    }
    const uint32_t *units = analysis.string_code_units();
    const LiteralValue &v = analysis.literal_value(n.at);
    out.count = v.string_length + 1;
    out.bytes.resize(static_cast<size_t>(out.count) * out.size);
    for (uint32_t i = 0; i < out.count; i++) {
        uint32_t u = 0;
        if (i < v.string_length)
            u = units[v.string_offset + i];
        /* little-endian, as the targets are */
        for (uint8_t b = 0; b < out.size; b++)
            out.bytes[static_cast<size_t>(i) * out.size + b] =
                static_cast<uint8_t>(u >> (8 * b));
    }
}

void predefined_name_data(const SemanticNode &n, StringLiteralData &out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    OwnedBuffer text;
    analysis.predefined_name_text(analysis.function_or_none(n.entity_b()),
                                  static_cast<PredefinedNameForm>(n.op), text,
                                  n.at);
    out.size = 1;
    out.kind = lex::LexTokenString;
    out.count = static_cast<uint32_t>(text.size() + 1);
    out.bytes.resize(out.count);
    for (size_t i = 0; i < text.size(); i++)
        out.bytes[i] = static_cast<uint8_t>(text.data()[i]);
    out.bytes[text.size()] = 0;
}

} // namespace cplusplus
