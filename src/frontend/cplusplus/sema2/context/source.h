/*
 * source.h: the translation unit as written, read for analysis
 * (doc/PLAN-sema2.md, "Context"): where syntax was written, the names its
 * identifiers are uses of, its literals as the lexer classified them.
 * The only place sema2 reads tokens.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <array>

#include "../model/expression.h"
#include "common/constant-arithmetic.h"
#include "common/int128.h"
#include "../model/name.h"
#include "../model/type.h"
#include "frontend/cplusplus/syntax.h"
#include "../syntax/syntax.h"

namespace cplusplus::sema2
{

/* why a binary operation of two constants has no value */
enum class OperationFault : uint8_t {
    None,
    DivisionByZero,     /* [expr.mul]/4: "If the second operand of / or %
                           is zero the behavior is undefined" */
    Overflow,           /* [expr.pre]/4 */
    ShiftCountNegative, /* [expr.shift]/1: "The behavior is undefined if
                           the right operand is negative, or greater than or
                           equal to the width of the promoted left operand" */
    ShiftCountTooLarge,
    NotModelled, /* an operand wider than the model's 64 bits */
    OutOfRange,  /* [conv.fpint]/1: "The behavior is undefined if the
                    truncated value cannot be represented in the
                    destination type" */
    NotANumber,  /* [expr.pre]/4: a floating-point result "not
                    mathematically defined" (clang: a NaN) */
};

/* [basic.types]/4, [basic.align]/1: an object type's size and alignment in
   bytes on the target */
struct ObjectLayout {
    uint64_t size = 0;
    uint32_t alignment = 1;
};

struct OperationValue {
    uint64_t value;
    OperationFault fault;
    /* an Overflow's mathematical value */
    common::Int128 exact;
};

/* constant-arithmetic.h's name of an operator (one that is no comparison) */
common::IntegerOperation integer_operation(BinaryOperator op);
/* the comparison of a relational or equality operator, or none */
Optional<common::Comparison> comparison(BinaryOperator op);

/* [impl.clang]: __builtin_va_list by target: struct __va_list_tag[1]
   (x86-64 System V), struct std::__va_list (AAPCS64) or char *
   (Windows) */
enum class VaListForm : uint8_t { TagArray, Struct, CharPointer };

class SourceReader
{
  public:
    explicit SourceReader(TokenStream &tokens) : tokens(tokens)
    {
    }
    /* where the syntax was written (a node: its first token) */
    /* clang's extension `id` is an error at `at`: no -W option, pragma or
       system header makes it less */
    bool is_error(DiagnosticId id, Location at) const;
    bool in_system_header(Location at) const;
    void severities_from(DiagnosticConsumer &consumer)
    {
        severities = consumer;
    }
    Location location(SyntaxElement written) const;
    Location location(SyntaxRef written) const;
    /* [cpp.pragma]: the N of the #pragma pack(N) `written` begins under
       (0: none; other_layout_pragma: another layout pragma) */
    static constexpr uint8_t other_layout_pragma = 255;
    uint8_t alignment_limit(SyntaxRef written) const;
    /* a literal at `at` with a base prefix: 0xff, 0377 or 0b1 */
    bool writes_bits(Location at) const;
    /* [ext:clang_pragma_attribute]: the target("...") features of the
       #pragma clang attribute regions `written` begins in, then `own`, the
       function's own attribute's */
    Optional<Name> target_features(SyntaxRef written, Optional<Name> own);
    /* (a place already found: an instantiation's, from its pattern) */
    static Location location(Location at)
    {
        return at;
    }
    /* the token after a node: where an omitted part after it would be */
    Location location_after(SyntaxRef written) const;
    /* a node's last token (a call's closing parenthesis) */
    Location last_location(SyntaxRef written) const;
    /* `a` is written before `b` in the translation unit */
    static bool precedes(Location a, Location b)
    {
        return a.token < b.token;
    }
    /* the file, line and column of a place */
    SourcePosition position(Location at) const;
    SourcePosition position(SourceLocation at) const;
    /* where the #include of the place's file is (0: it was not included) */
    SourceLocation included_from(Location at) const;
    SourceLocation included_from(SourceLocation at) const;
    /* [basic.pre]/4: the name an identifier is a use of */
    Name name(SyntaxElement identifier);
    /* ... the name spelled `spelled`: a declaration the compiler makes */
    Name name_of(const char *spelled);
    /* the name's identifier as written, NUL terminated, and its length */
    const char *spelling(Name name, size_t *length) const;
    /* a token as written, into `out`; its length */
    size_t spelling(SyntaxElement token, common::Buffer *out) const;
    /* [dcl.attr.grammar]/4: an attribute-token: its identifier (a
       keyword is one there) without the __ around it that implementations
       allow, and
       its attribute-namespace: none, gnu (also GNU's __attribute__),
       clang (also _Clang), or another */
    enum class AttributeNamespace : uint8_t { None, Gnu, Clang, Other };
    struct AttributeToken {
        std::array<char, 64> identifier{};
        size_t length = 0;
        AttributeNamespace scope = AttributeNamespace::None;
        bool names(const char *text) const
        {
            return strlen(text) == length &&
                   !memcmp(identifier.data(), text, length);
        }
    };
    AttributeToken attribute_token(const syntax::SyntaxAttribute &a);
    /* [ext:gnu_attributes]: the first attribute of a __attribute__ after a
       node which the parser left out of the tree (it changes nothing vcc
       generates) */
    Optional<AttributeToken> dropped_attribute_after(SyntaxRef written);
    /* the identifier is spelled `text` */
    bool spells(SyntaxElement identifier, const char *text);
    /* [lex.name]/3: the name is reserved to the implementation: it has a
       double underscore, or begins with an underscore and an uppercase
       letter (what the implementation declares itself, its builtins) */
    bool is_reserved(Name name) const;
    /* [lex.literal.kinds]: the literal token's kind, and of an integer
       literal its type ([lex.icon]/3) and value, as the lexer found them */
    LiteralKind literal_kind(SyntaxElement literal);
    Type integer_literal_type(SyntaxElement literal);
    uint64_t integer_literal_value(SyntaxElement literal);
    /* [lex.string]: a string-literal's character type (none when the
       lexer refused it) and its code units, its pieces concatenated; the
       i-th of those units */
    FundamentalType string_literal_type(SyntaxElement literal) const;
    StringUnits string_literal_units(SyntaxElement literal) const;
    /* the characters of an ordinary string-literal, escape sequences
       decoded, appended to `out` */
    void characters(StringUnits units, common::Buffer *out) const;
    uint32_t code_unit(StringUnits units, uint32_t i) const;
    /* the payload __builtin_nan's string gives, an integer as strtoull
       reads it; none: another string, the C library's to read */
    Optional<uint64_t> nan_payload(StringUnits units) const;
    /* an ordinary string-literal's characters as a name (an asm label's,
       a section's); none for another literal, or one with a null
       character or longer than a symbol may be here */
    Optional<Name> string_name(SyntaxElement literal);
    /* [lex.fcon]/1: a float or double literal's value, as the model keeps
       a floating-point value: the bits of a double holding it (a float's
       is exactly a double's); none for a long double literal or one the
       lexer could not evaluate */
    Optional<uint64_t> floating_literal_value(SyntaxElement literal);
    /* [conv.prom], [conv.integral], [conv.bool], [conv.fpprom],
       [conv.double], [conv.fpint]: the value of the arithmetic type `to`
       of `value`, a value of the model of `from` (float and double, no
       long double); a value the destination cannot represent is
       OutOfRange */
    OperationValue converted_value(uint64_t value, FundamentalType from,
                                   FundamentalType to) const;
    /* [basic.fundamental]/1-/3: the target's width in bits of an integral
       type, and whether it is signed ([impl.defined]: char's signedness,
       wchar_t's and long's widths) */
    unsigned width(FundamentalType type) const;
    bool is_signed(FundamentalType type) const;
    /* [support.types.layout]/3: "The type size_t is an
       implementation-defined unsigned integer type": unsigned long, or
       unsigned long long where long is narrower than 64 bits (Windows) */
    FundamentalType size_type() const;
    /* [support.types.layout]/2: "The type ptrdiff_t is an
       implementation-defined signed integer type": long, or long long
       where long is narrower than 64 bits (Windows) */
    FundamentalType difference_type() const;
    /* [cstdint.syn]: the target's uint64_t */
    FundamentalType uint64_type() const;
    /* [basic.fundamental], [impl.defined]: a fundamental type's size and
       alignment on the target (each the size, as the LP64 and LLP64
       targets have them); none for void, _BitInt and the va_list types that
       only the old analysis makes fundamental */
    Optional<ObjectLayout> fundamental_layout(FundamentalType type) const;
    /* [impl.clang]: what the target's __builtin_va_list is */
    VaListForm va_list_form() const;
    bool is_x86_64() const;
    bool is_windows() const;
    /* [ext:gnu_float128]: the target's __float128 (x86-64's) */
    bool has_float128() const;
    /* [ext:gnu_vector_size]: a vector larger than 16 bytes is aligned to
       its size (not on AArch64) */
    bool vector_alignment_uncapped() const;
    /* -fexceptions: a handler runs */
    bool exceptions() const;
    /* [ext:gnu_library_builtins]: memcpy by its plain name is the builtin */
    bool builtin_memcpy() const;
    /* [basic.compound]: a pointer's */
    ObjectLayout pointer_layout() const;
    /* [conv.integral]/3: "Otherwise, the result is the unique value of the
       destination type that is congruent to the source integer modulo 2^N,
       where N is the width of the destination type"; [conv.bool]/1: zero
       is false, any other value true.  A value of the model is kept in 64
       bits, sign-extended for a signed type */
    uint64_t integral_value(uint64_t value, FundamentalType to) const;
    /* [expr.mul] to [expr.or]: `left` op `right`, values of the model of
       the operands' types (the common type, [expr.arith.conv]; a shift's
       right operand has its own); a comparison's is 0 or 1.  Where the
       result is not "mathematically defined or not in the range of
       representable values for its type" ([expr.pre]/4) the fault says
       why, and `value` holds the wrapped result */
    OperationValue binary_value(BinaryOperator op, uint64_t left,
                                FundamentalType left_type, uint64_t right,
                                FundamentalType right_type) const;
    /* [expr.unary.op]/7-/10: op `operand`, a value of the model of the
       promoted type `type` (bool for !) */
    OperationValue unary_value(UnaryOperator op, uint64_t operand,
                               FundamentalType type) const;

  private:
    TokenStream &tokens;
    Optional<DiagnosticConsumer &> severities;
};

} // namespace cplusplus::sema2
