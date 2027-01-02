/*
 * builtins.cpp: C's builtins that are code of their own: what codegen/builtin-code.h and the wide types' classes
 * have for every front end, and FunctionBuilder's (doc/PLAN-c-lowering.md).
 */
#include <array>
#include <bit>
#include <optional>
#include <stdint.h>

#include "codegen/builtin-code.h"
#include "common/softfloat.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::gen::Binary;
using codegen::gen::BitOperation;
using codegen::gen::BuiltinCode;
using codegen::gen::BuiltinOperand;
using codegen::gen::Compare;
using codegen::gen::is_big;
using codegen::gen::NumberClass;
using codegen::gen::TwoWords;
using codegen::gen::WordPair;

/* ---------------- the bits of an integer ---------------- */

/* the operation, and the integer it is of: none, as wide as the argument promoted is */
struct BitBuiltin {
    BitOperation operation;
    std::optional<Scalar> of;
};

static std::optional<BitBuiltin> bit_builtin(BuiltinId id)
{
    switch (id) {
    case BuiltinId::Clz:
    case BuiltinId::Clzl:
    case BuiltinId::Clzll:
        return BitBuiltin{.operation = BitOperation::Clz, .of = {}};
    case BuiltinId::Ctz:
    case BuiltinId::Ctzl:
    case BuiltinId::Ctzll:
        return BitBuiltin{.operation = BitOperation::Ctz, .of = {}};
    case BuiltinId::Ffs:
    case BuiltinId::Ffsl:
    case BuiltinId::Ffsll:
        return BitBuiltin{.operation = BitOperation::Ffs, .of = {}};
    case BuiltinId::Popcount:
    case BuiltinId::Popcountl:
    case BuiltinId::Popcountll:
        return BitBuiltin{.operation = BitOperation::Popcount, .of = {}};
    case BuiltinId::Parity:
    case BuiltinId::Parityl:
    case BuiltinId::Parityll:
        return BitBuiltin{.operation = BitOperation::Parity, .of = {}};
    case BuiltinId::Clrsb:
    case BuiltinId::Clrsbl:
    case BuiltinId::Clrsbll:
        return BitBuiltin{.operation = BitOperation::Clrsb, .of = {}};
    case BuiltinId::Bswap16:
        return BitBuiltin{.operation = BitOperation::Bswap, .of = Scalar::U16};
    case BuiltinId::Bswap32:
        return BitBuiltin{.operation = BitOperation::Bswap, .of = Scalar::U32};
    case BuiltinId::Bswap64:
        return BitBuiltin{.operation = BitOperation::Bswap, .of = Scalar::U64};
    case BuiltinId::Bitreverse8:
        return BitBuiltin{.operation = BitOperation::Bitreverse,
                          .of = Scalar::U8};
    case BuiltinId::Bitreverse16:
        return BitBuiltin{.operation = BitOperation::Bitreverse,
                          .of = Scalar::U16};
    case BuiltinId::Bitreverse32:
        return BitBuiltin{.operation = BitOperation::Bitreverse,
                          .of = Scalar::U32};
    case BuiltinId::Bitreverse64:
        return BitBuiltin{.operation = BitOperation::Bitreverse,
                          .of = Scalar::U64};
    default:
        return {};
    }
}

Value Lowering::bits_builtin(BuiltinTree e)
{
    const BitBuiltin asked = *bit_builtin(e.builtin());
    const Tree argument = e.arguments()[0];
    const Scalar from = scalar(argument.type());
    const Value v = value(argument);
    const Scalar to = scalar(e.type());
    if (is_declined())
        return {};
    const Scalar in = asked.of.value_or(
        codegen::gen::scalar_size(from) == 8 ? Scalar::U64 : Scalar::U32);
    return BuiltinCode(*b, target)
        .bits(asked.operation, {.value = b->convert(v, from, in), .scalar = in},
              to);
}

Value Lowering::rotation(BuiltinTree e)
{
    static constexpr std::array widths = {Scalar::U8, Scalar::U16, Scalar::U32,
                                          Scalar::U64};
    const uint32_t which = e.builtin() - BuiltinId::Rotl8;
    const Scalar in = widths[which % widths.size()];
    const Tree of = e.arguments()[0], count = e.arguments()[1];
    const Scalar from = scalar(of.type());
    const Scalar count_type = scalar(count.type());
    const Value v = value(of);
    const Value by = value(count);
    const Scalar to = scalar(e.type());
    if (is_declined())
        return {};
    const Value turned =
        BuiltinCode(*b, target)
            .rotate({.value = b->convert(v, from, in), .scalar = in},
                    {.value = by, .scalar = count_type},
                    e.builtin() >= BuiltinId::Rotr8);
    return b->convert(turned, in, to);
}

/* __builtin_addc and __builtin_subc */
Value Lowering::carry(BuiltinTree e)
{
    const Scalar in = scalar(e.type());
    std::array<Value, 4> given;
    for (uint32_t i = 0; i < 4; i++) {
        const Tree argument = e.arguments()[i];
        const Scalar from = scalar(argument.type());
        given[i] = value(argument);
        if (is_declined())
            return {};
        if (i < 3)
            given[i] = b->convert(given[i], from, in);
    }
    return BuiltinCode(*b, target)
        .carry(e.builtin() == BuiltinId::Subc,
               {.value = given[0], .scalar = in}, given[1], given[2], given[3]);
}

/* ---------------- arithmetic that says whether it overflowed ---------------- */

static Binary overflow_operation(BuiltinId id)
{
    if (id == BuiltinId::SubOverflow)
        return Binary::Sub;
    if (id == BuiltinId::MulOverflow)
        return Binary::Mul;
    return Binary::Add;
}

/* x o y as `to`, stored at `at`; whether it does not fit */
Value Lowering::overflow_of_words(Binary op, const NumberValue &x,
                                  const NumberValue &y, Number to, Value at)
{
    const auto operand = [this](const NumberValue &v) {
        const bool is_signed = codegen::gen::scalar_is_signed(v.type.scalar);
        TwoWords::Operand made = {.words = {}, .is_signed = is_signed};
        if (v.type.is_wide()) {
            made.words = {.low = wide().word(v.value, 0, false),
                          .high = wide().word(v.value, 1, false)};
            return made;
        }
        made.words.low = b->convert(v.value, v.type.scalar, Scalar::I64);
        made.words.high = b->integer(vir::Type::I64, 0);
        if (is_signed)
            made.words.high =
                b->binary(Binary::Shr, made.words.low,
                          b->integer(vir::Type::I64, 63), true, false);
        return made;
    };
    WordPair stored;
    const Value over =
        TwoWords(*b, target)
            .overflow(op, operand(x), operand(y), to.bits(),
                      codegen::gen::scalar_is_signed(to.scalar), stored);
    if (to.is_wide()) {
        wide().store(at, stored.low, stored.high, false);
        extend_object(at, to);
    } else {
        b->store({.address = at,
                  .scalar = to.scalar,
                  .align = codegen::gen::scalar_size(to.scalar)},
                 extended(b->convert(stored.low, Scalar::I64, to.scalar), to));
    }
    return b->convert(over, Scalar::U64, Scalar::Bool);
}

/* ... of which one is a _BitInt beyond 128 bits */
Value Lowering::overflow_of_any(Binary op, const NumberValue &x,
                                const NumberValue &y, Number to, Value at)
{
    const auto operand = [this](const NumberValue &v) {
        if (v.type.is_wide())
            return words_of(v.value, v.type);
        return big().number(v.value, v.type.scalar);
    };
    const uint32_t count = words_of(at, to).count;
    const auto exact = big().exact(op, operand(x), operand(y), count);
    codegen::gen::Words stored = words_of(at, to);
    if (to.is_wide()) {
        b->copy(at, 8, exact.at, 8, uint64_t{count} * 8);
        extend_object(at, to);
    } else {
        Value bits = big().load(exact.at);
        /* (a bool's is the lowest) */
        if (to.scalar == Scalar::Bool)
            bits = b->binary(Binary::And, bits, b->integer(vir::Type::I64, 1),
                             false, false);
        const Value low =
            extended(b->convert(bits, Scalar::U64, to.scalar), to);
        b->store({.address = at,
                  .scalar = to.scalar,
                  .align = codegen::gen::scalar_size(to.scalar)},
                 low);
        stored = big().number(low, to.scalar);
    }
    return big().exceeds(exact, stored);
}

Value Lowering::overflow(BuiltinTree e)
{
    const Tree left = e.arguments()[0], right = e.arguments()[1];
    const Tree pointer = e.arguments()[2];
    const AstQualifiedType result = type_of(pointer.type()).base;
    const auto l = number_of(left.type()), r = number_of(right.type());
    const auto to = number_of(result);
    if (!l || !r || !to) {
        decline("an overflow check of this type");
        return {};
    }
    const NumberValue x = {.type = *l, .value = value(left)};
    const NumberValue y = {.type = *r, .value = value(right)};
    const Value place = value(pointer);
    const Scalar answer = scalar(e.type());
    if (is_declined())
        return {};
    /* (all of a volatile object is written at once) */
    Value at = place;
    const Ctype &type = type_of(result);
    if (is_volatile(result))
        at = slot(type.size, type.align);
    const Binary op = overflow_operation(e.builtin());
    Value over;
    if (is_big(l->wide) || is_big(r->wide) || is_big(to->wide))
        over = overflow_of_any(op, x, y, *to, at);
    else if (l->is_wide() || r->is_wide() || to->is_wide() || l->width ||
             r->width || to->width)
        over = overflow_of_words(op, x, y, *to, at);
    else
        over = BuiltinCode(*b, target)
                   .overflow(op, {.value = x.value, .scalar = l->scalar},
                             {.value = y.value, .scalar = r->scalar}, at,
                             to->scalar);
    if (is_volatile(result)) {
        Place out = pointed_to(place, result);
        Place in = out;
        in.address = at;
        in.is_volatile = false;
        if (to->is_wide())
            wide_copy(out, in, *to);
        else
            b->store(out, b->load(in));
    }
    return b->convert(over, Scalar::Bool, answer);
}

/* ---------------- the classes of floating-point numbers ---------------- */

static std::optional<NumberClass> number_class(BuiltinId id)
{
    switch (id) {
    case BuiltinId::Isnan:
        return NumberClass::Nan;
    case BuiltinId::Isinf:
        return NumberClass::Infinite;
    case BuiltinId::Isfinite:
        return NumberClass::Finite;
    case BuiltinId::Isnormal:
        return NumberClass::Normal;
    case BuiltinId::Issignaling:
        return NumberClass::Signaling;
    case BuiltinId::IsinfSign:
        return NumberClass::InfiniteSign;
    case BuiltinId::Signbit:
        return NumberClass::Negative;
    default:
        return {};
    }
}

Value Lowering::classification(BuiltinTree e)
{
    const bool has_answers = e.builtin() == BuiltinId::Fpclassify;
    const TreeList arguments = e.arguments();
    std::array<Value, 5> answers;
    if (has_answers)
        for (uint32_t i = 0; i < answers.size(); i++)
            if (const auto n = number_of(arguments[i].type()))
                answers[i] =
                    converted(value(arguments[i]), *n, {.scalar = Scalar::I32});
    const Tree of = arguments[has_answers ? 5 : 0];
    const auto n = number_of(of.type());
    if (!n || (!n->is_wide() && !codegen::gen::scalar_is_float(n->scalar)))
        decline("the class of a number of this type");
    const Value v = value(of);
    const Scalar to = scalar(e.type());
    if (is_declined())
        return {};
    Value made;
    const BuiltinOperand x = {.value = v, .scalar = n->scalar};
    if (has_answers)
        made = n->is_wide() ? wide().classify(answers, v, n->wide)
                            : BuiltinCode(*b, target).classify(answers, x);
    else if (n->is_wide())
        made = wide().classification(*number_class(e.builtin()), v, n->wide);
    else
        made = BuiltinCode(*b, target)
                   .classification(*number_class(e.builtin()), x);
    return b->convert(made, Scalar::I32, to);
}

Value Lowering::square_root(BuiltinTree e)
{
    const Tree operand = e.arguments()[0];
    const auto n = number_of(operand.type());
    const Value x = n && n->is_wide() ? object(operand) : value(operand);
    if (is_declined())
        return {};
    if (!n || !n->is_wide()) {
        const Value root = b->square_root(x);
        if (e.builtin() == BuiltinId::FastRoot4)
            return b->square_root(root);
        return root;
    }
    const Value made = wide_slot(*n);
    if (!wide().square_root(made, x, n->wide))
        decline("the square root of this type");
    return made;
}

/* C11 7.12.14: a comparison that a NaN does not raise an exception in */
Value Lowering::quiet_comparison(BuiltinTree e)
{
    const Tree left = e.arguments()[0], right = e.arguments()[1];
    const auto l = number_of(left.type()), r = number_of(right.type());
    if (!l || !r) {
        decline("a comparison of two types");
        return {};
    }
    const Number in = common_number(*l, *r);
    const Value x = converted(value(left), *l, in);
    const Value y = converted(value(right), *r, in);
    if (!in.is_wide() && !codegen::gen::scalar_is_float(in.scalar))
        decline("a comparison of two integers");
    if (is_declined())
        return {};
    const BuiltinId id = e.builtin();
    if (id == BuiltinId::Islessgreater)
        return in.is_wide() ? wide().less_or_greater(x, y, in.wide)
                            : BuiltinCode(*b, target).less_or_greater(x, y);
    if (id == BuiltinId::Isunordered)
        return in.is_wide() ? wide().unordered(x, y, in.wide)
                            : BuiltinCode(*b, target).unordered(x, y);
    static constexpr std::array comparisons = {Compare::Gt, Compare::Ge,
                                               Compare::Lt, Compare::Le};
    const Compare how =
        comparisons[static_cast<size_t>(id - BuiltinId::Isgreater)];
    return in.is_wide() ? wide().compare(how, x, y, in.wide)
                        : b->compare_quiet(how, x, y);
}

/* ---------------- the rest ---------------- */

/* as clang picks x86-64's instruction: the argument says whether it is for a write (0) and the locality (3) */
void Lowering::prefetch(BuiltinTree e)
{
    const TreeList arguments = e.arguments();
    const Value at = value(arguments[0]);
    if (is_declined() || target != vir::Target::X8664linux)
        return;
    std::array<int64_t, 2> hint = {0, 3};
    for (uint32_t i = 1; i < arguments.size() && i <= hint.size(); i++)
        if (const auto known = constant(arguments[i]))
            hint[i - 1] = static_cast<int64_t>(*known);
    const bool has_write =
        x86_feature_has(x86_features_get(unit, static_cast<uint32_t>(function)),
                        X86_FEATURE_PRFCHW);
    b->prefetch(at, static_cast<uint32_t>(hint[1] & 3),
                (hint[0] & 1) && has_write);
}

/* __builtin___clear_cache: libgcc's function, and nothing on x86-64, whose instruction cache follows what is
   written */
void Lowering::clear_cache(BuiltinTree e)
{
    std::array<Value, 2> range;
    for (uint32_t i = 0; i < range.size(); i++)
        range[i] = value(e.arguments()[i]);
    if (is_declined() || target == vir::Target::X8664linux)
        return;
    codegen::gen::Signature shape;
    shape.parameter(Scalar::Ptr);
    shape.parameter(Scalar::Ptr);
    const Value callee = b->symbol_address(
        codegen::gen::runtime_reference(codegen::gen::Runtime::ClearCache));
    (void)b->call(callee, shape, range.data(), range.size(), Scalar::I32,
                  false);
}

/* ACLE's hints, barriers and __break: the instructions' words */
bool Lowering::arm_instruction(BuiltinTree e)
{
    static constexpr std::array words = std::to_array<uint32_t>(
        {0xd503201f, 0xd503203f, 0xd503205f, 0xd503207f, 0xd503209f, 0xd50320bf,
         0xd5033f5f, 0xd50330df, 0xd50330bf, 0xd503309f});
    const BuiltinId id = e.builtin();
    uint32_t operand = 0;
    if (id >= BuiltinId::ArmIsb) {
        const auto known = constant(e.arguments()[0]);
        if (!known)
            return false;
        operand = static_cast<uint32_t>(*known);
    }
    if (id == BuiltinId::ArmTrap)
        b->debugtrap(operand & 0xffff);
    else
        b->hint(words[static_cast<size_t>(id - BuiltinId::ArmNop)] |
                (operand & 15) << 8);
    return true;
}

/* what the front end computes; none: not known */
std::optional<Value> Lowering::builtin_constant(BuiltinTree e)
{
    if (const auto known = constant(e))
        return integer(*known, scalar(e.type()));
    cc::Value known{};
    const auto to = scalar_of(e.type());
    if (!to || !codegen::gen::scalar_is_float(*to) ||
        !eval(unit, e.number(), &known) || known.kind != ValueKind::Float)
        return {};
    /* (a NaN's payload, and whether it signals, are in q) */
    double number = known.f;
    if (known.ld && common::softfloat_is_nan(known.q))
        number = std::bit_cast<double>(common::softfloat_to_kept(known.q));
    return b->floating(codegen::gen::scalar_type(*to), number);
}

Value Lowering::builtin(BuiltinTree e)
{
    const TreeList arguments = e.arguments();
    const Value none = b->integer(vir::Type::I32, 0);
    const BuiltinId id = e.builtin();
    if (bit_builtin(id))
        return bits_builtin(e);
    if (number_class(id))
        return classification(e);
    if (const auto made = atomic_builtin(e))
        return *made;
    switch (id) {
    case BuiltinId::AtomicThreadFence:
        discard(arguments[0]);
        b->fence();
        return none;
    /* (no instruction moves over what it is between, as none of another thread's) */
    case BuiltinId::AtomicSignalFence:
        discard(arguments[0]);
        return none;
    /* (one that the front end could not answer, of a target whose every size is) */
    case BuiltinId::AtomicLockFree:
        for (uint32_t i = 0; i < arguments.size(); i++)
            discard(arguments[i]);
        return b->integer(vir::Type::I32, 1);
    case BuiltinId::EhReturnDataRegno:
    case BuiltinId::Expect:
    case BuiltinId::ExpectProb:
    case BuiltinId::AssumeAligned:
    case BuiltinId::ExtractReturnAddress: {
        const Value v = value(arguments[0]);
        for (uint32_t i = 1; i < arguments.size(); i++)
            discard(arguments[i]);
        if (is_declined())
            return {};
        return converted(v, arguments[0].type(), e.type());
    }
    /* (a hint: nothing is made of the claim) */
    case BuiltinId::AssumeSeparateStorage:
        discard(arguments[0]);
        discard(arguments[1]);
        return none;
    case BuiltinId::Assume:
    case BuiltinId::IsConstantEvaluated:
        return none;
    case BuiltinId::Unreachable:
        b->unreachable();
        return none;
    case BuiltinId::Trap:
        b->trap();
        return none;
    case BuiltinId::Debugtrap:
        b->debugtrap(0xf000);
        return none;
    case BuiltinId::ArmNop:
    case BuiltinId::ArmYield:
    case BuiltinId::ArmWfe:
    case BuiltinId::ArmWfi:
    case BuiltinId::ArmSev:
    case BuiltinId::ArmSevl:
    case BuiltinId::ArmClrex:
    case BuiltinId::ArmIsb:
    case BuiltinId::ArmDmb:
    case BuiltinId::ArmDsb:
    case BuiltinId::ArmTrap:
        if (arm_instruction(e))
            return none;
        break;
    case BuiltinId::Prefetch:
        prefetch(e);
        return none;
    case BuiltinId::ClearCache:
        clear_cache(e);
        return none;
    case BuiltinId::VaStart: {
        const Value list = list_address(arguments[0]);
        if (!is_declined())
            b->start_list(list);
        return none;
    }
    case BuiltinId::VaEnd:
        discard(arguments[0]);
        return none;
    case BuiltinId::VaCopy: {
        const Value to = list_address(arguments[0]);
        if (is_declined())
            return {};
        const Value from = list_address(arguments[1]);
        if (is_declined())
            return {};
        /* (Windows x64's is a pointer, whatever the target's own is) */
        AstQualifiedType of = unit->t_valist;
        if (is_pointer(arguments[0].type()) &&
            !is_record(type_of(arguments[0].type()).base))
            of = arguments[0].type();
        const Ctype &list = type_of(of);
        b->copy(to, list.align, from, list.align, list.size);
        return none;
    }
    /* (what the source does not say: function_questions_leave) */
    case BuiltinId::ConstantAsked: {
        const Value v = value(arguments[0]);
        if (is_declined())
            return {};
        return b->is_known(v);
    }
    case BuiltinId::ObjectSizeAsked: {
        const Value v = value(arguments[0]);
        const auto mode = constant(arguments[1]);
        if (is_declined())
            return {};
        return b->convert(b->object_size(v, mode && (*mode & 2) != 0),
                          Scalar::U64, scalar(e.type()));
    }
    case BuiltinId::ObjectSize:
    case BuiltinId::DynamicObjectSize:
        return integer(constant(e).value_or(-1), scalar(e.type()));
    case BuiltinId::Alloca:
    case BuiltinId::AllocaUninitialized: {
        const auto n = number_of(arguments[0].type());
        const Value bytes = value(arguments[0]);
        if (!n || is_declined())
            break;
        const Value at =
            b->stack_allocate(converted(bytes, *n, {.scalar = Scalar::I64}));
        keep_allocation();
        return at;
    }
    case BuiltinId::Setjmp: {
        const Value buffer = value(arguments[0]);
        if (is_declined())
            return {};
        return b->set_jump(buffer);
    }
    case BuiltinId::Longjmp: {
        const Value buffer = value(arguments[0]);
        /* (GCC requires 1) */
        discard(arguments[1]);
        if (is_declined())
            return {};
        b->long_jump(buffer);
        return none;
    }
    case BuiltinId::ResultAddress:
        if (result_object.id)
            return result_object;
        return b->integer(vir::Type::Ptr, 0);
    /* (after the prologue, as clang) */
    case BuiltinId::StackAddress:
        return b->stack_save();
    /* (x86-64's is in the front end's tree: the x87 control word's) */
    case BuiltinId::FltRounds:
        if (target == vir::Target::X8664linux)
            break;
        /* (WebAssembly rounds to nearest) */
        if (vir::target_is_wasm(target))
            return b->integer(vir::Type::I32, 1);
        return b->rounding_mode();
    case BuiltinId::ReturnAddress:
    case BuiltinId::FrameAddress: {
        const auto level = constant(arguments[0]);
        if (!level)
            break;
        if (id == BuiltinId::ReturnAddress)
            return b->return_address(static_cast<uint32_t>(*level));
        return b->frame_address(static_cast<uint32_t>(*level));
    }
    case BuiltinId::Rotl8:
    case BuiltinId::Rotl16:
    case BuiltinId::Rotl32:
    case BuiltinId::Rotl64:
    case BuiltinId::Rotr8:
    case BuiltinId::Rotr16:
    case BuiltinId::Rotr32:
    case BuiltinId::Rotr64:
        return rotation(e);
    case BuiltinId::Addc:
    case BuiltinId::Subc:
        return carry(e);
    case BuiltinId::AddOverflow:
    case BuiltinId::SubOverflow:
    case BuiltinId::MulOverflow:
        return overflow(e);
    case BuiltinId::Fpclassify:
        return classification(e);
    case BuiltinId::FastSqrt:
    case BuiltinId::FastRoot4:
        return square_root(e);
    case BuiltinId::Shufflevector:
        return vector_shuffle(e);
    case BuiltinId::Convertvector:
        return vector_converted(e);
    case BuiltinId::X86Instruction:
    case BuiltinId::X86Stencil:
    case BuiltinId::X86Crc32:
    case BuiltinId::X86Blendvb:
    case BuiltinId::Wasm:
    case BuiltinId::WasmFunctionTest:
        if (const auto made = processor_builtin(e))
            return *made;
        break;
    case BuiltinId::Isgreater:
    case BuiltinId::Isgreaterequal:
    case BuiltinId::Isless:
    case BuiltinId::Islessequal:
    case BuiltinId::Islessgreater:
    case BuiltinId::Isunordered:
        return quiet_comparison(e);
    default:
        break;
    }
    if (const auto known = builtin_constant(e))
        return *known;
    decline("this builtin");
    return {};
}

} // namespace cc::lower
