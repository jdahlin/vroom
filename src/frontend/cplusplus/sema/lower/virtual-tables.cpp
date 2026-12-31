/*
 * virtual-tables.cpp: [class.virtual], [class.mi]: a dynamic class's
 * virtual tables, VTT and type_info object as the Itanium ABI lays them
 * out (vtable-layout.h says what each holds), the virtual table pointers
 * its constructors and destructor store, and the dispatch of a call of a
 * virtual function.
 */
module;

#include <array>
#include <ranges>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;
import :model;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Scalar;
using codegen::gen::Value;

Lowering::ClassSymbols &Lowering::symbols_of(Class c)
{
    // TODO: #2153 a linear search for each use: quadratic in the classes
    for (ClassSymbols &made : class_symbols)
        if (made.of == c)
            return made;
    class_symbols.append({.of = c});
    return class_symbols[class_symbols.size() - 1];
}

Optional<Function> Lowering::key_function(Class c)
{
    /* (Microsoft's ABI has none: the tables are in each unit that uses
       them) */
    if (context.microsoft_layout())
        return none_value;
    return c.key_function(back_end.target() == vir::Target::A64Darwin);
}

/* where the class's virtual tables and type_info are: in another unit (its
   key function's, or of an explicit instantiation declaration,
   [temp.explicit]/11, which has none of a class without virtual tables), in this one alone, or in each that uses them */
Lowering::TableHome Lowering::table_home(Class c)
{
    if (registry) {
        HackLock hack;
        return registry->table_home(c);
    }
    if (auto known = symbols_of(c).home)
        return *known;
    TableHome home = found_table_home(c);
    symbols_of(c).home = home;
    return home;
}

Lowering::TableHome Lowering::found_table_home(Class c)
{
    /* [basic.link]/3: another unit's class can have the same name */
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    mangler.type_name(Type::of_class(c));
    if (unit_local(c, mangler))
        return TableHome::Unit;
    Explicitly how = Explicitly::No;
    if (c.is_dynamic() && c.is_instantiated(how)) {
        if (how == Explicitly::InstantiatedElsewhere &&
            !context.microsoft_layout())
            return TableHome::Elsewhere;
        if (how == Explicitly::Instantiated)
            return TableHome::Instantiated;
    }
    /* (Microsoft's are defined where they are used, a module's as well) */
    if (c.has_module_tables() && !context.microsoft_layout()) {
        if (context.is_other_units(c))
            return TableHome::Elsewhere;
        return TableHome::Here;
    }
    auto key = key_function(c);
    if (!key)
        return TableHome::Vague;
    if (!key->body() || hack_foreign(key->index().hashed()) || (!key->is_inline() && context.is_other_units(*key)))
        return TableHome::Elsewhere;
    /* ([impl.clang]: each unit that defines an inline one has the tables) */
    if (key->is_inline())
        return TableHome::Vague;
    return TableHome::Here;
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
    if (entry.function &&
        (entry.function->is_pure() || entry.function->is_deleted())) {
        /* void __cxa_pure_virtual(), void __cxa_deleted_virtual() */
        const char *name = "__cxa_deleted_virtual";
        if (entry.function->is_pure())
            name = "__cxa_pure_virtual";
        Symbol made = library_function(name);
        codegen::gen::Signature none;
        back_end.signature_note(made, none);
        return made;
    }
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
    if (home == TableHome::Instantiated)
        return ObjectLinkage::Instantiated;
    return ObjectLinkage::External;
}

/* the data of a virtual table group: a construction one when `asked` is
   ([abi:vtable-ctor]) */
Symbol Lowering::vtable_data(const VtableRequest &asked,
                             const OwnedBuffer &name, TableHome home)
{
    VtableLayout layout(asked);
    uint32_t word = word_bytes();
    ObjectData data(word * layout.components.size());
    uint32_t offset = 0;
    for (const VtableComponent &entry : layout.components) {
        switch (entry.kind) {
        case VtableComponent::Kind::Offset:
            data.store_integer(offset, static_cast<uint64_t>(entry.offset),
                               word);
            break;
        case VtableComponent::Kind::Typeinfo:
            /* (-fno-rtti: a null typeinfo pointer) */
            if (back_end.rtti())
                data.store_address(offset, typeinfo_symbol(asked.of));
            break;
        case VtableComponent::Kind::Unused:
            break;
        default:
            data.store_address(offset, entry_symbol(entry));
            break;
        }
        offset += word;
    }
    if (back_end.is_unoptimized() && !asked.construction())
        for (const VtableComponent &entry : layout.beside)
            back_end.named(thunk_symbol(entry));
    /* [temp.explicit]/11: an explicit instantiation definition's, used here
       or not, and the one of a key function defined here (weak when that is
       inline) */
    Explicitly how = Explicitly::No;
    bool explicit_ =
        asked.of.is_instantiated(how) && how == Explicitly::Instantiated;
    bool kept = !asked.construction() && (explicit_ || key_function(asked.of) ||
                                          asked.of.has_module_tables());
    Symbol made =
        back_end.defined_data(name, data, word, table_linkage(home), kept);
    if (home != TableHome::Unit)
        type_symbol_visibility(made, Type::of_class(asked.within));
    return made;
}

/* [abi:vague-vtable]: in the unit of the key function's definition, else
   in each unit that uses it, one kept */
Symbol Lowering::vtable_symbol(Class c)
{
    if (registry) {
        HackLock hack;
        return registry->vtable_symbol(c);
    }
    if (auto made = symbols_of(c).vtable)
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get())
        .special_symbol(itanium::Terminal::TVVirtualTable, c);
    TableHome home = table_home(c);
    VtableRequest asked{.of = c,
                        .within = c,
                        .word = word_bytes(),
                        .at = 0,
                        .is_virtual = false};
    if (home == TableHome::Elsewhere) {
        uint32_t size = word_bytes() * VtableLayout(asked).components.size();
        Symbol declared = back_end.declared_bytes(name.data(), name.size(),
                                                  size, word_bytes());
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
    if (registry) {
        HackLock hack;
        return registry->vtt_symbol(c);
    }
    /* (defines the VTT with it) */
    (void)vtable_symbol(c);
    if (auto made = symbols_of(c).vtt)
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get()).special_symbol(itanium::Terminal::TTVtt, c);
    TableHome home = table_home(c);
    uint32_t word = word_bytes();
    VttLayout layout(c, word);
    uint32_t size = word * layout.entries.size();
    if (home == TableHome::Elsewhere) {
        Symbol declared =
            back_end.declared_bytes(name.data(), name.size(), size, word);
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
    ObjectData data(size);
    uint32_t offset = 0;
    for (const VttEntry &entry : layout.entries) {
        VtableLayout table(layout.tables[entry.table]);
        data.store_address(
            offset, tables[entry.table],
            int64_t{word} *
                table.address_point(entry.point.of, entry.point.offset));
        offset += word;
    }
    Symbol made =
        back_end.defined_data(name, data, word, table_linkage(home), true);
    if (home != TableHome::Unit)
        type_symbol_visibility(made, Type::of_class(c));
    symbols_of(c).vtt = made;
    return made;
}

/* the class's tables where its key function is defined */
void Lowering::define_tables(Class c)
{
    if (registry) {
        HackLock hack;
        return registry->define_tables(c);
    }
    context.uses(c);
    if (context.microsoft_layout()) {
        (void)function_table_symbols(c);
        (void)base_table_symbols(c);
        return;
    }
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

/* [abi:rtti-layout]: abi::__class_type_info for a class without bases,
   abi::__si_class_type_info for one with one public non-virtual base at
   offset zero, abi::__vmi_class_type_info for another: the virtual table
   pointer of the type_info class (its address point), the name, and the
   bases' type_infos; emitted with the class's virtual table, or of a class
   without one, in each unit that uses it */
Symbol Lowering::typeinfo_symbol(Class c)
{
    if (registry) {
        HackLock hack;
        return registry->typeinfo_symbol(c);
    }
    if (auto made = symbols_of(c).typeinfo)
        return *made;
    TypeInfoName spelled(context, Type::of_class(c));
    TableHome home = table_home(c);
    /* [impl.clang] without RTTI (for an exception): the unit that has the
       virtual table may be compiled without it too, and has no type_info */
    if (!back_end.rtti() && home != TableHome::Unit)
        home = TableHome::Vague;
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
    /* [abi:rtti-layout]: the virtual table pointer and the name; then
       __si_class_type_info's base, or __vmi_class_type_info's flags and
       number of bases, an unsigned int each, and each base's pointer and
       long */
    uint32_t word = word_bytes();
    uint32_t size = 2 * word;
    if (kind == Kind::Single)
        size = 3 * word;
    else if (kind == Kind::Several)
        size = 2 * word + 8 + 2 * word * bases.size();
    if (home == TableHome::Elsewhere) {
        OwnedBuffer name;
        spelled.symbol(itanium::Terminal::TITypeinfo, name);
        Symbol declared =
            back_end.declared_bytes(name.data(), name.size(), size, word);
        declared_type_visibility(declared, Type::of_class(c));
        symbols_of(c).typeinfo = declared;
        return declared;
    }
    static constexpr std::array<const char *, 3> library_names = {
        "_ZTVN10__cxxabiv117__class_type_infoE",
        "_ZTVN10__cxxabiv120__si_class_type_infoE",
        "_ZTVN10__cxxabiv121__vmi_class_type_infoE"};
    ObjectData data(size);
    ObjectLinkage linkage = table_linkage(home);
    begin_type_info(spelled, Type::of_class(c),
                    library_names[static_cast<size_t>(kind)], linkage, data);
    /* (a base is complete before the class: no cycle) */
    if (kind == Kind::Single)
        data.store_address(2 * word, typeinfo_symbol((*bases.begin()).base));
    if (kind == Kind::Several) {
        SeenBases seen;
        uint32_t flags = 0;
        for (BaseClass base : bases)
            flags |= hierarchy_flags(base, seen);
        data.store_integer(2 * word, flags | (uint64_t{bases.size()} << 32));
        uint32_t at = 2 * word + 8;
        for (BaseClass base : bases) {
            data.store_address(at, typeinfo_symbol(base.base));
            /* __offset_flags: virtual, public, then the offset (a virtual
               base's: of its vbase offset in the virtual table) */
            uint64_t about = 0;
            auto offset = static_cast<int64_t>(base.offset);
            if (base.virtual_) {
                about |= 1;
                offset = vbase_entry(c, base.base, word);
            }
            if (base.access == MemberAccess::Public)
                about |= 2;
            data.store_integer(
                at + word, about | (static_cast<uint64_t>(offset) << 8), word);
            at += 2 * word;
        }
    }
    Symbol made = define_type_info(spelled, Type::of_class(c), linkage, data);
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
    if (context.microsoft_layout()) {
        store_function_tables(c, at, b);
        return;
    }
    VtableLayout layout({.of = c,
                         .within = c,
                         .word = word_bytes(),
                         .at = 0,
                         .is_virtual = false});
    OwnedArray<Class> seen;
    SubobjectPlace whole{.of = c, .in = none_value, .within = 0};
    PointerStores stores{
        .c = c, .at = at, .layout = layout, .given = vtt, .vtt = none_value};
    if (!vtt) {
        store_pointers(stores, whole, false, seen, b);
        return;
    }
    VttLayout entries(c, word_bytes());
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
            table = b.load(pointer_place(
                b.offset(*stores.given, int64_t{word_bytes()} * index)));
        } else {
            table =
                b.offset(b.symbol_address(vtable_symbol(stores.c).reference()),
                         int64_t{word_bytes()} *
                             stores.layout.address_point(place.of, offset));
        }
        b.store(pointer_place(holder), b.to_piece(table, Scalar::Ptr));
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
   `c` at `at`: by the offset its virtual table, or Microsoft's virtual base
   table, holds */
Value Lowering::virtual_base_address(Value at, Class c, Class base,
                                     FunctionBuilder &b)
{
    if (context.microsoft_layout()) {
        Value holder = b.offset(at, int64_t{c.base_table_pointer()});
        int64_t place = int64_t{4} * MicrosoftTables::base_index(c, base);
        return b.offset(holder, base_table_offset(holder, place, b));
    }
    Value table = b.load(pointer_place(at));
    Value offset =
        load_word(b.offset(table, vbase_entry(c, base, word_bytes())), b);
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
Value Lowering::virtual_callee(Function f, Value &object, FunctionBuilder &b)
{
    uint32_t place = f.vtable_slot();
    if (context.microsoft_layout()) {
        Class c = *f.object_class();
        auto slot = virtual_slot(c, f);
        if (!slot)
            return object;
        object = slot_object(object, c, *slot, b);
        place = slot->index;
    }
    Value table = b.load(pointer_place(object));
    Value entry = b.offset(table, int64_t{word_bytes()} * place);
    return b.load(pointer_place(entry));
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
    if (registry) {
        HackLock hack;
        return registry->complete_destructor(c);
    }
    auto declared = c.provided_destructor();
    bool virtual_bases = c.has_virtual_bases();
    if (auto made = symbols_of(c).complete)
        return *made;
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    if (declared)
        mangler.structor_symbol(*declared, StructorSymbol::Complete);
    else
        mangler.implicit_member_symbol(c, true, StructorSymbol::Complete);
    /* (Microsoft's: in each unit that uses it) */
    bool emitted = context.microsoft_layout();
    Symbol made;
    if (emitted)
        made = back_end.inline_function(name.data(), name.size(),
                                        unit_local(c, mangler));
    else
        made = variant_symbol(declared, unit_local(c, mangler), name, emitted);
    if (!emitted)
        note_destructor_signature(made, false);
    variant_attributes(made, declared, c);
    symbols_of(c).complete = made;
    if (emitted && virtual_bases)
        destructor_bodies.append({.of = c, .deleting = false, .symbol = made});
    /* (one D1 is the body of D2, without virtual bases) */
    if (declared && !virtual_bases && inlined_from_elsewhere(*declared))
        complete_structors.append(
            {.function = *declared, .symbol = made, .emitted = true});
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
    if (registry) {
        HackLock hack;
        return registry->deleting_destructor(c);
    }
    if (auto made = symbols_of(c).deleting)
        return *made;
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    auto declared = c.provided_destructor();
    if (declared)
        mangler.structor_symbol(*declared, StructorSymbol::Deleting);
    else
        mangler.implicit_member_symbol(c, true, StructorSymbol::Deleting);
    /* (Microsoft's: in each unit that uses it) */
    bool emitted = context.microsoft_layout();
    Symbol made;
    if (emitted)
        made = back_end.inline_function(name.data(), name.size(),
                                        unit_local(c, mangler));
    else
        made = variant_symbol(declared, unit_local(c, mangler), name, emitted);
    if (!emitted)
        note_destructor_signature(made, true);
    variant_attributes(made, declared, c);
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
    if (registry) {
        HackLock hack;
        return registry->thunk_symbol(entry);
    }
    for (const ThunkBody &made : thunks)
        if (!made.table_slot && made.entry.kind == entry.kind &&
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
    Symbol symbol = variant_symbol(
        target, mangler.unit_local() || has_local_symbol(of), name, emitted);
    variant_attributes(symbol, target, *entry.of);
    thunks.append({.entry = entry, .symbol = symbol, .emitted = emitted});
    if (!emitted) {
        /* (a thunk is called as its function) */
        if (entry.kind == VtableComponent::Kind::Function)
            note_signature(*entry.function, symbol);
        else
            note_destructor_signature(
                symbol,
                entry.kind == VtableComponent::Kind::DeletingDestructor);
    }
    return symbol;
}

Symbol Lowering::table_thunk_symbol(Function f, uint32_t slot)
{
    Class of = *f.object_class();
    for (const ThunkBody &made : thunks)
        if (made.table_slot == Optional<uint32_t>(slot) &&
            made.entry.of == Optional<Class>(of))
            return made.symbol;
    OwnedBuffer name;
    MicrosoftMangler mangler(context, name.get());
    mangler.table_call_symbol(f, 8 * slot);
    Symbol symbol = back_end.inline_function(
        name.data(), name.size(), mangler.unit_local() || has_local_symbol(f));
    thunks.append({.entry = {.kind = VtableComponent::Kind::Function,
                             .function = f,
                             .of = of},
                   .symbol = symbol,
                   .emitted = true,
                   .table_slot = slot});
    return symbol;
}

/* Microsoft's thunk that leaves every argument where it is, the registers for
   integers as parameters so that none is used for an address: a jump to a
   virtual table's slot, which two functions of a class may have, each of
   another table; or to a variadic function, with another `this` */
void Lowering::jump_thunk_body(const ThunkBody &body)
{
    begin_function(body.symbol, false);
    codegen::gen::Signature signature;
    std::array<Value, 8> arguments{};
    uint32_t count = arguments.size();
    if (back_end.target() == vir::Target::X8664linux)
        count = 4;
    for (uint32_t i = 0; i < count; i++)
        signature.parameter(i ? Scalar::I64 : Scalar::Ptr);
    vir::Function built{};
    FunctionBuilder b = body_builder(built, signature);
    for (uint32_t i = 0; i < count; i++)
        arguments[i] = b.parameter(i, i ? Scalar::I64 : Scalar::Ptr);
    Value callee{};
    if (body.table_slot) {
        Value table = b.load(pointer_place(arguments[0]));
        callee = b.load({.address = b.offset(table, int64_t{word_bytes()} *
                                                        *body.table_slot),
                         .scalar = Scalar::Ptr,
                         .align = 8});
    } else {
        arguments[0] = adjusted_object(body.microsoft->thunk, arguments[0], b);
        VtableComponent target = body.entry;
        target.thunk = {};
        callee = b.symbol_address(entry_symbol(target).reference());
    }
    b.musttail_next();
    (void)b.call(callee, signature, arguments.data(), count, Scalar::I32,
                 false);
    b.return_void();
    (void)finish_body(body.entry.of->where(), built, b);
}

/* [abi:vcall.implementation]: a pointer to another subobject: `this`, by a constant
   and then what its virtual table says; a result, in the other order */
Value Lowering::adjusted(Value pointer, int64_t constant, int64_t entry,
                         bool result, FunctionBuilder &b)
{
    if (constant && !result)
        pointer = b.offset(pointer, constant);
    if (entry) {
        Value table = b.load(pointer_place(pointer));
        pointer = b.offset(pointer, load_word(b.offset(table, entry), b));
    }
    if (constant && result)
        pointer = b.offset(pointer, constant);
    return pointer;
}

void Lowering::return_null(Type returns, Value value, FunctionBuilder &b)
{
    if (!returns.as_pointer())
        return;
    codegen::gen::Label adjust = b.label();
    codegen::gen::Label null = b.label();
    b.branch_if(b.compare(codegen::gen::Compare::Ne, value,
                          b.integer(vir::Type::Ptr, 0), false),
                adjust, null);
    b.place(null);
    b.return_value(value);
    b.place(adjust);
}

/* the parameters are forwarded as they came, so that no object is copied; a
   variadic function's cannot be: its thunk is another copy of the function
   ([impl.clang]), or Microsoft's a jump */
void Lowering::thunk_body(const ThunkBody &body)
{
    const VtableComponent &entry = body.entry;
    bool destructor = entry.kind != VtableComponent::Kind::Function;
    if (body.table_slot || (body.microsoft && !destructor &&
                            entry.function->parameters().variadic() &&
                            !body.microsoft->thunk.adjusts_result())) {
        jump_thunk_body(body);
        return;
    }
    MicrosoftThunk microsoft;
    if (body.microsoft)
        microsoft = body.microsoft->thunk;
    Location at = entry.of->where();
    Type returns = Type::fundamental(FundamentalType::Void);
    CallShape shape{.member = true,
                    .returns_object =
                        entry.kind ==
                            VtableComponent::Kind::CompleteDestructor &&
                        structor_returns_object(true)};
    if (destructor && body.microsoft) {
        shape.returns_object = true;
        shape.hidden = CallShape::Hidden::Flags;
    }
    if (!destructor) {
        at = entry.function->where();
        returns = entry.function->return_type();
        shape.returns = returns;
        shape.variadic = entry.function->parameters().variadic();
        shape.declare(entry.function->parameters());
        if (shape.variadic && !body.microsoft && entry.function->body() &&
            !entry.function->is_coroutine() &&
            !asked_of(*entry.function).naked) {
            function(*entry.function, body.symbol, entry.thunk);
            return;
        }
    }
    begin_function(body.symbol, false);
    AbiSignature abi;
    abi_signature(shape, abi);
    if (abi.described != Described::Whole || shape.variadic) {
        context.not_yet(at, "abi:calls", "lowering a thunk of this signature");
        return;
    }
    vir::Function built{};
    FunctionBuilder b = body_builder(built, abi.signature);
    OwnedArray<Value> arguments;
    bool aggregate =
        abi.has_result && abi.result.aggregate && !abi.result_is_parameter;
    if (aggregate && abi.result.passing.kind == Passing::Kind::Result)
        arguments.append(b.result_pointer());
    uint32_t object = arguments.size();
    incoming_pieces(abi, arguments, b);
    const Thunk &thunk = entry.thunk;
    arguments[object] = adjusted(arguments[object], thunk.this_constant,
                                 thunk.this_entry, false, b);
    if (body.microsoft)
        arguments[object] = adjusted_object(microsoft, arguments[object], b);
    VtableComponent target = entry;
    target.thunk = {};
    Value callee = b.symbol_address(entry_symbol(target).reference());
    if (aggregate) {
        std::array<Value, 4> pieces{};
        b.call(callee, abi.signature, arguments.data(), arguments.size(),
               &abi.result.passing, pieces.data());
        b.return_pieces(abi.result.passing, pieces.data());
    } else {
        Scalar scalar = Scalar::I32;
        if (abi.result_is_parameter)
            scalar = Scalar::Ptr;
        else if (abi.has_result)
            scalar = abi.result.scalar;
        Value value = b.call(callee, abi.signature, arguments.data(),
                             arguments.size(), scalar, abi.has_result);
        /* [class.virtual]/8: a pointer or reference to the base class */
        if (thunk.adjusts_result() || microsoft.adjusts_result())
            return_null(returns, value, b);
        if (thunk.adjusts_result())
            value = adjusted(value, thunk.result_constant, thunk.result_entry,
                             true, b);
        if (microsoft.adjusts_result())
            value = adjusted_result(microsoft, value, b);
        if (abi.has_result)
            b.return_scalar(value, scalar);
        else
            b.return_void();
    }
    (void)finish_body(at, built, b);
}
} // namespace cplusplus::sema

} // extern "C++"
