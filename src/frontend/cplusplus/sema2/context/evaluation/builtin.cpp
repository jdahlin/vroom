/*
 * builtin.cpp: [impl.clang] the builtins clang evaluates in constant
 * expressions (evaluator.h).
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "frontend/builtin-fold.h"

module cplusplus;

import :internal;
import :context;

extern "C++" {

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

/* the elements of `type` from `first` on, read one by one: `left` of them, to
   the end of their array ([expr.add]/4) */
struct Evaluator::ReadArray {
    ConstantAddress first;
    Type type;
    /* as unsigned char */
    bool bytes = false;
    uint64_t left = UINT64_MAX;
};

Evaluator::ReadArray Evaluator::read_array(ConstantAddress from, Type type,
                                           bool bytes)
{
    ReadArray array{.first = from, .type = type, .bytes = bytes};
    FoundSubobject found;
    if (array_of(from, type, found) && found.count)
        array.left = *found.count -
                     (from.offset() - found.first) / context.layout(type)->size;
    return array;
}

Evaluated Evaluator::element_at(Expression at, const ReadArray &array,
                                uint64_t i)
{
    ConstantAddress from = array.first;
    auto layout = context.layout(array.type);
    if (!array.type.is_integral() || !layout || !layout->size)
        return unsupported(at, "this builtin on objects of this type");
    if (from.is_past_end() || i >= array.left)
        return stated(at, "read of dereferenced one-past-the-end pointer is "
                          "not allowed in a constant expression");
    uint64_t step = layout->size;
    if (i > (UINT32_MAX - from.offset()) / step)
        return unsupported(at, "this builtin on so large an object");
    Evaluated element =
        load_scalar(at, from.moved(static_cast<uint32_t>(i * step)), array.type,
                    none_value);
    if (!element || !array.bytes)
        return element;
    return value(element.value & 0xff);
}

/* [impl.clang]: `strings` end at a NUL, `bounded` comparisons at their
   count too; elements compare as their own type (wchar_t), bytes unsigned */
Evaluated Evaluator::compared_elements(Expression call, bool strings,
                                       bool bounded, bool bytes)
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
    if (!count)
        return value(0);
    if (left.address().is_null() || right.address().is_null())
        return null_read(call);
    Type type = pointed_type(a);
    Type other = pointed_type(b);
    if (bytes && !type.is_void() && !other.is_void() &&
        !(type.is_byte_character() && other.is_byte_character())) {
        (void)violated(Violation::ComparedTypes, call);
        failure.type = type;
        failure.other = other;
        return {};
    }
    ReadArray first = read_array(left.address(), type, bytes);
    ReadArray second = read_array(right.address(), other, bytes);
    bool is_signed = !bytes && context.is_signed(type.representation());
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        Evaluated x = element_at(call, first, i);
        if (!x)
            return x;
        Evaluated y = element_at(call, second, i);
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

/* [impl.clang]: where the first element is that is the second argument, or
   null */
Evaluated Evaluator::searched(Expression call, Search search)
{
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    Expression string = *next;
    Evaluated from = prvalue(string);
    if (!from)
        return from;
    Type type = pointed_type(string);
    /* (strlen's is where its argument is) */
    Expression at = call;
    if (search == Search::Length)
        at = string;
    bool bytes = search == Search::Bytes;
    uint64_t wanted = 0;
    bool absent = false;
    uint64_t count = UINT64_MAX;
    if (search != Search::Length) {
        Evaluated character = prvalue(*++next);
        if (!character)
            return character;
        /* (the character is converted to the element's type; strchr finds
           no number that is not one's value) */
        wanted = character.value & 0xff;
        if (!bytes)
            wanted =
                context.integral_value(character.value, type.representation());
        absent = search == Search::String && wanted != character.value;
    }
    if (bytes || search == Search::Elements) {
        Evaluated given = prvalue(*++next);
        if (!given)
            return given;
        count = given.value;
    }
    if (!count)
        return value(0);
    if (from.address().is_null())
        return null_read(at);
    if (auto c = type.as_class(); c && !c->is_defined()) {
        (void)violated(Violation::IncompleteType, at);
        failure.type = type;
        return {};
    }
    if (bytes && !type.is_void() && !type.is_byte_character()) {
        (void)violated(Violation::SearchedType, call);
        failure.type = type;
        return {};
    }
    if (absent)
        return value(0);
    ReadArray array = read_array(from.address(), type, bytes);
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        Evaluated found = element_at(at, array, i);
        if (!found)
            return found;
        if (found.value == wanted) {
            if (search == Search::Length)
                return value(i);
            if (!bytes)
                i *= context.layout(type)->size;
            return value(from.address().moved(static_cast<uint32_t>(i)));
        }
        if (search == Search::String && !found.value)
            break;
    }
    return value(0);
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
    auto payload = context.nan_payload(*call.arguments().begin());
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
        return compared_elements(call, false, true, true);
    case VfoldMemchr:
        return searched(call, Search::Bytes);
    case VfoldStrchr:
    case VfoldWcschr:
        return searched(call, Search::String);
    case VfoldWmemchr:
        return searched(call, Search::Elements);
    case VfoldWmemcmp:
        return compared_elements(call, false, true, false);
    case VfoldWcscmp:
        return compared_elements(call, true, false, false);
    case VfoldWcsncmp:
        return compared_elements(call, true, true, false);
    case VfoldWcslen:
        return searched(call, Search::Length);
    default:
        break;
    }
    /* (a spelling with __builtin_ that is not constexpr) */
    if (builtin.folded || builtin.constexpr_)
        return unsupported(call, "the constant evaluation of this builtin");
    return none_value;
}

Evaluated Evaluator::not_copied(Violation violation, Expression call, Type type)
{
    (void)violated(violation, call);
    failure.type = type;
    return {};
}

void Evaluator::note_void_pointer(ConstantAddress at, Type type)
{
    if (at.is_null() || type.is_void())
        return;
    Optional<uint32_t> last;
    if (auto kept = kept_in(last_void_pointed, at.value()))
        last = *kept;
    Optional<uint32_t> known = last;
    while (known) {
        if (same_object_type(void_pointed[*known].type, type))
            return;
        known = void_pointed[*known].before;
    }
    last_void_pointed[at.value()] = void_pointed.size();
    void_pointed.append({.type = type, .before = last});
}

bool Evaluator::may_be_to(ConstantAddress at, Type type) const
{
    auto last = kept_in(last_void_pointed, at.value());
    if (!last)
        return true;
    Optional<uint32_t> known = *last;
    while (known) {
        if (same_object_type(void_pointed[*known].type, type))
            return true;
        known = void_pointed[*known].before;
    }
    return false;
}

/* `bytes` from `at` on are objects of `type`, all of one array */
bool Evaluator::copies_whole(ConstantAddress at, Type type, uint64_t bytes)
{
    auto layout = context.layout(type);
    FoundSubobject array;
    if (!layout || !layout->size || bytes % layout->size ||
        !array_of(at, type, array))
        return false;
    uint64_t index = (at.offset() - array.first) / layout->size;
    return array.count && bytes / layout->size <= *array.count - index;
}

/* [impl.clang]: the types of the objects memcpy's pointers designate, those
   `pointed` where that is not void.  A pointer to void designates one of the
   objects that begin there: the outermost whose type both sides have and of
   which `bytes` are a whole number, else (the copy is refused) the
   outermost; void of an address of no object */
Evaluator::CopiedTypes Evaluator::copied_types(ConstantAddress to,
                                               ConstantAddress from,
                                               CopiedTypes pointed,
                                               Optional<uint64_t> bytes)
{
    struct Side {
        ConstantAddress at;
        Type given;
        OwnedArray<Type> types;
    };
    std::array<Side, 2> sides{
        Side{.at = to, .given = pointed.to, .types = {}},
        Side{.at = from, .given = pointed.from, .types = {}}};
    for (Side &side : sides) {
        if (!side.given.is_void()) {
            side.types.append(side.given);
            continue;
        }
        OwnedArray<Type> there;
        if (auto root = root_type(side.at))
            objects_at(context, *root, side.at.offset(), side.at.is_past_end(),
                       there);
        for (Type type : there)
            if (may_be_to(side.at, type))
                side.types.append(type);
    }
    if (bytes)
        for (Type type : sides[0].types)
            for (Type other : sides[1].types)
                if (context.unqualified(type) == context.unqualified(other) &&
                    copies_whole(to, type, *bytes) &&
                    copies_whole(from, other, *bytes))
                    return {.to = type, .from = other};
    CopiedTypes outermost = pointed;
    if (!sides[0].types.empty())
        outermost.to = sides[0].types[0];
    if (!sides[1].types.empty())
        outermost.from = sides[1].types[0];
    return outermost;
}

/* [impl.clang]: memcpy and memmove: a whole number of "trivially copyable"
   objects ([basic.types]/3) of one type; `counted`: wmemcpy's and
   wmemmove's count is of elements */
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
    Evaluated given = prvalue(*++next);
    if (!given)
        return given;
    uint64_t count = given.value;
    if (!count)
        return to;
    for (ConstantAddress side : {from.address(), to.address()})
        if (side.is_null() || side.base() == Base::Null) {
            (void)violated(Violation::CopyOfNoObject, call);
            failure.value = ConstantValue::of(number_of(side).value_or(0));
            failure.low =
                static_cast<uint64_t>(from.address().base() != Base::Null);
            return {};
        }
    CopiedTypes copied{.to = pointed_type(destination),
                       .from = pointed_type(source)};
    if (copied.to.is_void() || copied.from.is_void()) {
        Optional<uint64_t> bytes = count;
        if (counted)
            bytes = none_value;
        copied = copied_types(to.address(), from.address(), copied, bytes);
    }
    Type type = copied.to;
    Type read = copied.from;
    if (type.is_void() || read.is_void())
        return violated(Violation::None, call);
    if (!(context.unqualified(type) == context.unqualified(read))) {
        (void)not_copied(Violation::CopyConversion, call, read);
        failure.other = type;
        return {};
    }
    auto layout = context.layout(type);
    if (!layout)
        return not_copied(Violation::CopyIncomplete, call, type);
    if (auto c = type.element_type().as_class();
        c && context.is_trivially_copyable &&
        !(*context.is_trivially_copyable)(context, *c))
        return not_copied(Violation::CopyNontrivial, call, type);
    if (!layout->size)
        return violated(Violation::None, call);
    if (!counted) {
        if (count % layout->size) {
            (void)not_copied(Violation::CopyRemainder, call, type);
            failure.value = ConstantValue::of(count);
            failure.high = layout->size;
            return {};
        }
        count /= layout->size;
    }
    for (ConstantAddress side : {from.address(), to.address()}) {
        FoundSubobject array;
        /* (the storage of objects of another type, through a cast that is no
           constant expression: known at run time) */
        if (!array_of(side, type, array))
            return violated(Violation::None, call);
        uint64_t index = (side.offset() - array.first) / layout->size;
        if (!array.count || count > *array.count - index) {
            (void)not_copied(Violation::CopyRange, call, type);
            failure.value = ConstantValue::of(count);
            failure.low = static_cast<uint64_t>(side.value() != from.value);
            return {};
        }
    }
    uint64_t bytes = count * layout->size;
    bool backward = false;
    if (to.address().same_object(from.address())) {
        uint32_t t = to.address().offset();
        uint32_t f = from.address().offset();
        backward = t > f;
        uint32_t apart = std::max(t, f) - std::min(t, f);
        if (!overlapping && apart < bytes)
            return violated(Violation::CopyOverlap, call);
    }
    if (!modifiable(call, to.address()))
        return {};
    /* (an array's elements one by one) */
    Type element = type.element_type();
    uint64_t step = context.layout(element)->size;
    count = bytes / step;
    for (uint64_t i = 0; i < count; i++) {
        if (++steps > step_limit)
            return out_of_steps();
        uint64_t moved = i;
        if (backward)
            moved = count - 1 - i;
        auto by = static_cast<uint32_t>(moved * step);
        ConstantAddress there = to.address().moved(by);
        ConstantAddress here = from.address().moved(by);
        /* (a vector or a complex value is more than a scalar holds) */
        if (element.as_class() || element.atomic_value().as_vector() ||
            element.atomic_value().as_complex()) {
            if (!copy(there, here, element, call))
                return {};
            continue;
        }
        Evaluated scalar = load_scalar(call, here, element, none_value);
        if (!scalar || !store(call, there, element, scalar.constant()))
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
    /* ([impl.clang] a bool keeps the lowest bit) */
    if (which == FundamentalType::Bool)
        wrapped = ConstantValue::of(static_cast<uint64_t>(stored & 1));
    else if (has_two_words(which))
        wrapped = ConstantValue::of_bits(
            static_cast<common::UInt128>(common::integer_extend(
                {.bits = width, .is_signed = context.is_signed(which)},
                stored)));
    else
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
    /* (either of the two operations carries) */
    auto carry = static_cast<uint64_t>((whole >> width) != 0);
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
        Type type = argument.type();
        bool two_words =
            !type.is_floating_point() && has_two_words(type.representation());
        if ((is_wide(type) && !two_words && !type.is_floating_point()) ||
            argument.type().as_pointer() || count == operands.size())
            return unsupported(call, "the constant evaluation of this "
                                     "builtin");
        Evaluated operand = prvalue(argument);
        if (!operand)
            return operand;
        if (type.is_floating_point())
            floats[count] = context.binary128_of(held(operand, type),
                                                 type.representation());
        common::UInt128 number = operand.value;
        if (two_words)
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
        /* [impl.clang]: __builtin_unpredictable and
           __builtin_extract_return_addr are none of a constant expression */
        if (arguments.size() == 1)
            return violated(Violation::NonConstexprCall, call, call.called());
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
    /* [impl.clang] __builtin_assume_separate_storage: constexpr by
       __has_constexpr_builtin, never evaluated */
    case BuiltinId::Discard:
        return violated(Violation::None, call);
    /* (its operand is not evaluated) */
    case BuiltinId::Assume:
        return value(0);
    case BuiltinId::MemCmp:
    case BuiltinId::StrCmp:
    case BuiltinId::StrNCmp:
        if (folding())
            break;
        return compared_elements(call, builtin != BuiltinId::MemCmp,
                                 builtin != BuiltinId::StrCmp, true);
    case BuiltinId::StrLen:
        return searched(call, Search::Length);
    case BuiltinId::MemChr:
        if (folding())
            break;
        return searched(call, Search::Bytes);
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
    case BuiltinId::IsWithinLifetime:
        return within_lifetime(call);
    case BuiltinId::Launder:
        return prvalue(*call.arguments().begin());
    /* (arm64's spellings of these are not marked constexpr) */
    case BuiltinId::Bitreverse:
    case BuiltinId::Clrsb:
    case BuiltinId::StdcLeadingZeros:
        return arithmetic(call, builtin);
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
    /* (a byte is aligned wherever it is) */
    if (++next != arguments.end() && free && size.value != 1) {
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

} // extern "C++"
