/*
 * vectors.cpp: vectors.h (ported from vir-build/vectors.cpp and
 * initialize.cpp).
 */
module;

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::is_extended;
using codegen::gen::is_half;
using codegen::gen::is_int128;
using codegen::gen::Scalar;
using codegen::gen::scalar_is_float;
using codegen::gen::scalar_is_signed;
using codegen::gen::scalar_type;
using codegen::gen::Value;
using codegen::gen::wide_passing;
using codegen::gen::WideKind;
using codegen::gen::WideOperand;
using codegen::gen::WideOperands;

bool VectorLowering::refuse(Expression e, const char *what)
{
    lowering.refuse(e.where(), "ext:gnu_vector_size", what);
    return true;
}

Optional<VectorLowering::Vector> VectorLowering::vector(Type type, Value at)
{
    auto shape = type.as_vector();
    auto layout = lowering.context.layout(type);
    if (!shape || !layout)
        return none_value;
    const bool packed = is_bool_vector(*shape);
    const WideKind wide = lowering.wide_kind(shape->element());
    auto lane = lowering.scalar_of(shape->element());
    if (!packed && !lane && wide == WideKind::None)
        return none_value;
    Vector made = codegen::gen::vector_shape(
        shape->lanes(), lane.value_or(Scalar::I32), wide, packed, layout->size,
        layout->alignment);
    made.at = at;
    return made;
}

/* (its value is an object of its own: what is evaluated after it changes
   nothing) */
Optional<VectorLowering::Vector> VectorLowering::operand(Expression e)
{
    Value at = lowering.expression(e, b);
    auto held = vector(e.type(), at);
    if (!held)
        refuse(e, "lowering a vector of these elements");
    return held;
}

Optional<VectorLowering::Vector> VectorLowering::operand_or_splat(Expression e)
{
    if (e.kind() != ExpressionKind::Conversion ||
        e.conversion() != ConversionKind::VectorSplat)
        return operand(e);
    auto shape = vector(e.type(), Value{});
    if (!shape || !shape->plain())
        return operand(e);
    Vector made = *shape;
    made.every = lane_value(lowering.expression(e.operand(), b), made);
    return made;
}

/* x, of type `type`, in memory */
VectorLowering::Vector VectorLowering::object(const Vector &x, Type type)
{
    if (!x.every)
        return x;
    Vector made = x;
    made.every = Value{};
    made.at = lowering.temporary(type, b);
    splat(made, x.every);
    return made;
}

/* ---- registers ---- */

/* ---- lanes ---- */

/* ---- the values only vectors have ---- */

bool VectorLowering::initialize(Expression e, Value at)
{
    switch (e.kind()) {
    case ExpressionKind::Aggregate:
    case ExpressionKind::Unary:
    case ExpressionKind::Binary:
    case ExpressionKind::VectorOperation:
        break;
    case ExpressionKind::Conversion:
        if (e.conversion() == ConversionKind::VectorSplat)
            break;
        /* the same bytes */
        if (e.operand().type().as_vector()) {
            lowering.initialize_object(e.operand(), at, false, b);
            return true;
        }
        if (e.operand().type().is_int128()) {
            lowering.initialize_object(e.operand(), at, false, b);
            return true;
        }
        if (auto from = lowering.scalar_of(e.operand().type())) {
            b.store({.address = at,
                     .scalar = *from,
                     .align = lowering.context.layout(e.type())->alignment},
                    lowering.expression(e.operand(), b));
            return true;
        }
        return refuse(e, "lowering this conversion to a vector");
    default:
        return false;
    }
    auto out = vector(e.type(), at);
    if (!out)
        return refuse(e, "lowering a vector of these elements");
    switch (e.kind()) {
    case ExpressionKind::Aggregate:
        return list(e, *out);
    case ExpressionKind::Unary:
        return unary(e, *out);
    case ExpressionKind::Binary:
        return binary(e, *out);
    case ExpressionKind::Conversion:
        splat(*out, lane_value(lowering.expression(e.operand(), b), *out));
        return true;
    default:
        return operation(e, *out);
    }
}

/* the lanes in order, the rest zero */
bool VectorLowering::list(Expression e, const Vector &out)
{
    if (out.packed) {
        Value held = word(0);
        uint32_t i = 0;
        for (Expression lane : e.arguments()) {
            Value bit = b.convert(lowering.expression(lane, b), Scalar::Bool,
                                  Scalar::U64);
            held = op(Binary::Or, held, op(Binary::Shl, bit, word(i++)));
        }
        if (out.lanes > 64)
            return refuse(e, "lowering a boolean vector this wide");
        for (uint32_t k = 0; k < out.size; k++)
            store(out, k,
                  b.convert(op(Binary::Shr, held, word(uint64_t{k} * 8)),
                            Scalar::U64, Scalar::U8));
        return true;
    }
    /* (the lanes that are zero constants are one store of the whole vector:
       a load of it is not forwarded from stores of its lanes) */
    uint32_t given = e.arguments().size();
    bool all_zero = true;
    for (Expression lane : e.arguments()) {
        auto known = lowering.constant(lane);
        all_zero = all_zero && known && !*known;
    }
    if (all_zero || given < out.lanes)
        b.fill(out.at, out.align, 0, out.size);
    if (all_zero)
        return true;
    if (out.words != WideKind::None) {
        uint32_t i = 0;
        for (Expression lane : e.arguments())
            copy_lane(out, i++, lowering.expression(lane, b));
        return true;
    }
    /* (four or two lanes are put together in a register, for the same
       reason) */
    if (out.size == 16 && out.step >= 4 &&
        (registers.is_wasm || registers.is_arm64 ||
         integer_register(16) != vir::Type::Void)) {
        vir::Type type = vir::Type::I32x4;
        if (out.lane == Scalar::F32)
            type = vir::Type::F32x4;
        else if (out.lane == Scalar::F64)
            type = vir::Type::F64x2;
        else if (out.step == 8)
            type = vir::Type::I64x2;
        Value held = b.splat_lanes(type, constant(out.lane, 0));
        uint32_t i = 0;
        for (Expression lane : e.arguments())
            held = b.insert_lane(type, held, lowering.expression(lane, b), i++);
        b.store_vector(out.at, held, out.align);
        return true;
    }
    uint32_t i = 0;
    for (Expression lane : e.arguments())
        store(out, i++, lane_value(lowering.expression(lane, b), out));
    return true;
}

/* ---- operators ---- */

static codegen::gen::Compare compared(BinaryOperator op)
{
    using codegen::gen::Compare;
    switch (op) {
    case BinaryOperator::Less:
        return Compare::Lt;
    case BinaryOperator::Greater:
        return Compare::Gt;
    case BinaryOperator::LessEqual:
        return Compare::Le;
    case BinaryOperator::GreaterEqual:
        return Compare::Ge;
    case BinaryOperator::NotEqual:
        return Compare::Ne;
    default:
        return Compare::Eq;
    }
}

static codegen::gen::LaneOperator lane_operator(BinaryOperator op)
{
    if (auto o = arithmetic_operator(op))
        return *o;
    return compared(op);
}

bool VectorLowering::unary(Expression e, const Vector &out)
{
    auto held = operand(e.operand());
    if (!held)
        return true;
    using codegen::gen::LaneUnary;
    LaneUnary which = LaneUnary::Negate;
    switch (e.unary_operator()) {
    case UnaryOperator::Minus:
        break;
    case UnaryOperator::Complement:
        which = LaneUnary::Complement;
        break;
    case UnaryOperator::Not:
        which = LaneUnary::Not;
        break;
    /* (no vector has parts) */
    default:
        copy(out.at, out.align, held->at, held->align, out.size);
        return true;
    }
    if (VectorCode::unary(which, out, *held))
        return true;
    return refuse(e, "lowering this operator of these vectors");
}

/* [impl.clang]: the lanes of a half vector operand as floats,
   in a slot: an operation that keeps excess precision unrounded */
VectorLowering::Value VectorLowering::float_operand(Expression e,
                                                    const Vector &shape)
{
    const auto &assigning = lowering.assignment;
    if (assigning && assigning->operand == e && assigning->right_float)
        return *assigning->right_float;
    bool kept = lowering.excess_precision(shape.half) && excess_operation(e) &&
                !(lowering.common && lowering.common->operand == e);
    if (kept && e.kind() == ExpressionKind::Binary) {
        Value l = float_operand(e.left(), shape);
        Value r = float_operand(e.right(), shape);
        return float_arithmetic(*arithmetic_operator(e.binary_operator()),
                                shape.lanes, l, r);
    }
    if (kept) {
        Value v = float_operand(e.operand(), shape);
        if (e.unary_operator() == UnaryOperator::Minus)
            return float_negated(shape.lanes, v);
        return v;
    }
    auto held = operand(e);
    if (!held)
        return b.slot(uint64_t{shape.lanes} * 4, 16);
    return float_lanes(*held);
}

Optional<VectorLowering::Value> VectorLowering::excess_lanes(Expression e)
{
    auto shape = vector(e.type(), Value{});
    if (!shape || shape->half == WideKind::None ||
        !lowering.excess_precision(shape->half) || !excess_operation(e))
        return none_value;
    return float_operand(e, *shape);
}

bool VectorLowering::half_binary(Expression e, const Vector &out)
{
    auto shape = vector(e.left().type(), Value{});
    if (!shape || shape->lanes != out.lanes)
        return refuse(e, "lowering an operator of these vectors");
    Value l = float_operand(e.left(), *shape);
    Value r = float_operand(e.right(), *shape);
    of_floats(lane_operator(e.binary_operator()), out, l, r);
    return true;
}

bool VectorLowering::binary(Expression e, const Vector &out)
{
    if (auto operands = e.left().type().as_vector();
        operands && is_half(lowering.wide_kind(operands->element())))
        return half_binary(e, out);
    auto left = operand_or_splat(e.left());
    if (!left)
        return true;
    auto right = operand_or_splat(e.right());
    if (!right)
        return true;
    /* (16 bytes of two objects are VIR's own operations first: binary()) */
    auto which = lane_operator(e.binary_operator());
    if ((out.size != 16 || left->every || right->every) &&
        whole(which, out, *left, *right))
        return true;
    if (VectorCode::binary(which, out, object(*left, e.left().type()),
                           object(*right, e.right().type())))
        return true;
    return refuse(e, "lowering an operator of these vectors");
}

/* ---- lanes read and written ---- */

VectorLowering::Value VectorLowering::lane_address(Expression e)
{
    Type type = e.left().type();
    Value at = lowering.accessed_address(e.left(), b);
    auto x = vector(type, at);
    if (!x || x->packed) {
        refuse(e, "lowering a lane of this vector");
        return at;
    }
    if (auto known = lowering.constant(e.right()))
        return b.offset(at, *known * static_cast<int64_t>(x->step));
    auto from = lowering.scalar_of(e.right().type());
    Value index = b.convert(lowering.expression(e.right(), b),
                            from.value_or(Scalar::I32), Scalar::I64);
    lowering.check_index(index, word(type.as_vector()->lanes()), true, b);
    return b.offset(at, op(Binary::Mul, index, word(x->step)));
}

VectorLowering::Value VectorLowering::packed_lane(Expression e, Scalar to)
{
    Value at = lowering.address(e.left(), b);
    auto from = lowering.scalar_of(e.right().type());
    Value index = b.convert(lowering.expression(e.right(), b),
                            from.value_or(Scalar::I32), Scalar::U64);
    return b.convert(VectorCode::packed_lane(at, index), Scalar::U64, to);
}

VectorLowering::Value VectorLowering::bits(Expression e, Scalar to)
{
    Value at = lowering.expression(e, b);
    return b.load({.address = at,
                   .scalar = to,
                   .align = lowering.context.layout(e.type())->alignment});
}

/* ---- the builtins ---- */

/* x86-64: the elementwise builtins of floating-point values that are the
   back end's code */
static const char *stencil_name(VectorOperator op, bool floating)
{
    if (!floating)
        return "";
    switch (op) {
    case VectorOperator::MultiplyAdd:
        return "__builtin_elementwise_fma";
    case VectorOperator::SquareRoot:
        return "__builtin_elementwise_sqrt";
    case VectorOperator::Minimum:
        return "__builtin_elementwise_min";
    case VectorOperator::Maximum:
        return "__builtin_elementwise_max";
    default:
        return "";
    }
}

/* an elementwise builtin of _Float16 scalars, made at `at` by the back
   end's code; false: it has none */
bool VectorLowering::half_scalar(Expression e, Value at)
{
    const char *name = stencil_name(e.vector_operator(), true);
    return *name && X86Builtins(lowering, b).generic(name, e, at);
}

/* whether each lane of the vector `e` is 0 or all ones whatever it is made
   of: a comparison, and the logic of such */
static bool lanes_are_masks(Expression e)
{
    if (!e.type().as_vector())
        return false;
    if (e.kind() == ExpressionKind::Unary)
        return e.unary_operator() == UnaryOperator::Complement &&
               lanes_are_masks(e.operand());
    if (e.kind() != ExpressionKind::Binary)
        return false;
    switch (e.binary_operator()) {
    case BinaryOperator::Less:
    case BinaryOperator::Greater:
    case BinaryOperator::LessEqual:
    case BinaryOperator::GreaterEqual:
    case BinaryOperator::Equal:
    case BinaryOperator::NotEqual:
        return true;
    case BinaryOperator::BitAnd:
    case BinaryOperator::BitXor:
    case BinaryOperator::BitOr:
        return lanes_are_masks(e.left()) && lanes_are_masks(e.right());
    default:
        return false;
    }
}

bool VectorLowering::operation(Expression e, const Vector &out)
{
    VectorOperator which = e.vector_operator();
    if (const char *name =
            stencil_name(which, !out.packed && (scalar_is_float(out.lane) ||
                                                out.half != WideKind::None));
        *name && X86Builtins(lowering, b).generic(name, e, out.at))
        return true;
    bool moves =
        which == VectorOperator::Shuffle || which == VectorOperator::Swizzle;
    Operands from;
    uint32_t count = 0;
    OwnedArray<int64_t> lanes;
    for (Expression given : e.arguments()) {
        if (moves && !given.type().as_vector()) {
            lanes.append(static_cast<int64_t>(given.value().low));
            continue;
        }
        /* [ext:gnu_conditional_omitted]: v ?: w has v twice, evaluated
           once */
        if (which == VectorOperator::Select && count == 1 &&
            given == *e.arguments().begin()) {
            from[count] = from[0];
            count++;
            continue;
        }
        auto held = operand(given);
        if (!held || lowering.failed)
            return true;
        from[count++] = *held;
    }
    if (moves && count == 1)
        from[1] = from[0];
    if (moves)
        return shuffle(out, {from[0], from[1]}, lanes) ||
               refuse(e, "lowering a shuffle of a boolean vector");
    if (which == VectorOperator::Logical) {
        b.copy(out.at, out.align, from[0].at, std::min(from[0].align, 16U),
               out.size);
        return true;
    }
    if (which == VectorOperator::Convert)
        return convert(out, from[0]) ||
               refuse(e, "lowering this conversion of a vector");
    bool packed = out.packed;
    for (uint32_t k = 0; k < count; k++)
        packed = packed || from[k].packed;
    if (packed)
        return refuse(e, "lowering this operation of a boolean vector");
    if (out.words != WideKind::None || from[0].words != WideKind::None) {
        if (out.words == WideKind::None || from[0].words == WideKind::None)
            return refuse(e, "lowering this elementwise builtin of 16-byte "
                             "lanes");
        for (uint32_t i = 0; which != VectorOperator::Select && i < out.lanes;
             i++) {
            std::array<Value, 3> given{};
            for (uint32_t k = 0; k < count; k++)
                given[k] = lane_at(from[k], i);
            if (!words_elementwise(which, out.words, lane_at(out, i),
                                   {given.data(), count}))
                return refuse(e, "lowering this elementwise builtin of 16-byte "
                                 "lanes");
        }
        if (which != VectorOperator::Select)
            return true;
        bool by_sign =
            (*e.arguments().begin()).type().as_vector()->is_extended();
        for (uint32_t i = 0; i < out.lanes; i++) {
            Value low = wide().word(lane_at(from[0], i), 0, false);
            Value high = wide().word(lane_at(from[0], i), 1, false);
            Value first = b.compare(Compare::Ne, op(Binary::Or, low, high),
                                    word(0), false);
            if (by_sign)
                first = b.compare(Compare::Lt, high, word(0), true);
            std::array<Value, 2> words;
            for (uint32_t k = 0; k < 2; k++)
                words[k] =
                    choose(first, wide().word(lane_at(from[1], i), k, false),
                           wide().word(lane_at(from[2], i), k, false));
            wide().store(lane_at(out, i), words[0], words[1], false);
        }
        return true;
    }
    if (which == VectorOperator::Select) {
        /* [impl.clang]: a lane of an extended vector chooses by its sign
           bit, another by being not zero */
        bool by_sign =
            (*e.arguments().begin()).type().as_vector()->is_extended();
        Scalar as = Scalar::I64;
        if (out.step == 1)
            as = Scalar::I8;
        else if (out.step == 2)
            as = Scalar::I16;
        else if (out.step == 4)
            as = Scalar::I32;
        Compare c = Compare::Ne;
        if (by_sign)
            c = Compare::Lt;
        if (select_registers(out, from, *e.arguments().begin(), c, as))
            return true;
        bool masks = lanes_are_masks(*e.arguments().begin());
        Vector to = out;
        to.lane = as;
        for (uint32_t i = 0; i < out.lanes; i++) {
            Value lane = load_as(from[0], as, i);
            Value first = load_as(from[1], as, i);
            Value second = load_as(from[2], as, i);
            if (masks) {
                store(
                    to, i,
                    op(Binary::Xor, second,
                       op(Binary::And, op(Binary::Xor, first, second), lane)));
                continue;
            }
            /* (signed: the sign bit chooses in unsigned lanes too) */
            store(to, i,
                  choose(b.compare(c, lane, constant(as, 0), true), first,
                         second));
        }
        return true;
    }
    if (elementwise_instruction(which, out, from))
        return true;
    for (uint32_t i = 0; i < out.lanes; i++) {
        std::array<Value, 3> given{};
        for (uint32_t k = 0; k < count; k++)
            given[k] = load(from[k], i);
        auto made =
            elementwise(e, out.lane, given[0], given[1], given[2], count);
        if (!made)
            return true;
        store(out, i, *made);
    }
    return true;
}

/* from[1]'s lanes where from[0]'s, the vector `condition`, are `chosen` to
   zero as `lane`s (signed ones: the sign bit chooses in unsigned lanes too),
   else from[2]'s: (x & m) | (y & ~m), which VIR's passes know as one choice */
bool VectorLowering::select_registers(const Vector &out, const Operands &from,
                                      Expression condition, Compare chosen,
                                      Scalar lane)
{
    const Vector &truth = from[0];
    if (!out.plain() || !truth.plain() || !from[1].plain() ||
        !from[2].plain() || truth.step != out.step ||
        scalar_is_float(truth.lane))
        return false;
    Type mask = condition.type();
    auto &held = operations();
    Vector bits = truth;
    if (!lanes_are_masks(condition)) {
        bits.at = lowering.temporary(mask, b);
        if (!held.compare(bits.lane_operand(), chosen, lane, truth.lanes,
                          truth.lane_operand(), {.every = constant(lane, 0)}))
            return false;
    }
    Vector kept = truth;
    Vector clear = truth;
    kept.at = lowering.temporary(mask, b);
    clear.at = lowering.temporary(mask, b);
    uint64_t lanes = out.size / out.step;
    return held.binary(kept.lane_operand(), Binary::And, lane, lanes,
                       from[1].lane_operand(), bits.lane_operand()) &&
           held.binary(clear.lane_operand(), Binary::Xor, lane, lanes,
                       bits.lane_operand(), {.every = constant(lane, -1)}) &&
           held.binary(clear.lane_operand(), Binary::And, lane, lanes,
                       clear.lane_operand(), from[2].lane_operand()) &&
           held.binary(out.lane_operand(), Binary::Or, lane, lanes,
                       kept.lane_operand(), clear.lane_operand());
}

bool VectorLowering::elementwise_instruction(VectorOperator which,
                                             const Vector &out,
                                             const Operands &from)
{
    if (out.plain() && from[0].plain()) {
        auto &made = operations();
        auto to = out.lane_operand();
        auto x = from[0].lane_operand();
        auto y = from[1].lane_operand();
        if ((which == VectorOperator::Minimum &&
             made.least(to, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::Maximum &&
             made.greatest(to, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::Absolute &&
             made.magnitude(to, out.lane, out.lanes, x)) ||
            (which == VectorOperator::AddSaturated &&
             made.saturated(to, false, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::SubtractSaturated &&
             made.saturated(to, true, out.lane, out.lanes, x, y)) ||
            (which == VectorOperator::PopulationCount &&
             made.population(to, out.lane, out.lanes, x)))
            return true;
    }
    vir::Type type = integer_register(out.size);
    if (type == vir::Type::Void || scalar_is_float(out.lane) || out.step > 2)
        return false;
    bool is_signed = scalar_is_signed(out.lane);
    /* (the least and the largest: of signed words and unsigned bytes
       alone) */
    bool baseline = (out.step == 2) == is_signed;
    size_t wide = out.step - 1;
    auto of_signed = static_cast<size_t>(is_signed);
    static constexpr std::array<const char *, 2> least = {"pminub", "pminsw"};
    static constexpr std::array<const char *, 2> largest = {"pmaxub", "pmaxsw"};
    static constexpr std::array<std::array<const char *, 2>, 2> sums = {
        {{"paddusb", "paddsb"}, {"paddusw", "paddsw"}}};
    static constexpr std::array<std::array<const char *, 2>, 2> differences = {
        {{"psubusb", "psubsb"}, {"psubusw", "psubsw"}}};
    const char *mnemonic = "";
    if (which == VectorOperator::Minimum && baseline)
        mnemonic = least[wide];
    else if (which == VectorOperator::Maximum && baseline)
        mnemonic = largest[wide];
    else if (which == VectorOperator::AddSaturated)
        mnemonic = sums[wide][of_signed];
    else if (which == VectorOperator::SubtractSaturated)
        mnemonic = differences[wide][of_signed];
    uint32_t code = 0;
    if (!*mnemonic || !::codegen::x64_operator_named(mnemonic, -1, &code))
        return false;
    instruction(out, type, code, from[0], from[1]);
    return true;
}

VectorLowering::Value VectorLowering::saturated(Expression e, Scalar s, Value x,
                                                Value y)
{
    bool subtract = e.vector_operator() == VectorOperator::SubtractSaturated;
    Binary o = Binary::Add;
    if (subtract)
        o = Binary::Sub;
    bool is_signed = scalar_is_signed(s);
    /* ([ext:clang_bit_int]: one's own width) */
    uint32_t width = 8 * scalar_bytes(s);
    if (!e.type().as_vector())
        width = lowering.padded_width(e.type()).value_or(width);
    if (width < 64) {
        /* exact in 64 bits, then clamped to the type's range */
        Value wide = b.binary(o, b.convert(x, s, Scalar::I64),
                              b.convert(y, s, Scalar::I64), true, false);
        int64_t high = (int64_t{1} << width) - 1;
        int64_t low = 0;
        if (is_signed) {
            high = (int64_t{1} << (width - 1)) - 1;
            low = -high - 1;
        }
        Value top = b.integer(vir::Type::I64, high);
        Value bottom = b.integer(vir::Type::I64, low);
        wide = choose(b.compare(Compare::Gt, wide, top, true), top, wide);
        wide = choose(b.compare(Compare::Lt, wide, bottom, true), bottom, wide);
        return b.convert(wide, Scalar::I64, s);
    }
    Value made = op(o, x, y);
    if (!is_signed) {
        if (!subtract)
            return choose(b.compare(Compare::Lt, made, x, false), word(~0ULL),
                          made);
        return choose(b.compare(Compare::Lt, x, y, false), word(0), made);
    }
    /* overflow: the operands' signs agree (add) or differ (subtract) and
       the result's is not the first's */
    Value other = op(Binary::Xor, y, made);
    if (subtract)
        other = op(Binary::Xor, x, y);
    Value overflowed = op(Binary::And, op(Binary::Xor, x, made), other);
    Value bound =
        op(Binary::Xor, b.binary(Binary::Shr, x, word(63), true, false),
           b.integer(vir::Type::I64, std::numeric_limits<int64_t>::max()));
    return choose(b.compare(Compare::Lt, overflowed, word(0), true), bound,
                  made);
}

/* the high (left) or low (right) half of x:y shifted by z, "taken modulo
   the bit width" */
VectorLowering::Value VectorLowering::funnel(bool right, Scalar s, Value x,
                                             Value y, Value z)
{
    uint32_t width = 8 * scalar_bytes(s);
    Value all = word(~uint64_t{0} >> (64 - width));
    Value high = op(Binary::And, b.convert(x, s, Scalar::I64), all);
    Value low = op(Binary::And, b.convert(y, s, Scalar::I64), all);
    Value by = op(Binary::And, b.convert(z, s, Scalar::I64), word(width - 1));
    Value inverse = op(Binary::Sub, word(width - 1), by);
    Value joined;
    Value kept = high;
    if (right) {
        /* (in two shifts: by the width, a shift has no value) */
        joined = op(Binary::Or, op(Binary::Shr, low, by),
                    op(Binary::Shl, op(Binary::Shl, high, word(1)), inverse));
        kept = low;
    } else {
        joined = op(Binary::Or, op(Binary::Shl, high, by),
                    op(Binary::Shr, op(Binary::Shr, low, word(1)), inverse));
    }
    joined = op(Binary::And, joined, all);
    return b.convert(
        choose(b.compare(Compare::Ne, by, word(0), false), joined, kept),
        Scalar::I64, s);
}

/* the least or the greatest of the __int128 (`kind`) at x and y, or their
   saturated sum or difference, made at `at`; false: another operation */
bool VectorLowering::integer_elementwise(VectorOperator which, WideKind kind,
                                         Value at, Value x, Value y)
{
    bool is_signed = kind == WideKind::Signed128;
    std::array<Value, 2> l, r, made;
    for (uint32_t k = 0; k < 2; k++) {
        l[k] = wide().word(x, k, false);
        r[k] = wide().word(y, k, false);
    }
    if (which == VectorOperator::Minimum || which == VectorOperator::Maximum) {
        Compare chooses = Compare::Lt;
        if (which == VectorOperator::Maximum)
            chooses = Compare::Gt;
        Type integer = Type::fundamental(FundamentalType::UnsignedInt128);
        if (is_signed)
            integer = Type::fundamental(FundamentalType::Int128);
        Value first = lowering.wide_compare(chooses, x, y, integer, b);
        wide().store(at, choose(first, l[0], r[0]), choose(first, l[1], r[1]),
                     false);
        return true;
    }
    bool adds = which == VectorOperator::AddSaturated;
    if (!adds && which != VectorOperator::SubtractSaturated)
        return false;
    /* (the carry or the borrow of the low words) */
    Binary o = Binary::Sub;
    if (adds)
        o = Binary::Add;
    made[0] = op(o, l[0], r[0]);
    Value carried = b.compare(Compare::Lt, l[0], r[0], false);
    if (adds)
        carried = b.compare(Compare::Lt, made[0], l[0], false);
    made[1] =
        op(o, op(o, l[1], r[1]), b.convert(carried, Scalar::U32, Scalar::U64));
    std::array<Value, 2> end;
    Value passes;
    if (is_signed) {
        /* (past the end on the first operand's side: its sign repeated is
           the low word, that with the sign bit turned over the high one) */
        Value changed = op(Binary::And, op(Binary::Xor, l[1], made[1]),
                           op(Binary::Xor, l[1], r[1]));
        if (adds)
            changed = op(Binary::And, op(Binary::Xor, l[1], made[1]),
                         op(Binary::Xor, r[1], made[1]));
        passes = b.compare(Compare::Lt, changed, word(0), true);
        Value sign =
            b.negate(b.convert(b.compare(Compare::Lt, l[1], word(0), true),
                               Scalar::U32, Scalar::I64));
        end[0] = op(Binary::Xor, sign, word(~uint64_t{0}));
        end[1] = op(Binary::Xor, sign, word(~uint64_t{0} >> 1));
    } else {
        /* (the high words decide unless they are equal) */
        Value equal = b.compare(Compare::Eq, l[1], r[1], false);
        Value low = carried;
        passes = b.compare(Compare::Lt, l[1], r[1], false);
        end[0] = end[1] = word(0);
        if (adds) {
            equal = b.compare(Compare::Eq, made[1], l[1], false);
            passes = b.compare(Compare::Lt, made[1], l[1], false);
            /* (the high words' sum is the first one's: the second is zero,
               or all ones and a carry) */
            low = b.compare(Compare::Ne, r[1], word(0), false);
            end[0] = end[1] = word(~uint64_t{0});
        }
        passes = op(Binary::Or, passes, op(Binary::And, equal, low));
    }
    wide().store(at, choose(passes, end[0], made[0]),
                 choose(passes, end[1], made[1]), false);
    return true;
}

bool VectorLowering::words_elementwise(VectorOperator which, WideKind kind,
                                       Value at, CheckedSpan<const Value> given)
{
    if (kind == WideKind::X87 ||
        (kind == WideKind::Binary128 &&
         lowering.context.float_format(FundamentalType::LongDouble) ==
             common::FloatFormat::Binary128))
        return long_double_elementwise(which, kind, at, given);
    return is_int128(kind) && given.size() == 2 &&
           integer_elementwise(which, kind, at, given[0], given[1]);
}

bool VectorLowering::words_scalar(Expression e, Value at)
{
    std::array<Value, 3> given{};
    uint32_t count = 0;
    for (Expression argument : e.arguments()) {
        if (argument.type().as_vector()) {
            auto x = operand(argument);
            return !x || words_reduction(e, *x, at);
        }
        given[count++] = lowering.expression(argument, b);
    }
    return words_elementwise(e.vector_operator(), lowering.wide_kind(e.type()),
                             at, {given.data(), count});
}

/* __builtin_reduce_add and the others: the first lane, then each of the rest
   with what is made so far */
bool VectorLowering::words_reduction(Expression e, const Vector &x, Value at)
{
    VectorOperator lane = VectorOperator::Minimum;
    BinaryOperator which = BinaryOperator::Add;
    switch (e.vector_operator()) {
    case VectorOperator::ReduceAdd:
        break;
    case VectorOperator::ReduceMultiply:
        which = BinaryOperator::Multiply;
        break;
    case VectorOperator::ReduceAnd:
        which = BinaryOperator::BitAnd;
        break;
    case VectorOperator::ReduceOr:
        which = BinaryOperator::BitOr;
        break;
    case VectorOperator::ReduceXor:
        which = BinaryOperator::BitXor;
        break;
    case VectorOperator::ReduceMaximum:
        lane = VectorOperator::Maximum;
        [[fallthrough]];
    case VectorOperator::ReduceMinimum:
        which = BinaryOperator::Less;
        break;
    default:
        return false;
    }
    Value made = b.slot(16, 16);
    b.copy(at, 16, x.at, 16, 16);
    for (uint32_t i = 1; i < x.lanes; i++) {
        std::array<Value, 2> given{at, lane_at(x, i)};
        if (which != BinaryOperator::Less)
            wide().operate(*arithmetic_operator(which), false, made, given[0],
                           given[1], x.words);
        else if (!words_elementwise(lane, x.words, made, {given.data(), 2}))
            return false;
        b.copy(at, 16, made, 16, 16);
    }
    return true;
}

/* ... of long doubles, in x87's format or in binary128 */
bool VectorLowering::long_double_elementwise(VectorOperator which,
                                             WideKind kind, Value at,
                                             CheckedSpan<const Value> given)
{
    std::string_view function;
    if (which == VectorOperator::MultiplyAdd)
        function = "fma";
    else if (which == VectorOperator::Minimum)
        function = "fmin";
    else if (which == VectorOperator::Maximum)
        function = "fmax";
    else if (which == VectorOperator::SquareRoot)
        function = "sqrt";
    else if (which != VectorOperator::Absolute)
        return false;
    if (which == VectorOperator::SquareRoot && kind == WideKind::X87) {
        b.x87(vir::Type::Void, at, given[0],
              vir::x87_operand(vir::X87Op::SquareRoot));
        return true;
    }
    if (which == VectorOperator::Absolute) {
        /* (the sign is bit 15 of the second word, binary128's bit 63) */
        uint64_t rest = 0x7fff;
        if (kind == WideKind::Binary128)
            rest = INT64_MAX;
        Value x = given[0];
        Value high = op(Binary::And, wide().word(x, 1, false), word(rest));
        wide().store(at, wide().word(x, 0, false), high, false);
        return true;
    }
    std::array<char, 16> name{};
    memcpy(name.data(), function.data(), function.size());
    name[function.size()] = 'l';
    codegen::gen::Signature signature;
    signature.result(wide().passing(kind, true));
    Symbol library =
        lowering.back_end.declared_function(name.data(), function.size() + 1);
    OwnedArray<WideOperand> operands;
    for (Value x : given)
        operands.append({.kind = kind, .value = x});
    (void)wide().helper_call(b.symbol_address(library.reference()),
                             WideOperands(operands), signature, std::nullopt,
                             kind, at);
    return true;
}

Optional<VectorLowering::Value> VectorLowering::elementwise(Expression e,
                                                            Scalar s, Value x,
                                                            Value y, Value z,
                                                            uint32_t count)
{
    bool is_signed = scalar_is_signed(s);
    if (scalar_is_float(s)) {
        switch (e.vector_operator()) {
        case VectorOperator::Minimum:
        case VectorOperator::Maximum:
        case VectorOperator::ReduceMinimum:
        case VectorOperator::ReduceMaximum: {
            /* the lane that is a number, when the other is none */
            if (s != Scalar::F32 && s != Scalar::F64)
                break;
            Compare wins = Compare::Lt;
            if (e.vector_operator() == VectorOperator::ReduceMaximum ||
                e.vector_operator() == VectorOperator::Maximum)
                wins = Compare::Gt;
            Value first = op(Binary::Or, b.compare(wins, x, y, true),
                             b.compare(Compare::Ne, y, y, true));
            vir::Type bits = vir::Type::I64;
            if (s == Scalar::F32)
                bits = vir::Type::I32;
            return b.bitcast(
                choose(first, b.bitcast(x, bits), b.bitcast(y, bits)),
                codegen::gen::scalar_type(s));
        }
        case VectorOperator::Absolute:
            return b.absolute(x);
        case VectorOperator::SquareRoot:
            return b.square_root(x);
        case VectorOperator::MultiplyAdd:
            /* (x86-64's instruction is an extension's; the library's is a
               call) */
            if (target != vir::Target::X8664linux)
                return b.fused_multiply_add(x, y, z);
            break;
        default:
            break;
        }
        refuse(e, "lowering a floating-point elementwise builtin");
        return none_value;
    }
    using codegen::gen::BitOperation;
    codegen::gen::BuiltinCode code(b, target);
    codegen::gen::BuiltinOperand of{.value = x, .scalar = s};
    switch (e.vector_operator()) {
    case VectorOperator::Minimum:
    case VectorOperator::ReduceMinimum:
        return choose(b.compare(Compare::Lt, x, y, is_signed), x, y);
    case VectorOperator::Maximum:
    case VectorOperator::ReduceMaximum:
        return choose(b.compare(Compare::Gt, x, y, is_signed), x, y);
    case VectorOperator::Absolute: {
        if (!is_signed)
            return x;
        int64_t sign_bit = 31;
        if (x.type == vir::Type::I64)
            sign_bit = 63;
        Value sign =
            b.binary(Binary::Shr, x, b.integer(x.type, sign_bit), true, false);
        return op(Binary::Sub, op(Binary::Xor, x, sign), sign);
    }
    case VectorOperator::AddSaturated:
    case VectorOperator::SubtractSaturated:
        return saturated(e, s, x, y);
    /* (a narrow lane wraps in its own width) */
    case VectorOperator::ReduceAdd:
    case VectorOperator::ReduceMultiply: {
        Binary o = Binary::Add;
        if (e.vector_operator() == VectorOperator::ReduceMultiply)
            o = Binary::Mul;
        Scalar held = Scalar::I32;
        if (x.type == vir::Type::I64)
            held = Scalar::I64;
        return b.convert(op(o, x, y), held, s);
    }
    case VectorOperator::ReduceAnd:
        return op(Binary::And, x, y);
    case VectorOperator::ReduceOr:
        return op(Binary::Or, x, y);
    case VectorOperator::ReduceXor:
        return op(Binary::Xor, x, y);
    case VectorOperator::PopulationCount:
        return code.bits(BitOperation::Popcount, of, s);
    case VectorOperator::BitReverse:
        return code.bits(BitOperation::Bitreverse, of, s);
    case VectorOperator::LeadingZeros:
        if (count == 2)
            return code.bits_or(BitOperation::ClzOrWidth, of, y, s);
        return code.bits(BitOperation::ClzOrWidth, of, s);
    case VectorOperator::TrailingZeros:
        if (count == 2)
            return code.bits_or(BitOperation::CtzOrWidth, of, y, s);
        return code.bits(BitOperation::CtzOrWidth, of, s);
    case VectorOperator::FunnelLeft:
        return funnel(false, s, x, y, z);
    case VectorOperator::FunnelRight:
        return funnel(true, s, x, y, z);
    default:
        refuse(e, "lowering this elementwise builtin");
        return none_value;
    }
}

/* __builtin_reduce_and, _or and _xor of packed bits */
Optional<VectorLowering::Value>
VectorLowering::packed_reduction(Expression e, const Vector &x)
{
    VectorOperator which = e.vector_operator();
    if (x.lanes > 64 || (which != VectorOperator::ReduceAnd &&
                         which != VectorOperator::ReduceOr &&
                         which != VectorOperator::ReduceXor)) {
        refuse(e, "lowering this reduction of a boolean vector");
        return none_value;
    }
    Value held = word(0);
    for (uint32_t i = 0; i < x.size; i++)
        held =
            op(Binary::Or, held,
               op(Binary::Shl, b.convert(load(x, i), Scalar::U8, Scalar::U64),
                  word(uint64_t{i} * 8)));
    Value all = word(~uint64_t{0} >> (64 - x.lanes));
    held = op(Binary::And, held, all);
    if (which == VectorOperator::ReduceAnd)
        return b.compare(Compare::Eq, held, all, false);
    if (which == VectorOperator::ReduceOr)
        return b.compare(Compare::Ne, held, word(0), false);
    for (uint32_t shift = 32; shift; shift /= 2)
        held = op(Binary::Xor, held, op(Binary::Shr, held, word(shift)));
    return b.convert(op(Binary::And, held, word(1)), Scalar::U64, Scalar::I32);
}

VectorLowering::Value VectorLowering::scalar(Expression e)
{
    auto to = lowering.scalar_of(e.type());
    Value none = b.integer(vir::Type::I32, 0);
    if (!to) {
        refuse(e, "lowering a vector builtin of this type");
        return none;
    }
    if (const char *name =
            stencil_name(e.vector_operator(), scalar_is_float(*to));
        *name)
        if (auto made = X86Builtins(lowering, b).generic(name, e, none_value))
            return *made;
    none = constant(*to, 0);
    std::array<Value, 3> given{};
    uint32_t count = 0;
    for (Expression argument : e.arguments()) {
        if (!argument.type().as_vector()) {
            given[count++] = lowering.expression(argument, b);
            continue;
        }
        auto x = operand(argument);
        if (!x)
            return none;
        if (x->words != WideKind::None) {
            refuse(e, "lowering a reduction of __int128 lanes");
            return none;
        }
        if (x->packed) {
            auto made = packed_reduction(e, *x);
            if (!made)
                return none;
            return b.convert(*made, Scalar::I32, *to);
        }
        Value folded = load(*x, 0);
        for (uint32_t i = 1; i < x->lanes; i++) {
            auto next = elementwise(e, x->lane, folded, load(*x, i), folded, 2);
            if (!next)
                return none;
            folded = *next;
        }
        return folded;
    }
    return elementwise(e, *to, given[0], given[1], given[2], count)
        .value_or(none);
}

/* [expr.ass]/1, /6: the right operand, then the object, then of E1 op= E2
   E1's value and the operation, whose result is apart from the object until
   it is whole */
Value Lowering::assign_vector(Expression e, FunctionBuilder &b)
{
    Expression object = e.assigned_object();
    ObjectLayout layout = *context.layout(object.type());
    VectorLowering code(*this, b);
    Expression given = e.assigned_operand();
    /* [impl.clang]: a half vector's compound operand kept in
       float */
    Optional<Value> right_float;
    Value right;
    if (e.compound_operator())
        right_float = code.excess_lanes(given);
    if (right_float)
        right = b.integer(vir::Type::Ptr, 0);
    else
        right = expression(given, b);
    Value left = accessed_address(object, b);
    uint32_t alignment = alignment_of(object, layout.alignment);
    Value assigned = right;
    if (!(e.assigned_value() == e.assigned_operand())) {
        Optional<Value> old_left;
        if (e.compound_operator()) {
            old_left = temporary(object.type(), b);
            if (object.type().is_volatile())
                code.volatile_copy(
                    {.address = *old_left, .align = layout.alignment},
                    {.address = left, .align = alignment, .is_volatile = true},
                    layout.size);
            else
                code.copy(*old_left, layout.alignment, left, alignment,
                          layout.size);
        }
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old_left,
                                        .right_float = right_float});
        assigned = expression(e.assigned_value(), b);
    }
    if (object.type().is_volatile())
        code.volatile_copy(
            {.address = left, .align = alignment, .is_volatile = true},
            {.address = assigned, .align = layout.alignment}, layout.size);
    else
        code.copy(left, alignment, assigned, layout.alignment, layout.size);
    return left;
}

/* ---- how a vector is passed ---- */

bool Lowering::vector_passed_as(VectorType vector, bool atomic, bool result,
                                codegen::gen::Passing &out) const
{
    using Lane = codegen::gen::VectorShape::Lane;
    auto layout = context.layout(vector.type());
    if (!layout)
        return false;
    /* [impl.clang]: one long double is passed as itself; more, which LLVM
       puts in the x87 stack where AVX is on, in memory always here */
    if (WideKind kind = wide_kind(vector.element());
        is_extended(kind) && !atomic) {
        if (layout->size == 16)
            out = wide_passing(passing_rules(), kind, result);
        else
            out = codegen::gen::PassingRules::in_memory(
                {.size = layout->size,
                 .align = layout->alignment,
                 .natural_align = layout->alignment},
                result);
        return true;
    }
    auto scalar = scalar_of(vector.element());
    Lane lane = Lane::Integer;
    if (is_bool_vector(vector))
        lane = Lane::Bit;
    else if (vector.element().is_int128())
        lane = Lane::Int128;
    else if (scalar == Scalar::F64)
        lane = Lane::Double;
    else if (!scalar || scalar_is_float(*scalar))
        lane = Lane::Floating;
    const codegen::gen::VectorShape shape = {
        .size = layout->size,
        .align = layout->alignment,
        .lanes = static_cast<uint32_t>(vector.lanes()),
        .lane = lane};
    if (!atomic)
        return passing_rules().vector(shape, result, out);
    /* (one lane of integers is LLVM's integer: not yet) */
    auto element = context.layout(vector.element());
    if (lane == Lane::Integer && element && element->size == layout->size)
        return false;
    return passing_rules().atomic_vector(shape, result, out);
}

} // namespace cplusplus::sema

} // extern "C++"
