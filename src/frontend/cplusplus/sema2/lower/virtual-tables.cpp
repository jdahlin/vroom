/*
 * virtual-tables.cpp: [class.virtual], [class.mi]: a dynamic class's
 * virtual tables, VTT and type_info object as the Itanium ABI lays them
 * out (vtable-layout.h says what each holds), the virtual table pointers
 * its constructors and destructor store, and the dispatch of a call of a
 * virtual function.
 */

#include "lowering.h"
#include "linkage.h"

#include <array>
#include <string.h>
#include <ranges>

#include "../model/class.h"
#include "mangling.h"

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Scalar;
using codegen::gen::Value;

Lowering::ClassSymbols &Lowering::symbols_of(Class c)
{
    for (ClassSymbols &made : class_symbols)
        if (made.of == c)
            return made;
    class_symbols.append({.of = c});
    return class_symbols[class_symbols.size() - 1];
}

/* [temp.inst]: `c` is made from a template: a specialization, or a class
   within one; what its explicit instantiation says of it */
static bool instantiated(Class c, Explicitly &how)
{
    for (Optional<Declaration> d = c; d;) {
        auto of = d->as_class();
        if (of && of->specialization()) {
            how = of->explicitly();
            return how != Explicitly::Specialized;
        }
        Optional<Scope> around = d->scope();
        d = around->owner();
    }
    return false;
}

/* [abi:vague-vtable]: the key function, "the first non-pure virtual
   function that is not inline at the point of class definition" (Apple's
   arm64: nor declared inline after it); an instantiation has none */
Optional<Function> Lowering::key_function(Class c)
{
    Explicitly how = Explicitly::No;
    if (!c.is_polymorphic() || instantiated(c, how))
        return {};
    bool later_counts = back_end.target() == vir::Target::A64Darwin;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (!f || !f->is_virtual() || f->is_pure() ||
            f->constexpr_kind() != ConstexprKind::None)
            continue;
        if (!f->is_inline() || (f->is_inline_out_of_class() && !later_counts))
            return f;
    }
    return {};
}

/* where the class's virtual tables and type_info are: in another unit (its
   key function's, or of an explicit instantiation declaration,
   [temp.explicit]/11, which has none of a class without virtual tables), in this one alone, or in each that uses them */
Lowering::TableHome Lowering::table_home(Class c)
{
    /* [basic.link]/3: another unit's class can have the same name */
    OwnedBuffer name;
    Mangler mangler(context, name.get());
    mangler.type_name(c);
    if (unit_local(c, mangler))
        return TableHome::Unit;
    Explicitly how = Explicitly::No;
    if (c.is_dynamic() && instantiated(c, how) &&
        how == Explicitly::InstantiatedElsewhere)
        return TableHome::Elsewhere;
    auto key = key_function(c);
    if (!key)
        return TableHome::Vague;
    if (!key->body())
        return TableHome::Elsewhere;
    /* ([impl.clang]: each unit that defines an inline one has the tables) */
    if (key->is_inline())
        return TableHome::Vague;
    return TableHome::Here;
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

/* a function of the C++ library's, by its symbol */
Symbol Lowering::library_function(const char *name)
{
    return back_end.declared_function(name, strlen(name));
}

/* what the entry of a virtual table for a function holds the address of */
Symbol Lowering::entry_symbol(const VtableComponent &entry)
{
    bool complete = entry.kind == VtableComponent::Kind::CompleteDestructor;
    bool deleting = entry.kind == VtableComponent::Kind::DeletingDestructor;
    if (entry.function && entry.function->is_pure())
        return library_function("__cxa_pure_virtual");
    if (entry.function && entry.function->is_deleted())
        return library_function("__cxa_deleted_virtual");
    if (entry.thunk.any())
        return thunk_symbol(entry);
    if (complete)
        return destructor_symbol(*entry.of, true);
    if (deleting)
        return deleting_destructor(*entry.of);
    return function_symbol(*entry.function);
}

ObjectLinkage Lowering::table_linkage(TableHome home)
{
    if (home == TableHome::Unit)
        return ObjectLinkage::Internal;
    if (home == TableHome::Vague)
        return ObjectLinkage::Vague;
    return ObjectLinkage::External;
}

/* the data of a virtual table group: a construction one when `asked` is
   ([abi:vtable-ctor]) */
Symbol Lowering::vtable_data(const VtableRequest &asked,
                             const OwnedBuffer &name, TableHome home)
{
    VtableLayout layout(asked);
    uint32_t size = 8 * layout.components.size();
    OwnedArray<uint8_t> bytes;
    bytes.resize_zeroed(size);
    OwnedArray<cc::RawRelocation> relocations;
    uint32_t offset = 0;
    for (const VtableComponent &entry : layout.components) {
        switch (entry.kind) {
        case VtableComponent::Kind::Offset:
            for (uint32_t i = 0; i < 8; i++)
                bytes[offset + i] = static_cast<uint8_t>(
                    static_cast<uint64_t>(entry.offset) >> (8 * i));
            break;
        case VtableComponent::Kind::Typeinfo:
            /* (-fno-rtti: a null typeinfo pointer) */
            if (back_end.rtti())
                put_address(relocations, offset, typeinfo_symbol(asked.of), 0);
            break;
        case VtableComponent::Kind::Unused:
            break;
        default:
            put_address(relocations, offset, entry_symbol(entry), 0);
            break;
        }
        offset += 8;
    }
    if (back_end.is_unoptimized() && !asked.construction())
        for (const VtableComponent &entry : layout.beside)
            back_end.named(thunk_symbol(entry));
    /* [temp.explicit]/11: an explicit instantiation definition's, used here
       or not, and the one of a key function defined here (weak when that is
       inline) */
    Explicitly how = Explicitly::No;
    bool explicit_ =
        instantiated(asked.of, how) && how == Explicitly::Instantiated;
    bool kept = !asked.construction() && (explicit_ || key_function(asked.of));
    Symbol made =
        back_end.defined_data(name.data(), name.size(), bytes.data(), size, 8,
                              CheckedSpan<const cc::RawRelocation>(
                                  relocations.data(), relocations.size()),
                              table_linkage(home), kept);
    if (home != TableHome::Unit)
        type_symbol_visibility(made, Type::of_class(asked.within));
    return made;
}

/* [abi:vague-vtable]: in the unit of the key function's definition, else
   in each unit that uses it, one kept */
Symbol Lowering::vtable_symbol(Class c)
{
    if (auto made = symbols_of(c).vtable)
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get())
        .special_symbol(itanium::Terminal::TVVirtualTable, c);
    TableHome home = table_home(c);
    VtableRequest asked{.of = c, .within = c, .at = 0, .is_virtual = false};
    if (home == TableHome::Elsewhere) {
        uint32_t size = 8 * VtableLayout(asked).components.size();
        Symbol declared =
            back_end.declared_bytes(name.data(), name.size(), size, 8);
        declared_type_visibility(declared, Type::of_class(c));
        symbols_of(c).vtable = declared;
        return declared;
    }
    Symbol made = vtable_data(asked, name, home);
    symbols_of(c).vtable = made;
    /* ([impl.clang]: defined together) */
    if (c.has_virtual_bases())
        (void)vtt_symbol(c);
    return made;
}

/* [abi:vtable-ctor-vtt]: the VTT, where the class's virtual tables are */
Symbol Lowering::vtt_symbol(Class c)
{
    /* (defines the VTT with it) */
    (void)vtable_symbol(c);
    if (auto made = symbols_of(c).vtt)
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get()).special_symbol(itanium::Terminal::TTVtt, c);
    TableHome home = table_home(c);
    VttLayout layout(c);
    uint32_t size = 8 * layout.entries.size();
    if (home == TableHome::Elsewhere) {
        Symbol declared =
            back_end.declared_bytes(name.data(), name.size(), size, 8);
        declared_type_visibility(declared, Type::of_class(c));
        symbols_of(c).vtt = declared;
        return declared;
    }
    OwnedArray<Symbol> tables;
    for (const VtableRequest &asked : layout.tables) {
        if (!asked.construction()) {
            tables.append(vtable_symbol(c));
            continue;
        }
        OwnedBuffer table;
        Mangler(context, table.get())
            .construction_vtable_symbol(c, asked.at, asked.of);
        tables.append(vtable_data(asked, table, home));
    }
    OwnedArray<uint8_t> bytes;
    bytes.resize_zeroed(size);
    OwnedArray<cc::RawRelocation> relocations;
    uint32_t offset = 0;
    for (const VttEntry &entry : layout.entries) {
        VtableLayout table(layout.tables[entry.table]);
        put_address(relocations, offset, tables[entry.table],
                    int64_t{8} * table.address_point(entry.point.of,
                                                     entry.point.offset));
        offset += 8;
    }
    Symbol made =
        back_end.defined_data(name.data(), name.size(), bytes.data(), size, 8,
                              CheckedSpan<const cc::RawRelocation>(
                                  relocations.data(), relocations.size()),
                              table_linkage(home), true);
    if (home != TableHome::Unit)
        type_symbol_visibility(made, Type::of_class(c));
    symbols_of(c).vtt = made;
    return made;
}

/* the class's tables where its key function is defined */
void Lowering::define_tables(Class c)
{
    (void)vtable_symbol(c);
    if (c.has_virtual_bases())
        (void)vtt_symbol(c);
}

/* [abi:rtti-layout]: the flags of a __vmi_class_type_info: a base class
   subobject repeated, and one shared by several paths ([impl.clang]: as
   clang's computes them) */
namespace
{
struct SeenBases {
    OwnedArray<Class> direct, virtual_;
};
} // namespace

static bool seen_before(OwnedArray<Class> &seen, Class c)
{
    bool found = false;
    for (const Class &each : seen)
        found = found || Declaration(each) == Declaration(c);
    return found;
}

static uint32_t hierarchy_flags(BaseClass base, SeenBases &seen)
{
    constexpr uint32_t repeated = 1;
    constexpr uint32_t diamond = 2;
    uint32_t flags = 0;
    if (base.virtual_ && seen_before(seen.virtual_, base.base)) {
        flags |= diamond;
    } else if (base.virtual_) {
        seen.virtual_.append(base.base);
        if (seen_before(seen.direct, base.base))
            flags |= repeated;
    } else if (seen_before(seen.direct, base.base)) {
        flags |= repeated;
    } else {
        seen.direct.append(base.base);
        if (seen_before(seen.virtual_, base.base))
            flags |= repeated;
    }
    for (BaseClass inner : base.base.bases())
        flags |= hierarchy_flags(inner, seen);
    return flags;
}

static void put_integer(OwnedArray<uint8_t> &bytes, uint32_t offset,
                        uint64_t value)
{
    for (uint32_t i = 0; i < 8; i++)
        bytes[offset + i] = static_cast<uint8_t>(value >> (8 * i));
}

/* [abi:rtti-layout]: abi::__class_type_info for a class without bases,
   abi::__si_class_type_info for one with one public non-virtual base at
   offset zero, abi::__vmi_class_type_info for another: the virtual table
   pointer of the type_info class (its address point), the name, and the
   bases' type_infos; emitted with the class's virtual table, or of a class
   without one, in each unit that uses it */
Symbol Lowering::typeinfo_symbol(Class c)
{
    if (auto made = symbols_of(c).typeinfo)
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get())
        .special_symbol(itanium::Terminal::TITypeinfo, c);
    TableHome home = table_home(c);
    BaseList bases = c.bases();
    enum class Kind : uint8_t { None, Single, Several };
    Kind kind = Kind::None;
    if (!bases.empty())
        kind = Kind::Several;
    if (bases.size() == 1) {
        BaseClass only = *bases.begin();
        if (!only.virtual_ && only.access == MemberAccess::Public &&
            (only.base.is_empty() || only.base.is_dynamic() == c.is_dynamic()))
            kind = Kind::Single;
    }
    uint32_t size = 16;
    if (kind == Kind::Single)
        size = 24;
    else if (kind == Kind::Several)
        size = 24 + 16 * bases.size();
    if (home == TableHome::Elsewhere) {
        Symbol declared =
            back_end.declared_bytes(name.data(), name.size(), size, 8);
        declared_type_visibility(declared, Type::of_class(c));
        symbols_of(c).typeinfo = declared;
        return declared;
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
        table_linkage(home));
    if (home != TableHome::Unit)
        type_symbol_visibility(name_made, Type::of_class(c));
    /* the type_info class's virtual table, defined by the C++ library */
    static constexpr std::array<const char *, 3> library_names = {
        "_ZTVN10__cxxabiv117__class_type_infoE",
        "_ZTVN10__cxxabiv120__si_class_type_infoE",
        "_ZTVN10__cxxabiv121__vmi_class_type_infoE"};
    const char *library = library_names[static_cast<size_t>(kind)];
    Optional<Symbol> &library_symbol =
        abi_type_infos[static_cast<size_t>(kind)];
    if (!library_symbol)
        library_symbol =
            back_end.declared_bytes(library, strlen(library), 8, 8);
    OwnedArray<uint8_t> bytes;
    bytes.resize_zeroed(size);
    OwnedArray<cc::RawRelocation> relocations;
    /* (its address point: past the offset to top and the typeinfo
       pointer) */
    put_address(relocations, 0, *library_symbol, 16);
    put_address(relocations, 8, name_made, 0);
    /* (a base is complete before the class: no cycle) */
    if (kind == Kind::Single)
        put_address(relocations, 16, typeinfo_symbol((*bases.begin()).base), 0);
    if (kind == Kind::Several) {
        SeenBases seen;
        uint32_t flags = 0;
        for (BaseClass base : bases)
            flags |= hierarchy_flags(base, seen);
        put_integer(bytes, 16, flags | (uint64_t{bases.size()} << 32));
        uint32_t at = 24;
        for (BaseClass base : bases) {
            put_address(relocations, at, typeinfo_symbol(base.base), 0);
            /* __offset_flags: virtual, public, then the offset (a virtual
               base's: of its vbase offset in the virtual table) */
            uint64_t about = 0;
            auto offset = static_cast<int64_t>(base.offset);
            if (base.virtual_) {
                about |= 1;
                offset = vbase_entry(c, base.base);
            }
            if (base.access == MemberAccess::Public)
                about |= 2;
            put_integer(bytes, at + 8,
                        about | (static_cast<uint64_t>(offset) << 8));
            at += 16;
        }
    }
    Symbol made =
        back_end.defined_data(name.data(), name.size(), bytes.data(), size, 8,
                              CheckedSpan<const cc::RawRelocation>(
                                  relocations.data(), relocations.size()),
                              table_linkage(home));
    if (home != TableHome::Unit)
        type_symbol_visibility(made, Type::of_class(c));
    symbols_of(c).typeinfo = made;
    return made;
}

/* [class.cdtor]/4: during its constructor and destructor the object's
   virtual functions are its class's: every virtual table pointer in the
   object of class `c` at `at`, its bases' too, points into the tables of
   `c`; in a base object constructor or destructor of a class with virtual
   bases, into those its VTT gives */
struct Lowering::PointerStores {
    Class c;
    Value at;
    const VtableLayout &layout;
    /* the VTT given, and where each pointer is in it */
    Optional<Value> given;
    Optional<const VttLayout *> vtt;
};

void Lowering::store_vtable_pointers(Class c, Value at, Optional<Value> vtt,
                                     FunctionBuilder &b)
{
    if (!c.is_dynamic())
        return;
    VtableLayout layout({.of = c, .within = c, .at = 0, .is_virtual = false});
    OwnedArray<Class> seen;
    SubobjectPlace whole{.of = c, .in = none_value, .within = 0};
    PointerStores stores{
        .c = c, .at = at, .layout = layout, .given = vtt, .vtt = none_value};
    if (!vtt) {
        store_pointers(stores, whole, false, seen, b);
        return;
    }
    VttLayout entries(c);
    stores.vtt = &entries;
    store_pointers(stores, whole, false, seen, b);
}

/* (`shares`: a non-virtual primary base, whose pointer is stored) */
void Lowering::store_pointers(const PointerStores &stores,
                              const SubobjectPlace &place, bool shares,
                              OwnedArray<Class> &seen, FunctionBuilder &b)
{
    uint64_t offset = place.within;
    if (place.in)
        offset += stores.c.virtual_base(*place.in)->offset;
    if (!shares) {
        Value holder = stores.at;
        if (stores.vtt && place.in) {
            holder = virtual_base_address(stores.at, stores.c, *place.in, b);
            if (place.within)
                holder = b.offset(holder, static_cast<int64_t>(place.within));
        } else if (offset) {
            holder = b.offset(stores.at, static_cast<int64_t>(offset));
        }
        Value table;
        if (stores.vtt && (place.of.has_virtual_bases() || place.in)) {
            uint32_t index = 0;
            if (Declaration(place.of) != Declaration(stores.c))
                index = *(*stores.vtt)->secondary_pointer(place.of, offset);
            table =
                b.load({.address = b.offset(*stores.given, int64_t{8} * index),
                        .scalar = Scalar::Ptr,
                        .align = 8});
        } else {
            table = b.offset(
                b.symbol_address(vtable_symbol(stores.c).reference()),
                int64_t{8} * stores.layout.address_point(place.of, offset));
        }
        b.store({.address = holder, .scalar = Scalar::Ptr, .align = 8},
                b.to_piece(table, Scalar::Ptr));
    }
    auto primary = place.of.primary_base();
    for (BaseClass base : place.of.bases()) {
        if (!base.base.is_dynamic())
            continue;
        if (base.virtual_) {
            if (seen_before(seen, base.base))
                continue;
            seen.append(base.base);
        }
        bool inner_shares = !base.virtual_ && primary &&
                            !place.of.primary_base_is_virtual() &&
                            Declaration(*primary) == Declaration(base.base);
        store_pointers(stores, base_place(place, base), inner_shares, seen, b);
    }
}

/* [abi:vtable-components]: the virtual base `base` of the object of class
   `c` at `at`: by the offset its virtual table holds */
Value Lowering::virtual_base_address(Value at, Class c, Class base,
                                     FunctionBuilder &b)
{
    Value table = b.load({.address = at, .scalar = Scalar::Ptr, .align = 8});
    Value offset = b.load({.address = b.offset(table, vbase_entry(c, base)),
                           .scalar = Scalar::I64,
                           .align = 8});
    return b.offset(at, offset);
}

/* [class.derived]/2: the base class subobject of class `base` of the
   object of class `c` at `at` */
Value Lowering::base_address(Value at, Class c, Class base, FunctionBuilder &b)
{
    Class::BaseSubobjects found = c.find_base(base);
    Value object = at;
    if (found.virtual_base)
        for (BaseClass shared : c.virtual_bases())
            if (Declaration(shared.base).index() == *found.virtual_base)
                object = virtual_base_address(at, c, shared.base, b);
    if (!found.first_offset)
        return object;
    return b.offset(object, static_cast<int64_t>(found.first_offset));
}

/* [class.mi]/7: the direct base `base` of `c`, not the virtual one */
Value Lowering::direct_base_address(Value at, Class c, Class base,
                                    FunctionBuilder &b)
{
    for (BaseClass direct : c.bases())
        if (!direct.virtual_ && direct.base == base && direct.offset)
            return b.offset(at, static_cast<int64_t>(direct.offset));
    return at;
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

/* ---- destructor variants ---- */

Symbol Lowering::destructor_symbol(Class c, bool complete)
{
    auto declared = c.provided_destructor();
    bool virtual_bases = c.has_virtual_bases();
    bool own_variant =
        complete &&
        (virtual_bases || (declared && complete_variant_elsewhere(*declared)));
    if (!own_variant) {
        if (declared)
            return function_symbol(*declared);
        return implicit_member(c, true, false);
    }
    return complete_destructor(c);
}

/* the D1 symbol of `c`'s destructor, made once: a use's and the
   definition's */
Symbol Lowering::complete_destructor(Class c)
{
    auto declared = c.provided_destructor();
    bool virtual_bases = c.has_virtual_bases();
    if (auto made = symbols_of(c).complete)
        return *made;
    OwnedBuffer name;
    Mangler mangler(context, name.get());
    if (declared)
        mangler.complete_constructor_symbol(*declared);
    else
        mangler.implicit_member_symbol(c,
                                       itanium::Terminal::D1CompleteDestructor);
    bool emitted = false;
    Symbol made =
        variant_symbol(declared, unit_local(c, mangler), name, emitted);
    variant_visibility(made, declared, c);
    symbols_of(c).complete = made;
    if (emitted && virtual_bases)
        destructor_bodies.append({.of = c, .deleting = false, .symbol = made});
    return made;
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
    Mangler mangler(context, name.get());
    auto declared = c.provided_destructor();
    if (declared)
        mangler.deleting_destructor_symbol(*declared);
    else
        mangler.implicit_member_symbol(c,
                                       itanium::Terminal::D0DeletingDestructor);
    bool emitted = false;
    Symbol made =
        variant_symbol(declared, unit_local(c, mangler), name, emitted);
    variant_visibility(made, declared, c);
    symbols_of(c).deleting = made;
    if (emitted)
        destructor_bodies.append({.of = c, .deleting = true, .symbol = made});
    return made;
}

/* ---- thunks ---- */

/* the thunk of a virtual table's entry: defined with its function, or in
   each unit that uses it when the function is */
Symbol Lowering::thunk_symbol(const VtableComponent &entry)
{
    for (const ThunkBody &made : thunks)
        if (!made.through_table && made.entry.kind == entry.kind &&
            made.entry.of == entry.of &&
            made.entry.function == entry.function &&
            made.entry.thunk == entry.thunk)
            return made.symbol;
    itanium::Terminal variant = itanium::Terminal::D1CompleteDestructor;
    if (entry.kind == VtableComponent::Kind::DeletingDestructor)
        variant = itanium::Terminal::D0DeletingDestructor;
    Optional<Function> target = entry.function;
    if (entry.kind != VtableComponent::Kind::Function)
        target = entry.of->provided_destructor();
    OwnedBuffer name;
    Mangler mangler(context, name.get());
    mangler.thunk_symbol(target, *entry.of, variant, entry.thunk);
    bool emitted = false;
    Declaration of = *entry.of;
    if (target)
        of = *target;
    Symbol symbol =
        variant_symbol(target, unit_local(of, mangler), name, emitted);
    variant_visibility(symbol, target, *entry.of);
    thunks.append({.entry = entry, .symbol = symbol, .emitted = emitted});
    return symbol;
}

Symbol Lowering::table_thunk_symbol(Function f)
{
    for (const ThunkBody &made : thunks)
        if (made.through_table && made.entry.function == Optional<Function>(f))
            return made.symbol;
    OwnedBuffer name;
    Mangler mangler(context, name.get());
    mangler.symbol(f);
    /* (a name of ours, as all of a Microsoft target's are the Itanium C++
       ABI's here: ??_9 is not made) */
    constexpr std::string_view suffix = "$vcall";
    common::buffer_append(name.get(), suffix.data(), suffix.size());
    Symbol symbol = back_end.inline_function(name.data(), name.size(),
                                             unit_local(f, mangler));
    thunks.append({.entry = {.kind = VtableComponent::Kind::Function,
                             .function = f,
                             .of = f.object_class()},
                   .symbol = symbol,
                   .emitted = true,
                   .through_table = true});
    return symbol;
}

/* [abi:vcall.implementation]: a pointer to another subobject: `this`, by a constant
   and then what its virtual table says; a result, in the other order */
Value Lowering::adjusted(Value pointer, int64_t constant, int64_t entry,
                         bool result, FunctionBuilder &b)
{
    if (constant && !result)
        pointer = b.offset(pointer, constant);
    if (entry) {
        Value table =
            b.load({.address = pointer, .scalar = Scalar::Ptr, .align = 8});
        pointer = b.offset(pointer, b.load({.address = b.offset(table, entry),
                                            .scalar = Scalar::I64,
                                            .align = 8}));
    }
    if (constant && result)
        pointer = b.offset(pointer, constant);
    return pointer;
}

/* the parameters are forwarded as they came, so that no object is copied */
void Lowering::thunk_body(const ThunkBody &body)
{
    const VtableComponent &entry = body.entry;
    bool destructor = entry.kind != VtableComponent::Kind::Function;
    Location at = entry.of->where();
    Type returns = Type::fundamental(FundamentalType::Void);
    OwnedArray<Type> parameters;
    bool variadic = false;
    if (!destructor) {
        at = entry.function->where();
        returns = entry.function->return_type();
        variadic = entry.function->parameters().variadic();
        declared_types(entry.function->parameters(), parameters);
    }
    AbiSignature abi;
    abi_signature(returns, parameters, variadic, true, abi);
    if (!abi.result_passed || !abi.parameters_passed || variadic) {
        context.not_yet(at, "abi:calls", "lowering a thunk of this signature");
        return;
    }
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), body.symbol.reference(),
                      abi.signature, back_end.windows());
    begin_function(false);
    OwnedArray<Value> arguments;
    bool aggregate = abi.has_result && abi.result.aggregate;
    if (aggregate && abi.result.passing.kind == Passing::Kind::Result)
        arguments.append(b.result_pointer());
    uint32_t object = arguments.size();
    arguments.append(b.parameter(0, Scalar::Ptr));
    uint32_t slot = 1;
    for (const Passed &p : abi.parameters) {
        if (!p.aggregate)
            arguments.append(b.parameter(slot, p.scalar));
        else if (p.passing.kind == Passing::Kind::Registers)
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                arguments.append(
                    b.parameter_piece(slot, k, p.passing.classes[k]));
        else
            arguments.append(b.parameter(slot, Scalar::Ptr));
        slot++;
    }
    const Thunk &thunk = entry.thunk;
    arguments[object] = adjusted(arguments[object], thunk.this_constant,
                                 thunk.this_entry, false, b);
    VtableComponent target = entry;
    target.thunk = {};
    Value callee;
    if (body.through_table) {
        Value table = b.load(
            {.address = arguments[object], .scalar = Scalar::Ptr, .align = 8});
        auto place = static_cast<int64_t>(8 * entry.function->vtable_slot());
        callee = b.load({.address = b.offset(table, place),
                         .scalar = Scalar::Ptr,
                         .align = 8});
    } else {
        callee = b.symbol_address(entry_symbol(target).reference());
    }
    if (aggregate) {
        std::array<Value, 4> pieces{};
        b.call(callee, abi.signature, arguments.data(), arguments.size(),
               &abi.result.passing, pieces.data());
        b.return_pieces(abi.result.passing, pieces.data());
    } else {
        Scalar scalar = Scalar::I32;
        if (abi.has_result)
            scalar = abi.result.scalar;
        Value value = b.call(callee, abi.signature, arguments.data(),
                             arguments.size(), scalar, abi.has_result);
        /* [class.virtual]/8: a pointer or reference to the base class; a
           null pointer stays null */
        if (thunk.adjusts_result() && returns.as_pointer()) {
            codegen::gen::Label adjust = b.label();
            codegen::gen::Label null = b.label();
            b.branch_if(b.compare(codegen::gen::Compare::Ne, value,
                                  b.integer(vir::Type::Ptr, 0), false),
                        adjust, null);
            b.place(null);
            b.return_value(value);
            b.place(adjust);
        }
        if (thunk.adjusts_result())
            value = adjusted(value, thunk.result_constant, thunk.result_entry,
                             true, b);
        if (abi.has_result)
            b.return_value(b.to_piece(value, scalar));
        else
            b.return_void();
    }
    finish_body(at, body.symbol, built, b);
}
} // namespace cplusplus::sema2
