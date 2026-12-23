/*
 * builtin.cpp: [impl.clang] the builtins clang evaluates in constant
 * expressions (evaluator.h).
 */
#include "common/int128.h"
#include <array>
#include <bit>
#include "frontend/builtin-fold.h"
#include "evaluator.h"

namespace cplusplus::sema2
{

/* the type of the objects a pointer argument was to, before it was
   converted to the builtin's parameter ("pointer to cv void") */
static Type pointed_type(Expression argument)
{
    while (argument.kind() == ExpressionKind::Conversion &&
           (argument.conversion() == ConversionKind::PointerToVoid ||
            argument.conversion() == ConversionKind::Qualification))
        argument = argument.operand();
    return argument.type().as_pointer()->pointee();
}

/* [impl.clang]: memcmp, strcmp and memchr of integers: byte by byte */
Evaluated Evaluator::byte(Expression at, ConstantAddress from, uint64_t i,
                          Type type)
{
    auto layout = context.layout(type);
    if (!type.is_integral() || !layout)
        return unsupported(at, "this builtin on objects of this type");
    uint64_t size = layout->size;
    if (from.is_past_end())
        return stated(at, "read of dereferenced one-past-the-end pointer is "
                          "not allowed in a constant expression");
    if (i > UINT32_MAX - from.offset())
        return unsupported(at, "this builtin on so large an object");
    Evaluated element = load_scalar(
        at, from.moved(static_cast<uint32_t>(i - i % size)), type, none_value);
    if (!element)
        return element;
    return value(element.value >> (i % size * 8) & 0xff);
}

/* [impl.clang]: `strings` end at a NUL, `bounded` comparisons at their
   count too */
Evaluated Evaluator::compared_bytes(Expression call, bool strings, bool bounded)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression a = *next;
    Expression b = *++next;
    Evaluated left = prvalue(a);
    if (!left)
        return left;
    Evaluated right = prvalue(b);
    if (!right)
        return right;
    uint64_t count = UINT64_MAX;
    if (bounded) {
        Evaluated given = prvalue(*++next);
        if (!given)
            return given;
        count = given.value;
    }
    Type left_type = pointed_type(a);
    Type right_type = pointed_type(b);
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        Evaluated x = byte(call, left.address(), i, left_type);
        if (!x)
            return x;
        Evaluated y = byte(call, right.address(), i, right_type);
        if (!y)
            return y;
        if (x.value < y.value)
            return value(UINT64_MAX);
        if (x.value > y.value)
            return value(1);
        if (strings && !x.value)
            break;
    }
    return value(0);
}

/* element `i` of the array of `type` the pointer `from` is into */
Evaluated Evaluator::element_at(Expression at, ConstantAddress from, uint64_t i,
                                Type type)
{
    auto layout = context.layout(type);
    if (!type.is_integral() || !layout || !layout->size)
        return unsupported(at, "this builtin on objects of this type");
    if (from.is_past_end())
        return stated(at, "read of dereferenced one-past-the-end pointer is "
                          "not allowed in a constant expression");
    if (i > (UINT32_MAX - from.offset()) / layout->size)
        return unsupported(at, "this builtin on so large an object");
    return load_scalar(at, from.moved(static_cast<uint32_t>(i * layout->size)),
                       type, none_value);
}

/* [impl.clang]: wcscmp, wcsncmp, wmemcmp: the elements compare as their own
   type, wchar_t */
Evaluated Evaluator::compared_wide(Expression call, bool strings, bool bounded)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression a = *next;
    Expression b = *++next;
    Evaluated left = prvalue(a);
    if (!left)
        return left;
    Evaluated right = prvalue(b);
    if (!right)
        return right;
    uint64_t count = UINT64_MAX;
    if (bounded) {
        Evaluated given = prvalue(*++next);
        if (!given)
            return given;
        count = given.value;
    }
    Type type = pointed_type(a);
    bool is_signed = context.is_signed(type.representation());
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        Evaluated x = element_at(call, left.address(), i, type);
        if (!x)
            return x;
        Evaluated y = element_at(call, right.address(), i, pointed_type(b));
        if (!y)
            return y;
        if (x.value != y.value) {
            bool less = x.value < y.value;
            if (is_signed)
                less = static_cast<int64_t>(x.value) <
                       static_cast<int64_t>(y.value);
            if (less)
                return value(UINT64_MAX);
            return value(1);
        }
        if (strings && !x.value)
            break;
    }
    return value(0);
}

/* [impl.clang]: strchr, wcschr (through the terminating NUL) and wmemchr
   (`bounded`, its count): where the element is, or null */
Evaluated Evaluator::found_element(Expression call, bool bounded)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression string = *next;
    Evaluated from = prvalue(string);
    if (!from)
        return from;
    Evaluated character = prvalue(*++next);
    if (!character)
        return character;
    uint64_t count = UINT64_MAX;
    if (bounded) {
        Evaluated given = prvalue(*++next);
        if (!given)
            return given;
        count = given.value;
    }
    Type type = pointed_type(string);
    auto layout = context.layout(type);
    if (!type.is_integral() || !layout)
        return unsupported(call, "this builtin on objects of this type");
    /* (the character is converted to the element's type) */
    uint64_t wanted =
        context.integral_value(character.value, type.representation());
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        Evaluated found = element_at(call, from.address(), i, type);
        if (!found)
            return found;
        if (found.value == wanted)
            return value(
                from.address().moved(static_cast<uint32_t>(i * layout->size)));
        if (!bounded && !found.value)
            break;
    }
    return value(0);
}

/* [impl.clang]: the string length of a wide string */
Evaluated Evaluator::wide_length(Expression call)
{
    Expression string = *call.arguments().begin();
    Evaluated from = prvalue(string);
    if (!from)
        return from;
    Type type = pointed_type(string);
    for (uint64_t i = 0;; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        Evaluated found = element_at(call, from.address(), i, type);
        if (!found)
            return found;
        if (!found.value)
            return value(i);
    }
}

/* [impl.clang]: fmin, fmax and the *_num forms, as llvm's minnum, maxnum,
   minimumnum and maximumnum: the *_num ones ignore a signaling NaN as any
   other, the others give it quieted; -0 is below +0 */
Evaluated Evaluator::extremum(Expression call, bool maximum, bool numbers)
{
    FundamentalType which = call.type().representation();
    std::array<common::UInt128, 2> x = {};
    uint32_t i = 0;
    for (Expression argument : call.arguments()) {
        Evaluated operand = prvalue(argument);
        if (!operand)
            return operand;
        x[i++ & 1] = context.binary128_of(held(operand, argument.type()),
                                          argument.type().representation());
    }
    const common::UInt128 sign = common::UInt128{1} << 127;
    const common::UInt128 quiet = common::UInt128{1} << 111;
    bool a_nan = common::softfloat_is_nan(x[0]);
    bool b_nan = common::softfloat_is_nan(x[1]);
    common::UInt128 made = x[0];
    if (!numbers && a_nan && !(x[0] & quiet))
        made = x[0] | quiet;
    else if (b_nan && (a_nan || (!numbers && !(x[1] & quiet))))
        made = x[1] | quiet;
    else if (a_nan)
        made = x[1];
    else if (b_nan)
        made = x[0];
    else if (!common::softfloat_is_nonzero(x[0]) &&
             !common::softfloat_is_nonzero(x[1])) {
        if (((x[0] & sign) != 0) == maximum)
            made = x[1];
    } else {
        auto less = common::Comparison::Less;
        if (maximum && common::float_compare(less, x[0], x[1]))
            made = x[1];
        if (!maximum && common::float_compare(less, x[1], x[0]))
            made = x[1];
    }
    return valued(context.floating_value(made, which));
}

/* [impl.clang]: __builtin_nanf128, a NaN of the string-literal's payload */
Evaluated Evaluator::nan_of(Expression call)
{
    Expression text = *call.arguments().begin();
    while (text.kind() == ExpressionKind::Conversion)
        text = text.operand();
    Optional<uint64_t> payload;
    if (text.kind() == ExpressionKind::StringLiteral)
        payload = context.nan_payload(text.string_units());
    if (!payload)
        return violated(Violation::None, call);
    common::UInt128 bits =
        common::UInt128{0x7fff} << 112 | common::UInt128{1} << 111 | *payload;
    return valued(context.floating_value(bits, call.type().representation()));
}

/* the operations of the __float128 spellings, which builtin-fold.h's rows
   do not have */
struct Float128Builtin {
    const char *library;
    uint8_t op;
};
static constexpr std::array float128_builtins = {
    Float128Builtin{.library = "fabsf128", .op = VfoldFabs},
    Float128Builtin{.library = "copysignf128", .op = VfoldCopysign},
    Float128Builtin{.library = "nanf128", .op = VfoldNan},
    Float128Builtin{.library = "fminf128", .op = VfoldFmin},
    Float128Builtin{.library = "fmaxf128", .op = VfoldFmax},
    Float128Builtin{.library = "fminimum_numf128", .op = VfoldFminimumNum},
    Float128Builtin{.library = "fmaximum_numf128", .op = VfoldFmaximumNum},
};

/* [impl.clang]: a call of a C library function's builtin, by the operation
   frontend/builtin-fold.h says it is; none: it is not evaluated here */
Optional<Evaluated> Evaluator::library_builtin(Expression call)
{
    const BuiltinDescriptor &builtin = *call.called().builtin_descriptor();
    const VfoldRow *row =
        vfold_find(builtin.spelling, strlen(builtin.spelling));
    uint8_t op = VfoldNone;
    if (row && (row->languages & VFOLD_CXX))
        op = row->op;
    for (const Float128Builtin &wider : float128_builtins)
        if (strcmp(builtin.library, wider.library) == 0)
            op = wider.op;
    bool copies = strcmp(builtin.library, "wmemcpy") == 0;
    bool moves = strcmp(builtin.library, "wmemmove") == 0;
    bool reads = copies || moves || op == VfoldStrchr || op == VfoldWcschr ||
                 op == VfoldMemchr || op == VfoldWmemchr || op == VfoldMemcmp ||
                 op == VfoldWmemcmp || op == VfoldWcscmp ||
                 op == VfoldWcsncmp || op == VfoldWcslen;
    /* (lowering's fold calls nothing) */
    if (reads && folding())
        return violated(Violation::None, call);
    if (copies || moves)
        return copied_bytes(call, moves, true);
    switch (op) {
    case VfoldFmin:
    case VfoldFmax:
        return extremum(call, op == VfoldFmax, false);
    case VfoldFminimumNum:
    case VfoldFmaximumNum:
        return extremum(call, op == VfoldFmaximumNum, true);
    case VfoldFabs:
        return signed_magnitude(call, BuiltinId::Fabs);
    case VfoldCopysign:
        return signed_magnitude(call, BuiltinId::CopySign);
    case VfoldNan:
        return nan_of(call);
    case VfoldMemcmp:
        return compared_bytes(call, false, true);
    case VfoldMemchr:
        return searched_bytes(call, false);
    case VfoldStrchr:
    case VfoldWcschr:
        return found_element(call, false);
    case VfoldWmemchr:
        return found_element(call, true);
    case VfoldWmemcmp:
        return compared_wide(call, false, true);
    case VfoldWcscmp:
        return compared_wide(call, true, false);
    case VfoldWcsncmp:
        return compared_wide(call, true, true);
    case VfoldWcslen:
        return wide_length(call);
    default:
        break;
    }
    /* (a spelling with __builtin_ that is not constexpr) */
    if (builtin.folded || builtin.constexpr_)
        return unsupported(call, "the constant evaluation of this builtin");
    return none_value;
}

/* [impl.clang]: the length of a string; memchr: where a character is, or null
   */
Evaluated Evaluator::searched_bytes(Expression call, bool length)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression string = *next;
    Evaluated from = prvalue(string);
    if (!from)
        return from;
    uint64_t wanted = 0;
    uint64_t count = UINT64_MAX;
    if (!length) {
        Evaluated character = prvalue(*++next);
        if (!character)
            return character;
        Evaluated given = prvalue(*++next);
        if (!given)
            return given;
        wanted = character.value & 0xff;
        count = given.value;
    }
    Type type = pointed_type(string);
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        Evaluated found = byte(call, from.address(), i, type);
        if (!found)
            return found;
        if (found.value != wanted)
            continue;
        if (length)
            return value(i);
        return value(from.address().moved(static_cast<uint32_t>(i)));
    }
    return value(0);
}

/* memcpy and memmove: "of trivially copyable" objects of one type, a whole
   number of them ([basic.types]/3); `counted`: wmemcpy's and wmemmove's count
   is of elements */
Evaluated Evaluator::copied_bytes(Expression call, bool overlapping,
                                  bool counted)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression destination = *next;
    Expression source = *++next;
    Evaluated to = prvalue(destination);
    if (!to)
        return to;
    Evaluated from = prvalue(source);
    if (!from)
        return from;
    Evaluated bytes = prvalue(*++next);
    if (!bytes)
        return bytes;
    if (counted) {
        auto each = context.layout(pointed_type(destination));
        if (!each || !each->size || bytes.value > object_size_limit)
            return unsupported(call, "a copy of these objects");
        bytes.value *= each->size;
    }
    if (!bytes.value)
        return to;
    if (to.address().is_null() || from.address().is_null())
        return stated(call, "a null pointer passed to memcpy is not allowed "
                            "in a constant expression");
    Type type = pointed_type(destination);
    auto layout = context.layout(type);
    if (!same_object_type(type, pointed_type(source)) || !layout ||
        !layout->size || bytes.value % layout->size)
        return unsupported(call, "a copy of these objects");
    if (auto c = type.as_class();
        c && c->is_nontrivial_for_calls().value_or(true))
        return stated(call, "cannot constant evaluate memcpy between objects "
                            "of a type that is not trivially copyable");
    uint64_t count = bytes.value / layout->size;
    for (ConstantAddress side : {to.address(), from.address()}) {
        FoundSubobject array;
        if (!array_of(side, type, array) || !array.count)
            return unsupported(call, "a copy of these objects");
        uint64_t index = (side.offset() - array.first) / layout->size;
        if (count > *array.count - index)
            return stated(call, "memcpy reads or writes past the end of an "
                                "object in a constant expression");
    }
    bool backward = false;
    if (to.address().same_object(from.address())) {
        uint32_t t = to.address().offset();
        uint32_t f = from.address().offset();
        backward = t > f;
        uint32_t apart = std::max(t, f) - std::min(t, f);
        if (!overlapping && apart < bytes.value)
            return stated(call, "memcpy between overlapping memory regions "
                                "is not allowed in a constant expression");
    }
    if (!modifiable(call, to.address()))
        return {};
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        uint64_t element = i;
        if (backward)
            element = count - 1 - i;
        auto by = static_cast<uint32_t>(element * layout->size);
        ConstantAddress there = to.address().moved(by);
        ConstantAddress here = from.address().moved(by);
        if (type.as_class()) {
            if (!copy(there, here, type, call))
                return {};
            continue;
        }
        Evaluated scalar = load_scalar(call, here, type, none_value);
        if (!scalar || !store(call, there, type, scalar.constant()))
            return {};
    }
    return to;
}

/* a number as sign and magnitude; carried: its magnitude has more than 128
   bits, of which the low ones are kept */
struct Exact {
    bool negative = false;
    bool carried = false;
    common::UInt128 magnitude = 0;
};

static Exact signed_operand(const Context &context, ConstantValue v, Type type)
{
    FundamentalType which = type.representation();
    auto bits = static_cast<common::UInt128>(context.integer_of(v, which));
    if (context.is_signed(which) && bits >> 127)
        return {.negative = true, .magnitude = 0 - bits};
    return {.magnitude = bits};
}

static Exact combined(BuiltinId id, Exact x, Exact y)
{
    Exact made;
    if (id == BuiltinId::MulOverflow) {
        made.negative = x.negative != y.negative;
        made.carried =
            x.magnitude && y.magnitude > ~common::UInt128{0} / x.magnitude;
        made.magnitude = x.magnitude * y.magnitude;
    } else {
        bool other = y.negative != (id == BuiltinId::SubOverflow);
        if (x.negative == other) {
            made.negative = other;
            made.magnitude = x.magnitude + y.magnitude;
            made.carried = made.magnitude < x.magnitude;
        } else if (x.magnitude >= y.magnitude) {
            made.negative = x.negative;
            made.magnitude = x.magnitude - y.magnitude;
        } else {
            made.negative = other;
            made.magnitude = y.magnitude - x.magnitude;
        }
    }
    if (!made.carried && !made.magnitude)
        made.negative = false;
    return made;
}

/* [impl.clang]: whether the sum, difference or product, of infinite precision,
   is none of the result's type, which gets it wrapped */
Evaluated Evaluator::overflowing(Expression call, BuiltinId id)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression a = *next;
    Expression b = *++next;
    Expression result = *++next;
    Evaluated left = prvalue(a);
    if (!left)
        return left;
    Exact x = signed_operand(context, left.constant(), a.type());
    Evaluated right = prvalue(b);
    if (!right)
        return right;
    Exact y = signed_operand(context, right.constant(), b.type());
    Evaluated to = prvalue(result);
    if (!to)
        return to;
    Exact exact = combined(id, x, y);
    Type type = result.type().as_pointer()->pointee();
    bool negative = exact.negative;
    common::UInt128 product = exact.magnitude;
    FundamentalType which = type.representation();
    unsigned width = context.width(which);
    common::UInt128 limit = 0;
    if (context.is_signed(which)) {
        limit = (static_cast<common::UInt128>(1) << (width - 1)) - 1;
        if (negative)
            limit++;
    } else if (!negative) {
        limit = ~common::UInt128{0} >> (128 - width);
    }
    bool overflows = exact.carried || product > limit;
    common::UInt128 stored = product;
    if (negative)
        stored = 0 - stored;
    if (!modifiable(call, to.address()))
        return {};
    auto wrapped = ConstantValue::of_bits(stored);
    if (!type.is_int128())
        wrapped = ConstantValue::of(context.integral_value(wrapped.low, which));
    if (!store(call, to.address(), type, wrapped))
        return {};
    return value(static_cast<uint64_t>(overflows));
}

/* [impl.clang]: __builtin_addc and __builtin_subc: of one unsigned type, the
   carry through the last operand */
Evaluated Evaluator::carried(Expression call, bool subtract)
{
    std::array<uint64_t, 4> operands = {};
    uint32_t count = 0;
    for (Expression argument : call.arguments()) {
        Evaluated operand = prvalue(argument);
        if (!operand)
            return operand;
        operands[count++] = operand.value;
    }
    Type type = call.type();
    unsigned width = context.width(type.representation());
    common::UInt128 whole = operands[0];
    if (subtract)
        whole = whole - operands[1] - operands[2];
    else
        whole = whole + operands[1] + operands[2];
    auto carry = static_cast<uint64_t>(whole >> width) & 1;
    auto to = ConstantAddress::from_value(operands[3]);
    if (!modifiable(call, to) ||
        !store(call, to, type, ConstantValue::of(carry)))
        return {};
    return value(context.integral_value(static_cast<uint64_t>(whole),
                                        type.representation()));
}

/* [impl.clang]: fabs and copysign: the first operand's magnitude, the second's
   sign or none */
Evaluated Evaluator::signed_magnitude(Expression call, BuiltinId id)
{
    FundamentalType which = call.type().representation();
    common::UInt128 sign_bit = common::UInt128{1} << 127;
    common::UInt128 made = 0;
    common::UInt128 sign = 0;
    uint32_t i = 0;
    for (Expression argument : call.arguments()) {
        Evaluated operand = prvalue(argument);
        if (!operand)
            return operand;
        common::UInt128 bits =
            context.binary128_of(held(operand, argument.type()), which);
        if (i++ == 0)
            made = bits;
        else
            sign = bits & sign_bit;
    }
    made &= ~sign_bit;
    if (id == BuiltinId::CopySign)
        made |= sign;
    return valued(context.floating_value(made, which));
}

/* [impl.clang]: a builtin of numbers alone: its operands' values, then its own
   */
Evaluated Evaluator::arithmetic(Expression call, BuiltinId id)
{
    std::array<common::UInt128, 6> operands = {};
    /* (the floating operands, in binary128's form) */
    std::array<common::UInt128, 6> floats = {};
    uint32_t count = 0;
    for (Expression argument : call.arguments()) {
        /* (the value of an address is not known) */
        if ((is_wide(argument.type()) && !argument.type().is_int128() &&
             !argument.type().is_floating_point()) ||
            argument.type().as_pointer() || count == operands.size())
            return unsupported(call, "the constant evaluation of this "
                                     "builtin");
        Evaluated operand = prvalue(argument);
        if (!operand)
            return operand;
        Type type = argument.type();
        if (type.is_floating_point())
            floats[count] = context.binary128_of(held(operand, type),
                                                 type.representation());
        common::UInt128 number = operand.value;
        if (type.is_int128())
            number = operand.constant().bits();
        else if (!type.is_floating_point() &&
                 context.is_signed(type.representation()))
            number = static_cast<common::UInt128>(
                common::Int128{static_cast<int64_t>(operand.value)});
        operands[count++] = number;
    }
    /* (the infinity of a long double) */
    if (!count)
        return unsupported(call, "the value of this builtin");
    auto made = arithmetic_builtin(
        call, id, CheckedSpan<const common::UInt128>(operands.data(), count),
        CheckedSpan<const common::UInt128>(floats.data(), count));
    if (!made)
        return violated(Violation::None, call);
    return valued(ConstantValue::of_bits(*made));
}

/* [expr.const], [impl.clang] */
Evaluated Evaluator::builtin_call(Expression call, BuiltinId builtin)
{
    switch (builtin) {
    /* (these have side effects or operands no constant expression has) */
    case BuiltinId::Alloca:
    case BuiltinId::CoroutineResume:
    case BuiltinId::CoroutineDestroy:
    case BuiltinId::CoroutineDone:
    case BuiltinId::CoroutinePromise:
    case BuiltinId::CoroutineNoop:
    case BuiltinId::CoroutineId:
    case BuiltinId::CoroutineAlloc:
    case BuiltinId::MemSet:
        return violated(Violation::NonConstexprCall, call, call.called());
    /* __builtin_expect's value is its first argument, both evaluated */
    case BuiltinId::Expect: {
        Expression::Arguments arguments = call.arguments();
        auto next = arguments.begin();
        Evaluated first = prvalue(*next);
        if (!first)
            return first;
        if (Evaluated second = prvalue(*++next); !second)
            return second;
        return first;
    }
    case BuiltinId::Abs:
    case BuiltinId::LAbs:
    case BuiltinId::LLAbs: {
        Evaluated operand = prvalue(*call.arguments().begin());
        if (!operand)
            return operand;
        if (!(operand.value >> 63))
            return operand;
        return operated(call,
                        context.unary_value(UnaryOperator::Minus,
                                            held(operand, call.type()),
                                            call.type().representation()),
                        {});
    }
    case BuiltinId::Fabs:
    case BuiltinId::Fabsf:
    case BuiltinId::Fabsl:
    case BuiltinId::CopySign:
        return signed_magnitude(call, builtin);
    case BuiltinId::ObjectSize:
        return object_size(call);
    case BuiltinId::AlwaysLockFree:
    case BuiltinId::IsLockFree:
        return lock_free_query(call, builtin);
    /* (its operand is not evaluated) */
    case BuiltinId::Assume:
        return value(0);
    case BuiltinId::MemCmp:
    case BuiltinId::StrCmp:
    case BuiltinId::StrNCmp:
        if (folding())
            break;
        return compared_bytes(call, builtin != BuiltinId::MemCmp,
                              builtin != BuiltinId::StrCmp);
    case BuiltinId::StrLen:
        return searched_bytes(call, true);
    case BuiltinId::MemChr:
        if (folding())
            break;
        return searched_bytes(call, false);
    case BuiltinId::MemCpy:
    case BuiltinId::MemMove:
        if (folding())
            break;
        return copied_bytes(call, builtin == BuiltinId::MemMove, false);
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned:
        if ((*call.arguments().begin()).type().as_pointer())
            return aligned_pointer(call, builtin);
        return arithmetic(call, builtin);
    case BuiltinId::AssumeAligned:
        return assumed_aligned(call);
    case BuiltinId::AddOverflow:
    case BuiltinId::SubOverflow:
    case BuiltinId::MulOverflow:
        if (folding())
            break;
        return overflowing(call, builtin);
    case BuiltinId::AddCarry:
    case BuiltinId::SubCarry:
        if (folding())
            break;
        return carried(call, builtin == BuiltinId::SubCarry);
    /* [ptr.launder]: "A pointer of type T* that points to an object of
       type T" */
    case BuiltinId::Launder:
        return prvalue(*call.arguments().begin());
    case BuiltinId::Library:
        if (Optional<Evaluated> made = library_builtin(call))
            return *made;
        return violated(Violation::NonConstexprCall, call, call.called());
    /* (expressions of their own, builtin-call.cpp) */
    case BuiltinId::None:
    case BuiltinId::AddressOf:
    case BuiltinId::ConstantP:
    case BuiltinId::IsConstantEvaluated:
        break;
    default:
        /* (clang evaluates abs, though it is not marked, and those of the
           shared table that no case above does) */
        if (!call.called().builtin_descriptor()->constexpr_) {
            if (call.called().builtin_descriptor()->folded)
                return unsupported(call, "the constant evaluation of this "
                                         "builtin");
            return violated(Violation::NonConstexprCall, call, call.called());
        }
        /* (a static object is as well initialized when the program starts) */
        if (builtin == BuiltinId::X86 &&
            purpose == EvaluationPurpose::StaticObject)
            return violated(Violation::None, call);
        if (call.called().builtin_descriptor()->unevaluated ||
            builtin == BuiltinId::X86)
            return unsupported(call, "the constant evaluation of this "
                                     "builtin");
        return arithmetic(call, builtin);
    }
    return violated(Violation::None, call);
}

/* [impl.clang]: an object of 1, 2, 4 or 8 bytes aligned to its size is
   lock-free; __atomic_ takes its pointer too, null for a typically aligned
   one.  What is not always lock-free is libatomic's to say at run time */
Evaluated Evaluator::lock_free_query(Expression call, BuiltinId id)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Evaluated size = prvalue(*next);
    if (!size)
        return size;
    bool free = std::has_single_bit(size.value) && size.value <= 8;
    if (++next != arguments.end() && free) {
        Expression pointer = *next;
        while (pointer.kind() == ExpressionKind::Conversion &&
               !pointer.is_null_pointer_constant())
            pointer = pointer.operand();
        if (!pointer.is_null_pointer_constant()) {
            auto to = pointer.type().loaded_type().as_pointer();
            free = false;
            if (to) {
                auto layout = context.layout(to->pointee());
                free = layout && layout->alignment >= size.value;
            }
        }
    }
    if (free || id == BuiltinId::AlwaysLockFree)
        return value(static_cast<uint64_t>(free));
    return violated(Violation::NonConstexprCall, call, call.called());
}

} // namespace cplusplus::sema2
