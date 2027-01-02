/*
 * atomic-operations.cpp: [impl.clang] the calls of the atomic builtins,
 * GNU's __atomic_ and __sync_ ones and C11's __c11_atomic_ ones
 * (atomic-builtins.cpp their signatures), on the objects of
 * atomic-values.cpp.  A load or a store has the memory order asked for;
 * every other operation is sequentially consistent, which is stronger than
 * any.
 */
module;

#include <algorithm>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::AtomicAccess;
using codegen::gen::AtomicCode;
using codegen::gen::AtomicOperation;
using codegen::gen::AtomicOrder;
using codegen::gen::AtomicValue;
using codegen::gen::Binary;
using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* an argument of an atomic builtin, evaluated */
struct AtomicArgument {
    Expression written;
    codegen::gen::Value value;
};

/* The alignment an atomic builtin's pointer argument is known to have
   beyond its pointee type's, as clang reads it from the expression
   ([impl.clang]): of the object whose address it is, a declared variable or
   a member at its offset, through subscripts and qualification
   conversions.  0 where only the type says: a pointer's or reference's
   value, a cast, a conditional or comma, which is never more than clang
   assumes */
static uint32_t pointer_alignment(Context &context, Expression e);

/* ... of the object a glvalue designates */
static uint32_t object_alignment(Context &context, Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Name: {
        auto variable = e.named().as_variable();
        if (!variable || variable->type().as_reference() || variable->binding())
            return 0;
        auto layout = context.layout(variable->type());
        if (!layout)
            return 0;
        return std::max(layout->alignment,
                        variable->symbol_attributes().alignment);
    }
    case ExpressionKind::Member: {
        DataMember member = e.accessed_member();
        if (member.type().as_reference())
            return 0;
        uint32_t of = object_alignment(context, e.object());
        if (!of) {
            auto layout = context.layout(e.object().type());
            if (!layout)
                return 0;
            of = layout->alignment;
        }
        return alignment_past(of, member.offset());
    }
    case ExpressionKind::Indirection:
        return pointer_alignment(context, e.operand());
    default:
        return 0;
    }
}

static uint32_t pointer_alignment(Context &context, Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::AddressOf:
        return object_alignment(context, e.operand());
    case ExpressionKind::Conversion: {
        if (e.conversion() == ConversionKind::ArrayToPointer)
            return object_alignment(context, e.operand());
        auto to = e.type().as_pointer();
        auto from = e.operand().type().as_pointer();
        if (e.is_explicit() || !to || !from ||
            to->pointee().unqualified() != from->pointee().unqualified())
            return 0;
        return pointer_alignment(context, e.operand());
    }
    case ExpressionKind::Binary: {
        BinaryOperator op = e.binary_operator();
        if (op != BinaryOperator::Add && op != BinaryOperator::Subtract)
            return 0;
        Expression base = e.left();
        if (!base.type().as_pointer())
            base = e.right();
        auto pointer = base.type().as_pointer();
        if (!pointer)
            return 0;
        uint32_t known = pointer_alignment(context, base);
        auto element = context.layout(pointer->pointee());
        if (!known || !element)
            return 0;
        return alignment_past(known, element->size);
    }
    default:
        return 0;
    }
}

/* (C11's two of elements move a pointer by those: atomic_call) */
static Optional<AtomicOperation> atomic_operation_of(BuiltinId id)
{
    using Kind = AtomicOperation::Kind;
    switch (id) {
    case BuiltinId::AtomicFetchAdd:
    case BuiltinId::AtomicFetchAddElements:
    case BuiltinId::SyncFetchAndAdd:
        return AtomicOperation{.kind = Kind::Add};
    case BuiltinId::AtomicFetchSub:
    case BuiltinId::AtomicFetchSubElements:
    case BuiltinId::SyncFetchAndSub:
        return AtomicOperation{.kind = Kind::Sub};
    case BuiltinId::AtomicFetchAnd:
    case BuiltinId::SyncFetchAndAnd:
        return AtomicOperation{.kind = Kind::And};
    case BuiltinId::AtomicFetchOr:
    case BuiltinId::SyncFetchAndOr:
        return AtomicOperation{.kind = Kind::Or};
    case BuiltinId::AtomicFetchXor:
    case BuiltinId::SyncFetchAndXor:
        return AtomicOperation{.kind = Kind::Xor};
    case BuiltinId::AtomicFetchNand:
    case BuiltinId::SyncFetchAndNand:
        return AtomicOperation{.kind = Kind::Nand};
    case BuiltinId::AtomicFetchMin:
    case BuiltinId::SyncFetchAndMin:
        return AtomicOperation{.kind = Kind::Min};
    case BuiltinId::AtomicFetchMax:
    case BuiltinId::SyncFetchAndMax:
        return AtomicOperation{.kind = Kind::Max};
    case BuiltinId::AtomicAddFetch:
    case BuiltinId::SyncAddAndFetch:
        return AtomicOperation{.kind = Kind::Add, .after = true};
    case BuiltinId::AtomicSubFetch:
    case BuiltinId::SyncSubAndFetch:
        return AtomicOperation{.kind = Kind::Sub, .after = true};
    case BuiltinId::AtomicAndFetch:
    case BuiltinId::SyncAndAndFetch:
        return AtomicOperation{.kind = Kind::And, .after = true};
    case BuiltinId::AtomicOrFetch:
    case BuiltinId::SyncOrAndFetch:
        return AtomicOperation{.kind = Kind::Or, .after = true};
    case BuiltinId::AtomicXorFetch:
    case BuiltinId::SyncXorAndFetch:
        return AtomicOperation{.kind = Kind::Xor, .after = true};
    case BuiltinId::AtomicNandFetch:
    case BuiltinId::SyncNandAndFetch:
        return AtomicOperation{.kind = Kind::Nand, .after = true};
    case BuiltinId::AtomicMinFetch:
        return AtomicOperation{.kind = Kind::Min, .after = true};
    case BuiltinId::AtomicMaxFetch:
        return AtomicOperation{.kind = Kind::Max, .after = true};
    default:
        return none_value;
    }
}

/* [ext:clang_atomic]: C11's sums of a pointer move it by its elements, whose
   number is `count`: the bytes */
Value Lowering::atomic_elements(Type pointer, Value count, Scalar passed,
                                FunctionBuilder &b)
{
    auto element = context.layout(pointer.as_pointer()->pointee());
    return b.binary(
        Binary::Mul, b.convert(count, passed, Scalar::I64),
        b.integer(vir::Type::I64, static_cast<int64_t>(element->size)), false,
        false);
}

AtomicOrder Lowering::atomic_order(const AtomicArgument &argument)
{
    AtomicOrder order{.value = argument.value};
    if (auto known = constant(argument.written))
        order.known = static_cast<int64_t>(*known);
    return order;
}

/* [impl.clang]: a call of an atomic builtin */
Value Lowering::atomic_call(Expression e, FunctionBuilder &b,
                            Optional<Value> into)
{
    BuiltinId id = e.called().builtin();
    Value none = b.integer(vir::Type::I32, 0);
    ScratchFrame<AtomicArgument> operands(context.scratch);
    for (Expression argument : e.arguments()) {
        Value value;
        if (scalar_of(argument.type())) {
            value = expression(argument, b);
        } else {
            value = temporary(argument.type(), b);
            initialize_object(argument, value, false, b);
        }
        operands.append({.written = argument, .value = value});
    }
    AtomicCode code = atomics(b);
    if (id == BuiltinId::AtomicTestAndSet)
        return code.test_and_set(operands[0].value);
    if (id == BuiltinId::AtomicClear) {
        code.clear(operands[0].value, atomic_order(operands[1]));
        return none;
    }
    Type object = operands[0].written.type().as_pointer()->pointee();
    Type value = object.atomic_value();
    Optional<uint32_t> known;
    if (uint32_t of = pointer_alignment(context, operands[0].written))
        known = of;
    AtomicAccess access = atomic_access(object, operands[0].value, known);
    access.sized = true;
    const AtomicValue type = atomic_type(value);
    /* the result, where it is an object */
    std::optional<Value> made;
    if (into)
        made = *into;
    else if (!type.scalar && e.type().unqualified() == value.unqualified())
        made = temporary(value, b);
    if (Optional<AtomicOperation> operation = atomic_operation_of(id)) {
        Value operand = operands[1].value;
        Scalar passed =
            scalar_of(operands[1].written.type()).value_or(Scalar::Ptr);
        if (value.as_pointer() && (id == BuiltinId::AtomicFetchAddElements ||
                                   id == BuiltinId::AtomicFetchSubElements)) {
            operand = atomic_elements(value, operand, passed, b);
            passed = Scalar::I64;
        }
        return code.fetch(*operation, access, type, operand, passed, made);
    }
    /* an operand's value in a slot of the object's size */
    auto slot_of = [&](size_t i) {
        return code.slot_of(access, atomic_type(operands[i].written.type()),
                            operands[i].value);
    };
    /* (a compare and exchange's orders are its last arguments) */
    auto ask = [&] {
        const size_t count = operands.size();
        access.asked = atomic_order(operands[count - 2]);
        access.asked_on_failure = atomic_order(operands[count - 1]);
    };
    switch (id) {
    /* [ext:clang_atomic]: an initialization, which is not atomic */
    case BuiltinId::AtomicInit:
        if (type.scalar)
            b.store({.address = operands[0].value,
                     .scalar = *type.scalar,
                     .align = access.align,
                     .is_volatile = access.is_volatile},
                    operands[1].value);
        else
            b.copy(operands[0].value, access.align, slot_of(1), access.align,
                   access.size);
        return none;
    case BuiltinId::AtomicLoad:
        code.load(access, operands[1].value, atomic_order(operands[2]));
        return none;
    case BuiltinId::AtomicLoadN: {
        Value loaded = b.slot(access.size, access.align);
        code.load(access, loaded, atomic_order(operands[1]));
        return code.value_in(type, loaded, access.align, made);
    }
    case BuiltinId::AtomicStore:
        code.store(access, operands[1].value, atomic_order(operands[2]));
        return none;
    case BuiltinId::AtomicStoreN:
        code.store(access, slot_of(1), atomic_order(operands[2]));
        return none;
    case BuiltinId::AtomicExchange:
        access.asked = atomic_order(operands[3]);
        code.exchange(access, operands[1].value, operands[2].value);
        return none;
    case BuiltinId::AtomicExchangeN:
    case BuiltinId::SyncSwap:
    case BuiltinId::SyncLockTestAndSet: {
        if (id == BuiltinId::AtomicExchangeN)
            access.asked = atomic_order(operands[2]);
        Value old = b.slot(access.size, access.align);
        code.exchange(access, slot_of(1), old);
        return code.value_in(type, old, access.align, made);
    }
    case BuiltinId::AtomicCompareExchange:
        ask();
        return code.exchange_expected(access, type, operands[1].value,
                                      operands[2].value);
    case BuiltinId::AtomicCompareExchangeN:
        ask();
        return code.exchange_expected(access, type, operands[1].value,
                                      slot_of(2));
    case BuiltinId::SyncValCompareAndSwap:
    case BuiltinId::SyncBoolCompareAndSwap: {
        Value expected = slot_of(1);
        Value same = code.compare_exchange(access, expected, slot_of(2));
        if (id == BuiltinId::SyncBoolCompareAndSwap)
            return same;
        return code.value_in(type, expected, access.align, made);
    }
    case BuiltinId::SyncLockRelease:
        access.order = codegen::gen::MemoryOrder::Release;
        code.store(access, code.slot(access));
        return none;
    default:
        VBUG("an atomic builtin with no lowering");
    }
}

} // namespace cplusplus::sema

} // extern "C++"
