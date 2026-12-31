/*
 * type-information.cpp: [expr.typeid] and [expr.dynamic.cast] in VIR, and
 * the std::type_info objects of the types that are no classes
 * ([abi:rtti-layout]; a class's is virtual-tables.cpp's).  Ported from
 * emit/typeinfo.cpp and vir-build/conversions.cpp.
 */
module;

#include <array>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [abi:rtti-emission]: the run-time library has the objects of the
   fundamental types, and of the pointers to them and to them const */
static bool in_the_runtime_library(Type type)
{
    Type named = type;
    if (auto pointer = type.as_pointer()) {
        named = pointer->pointee();
        if (named.is_volatile())
            return false;
    }
    /* [impl.clang]: __bf16's and a _BitInt's are each unit's own */
    return named.fundamental_type() != FundamentalType::None &&
           named.fundamental_type() != FundamentalType::Bfloat16 &&
           !is_bit_int(named.fundamental_type());
}

/* [abi:rtti-layout]: whether the type names an incomplete class: its
   object is this unit's alone, another's may differ */
static bool names_incomplete_class(Type type)
{
    while (true) {
        if (auto pointer = type.as_pointer()) {
            type = pointer->pointee();
        } else if (auto member = type.as_member_pointer()) {
            if (names_incomplete_class(member->class_type()))
                return true;
            type = member->member_type();
        } else {
            return type.as_class() && !type.is_complete();
        }
    }
}

Symbol Lowering::type_info(Type type)
{
    if (registry) {
        HackLock hack;
        return registry->type_info(type);
    }
    type = context.unqualified(type);
    auto c = type.as_class();
    if (c && context.microsoft_layout()) {
        if (!symbols_of(*c).typeinfo)
            symbols_of(*c).typeinfo = type_descriptor(type);
        return *symbols_of(*c).typeinfo;
    }
    if (c && type.is_complete()) {
        context.uses_defined(*c);
        return typeinfo_symbol(*c);
    }
    for (const TypeInfoSymbol &made : type_infos)
        if (made.type == type)
            return made.symbol;
    Symbol made;
    if (context.microsoft_layout()) {
        made = type_descriptor(type);
    } else if (in_the_runtime_library(type)) {
        OwnedBuffer name;
        TypeInfoName(context, type).symbol(itanium::Terminal::TITypeinfo, name);
        made = back_end.declared_bytes(name.data(), name.size(),
                                       2 * word_bytes(), word_bytes());
    } else if (type.as_pointer() || type.as_member_pointer()) {
        auto member = type.as_member_pointer();
        Type pointee = type;
        if (member)
            pointee = member->member_type();
        else
            pointee = type.as_pointer()->pointee();
        Type described = context.unqualified(pointee);
        /* __pbase_type_info's masks: 1 const, 2 volatile, 4 restrict, 8 a
           pointer to an incomplete class (through any depth), 16 a member of
           an incomplete class, 64 noexcept */
        uint32_t flags = 0;
        if (pointee.is_const())
            flags |= 1;
        if (pointee.is_volatile())
            flags |= 2;
        if (names_incomplete_class(pointee))
            flags |= 8;
        if (member && names_incomplete_class(member->class_type()))
            flags |= 16;
        /* [abi:rtti-layout]: a noexcept function type is described by the
           flag, the pointee's object is the plain function type's */
        if (auto function = pointee.as_function_type();
            function && function->is_noexcept()) {
            flags |= 64;
            described =
                context.pointer_to_throwing(*function).as_pointer()->pointee();
        }
        Symbol inner = type_info(described);
        const char *kind = "_ZTVN10__cxxabiv119__pointer_type_infoE";
        Optional<Symbol> member_of;
        if (member) {
            kind = "_ZTVN10__cxxabiv129__pointer_to_member_type_infoE";
            member_of = type_info(member->class_type());
        }
        made = type_info_object(type, kind, flags, inner, member_of,
                                names_incomplete_class(type));
    } else {
        const char *kind = "_ZTVN10__cxxabiv117__class_type_infoE";
        if (type.as_enumeration())
            kind = "_ZTVN10__cxxabiv116__enum_type_infoE";
        else if (type.as_array())
            kind = "_ZTVN10__cxxabiv117__array_type_infoE";
        else if (type.as_function_type())
            kind = "_ZTVN10__cxxabiv120__function_type_infoE";
        else if (type.fundamental_type() != FundamentalType::None ||
                 type.as_complex())
            kind = "_ZTVN10__cxxabiv123__fundamental_type_infoE";
        made = type_info_object(type, kind, 0, none_value, none_value,
                                names_incomplete_class(type));
    }
    type_infos.append({.type = type, .symbol = made});
    return made;
}

/*
 * [abi:rtti]: "The C++ runtime library ... defines the type_info objects of
 * the fundamental types and of pointers (and pointers to const) to them";
 * [impl.clang] the translation unit that defines the key function of
 * __cxxabiv1::__fundamental_type_info (its destructor) emits them, strong
 * and with the default visibility: _ZTI T, _ZTS T for T, PT and PKT, by
 * the types' Itanium codes (clang's EmitFundamentalRTTIDescriptors).
 */
void Lowering::fundamental_type_infos()
{
    static constexpr std::array<const char *, 25> codes = {
        {"Dn", "v", "b", "w", "c",  "a", "h", "s", "t", "i",  "j",  "l", "m",
         "x",  "y", "n", "o", "Dh", "f", "d", "e", "g", "Du", "Ds", "Di"}};
    static constexpr std::array<const char *, 3> forms = {{"", "P", "PK"}};
    for (const char *code : codes) {
        Optional<Symbol> plain;
        for (const char *form : forms) {
            OwnedBuffer text;
            common::buffer_string_append(text.get(), form);
            common::buffer_string_append(text.get(), code);
            /* (a pointer's: its flags, 1 of a const pointee, and the
               pointee's object) */
            const char *kind = "_ZTVN10__cxxabiv123__fundamental_type_infoE";
            if (plain)
                kind = "_ZTVN10__cxxabiv119__pointer_type_infoE";
            Symbol made = type_info_data(
                TypeInfoName({text.data(), text.size()}), none_value, kind,
                static_cast<uint32_t>(form == forms[2]), plain, none_value,
                ObjectLinkage::External);
            if (!plain)
                plain = made;
        }
    }
}

Symbol Lowering::runtime_table(const char *kind)
{
    for (const RuntimeSymbol &made : runtime_symbols)
        if (!strcmp(made.name, kind))
            return made.symbol;
    Symbol made =
        back_end.declared_bytes(kind, strlen(kind), word_bytes(), word_bytes());
    runtime_symbols.append({.name = kind, .symbol = made});
    return made;
}

Symbol Lowering::type_info_object(Type type, const char *kind, uint32_t flags,
                                  Optional<Symbol> pointee,
                                  Optional<Symbol> member_of, bool internal)
{
    TypeInfoName name(context, type);
    /* [basic.link]/8: a type of this unit's own */
    ObjectLinkage linkage = ObjectLinkage::Vague;
    if (internal || name.unit_local() || names_local_type(type))
        linkage = ObjectLinkage::Internal;
    return type_info_data(name, type, kind, flags, pointee, member_of, linkage);
}

Symbol Lowering::type_info_data(const TypeInfoName &name, Optional<Type> type,
                                const char *kind, uint32_t flags,
                                Optional<Symbol> pointee,
                                Optional<Symbol> member_of,
                                ObjectLinkage linkage)
{
    /* (the virtual table pointer and the name; the flags, an unsigned int
       and its padding, and the pointee; the class) */
    uint32_t word = word_bytes();
    uint32_t size = 2 * word;
    if (pointee)
        size = 4 * word;
    if (member_of)
        size = 5 * word;
    ObjectData data(size);
    begin_type_info(name, type, kind, linkage, data);
    if (pointee) {
        data.store_integer(2 * word, flags, word);
        data.store_address(3 * word, *pointee);
    }
    if (member_of)
        data.store_address(4 * word, *member_of);
    return define_type_info(name, type, linkage, data);
}

void Lowering::begin_type_info(const TypeInfoName &name, Optional<Type> type,
                               const char *kind, ObjectLinkage linkage,
                               ObjectData &data)
{
    /* (with its '\0') */
    const OwnedBuffer &text = name.text();
    ObjectData characters(static_cast<uint32_t>(text.size()) + 1);
    memcpy(characters.bytes.data(), text.data(), text.size());
    OwnedBuffer symbol;
    name.symbol(itanium::Terminal::TSTypeinfoName, symbol);
    Symbol spelled = back_end.defined_data(symbol, characters, 1, linkage);
    type_info_visibility(spelled, type, linkage);
    /* (the virtual table's address point: past the offset to top and the
       typeinfo pointer) */
    data.store_address(0, runtime_table(kind), int64_t{2} * word_bytes());
    int64_t marked = 0;
    if (type && many_type_infos(*type, linkage))
        marked = INT64_MIN;
    data.store_address(word_bytes(), spelled, marked);
}

/* Apple's arm64: the type_info of one type may be several objects, one in
   each image, whose names' text is compared: the top bit of the name's
   address says so ([impl.clang]: of a type visible outside its image) */
bool Lowering::many_type_infos(Type type, ObjectLinkage linkage) const
{
    return back_end.target() == vir::Target::A64Darwin &&
           linkage != ObjectLinkage::Internal &&
           linkage != ObjectLinkage::External &&
           visibilities.of_type(type) == SymbolVisibility::Default;
}

Symbol Lowering::define_type_info(const TypeInfoName &name, Optional<Type> type,
                                  ObjectLinkage linkage, const ObjectData &data)
{
    OwnedBuffer symbol;
    name.symbol(itanium::Terminal::TITypeinfo, symbol);
    Symbol made = back_end.defined_data(symbol, data, word_bytes(), linkage);
    type_info_visibility(made, type, linkage);
    return made;
}

void Lowering::type_info_visibility(Symbol made, Optional<Type> type,
                                    ObjectLinkage linkage)
{
    if (!type)
        give_visibility(made, SymbolVisibility::Default);
    else if (linkage == ObjectLinkage::Vague && many_type_infos(*type, linkage))
        give_visibility(made, SymbolVisibility::Hidden);
    else if (linkage != ObjectLinkage::Internal)
        type_symbol_visibility(made, *type);
}

/* [expr.typeid]/2: "If the glvalue is obtained by applying the unary *
   operator to a pointer"; [impl.clang]: as the right operand of a
   comma or an operand of a conditional too */
static bool designates_pointee(Expression object)
{
    if (object.kind() == ExpressionKind::Comma)
        return designates_pointee(object.right());
    if (object.kind() == ExpressionKind::Conditional)
        return designates_pointee(object.if_true()) ||
               designates_pointee(object.if_false());
    return object.kind() == ExpressionKind::Indirection;
}

/* [expr.typeid]/2: the type_info object the virtual table of the object
   points to ([abi:vtable-components]: before its address point); of *p, a
   null p throws std::bad_typeid */
Value Lowering::type_information(Expression e, FunctionBuilder &b)
{
    auto object = e.identified_object();
    if (!object || !e.identifies_dynamic_type())
        return b.symbol_address(type_info(e.identified_type()).reference());
    Value at = address(*object, b);
    /* (Microsoft's __RTtypeid throws for a null pointer) */
    Class c = *object->type().as_class();
    bool microsoft = context.microsoft_layout();
    if (designates_pointee(*object) &&
        (!microsoft || !c.has_leading_table_pointer())) {
        BlockLabel null = b.label();
        BlockLabel made = b.label();
        b.branch_if(
            b.compare(Compare::Eq, at, b.integer(vir::Type::Ptr, 0), false),
            null, made);
        b.place(null);
        if (microsoft)
            runtime_call("__RTtypeid", {{b.integer(vir::Type::Ptr, 0)}},
                         Scalar::Ptr, true, b);
        else
            runtime_call("__cxa_bad_typeid", {}, none_value, true, b);
        b.trap();
        b.place(made);
    }
    if (microsoft) {
        Value offset{};
        std::array<Value, 1> given = {polymorphic_part(c, at, offset, b)};
        return runtime_call("__RTtypeid", {given.data(), given.size()},
                            Scalar::Ptr, true, b);
    }
    Value table = b.load(pointer_place(at));
    return b.load({.address = b.offset(table, -int64_t{word_bytes()}),
                   .scalar = Scalar::Ptr,
                   .align = 8});
}

/* [expr.dynamic.cast]/6-/9: a null pointer stays one; to void* the most
   derived object, the offset to top ([abi:vtable-components]) from this
   one; else __dynamic_cast ([abi:dynamic_cast]), and for a reference
   __cxa_bad_cast where it finds no object */
Value Lowering::dynamic_cast_value(Expression e, FunctionBuilder &b)
{
    bool reference = !e.is_prvalue();
    Expression operand = e.operand();
    Type source = operand.type();
    Type target = e.type();
    Value object;
    if (reference) {
        object = address(operand, b);
    } else {
        source = source.as_pointer()->pointee();
        target = target.as_pointer()->pointee();
        object = expression(operand, b);
    }
    Place result = pointer_place(b.slot(8, 8));
    BlockLabel done_ = b.label();
    Value null = b.integer(vir::Type::Ptr, 0);
    if (!reference) {
        BlockLabel given = b.label();
        b.store(result, null);
        b.branch_if(b.compare(Compare::Ne, object, null, false), given, done_);
        b.place(given);
    }
    if (context.microsoft_layout()) {
        /* (__RTDynamicCast throws std::bad_cast of a reference) */
        Value offset{};
        object = polymorphic_part(*source.as_class(), object, offset, b);
        std::array<Value, 5> given = {
            object, b.convert(offset, Scalar::I64, Scalar::I32), object, object,
            b.integer(vir::Type::I32, static_cast<int64_t>(reference))};
        const char *name = "__RTCastToVoid";
        uint32_t count = 1;
        if (!target.is_void()) {
            name = "__RTDynamicCast";
            count = given.size();
            given[2] = b.symbol_address(type_info(source).reference());
            given[3] = b.symbol_address(type_info(target).reference());
        }
        b.store(result, runtime_call(name, {given.data(), count}, Scalar::Ptr,
                                     reference, b));
    } else if (target.is_void()) {
        Value table = b.load(pointer_place(object));
        Value top = load_word(b.offset(table, -2 * int64_t{word_bytes()}), b);
        b.store(result, b.offset(object, top));
    } else {
        /* (-1: no hint of where the source is in the target) */
        std::array<Value, 4> given = {
            object, b.symbol_address(type_info(source).reference()),
            b.symbol_address(type_info(target).reference()),
            b.integer(vir::Type::I64, -1)};
        Value found =
            runtime_call("__dynamic_cast", {given.data(), given.size()},
                         Scalar::Ptr, false, b);
        b.store(result, found);
        if (reference) {
            BlockLabel missing = b.label();
            b.branch_if(b.compare(Compare::Ne, found, null, false), done_,
                        missing);
            b.place(missing);
            runtime_call("__cxa_bad_cast", {}, none_value, true, b);
            b.trap();
        }
    }
    b.place(done_);
    return b.load(result);
}

} // namespace cplusplus::sema

} // extern "C++"
