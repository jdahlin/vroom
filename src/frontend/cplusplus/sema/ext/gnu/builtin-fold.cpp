/*
 * builtin-fold.cpp: [ext:gnu_library_builtins] the builtins a constant
 * expression evaluates, as clang's ExprConstant.cpp does: the bit
 * operations, the overflow builtins, the classifications of floating
 * values and the string and memory functions on arrays of constant
 * objects.  evaluate_call looks the builtin up in the registry
 * (builtin-registry.cpp) and calls evaluate_builtin_fold; a call whose
 * arguments are not constants, or that clang does not fold, is not a
 * constant expression.
 */
#include "common/int128.h"
#include <array>
#include <bit>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/sema.h"
#include <math.h>

namespace cplusplus
{

/* the width in bits of an integer type, a bool's being its byte */
static unsigned integer_bits(const ImplementationDefinedBehavior &b,
                             FundamentalType f)
{
    if (f == FundamentalType::Bool)
        return 8;
    return fundamental_type_width(b, f);
}

/* the operation of frontend/builtin-fold.h that a registry row's number
   names */
static int shared_integer_operation(BuiltinIntegerOp op)
{
    switch (op) {
    case BuiltinIntegerOp::Clz:
        return VfoldClz;
    case BuiltinIntegerOp::Ctz:
        return VfoldCtz;
    case BuiltinIntegerOp::Popcount:
        return VfoldPopcount;
    case BuiltinIntegerOp::Ffs:
        return VfoldFfs;
    case BuiltinIntegerOp::Parity:
        return VfoldParity;
    case BuiltinIntegerOp::Clrsb:
        return VfoldClrsb;
    case BuiltinIntegerOp::Bswap:
        return VfoldBswap;
    case BuiltinIntegerOp::Bitreverse:
        return VfoldBitreverse;
    case BuiltinIntegerOp::RotateLeft:
        return VfoldRotateLeft;
    case BuiltinIntegerOp::RotateRight:
        return VfoldRotateRight;
    case BuiltinIntegerOp::Absolute:
        return VfoldAbsolute;
    case BuiltinIntegerOp::Expect:
        return VfoldExpect;
    }
    return VfoldNone;
}

/* [expr.const]: the integer builtins, on the first argument's width */
Constness SemanticAnalysis::evaluate_integer_builtin(ConstantEvaluation &state,
                                                     const GnuBuiltin &b,
                                                     const SemanticNode &call,
                                                     ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    std::array<ConstantValue, 2> x;
    for (uint32_t i = 0; i < invocation.arguments_count() && i < 2; i++) {
        Constness c = evaluate_node(state, items[i], x[i]);
        if (c != Constness::Constant)
            return c;
        if (x[i].kind != ConstantValue::Kind::Integer)
            return Constness::Unknown;
    }
    FundamentalType f = fundamental_of(semantics[items[0]].type);
    if (f == FundamentalType::None)
        return Constness::Unknown;
    unsigned width = integer_bits(tokens.files.behavior, f);
    common::UInt128 result = 0;
    int operation =
        shared_integer_operation(static_cast<BuiltinIntegerOp>(b.which));
    switch (operation) {
    case VfoldRotateLeft:
    case VfoldRotateRight:
        if (invocation.arguments_count() != 2)
            return Constness::Unknown;
        result = vfold_rotate(x[0].integer, width, x[1].integer,
                              operation == VfoldRotateRight);
        break;
    case VfoldExpect:
        result = x[0].integer;
        break;
    default:
        /* clang: "__builtin_clz(0)" is not a constant (undefined) */
        if (!vfold_integer(operation, x[0].integer, width, &result))
            return Constness::NotConstant;
        break;
    }
    FundamentalType r = fundamental_of(call.type);
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer = integer_wrap(tokens.files.behavior, r, result);
    return Constness::Constant;
}

/* the classes of fpclassify, in clang's order of its five arguments */
enum class FpClass : uint8_t { Nan, Infinite, Normal, Subnormal, Zero };

/* the exponent of the least normal number of a floating type: [basic.fundamental]/12's
   binary16, binary32, binary64, x87's 80 bits and binary128 */
static int least_normal_exponent(const ImplementationDefinedBehavior &behavior,
                                 FundamentalType f)
{
    if (f == FundamentalType::Float)
        return -126;
    if (f == FundamentalType::Float16)
        return -14;
    if (f == FundamentalType::LongDouble &&
        behavior.long_double_fraction_bits != 52)
        return -16382;
    return -1022;
}

/* a value's class, from its binary128 bits (every format's values are one) */
static FpClass classify_floating_bits(common::UInt128 bits, int least)
{
    if (common::softfloat_is_nan(bits))
        return FpClass::Nan;
    if (common::softfloat_is_infinity(bits))
        return FpClass::Infinite;
    if (!common::softfloat_is_nonzero(bits))
        return FpClass::Zero;
    int exponent = static_cast<int>((bits >> 112) & 0x7fff) - 16383;
    if (exponent < least)
        return FpClass::Subnormal;
    return FpClass::Normal;
}

/* the exact value of a floating operand as binary128 bits; an integer one
   (the classification builtins take them) as the double it converts to */
static bool floating_operand_bits(const ConstantValue &x, common::UInt128 &bits)
{
    if (x.kind == ConstantValue::Kind::Integer) {
        bits = common::softfloat_of_double(
            static_cast<double>(static_cast<common::Int128>(x.integer)));
        return true;
    }
    if (x.kind == ConstantValue::Kind::Floating) {
        bits = floating_value_bits(x.floating);
        return true;
    }
    if (x.kind == ConstantValue::Kind::LongDouble) {
        bits = x.integer;
        return true;
    }
    return false;
}

/* a floating result from binary128 bits: the double when it holds the
   value, long double's own kind when not */
static ConstantValue floating_result(common::UInt128 bits)
{
    ConstantValue r;
    r.floating = common::softfloat_to_double(bits);
    if (common::softfloat_of_double(r.floating) == bits) {
        r.kind = ConstantValue::Kind::Floating;
        return r;
    }
    r.kind = ConstantValue::Kind::LongDouble;
    r.integer = bits;
    return r;
}

Constness SemanticAnalysis::evaluate_floating_classification(
    ConstantEvaluation &state, const GnuBuiltin &b, const SemanticNode &call,
    ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    std::array<ConstantValue, 2> x;
    /* fpclassify's five leading arguments are the classes' values */
    uint32_t first = 0;
    if (static_cast<BuiltinFloatOp>(b.which) == BuiltinFloatOp::Fpclassify)
        first = 5;
    uint32_t operands = invocation.arguments_count() - first;
    if (operands < 1 || operands > 2)
        return Constness::Unknown;
    std::array<common::UInt128, 2> operand_bits = {};
    FundamentalType first_type = FundamentalType::None;
    for (uint32_t i = 0; i < operands; i++) {
        Constness c = evaluate_node(state, items[first + i], x[i]);
        if (c != Constness::Constant)
            return c;
        FundamentalType f = fundamental_of(semantics[items[first + i]].type);
        if (!fundamental_type_is_floating(f) &&
            !fundamental_type_is_integral(f))
            return Constness::Unknown;
        if (i == 0)
            first_type = f;
        if (!floating_operand_bits(x[i], operand_bits[i]))
            return Constness::Unknown;
    }
    common::UInt128 a = operand_bits[0], c2 = operand_bits[1];
    FpClass k = classify_floating_bits(
        a, least_normal_exponent(tokens.files.behavior, first_type));
    bool unordered =
        common::softfloat_is_nan(a) || common::softfloat_is_nan(c2);
    const common::UInt128 sign = static_cast<common::UInt128>(1) << 127;
    bool negative = (a & sign) != 0;
    long result = 0;
    auto compared = [&](common::Comparison comparison) {
        return common::float_compare(comparison, a, c2);
    };
    switch (static_cast<BuiltinFloatOp>(b.which)) {
    case BuiltinFloatOp::Isnan:
        result = k == FpClass::Nan;
        break;
    case BuiltinFloatOp::Isinf:
        result = k == FpClass::Infinite;
        break;
    case BuiltinFloatOp::Isfinite:
        result = k != FpClass::Nan && k != FpClass::Infinite;
        break;
    case BuiltinFloatOp::Isnormal:
        result = k == FpClass::Normal;
        break;
    case BuiltinFloatOp::Signbit:
        result = negative;
        break;
    case BuiltinFloatOp::IsinfSign:
        if (k == FpClass::Infinite)
            result = 1;
        if (k == FpClass::Infinite && negative)
            result = -1;
        break;
    case BuiltinFloatOp::Fpclassify: {
        /* the argument of the class: nan, infinite, normal, subnormal,
           zero */
        ConstantValue chosen;
        Constness c =
            evaluate_node(state, items[std::to_underlying(k)], chosen);
        if (c != Constness::Constant)
            return c;
        v = chosen;
        return Constness::Constant;
    }
    case BuiltinFloatOp::Isgreater:
        result = compared(common::Comparison::Greater);
        break;
    case BuiltinFloatOp::Isgreaterequal:
        result = compared(common::Comparison::GreaterEqual);
        break;
    case BuiltinFloatOp::Isless:
        result = compared(common::Comparison::Less);
        break;
    case BuiltinFloatOp::Islessequal:
        result = compared(common::Comparison::LessEqual);
        break;
    case BuiltinFloatOp::Islessgreater:
        result = !unordered && compared(common::Comparison::NotEqual);
        break;
    case BuiltinFloatOp::Isunordered:
        result = unordered;
        break;
    case BuiltinFloatOp::Iszero:
        result = k == FpClass::Zero;
        break;
    case BuiltinFloatOp::Issubnormal:
        result = k == FpClass::Subnormal;
        break;
    case BuiltinFloatOp::Isfpclass: {
        /* LLVM's FPClassTest bits: signalling and quiet NaN, then negative
           infinity, normal, subnormal, zero and the positive ones; a NaN
           is signalling when the top bit of its fraction is clear */
        unsigned selected = 0;
        switch (k) {
        case FpClass::Nan:
            selected = 1;
            if ((a >> 111) & 1)
                selected = 2;
            break;
        case FpClass::Infinite:
            selected = 0x200;
            if (negative)
                selected = 0x4;
            break;
        case FpClass::Normal:
            selected = 0x100;
            if (negative)
                selected = 0x8;
            break;
        case FpClass::Subnormal:
            selected = 0x80;
            if (negative)
                selected = 0x10;
            break;
        case FpClass::Zero:
            selected = 0x40;
            if (negative)
                selected = 0x20;
            break;
        }
        result = (static_cast<unsigned>(x[1].integer) & selected) != 0;
        break;
    }
    case BuiltinFloatOp::Fabs:
        v = floating_result(a & ~sign);
        return Constness::Constant;
    case BuiltinFloatOp::Copysign:
        v = floating_result((a & ~sign) | (c2 & sign));
        return Constness::Constant;
    /* llvm::minnum, maxnum, minimumnum and maximumnum on APFloat: a quiet
       NaN operand gives the other one; the *_num pair also orders -0 below
       +0 */
    case BuiltinFloatOp::Fmin:
    case BuiltinFloatOp::Fmax:
    case BuiltinFloatOp::FminimumNum:
    case BuiltinFloatOp::FmaximumNum: {
        auto op = static_cast<BuiltinFloatOp>(b.which);
        bool maximum =
            op == BuiltinFloatOp::Fmax || op == BuiltinFloatOp::FmaximumNum;
        /* (both NaN: the *_num pair's result is a quiet one, LLVM's) */
        const bool numbers = op == BuiltinFloatOp::FminimumNum ||
                             op == BuiltinFloatOp::FmaximumNum;
        const common::UInt128 quiet = static_cast<common::UInt128>(1) << 111;
        if (common::softfloat_is_nan(a)) {
            if (numbers && common::softfloat_is_nan(c2))
                v = floating_result(c2 | quiet);
            else
                v = floating_result(c2);
            return Constness::Constant;
        }
        if (common::softfloat_is_nan(c2)) {
            v = floating_result(a);
            return Constness::Constant;
        }
        bool zeros = !common::softfloat_is_nonzero(a) &&
                     !common::softfloat_is_nonzero(c2);
        common::UInt128 chosen = a;
        if ((op == BuiltinFloatOp::FminimumNum ||
             op == BuiltinFloatOp::FmaximumNum) &&
            zeros) {
            /* -0 is the least of the two zeros */
            /* the maximum is the second zero when the first is -0, the
               minimum when it is +0 */
            bool a_negative = (a & sign) != 0;
            if (maximum == a_negative)
                chosen = c2;
        } else if (maximum) {
            if (common::float_compare(common::Comparison::Less, a, c2))
                chosen = c2;
        } else if (common::float_compare(common::Comparison::Less, c2, a)) {
            chosen = c2;
        }
        v = floating_result(chosen);
        return Constness::Constant;
    }
    }
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer =
        static_cast<common::UInt128>(static_cast<common::Int128>(result));
    return Constness::Constant;
}

/*
 * The string and memory builtins on a pointer into an array of constant
 * objects ([expr.const]; clang's ExprConstant.cpp, evaluating strlen,
 * strcmp, strncmp, memcmp, memchr, __builtin_char_memchr and the wide
 * forms): the element values are the array's, an access past the end is not
 * a constant expression.
 */
Constness SemanticAnalysis::evaluate_string_builtin(ConstantEvaluation &state,
                                                    const GnuBuiltin &b,
                                                    const SemanticNode &call,
                                                    ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    /* (memcmp and memchr take void pointers: the pointer is the argument
       before the conversions to void and from a more cv-qualified type,
       which is the same address, and its type tells the elements'; a null
       pointer constant's own conversion is kept) */
    std::array<SemanticIndex, 3> nodes = {};
    std::array<ConstantValue, 3> x;
    for (uint32_t i = 0; i < invocation.arguments_count() && i < 3; i++) {
        nodes[i] = items[i];
        while (semantics[nodes[i]].kind == SemanticNode::Kind::Conversion &&
               (static_cast<ConversionKind>(semantics[nodes[i]].op) ==
                    ConversionKind::Pointer ||
                static_cast<ConversionKind>(semantics[nodes[i]].op) ==
                    ConversionKind::QualificationCast) &&
               is_pointer(semantics[semantics[nodes[i]]
                                        .as<SemanticNode::Kind::Conversion>()
                                        .operand()]
                              .type))
            nodes[i] = semantics[nodes[i]]
                           .as<SemanticNode::Kind::Conversion>()
                           .operand();
        Constness c = evaluate_node(state, nodes[i], x[i]);
        if (c != Constness::Constant)
            return c;
    }
    auto op = static_cast<BuiltinStringOp>(b.which);
    auto element_at = [&state](const ConstantValue &pointer, uint64_t i,
                               uint64_t &value) {
        if (!pointer.count || !pointer.extent ||
            pointer.offset + i >= pointer.extent)
            return false;
        /* an array the evaluation holds no values of (a variable that is
           not constexpr) has its extent but a base past every element
           (evaluate_array_pointer): nothing to read */
        const uint64_t at = pointer.base + pointer.offset + i;
        /* (an indeterminate element, a bit-cast's padding, has no
           value to read) */
        if (at >= state.elements.size() ||
            state.elements[at].kind == ConstantValue::Kind::None)
            return false;
        value = static_cast<uint64_t>(state.elements[at].integer);
        return true;
    };
    /* a count of 0 reads nothing (clang: memcmp(0, 0, 0) is 0): equal, or
       no element found */
    const bool counted =
        op == BuiltinStringOp::Strncmp || op == BuiltinStringOp::Memcmp ||
        op == BuiltinStringOp::Memchr || op == BuiltinStringOp::Wmemcmp ||
        op == BuiltinStringOp::Wmemchr || op == BuiltinStringOp::Wcsncmp;
    if (counted && x[2].kind == ConstantValue::Kind::Integer && !x[2].integer) {
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        if (op == BuiltinStringOp::Memchr || op == BuiltinStringOp::Wmemchr)
            v.kind = ConstantValue::Kind::Pointer;
        return Constness::Constant;
    }
    QualifiedType from = semantics[nodes[0]].type;
    QualifiedType element;
    if (is_pointer(from))
        element = type_table[from.unqualified()].operand;
    else
        return Constness::Unknown;
    FundamentalType f = fundamental_of(element);
    bool narrow =
        op != BuiltinStringOp::Wcslen && op != BuiltinStringOp::Wmemcmp &&
        op != BuiltinStringOp::Wmemchr && op != BuiltinStringOp::Wcscmp &&
        op != BuiltinStringOp::Wcsncmp && op != BuiltinStringOp::Wcschr;
    /* [impl.clang] the narrow ones read only arrays of a character type
       (char, signed char, unsigned char, char8_t): another element type,
       bool and an incomplete class among them, is "not supported" there,
       no constant */
    const bool character =
        f == FundamentalType::Char || f == FundamentalType::SignedChar ||
        f == FundamentalType::UnsignedChar || f == FundamentalType::Char8T;
    if (narrow && !character)
        return Constness::NotConstant;
    if (f == FundamentalType::None)
        return Constness::Unknown;
    /* (memcmp compares the bytes of both objects: elements of another type
       in the second are no constant, as clang's) */
    if (op == BuiltinStringOp::Memcmp || op == BuiltinStringOp::Wmemcmp) {
        QualifiedType other = semantics[nodes[1]].type;
        if (is_pointer(other) &&
            fundamental_of(type_table[other.unqualified()].operand) != f)
            return Constness::NotConstant;
    }
    unsigned width = integer_bits(tokens.files.behavior, f);
    if (narrow && width != 8)
        return Constness::Unknown;
    uint64_t mask = ~static_cast<uint64_t>(0);
    if (width < 64)
        mask = (static_cast<uint64_t>(1) << width) - 1;
    bool wide_signed = fundamental_type_is_signed(tokens.files.behavior, f);
    auto signed_value = [&](uint64_t u) -> int64_t {
        u &= mask;
        if (!narrow && wide_signed && width < 64 && (u >> (width - 1)))
            return static_cast<int64_t>(u | ~mask);
        return static_cast<int64_t>(u);
    };
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    if (op == BuiltinStringOp::Strlen || op == BuiltinStringOp::Wcslen) {
        uint64_t n = 0, e = 0;
        for (;; n++) {
            if (!element_at(x[0], n, e))
                return Constness::NotConstant;
            if ((e & mask) == 0)
                break;
        }
        v.integer = n;
        return Constness::Constant;
    }
    /* strcmp's elements compare as unsigned char, wcscmp's as wchar_t */
    if (op == BuiltinStringOp::Strcmp || op == BuiltinStringOp::Strncmp ||
        op == BuiltinStringOp::Wcscmp || op == BuiltinStringOp::Wcsncmp) {
        uint64_t limit = ~static_cast<uint64_t>(0);
        if (op == BuiltinStringOp::Strncmp || op == BuiltinStringOp::Wcsncmp)
            limit = static_cast<uint64_t>(x[2].integer);
        for (uint64_t n = 0; n < limit; n++) {
            uint64_t a = 0, c = 0;
            if (!element_at(x[0], n, a) || !element_at(x[1], n, c))
                return Constness::NotConstant;
            if ((a & mask) != (c & mask)) {
                int sign = 1;
                if (narrow && (a & mask) < (c & mask))
                    sign = -1;
                if (!narrow && signed_value(a) < signed_value(c))
                    sign = -1;
                v.integer = static_cast<common::UInt128>(
                    static_cast<common::Int128>(sign));
                return Constness::Constant;
            }
            if ((a & mask) == 0)
                break;
        }
        v.integer = 0;
        return Constness::Constant;
    }
    if (op == BuiltinStringOp::Memcmp || op == BuiltinStringOp::Wmemcmp) {
        auto limit = static_cast<uint64_t>(x[2].integer);
        for (uint64_t n = 0; n < limit; n++) {
            uint64_t a = 0, c = 0;
            if (!element_at(x[0], n, a) || !element_at(x[1], n, c))
                return Constness::NotConstant;
            int64_t l = signed_value(a), r = signed_value(c);
            if (l != r) {
                int sign = 1;
                if (l < r)
                    sign = -1;
                v.integer = static_cast<common::UInt128>(
                    static_cast<common::Int128>(sign));
                return Constness::Constant;
            }
        }
        v.integer = 0;
        return Constness::Constant;
    }
    /* strchr, wcschr: the pointer to the first element equal to the value
       (converted to the element type), the terminator included, null if
       none */
    if (op == BuiltinStringOp::Strchr || op == BuiltinStringOp::Wcschr) {
        const uint64_t sought = static_cast<uint64_t>(x[1].integer) & mask;
        for (uint64_t n = 0;; n++) {
            uint64_t e = 0;
            if (!element_at(x[0], n, e))
                return Constness::NotConstant;
            if ((e & mask) == sought)
                return offset_pointer(x[0], static_cast<common::Int128>(n), v);
            if ((e & mask) == 0)
                break;
        }
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Pointer;
        return Constness::Constant;
    }
    /* memchr, __builtin_char_memchr, wmemchr: the pointer to the first
       element equal to the value, null if none in the first n */
    uint64_t wanted = static_cast<uint64_t>(x[1].integer) & mask;
    auto limit = static_cast<uint64_t>(x[2].integer);
    for (uint64_t n = 0; n < limit; n++) {
        uint64_t e = 0;
        if (!element_at(x[0], n, e))
            return Constness::NotConstant;
        if ((e & mask) == wanted)
            return offset_pointer(x[0], static_cast<common::Int128>(n), v);
    }
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Pointer;
    return Constness::Constant;
}

/*
 * __builtin_classify_type (e): the class number of the type of e, which is
 * not evaluated (GCC's type_class values, clang's): 0 void, 1 an integer
 * type, 3 an enumeration, 4 bool, 5 a pointer, array or function, 8 a
 * floating type, 12 a class, 13 a union.  A type this front end has no
 * number for yet is not a constant.
 */
Constness
SemanticAnalysis::evaluate_classify_type_builtin(const SemanticNode &call,
                                                 ConstantValue &v) const
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    if (invocation.arguments_count() != 1)
        return Constness::Unknown;
    QualifiedType t =
        semantics[semantics.nodes(invocation.arguments_first())[0]].type;
    const struct Type &r = type_table[t.unqualified()];
    int number = -1;
    switch (r.kind) {
    case Type::Kind::Fundamental: {
        FundamentalType f = fundamental_of(t);
        if (f == FundamentalType::Void)
            number = 0;
        else if (f == FundamentalType::Bool)
            number = 4;
        else if (fundamental_type_is_floating(f))
            number = 8;
        else if (fundamental_type_is_integral(f))
            number = 1;
        break;
    }
    case Type::Kind::Enumeration:
        number = 3;
        break;
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::Function:
        number = 5;
        break;
    case Type::Kind::ClassType:
        number = 12;
        if (entity_table[r.entity].union_)
            number = 13;
        break;
    default:
        break;
    }
    if (number < 0)
        return Constness::Unknown;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer = static_cast<common::UInt128>(number);
    return Constness::Constant;
}

/* whether evaluating the expression n changes nothing: names, constants
   and the operators that only compute (no assignment, increment or call) */
bool SemanticAnalysis::effect_free(SemanticIndex n) const
{
    const SemanticNode &x = semantics[n];
    switch (x.kind) {
    case SemanticNode::Kind::Constant:
    case SemanticNode::Kind::StringLiteral:
    case SemanticNode::Kind::Entity:
    case SemanticNode::Kind::Zero:
        return true;
    case SemanticNode::Kind::Conversion:
    case SemanticNode::Kind::Unary:
    case SemanticNode::Kind::Address:
    case SemanticNode::Kind::Indirection:
    case SemanticNode::Kind::Member:
        return effect_free(x.children()[0]);
    case SemanticNode::Kind::Binary:
    case SemanticNode::Kind::Subscript:
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr:
    case SemanticNode::Kind::Comma: {
        std::array<SemanticIndex, 4> operands = x.children();
        return effect_free(operands[0]) && effect_free(operands[1]);
    }
    case SemanticNode::Kind::Conditional: {
        auto chosen = x.as<SemanticNode::Kind::Conditional>();
        return effect_free(chosen.condition()) &&
               effect_free(chosen.when_true()) &&
               effect_free(chosen.when_false());
    }
    default:
        return false;
    }
}

bool SemanticAnalysis::reads_a_value(SemanticIndex n) const
{
    if (!n)
        return false;
    const SemanticNode &x = semantics[n];
    switch (x.kind) {
    case SemanticNode::Kind::Conversion:
        if (x.conversion() == ConversionKind::LvalueToRvalue &&
            !semantics[x.as<SemanticNode::Kind::Conversion>().operand()]
                 .type.cv()
                 .has(cv_const))
            return true;
        return reads_a_value(x.as<SemanticNode::Kind::Conversion>().operand());
    case SemanticNode::Kind::Unary:
    case SemanticNode::Kind::Address:
    case SemanticNode::Kind::Indirection:
    case SemanticNode::Kind::Member:
        return reads_a_value(x.children()[0]);
    case SemanticNode::Kind::Binary:
    case SemanticNode::Kind::Subscript:
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr:
    case SemanticNode::Kind::Comma: {
        std::array<SemanticIndex, 4> operands = x.children();
        return reads_a_value(operands[0]) || reads_a_value(operands[1]);
    }
    case SemanticNode::Kind::Conditional: {
        auto chosen = x.as<SemanticNode::Kind::Conditional>();
        return reads_a_value(chosen.condition()) ||
               reads_a_value(chosen.when_true()) ||
               reads_a_value(chosen.when_false());
    }
    default:
        return false;
    }
}

/*
 * __builtin_object_size (p, type) as clang's ExprConstant.cpp answers it:
 * the bytes from the pointer to the end of the variable it points into
 * (types 0 and 2) or of the array whose element it points to (types 1 and
 * 3; the variable for a pointer to it), 0 past it; a string literal has
 * the closest-subobject types only.  Any other call is not a constant
 * here.
 */
Constness
SemanticAnalysis::evaluate_object_size_builtin(ConstantEvaluation &state,
                                               const SemanticNode &call,
                                               bool dynamic, ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    if (invocation.arguments_count() != 2)
        return Constness::Unknown;
    /* (the pointer as written, before the conversion to const void *) */
    SemanticIndex node = items[0];
    while (semantics[node].kind == SemanticNode::Kind::Conversion &&
           (semantics[node].conversion() == ConversionKind::Pointer ||
            semantics[node].conversion() == ConversionKind::QualificationCast))
        node = semantics[node].as<SemanticNode::Kind::Conversion>().operand();
    /* [impl.clang] the operand is not evaluated for its effects: clang
       finds the object while ignoring them (here: the right operand of a
       comma; another operand with an effect has no answer) */
    bool skipped = false;
    while (!effect_free(node) &&
           semantics[node].kind == SemanticNode::Kind::Comma) {
        node = semantics[node].as<SemanticNode::Kind::Comma>().right();
        skipped = true;
    }
    ConstantValue pointer, type;
    if (!effect_free(node)) {
        /* [ext:gnu_library_builtins] of a pointer into what a call
           returned: one the evaluation can run designates its object, as
           below; of another, clang's answer is the unknown size,
           "(size_t)-1" for the maximum estimates (types 0 and 1), 0 for
           the minimum ones (2 and 3); __builtin_dynamic_object_size is
           left unanswered */
        SemanticIndex root = node;
        while (semantics[root].kind == SemanticNode::Kind::Conversion ||
               semantics[root].kind == SemanticNode::Kind::Address ||
               semantics[root].kind == SemanticNode::Kind::Member ||
               semantics[root].kind == SemanticNode::Kind::Indirection ||
               semantics[root].kind == SemanticNode::Kind::Subscript)
            root = semantics[root].children()[0];
        if (dynamic || semantics[root].kind != SemanticNode::Kind::Call)
            return Constness::Unknown;
        /* (the run below is in the caller's evaluation, which the operand
           must not change: only a free function of no arguments, which
           reaches none of the caller's objects, is run or answered) */
        SemanticIndex callee =
            semantics[root].as<SemanticNode::Kind::Call>().callee();
        if (semantics[callee].kind == SemanticNode::Kind::Conversion)
            callee = semantics[callee]
                         .as<SemanticNode::Kind::Conversion>()
                         .operand();
        auto called = semantics[root].as<SemanticNode::Kind::Call>();
        if (called.object() || called.arguments_count() ||
            semantics[callee].kind != SemanticNode::Kind::Entity)
            return Constness::Unknown;
        if (evaluate_node(state, node, pointer) != Constness::Constant) {
            ConstantValue which;
            if (evaluate_node(state, items[1], which) != Constness::Constant ||
                which.kind != ConstantValue::Kind::Integer || which.integer > 3)
                return Constness::Unknown;
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Integer;
            if (!(which.integer & 2))
                v.integer = ~uint64_t{0};
            return Constness::Constant;
        }
    }
    /* (a value read after the skipped effects may be one they changed:
       clang's answer is then the unknown size, -1 for types 0 and 1, 0 for
       2 and 3) */
    if (skipped && reads_a_value(node)) {
        Constness t = evaluate_node(state, items[1], type);
        if (t != Constness::Constant)
            return t;
        if (type.kind != ConstantValue::Kind::Integer)
            return Constness::Unknown;
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        v.integer = 0;
        if (type.integer < 2)
            v.integer = ~uint64_t{0};
        return Constness::Constant;
    }
    Constness c = evaluate_node(state, node, pointer);
    /* (the pointer is not evaluated for its value, as clang's: a pointer
       that is no constant makes the answer one the compiler does not know,
       not a program that is not constant) */
    if (c == Constness::NotConstant)
        return Constness::Unknown;
    if (c != Constness::Constant)
        return c;
    c = evaluate_node(state, items[1], type);
    if (c != Constness::Constant)
        return c;
    QualifiedType from = semantics[node].type;
    if (pointer.kind != ConstantValue::Kind::Pointer ||
        type.kind != ConstantValue::Kind::Integer || !pointer.count ||
        !is_pointer(from))
        return Constness::Unknown;
    bool closest = static_cast<bool>(type.integer & 1);
    uint64_t offset = 0, step = 0, end = 0;
    if (Optional<sema::Variable> e =
            pointed_variable(state, pointer, offset, step)) {
        end = size_of_type(entity_table[e.value()].type);
        if (closest && pointer.extent && pointer.offset <= pointer.extent &&
            step < end)
            end = offset + (pointer.extent - pointer.offset) * step;
    } else if (pointer.literal && pointer.extent && closest) {
        /* (clang folds the closest-subobject types 1 and 3 of a literal;
           the whole-object types 0 and 2 it leaves to run time) */
        FundamentalType f =
            fundamental_of(type_table[from.unqualified()].operand);
        if (f == FundamentalType::None)
            return Constness::Unknown;
        step = integer_bits(tokens.files.behavior, f) / 8;
        offset = pointer.offset * step;
        end = pointer.extent * step;
    } else {
        return Constness::Unknown;
    }
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    if (end > offset)
        v.integer = end - offset;
    return Constness::Constant;
}

/*
 * __builtin_add_overflow (a, b, &r) and the subtraction and multiplication
 * ones, typed forms included: r gets the exact result converted to its
 * type; the value is whether that changed it.  A constant expression
 * writes the object the pointer designates.
 */
Constness SemanticAnalysis::evaluate_overflow_builtin(ConstantEvaluation &state,
                                                      const GnuBuiltin &b,
                                                      const SemanticNode &call,
                                                      ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    if (invocation.arguments_count() != 3)
        return Constness::Unknown;
    std::array<ConstantValue, 3> x;
    for (uint32_t i = 0; i < 3; i++) {
        Constness c = evaluate_node(state, items[i], x[i]);
        if (c != Constness::Constant)
            return c;
    }
    if (x[0].kind != ConstantValue::Kind::Integer ||
        x[1].kind != ConstantValue::Kind::Integer ||
        x[2].kind != ConstantValue::Kind::Pointer || !x[2].count ||
        x[2].extent > 1)
        return Constness::Unknown;
    FundamentalType fa = fundamental_of(semantics[items[0]].type);
    FundamentalType fb = fundamental_of(semantics[items[1]].type);
    FundamentalType fr = fundamental_of(
        type_table[semantics[items[2]].type.unqualified()].operand);
    if (fa == FundamentalType::None || fb == FundamentalType::None ||
        fr == FundamentalType::None ||
        fundamental_type_width(tokens.files.behavior, fa) > 64 ||
        fundamental_type_width(tokens.files.behavior, fb) > 64 ||
        fundamental_type_width(tokens.files.behavior, fr) > 64)
        return Constness::Unknown;
    common::Int128 l =
        integer_value(tokens.files.behavior, fa,
                      integer_wrap(tokens.files.behavior, fa, x[0].integer));
    common::Int128 r =
        integer_value(tokens.files.behavior, fb,
                      integer_wrap(tokens.files.behavior, fb, x[1].integer));
    common::Int128 exact = 0;
    switch (b.which) {
    case 1:
        exact = l + r;
        break;
    case 2:
        exact = l - r;
        break;
    default:
        exact = l * r;
        break;
    }
    /* the products of two 64-bit values may not fit 128 bits as the
       unsigned ones; the operands here are at most 64 bits wide, and
       unsigned 64-bit ones the __int128 holds */
    uint64_t kept = integer_wrap(tokens.files.behavior, fr,
                                 static_cast<common::UInt128>(exact));
    common::Int128 stored = integer_value(tokens.files.behavior, fr, kept);
    ConstantValue result = value_of(fr, kept);
    uint32_t place = x[2].first;
    if (place_read_only(state, place))
        return Constness::NotConstant;
    place_value(state, place) = result;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer = stored != exact;
    return Constness::Constant;
}

/*
 * [ext:clang_builtin_functions] __builtin_addc (a, b, carry_in, &carry_out) and
 * __builtin_subc, of unsigned operands of one type: the sum a + b +
 * carry_in (the difference a - b - carry_in) modulo 2^N, and carry_out 1
 * when either step carried (borrowed).  A constant expression writes the
 * object the pointer designates.
 */
Constness SemanticAnalysis::evaluate_carry_builtin(ConstantEvaluation &state,
                                                   const GnuBuiltin &b,
                                                   const SemanticNode &call,
                                                   ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    if (invocation.arguments_count() != 4)
        return Constness::Unknown;
    std::array<ConstantValue, 4> x;
    for (uint32_t i = 0; i < 4; i++) {
        Constness c = evaluate_node(state, items[i], x[i]);
        if (c != Constness::Constant)
            return c;
    }
    FundamentalType t = fundamental_of(call.type);
    if (x[0].kind != ConstantValue::Kind::Integer ||
        x[1].kind != ConstantValue::Kind::Integer ||
        x[2].kind != ConstantValue::Kind::Integer ||
        x[3].kind != ConstantValue::Kind::Pointer || !x[3].count ||
        x[3].extent > 1 || t == FundamentalType::None ||
        fundamental_type_width(tokens.files.behavior, t) > 64)
        return Constness::Unknown;
    const ImplementationDefinedBehavior &behavior = tokens.files.behavior;
    common::UInt128 l = integer_wrap(behavior, t, x[0].integer);
    common::UInt128 r = integer_wrap(behavior, t, x[1].integer);
    common::UInt128 in = integer_wrap(behavior, t, x[2].integer);
    common::UInt128 first = 0, result = 0;
    bool carried = false;
    if (b.which == 1) {
        first = integer_wrap(behavior, t, l + r);
        result = integer_wrap(behavior, t, first + in);
        carried = first < l || result < first;
    } else {
        first = integer_wrap(behavior, t, l - r);
        result = integer_wrap(behavior, t, first - in);
        carried = l < r || first < in;
    }
    uint32_t place = x[3].first;
    if (place_read_only(state, place))
        return Constness::NotConstant;
    place_value(state, place) = value_of(t, static_cast<uint64_t>(carried));
    v = value_of(t, static_cast<uint64_t>(result));
    return Constness::Constant;
}

Constness SemanticAnalysis::evaluate_builtin_fold(ConstantEvaluation &state,
                                                  const GnuBuiltin &b,
                                                  const SemanticNode &call,
                                                  ConstantValue &v)
{
    switch (b.fold) {
    case BuiltinFold::Integer:
        return evaluate_integer_builtin(state, b, call, v);
    case BuiltinFold::Floating:
        return evaluate_floating_classification(state, b, call, v);
    case BuiltinFold::String:
        return evaluate_string_builtin(state, b, call, v);
    case BuiltinFold::Overflow:
        return evaluate_overflow_builtin(state, b, call, v);
    case BuiltinFold::Carry:
        return evaluate_carry_builtin(state, b, call, v);
    case BuiltinFold::ObjectSize:
        return evaluate_object_size_builtin(state, call,
                                            strstr(b.name, "dynamic"), v);
    case BuiltinFold::ClassifyType:
        return evaluate_classify_type_builtin(call, v);
    default:
        break;
    }
    return Constness::Unknown;
}

} // namespace cplusplus
