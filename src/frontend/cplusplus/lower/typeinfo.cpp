/* typeinfo.cpp: the std::type_info objects of [abi:rtti] (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* [abi:rtti]: the flags of a __vmi_class_type_info and of one of its bases
   ([impl.clang]: clang's ComputeVMIClassTypeInfoFlags) */
namespace
{
constexpr uint32_t vmi_non_diamond_repeat = 1, vmi_diamond_shaped = 2;
constexpr uint32_t base_virtual = 1, base_public = 2;
/* __pointer_type_info's flags */
constexpr uint32_t pointer_const = 1, pointer_volatile = 2;

struct SeenBases {
    OwnedArray<entity_index> direct, virtual_;
    static bool has(const OwnedArray<entity_index> &a, entity_index e)
    {
        for (entity_index s : a)
            if (s == e)
                return true;
        return false;
    }
};

uint32_t vmi_flags(const semantic_analysis &analysis, entity_index base,
                   SeenBases &seen)
{
    const entity &b = analysis.entity_table[base];
    entity_index of = analysis.type_table[b.type.unqualified()].entity;
    uint32_t flags = 0;
    if (b.virtual_base) {
        if (SeenBases::has(seen.virtual_, of))
            flags |= vmi_diamond_shaped;
        else {
            seen.virtual_.append(of);
            if (SeenBases::has(seen.direct, of))
                flags |= vmi_non_diamond_repeat;
        }
    } else {
        if (SeenBases::has(seen.direct, of))
            flags |= vmi_non_diamond_repeat;
        else {
            seen.direct.append(of);
            if (SeenBases::has(seen.virtual_, of))
                flags |= vmi_non_diamond_repeat;
        }
    }
    const entity &x = analysis.entity_table[of];
    for (entity_index base_index : analysis.bases_of(x))
        flags |= vmi_flags(analysis, base_index, seen);
    return flags;
}
} // namespace

/* a class without linkage or with internal linkage, or an instantiation
   of a template with such an argument: its symbols are local.  [impl.clang]
   not a local class that other translation units name too
   (visible_local_class: of an inline or templated function), whose virtual
   table and type information link as one */
bool CLowering::class_internal(entity_index k) const
{
    const entity &x = analysis.entity_table[k];
    return x.linkage_of_name == entity::Linkage::Internal ||
           analysis.unit_local(k) ||
           (x.linkage_of_name == entity::Linkage::none &&
            !visible_local_class(analysis.entity_table, k)) ||
           (x.instantiation &&
            analysis.type_without_external_linkage(x.type, true, true));
}

bool CLowering::typeinfo_internal(type_index t) const
{
    const struct type &r = analysis.type_table[t];
    switch (r.kind) {
    case type::Kind::ClassType:
        return class_internal(r.entity);
    case type::Kind::Enumeration: {
        const entity &x = analysis.entity_table[r.entity];
        return x.linkage_of_name == entity::Linkage::Internal ||
               x.linkage_of_name == entity::Linkage::none;
    }
    case type::Kind::Pointer:
    case type::Kind::array:
        return typeinfo_internal(r.operand.unqualified());
    case type::Kind::PointerToMember:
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
uint32_t CLowering::typeinfo(type_index t, token_index at)
{
    for (size_t i = 0; i < typeinfo_types.size(); i++)
        if (typeinfo_types[i] == t)
            return typeinfo_symbols[i];
    const struct type r = analysis.type_table[t];
    cc::AstQualifiedType vp = pointer_to(void_type);
    OwnedBuffer name;
    if (!itanium_typeinfo_name(analysis, tokens.pp, t, 0, name.get()))
        return fail("a std::type_info object whose symbol is not mangled", at);
    bool runtime = typeinfo_in_runtime(t);
    int storage = cc::AstStorageNone;
    uint32_t flags = cc::AstSymbolFlagGlobal;
    bool define = true;
    const char *library = "__class_type_info";
    uint32_t length = 2;
    entity_index k = 0;
    const DynamicClass *d = nullptr;
    switch (r.kind) {
    case type::Kind::Fundamental:
        library = "__fundamental_type_info";
        break;
    case type::Kind::ClassType: {
        k = r.entity;
        if (!analysis.entity_table[k].details().size)
            return fail("the std::type_info object of an incomplete class", at);
        d = analysis.dynamic_of(k);
        const entity &x = analysis.entity_table[k];
        if (x.details().base_count) {
            /* [impl.clang]: one public non-virtual base, dynamic as
               the class is unless it is empty */
            bool single = x.details().base_count == 1;
            if (single) {
                const entity &b =
                    analysis.entity_table
                        [analysis.class_bases[x.details().first_base]];
                entity_index be = record(b.type).entity;
                single =
                    !b.virtual_base && b.access == Access::public_ &&
                    (analysis.empty_class(be) ||
                     (analysis.dynamic_of(be) != nullptr) == (d != nullptr));
            }
            if (single) {
                library = "__si_class_type_info";
                length = 3;
            } else {
                library = "__vmi_class_type_info";
                length = 3 + 2 * x.details().base_count;
            }
        }
        break;
    }
    case type::Kind::Enumeration:
        library = "__enum_type_info";
        break;
    case type::Kind::Function:
        library = "__function_type_info";
        break;
    case type::Kind::array:
        library = "__array_type_info";
        break;
    case type::Kind::Pointer:
        library = "__pointer_type_info";
        length = 4;
        break;
    case type::Kind::PointerToMember:
        library = "__pointer_to_member_type_info";
        length = 5;
        break;
    default:
        return fail("the std::type_info object of this kind of type", at);
    }
    if (runtime) {
        storage = cc::AstStorageExtern;
        define = false;
    } else if (!rtti) {
        return fail("a std::type_info object with -fno-rtti", at);
    } else if (typeinfo_internal(t)) {
        storage = cc::AstStorageStatic;
    } else if (d && tables_elsewhere(k)) {
        storage = cc::AstStorageExtern;
        define = false;
    } else if (d && d->key_function &&
               !analysis.entity_table[d->key_function].inline_ &&
               (!analysis.entity_table[analysis.type_table[t].entity]
                     .instantiation ||
                analysis.is_explicit_specialization(
                    analysis.type_table[t].entity))) {
        if (!analysis.entity_table[d->key_function].defined) {
            storage = cc::AstStorageExtern;
            define = false;
        }
    } else {
        flags |= cc::AstSymbolFlagLinkonce | cc::AstSymbolFlagWeak |
                 cc::AstSymbolFlagComdat;
    }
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
    if (!define)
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
    cc::ast_builder_symbol_body(
        c, ns,
        cc::ast_builder_string(c, element, bytes.data(),
                               static_cast<uint32_t>(bytes.size()), 1,
                               lex::LexTokenString));
    cc::ast_builder_symbol_flags_add(c, ns, cc::AstSymbolFlagDefined);

    OwnedArray<uint32_t> runs;
    auto entry = [&](uint32_t index, uint32_t value) {
        runs.append(index);
        runs.append(index);
        runs.append(value);
    };
    auto integer = [&](uint32_t index, uint64_t value) {
        entry(index,
              cast(cc::ast_builder_integer(c, cc::ast_builder_type_ptrdiff(c),
                                           static_cast<int64_t>(value)),
                   vp, cc::AstCastIntegerToPointer));
    };
    /* the address point of the library's virtual table: after the offset
       to top and the type_info pointer ... [abi:rtti]'s "+ 16" */
    uint32_t library_vtable = typeinfo_class_vtable(library);
    entry(0,
          cast(element_address(library_vtable,
                               cc::ast_builder_type_array(c, vp, 3, true), 2),
               vp, cc::AstCastPointerToPointer));
    entry(1, string_symbol_pointer(ns, string_type, element));
    auto pointee = [&](uint32_t index, type_index p) {
        uint32_t address = typeinfo_address(p, at);
        if (!address)
            return false;
        entry(index, address);
        return true;
    };
    switch (r.kind) {
    case type::Kind::Pointer:
    case type::Kind::PointerToMember: {
        qualified_type to = r.operand;
        const struct type &pr = analysis.type_table[to.unqualified()];
        if (pr.kind == type::Kind::Function && pr.non_throwing)
            return fail("the std::type_info object of a pointer to a "
                        "noexcept function",
                        at);
        uint32_t qualifiers = 0;
        if (to.cv().has(cv_const))
            qualifiers |= pointer_const;
        if (to.cv().has(cv_volatile))
            qualifiers |= pointer_volatile;
        integer(2, qualifiers);
        if (!pointee(3, to.unqualified()))
            return 0;
        if (r.kind == type::Kind::PointerToMember &&
            !pointee(4, analysis.entity_table[r.entity].type.unqualified()))
            return 0;
        break;
    }
    case type::Kind::ClassType: {
        const entity &x = analysis.entity_table[k];
        if (length == 3 && x.details().base_count) {
            const entity &b =
                analysis
                    .entity_table[analysis.class_bases[x.details().first_base]];
            if (!pointee(2, b.type.unqualified()))
                return 0;
        } else if (x.details().base_count) {
            SeenBases seen;
            uint32_t vmi = 0;
            for (entity_index base : analysis.bases_of(x))
                vmi |= vmi_flags(analysis, base, seen);
            integer(
                2, vmi | (static_cast<uint64_t>(x.details().base_count) << 32));
            for (uint32_t i = 0; i < x.details().base_count; i++) {
                entity_index be =
                    analysis.class_bases[x.details().first_base + i];
                const entity &b = analysis.entity_table[be];
                if (!pointee(3 + 2 * i, b.type.unqualified()))
                    return 0;
                /* [abi:rtti-layout]: "__offset_flags: the low-order byte
                   are flags, the rest is the offset" ... a virtual base's
                   is its vbase offset's place in the virtual table
                   ([abi:vtable-components]), a negative number of bytes */
                auto offset = static_cast<int64_t>(b.details().offset);
                uint64_t bits = 0;
                if (b.access == Access::public_)
                    bits |= base_public;
                if (b.virtual_base) {
                    bits |= base_virtual;
                    offset = 0;
                    entity_index of = record(b.type).entity;
                    for (uint32_t j = 0; j < d->vbase_entry_count; j++)
                        if (analysis.vbase_entries[d->first_vbase_entry + j] ==
                            of)
                            offset = -8 * static_cast<int64_t>(3 + j);
                }
                bits |= static_cast<uint64_t>(offset) << 8;
                integer(4 + 2 * i, bits);
            }
        }
        break;
    }
    default:
        break;
    }
    define_array(s, array, runs);
    return s;
}

/* the address of type t's type_info object, a void * */
uint32_t CLowering::typeinfo_address(type_index t, token_index at)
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
    static const char *const codes[] = {
        "Dn", "v", "b", "w", "c",  "a", "h", "s", "t", "i",  "j",  "l", "m",
        "x",  "y", "n", "o", "Dh", "f", "d", "e", "g", "Du", "Ds", "Di"};
    static const auto forms = std::to_array<const char *const>({"", "P", "PK"});
    static const auto library_names = std::to_array<const char *const>(
        {"__fundamental_type_info", "__pointer_type_info",
         "__pointer_type_info"});
    static const auto lengths = std::to_array<const uint32_t>({2, 4, 4});
    static const auto qualifier_bits =
        std::to_array<const uint32_t>({0, 0, pointer_const});
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType element = cc::ast_builder_type_qualified(
        c, cc::ast_builder_type_basic(cc::AstTypeChar), cc::AstQualifierConst);
    uint32_t flags = cc::AstSymbolFlagGlobal;
    cc::AstQualifiedType vtable_array =
        cc::ast_builder_type_array(c, vp, 3, true);
    OwnedArray<uint32_t> plain_objects;
    for (int pass = 0; pass < 2; pass++) {
        for (size_t at = 0; at < sizeof codes / sizeof *codes; at++) {
            const char *code = codes[at];
            for (int form = 0; form < 3; form++) {
                if ((pass == 0) != (form == 0))
                    continue;
                const char *prefix = forms[static_cast<size_t>(form)];
                OwnedBuffer text;
                common::buffer_string_append(text.get(), prefix);
                common::buffer_string_append(text.get(), code);
                OwnedBuffer id;
                common::buffer_string_append(id.get(), "_ZTI");
                common::buffer_string_append(id.get(), text.data());
                cc::AstQualifiedType array = cc::ast_builder_type_array(
                    c, vp, lengths[static_cast<size_t>(form)], true);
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
                cc::ast_builder_symbol_body(
                    c, ns,
                    cc::ast_builder_string(c, element, bytes.data(),
                                           static_cast<uint32_t>(bytes.size()),
                                           1, lex::LexTokenString));
                cc::ast_builder_symbol_flags_add(c, ns,
                                                 cc::AstSymbolFlagDefined);
                OwnedArray<uint32_t> runs;
                auto entry = [&](uint32_t index, uint32_t value) {
                    runs.append(index);
                    runs.append(index);
                    runs.append(value);
                };
                uint32_t library_vtable = typeinfo_class_vtable(
                    library_names[static_cast<size_t>(form)]);
                entry(0, cast(element_address(library_vtable, vtable_array, 2),
                              vp, cc::AstCastPointerToPointer));
                entry(1, string_symbol_pointer(ns, string_type, element));
                if (form != 0) {
                    entry(2,
                          cast(cc::ast_builder_integer(
                                   c, cc::ast_builder_type_ptrdiff(c),
                                   qualifier_bits[static_cast<size_t>(form)]),
                               vp, cc::AstCastIntegerToPointer));
                    /* the pointee's object, the plain type's, made in the
                       first pass */
                    uint32_t base = plain_objects[at];
                    entry(3, cast(element_address(base,
                                                  cc::ast_builder_type_array(
                                                      c, vp, 2, true),
                                                  0),
                                  vp, cc::AstCastPointerToPointer));
                }
                define_array(s, array, runs);
                if (pass == 0)
                    plain_objects.append(s);
            }
        }
    }
    return true;
}

} // namespace cplusplus::lowering
