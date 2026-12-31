/*
 * constants.cpp: [basic.start.static]/2 constant initialization: the
 * object of a variable of static storage duration made of the bytes its
 * constant evaluation kept (context/evaluation/memory.h), its addresses
 * relocations; and the values of constant expressions in a function.
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;
import :context;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* where the virtual table pointer of the subobject of class `of` at `offset`
   in a complete object of class `dynamic` points, from its virtual table's
   start */
static int64_t address_point(Class dynamic, Class of, uint64_t offset,
                             int64_t word)
{
    /* [abi:vtable-components]: past the offset to top and the typeinfo
       pointer, unless offsets of virtual bases are before them */
    if (!offset && !dynamic.has_virtual_bases())
        return 2 * word;
    VtableLayout layout({.of = dynamic, .within = dynamic});
    return word * layout.address_point(of, offset);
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
    case Base::Temporary:
        return temporary_symbol(address.number(), at);
    case Base::Label:
        return label_symbol(context.label(address.label()), at);
    case Base::TypeInfo:
        return type_info(context.bound_type(
            context.constant_memory().type_info_of(address.number())));
    case Base::VirtualTable:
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
    if (registry) {
        HackLock hack;
        return registry->temporary_symbol(block, at);
    }
    if (block < kept_objects.size() && kept_objects[block])
        return kept_objects[block];
    /* (made with the object of the variable that extends it) */
    if (auto owner = context.constant_memory().owner(block)) {
        (void)variable_symbol(*context.declaration(*owner).as_variable());
        if (block < kept_objects.size() && kept_objects[block])
            return kept_objects[block];
    }
    /* [ext:clang_source_location]: an object of the unit's own */
    bool location = false;
    for (uint32_t made : context.source_location_blocks)
        location = location || made == block;
    /* [ext:gnu_compound_literals]: ... and an array of namespace scope */
    bool literal = false;
    for (uint32_t made : context.compound_literal_blocks)
        literal = literal || made == block;
    if (!naming && !location && !literal) {
        refuse(at, "class.temporary", "lowering this temporary's address");
        return none_value;
    }
    OwnedBuffer unnamed;
    ObjectLinkage linkage = naming_linkage;
    if (location) {
        print(unnamed.get(), ".L__srcloc.", block);
        linkage = ObjectLinkage::Internal;
    }
    if (literal) {
        print(unnamed.get(), ".compoundliteral.", block);
        linkage = ObjectLinkage::Internal;
    }
    const OwnedBuffer *chosen = &unnamed;
    if (!location && !literal)
        chosen = &temporary_name();
    const OwnedBuffer &name = *chosen;
    ConstantView kept = context.constant_memory().kept(block);
    Type type = context.bound_type(kept.type);
    Symbol symbol = back_end.object(
        name.data(), name.size(), kept.size, context.layout(type)->alignment,
        type.is_const() && !has_mutable_member(type), linkage);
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
    type = type.element_type();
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
    ObjectData data(kept.size);
    OwnedArray<uint8_t> &bytes = data.bytes;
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
            member_pointer_bytes(
                place.type,
                kept_member_pointer(place.type, bytes.data() + place.offset),
                data, place.offset);
            return true;
        }
        bool address =
            place.kind == ValuePlace::Kind::Reference ||
            place.kind == ValuePlace::Kind::VirtualTablePointer ||
            (place.kind == ValuePlace::Kind::Scalar && place.type.as_pointer());
        if (!address)
            return true;
        uint64_t bits =
            context.constant_memory().address_at(bytes.data() + place.offset);
        if (!bits)
            return true;
        memset(bytes.data() + place.offset, 0, word_bytes());
        ConstantAddress pointed = ConstantAddress::from_value(bits);
        if (place.kind == ValuePlace::Kind::VirtualTablePointer) {
            Class dynamic =
                *context.declaration(pointed.declaration()).as_class();
            if (context.microsoft_layout())
                data.store_address(
                    place.offset,
                    *function_table_at(dynamic, pointed.offset()));
            else
                data.store_address(
                    place.offset, vtable_symbol(dynamic),
                    address_point(dynamic, *place.type.as_class(),
                                  pointed.offset(), word_bytes()));
            return true;
        }
        auto target = designated_symbol(pointed, at);
        if (!target)
            return false;
        int64_t addend = pointed.offset();
        data.store_address(place.offset, *target, addend);
        return true;
    };
    uint32_t unions = 0;
    if (!each_value(context, type, 0, copied, unions, false, visit))
        return;
    back_end.contents(symbol, data);
}

/* the addresses among `made`'s bytes by their symbols; false: one has no
   symbol (refused) */
bool Lowering::relocate(const StaticBytes &made,
                        OwnedArray<StoredAddress> &addresses)
{
    for (const StaticBytes::Address &address : made.addresses) {
        auto target = designated_symbol(address.at, address.where);
        if (!target)
            return false;
        addresses.append({.offset = address.offset,
                          .symbol = *target,
                          .addend = address.at.offset() + address.added});
    }
    return true;
}

/* [basic.start.static]/2: "Constant initialization is performed if a
   variable or temporary object with static or thread storage duration is
   constant-initialized"; "If constant initialization is not performed, a
   variable with static storage duration ... is zero-initialized": the
   object of `v`, named `name`, zeros when code is to initialize it */
/* [ext:gnu_zero_length_array] [impl.clang]: the object's bytes, where its
   initializer folds (clang compiles no other); the evaluator holds no
   object larger than its type */
Lowering::StaticInitialization
Lowering::flexible_object(Variable v, const OwnedBuffer &name,
                          ObjectLayout layout, ObjectLinkage linkage,
                          Expression initializer)
{
    StaticBytes folded;
    if (!conditions.static_data(initializer, v.type(), folded)) {
        context.not_yet(v.where(), "ext:gnu_zero_length_array",
                        "a flexible array member's elements that are not "
                        "constants");
        return StaticInitialization::Refused;
    }
    /* (the symbol first: the object may hold its own address) */
    symbols[v.index()] = back_end.object(name.data(), name.size(), layout.size,
                                         layout.alignment, false, linkage);
    OwnedArray<StoredAddress> addresses;
    if (!relocate(folded, addresses))
        return StaticInitialization::Refused;
    objects_named(initializer);
    back_end.contents(*symbols[v.index()],
                      {folded.bytes.data(), folded.bytes.size()},
                      {addresses.data(), addresses.size()});
    return StaticInitialization::Constant;
}

Lowering::StaticInitialization Lowering::static_object(Variable v,
                                                       const OwnedBuffer &name,
                                                       ObjectLinkage linkage)
{
    Type type = v.type();
    ObjectLayout layout = context.pointer_layout();
    Optional<Scalar> scalar = scalar_of(type);
    if (!type.as_reference()) {
        auto laid_out = context.layout(type);
        if (!laid_out) {
            context.not_yet(v.where(), "basic.start.static",
                            "lowering a variable of this type");
            return StaticInitialization::Refused;
        }
        layout = *laid_out;
    }
    /* [ext:gnu_zero_length_array]: the elements of a flexible array member
       make the object larger than its type */
    if (auto initializer = v.initializer())
        if (auto extent = context.flexible_extent(type, *initializer)) {
            layout.size = std::max(layout.size, *extent);
            return flexible_object(v, name, layout, linkage, *initializer);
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
    /* (a pointer that is a number) */
    StaticBytes folded;
    if (initializer && scalar && *scalar == Scalar::Ptr && !type.as_reference())
        if (conditions.static_data(*initializer, type, folded) &&
            folded.addresses.empty()) {
            uint64_t number = 0;
            memcpy(&number, folded.bytes.data(), folded.bytes.size());
            symbols[v.index()] = back_end.defined_object(
                name.data(), name.size(), *scalar, static_cast<int64_t>(number),
                type.is_const(), linkage);
            objects_named(*initializer);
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
            /* [impl.clang]: data, too, when it folds */
            if (!type.as_reference() &&
                conditions.static_data(*initializer, type, folded)) {
                if (scalar && *scalar != Scalar::Ptr &&
                    folded.addresses.empty()) {
                    objects_named(*initializer);
                    uint64_t bits = 0;
                    memcpy(&bits, folded.bytes.data(), folded.bytes.size());
                    int64_t known = held_value(type, bits);
                    symbols[v.index()] = back_end.defined_object(
                        name.data(), name.size(), *scalar, known,
                        type.is_const(), linkage);
                    if (type.is_const() && !type.is_volatile())
                        late_constants.append({.of = v, .value = known});
                    return StaticInitialization::Constant;
                }
                /* (the symbol first: an integer, too, may hold its own
                   address, or that of an object that holds this one's) */
                symbols[v.index()] =
                    back_end.object(name.data(), name.size(), layout.size,
                                    layout.alignment, false, linkage);
                OwnedArray<StoredAddress> addresses;
                if (!relocate(folded, addresses))
                    return StaticInitialization::Refused;
                objects_named(*initializer);
                back_end.contents(*symbols[v.index()],
                                  {folded.bytes.data(), folded.bytes.size()},
                                  {addresses.data(), addresses.size()});
                return StaticInitialization::Constant;
            }
            symbols[v.index()] =
                back_end.object(name.data(), name.size(), layout.size,
                                layout.alignment, false, linkage);
            zero_contents(*symbols[v.index()], type);
            return StaticInitialization::Dynamic;
        }
    }
    if (scalar && *scalar != Scalar::Ptr &&
        !(initializer &&
          is_held_in_object(type.atomic_value().representation()))) {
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
    /* (a _Float16 or __bf16 is no scalar of VIR's: its two bytes) */
    if (is_half(wide_kind(type))) {
        std::array<uint8_t, 2> bytes{};
        uint16_t bits = context.half_storage(
            v.constant_value(), type.atomic_value().representation());
        memcpy(bytes.data(), &bits, sizeof bits);
        back_end.contents(symbol, {bytes.data(), bytes.size()}, {});
        return StaticInitialization::Constant;
    }
    if (type.as_member_pointer()) {
        auto size = static_cast<uint32_t>(context.layout(type)->size);
        ObjectData data(size);
        member_pointer_bytes(type, v.constant_value(), data, 0);
        back_end.contents(symbol, data);
        return StaticInitialization::Constant;
    }
    Restore<Optional<const OwnedBuffer &>> named(naming);
    Restore<uint32_t> counted(naming_count, 0);
    naming = name;
    Restore<ObjectLinkage> linked(naming_linkage, ObjectLinkage::Internal);
    if (linkage == ObjectLinkage::Vague)
        naming_linkage = linkage;
    if (type.atomic_value().as_class() || type.as_array() || type.as_vector() ||
        type.atomic_value().as_complex() ||
        is_held_in_object(type.atomic_value().representation())) {
        contents(
            symbol,
            context.constant_memory().kept(static_cast<uint32_t>(v.constant_value())),
            v.where());
        return StaticInitialization::Constant;
    }
    ConstantAddress address = ConstantAddress::from_value(v.constant_value());
    if (address.is_null())
        return StaticInitialization::Constant;
    auto target = designated_symbol(address, v.where());
    if (!target)
        return StaticInitialization::Refused;
    ObjectData data(word_bytes());
    data.store_address(0, *target, address.offset());
    back_end.contents(symbol, data);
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

/* the read-only object of this unit that holds the kept object `block` */
Symbol Lowering::constant_object(uint32_t block, uint32_t alignment,
                                 Location at)
{
    if (registry) {
        HackLock hack;
        return registry->constant_object(block, alignment, at);
    }
    while (copied_objects.size() <= block)
        copied_objects.append(none_value);
    if (auto made = copied_objects[block])
        return *made;
    ConstantView kept = context.constant_memory().kept(block);
    /* (the assembler's local prefix: no symbol of the object file) */
    OwnedBuffer name;
    print(name.get(), ".L__const.", copied_count++);
    Symbol made = back_end.object(name.data(), name.size(), kept.size,
                                  alignment, true, ObjectLinkage::Internal);
    copied_objects[block] = made;
    contents(made, kept, at);
    return made;
}

/* -fmerge-all-constants, as clang does it: whether an object of automatic
   storage duration and of `type` may be a read-only one: a class or an array,
   const and without mutable members */
bool Lowering::is_mergeable(Type type)
{
    if (!back_end.merges_constants() || (!type.as_class() && !type.as_array()))
        return false;
    Type element = type.element_type();
    if (auto c = element.as_class(); c && c->has_nontrivial_destructor())
        return false;
    return !type.is_variably_sized() && element.is_const() &&
           !element.is_volatile() && !has_mutable_member(type);
}

/* ... the object that stands for it, when `initializer` folds */
Optional<Symbol> Lowering::merged_constant(Type type, Expression initializer)
{
    if (registry) {
        HackLock hack;
        return registry->merged_constant(type, initializer);
    }
    if (!is_mergeable(type))
        return none_value;
    StaticBytes folded;
    if (!conditions.static_data(initializer, type, folded))
        return none_value;
    OwnedArray<StoredAddress> addresses;
    if (!relocate(folded, addresses))
        return none_value;
    objects_named(initializer);
    OwnedBuffer name;
    print(name.get(), ".L__merged.", merged_constants++);
    Symbol made = back_end.object(name.data(), name.size(), folded.bytes.size(),
                                  context.layout(type)->alignment, true,
                                  ObjectLinkage::Internal);
    back_end.contents(made, {folded.bytes.data(), folded.bytes.size()},
                      {addresses.data(), addresses.size()});
    return made;
}

/* the object of class or array type at `to` given the first `size` bytes of
   the kept object `block`: a copy of a read-only one of this unit */
void Lowering::copy_constant(uint32_t block, Value to, Location at,
                             FunctionBuilder &b, uint64_t size)
{
    ConstantView kept = context.constant_memory().kept(block);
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
    b.copy(to, alignment,
           b.symbol_address(constant_object(block, alignment, at).reference()),
           alignment, size);
}

} // namespace cplusplus::sema

} // extern "C++"
