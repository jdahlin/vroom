/*
 * constants.cpp: [basic.start.static]/2 constant initialization: the
 * object of a variable of static storage duration made of the bytes its
 * constant evaluation kept (context/evaluation/memory.h), its addresses
 * relocations; and the values of constant expressions in a function.
 */
#include "frontend/cplusplus/print.h"
#include "lowering.h"
#include "mangling.h"
#include "../context/expression-nodes.h"

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* where the virtual table pointer of the subobject of class `of` at `offset`
   in a complete object of class `dynamic` points, from its virtual table's
   start */
static int64_t address_point(Class dynamic, Class of, uint64_t offset)
{
    /* [abi:vtable-components]: past the offset to top and the typeinfo
       pointer, unless offsets of virtual bases are before them */
    if (!offset && !dynamic.has_virtual_bases())
        return 16;
    VtableLayout layout({.of = dynamic, .within = dynamic});
    return int64_t{8} * layout.address_point(of, offset);
}

/* the symbol of what an address designates, none (refused at `at`) of
   what has none */
Optional<Symbol> Lowering::designated_symbol(ConstantAddress address,
                                             Location at)
{
    using Base = ConstantAddress::Base;
    switch (address.base()) {
    case Base::Variable: {
        Variable v = *context.declaration(address.declaration()).as_variable();
        if (auto symbol = variable_symbol(v))
            return symbol;
        break;
    }
    case Base::Function:
        return function_symbol(
            *context.declaration(address.declaration()).as_function());
    case Base::StringLiteral:
        return string_symbol(context.expression(address.string()));
    case Base::VirtualTable:
        return vtable_symbol(
            *context.declaration(address.declaration()).as_class());
    case Base::Temporary:
        return temporary_symbol(address.number(), at);
    case Base::Label:
        return label_symbol(context.label(address.label()), at);
    case Base::Null:
    case Base::Object:
        break;
    }
    refuse(at, "expr.const", "lowering this address constant");
    return none_value;
}

/* [class.temporary]/6: the object of a temporary a static reference
   extends, a static object of its own.  [abi:mangling-special-temporaries]: "GR
   <object name> [<seq-id>] _" (local to the unit, as clang's of a variable
   of external linkage) */
Optional<Symbol> Lowering::temporary_symbol(uint32_t block, Location at)
{
    if (block < kept_objects.size() && kept_objects[block])
        return kept_objects[block];
    /* (made with the object of the variable that extends it) */
    if (auto owner = context.constants.owner(block)) {
        (void)variable_symbol(*context.declaration(*owner).as_variable());
        if (block < kept_objects.size() && kept_objects[block])
            return kept_objects[block];
    }
    if (!naming) {
        refuse(at, "class.temporary", "lowering this temporary's address");
        return none_value;
    }
    const OwnedBuffer &name = temporary_name();
    ConstantView kept = context.constants.kept(block);
    Type type = context.bound_type(kept.type);
    Symbol symbol = back_end.object(
        name.data(), name.size(), kept.size, context.layout(type)->alignment,
        type.is_const() && !has_mutable_member(type), naming_linkage);
    while (kept_objects.size() <= block)
        kept_objects.append(none_value);
    kept_objects[block] = symbol;
    contents(symbol, kept, at);
    return symbol;
}

/* [dcl.type.cv]/4: "Except that any class member declared mutable can be
   modified during its lifetime": an object with one is not read-only */
bool Lowering::has_mutable_member(Type type) const
{
    while (auto array = type.as_array())
        type = array->element();
    auto c = type.as_class();
    if (!c)
        return false;
    bool found = false;
    for (BaseClass base : c->bases())
        found = found || has_mutable_member(Type::of_class(base.base));
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            found = found || member->is_mutable() ||
                    has_mutable_member(member->type());
    return found;
}

/* the object `symbol` given a kept object's bytes ([dcl.init]/6: padding
   zero, as constant evaluation keeps it) */
void Lowering::contents(Symbol symbol, ConstantView kept, Location at)
{
    OwnedArray<uint8_t> bytes;
    OwnedArray<cc::RawRelocation> relocations;
    bytes.resize(kept.size);
    if (kept.size)
        memcpy(bytes.data(), kept.bytes, kept.size);
    Type type = context.bound_type(kept.type);
    /* (the unions' members: a symbol made may keep another object, which
       moves the view's memory) */
    OwnedArray<uint16_t> active;
    active.resize(kept.unions);
    if (kept.unions)
        memcpy(active.data(), kept.active, kept.unions * sizeof(uint16_t));
    ConstantView copied = kept;
    copied.bytes = bytes.data();
    copied.active = active.data();
    auto visit = [&](const ValuePlace &place) {
        if (place.kind == ValuePlace::Kind::Scalar &&
            place.type.as_member_pointer()) {
            member_pointer_bytes(place.type, bytes.data(), place.offset,
                                 relocations);
            return true;
        }
        bool address =
            place.kind == ValuePlace::Kind::Reference ||
            place.kind == ValuePlace::Kind::VirtualTablePointer ||
            (place.kind == ValuePlace::Kind::Scalar && place.type.as_pointer());
        if (!address)
            return true;
        uint64_t bits = 0;
        memcpy(&bits, bytes.data() + place.offset, sizeof bits);
        if (!bits)
            return true;
        memset(bytes.data() + place.offset, 0, sizeof bits);
        ConstantAddress pointed = ConstantAddress::from_value(bits);
        auto target = designated_symbol(pointed, at);
        if (!target)
            return false;
        int64_t addend = pointed.offset();
        if (place.kind == ValuePlace::Kind::VirtualTablePointer)
            addend = address_point(
                *context.declaration(pointed.declaration()).as_class(),
                *place.type.as_class(), pointed.offset());
        relocations.append({.offset = place.offset,
                            .reference = target->reference(),
                            .addend = addend,
                            .size = 8,
                            .image_relative = false});
        return true;
    };
    uint32_t unions = 0;
    if (!each_value(context, type, 0, copied, unions, false, visit))
        return;
    back_end.contents(symbol, bytes.data(), bytes.size(),
                      CheckedSpan<const cc::RawRelocation>(relocations.data(),
                                                           relocations.size()));
}

/* [impl.clang]: the number an integer is, or a pointer to no object (one
   made of an integer, or into an object at null, offsetof's idiom): what
   clang folds though no constant expression ([expr.const]/5.15) */
Optional<int64_t> Lowering::folded_number(Expression e)
{
    bool pointer = static_cast<bool>(e.type().as_pointer());
    if (e.is_prvalue() && !pointer)
        if (auto known = decided(e))
            return known;
    switch (e.kind()) {
    case ExpressionKind::Conversion: {
        Expression operand = e.operand();
        switch (e.conversion()) {
        case ConversionKind::NullPointer:
            /* ([conv.ptr]/1: a call that returns std::nullptr_t is made) */
            if (!folded_number(operand))
                return none_value;
            return 0;
        case ConversionKind::Identity:
        case ConversionKind::Qualification:
        case ConversionKind::Pointer:
        case ConversionKind::PointerFromVoid:
        case ConversionKind::PointerToVoid:
            return folded_number(operand);
        case ConversionKind::Integral:
        case ConversionKind::IntegralToPointer:
        case ConversionKind::PointerToIntegral:
            break;
        default:
            return none_value;
        }
        auto number = folded_number(operand);
        if (!number)
            return none_value;
        /* (a pointer is as wide as unsigned long long) */
        FundamentalType from = FundamentalType::UnsignedLongLongInt;
        FundamentalType to = FundamentalType::UnsignedLongLongInt;
        if (!operand.type().as_pointer())
            from = operand.type().representation();
        if (!pointer)
            to = e.type().representation();
        return static_cast<int64_t>(
            context.converted_value(static_cast<uint64_t>(*number), from, to)
                .value);
    }
    case ExpressionKind::AddressOf:
        return folded_place(e.operand());
    case ExpressionKind::Binary:
        return folded_arithmetic(e);
    default:
        return none_value;
    }
}

/* ... the number the address of the glvalue `e` is */
Optional<int64_t> Lowering::folded_place(Expression e)
{
    if (e.kind() == ExpressionKind::Indirection)
        return folded_number(e.operand());
    if (e.kind() != ExpressionKind::Member)
        return none_value;
    DataMember member = e.accessed_member();
    if (member.bit_width())
        return none_value;
    Optional<int64_t> object;
    if (e.object().type().as_pointer())
        object = folded_number(e.object());
    else
        object = folded_place(e.object());
    if (!object)
        return none_value;
    return *object + static_cast<int64_t>(member.offset());
}

/* ... a sum or difference of such numbers, pointers counting elements */
Optional<int64_t> Lowering::folded_arithmetic(Expression e)
{
    BinaryOperator op = e.binary_operator();
    if (op != BinaryOperator::Add && op != BinaryOperator::Subtract)
        return none_value;
    auto left = folded_number(e.left());
    if (!left)
        return none_value;
    auto right = folded_number(e.right());
    if (!right)
        return none_value;
    auto x = e.left().type().unqualified().as_pointer();
    auto y = e.right().type().unqualified().as_pointer();
    int64_t size = 1;
    if (x || y) {
        auto pointer = x;
        if (!pointer)
            pointer = y;
        auto layout = context.layout(pointer->pointee());
        if (!layout || !layout->size)
            return none_value;
        size = static_cast<int64_t>(layout->size);
    }
    if (x && y)
        return (*left - *right) / size;
    int64_t a = *left;
    int64_t b = *right;
    if (x)
        b *= size;
    if (y)
        a *= size;
    int64_t made = a + b;
    if (op == BinaryOperator::Subtract)
        made = a - b;
    if (e.type().as_pointer())
        return made;
    return static_cast<int64_t>(
        context
            .converted_value(static_cast<uint64_t>(made),
                             FundamentalType::UnsignedLongLongInt,
                             e.type().representation())
            .value);
}

/* [impl.clang]: the object of an aggregate no constant expression
   initializes, when every element folds: `type`'s bytes at `offset` of
   `made`, and the addresses among them; false: the code initializes it */
bool Lowering::fold_static(Expression e, Type type, uint64_t offset,
                           StaticBytes &made)
{
    if (e.kind() == ExpressionKind::ValueInitialize)
        return is_zero_initializer(e);
    if (auto array = type.as_array()) {
        if (e.kind() != ExpressionKind::Aggregate || !e.argument_count())
            return false;
        auto layout = context.layout(array->element());
        uint32_t given = e.argument_count();
        for (uint64_t i = 0; i < array->bound(); i++) {
            Expression element = e.argument(
                static_cast<uint32_t>(std::min<uint64_t>(i, given - 1)));
            /* (the elements past the initializers, of zeros, are there) */
            if (i >= given && is_zero_initializer(element))
                break;
            if (!fold_static(element, array->element(),
                             offset + i * layout->size, made))
                return false;
        }
        return true;
    }
    if (auto c = type.as_class()) {
        if (e.kind() != ExpressionKind::Aggregate ||
            c->key() == ClassKey::Union || !c->bases().empty())
            return false;
        uint32_t i = 0;
        for (Declaration d : c->members()) {
            auto member = d.as_data_member();
            if (!member || (member->bit_width() && member->name() == Name(0)))
                continue;
            if (i == e.argument_count())
                break;
            Expression element = e.argument(i++);
            uint64_t at = offset + member->offset();
            if (!member->bit_width()) {
                if (!fold_static(element, member->type(), at, made))
                    return false;
                continue;
            }
            auto number = folded_number(element);
            if (!number)
                return false;
            auto bits = static_cast<uint64_t>(*number);
            for (uint32_t k = 0; k < member->bit_width(); k++) {
                uint64_t bit = member->bit_shift() + uint64_t{k};
                made.bytes[at + bit / 8] |=
                    static_cast<uint8_t>((bits >> k & 1) << bit % 8);
            }
        }
        return true;
    }
    auto scalar = scalar_of(type);
    if (!scalar || type.as_member_pointer())
        return false;
    uint32_t size = scalar_bytes(*scalar);
    /* an address: a pointer's, or one converted to an integer as wide */
    Expression address = e;
    while (address.kind() == ExpressionKind::Conversion &&
           (address.conversion() == ConversionKind::Integral ||
            address.conversion() == ConversionKind::PointerToIntegral ||
            address.conversion() == ConversionKind::Identity) &&
           size == 8)
        address = address.operand();
    if (address.type().as_pointer()) {
        EvaluationResult result = conditions.evaluate_condition(address);
        if (result.status == EvaluationStatus::Value) {
            ConstantAddress pointed = ConstantAddress::from_value(result.value);
            if (pointed.is_null())
                return true;
            if (pointed.base() == ConstantAddress::Base::Object)
                return false;
            auto target = designated_symbol(pointed, address.where());
            if (!target)
                return false;
            made.relocations.append({.offset = static_cast<uint32_t>(offset),
                                     .reference = target->reference(),
                                     .addend = pointed.offset(),
                                     .size = 8,
                                     .image_relative = false});
            return true;
        }
    }
    auto number = folded_number(e);
    if (!number)
        return false;
    int64_t held = *number;
    memcpy(made.bytes.data() + offset, &held, size);
    return true;
}

/* [impl.clang]: a constant address converted to an integer as wide
   ([expr.reinterpret.cast]/4) is data, a relocation, though no constant
   expression */
bool Lowering::address_number(Variable v, Expression e, const OwnedBuffer &name,
                              ObjectLinkage linkage)
{
    while (e.kind() == ExpressionKind::Conversion &&
           (e.conversion() == ConversionKind::Integral ||
            e.conversion() == ConversionKind::Identity) &&
           context.layout(e.type())->size == 8)
        e = e.operand();
    if (e.kind() != ExpressionKind::Conversion ||
        e.conversion() != ConversionKind::PointerToIntegral ||
        context.layout(e.type())->size != 8 ||
        context.layout(v.type())->size != 8)
        return false;
    EvaluationResult result = initialization.evaluate(e.operand());
    if (result.status != EvaluationStatus::Value)
        return false;
    ConstantAddress address = ConstantAddress::from_value(result.value);
    if (address.is_null() || address.base() == ConstantAddress::Base::Object)
        return false;
    auto target = designated_symbol(address, e.where());
    if (!target)
        return false;
    cc::RawRelocation relocation{.offset = 0,
                                 .reference = target->reference(),
                                 .addend = address.offset(),
                                 .size = 8,
                                 .image_relative = false};
    std::array<uint8_t, 8> bytes{};
    symbols[v.index()] =
        back_end.object(name.data(), name.size(), 8, 8, false, linkage);
    back_end.contents(*symbols[v.index()], bytes.data(), bytes.size(),
                      CheckedSpan<const cc::RawRelocation>(&relocation, 1));
    return true;
}

/* [basic.start.static]/2: "Constant initialization is performed if a
   variable or temporary object with static or thread storage duration is
   constant-initialized"; "If constant initialization is not performed, a
   variable with static storage duration ... is zero-initialized": the
   object of `v`, named `name`, zeros when code is to initialize it */
Lowering::StaticInitialization Lowering::static_object(Variable v,
                                                       const OwnedBuffer &name,
                                                       ObjectLinkage linkage)
{
    Type type = v.type();
    ObjectLayout layout = context.pointer_layout();
    Optional<Scalar> scalar = scalar_of(type);
    if (!type.as_reference() && !scalar) {
        auto laid_out = context.layout(type);
        if (!laid_out) {
            context.not_yet(v.where(), "basic.start.static",
                            "lowering a variable of this type");
            return StaticInitialization::Refused;
        }
        layout = *laid_out;
    }
    /* (the value the code would compute, of what is no constant expression
       too: clang folds it) */
    if (auto initializer = v.initializer();
        initializer && scalar && *scalar != Scalar::Ptr)
        if (auto known = constant(*initializer)) {
            symbols[v.index()] =
                back_end.defined_object(name.data(), name.size(), *scalar,
                                        *known, type.is_const(), linkage);
            return StaticInitialization::Constant;
        }
    auto initializer = v.initializer();
    if (initializer && scalar && *scalar == Scalar::Ptr && !type.as_reference())
        if (auto number = folded_number(*initializer)) {
            symbols[v.index()] =
                back_end.defined_object(name.data(), name.size(), *scalar,
                                        *number, type.is_const(), linkage);
            return StaticInitialization::Constant;
        }
    /* [dcl.init]/7: (an array of) a class whose default constructor is
       not trivial; one that leaves a member without a value is no constant
       initialization, though the storage is zeros ([impl.clang]) */
    bool by_default = !initializer && v.is_defined() &&
                      !trivially_default_constructible(type);
    if (by_default)
        initializer =
            Expression(new (context) ValueInitialized(v.where(), type));
    /* (zeros need no evaluation, of an array of any size) */
    if (initializer && !scalar && is_zero_initializer(*initializer))
        initializer = none_value;
    if (initializer && v.constant_state() != ConstantState::Constant) {
        EvaluationResult result =
            initialization.initialize_variable(v, *initializer, by_default);
        if (result.status == EvaluationStatus::Unsupported) {
            context.not_yet(result.unsupported_at.value_or(v.where()),
                            result.subclause, result.what);
            return StaticInitialization::Refused;
        }
        if (result.status == EvaluationStatus::NotConstant) {
            if (v.is_constexpr()) {
                context.not_yet(v.where(), "basic.start.static",
                                "lowering this constexpr variable's object");
                return StaticInitialization::Refused;
            }
            if (scalar && *scalar != Scalar::Ptr) {
                /* [impl.clang]: data, too, when it is constant to an
                   evaluation that is not manifestly one ([meta.const.eval]) */
                if (auto known = folded_number(*initializer)) {
                    symbols[v.index()] = back_end.defined_object(
                        name.data(), name.size(), *scalar, *known,
                        type.is_const(), linkage);
                    if (type.is_const() && !type.is_volatile())
                        late_constants.append({.of = v, .value = *known});
                    return StaticInitialization::Constant;
                }
                if (address_number(v, *initializer, name, linkage))
                    return StaticInitialization::Constant;
            }
            symbols[v.index()] =
                back_end.object(name.data(), name.size(), layout.size,
                                layout.alignment, false, linkage);
            if (!scalar && !type.as_reference()) {
                StaticBytes made;
                made.bytes.resize(layout.size);
                memset(made.bytes.data(), 0, layout.size);
                if (fold_static(*initializer, type, 0, made)) {
                    back_end.contents(
                        *symbols[v.index()], made.bytes.data(),
                        made.bytes.size(),
                        CheckedSpan<const cc::RawRelocation>(
                            made.relocations.data(), made.relocations.size()));
                    return StaticInitialization::Constant;
                }
            }
            zero_contents(*symbols[v.index()], type);
            return StaticInitialization::Dynamic;
        }
    }
    if (scalar && *scalar != Scalar::Ptr) {
        int64_t value = zero_value(type);
        if (initializer)
            value = held_value(type, v.constant_value());
        symbols[v.index()] = back_end.defined_object(
            name.data(), name.size(), *scalar, value, type.is_const(), linkage);
        return StaticInitialization::Constant;
    }
    /* (the symbol first: the object may hold its own address) */
    Symbol symbol = back_end.object(
        name.data(), name.size(), layout.size, layout.alignment,
        type.as_reference() || (type.is_const() && !has_mutable_member(type) &&
                                trivially_destructible(type)),
        linkage);
    symbols[v.index()] = symbol;
    if (!initializer) {
        zero_contents(symbol, type);
        return StaticInitialization::Constant;
    }
    if (type.as_member_pointer()) {
        std::array<uint8_t, 16> bytes{};
        OwnedArray<cc::RawRelocation> relocations;
        uint64_t member = v.constant_value();
        memcpy(bytes.data(), &member, sizeof member);
        member_pointer_bytes(type, bytes.data(), 0, relocations);
        back_end.contents(symbol, bytes.data(), bytes.size(),
                          CheckedSpan<const cc::RawRelocation>(
                              relocations.data(), relocations.size()));
        return StaticInitialization::Constant;
    }
    Restore<Optional<const OwnedBuffer &>> named(naming);
    Restore<uint32_t> counted(naming_count, 0);
    naming = name;
    Restore<ObjectLinkage> linked(naming_linkage, ObjectLinkage::Internal);
    if (linkage == ObjectLinkage::Vague)
        naming_linkage = linkage;
    if (type.as_class() || type.as_array() || type.as_vector() ||
        is_wide(type)) {
        contents(
            symbol,
            context.constants.kept(static_cast<uint32_t>(v.constant_value())),
            v.where());
        return StaticInitialization::Constant;
    }
    ConstantAddress address = ConstantAddress::from_value(v.constant_value());
    if (address.is_null())
        return StaticInitialization::Constant;
    auto target = designated_symbol(address, v.where());
    if (!target)
        return StaticInitialization::Refused;
    cc::RawRelocation relocation{.offset = 0,
                                 .reference = target->reference(),
                                 .addend = address.offset(),
                                 .size = 8,
                                 .image_relative = false};
    std::array<uint8_t, 8> bytes{};
    back_end.contents(symbol, bytes.data(), bytes.size(),
                      CheckedSpan<const cc::RawRelocation>(&relocation, 1));
    return StaticInitialization::Constant;
}

/* the value of a constant expression of pointer type, or the address a
   constant glvalue designates */
Value Lowering::address_value(uint64_t bits, Location at, FunctionBuilder &b)
{
    ConstantAddress address = ConstantAddress::from_value(bits);
    if (address.is_null())
        return b.integer(vir::Type::Ptr, 0);
    auto symbol = designated_symbol(address, at);
    if (!symbol)
        return b.integer(vir::Type::Ptr, 0);
    Value base = b.symbol_address(symbol->reference());
    if (!address.offset())
        return base;
    return b.offset(base, address.offset());
}

/* the object of class or array type at `to` given the first `size` bytes of
   the kept object `block`: a copy of a read-only one of this unit */
void Lowering::copy_constant(uint32_t block, Value to, Location at,
                             FunctionBuilder &b, uint64_t size)
{
    ConstantView kept = context.constants.kept(block);
    Type type = context.bound_type(kept.type);
    if (auto c = type.as_class(); c && c->is_empty())
        return;
    uint32_t alignment = context.layout(type)->alignment;
    OwnedArray<uint64_t> null_members;
    null_data_members(type, 0, null_members);
    bool zero = null_members.empty();
    for (uint32_t i = 0; i < size; i++)
        zero = zero && kept.bytes[i] == 0;
    if (zero) {
        b.fill(to, alignment, 0, size);
        return;
    }
    while (copied_objects.size() <= block)
        copied_objects.append(none_value);
    if (!copied_objects[block]) {
        /* (the assembler's local prefix: no symbol of the object file) */
        OwnedBuffer name;
        print(name.get(), ".L__const.", block);
        Symbol made = back_end.object(name.data(), name.size(), kept.size,
                                      alignment, true, ObjectLinkage::Internal);
        copied_objects[block] = made;
        contents(made, kept, at);
    }
    b.copy(to, alignment, b.symbol_address(copied_objects[block]->reference()),
           alignment, size);
}

} // namespace cplusplus::sema2
