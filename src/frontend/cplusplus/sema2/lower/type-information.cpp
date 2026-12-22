/*
 * type-information.cpp: [expr.typeid] and [expr.dynamic.cast] in VIR, and
 * the std::type_info objects of the types that are no classes
 * ([abi:rtti-layout]; a class's is virtual-tables.cpp's).  Ported from
 * emit/typeinfo.cpp and vir-build/conversions.cpp.
 */
#include "lowering.h"
#include "mangling.h"

namespace cplusplus::sema2
{

using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

static Type without_qualifiers(Type type)
{
    /* (an array's are its elements': typeid keeps them, clang too) */
    if (type.as_array())
        return type;
    return type.unqualified();
}

/* [abi:rtti-emission]: the run-time library has the objects of the
   fundamental types, and of the pointers to them and to them const */
static bool in_the_runtime_library(Type type)
{
    auto pointer = type.as_pointer();
    if (!pointer)
        return type.fundamental_type() != FundamentalType::None;
    Type pointee = pointer->pointee();
    return !pointee.is_volatile() &&
           pointee.fundamental_type() != FundamentalType::None;
}

/* [abi:rtti-layout]: whether the type names an incomplete class: its
   object is this unit's alone, another's may differ */
static bool names_incomplete_class(Type type)
{
    while (auto pointer = type.as_pointer())
        type = pointer->pointee();
    return type.as_class() && !type.is_complete();
}

/* a type of internal linkage ([basic.link]/8), a class's or enumeration's */
static bool names_internal(Type type)
{
    while (auto pointer = type.as_pointer())
        type = pointer->pointee();
    if (auto c = type.as_class())
        return Declaration(*c).has_internal_linkage();
    if (auto e = type.as_enumeration())
        return Declaration(*e).has_internal_linkage();
    return false;
}

Symbol Lowering::type_info(Type type)
{
    type = without_qualifiers(type);
    if (auto c = type.as_class(); c && type.is_complete())
        return typeinfo_symbol(*c);
    for (const TypeInfoSymbol &made : type_infos)
        if (made.type == type)
            return made.symbol;
    Symbol made;
    if (in_the_runtime_library(type)) {
        OwnedBuffer name;
        Mangler(context, name.get())
            .special_symbol(itanium::Terminal::TITypeinfo, type);
        made = back_end.declared_bytes(name.data(), name.size(), 16, 8);
    } else if (auto pointer = type.as_pointer()) {
        Type pointee = pointer->pointee();
        Type described = without_qualifiers(pointee);
        /* __pbase_type_info's masks: 1 const, 2 volatile, 4 restrict, 8 a
           pointer to an incomplete class (through any depth), 64 noexcept */
        uint32_t flags = 0;
        if (pointee.is_const())
            flags |= 1;
        if (pointee.is_volatile())
            flags |= 2;
        if (names_incomplete_class(pointee))
            flags |= 8;
        /* [abi:rtti-layout]: a noexcept function type is described by the
           flag, the pointee's object is the plain function type's */
        if (auto function = pointee.as_function_type();
            function && function->is_noexcept()) {
            flags |= 64;
            described =
                context.pointer_to_throwing(*function).as_pointer()->pointee();
        }
        Symbol inner = type_info(described);
        made = type_info_object(type, "_ZTVN10__cxxabiv119__pointer_type_infoE",
                                32, flags, inner, names_incomplete_class(type));
    } else {
        const char *kind = "_ZTVN10__cxxabiv117__class_type_infoE";
        if (type.as_enumeration())
            kind = "_ZTVN10__cxxabiv116__enum_type_infoE";
        else if (type.as_array())
            kind = "_ZTVN10__cxxabiv117__array_type_infoE";
        else if (type.as_function_type())
            kind = "_ZTVN10__cxxabiv120__function_type_infoE";
        made = type_info_object(type, kind, 16, 0, none_value,
                                names_incomplete_class(type));
    }
    type_infos.append({.type = type, .symbol = made});
    return made;
}

static void address_in(OwnedArray<cc::RawRelocation> &relocations,
                       uint32_t offset, Symbol symbol, int64_t addend)
{
    relocations.append({.offset = offset,
                        .reference = symbol.reference(),
                        .addend = addend,
                        .size = 8,
                        .image_relative = false});
}

Symbol Lowering::type_info_object(Type type, const char *kind, uint32_t size,
                                  uint32_t flags, Optional<Symbol> pointee,
                                  bool internal)
{
    internal = internal || names_internal(type);
    OwnedBuffer text;
    Mangler(context, text.get()).type_name(type);
    OwnedArray<uint8_t> characters;
    for (size_t i = 0; i < text.size(); i++)
        characters.append(static_cast<uint8_t>(text.data()[i]));
    characters.append(0);
    OwnedBuffer name;
    Mangler(context, name.get())
        .special_symbol(itanium::Terminal::TSTypeinfoName, type);
    Symbol spelled =
        back_end.defined_data(name.data(), name.size(), characters.data(),
                              characters.size(), 1, {}, !internal, internal);
    Optional<Symbol> table;
    for (const RuntimeSymbol &made : runtime_symbols)
        if (!strcmp(made.name, kind))
            table = made.symbol;
    if (!table) {
        table = back_end.declared_bytes(kind, strlen(kind), 8, 8);
        runtime_symbols.append({.name = kind, .symbol = *table});
    }
    OwnedArray<uint8_t> bytes;
    bytes.resize_zeroed(size);
    OwnedArray<cc::RawRelocation> relocations;
    /* (a virtual table's address point) */
    address_in(relocations, 0, *table, 16);
    address_in(relocations, 8, spelled, 0);
    if (pointee) {
        bytes[16] = static_cast<uint8_t>(flags);
        address_in(relocations, 24, *pointee, 0);
    }
    OwnedBuffer symbol;
    Mangler(context, symbol.get())
        .special_symbol(itanium::Terminal::TITypeinfo, type);
    return back_end.defined_data(
        symbol.data(), symbol.size(), bytes.data(), size, 8,
        {relocations.data(), relocations.size()}, !internal, internal);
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
    if (object->kind() == ExpressionKind::Indirection) {
        BlockLabel null = b.label();
        BlockLabel made = b.label();
        b.branch_if(
            b.compare(Compare::Eq, at, b.integer(vir::Type::Ptr, 0), false),
            null, made);
        b.place(null);
        runtime_call("__cxa_bad_typeid", {}, none_value, true, b);
        b.trap();
        b.place(made);
    }
    Value table = b.load({.address = at, .scalar = Scalar::Ptr, .align = 8});
    return b.load({.address = b.offset(table, int64_t{-8}),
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
    Place result = {.address = b.slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    BlockLabel done_ = b.label();
    Value null = b.integer(vir::Type::Ptr, 0);
    if (!reference) {
        BlockLabel given = b.label();
        b.store(result, null);
        b.branch_if(b.compare(Compare::Ne, object, null, false), given, done_);
        b.place(given);
    }
    if (target.is_void()) {
        Value table =
            b.load({.address = object, .scalar = Scalar::Ptr, .align = 8});
        Value top = b.load({.address = b.offset(table, int64_t{-16}),
                            .scalar = Scalar::I64,
                            .align = 8});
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

} // namespace cplusplus::sema2
