/* typeinfo.cpp: the std::type_info objects of [abi:rtti] (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* a class without linkage or with internal linkage, or an instantiation
   of a template with such an argument: its symbols are local.  [impl.clang]
   not a local class that other translation units name too
   (visible_local_class: of an inline or templated function), whose virtual
   table and type information link as one */
bool CLowering::class_internal(EntityIndex k) const
{
    const Entity &x = analysis.entity_table[k];
    return x.linkage_of_name == Entity::Linkage::Internal ||
           analysis.unit_local(k) ||
           (x.linkage_of_name == Entity::Linkage::None &&
            !visible_local_class(analysis.entity_table, k)) ||
           (x.instantiation &&
            analysis.type_without_external_linkage(x.type, true, true));
}

bool CLowering::typeinfo_internal(TypeIndex t) const
{
    const struct Type &r = analysis.type_table[t];
    switch (r.kind) {
    case Type::Kind::ClassType:
        return class_internal(r.entity);
    case Type::Kind::Enumeration: {
        const Entity &x = analysis.entity_table[r.entity];
        return x.linkage_of_name == Entity::Linkage::Internal ||
               x.linkage_of_name == Entity::Linkage::None;
    }
    case Type::Kind::Pointer:
    case Type::Kind::Array:
        return typeinfo_internal(r.operand.unqualified());
    case Type::Kind::PointerToMember:
        return typeinfo_internal(r.operand.unqualified()) ||
               (r.entity && class_internal(r.entity));
    default:
        return false;
    }
}

/* the run-time library's virtual table of the type_info class
   __cxxabiv1::NAME that describes a kind of type: its address point, the
   symbol + 16 */
uint32_t CLowering::typeinfo_class_vtable(const char *name)
{
    for (size_t i = 0; i < runtime_vtable_names.size(); i++)
        if (!strcmp(runtime_vtable_names[i], name))
            return runtime_vtables[i];
    cc::AstQualifiedType vp = pointer_to(void_type);
    OwnedBuffer symbol;
    itanium_runtime_vtable_name(analysis, tokens.pp, name, symbol.get());
    uint32_t s = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, symbol.data(), symbol.size(),
        cc::ast_builder_type_array(c, vp, 3, true), cc::AstStorageExtern,
        cc::AstSymbolFlagGlobal, 0);
    cc::ast_builder_toplevel(c, s);
    runtime_vtable_names.append(name);
    runtime_vtables.append(s);
    return s;
}

/* a pointer to the first character of the string symbol s, as void * */
uint32_t CLowering::string_symbol_pointer(uint32_t s,
                                          cc::AstQualifiedType array,
                                          cc::AstQualifiedType element)
{
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
    uint32_t object = c_variable(c, s, array);
    address_taken(object);
    return cast(cast(object, pointer_to(element), cc::AstCastArrayDecay),
                pointer_to(void_type), cc::AstCastPointerToPointer);
}

/*
 * [abi:rtti]: "the type_info for a type T is a variable named _ZTI T":
 * the run-time library's class of it, the name, then the class's own
 * members ([abi:rtti-layout]).  A fundamental type's and a pointer to one's
 * is the library's (declared); a class's is emitted with its virtual table
 * (the key function's file) or, without a key function, in each file that
 * uses it, weak ([impl.clang]: _ZTS <type>, the name string, with the same
 * linkage).  Every entry is a pointer's size: the two int fields of a
 * __vmi_class_type_info and a __pointer_type_info's flags go in one
 * (little-endian targets).
 */
uint32_t CLowering::typeinfo(TypeIndex t, TokenIndex at)
{
    for (size_t i = 0; i < typeinfo_types.size(); i++)
        if (typeinfo_types[i] == t)
            return typeinfo_symbols[i];
    const struct Type r = analysis.type_table[t];
    cc::AstQualifiedType vp = pointer_to(void_type);
    OwnedBuffer name;
    if (!itanium_typeinfo_name(analysis, tokens.pp, t, 0, name.get()))
        return fail("a std::type_info object whose symbol is not mangled", at);
    TypeinfoPlan plan;
    plan_typeinfo(
        analysis, t, typeinfo_in_runtime(t), rtti, typeinfo_internal(t),
        r.kind == Type::Kind::ClassType && analysis.dynamic_of(r.entity) &&
            tables_elsewhere(r.entity),
        plan);
    if (plan.refused)
        return fail(plan.refusal, at);
    int storage = cc::AstStorageNone;
    uint32_t flags = cc::AstSymbolFlagGlobal;
    switch (plan.storage) {
    case TypeinfoPlan::Storage::Strong:
        break;
    case TypeinfoPlan::Storage::Internal:
        storage = cc::AstStorageStatic;
        break;
    case TypeinfoPlan::Storage::Declared:
        storage = cc::AstStorageExtern;
        break;
    case TypeinfoPlan::Storage::Weak:
        flags |= cc::AstSymbolFlagLinkonce | cc::AstSymbolFlagWeak |
                 cc::AstSymbolFlagComdat;
        break;
    }
    uint32_t length = plan.length;
    cc::AstQualifiedType array =
        cc::ast_builder_type_array(c, vp, length, true);
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolVariable, name.data(),
                                        name.size(), array, storage, flags, 0);
    if (storage != cc::AstStorageStatic)
        class_symbol_visibility(t, s);
    typeinfo_types.append(t);
    typeinfo_symbols.append(s);
    typeinfo_arrays.append(array);
    cc::ast_builder_toplevel(c, s);
    if (!plan.define)
        return s;

    /* the name string, _ZTS <type> */
    cc::AstQualifiedType element = cc::ast_builder_type_qualified(
        c, cc::ast_builder_type_basic(cc::AstTypeChar), cc::AstQualifierConst);
    OwnedBuffer text;
    if (!itanium_typeinfo_name(analysis, tokens.pp, t, 2, text.get()))
        return fail("a std::type_info object whose symbol is not mangled", at);
    name.clear();
    if (!itanium_typeinfo_name(analysis, tokens.pp, t, 1, name.get()))
        return fail("a std::type_info object whose symbol is not mangled", at);
    cc::AstQualifiedType string_type =
        cc::ast_builder_type_array(c, element, text.size() + 1, true);
    uint32_t ns =
        cc::ast_builder_symbol(c, cc::AstSymbolVariable, name.data(),
                               name.size(), string_type, storage, flags, 0);
    if (storage != cc::AstStorageStatic)
        class_symbol_visibility(t, ns);
    cc::ast_builder_toplevel(c, ns);
    OwnedArray<uint8_t> bytes;
    bytes.resize(text.size() + 1);
    for (size_t i = 0; i < text.size(); i++)
        bytes[i] = static_cast<uint8_t>(text.data()[i]);
    bytes[text.size()] = 0;
    cc::ast_builder_symbol_raw_data(c, ns, bytes.data(), bytes.size(), nullptr,
                                    0);
    cc::ast_builder_symbol_flags_add(c, ns, cc::AstSymbolFlagDefined);

    OwnedArray<TableEntry> entries;
    entries.resize(length);
    for (TableEntry &e : entries)
        e = {};
    /* the address point of the library's virtual table: after the offset
       to top and the type_info pointer ... [abi:rtti]'s "+ 16" */
    entries[0] = {.symbol = typeinfo_class_vtable(plan.library), .value = 16};
    entries[1] = {.symbol = ns};
    for (uint32_t i = 2; i < length; i++) {
        const TypeinfoPlan::Entry &entry = plan.entries[i - 2];
        if (entry.kind == TypeinfoPlan::Entry::Kind::Integer) {
            entries[i] = {.value = static_cast<int64_t>(entry.integer)};
        } else if (entry.kind == TypeinfoPlan::Entry::Kind::Pointee) {
            uint32_t address = typeinfo(entry.type, at);
            if (!address)
                return 0;
            entries[i] = {.symbol = address};
        }
    }
    define_table(s, entries);
    return s;
}

/* the address of type t's type_info object, a void * */
uint32_t CLowering::typeinfo_address(TypeIndex t, TokenIndex at)
{
    uint32_t s = typeinfo(t, at);
    if (!s)
        return 0;
    size_t i = 0;
    while (typeinfo_symbols[i] != s)
        i++;
    return cast(element_address(s, typeinfo_arrays[i], 0),
                pointer_to(void_type), cc::AstCastPointerToPointer);
}

/*
 * [abi:rtti]: "The C++ runtime library ... defines the type_info objects of
 * the fundamental types and of pointers (and pointers to const) to them";
 * [impl.clang] the translation unit that defines the key function of
 * __cxxabiv1::__fundamental_type_info (its destructor) emits them, strong
 * and with the default visibility: _ZTI T, _ZTS T for T, PT and PKT, by
 * the types' Itanium codes (clang's EmitFundamentalRTTIDescriptors).
 */
bool CLowering::fundamental_typeinfos()
{
    if (!rtti)
        return true;
    static constexpr const char *const codes[] = {
        "Dn", "v", "b", "w", "c",  "a", "h", "s", "t", "i",  "j",  "l", "m",
        "x",  "y", "n", "o", "Dh", "f", "d", "e", "g", "Du", "Ds", "Di"};
    /* each code's type_info, then its pointer and pointer-to-const ones */
    struct Form {
        const char *prefix, *library_name;
        uint32_t length, qualifier_bits;
    };
    static const auto forms =
        std::to_array<const Form>({{.prefix = "",
                                    .library_name = "__fundamental_type_info",
                                    .length = 2,
                                    .qualifier_bits = 0},
                                   {.prefix = "P",
                                    .library_name = "__pointer_type_info",
                                    .length = 4,
                                    .qualifier_bits = 0},
                                   {.prefix = "PK",
                                    .library_name = "__pointer_type_info",
                                    .length = 4,
                                    .qualifier_bits = pointer_const}});
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType element = cc::ast_builder_type_qualified(
        c, cc::ast_builder_type_basic(cc::AstTypeChar), cc::AstQualifierConst);
    uint32_t flags = cc::AstSymbolFlagGlobal;
    OwnedArray<uint32_t> plain_objects;
    for (int pass = 0; pass < 2; pass++) {
        for (size_t at = 0; at < sizeof codes / sizeof *codes; at++) {
            const char *code = codes[at];
            for (size_t form = 0; form < forms.size(); form++) {
                if ((pass == 0) != (form == 0))
                    continue;
                const char *prefix = forms[form].prefix;
                OwnedBuffer text;
                common::buffer_string_append(text.get(), prefix);
                common::buffer_string_append(text.get(), code);
                OwnedBuffer id;
                common::buffer_string_append(id.get(), "_ZTI");
                common::buffer_string_append(id.get(), text.data());
                cc::AstQualifiedType array =
                    cc::ast_builder_type_array(c, vp, forms[form].length, true);
                uint32_t s = cc::ast_builder_symbol(
                    c, cc::AstSymbolVariable, id.data(), id.size(), array,
                    cc::AstStorageNone, flags, 0);
                cc::ast_builder_symbol_visibility(c, s, "default", 7);
                cc::ast_builder_toplevel(c, s);
                OwnedBuffer sid;
                common::buffer_string_append(sid.get(), "_ZTS");
                common::buffer_string_append(sid.get(), text.data());
                cc::AstQualifiedType string_type = cc::ast_builder_type_array(
                    c, element, text.size() + 1, true);
                uint32_t ns = cc::ast_builder_symbol(
                    c, cc::AstSymbolVariable, sid.data(), sid.size(),
                    string_type, cc::AstStorageNone, flags, 0);
                cc::ast_builder_symbol_visibility(c, ns, "default", 7);
                cc::ast_builder_toplevel(c, ns);
                OwnedArray<uint8_t> bytes;
                bytes.resize(text.size() + 1);
                for (size_t i = 0; i < text.size(); i++)
                    bytes[i] = static_cast<uint8_t>(text.data()[i]);
                bytes[text.size()] = 0;
                cc::ast_builder_symbol_raw_data(c, ns, bytes.data(),
                                                bytes.size(), nullptr, 0);
                cc::ast_builder_symbol_flags_add(c, ns,
                                                 cc::AstSymbolFlagDefined);
                OwnedArray<TableEntry> entries;
                entries.resize(forms[form].length);
                for (TableEntry &e : entries)
                    e = {};
                entries[0] = {
                    .symbol = typeinfo_class_vtable(forms[form].library_name),
                    .value = 16};
                entries[1] = {.symbol = ns};
                if (form != 0) {
                    entries[2] = {.value = forms[form].qualifier_bits};
                    /* the pointee's object, the plain type's, made in the
                       first pass */
                    entries[3] = {.symbol = plain_objects[at]};
                }
                define_table(s, entries);
                if (pass == 0)
                    plain_objects.append(s);
            }
        }
    }
    return true;
}

} // namespace cplusplus::lowering
