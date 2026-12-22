/*
 * [class.virtual]: a polymorphic class's virtual table and type_info
 * object as the Itanium ABI lays them out, the virtual table pointer its
 * constructors and destructor store, the deleting destructor and the
 * dispatch of a call of a virtual function.
 */

#include "lowering.h"
#include "linkage.h"

#include "../model/class.h"
#include "mangling.h"

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [abi:vtable-components]: the offset to top and the typeinfo pointer
   come before the virtual function pointers, which the virtual table
   pointer addresses */
static constexpr int64_t address_point = 16;

Lowering::ClassSymbols &Lowering::symbols_of(Class c)
{
    for (ClassSymbols &made : class_symbols)
        if (made.of == c)
            return made;
    class_symbols.append({.of = c});
    return class_symbols[class_symbols.size() - 1];
}

/* [abi:vague-vtable]: the key function, "the first non-pure virtual
   function that is not inline at the point of class definition" (a
   function sema2 sees defined inline anywhere counts as inline) */
Optional<Function> Lowering::key_function(Class c)
{
    if (!c.is_polymorphic())
        return {};
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (f && f->is_virtual() && !f->is_inline())
            return f;
    }
    return {};
}

/* [class.virtual]/2: the final overrider of the function in `slot` of
   class `c`'s virtual table: declared in `c`, or in its primary base */
static Optional<Function> overrider(Class c, uint32_t slot)
{
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (!f || !f->is_virtual())
            continue;
        uint32_t width = 1;
        if (f->name().is_destructor())
            width = 2;
        if (slot >= f->vtable_slot() && slot < f->vtable_slot() + width)
            return f;
    }
    if (auto base = c.primary_base())
        return overrider(*base, slot);
    return {};
}

static void put_address(OwnedArray<cc::RawRelocation> &relocations,
                        uint32_t offset, Symbol symbol, int64_t addend)
{
    relocations.append({.offset = offset,
                        .reference = symbol.reference(),
                        .addend = addend,
                        .size = 8,
                        .image_relative = false});
}

Symbol Lowering::base_destructor(Class c)
{
    if (auto declared = c.provided_destructor())
        return function_symbol(*declared);
    return implicit_member(c, true);
}

/* [abi:vague-vtable]: of a class with a key function in the unit that
   defines that; else in each unit that uses it */
static ObjectLinkage table_linkage(Class c, Optional<Function> key)
{
    if (has_local_symbol(c))
        return ObjectLinkage::Internal;
    if (key)
        return ObjectLinkage::External;
    return ObjectLinkage::Vague;
}

/* [abi:vtable-components]: offset to top (0: a primary base's table is
   the class's own), the typeinfo pointer, then one pointer per virtual
   function: a destructor's complete object (D1, the base object one
   here: no virtual bases) and deleting (D0) destructors.  [abi:vague-vtable]:
   in the unit of the key function's definition, else in each unit that
   uses it, one kept */
Symbol Lowering::vtable_symbol(Class c)
{
    if (auto made = symbols_of(c).vtable)
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get())
        .special_symbol(itanium::Terminal::TVVirtualTable, c);
    auto key = key_function(c);
    uint32_t slots = c.vtable_functions();
    uint32_t size = static_cast<uint32_t>(address_point) + 8 * slots;
    if (key && !key->body()) {
        Symbol declared =
            back_end.declared_bytes(name.data(), name.size(), size, 8);
        symbols_of(c).vtable = declared;
        return declared;
    }
    /* (made before its contents: a virtual function's body may store
       this table's address) */
    OwnedArray<uint8_t> bytes;
    bytes.resize_zeroed(size);
    OwnedArray<cc::RawRelocation> relocations;
    /* (-fno-rtti: a null typeinfo pointer) */
    if (back_end.rtti())
        put_address(relocations, 8, typeinfo_symbol(c), 0);
    for (uint32_t slot = 0; slot < slots; slot++) {
        uint32_t offset = static_cast<uint32_t>(address_point) + 8 * slot;
        auto f = overrider(c, slot);
        if (!f) {
            refuse(c.where(), "class.virtual",
                   "lowering a virtual table without a final overrider");
            break;
        }
        if (!f->name().is_destructor()) {
            put_address(relocations, offset, function_symbol(*f), 0);
            continue;
        }
        /* (a destructor's two slots; an implicitly-declared destructor
           is virtual too, [class.dtor]/12) */
        put_address(relocations, offset, base_destructor(c), 0);
        put_address(relocations, offset + 8, deleting_destructor(c), 0);
        slot++;
    }
    Symbol made =
        back_end.defined_data(name.data(), name.size(), bytes.data(), size, 8,
                              CheckedSpan<const cc::RawRelocation>(
                                  relocations.data(), relocations.size()),
                              table_linkage(c, key));
    symbols_of(c).vtable = made;
    return made;
}

/* [abi:rtti-layout]: abi::__class_type_info for a class without bases,
   abi::__si_class_type_info for one with one public non-virtual base at
   offset zero: the virtual table pointer of the type_info class (its
   address point), the name, the base's type_info; emitted with the
   class's virtual table, or of a class without one, in each unit that
   uses it */
Symbol Lowering::typeinfo_symbol(Class c)
{
    if (auto made = symbols_of(c).typeinfo)
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get())
        .special_symbol(itanium::Terminal::TITypeinfo, c);
    auto key = key_function(c);
    if (key && !key->body()) {
        Symbol declared =
            back_end.declared_bytes(name.data(), name.size(), 24, 8);
        symbols_of(c).typeinfo = declared;
        return declared;
    }
    uint32_t bases = 0;
    Optional<BaseClass> only;
    for (BaseClass base : c.bases()) {
        bases++;
        only = base;
    }
    if (bases > 1 ||
        (only && (only->access != MemberAccess::Public || only->offset))) {
        refuse(c.where(), "abi:rtti-layout",
               "lowering the type_info of a class with several bases or a "
               "base not public at offset zero");
        Symbol none = back_end.declared_bytes(name.data(), name.size(), 24, 8);
        symbols_of(c).typeinfo = none;
        return none;
    }
    /* the name: the class's <type> */
    OwnedBuffer type_name;
    Mangler(context, type_name.get()).type_name(c);
    OwnedArray<uint8_t> text;
    for (size_t i = 0; i < type_name.size(); i++)
        text.append(static_cast<uint8_t>(type_name.data()[i]));
    text.append(0);
    OwnedBuffer name_symbol;
    Mangler(context, name_symbol.get())
        .special_symbol(itanium::Terminal::TSTypeinfoName, c);
    Symbol name_made = back_end.defined_data(
        name_symbol.data(), name_symbol.size(), text.data(), text.size(), 1, {},
        table_linkage(c, key));
    /* the type_info class's virtual table, defined by the C++ library */
    const char *library = "_ZTVN10__cxxabiv117__class_type_infoE";
    if (only)
        library = "_ZTVN10__cxxabiv120__si_class_type_infoE";
    Optional<Symbol> *library_symbol = &abi_class_type_info;
    if (only)
        library_symbol = &abi_si_class_type_info;
    size_t library_length = 0;
    while (library[library_length])
        library_length++;
    if (!*library_symbol)
        *library_symbol =
            back_end.declared_bytes(library, library_length, 8, 8);
    uint32_t size = 16;
    if (only)
        size = 24;
    OwnedArray<uint8_t> bytes;
    bytes.resize_zeroed(size);
    OwnedArray<cc::RawRelocation> relocations;
    put_address(relocations, 0, **library_symbol, address_point);
    put_address(relocations, 8, name_made, 0);
    /* (the base's first: a base is complete, no cycle) */
    if (only)
        put_address(relocations, 16, typeinfo_symbol(only->base), 0);
    Symbol made =
        back_end.defined_data(name.data(), name.size(), bytes.data(), size, 8,
                              CheckedSpan<const cc::RawRelocation>(
                                  relocations.data(), relocations.size()),
                              table_linkage(c, key));
    symbols_of(c).typeinfo = made;
    return made;
}

/* [abi:class-types]: the virtual table pointer at offset zero, the
   address point of class `c`'s table ([class.cdtor]/4: during its
   constructor and destructor the object's virtual functions are its
   class's) */
void Lowering::store_vtable_pointer(Class c, Value at, FunctionBuilder &b)
{
    Value table =
        b.offset(b.symbol_address(vtable_symbol(c).reference()), address_point);
    b.store({.address = at, .scalar = Scalar::Ptr, .align = 8},
            b.to_piece(table, Scalar::Ptr));
}

/* [class.virtual]/2, [expr.call]/3: "If the selected function is virtual
   and the id-expression is not a qualified-id, the function call is
   ... the final overrider in the dynamic type of the object expression":
   its address in the slot of the object's virtual table */
Value Lowering::virtual_callee(Function f, Value object, FunctionBuilder &b)
{
    Value table =
        b.load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    Value entry = b.offset(table, static_cast<int64_t>(8 * f.vtable_slot()));
    return b.load({.address = entry, .scalar = Scalar::Ptr, .align = 8});
}

/* [class.dtor]/16: "At the point of definition of a virtual destructor
   (including an implicit definition ([class.dtor])), the non-array
   deallocation function is determined as if for the expression delete
   this appearing in a non-virtual destructor of the destructor’s class";
   [abi:mangling-special-ctor-dtor]:
   the deleting destructor (D0) destroys the object, then frees it with
   ::operator delete(void*, std::size_t) ([expr.delete]/10) */
Symbol Lowering::deleting_destructor(Class c)
{
    if (auto made = symbols_of(c).deleting)
        return *made;
    OwnedBuffer name;
    auto declared = c.provided_destructor();
    if (declared)
        Mangler(context, name.get()).deleting_destructor_symbol(*declared);
    else
        Mangler(context, name.get())
            .implicit_member_symbol(c, itanium::Terminal::D0DeletingDestructor);
    Symbol made = back_end.declared_function(name.data(), name.size());
    if (!declared || (declared->body() && declared->is_inline()))
        made = back_end.inline_function(name.data(), name.size(),
                                        has_local_symbol(c));
    else if (declared->body())
        made = back_end.defined_function(name.data(), name.size(),
                                         has_local_symbol(c));
    symbols_of(c).deleting = made;
    if (!declared || declared->body())
        deleting_bodies.append({.of = c, .symbol = made});
    return made;
}

void Lowering::deleting_body(const DeletingBody &body)
{
    AbiSignature abi;
    abi_signature(Type::fundamental(FundamentalType::Void), {}, false, true,
                  abi);
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), body.symbol.reference(),
                      abi.signature, back_end.windows());
    Value object = b.parameter(0, Scalar::Ptr);
    call_constructor(base_destructor(body.of), object, b);
    if (!sized_delete) {
        const char *name = "_ZdlPvm";
        sized_delete = back_end.declared_function(name, 7);
    }
    OwnedArray<Type> parameters;
    parameters.append(
        context.pointer_to(Type::fundamental(FundamentalType::Void)));
    parameters.append(Type::fundamental(FundamentalType::UnsignedLongInt));
    AbiSignature deallocation;
    abi_signature(Type::fundamental(FundamentalType::Void), parameters, false,
                  false, deallocation);
    std::array<Value, 2> arguments = {
        b.to_piece(object, Scalar::Ptr),
        b.to_piece(
            b.integer(vir::Type::I64,
                      static_cast<int64_t>(
                          context.layout(Type::of_class(body.of))->size)),
            Scalar::I64)};
    (void)b.call(b.symbol_address(sized_delete->reference()),
                 deallocation.signature, arguments.data(), arguments.size(),
                 Scalar::I32, false);
    b.return_void();
    if (!b.finish()) {
        context.not_yet(body.of.where(), "implimits",
                        "a function past a VIR limit");
        return;
    }
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    back_end.function_body(body.symbol, built, named);
}

} // namespace cplusplus::sema2
