/*
 * microsoft-virtual-tables.cpp: the virtual tables and the run-time type
 * information of Microsoft's C++ ABI: their data (microsoft-tables.h says
 * what each table holds), the pointers to them an object's constructors and
 * destructor store, what a virtual function is given as `this`, and the
 * destructor a table holds (??_E).  virtual-tables.cpp is the Itanium C++
 * ABI's.
 *
 * Microsoft documents none of it: the rules are clang's
 * (MicrosoftCXXABI.cpp), compared with cl.exe's objects.
 */
#include "linkage.h"
#include "lowering.h"
#include "microsoft-mangling.h"

#include <array>
#include <string.h>

#include "../model/class.h"

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

static Place pointer_at(Value address)
{
    return {.address = address, .scalar = Scalar::Ptr, .align = 8};
}

static Place int_at(Value address)
{
    return {.address = address, .scalar = Scalar::I32, .align = 4};
}

static uint64_t place_in(Class c, const TablePointer &pointer)
{
    uint64_t offset = pointer.within;
    if (pointer.in)
        offset += c.virtual_base(*pointer.in)->offset;
    return offset;
}

/* ---- the tables ---- */

Symbol Lowering::table_object(Class c, const OwnedBuffer &name, uint32_t size,
                              uint32_t alignment)
{
    return back_end.object(name.data(), name.size(), size, alignment, true,
                           table_linkage(table_home(c)));
}

uint32_t Lowering::function_table_symbols(Class c)
{
    if (auto known = symbols_of(c).function_tables)
        return *known;
    OwnedArray<TablePointer> pointers;
    microsoft_tables.function_tables(c, pointers);
    OwnedArray<Symbol> made;
    for (const TablePointer &pointer : pointers)
        made.append(function_table(c, pointer));
    uint32_t first = table_symbols.size();
    for (Symbol symbol : made)
        table_symbols.append(symbol);
    symbols_of(c).function_tables = first;
    return first;
}

uint32_t Lowering::base_table_symbols(Class c)
{
    if (auto known = symbols_of(c).base_tables)
        return *known;
    OwnedArray<TablePointer> pointers;
    microsoft_tables.base_tables(c, pointers);
    uint32_t first = table_symbols.size();
    for (const TablePointer &pointer : pointers)
        table_symbols.append(base_table(c, pointer));
    symbols_of(c).base_tables = first;
    return first;
}

/* the function an entry calls, or its thunk calls */
Symbol Lowering::table_entry_symbol(const VirtualMember &member)
{
    if (member.function &&
        (member.function->is_pure() || member.function->is_deleted()))
        return library_function("_purecall");
    if (member.destructor)
        return deleting_destructor(member.at.of);
    return function_symbol(*member.function);
}

/* the vftable `pointer` points to: before its first entry the address of its
   type information */
Symbol Lowering::function_table(Class c, const TablePointer &pointer)
{
    OwnedArray<Class> path;
    microsoft_tables.classes(pointer.named, path);
    OwnedBuffer name;
    MicrosoftMangler(context, name.get())
        .table_symbol(MicrosoftTable::Functions, c, {path.data(), path.size()});
    OwnedArray<FunctionTableEntry> entries;
    if (!microsoft_tables.entries(c, pointer, entries))
        refuse(c.where(), "class.virtual",
               "a virtual function whose bases' overriders return different "
               "classes by Microsoft's ABI");
    ObjectData data(8 * entries.size());
    uint32_t offset = 0;
    for (const FunctionTableEntry &entry : entries) {
        Optional<Function> f = entry.overrider.function;
        bool called = !f || (!f->is_pure() && !f->is_deleted());
        if (called && entry.through_thunk())
            data.store_address(offset, microsoft_thunk(entry));
        else
            data.store_address(offset, table_entry_symbol(entry.overrider));
        offset += 8;
    }
    if (back_end.rtti())
        data.before = object_locator(c, pointer, {path.data(), path.size()});
    TableHome home = table_home(c);
    return back_end.defined_data(name, data, 8, table_linkage(home),
                                 home == TableHome::Instantiated);
}

/* the vbtable `pointer` points to: how far the object with the pointer is
   from it, then each virtual base */
Symbol Lowering::base_table(Class c, const TablePointer &pointer)
{
    OwnedArray<Class> path;
    microsoft_tables.classes(pointer.named, path);
    OwnedBuffer name;
    MicrosoftMangler(context, name.get())
        .table_symbol(MicrosoftTable::Bases, c, {path.data(), path.size()});
    Class of = pointer.holder;
    auto own = static_cast<int64_t>(pointer.introducer.base_table_pointer());
    int64_t at = static_cast<int64_t>(place_in(c, pointer)) + own;
    ObjectData data(4 * (of.virtual_bases().size() + 1));
    data.store_integer(0, static_cast<uint32_t>(-own), 4);
    for (BaseClass base : of.virtual_bases()) {
        auto place = static_cast<int64_t>(c.virtual_base(base.base)->offset);
        data.store_integer(4 * MicrosoftTables::base_index(of, base.base),
                           static_cast<uint32_t>(place - at), 4);
    }
    TableHome home = table_home(c);
    return back_end.defined_data(name, data, 4, table_linkage(home),
                                 home == TableHome::Instantiated);
}

Optional<Symbol> Lowering::function_table_at(Class c, uint64_t offset)
{
    OwnedArray<TablePointer> pointers;
    microsoft_tables.function_tables(c, pointers);
    uint32_t at = function_table_symbols(c);
    for (const TablePointer &pointer : pointers) {
        if (place_in(c, pointer) == offset)
            return table_symbols[at];
        at++;
    }
    return none_value;
}

/* ---- in an object ---- */

Value Lowering::base_table_offset(Value pointer, int64_t entry,
                                  FunctionBuilder &b)
{
    Value table = b.load(pointer_at(pointer));
    return b.convert(b.load(int_at(b.offset(table, entry))), Scalar::I32,
                     Scalar::I64);
}

void Lowering::store_base_tables(Class c, Value at, FunctionBuilder &b)
{
    OwnedArray<TablePointer> pointers;
    microsoft_tables.base_tables(c, pointers);
    uint32_t symbol = base_table_symbols(c);
    for (const TablePointer &pointer : pointers) {
        uint64_t place =
            place_in(c, pointer) + pointer.introducer.base_table_pointer();
        b.store(
            pointer_at(b.offset(at, static_cast<int64_t>(place))),
            b.to_piece(b.symbol_address(table_symbols[symbol++].reference()),
                       Scalar::Ptr));
    }
}

/* [class.cdtor]/4: the object's virtual functions are those of `c`, whose
   virtual bases are where the object has them, which may be another's */
void Lowering::store_function_tables(Class c, Value at, FunctionBuilder &b)
{
    OwnedArray<TablePointer> pointers;
    microsoft_tables.function_tables(c, pointers);
    uint32_t symbol = function_table_symbols(c);
    for (const TablePointer &pointer : pointers) {
        Value holder = at;
        if (pointer.in)
            holder = virtual_base_address(at, c, *pointer.in, b);
        holder = b.offset(holder, static_cast<int64_t>(pointer.within));
        b.store(
            pointer_at(holder),
            b.to_piece(b.symbol_address(table_symbols[symbol++].reference()),
                       Scalar::Ptr));
    }
    for (BaseClass base : c.virtual_bases()) {
        if (!base.construction_displacement)
            continue;
        auto own = static_cast<int64_t>(c.base_table_pointer());
        Value distance = base_table_offset(
            b.offset(at, own),
            int64_t{4} * MicrosoftTables::base_index(c, base.base), b);
        Value holder = b.offset(b.offset(at, own), distance);
        int64_t expected = static_cast<int64_t>(base.offset) - own;
        Value off = b.binary(Binary::Sub, distance,
                             b.integer(vir::Type::I64, expected), true, false);
        b.store(int_at(b.offset(holder, int64_t{-4})),
                b.convert(off, Scalar::I64, Scalar::I32));
    }
}

Optional<VirtualSlot> Lowering::virtual_slot(Class c,
                                             Optional<Function> function)
{
    auto slot = microsoft_tables.slot(c, function);
    if (!slot)
        refuse(c.where(), "class.virtual",
               "a virtual function whose bases' overriders return different "
               "classes by Microsoft's ABI");
    return slot;
}

Value Lowering::slot_object(Value at, Class c, const VirtualSlot &slot,
                            FunctionBuilder &b)
{
    if (slot.in)
        at = virtual_base_address(at, c, *slot.in, b);
    return b.offset(at, static_cast<int64_t>(slot.within));
}

/* (a destructor is given the object, or the virtual base's; ??_E's thunk does
   the rest) */
int64_t Lowering::given_past(Class c, Optional<Function> function)
{
    auto slot = virtual_slot(c, function);
    if (!slot)
        return 0;
    uint64_t past = 0;
    if (function && !function->name().is_destructor())
        past = slot->within;
    if (slot->in)
        past += c.virtual_base(*slot->in)->offset;
    return static_cast<int64_t>(past);
}

/* ---- thunks ---- */

/* made in each unit whose tables hold it */
Symbol Lowering::microsoft_thunk(const FunctionTableEntry &entry)
{
    const VirtualMember &last = entry.overrider;
    for (const ThunkBody &made : thunks)
        if (made.microsoft && made.microsoft->overrider.at.of == last.at.of &&
            made.microsoft->overrider.function == last.function &&
            made.microsoft->overrider.destructor == last.destructor &&
            made.microsoft->thunk == entry.thunk &&
            made.microsoft->covariant_of == entry.covariant_of)
            return made.symbol;
    OwnedBuffer name;
    MicrosoftMangler mangler(context, name.get());
    mangler.thunk_symbol(entry);
    Declaration of = last.at.of;
    if (last.function)
        of = *last.function;
    Symbol symbol = back_end.inline_function(
        name.data(), name.size(), mangler.unit_local() || has_local_symbol(of));
    VtableComponent::Kind kind = VtableComponent::Kind::Function;
    if (last.destructor)
        kind = VtableComponent::Kind::DeletingDestructor;
    thunks.append(
        {.entry = {.kind = kind, .function = last.function, .of = last.at.of},
         .symbol = symbol,
         .emitted = true,
         .microsoft = entry});
    return symbol;
}

Value Lowering::adjusted_object(const MicrosoftThunk &thunk, Value object,
                                FunctionBuilder &b)
{
    if (thunk.displacement) {
        Value by = b.load(int_at(b.offset(object, thunk.displacement)));
        object =
            b.offset(object, b.binary(Binary::Sub, b.integer(vir::Type::I64, 0),
                                      b.convert(by, Scalar::I32, Scalar::I64),
                                      true, false));
    }
    if (thunk.base_table) {
        object = b.offset(object, -int64_t{thunk.base_table});
        object =
            b.offset(object, base_table_offset(object, thunk.base_entry, b));
    }
    return b.offset(object, thunk.this_constant);
}

Value Lowering::adjusted_result(const MicrosoftThunk &thunk, Value result,
                                FunctionBuilder &b)
{
    if (thunk.result_index) {
        result = b.offset(result, int64_t{thunk.result_table});
        result = b.offset(
            result,
            base_table_offset(result, int64_t{4} * thunk.result_index, b));
    }
    return b.offset(result, thunk.result_constant);
}

/* ---- the destructor in a table ---- */

static Value is_set(Value flags, DeletingFlag flag, FunctionBuilder &b)
{
    Value bit = b.binary(Binary::And, flags,
                         b.integer(vir::Type::I32, std::to_underlying(flag)),
                         false, false);
    return b.compare(Compare::Ne, bit, b.integer(vir::Type::I32, 0), false);
}

/* ::operator delete, or delete[], of `size` bytes at `object` */
void Lowering::free_as_global(Class c, Value object, bool array, Value size,
                              FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(Type::of_class(c));
    std::array<Value, 3> given = {
        object, size,
        b.integer(vir::Type::I64, static_cast<int64_t>(layout.alignment))};
    /* (__STDCPP_DEFAULT_NEW_ALIGNMENT__) */
    bool aligned = layout.alignment > 16;
    static constexpr std::array<const char *, 4> names = {
        "??3@YAXPEAX_K@Z", "??3@YAXPEAX_KW4align_val_t@std@@@Z",
        "??_V@YAXPEAX_K@Z", "??_V@YAXPEAX_KW4align_val_t@std@@@Z"};
    uint32_t count = 2 + static_cast<uint32_t>(aligned);
    size_t which =
        2 * static_cast<size_t>(array) + static_cast<size_t>(aligned);
    runtime_call(names[which], {given.data(), count}, none_value, false, b);
}

/* [class.dtor]/16, [expr.delete]/7: what `delete p` and `delete[] p` do
   through the table of the object p points to; the count of an array is
   where new-delete.cpp keeps it.  The result is the storage */
void Lowering::vector_deleting_body(Class c, Value object, Value flags,
                                    FunctionBuilder &b)
{
    Type type = Type::of_class(c);
    ObjectLayout layout = *context.layout(type);
    Value freed = b.to_piece(object, Scalar::Ptr);
    BlockLabel array = b.label(), one = b.label();
    b.branch_if(is_set(flags, DeletingFlag::Array, b), array, one);

    b.place(array);
    uint64_t cookie = cookie_bytes(type);
    Value storage = b.offset(object, -static_cast<int64_t>(cookie));
    Value count = b.load({.address = cookie_count(object, cookie, b),
                          .scalar = Scalar::I64,
                          .align = 8});
    Value bytes =
        b.binary(Binary::Mul, count,
                 b.integer(vir::Type::I64, static_cast<int64_t>(layout.size)),
                 false, false);
    Value extent = b.slot(8, 8);
    b.store(pointer_at(extent), b.offset(object, bytes));
    destroy_elements(c, object, extent, b);
    BlockLabel free_array = b.label(), array_done = b.label();
    b.branch_if(is_set(flags, DeletingFlag::Free, b), free_array, array_done);
    b.place(free_array);
    Value size = b.binary(
        Binary::Add, bytes,
        b.integer(vir::Type::I64, static_cast<int64_t>(cookie)), false, false);
    auto chosen = context.array_deallocation(c);
    if (!chosen) {
        /* (deleted, or ambiguous: no `delete[]` of the class is valid) */
        b.trap();
    } else {
        BlockLabel own = b.label(), global = b.label();
        b.branch_if(is_set(flags, DeletingFlag::Global, b), global, own);
        b.place(own);
        if (chosen->function)
            deallocate({.function = *chosen->function,
                        .storage = storage,
                        .size = size,
                        .alignment = layout.alignment,
                        .usual = chosen->parameters},
                       b);
        else
            free_as_global(c, storage, true, size, b);
        b.branch(array_done);
        b.place(global);
        free_as_global(c, storage, true, size, b);
        b.branch(array_done);
    }
    b.place(array_done);
    b.return_scalar(b.to_piece(storage, Scalar::Ptr), Scalar::Ptr);

    b.place(one);
    BlockLabel kept = b.label(), free_one = b.label();
    b.branch_if(is_set(flags, DeletingFlag::Free, b), free_one, kept);
    b.place(kept);
    destroy(c, object, b);
    b.return_scalar(freed, Scalar::Ptr);
    b.place(free_one);
    BlockLabel own = b.label(), global = b.label();
    b.branch_if(is_set(flags, DeletingFlag::Global, b), global, own);
    b.place(global);
    destroy(c, object, b);
    free_as_global(c, object, false,
                   b.integer(vir::Type::I64, static_cast<int64_t>(layout.size)),
                   b);
    b.return_scalar(freed, Scalar::Ptr);
    b.place(own);
    free_object(c, object, b);
    if (!b.is_terminated())
        b.return_scalar(freed, Scalar::Ptr);
}

/* ---- run-time type information ---- */

/* a type's descriptor, the std::type_info object of it: writable, as the
   run-time library keeps the name it makes for name() there */
Symbol Lowering::type_descriptor(Type type)
{
    OwnedBuffer symbol, spelled;
    MicrosoftMangler mangler(context, symbol.get());
    mangler.type_descriptor_symbol(type);
    MicrosoftMangler(context, spelled.get()).type_name(type);
    ObjectLinkage linkage = ObjectLinkage::Vague;
    if (mangler.unit_local())
        linkage = ObjectLinkage::Internal;
    auto size = static_cast<uint32_t>(16 + spelled.size() + 1);
    Symbol made =
        back_end.object(symbol.data(), symbol.size(), size, 8, false, linkage);
    ObjectData data(size);
    constexpr std::string_view table = "??_7type_info@@6B@";
    data.store_address(
        0, back_end.declared_bytes(table.data(), table.size(), 8, 8));
    memcpy(data.bytes.data() + 16, spelled.data(), spelled.size());
    back_end.contents(made, data);
    return made;
}

/* what the entry before the vftable `pointer` points to: where the pointer
   is, and the class */
Symbol Lowering::object_locator(Class c, const TablePointer &pointer,
                                CheckedSpan<const Class> path)
{
    constexpr uint32_t size = 24;
    OwnedBuffer name;
    MicrosoftMangler(context, name.get())
        .table_symbol(MicrosoftTable::ObjectLocator, c, path);
    Symbol made = table_object(c, name, size, 8);
    ObjectData data(size);
    data.store_integer(0, 1, 4);
    data.store_integer(4, place_in(c, pointer), 4);
    /* (from the vtordisp, if there is one) */
    if (pointer.in && c.virtual_base(*pointer.in)->construction_displacement)
        data.store_integer(8, pointer.within + 4, 4);
    data.store_image_address(12, type_info(Type::of_class(c)));
    data.store_image_address(16, hierarchy_descriptor(c));
    data.store_image_address(20, made);
    back_end.contents(made, data);
    return made;
}

namespace
{
/* a class's base classes, itself first and each before its own */
struct HierarchyEntry {
    /* its flags */
    static constexpr uint32_t is_private = 4;
    static constexpr uint32_t private_on_path = 1 | 8;
    static constexpr uint32_t is_ambiguous = 2;
    static constexpr uint32_t is_virtual = 16;
    static constexpr uint32_t has_hierarchy = 64;
    Class of;
    Optional<Class> in;
    uint64_t within = 0;
    uint32_t flags = has_hierarchy;
    /* the entries of its bases, which follow it */
    uint32_t contained = 0;
};
} // namespace

static void hierarchy_entries(OwnedArray<HierarchyEntry> &out)
{
    using Entry = HierarchyEntry;
    uint32_t at = out.size() - 1;
    Class of = out[at].of;
    for (BaseClass base : of.bases()) {
        Entry inner{.of = base.base, .in = out[at].in};
        inner.flags |= out[at].flags & Entry::private_on_path;
        if (base.access != MemberAccess::Public)
            inner.flags |= Entry::is_private | Entry::private_on_path;
        if (base.virtual_) {
            inner.flags |= Entry::is_virtual;
            inner.in = base.base;
        } else {
            inner.within = out[at].within + base.offset;
        }
        out.append(inner);
        hierarchy_entries(out);
    }
    out[at].contained = out.size() - at - 1;
}

/* the classes there are several subobjects of */
static void mark_ambiguous(OwnedArray<HierarchyEntry> &entries)
{
    IndexSet<DeclarationIndex> shared, met, several;
    for (uint32_t i = 0; i < entries.size(); i++) {
        const HierarchyEntry &entry = entries[i];
        if ((entry.flags & HierarchyEntry::is_virtual) &&
            !shared.insert(entry.of.index())) {
            i += entry.contained;
            continue;
        }
        if (!met.insert(entry.of.index()))
            (void)several.insert(entry.of.index());
    }
    for (HierarchyEntry &entry : entries)
        if (several.contains(entry.of.index()))
            entry.flags |= HierarchyEntry::is_ambiguous;
}

Symbol Lowering::hierarchy_descriptor(Class c)
{
    if (auto made = symbols_of(c).hierarchy)
        return *made;
    OwnedArray<HierarchyEntry> entries;
    entries.append({.of = c});
    hierarchy_entries(entries);
    mark_ambiguous(entries);
    static constexpr uint32_t several = 1;
    static constexpr uint32_t shares_virtual = 2;
    static constexpr uint32_t has_ambiguous = 4;
    uint32_t flags = 0;
    for (const HierarchyEntry &entry : entries) {
        if (entry.of.bases().size() > 1)
            flags |= several;
        if (entry.flags & HierarchyEntry::is_ambiguous)
            flags |= has_ambiguous;
    }
    if ((flags & several) && c.has_virtual_bases())
        flags |= shares_virtual;
    OwnedBuffer name, list_name;
    MicrosoftMangler(context, name.get())
        .table_symbol(MicrosoftTable::Hierarchy, c, {});
    MicrosoftMangler(context, list_name.get())
        .table_symbol(MicrosoftTable::BaseArray, c, {});
    /* (it is among its own classes) */
    Symbol made = table_object(c, name, 16, 8);
    symbols_of(c).hierarchy = made;
    /* (ends in a null one) */
    uint32_t size = 4 * (entries.size() + 1);
    Symbol list = table_object(c, list_name, size, 4);
    ObjectData listed(size);
    uint32_t offset = 0;
    for (const HierarchyEntry &entry : entries) {
        MicrosoftBase where{.within = static_cast<int32_t>(entry.within),
                            .flags = entry.flags};
        if (entry.in) {
            where.table_pointer = static_cast<int32_t>(c.base_table_pointer());
            where.table_entry = static_cast<int32_t>(
                4 * MicrosoftTables::base_index(c, *entry.in));
        }
        listed.store_image_address(
            offset, base_descriptor(entry.of, where, entry.contained));
        offset += 4;
    }
    back_end.contents(list, listed);
    ObjectData data(16);
    data.store_integer(4, flags, 4);
    data.store_integer(8, entries.size(), 4);
    data.store_image_address(12, list);
    back_end.contents(made, data);
    return made;
}

/* `c` as a base class there, or itself: the same in each hierarchy that has
   it so */
Symbol Lowering::base_descriptor(Class c, const MicrosoftBase &where,
                                 uint32_t contained)
{
    uint32_t key = c.index().hashed();
    uint32_t last = kept_in(last_base_descriptor, key).value_or(0);
    for (uint32_t at = last; at; at = base_descriptors[at - 1].next)
        if (base_descriptors[at - 1].where == where)
            return base_descriptors[at - 1].symbol;
    constexpr uint32_t size = 28;
    OwnedBuffer name;
    MicrosoftMangler(context, name.get()).base_descriptor_symbol(c, where);
    Symbol made = table_object(c, name, size, 4);
    base_descriptors.append({.where = where, .symbol = made, .next = last});
    last_base_descriptor[key] = base_descriptors.size();
    ObjectData data(size);
    data.store_image_address(0, type_info(Type::of_class(c)));
    data.store_integer(4, contained, 4);
    data.store_integer(8, static_cast<uint32_t>(where.within), 4);
    data.store_integer(12, static_cast<uint32_t>(where.table_pointer), 4);
    data.store_integer(16, static_cast<uint32_t>(where.table_entry), 4);
    data.store_integer(20, where.flags, 4);
    data.store_image_address(24, hierarchy_descriptor(c));
    back_end.contents(made, data);
    return made;
}

/* the first virtual base that begins with the pointer, where the class
   itself does not */
Value Lowering::polymorphic_part(Class c, Value at, Value &offset,
                                 FunctionBuilder &b)
{
    offset = b.integer(vir::Type::I64, 0);
    if (c.has_leading_table_pointer())
        return at;
    OwnedArray<Class> order;
    construction_order(c, order);
    for (Class base : order) {
        if (!base.has_leading_table_pointer())
            continue;
        auto own = static_cast<int64_t>(c.base_table_pointer());
        Value distance = base_table_offset(
            b.offset(at, own),
            int64_t{4} * MicrosoftTables::base_index(c, base), b);
        offset = b.binary(Binary::Add, distance, b.integer(vir::Type::I64, own),
                          true, false);
        return b.offset(at, offset);
    }
    return at;
}

} // namespace cplusplus::sema2
