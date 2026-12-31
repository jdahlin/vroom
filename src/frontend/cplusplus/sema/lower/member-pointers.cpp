/*
 * member-pointers.cpp: pointers to members in the lowering, in the
 * representation of [abi:member-pointers].  One to a data member is a
 * ptrdiff_t, the member's offset in its class, -1 the null member pointer
 * value.  One to a member function is an object {ptr, adj} of two words:
 * the function's address, or of a virtual one its virtual table entry, and
 * what to add to `this`.  A virtual one is marked in ptr's low bit
 * (x86-64: one plus the entry's offset), or in adj's on ARM's targets,
 * where a function's address may be odd (adj is twice the adjustment
 * there).  Its value is handled as an object of class type is, by its
 * address.  In the Microsoft ABI ([impl.clang]) a pointer to data member is
 * an int, null 0 where the class is polymorphic, whose first word is no
 * member's; one to a member function is {ptr}, or {ptr, int adj} of a class
 * whose bases may need an adjustment, and never holds a table's entry: a
 * virtual function's is the address of a thunk that reads it.
 */
module;

#include <algorithm>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;
import :model;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

uint32_t Lowering::word_bytes() const
{
    return static_cast<uint32_t>(context.pointer_layout().size);
}

Scalar Lowering::word_scalar() const
{
    if (word_bytes() == 4)
        return Scalar::I32;
    return Scalar::I64;
}

Value Lowering::load_word(Value address, FunctionBuilder &b, bool is_volatile)
{
    Scalar scalar = word_scalar();
    Value held = b.load({.address = address,
                         .scalar = scalar,
                         .align = word_bytes(),
                         .is_volatile = is_volatile});
    if (scalar == Scalar::I64)
        return held;
    return b.convert(held, scalar, Scalar::I64);
}

void Lowering::store_word(Value address, Value word, FunctionBuilder &b)
{
    Scalar scalar = word_scalar();
    if (scalar != Scalar::I64)
        word = b.convert(word, Scalar::I64, scalar);
    b.store({.address = address, .scalar = scalar, .align = word_bytes()},
            word);
}

Value Lowering::from_word(Value value, bool is_signed, FunctionBuilder &b)
{
    if (value.type != vir::Type::I32)
        return value;
    if (is_signed)
        return b.convert(value, Scalar::I32, Scalar::I64);
    return b.convert(value, Scalar::U32, Scalar::I64);
}

Value Lowering::to_word(Value value, FunctionBuilder &b) const
{
    if (word_bytes() == 8 || value.type != vir::Type::I64)
        return value;
    return b.convert(value, Scalar::I64, Scalar::I32);
}

Place Lowering::pointer_place(Value address) const
{
    return {.address = address, .scalar = Scalar::Ptr, .align = word_bytes()};
}

bool points_to_member_function(Type type)
{
    auto pointer = type.as_member_pointer();
    return pointer && pointer->to_function();
}

bool Lowering::held_in_memory(Type type) const
{
    type = type.atomic_value();
    return type.as_class() || type.as_vector() || type.as_complex() ||
           type.is_scalable() || is_wide(type) ||
           points_to_member_function(type);
}

/* [abi:member-pointers]: ARM's variant marks a virtual function in adj
   (Microsoft's points to a thunk) */
bool Lowering::marks_adjustment() const
{
    return !context.microsoft_layout() &&
           back_end.target() != vir::Target::X8664linux;
}

Scalar Lowering::data_member_scalar() const
{
    if (context.microsoft_layout())
        return Scalar::I32;
    return word_scalar();
}

int64_t Lowering::null_data_member(Type pointer) const
{
    auto c = pointer.as_member_pointer()->class_type().as_class();
    if (context.microsoft_layout() && c && c->is_polymorphic())
        return 0;
    return -1;
}

int64_t Lowering::zero_value(Type type) const
{
    if (type.as_member_pointer())
        return null_data_member(type);
    return 0;
}

bool Lowering::has_adjustment(Type type) const
{
    if (!context.microsoft_layout())
        return true;
    auto layout = context.layout(type);
    return layout && layout->size > word_bytes();
}

Value Lowering::load_adjustment(Type type, Value at, bool is_volatile,
                                FunctionBuilder &b)
{
    if (!has_adjustment(type))
        return b.integer(vir::Type::I64, 0);
    Value place = b.offset(at, int64_t{word_bytes()});
    if (!context.microsoft_layout())
        return load_word(place, b, is_volatile);
    return b.convert(b.load({.address = place,
                             .scalar = Scalar::I32,
                             .align = 8,
                             .is_volatile = is_volatile}),
                     Scalar::I32, Scalar::I64);
}

void Lowering::store_adjustment(Type type, Value at, Value adjustment,
                                FunctionBuilder &b)
{
    if (!has_adjustment(type))
        return;
    Value place = b.offset(at, int64_t{word_bytes()});
    if (!context.microsoft_layout()) {
        store_word(place, adjustment, b);
        return;
    }
    b.store({.address = place, .scalar = Scalar::I32, .align = 8},
            b.convert(adjustment, Scalar::I64, Scalar::I32));
}

/* the evaluator's constant `value` of a pointer to data member */
int64_t Lowering::data_member_offset(Type pointer, uint64_t value)
{
    if (!value)
        return null_data_member(pointer);
    Declaration member = context.member_of_value(value);
    Class of = *member.scope().owner()->as_class();
    uint64_t offset = of.offset_in_named() + member.as_data_member()->offset();
    return static_cast<int64_t>(offset) +
           context.member_adjustment(pointer, value, of.enclosing_named());
}

/* ... of a pointer to member function: the two words */
Lowering::MemberFunctionWords Lowering::member_function_words(Type pointer,
                                                              uint64_t value)
{
    if (!value)
        return {};
    Function f = *context.member_of_value(value).as_function();
    int64_t adjustment = context.member_adjustment(
        pointer, value, *f.scope().owner()->as_class());
    if (marks_adjustment())
        adjustment *= 2;
    if (f.is_virtual() && context.microsoft_layout()) {
        auto slot = virtual_slot(*f.object_class(), f);
        if (!slot)
            return {};
        return {.function = table_thunk_symbol(f, slot->index),
                .adjustment = adjustment + static_cast<int64_t>(slot->within)};
    }
    if (!f.is_virtual())
        return {.function = function_symbol(f), .adjustment = adjustment};
    auto entry = static_cast<int64_t>(word_bytes() * f.vtable_slot());
    if (marks_adjustment())
        return {.pointer = entry, .adjustment = adjustment + 1};
    return {.pointer = entry + 1, .adjustment = adjustment};
}

Optional<uint64_t> Lowering::member_value(Expression e)
{
    EvaluationResult result = folding.evaluate(e);
    if (result.status != EvaluationStatus::Value)
        return none_value;
    return result.value.low;
}

/* the prvalue `e` of pointer to member function type stored at `at` */
void Lowering::member_function_pointer(Expression e, Value at,
                                       FunctionBuilder &b)
{
    /* (an assignment's right operand, emitted before its object) */
    if (assignment && assignment->operand == e) {
        b.copy(at, word_bytes(), assignment->right, word_bytes(),
               context.layout(e.type())->size);
        return;
    }
    /* [ext:gnu_conditional_omitted]: the common operand, lowered */
    if (common && common->operand == e) {
        b.copy(at, word_bytes(), common->value, word_bytes(),
               context.layout(e.type())->size);
        return;
    }
    if (auto known = member_value(e)) {
        store_member_function(e.type(), member_function_words(e.type(), *known),
                              at, b);
        return;
    }
    switch (e.kind()) {
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        (void)call(e, b, at);
        return;
    case ExpressionKind::LvalueToRvalue: {
        /* (a constexpr variable has no object, [dcl.constexpr]/10) */
        if (e.operand().kind() == ExpressionKind::Name) {
            auto variable = e.operand().named().as_variable();
            if (variable && variable->is_constexpr()) {
                member_function_pointer(*variable->initializer(), at, b);
                return;
            }
        }
        bool is_volatile = e.operand().type().is_volatile();
        Value from = accessed_address(e.operand(), b);
        Value function = load_word(from, b, is_volatile);
        Value adjustment = load_adjustment(e.type(), from, is_volatile, b);
        store_word(at, function, b);
        store_adjustment(e.type(), at, adjustment, b);
        return;
    }
    case ExpressionKind::Conversion:
        if (e.conversion() == ConversionKind::NullPointer) {
            discarded(e.operand(), b);
            store_member_function(e.type(), {}, at, b);
            return;
        }
        /* (the Microsoft ABI: from a class whose pointers have another form) */
        if (Type from = e.operand().type();
            has_adjustment(from) != has_adjustment(e.type())) {
            Value whole = b.slot(2 * word_bytes(), word_bytes());
            member_function_pointer(e.operand(), whole, b);
            store_word(at, load_word(whole, b), b);
            store_adjustment(
                e.type(), at,
                b.binary(Binary::Add, load_adjustment(from, whole, false, b),
                         b.integer(vir::Type::I64, conversion_adjustment(e)),
                         true, false),
                b);
            return;
        }
        member_function_pointer(e.operand(), at, b);
        /* [conv.mem]/2: the member in the other class (of a null one adj
           means nothing, and its mark stays) */
        if (int64_t change = conversion_adjustment(e)) {
            if (marks_adjustment())
                change *= 2;
            store_adjustment(
                e.type(), at,
                b.binary(Binary::Add, load_adjustment(e.type(), at, false, b),
                         b.integer(vir::Type::I64, change), true, false),
                b);
        }
        return;
    case ExpressionKind::Comma:
        discarded(e.left(), b);
        member_function_pointer(e.right(), at, b);
        return;
    case ExpressionKind::Await:
        member_function_pointer(await(e, b), at, b);
        return;
    case ExpressionKind::Conditional: {
        Restore<Optional<CommonState>> restore(common, common);
        share_common(e, b);
        ConditionalPaths paths = begin_conditional(e, b);
        for (bool first : {true, false}) {
            member_function_pointer(conditional_arm(e, paths, first, b), at, b);
            end_conditional_arm(paths, first, b);
        }
        return;
    }
    default:
        refuse(e.where(), "expr", "lowering this pointer to member function");
        return;
    }
}

void Lowering::store_member_function(Type type,
                                     const MemberFunctionWords &words, Value at,
                                     FunctionBuilder &b)
{
    if (words.function)
        b.store(pointer_place(at),
                b.symbol_address(words.function->reference()));
    else
        store_word(at, b.integer(vir::Type::I64, words.pointer), b);
    store_adjustment(type, at, b.integer(vir::Type::I64, words.adjustment), b);
}

/* what a conversion between classes adds to the member's place */
int64_t Lowering::conversion_adjustment(Expression e)
{
    if (e.conversion() != ConversionKind::MemberOfBase &&
        e.conversion() != ConversionKind::MemberOfDerived)
        return 0;
    /* (no constant's: by the two classes alone) */
    return context.member_adjustment(
        e.type(), 0,
        *e.operand().type().as_member_pointer()->class_type().as_class());
}

/* [conv.mem]/2 of a pointer to data member: the null member pointer value
   stays the null one */
Value Lowering::converted_data_member(Expression e, FunctionBuilder &b)
{
    Value offset = expression(e.operand(), b);
    int64_t change = conversion_adjustment(e);
    int64_t null = null_data_member(e.operand().type());
    int64_t null_made = null_data_member(e.type());
    if (!change && null == null_made)
        return offset;
    Scalar scalar = data_member_scalar();
    Place slot = {.address = b.slot(8, 8), .scalar = scalar, .align = 8};
    b.store(slot, constant_value(scalar, null_made, b));
    BlockLabel adjust = b.label();
    BlockLabel joined = b.label();
    b.branch_if(
        b.compare(Compare::Ne, offset, constant_value(scalar, null, b), false),
        adjust, joined);
    b.place(adjust);
    b.store(slot, b.binary(Binary::Add, offset,
                           constant_value(scalar, change, b), true, false));
    b.branch(joined);
    b.place(joined);
    return b.load(slot);
}

/* [conv.bool]/1: "null member pointer value is converted to false; any
   other value is converted to true": 0 or 1 */
Value Lowering::member_pointer_test(Expression pointer, FunctionBuilder &b)
{
    if (!points_to_member_function(pointer.type()))
        return b.compare(Compare::Ne, expression(pointer, b),
                         constant_value(data_member_scalar(),
                                        null_data_member(pointer.type()), b),
                         false);
    Value at = expression(pointer, b);
    Value zero = b.integer(vir::Type::I64, 0);
    Value function = load_word(at, b);
    /* (the first virtual function's entry is at offset zero: ARM's ptr is
       0 of it) */
    if (marks_adjustment()) {
        Value virtual_ = b.binary(
            Binary::And, load_word(b.offset(at, int64_t{word_bytes()}), b),
            b.integer(vir::Type::I64, 1), false, false);
        function = b.binary(Binary::Or, function, virtual_, false, false);
    }
    return b.compare(Compare::Ne, function, zero, false);
}

/* [expr.eq]/4: two of one type.  [abi:member-pointers]: two pointers to
   member functions are equal when their ptr are and their adj are, or both
   are null, whose adj means nothing */
Value Lowering::member_pointers_compared(Expression e, FunctionBuilder &b)
{
    Compare compare = Compare::Eq;
    if (e.binary_operator() == BinaryOperator::NotEqual)
        compare = Compare::Ne;
    Value left = expression(e.left(), b);
    Value right = expression(e.right(), b);
    if (!points_to_member_function(e.left().type()))
        return b.compare(compare, left, right, false);
    Value zero = b.integer(vir::Type::I64, 0);
    Value function = load_word(left, b);
    Value same_function =
        b.compare(Compare::Eq, function, load_word(right, b), false);
    Value a = load_adjustment(e.left().type(), left, false, b);
    Value c = load_adjustment(e.right().type(), right, false, b);
    Value null = b.compare(Compare::Eq, function, zero, false);
    if (marks_adjustment()) {
        Value either =
            b.binary(Binary::And, b.binary(Binary::Or, a, c, false, false),
                     b.integer(vir::Type::I64, 1), false, false);
        null =
            b.binary(Binary::And, null,
                     b.compare(Compare::Eq, either, zero, false), false, false);
    }
    Value same = b.binary(Binary::Or, null, b.compare(Compare::Eq, a, c, false),
                          false, false);
    same = b.binary(Binary::And, same_function, same, false, false);
    if (compare == Compare::Eq)
        return same;
    return b.compare(Compare::Eq, same, b.integer(vir::Type::I32, 0), false);
}

/* [expr.mptr.oper]/2: the data member of the object; /4: "the expression
   E1 is sequenced before the expression E2" */
Value Lowering::member_through_pointer(Expression e, FunctionBuilder &b)
{
    Value object = address(e.left(), b);
    Value member = expression(e.right(), b);
    /* (a refusal's stand-in is no offset) */
    if (failed)
        return object;
    return b.offset(object,
                    b.convert(member, data_member_scalar(), Scalar::I64));
}

/* [expr.mptr.oper]/6: the function (object.*pointer)() calls and its
   `this`: the object adjusted, and of a virtual function the entry of its
   virtual table ([class.virtual]/2) */
Value Lowering::member_function_callee(Expression access, Value &object,
                                       FunctionBuilder &b)
{
    object = address(access.left(), b);
    Value pointer = expression(access.right(), b);
    Place plain = pointer_place(pointer);
    if (context.microsoft_layout()) {
        Value called = b.load(plain);
        object = b.offset(
            object, load_adjustment(access.right().type(), pointer, false, b));
        return called;
    }
    Value function = load_word(pointer, b);
    Value adjustment =
        load_adjustment(access.right().type(), pointer, false, b);
    Value one = b.integer(vir::Type::I64, 1);
    Value entry = function;
    Value mark = adjustment;
    if (marks_adjustment()) {
        adjustment = b.binary(Binary::Shr, adjustment, one, true, false);
    } else {
        mark = function;
        entry = b.binary(Binary::Sub, function, one, false, false);
    }
    object = b.offset(object, adjustment);
    Place callee = pointer_place(b.slot(8, 8));
    b.store(callee, b.load(plain));
    BlockLabel virtual_ = b.label();
    BlockLabel joined = b.label();
    Value marked = b.binary(Binary::And, mark, one, false, false);
    b.branch_if(
        b.compare(Compare::Ne, marked, b.integer(vir::Type::I64, 0), false),
        virtual_, joined);
    b.place(virtual_);
    Place function_at =
        pointer_place(b.offset(b.load(pointer_place(object)), entry));
    b.store(callee, b.load(function_at));
    b.branch(joined);
    b.place(joined);
    return b.load(callee);
}

/* [dcl.init]/6: where in an object of `type` at `base` a zero-initialized
   pointer to data member is: its null member pointer value is -1, not
   zero bytes */
void Lowering::null_data_members(Type type, uint64_t base,
                                 OwnedArray<uint64_t> &out) const
{
    if (auto pointer = type.as_member_pointer()) {
        if (!pointer->to_function() && null_data_member(type))
            out.append(base);
        return;
    }
    if (auto array = type.as_array()) {
        auto element = context.layout(array->element());
        auto whole = context.layout(type);
        if (!element || !whole)
            return;
        OwnedArray<uint64_t> of_element;
        null_data_members(array->element(), 0, of_element);
        if (of_element.empty())
            return;
        for (uint64_t at = 0; at < whole->size; at += element->size)
            for (uint64_t place : of_element)
                out.append(base + at + place);
        return;
    }
    auto c = type.as_class();
    if (!c)
        return;
    for (BaseClass direct : c->bases())
        null_data_members(Type::of_class(direct.base), base + direct.offset,
                          out);
    for (Declaration d : c->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        null_data_members(member->type(), base + member->offset(), out);
        /* ([dcl.init]/6.3: of a union, its first member) */
        if (c->key() == ClassKey::Union)
            break;
    }
}

/* the zero-initialized object of `type` at `at`, `size` bytes of its own:
   zero bytes but for its pointers to data members; an empty one's byte may
   be another subobject's */
void Lowering::zero_initialize(Type type, uint64_t size, Value at,
                               FunctionBuilder &b)
{
    if (auto c = type.as_class(); c && c->is_empty())
        return;
    b.fill(at, context.layout(type)->alignment, 0, size);
    null_members_store(type, size, at, b);
}

/* [class.mi]/4: zero_initialize for `c` as a base class subobject by
   Microsoft's ABI: the pointers to its virtual base tables, which the most
   derived object's constructor has stored, stay as they are */
void Lowering::zero_initialize_base(Class c, Value at, FunctionBuilder &b)
{
    OwnedArray<TablePointer> pointers;
    microsoft_tables.base_tables(c, pointers);
    OwnedArray<uint64_t> kept;
    for (const TablePointer &pointer : pointers)
        if (!pointer.in)
            kept.append(pointer.within +
                        pointer.introducer.base_table_pointer());
    kept.append(c.nonvirtual_size());
    std::sort(kept.begin(), kept.end(),
              [](uint64_t x, uint64_t y) { return x < y; });
    uint64_t from = 0;
    for (uint64_t place : kept) {
        if (place > from)
            b.fill(b.offset(at, static_cast<int64_t>(from)), 1, 0,
                   place - from);
        from = place + context.pointer_layout().size;
    }
    null_members_store(Type::of_class(c), c.nonvirtual_size(), at, b);
}

void Lowering::null_members_store(Type type, uint64_t size, Value at,
                                  FunctionBuilder &b)
{
    OwnedArray<uint64_t> nulls;
    null_data_members(type, 0, nulls);
    for (uint64_t place : nulls) {
        /* (a virtual base's, which is not a base class subobject's) */
        if (place >= size)
            continue;
        Scalar scalar = data_member_scalar();
        Place null = {.address = b.offset(at, static_cast<int64_t>(place)),
                      .scalar = scalar,
                      .align = scalar_bytes(scalar)};
        b.store(null, constant_value(scalar, -1, b));
    }
}

/* [basic.start.static]/2: the zero-initialized static object `symbol` of
   `type`: zeros but for its pointers to data members */
void Lowering::zero_contents(Symbol symbol, Type type)
{
    OwnedArray<uint64_t> nulls;
    null_data_members(type, 0, nulls);
    if (nulls.empty())
        return;
    ObjectData data(static_cast<uint32_t>(context.layout(type)->size));
    for (uint64_t place : nulls)
        data.store_integer(static_cast<uint32_t>(place), UINT64_MAX,
                           scalar_bytes(data_member_scalar()));
    back_end.contents(symbol, data);
}

/* the evaluator's value of the pointer to member of `type` an object it
   keeps holds at `bytes` (one of fewer bytes than its value: by number, as
   an address) */
uint64_t Lowering::kept_member_pointer(Type type, const uint8_t *bytes) const
{
    uint64_t size = std::min<uint64_t>(context.layout(type)->size, 8);
    uint64_t held = 0;
    memcpy(&held, bytes, size);
    if (size < 8)
        return context.constant_memory().address_held(held);
    return held;
}

/* the evaluator's constant `value` of pointer to member type `type` at
   `offset` of a static object's `data`, in its representation */
void Lowering::member_pointer_bytes(Type type, uint64_t value, ObjectData &data,
                                    uint32_t offset)
{
    if (!points_to_member_function(type)) {
        data.store_integer(
            offset, static_cast<uint64_t>(data_member_offset(type, value)),
            scalar_bytes(data_member_scalar()));
        return;
    }
    MemberFunctionWords made = member_function_words(type, value);
    data.store_integer(offset, static_cast<uint64_t>(made.pointer),
                       word_bytes());
    if (has_adjustment(type))
        data.store_integer(offset + word_bytes(),
                           static_cast<uint64_t>(made.adjustment),
                           word_bytes());
    if (made.function)
        data.store_address(offset, *made.function);
}

} // namespace cplusplus::sema

} // extern "C++"
