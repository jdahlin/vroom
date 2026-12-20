/*
 * source.cpp: the translation unit as written: the lexer's answers.
 */
#include "source.h"

#include "common/constant-arithmetic.h"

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

/* a value of the model (64 bits, sign-extended for a signed type) in
   constant-arithmetic.h's 128 bits */
static common::Int128 wide(uint64_t value, bool is_signed)
{
    if (is_signed)
        return static_cast<int64_t>(value);
    return value;
}

static common::IntegerOperation integer_operation(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Multiply:
        return common::IntegerOperation::Multiply;
    case BinaryOperator::Divide:
        return common::IntegerOperation::Divide;
    case BinaryOperator::Remainder:
        return common::IntegerOperation::Remainder;
    case BinaryOperator::Add:
        return common::IntegerOperation::Add;
    case BinaryOperator::Subtract:
        return common::IntegerOperation::Subtract;
    case BinaryOperator::ShiftLeft:
        return common::IntegerOperation::ShiftLeft;
    case BinaryOperator::ShiftRight:
        return common::IntegerOperation::ShiftRight;
    case BinaryOperator::BitAnd:
        return common::IntegerOperation::And;
    case BinaryOperator::BitXor:
        return common::IntegerOperation::Xor;
    case BinaryOperator::BitOr:
    default:
        return common::IntegerOperation::Or;
    }
}

/* the comparison of a relational or equality operator, or none */
static Optional<common::Comparison> comparison(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Less:
        return common::Comparison::Less;
    case BinaryOperator::Greater:
        return common::Comparison::Greater;
    case BinaryOperator::LessEqual:
        return common::Comparison::LessEqual;
    case BinaryOperator::GreaterEqual:
        return common::Comparison::GreaterEqual;
    case BinaryOperator::Equal:
        return common::Comparison::Equal;
    case BinaryOperator::NotEqual:
        return common::Comparison::NotEqual;
    default:
        return none_value;
    }
}

OperationValue SourceReader::binary_value(BinaryOperator op, uint64_t left,
                                          FundamentalType left_type,
                                          uint64_t right,
                                          FundamentalType right_type) const
{
    unsigned bits = width(left_type);
    bool is_signed = this->is_signed(left_type);
    if (bits > 64 || width(right_type) > 64)
        return {.value = 0, .fault = OperationFault::NotModelled, .exact = 0};
    common::Int128 a = wide(left, is_signed);
    common::Int128 b = wide(right, this->is_signed(right_type));
    if (auto compared = comparison(op))
        return {.value = common::integer_compare(*compared, is_signed, a, b),
                .fault = OperationFault::None,
                .exact = 0};
    bool shift =
        op == BinaryOperator::ShiftLeft || op == BinaryOperator::ShiftRight;
    if (shift && b < 0)
        return {.value = 0,
                .fault = OperationFault::ShiftCountNegative,
                .exact = 0};
    if (shift && b >= bits)
        return {.value = 0,
                .fault = OperationFault::ShiftCountTooLarge,
                .exact = 0};
    if ((op == BinaryOperator::Divide || op == BinaryOperator::Remainder) &&
        b == 0)
        return {
            .value = 0, .fault = OperationFault::DivisionByZero, .exact = 0};
    common::IntegerResult result = common::integer_operate(
        integer_operation(op), {.bits = bits, .is_signed = is_signed}, a, b);
    auto value = static_cast<uint64_t>(result.value);
    /* [expr.shift]/2: "the unique value congruent to E1 × 2^E2 modulo
       2^N": a left shift never overflows (C++20) */
    if (!result.trapped && (!result.overflowed || shift))
        return {.value = value, .fault = OperationFault::None, .exact = 0};
    /* (two values of at most 64 bits: their sum, difference and product
       are exact in 128; the one quotient that overflows is -a's) */
    common::Int128 exact = -a;
    if (op == BinaryOperator::Add)
        exact = a + b;
    else if (op == BinaryOperator::Subtract)
        exact = a - b;
    else if (op == BinaryOperator::Multiply)
        exact = a * b;
    return {.value = value, .fault = OperationFault::Overflow, .exact = exact};
}

OperationValue SourceReader::unary_value(UnaryOperator op, uint64_t operand,
                                         FundamentalType type) const
{
    unsigned bits = width(type);
    bool is_signed = this->is_signed(type);
    if (bits > 64)
        return {.value = 0, .fault = OperationFault::NotModelled, .exact = 0};
    common::Int128 a = wide(operand, is_signed);
    switch (op) {
    case UnaryOperator::Plus:
        return {.value = operand, .fault = OperationFault::None, .exact = 0};
    case UnaryOperator::Not:
        return {
            .value = operand == 0, .fault = OperationFault::None, .exact = 0};
    case UnaryOperator::Complement:
    case UnaryOperator::Minus:
        break;
    }
    common::IntegerOperation operation = common::IntegerOperation::Negate;
    if (op == UnaryOperator::Complement)
        operation = common::IntegerOperation::Complement;
    common::IntegerResult result = common::integer_operate(
        operation, {.bits = bits, .is_signed = is_signed}, a, 0);
    auto value = static_cast<uint64_t>(result.value);
    if (!result.overflowed)
        return {.value = value, .fault = OperationFault::None, .exact = 0};
    return {.value = value, .fault = OperationFault::Overflow, .exact = -a};
}

} // namespace cplusplus::sema2
