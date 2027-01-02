/*
 * atomics.cpp: _Atomic objects (C11 6.2.6.1p9: "Loads and stores of objects with atomic types are done with
 * memory_order_seq_cst semantics") and the calls of the atomic builtins, by codegen/atomic-code.h.
 */
#include <algorithm>
#include <array>
#include <optional>
#include <stdint.h>

#include "frontend/cplusplus/c/ast-builder.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::gen::AtomicAccess;
using codegen::gen::AtomicCode;
using codegen::gen::AtomicOperation;
using codegen::gen::AtomicOrder;
using codegen::gen::AtomicValue;
using codegen::gen::Binary;
using codegen::gen::scalar_is_float;
using Kind = AstNodeKind;

AtomicCode Lowering::atomics()
{
    return {*b, rules(),
            codegen::gen::AtomicTarget{.target = target,
                                       .is_optimized = unit->o->opt != 0,
                                       .has_wasm_atomics =
                                           ast_builder_has_wasm_feature(
                                               unit, ::wasm::FeatureAtomics)}};
}

/* the type of the value of an object of type t */
AtomicValue Lowering::atomic_type(AstQualifiedType t) const
{
    const AstQualifiedType value = value_type(t);
    return {.scalar = scalar_of(value),
            .wide = wide_kind(value),
            .size = type_of(value).size,
            .align = std::max<uint32_t>(type_of(value).align, 1)};
}

AtomicAccess Lowering::atomic_object(const Place &p, AstQualifiedType t) const
{
    return codegen::gen::atomic_access(p.address, type_of(t).size, p.align,
                                       p.is_volatile);
}

AtomicOrder Lowering::atomic_order(Tree order)
{
    AtomicOrder made = {.value = value(order)};
    if (const auto known = constant(order))
        made.known = static_cast<int64_t>(*known);
    return made;
}

/* ---------------- _Atomic objects ---------------- */

Value Lowering::atomic_read(const Place &p, AstQualifiedType t)
{
    if (is_declined())
        return {};
    if (p.width) {
        decline("an _Atomic bit-field");
        return {};
    }
    const AtomicAccess object = atomic_object(p, t);
    const Value read = b->slot(object.size, object.align);
    atomics().load(object, read);
    if (!scalar_of(t))
        return read;
    return atomics().value_in(atomic_type(t), read, object.align, {});
}

/* the operation that the library has for x op= y of integers; none: no such one */
static std::optional<AtomicOperation::Kind> fetched(int token)
{
    switch (token) {
    case lex::LexTokenPlus:
        return AtomicOperation::Kind::Add;
    case lex::LexTokenMinus:
        return AtomicOperation::Kind::Sub;
    case lex::LexTokenAmpersand:
        return AtomicOperation::Kind::And;
    case lex::LexTokenPipe:
        return AtomicOperation::Kind::Or;
    case lex::LexTokenCaret:
        return AtomicOperation::Kind::Xor;
    default:
        return {};
    }
}

/* C11 6.5.16.1, 6.5.16.2p3: "Compound assignment is a read-modify-write operation".  The value is what was stored */
Value Lowering::atomic_assignment(AssignTree e)
{
    const Tree left = e.left(), right = e.right();
    const AstQualifiedType t = left.type();
    const AtomicValue type = atomic_type(t);
    if (!type.scalar && !is_object(t)) {
        decline("an assignment of this type");
        return {};
    }
    /* (as clang: the right side, then the left's address) */
    const Value v = value(right);
    if (is_declined())
        return {};
    const Place to = lvalue(left);
    if (is_declined())
        return {};
    const AtomicAccess object = atomic_object(to, t);
    AtomicCode code = atomics();
    if (!e.is_compound()) {
        const Value made = code.slot_of(object, type, v);
        code.store(object, made);
        return type.scalar ? v : made;
    }
    const auto l = number_of(t), r = number_of(right.type());
    if (!l || !r) {
        decline("this operation on an _Atomic object");
        return {};
    }
    const auto kind = fetched(e.token());
    if (kind && type.scalar && !r->is_wide() && !r->width &&
        !scalar_is_float(l->scalar) && !scalar_is_float(r->scalar) &&
        l->scalar != Scalar::Bool) {
        Value operand = v;
        Scalar passed = r->scalar;
        if (l->scalar == Scalar::Ptr) {
            operand =
                b->binary(Binary::Mul, b->convert(operand, passed, Scalar::I64),
                          counted(stride(t)), false, false);
            passed = Scalar::I64;
        }
        return code.fetch({.kind = *kind, .after = true}, object, type, operand,
                          passed, {});
    }
    const Value expected = b->slot(object.size, object.align);
    code.load(object, expected);
    const Label retry = b->label(), exchanged = b->label();
    b->branch(retry);
    b->place(retry);
    Value old = expected;
    if (type.scalar)
        old = code.value_in(type, expected, object.align, {});
    Value made;
    if (l->is_wide() || r->is_wide() || r->width)
        made = wide_compounded(e, *l, *r, 0, old, v);
    else
        made = compound(e, l->scalar, 0, old, v);
    if (is_declined())
        return {};
    b->branch_if(code.compare_exchange(object, expected,
                                       code.slot_of(object, type, made)),
                 exchanged, retry);
    b->place(exchanged);
    return made;
}

/* C11 6.5.2.4p2, 6.5.3.1p2: ++x is x += 1, and x++ one read-modify-write too, whose value is what was there */
Value Lowering::atomic_increment(OperandTree e)
{
    const AstQualifiedType t = e.operand().type();
    const auto n = number_of(t);
    const Place p = lvalue(e.operand());
    if (!n)
        decline("this operation on an _Atomic object");
    if (is_declined())
        return {};
    const bool back =
        e.kind() == Kind::PreDecrement || e.kind() == Kind::PostDecrement;
    const bool is_post =
        e.kind() == Kind::PostIncrement || e.kind() == Kind::PostDecrement;
    const AtomicAccess object = atomic_object(p, t);
    const AtomicValue type = atomic_type(t);
    AtomicCode code = atomics();
    if (type.scalar && !scalar_is_float(n->scalar) &&
        n->scalar != Scalar::Bool) {
        Stride by = {.bytes = 1};
        if (n->scalar == Scalar::Ptr)
            by = stride(t);
        return code.fetch({.kind = back ? AtomicOperation::Kind::Sub
                                        : AtomicOperation::Kind::Add,
                           .after = !is_post},
                          object, type, counted(by), Scalar::I64, {});
    }
    const Value expected = b->slot(object.size, object.align);
    code.load(object, expected);
    const Label retry = b->label(), exchanged = b->label();
    b->branch(retry);
    b->place(retry);
    Value old = expected, made;
    if (type.scalar) {
        old = code.value_in(type, expected, object.align, {});
        made = incremented(old, t, back);
    } else {
        made = wide_arithmetic(back ? Binary::Sub : Binary::Add, *n, old,
                               wide_one(*n));
    }
    b->branch_if(code.compare_exchange(object, expected,
                                       code.slot_of(object, type, made)),
                 exchanged, retry);
    b->place(exchanged);
    return is_post ? old : made;
}

/* ---------------- builtins ---------------- */

/* The alignment of the object that a pointer's expression shows, as clang reads it ([impl.clang]): a variable's, or a
   member's at its offset.  0: only the type says it */
uint32_t Lowering::known_object_alignment(Tree object) const
{
    switch (object.kind()) {
    case Kind::Variable:
        return object_alignment(as<VariableTree>(object).symbol());
    case Kind::Member: {
        const auto member = as<MemberTree>(object);
        uint32_t of = known_object_alignment(member.object());
        if (!of)
            of = type_of(member.object().type()).align;
        const uint64_t offset = member.field().off / 8;
        if (!offset)
            return of;
        return static_cast<uint32_t>(
            std::min<uint64_t>(of, offset & (~offset + 1)));
    }
    case Kind::Dereference:
        return known_alignment(as<OperandTree>(object).operand());
    default:
        return 0;
    }
}

uint32_t Lowering::known_alignment(Tree pointer) const
{
    if (pointer.kind() == Kind::Address)
        return known_object_alignment(as<OperandTree>(pointer).operand());
    if (pointer.kind() != Kind::Cast)
        return 0;
    const auto cast = as<CastTree>(pointer);
    if (cast.cast() == AstCastKind::ArrayDecay)
        return known_object_alignment(cast.operand());
    if (cast.cast() == AstCastKind::Nop)
        return known_alignment(cast.operand());
    return 0;
}

/* a fetch-and-op or op-and-fetch; none: another builtin */
static std::optional<AtomicOperation> operation_of(BuiltinId id)
{
    static constexpr std::array kinds = {
        AtomicOperation::Kind::Add, AtomicOperation::Kind::Sub,
        AtomicOperation::Kind::And, AtomicOperation::Kind::Or,
        AtomicOperation::Kind::Xor, AtomicOperation::Kind::Nand,
        AtomicOperation::Kind::Max, AtomicOperation::Kind::Min};
    static_assert(BuiltinId::AtomicFetchMin - BuiltinId::AtomicFetchAdd == 7 &&
                  BuiltinId::AtomicMinFetch - BuiltinId::AtomicAddFetch == 7);
    if (id >= BuiltinId::AtomicFetchAdd && id <= BuiltinId::AtomicFetchMin)
        return AtomicOperation{
            .kind = kinds[static_cast<size_t>(id - BuiltinId::AtomicFetchAdd)]};
    if (id >= BuiltinId::AtomicAddFetch && id <= BuiltinId::AtomicMinFetch)
        return AtomicOperation{
            .kind = kinds[static_cast<size_t>(id - BuiltinId::AtomicAddFetch)],
            .after = true};
    return {};
}

/* (the front end has made the arguments those of the __atomic_ form, the memory orders last); none: another builtin */
std::optional<Value> Lowering::atomic_builtin(BuiltinTree e)
{
    const BuiltinId id = e.builtin();
    const auto operation = operation_of(id);
    const bool compares =
        id == BuiltinId::AtomicCmpxchgN || id == BuiltinId::AtomicCmpxchg;
    const bool is_sync =
        id == BuiltinId::SyncValCas || id == BuiltinId::SyncBoolCas;
    if (!operation && !compares && !is_sync &&
        !(id >= BuiltinId::AtomicLoadN && id <= BuiltinId::AtomicExchange))
        return {};
    const TreeList arguments = e.arguments();
    const Value none = b->integer(vir::Type::I32, 0);
    const AstQualifiedType t = type_of(arguments[0].type()).base;
    Place p = pointed_to(value(arguments[0]), t);
    p.align = std::max(p.align, known_alignment(arguments[0]));
    AtomicAccess object = atomic_object(p, t);
    object.sized = true;
    const AtomicValue type = atomic_type(t);
    /* (whether it may fail without a reason, and the orders) */
    std::array<Value, 2> operands;
    const uint32_t count = arguments.size() - (compares ? 3 : 1);
    for (uint32_t i = 1; i < count; i++)
        operands[i - 1] = value(arguments[i]);
    std::array<AtomicOrder, 3> orders;
    for (uint32_t i = count; i < arguments.size(); i++)
        orders[i - count] = atomic_order(arguments[i]);
    const AtomicOrder &order = orders[0];
    if (compares) {
        object.asked = orders[1];
        object.asked_on_failure = orders[2];
    } else if (!is_sync && !operation) {
        object.asked = order;
    }
    if (is_declined())
        return none;
    AtomicCode code = atomics();
    if (operation)
        return code.fetch(*operation, object, type, operands[0],
                          scalar_of(arguments[1].type()).value_or(Scalar::Ptr),
                          {});
    const auto new_slot = [&] { return b->slot(object.size, object.align); };
    switch (id) {
    case BuiltinId::AtomicLoad:
        code.load(object, operands[0], order);
        return none;
    case BuiltinId::AtomicLoadN: {
        const Value read = new_slot();
        code.load(object, read, order);
        return code.value_in(type, read, object.align, {});
    }
    case BuiltinId::AtomicStore:
        code.store(object, operands[0], order);
        return none;
    case BuiltinId::AtomicStoreN:
        code.store(object, code.slot_of(object, type, operands[0]), order);
        return none;
    case BuiltinId::AtomicExchange:
        code.exchange(object, operands[0], operands[1]);
        return none;
    case BuiltinId::AtomicExchangeN: {
        const Value old = new_slot();
        code.exchange(object, code.slot_of(object, type, operands[0]), old);
        return code.value_in(type, old, object.align, {});
    }
    case BuiltinId::AtomicCmpxchg:
        return code.exchange_expected(object, type, operands[0], operands[1]);
    case BuiltinId::AtomicCmpxchgN:
        return code.exchange_expected(object, type, operands[0],
                                      code.slot_of(object, type, operands[1]));
    default: {
        const Value expected = code.slot_of(object, type, operands[0]);
        const Value same = code.compare_exchange(
            object, expected, code.slot_of(object, type, operands[1]));
        if (id == BuiltinId::SyncBoolCas)
            return same;
        return code.value_in(type, expected, object.align, {});
    }
    }
}

} // namespace cc::lower
