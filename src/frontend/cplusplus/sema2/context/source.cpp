/*
 * source.cpp: the translation unit as written: the lexer's answers.
 */
#include "source.h"
#include "../syntax/syntax.h"

#include "common/constant-arithmetic.h"
#include "common/softfloat.h"
#include <bit>
#include <math.h>

#include <array>
#include <string.h>

#include "common/buffer.h"

namespace cplusplus::sema2
{

bool SourceReader::is_error(DiagnosticId id, Location at) const
{
    if (!severities)
        return true;
    if (severities->system_header_suppressed(id, tokens.location(at.token)))
        return false;
    DiagnosticSeverity severity =
        severities->severity_at_token(id, at.token.index());
    return severity == DiagnosticSeverity::Error ||
           severity == DiagnosticSeverity::Fatal;
}

bool SourceReader::in_system_header(Location at) const
{
    return severities && severities->files &&
           severities->files->in_system_header(tokens.location(at.token) +
                                               severities->location_base);
}

SourcePosition SourceReader::position(Location at) const
{
    return tokens.position(at.token);
}

SourcePosition SourceReader::position(SourceLocation at) const
{
    return tokens.files.position(at);
}

SourceLocation SourceReader::included_from(Location at) const
{
    return included_from(tokens.location(at.token));
}

SourceLocation SourceReader::included_from(SourceLocation at) const
{
    return tokens.files.included_from(at);
}

/* [over.oper]/1: an operator-function-id's spelling, operator and the
   operator's (of () and [], both tokens) */
static const char *operator_spelling(PreprocessingOpOrPunc op)
{
    static constexpr auto spellings = std::to_array<const char *>({
    // NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the lexer's table
#define PREPROCESSING_OP_OR_PUNC(name, spelling, primary, clang_name)          \
    "operator" spelling,
#include "../../lexer/operator-or-punctuator.inc"
#undef PREPROCESSING_OP_OR_PUNC
    });
    if (op == PreprocessingOpOrPunc::Count)
        return "operator co_await";
    if (op == PreprocessingOpOrPunc::LeftParenthesis)
        return "operator()";
    if (op == PreprocessingOpOrPunc::LeftBracket)
        return "operator[]";
    return spellings[static_cast<size_t>(op)];
}

const char *SourceReader::spelling(Name name, size_t *length) const
{
    if (name.is_conversion()) {
        const char *text = "operator";
        *length = strlen(text);
        return text;
    }
    if (name.is_allocation()) {
        const char *text = "operator new";
        if (name.is_deallocation() && name.is_array_allocation())
            text = "operator delete[]";
        else if (name.is_deallocation())
            text = "operator delete";
        else if (name.is_array_allocation())
            text = "operator new[]";
        *length = strlen(text);
        return text;
    }
    if (name.is_operator()) {
        const char *text = operator_spelling(name.operator_token());
        *length = strlen(text);
        return text;
    }
    /* (the member of a closure type a capture makes has no name) */
    if (name == Name(0)) {
        *length = 0;
        return "";
    }
    /* (the type is the function's: Diagnostics::append_function_name) */
    if (name.is_conversion()) {
        *length = strlen("operator");
        return "operator";
    }
    /* (the table's number is one less than the token's, 0 being none) */
    return tokens.files.identifiers.spelling(
        name.identifier_name().identifier - 1, length);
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

uint8_t SourceReader::alignment_limit(SyntaxRef written) const
{
    return tokens.layout_pragma_at(written.first_token());
}

bool SourceReader::writes_bits(Location at) const
{
    std::array<char, 64> text{};
    common::Buffer spelled{};
    buffer_fixed(&spelled, text.data(), text.size());
    (void)tokens.spelling(at.token, &spelled);
    return text[0] == '0' && text[1];
}

Optional<Name> SourceReader::target_features(SyntaxRef written,
                                             Optional<Name> own)
{
    uint32_t pragma = tokens.target_pragma_at(written.first_token());
    if (!pragma)
        return own;
    OwnedBuffer features;
    const char *text = tokens.files.target_strings.data() + pragma - 1;
    common::buffer_append(features.get(), text, strlen(text));
    if (own) {
        size_t length = 0;
        const char *asked = spelling(*own, &length);
        common::buffer_append(features.get(), ",", 1);
        common::buffer_append(features.get(), asked, length);
    }
    common::buffer_append(features.get(), "", 1);
    return name_of(features.data());
}

Location SourceReader::location(SyntaxRef written) const
{
    return Location(written.first_token());
}

Location SourceReader::location_after(SyntaxRef written) const
{
    return Location(written.end_token());
}

Location SourceReader::last_location(SyntaxRef written) const
{
    return Location(written.end_token() - 1);
}

/* a token's spelling without the __ before and after it ([lex.name]/3
   reserves such names to the implementation), into `out` */
static size_t unreserved_spelling(TokenStream &tokens, TokenIndex token,
                                  std::array<char, 64> &out)
{
    common::Buffer spelled{};
    buffer_fixed(&spelled, out.data(), out.size() - 1);
    size_t n = tokens.spelling(token, &spelled);
    if (spelled.failed)
        return 0;
    if (n > 4 && out[0] == '_' && out[1] == '_' && out[n - 1] == '_' &&
        out[n - 2] == '_') {
        memmove(out.data(), out.data() + 2, n - 4);
        n -= 4;
    }
    out[n] = '\0';
    return n;
}

SourceReader::AttributeToken
SourceReader::attribute_token(const syntax::SyntaxAttribute &a)
{
    AttributeToken made;
    made.length = unreserved_spelling(tokens, a.name.token(), made.identifier);
    if (a.gnu)
        made.scope = AttributeNamespace::Gnu;
    if (!a.scope)
        return made;
    AttributeToken scope;
    scope.length =
        unreserved_spelling(tokens, a.scope.token(), scope.identifier);
    made.scope = AttributeNamespace::Other;
    if (scope.names("gnu"))
        made.scope = AttributeNamespace::Gnu;
    if (scope.names("clang") || scope.names("_Clang"))
        made.scope = AttributeNamespace::Clang;
    return made;
}

Optional<SourceReader::AttributeToken>
SourceReader::dropped_attribute_after(SyntaxRef written)
{
    /* (such an attribute may be among the node's tokens, after its last
       child) */
    SyntaxElement last = written;
    while (!last.is_token()) {
        SyntaxElement within = last;
        for (SyntaxElement child : within.elements())
            last = child;
        if (last == within)
            return none_value;
    }
    TokenIndex after = last.token() + 1;
    AttributeToken keyword;
    keyword.length = unreserved_spelling(tokens, after, keyword.identifier);
    if (!keyword.names("attribute"))
        return none_value;
    /* __attribute__ ( ( NAME */
    AttributeToken made;
    made.length = unreserved_spelling(tokens, after + 3, made.identifier);
    made.scope = AttributeNamespace::Gnu;
    return made;
}

Name SourceReader::name(SyntaxElement identifier)
{
    /* [over.oper]/1: operator @ */
    if (!identifier.is_token() &&
        OperatorFunctionId::accepts(identifier.kind())) {
        OperatorFunctionId written(identifier);
        if (auto allocation = syntax::allocation_function_words(written))
            return Name::allocation(allocation->delete_, allocation->array);
        return Name::operator_of(*syntax::operator_function_operator(written));
    }
    if (!identifier.is_token() &&
        ConversionFunctionId::accepts(identifier.kind()))
        return Name::conversion_function();
    /* [class.dtor]/1: ~ class-name, a destructor's name */
    if (!identifier.is_token() && DestructorTypeId::accepts(identifier.kind()))
        return Name::destructor_of(
            name(DestructorTypeId(identifier).identifier()));
    return Name(tokens.identifier(identifier.token()));
}

Name SourceReader::name_of(const char *spelled)
{
    return Name(tokens.files.identifiers.intern(spelled, strlen(spelled)) + 1);
}

size_t SourceReader::spelling(SyntaxElement token, common::Buffer *out) const
{
    return tokens.spelling(token.token(), out);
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

FundamentalType SourceReader::string_literal_type(SyntaxElement literal) const
{
    return tokens[literal.token()].type;
}

StringUnits SourceReader::string_literal_units(SyntaxElement literal) const
{
    const LiteralValue &value = tokens.files.value_of(tokens[literal.token()]);
    return {.first = value.string_offset, .count = value.string_length};
}

void SourceReader::characters(StringUnits units, common::Buffer *out) const
{
    for (uint32_t i = 0; i < units.count; i++) {
        char c = static_cast<char>(code_unit(units, i));
        common::buffer_append(out, &c, 1);
    }
}

uint32_t SourceReader::code_unit(StringUnits units, uint32_t i) const
{
    return tokens.files.phase7().string_code_units()[units.first + i];
}

Optional<Name> SourceReader::string_name(SyntaxElement literal)
{
    if (!literal || !literal.is_token() ||
        literal_kind(literal) != LiteralKind::StringLiteral ||
        string_literal_type(literal) != FundamentalType::Char)
        return none_value;
    StringUnits units = string_literal_units(literal);
    std::array<char, 1024> text{};
    size_t length = 0;
    for (uint32_t i = 0; i < units.count; i++) {
        uint32_t unit = code_unit(units, i);
        /* (the terminating null character, if the units have it) */
        if (unit == 0 && i + 1 == units.count)
            break;
        if (unit == 0 || length + 32 > text.size())
            return none_value;
        text[length++] = static_cast<char>(unit);
    }
    return Name(tokens.files.identifiers.intern(text.data(), length) + 1);
}

Optional<uint64_t> SourceReader::floating_literal_value(SyntaxElement literal)
{
    const Token &token = tokens[literal.token()];
    if (!token.value_known || (token.type != FundamentalType::Float &&
                               token.type != FundamentalType::Double))
        return none_value;
    uint64_t bits = tokens.files.value_of(token).floating_bits_low;
    /* (a float literal's are a float's 32: kept as the double of the same
       value) */
    if (token.type == FundamentalType::Float)
        return std::bit_cast<uint64_t>(static_cast<double>(
            std::bit_cast<float>(static_cast<uint32_t>(bits))));
    return bits;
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

Optional<ObjectLayout>
SourceReader::fundamental_layout(FundamentalType type) const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    uint32_t bytes = 0;
    switch (type) {
    case FundamentalType::Bool:
        bytes = 1;
        break;
    case FundamentalType::Float16:
    case FundamentalType::Bfloat16:
        bytes = 2;
        break;
    case FundamentalType::Float:
        bytes = 4;
        break;
    case FundamentalType::Double:
        bytes = 8;
        break;
    /* [basic.fundamental]/12: binary64 where long double is double
       (Windows, Apple's arm64), else binary128 or x87's 80 bits, kept in
       16 bytes */
    case FundamentalType::LongDouble:
        bytes = 16;
        if (target.long_double_fraction_bits == 52)
            bytes = 8;
        break;
    case FundamentalType::Float128:
        bytes = 16;
        break;
    case FundamentalType::StdNullptrT:
        return pointer_layout();
    /* [impl.clang]: 24 bytes (psABI 3.5.7) and 32 (AAPCS64 B.3) */
    case FundamentalType::BuiltinVaListTag:
        return ObjectLayout{.size = 24, .alignment = 8};
    case FundamentalType::BuiltinVaList:
        return ObjectLayout{.size = 32, .alignment = 8};
    default:
        bytes = width(type) / 8;
        break;
    }
    if (!bytes)
        return none_value;
    return ObjectLayout{.size = bytes, .alignment = bytes};
}

bool SourceReader::has_float128() const
{
    return tokens.files.behavior.long_double_fraction_bits == 63;
}

bool SourceReader::vector_alignment_uncapped() const
{
    return tokens.files.behavior.vector_alignment_uncapped;
}

bool SourceReader::is_x86_64() const
{
    return tokens.files.behavior.x86_64;
}

/* (of the targets, the one whose long is narrower than a pointer) */
bool SourceReader::is_windows() const
{
    return tokens.files.behavior.long_width <
           tokens.files.behavior.pointer_width;
}

bool SourceReader::exceptions() const
{
    return tokens.files.behavior.exceptions;
}

bool SourceReader::builtin_memcpy() const
{
    return tokens.files.behavior.builtin_memcpy;
}

VaListForm SourceReader::va_list_form() const
{
    const ImplementationDefinedBehavior &target = tokens.files.behavior;
    if (target.va_list_is_pointer || target.microsoft_abi)
        return VaListForm::CharPointer;
    if (target.va_list_is_array)
        return VaListForm::TagArray;
    return VaListForm::Struct;
}

ObjectLayout SourceReader::pointer_layout() const
{
    uint32_t bytes = tokens.files.behavior.pointer_width / 8u;
    return {.size = bytes, .alignment = bytes};
}

/* [basic.fundamental]/1: the signed integer types; /7: whether char is
   signed is the implementation's; /8: wchar_t's underlying type */
Optional<uint64_t> SourceReader::nan_payload(StringUnits units) const
{
    uint64_t base = 10;
    uint64_t value = 0;
    uint32_t digits = 0;
    uint32_t i = 0;
    if (units.count != 0 && code_unit(units, 0) == '0') {
        base = 8;
        digits = 1;
        i = 1;
        if (units.count > 1 && (code_unit(units, 1) | 0x20) == 'x') {
            base = 16;
            digits = 0;
            i = 2;
        }
    }
    for (; i < units.count; i++, digits++) {
        uint32_t unit = code_unit(units, i);
        uint64_t digit = base;
        if (unit >= '0' && unit <= '9')
            digit = unit - '0';
        else if ((unit | 0x20) >= 'a' && (unit | 0x20) <= 'f')
            digit = (unit | 0x20) - 'a' + 10;
        if (digit >= base)
            return none_value;
        value = value * base + digit;
    }
    if (units.count != 0 && digits == 0)
        return none_value;
    return value;
}

FundamentalType SourceReader::size_type() const
{
    if (width(FundamentalType::UnsignedLongInt) < 64)
        return FundamentalType::UnsignedLongLongInt;
    return FundamentalType::UnsignedLongInt;
}

/* (Apple's is unsigned long long, though its long has 64 bits) */
FundamentalType SourceReader::uint64_type() const
{
    if (tokens.files.behavior.va_list_is_pointer)
        return FundamentalType::UnsignedLongLongInt;
    return size_type();
}

FundamentalType SourceReader::difference_type() const
{
    if (width(FundamentalType::LongInt) < 64)
        return FundamentalType::LongLongInt;
    return FundamentalType::LongInt;
}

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

common::IntegerOperation integer_operation(BinaryOperator op)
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

Optional<common::Comparison> comparison(BinaryOperator op)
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

static bool is_floating(FundamentalType type)
{
    return type == FundamentalType::Float || type == FundamentalType::Double;
}

static double floating(uint64_t value)
{
    return std::bit_cast<double>(value);
}

static OperationValue valued(uint64_t value)
{
    return {.value = value, .fault = OperationFault::None, .exact = 0};
}

static OperationValue faulted(OperationFault fault)
{
    return {.value = 0, .fault = fault, .exact = 0};
}

OperationValue SourceReader::converted_value(uint64_t value,
                                             FundamentalType from,
                                             FundamentalType to) const
{
    /* (a 128-bit type's value is modelled in 64 bits, sign-extended for
       a signed type: one the other signedness reads differently, as
       an unsigned value of 2^63 or more, is not modelled) */
    if (!is_floating(from) && !is_floating(to)) {
        if (width(to) > 64 && this->is_signed(from) != this->is_signed(to) &&
            from != FundamentalType::Bool && (value >> 63) != 0)
            return faulted(OperationFault::NotModelled);
        return valued(integral_value(value, to));
    }
    if (!is_floating(from)) {
        /* [conv.fpint]/2: "If the value being converted is in the range
           of values that can be represented but the value cannot be
           represented exactly, it is an implementation-defined choice of
           either the next lower or higher representable value": the
           nearest, as the targets' conversion instructions round (once,
           to the destination's format) */
        bool is_signed = this->is_signed(from);
        if (to == FundamentalType::Float) {
            auto f = static_cast<float>(value);
            if (is_signed)
                f = static_cast<float>(static_cast<int64_t>(value));
            return valued(std::bit_cast<uint64_t>(static_cast<double>(f)));
        }
        auto d = static_cast<double>(value);
        if (is_signed)
            d = static_cast<double>(static_cast<int64_t>(value));
        return valued(std::bit_cast<uint64_t>(d));
    }
    double d = floating(value);
    /* [conv.bool]/1: "A zero value ... is converted to false; any other
       value is converted to true" (a NaN is no zero) */
    if (to == FundamentalType::Bool)
        return valued(static_cast<uint64_t>(d != 0));
    /* [conv.double]/1 (a value beyond float's range is the infinity, as
       clang folds it, [impl.clang]); [conv.fpprom]/1: the value
       unchanged */
    if (to == FundamentalType::Float)
        return valued(std::bit_cast<uint64_t>(
            static_cast<double>(static_cast<float>(d))));
    if (to == FundamentalType::Double)
        return valued(value);
    /* [conv.fpint]/1: "The conversion truncates; that is, the fractional
       part is discarded.  The behavior is undefined if the truncated value
       cannot be represented in the destination type." */
    double t = trunc(d);
    unsigned bits = width(to);
    double low = 0;
    double high = ldexp(1.0, static_cast<int>(bits));
    if (is_signed(to)) {
        low = -ldexp(1.0, static_cast<int>(bits) - 1);
        high = -low;
    }
    if (!(t >= low && t < high))
        return faulted(OperationFault::OutOfRange);
    /* (a value of a 128-bit type beyond the model's 64 bits) */
    if (bits > 64 && is_signed(to) && !(t >= -0x1p63 && t < 0x1p63))
        return faulted(OperationFault::NotModelled);
    if (bits > 64 && !is_signed(to) && t >= 0x1p64)
        return faulted(OperationFault::NotModelled);
    if (t < 0)
        return valued(static_cast<uint64_t>(static_cast<int64_t>(t)));
    return valued(static_cast<uint64_t>(t));
}

static common::FloatOperation floating_operation(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Add:
        return common::FloatOperation::Add;
    case BinaryOperator::Subtract:
        return common::FloatOperation::Subtract;
    case BinaryOperator::Multiply:
        return common::FloatOperation::Multiply;
    default:
        return common::FloatOperation::Divide;
    }
}

/* [expr.mul], [expr.add], [expr.rel], [expr.eq] of floating-point
   operands of the type `type` */
static OperationValue floating_binary(BinaryOperator op, uint64_t left,
                                      FundamentalType type, uint64_t right,
                                      Optional<common::Comparison> compared)
{
    common::UInt128 a = common::softfloat_of_double(floating(left));
    common::UInt128 b = common::softfloat_of_double(floating(right));
    /* IEEE-754: a NaN is unordered, only != holds */
    if (compared)
        return valued(common::float_compare(*compared, a, b));
    /* [expr.mul]/4: "If the second operand of / or % is zero the behavior
       is undefined" */
    if (op == BinaryOperator::Divide && floating(right) == 0)
        return faulted(OperationFault::DivisionByZero);
    common::FloatFormat format = common::FloatFormat::Binary64;
    if (type == FundamentalType::Float)
        format = common::FloatFormat::Binary32;
    common::FloatResult result =
        common::float_operate(floating_operation(op), format,
                              common::FloatRounding::NearestEven, a, b);
    if (!result.folded)
        return faulted(OperationFault::NotModelled);
    /* [expr.pre]/4: an operation with no mathematical result (a NaN) is
       undefined; a result beyond the type's range is the infinity, as
       clang folds it ([impl.clang]) */
    double r = common::softfloat_to_double(result.value);
    if (isnan(r))
        return faulted(OperationFault::NotANumber);
    return valued(std::bit_cast<uint64_t>(r));
}

OperationValue SourceReader::binary_value(BinaryOperator op, uint64_t left,
                                          FundamentalType left_type,
                                          uint64_t right,
                                          FundamentalType right_type) const
{
    if (is_floating(left_type)) {
        /* (the rounding mode a pragma sets, [cfenv.syn]: not modelled) */
        if (tokens.files.floating_point_pragma_seen)
            return faulted(OperationFault::NotModelled);
        return floating_binary(op, left, left_type, right, comparison(op));
    }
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
    /* [expr.unary.op]/8: the negative of a floating-point value: its sign
       flipped (of a NaN and a zero too) */
    if (is_floating(type)) {
        if (op == UnaryOperator::Minus)
            return valued(operand ^ (uint64_t{1} << 63));
        return valued(operand);
    }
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
