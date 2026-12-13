/* ms-exceptions.cpp: throw-expressions on the Microsoft ABI (lower-internal.h; doc/PLAN-msvc.md EW1) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/*
 * [ext:microsoft] What cl.exe's runtime reads of a throw (libvccrt's __cxa_throw gives it _CxxThrowException(object, &ThrowInfo)): the
 * ThrowInfo's attributes, its destructor, and an array of CatchableTypes, each with the type's descriptor
 * (a type_info-like object whose name is the decorated type), the object's size and its copy constructor.
 * Every address inside is a 32-bit image-relative one on x64 (.rva).
 */

static void ms_put32(OwnedArray<uint8_t> &bytes, uint32_t value)
{
    for (uint32_t k = 0; k < 4; k++)
        bytes.append(static_cast<uint8_t>(value >> (8 * k)));
}

static void ms_text(common::Buffer *out, const char *text)
{
    common::buffer_string_append(out, text);
}

static void ms_decimal(common::Buffer *out, uint64_t value)
{
    std::array<char, 24> digits;
    size_t n = 0;
    do {
        digits[n++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value);
    while (n)
        common::buffer_append(out, &digits[--n], 1);
}

/* a defined COMDAT object of the bytes (padded to 8-byte units) and relocations */
uint32_t CLowering::ms_data_object(const OwnedBuffer &name,
                                   OwnedArray<uint8_t> &bytes,
                                   const OwnedArray<cc::RawRelocation> &rel)
{
    cc::AstQualifiedType vp = pointer_to(void_type);
    while (bytes.size() % 8)
        bytes.append(0);
    cc::AstQualifiedType array =
        cc::ast_builder_type_array(c, vp, bytes.size() / 8, true);
    uint32_t s = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, name.data(), name.size(), array,
        cc::AstStorageNone,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagLinkonce |
            cc::AstSymbolFlagWeak | cc::AstSymbolFlagComdat,
        0);
    cc::ast_builder_toplevel(c, s);
    cc::ast_builder_symbol_raw_data(c, s, bytes.data(), bytes.size(),
                                    rel.data(), rel.size());
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    return s;
}

/* the type descriptor of a type thrown or caught: ??_R0 <name> @8 = { &type_info::`vftable', 0,
   ".<name>\0" }, a COMDAT object (cl.exe's handlers compare the name, so each TU has its own) */
uint32_t CLowering::ms_type_descriptor(QualifiedType object, TokenIndex at,
                                       OwnedBuffer *name_out)
{
    OwnedBuffer encoding;
    if (!microsoft_type_encoding(analysis, tokens, object, encoding.get()))
        return fail("a thrown or caught type whose Microsoft name is not "
                    "written",
                    at);
    cc::AstQualifiedType vp = pointer_to(void_type);
    OwnedBuffer descriptor_name;
    ms_text(descriptor_name.get(), "??_R0");
    common::buffer_append(descriptor_name.get(), encoding.data(),
                          encoding.size());
    ms_text(descriptor_name.get(), "@8");
    if (name_out)
        common::buffer_append(name_out->get(), descriptor_name.data(),
                              descriptor_name.size());
    for (size_t i = 0; i < ms_descriptor_types.size(); i++)
        if (ms_descriptor_types[i] == object.unqualified())
            return ms_descriptors[i];
    if (!ms_type_info_vftable) {
        ms_type_info_vftable = cc::ast_builder_symbol(
            c, cc::AstSymbolVariable, "??_7type_info@@6B@", 18,
            cc::ast_builder_type_array(c, vp, 1, true), cc::AstStorageExtern,
            cc::AstSymbolFlagGlobal, 0);
        cc::ast_builder_toplevel(c, ms_type_info_vftable);
    }
    cc::ast_builder_symbol_flags_add(c, ms_type_info_vftable,
                                     cc::AstSymbolFlagUsed);
    OwnedArray<uint8_t> bytes;
    OwnedArray<cc::RawRelocation> relocations;
    for (uint32_t k = 0; k < 16; k++)
        bytes.append(0);
    relocations.append({.offset = 0,
                        .reference = ms_type_info_vftable,
                        .addend = 0,
                        .size = 8});
    bytes.append('.');
    for (size_t i = 0; i < encoding.size(); i++)
        bytes.append(static_cast<uint8_t>(encoding.data()[i]));
    bytes.append(0);
    uint32_t descriptor = ms_data_object(descriptor_name, bytes, relocations);

    ms_descriptor_types.append(object.unqualified());
    ms_descriptors.append(descriptor);
    return descriptor;
}

uint32_t CLowering::exception_type_object(TypeIndex t, TokenIndex at)
{
    if (cc::ast_builder_exceptions_ms(c))
        return ms_type_descriptor(QualifiedType::make(t, cv_none), at, nullptr);
    return typeinfo(t, at);
}

/* the non-virtual bases of class k at offset at, each once, deepest last: (class, offset) */
static void ms_bases(const SemanticAnalysis &analysis, EntityIndex k,
                     uint64_t at, OwnedArray<EntityIndex> &classes,
                     OwnedArray<uint64_t> &offsets)
{
    for (EntityIndex specifier : analysis.bases_of(analysis.entity_table[k])) {
        const Entity &b = analysis.entity_table[specifier];
        EntityIndex of = analysis.type_table[b.type.unqualified()].entity;
        classes.append(of);
        offsets.append(at + b.details().offset);
        ms_bases(analysis, of, at + b.details().offset, classes, offsets);
    }
}

/* one CatchableType: { properties, &descriptor, {offset, -1, 0}, size, copy constructor } */
uint32_t CLowering::ms_catchable_type(QualifiedType type, TokenIndex at,
                                      uint64_t offset, uint64_t size,
                                      bool simple)
{
    OwnedBuffer descriptor_name;
    uint32_t descriptor = ms_type_descriptor(type, at, &descriptor_name);
    if (!descriptor)
        return 0;
    OwnedBuffer name;
    ms_text(name.get(), "_CT");
    common::buffer_append(name.get(), descriptor_name.data(),
                          descriptor_name.size());
    ms_decimal(name.get(), offset);
    ms_text(name.get(), "_");
    ms_decimal(name.get(), size);
    OwnedArray<uint8_t> bytes;
    OwnedArray<cc::RawRelocation> relocations;
    uint32_t properties = 0;
    if (simple)
        properties = 1;
    ms_put32(bytes, properties);
    relocations.append({.offset = static_cast<uint32_t>(bytes.size()),
                        .reference = descriptor,
                        .addend = 0,
                        .size = 4,
                        .image_relative = true});
    ms_put32(bytes, 0);
    ms_put32(bytes, static_cast<uint32_t>(offset));
    ms_put32(bytes, 0xffffffffu);
    ms_put32(bytes, 0);
    ms_put32(bytes, static_cast<uint32_t>(size));
    ms_put32(bytes, 0);
    return ms_data_object(name, bytes, relocations);
}

/* the ThrowInfo of a type thrown by value that is a scalar, an enumeration or a class with a trivial
   copy constructor, no virtual functions or virtual bases (its destructor and non-virtual bases go
   in): its symbol, 0 (a refusal made) for anything else */
uint32_t CLowering::ms_throw_info(QualifiedType object, TokenIndex at,
                                  uint64_t size)
{
    const Type &r = analysis.type_table[object.unqualified()];
    bool simple = true;
    uint32_t destructor_symbol = 0;
    OwnedArray<EntityIndex> base_classes;
    OwnedArray<uint64_t> base_offsets;
    if (r.kind == Type::Kind::ClassType) {
        simple = false;
        QualifiedType element;
        if (analysis.entity_table[r.entity].details().virtual_base_count ||
            analysis.dynamic_of(r.entity))
            return fail("a thrown class with virtual functions or virtual "
                        "bases on the Microsoft ABI",
                        at);
        if (!analysis.trivial_copy_constructor(r.entity))
            return fail("a thrown class with a copy constructor on the "
                        "Microsoft ABI",
                        at);
        EntityIndex destructor = element_destructor(object, element);
        if (destructor) {
            destructor_symbol = special_callee(destructor, at);
            if (!destructor_symbol)
                return 0;
        }
        ms_bases(analysis, r.entity, 0, base_classes, base_offsets);
    } else if (r.kind != Type::Kind::Fundamental &&
               r.kind != Type::Kind::Enumeration) {
        return fail("a thrown pointer or array on the Microsoft ABI", at);
    }
    for (size_t i = 0; i < ms_thrown_types.size(); i++)
        if (ms_thrown_types[i] == object.unqualified())
            return ms_throw_infos[i];
    OwnedBuffer encoding;
    if (!microsoft_type_encoding(analysis, tokens, object, encoding.get()))
        return fail("a thrown type whose Microsoft name is not written", at);

    /* the CatchableTypeArray: { count, &catchable... }, the type itself first */
    OwnedArray<uint32_t> catchables;
    catchables.append(ms_catchable_type(object, at, 0, size, simple));
    for (size_t i = 0; i < base_classes.size(); i++)
        catchables.append(ms_catchable_type(
            analysis.entity_table[base_classes[i]].type, at, base_offsets[i],
            analysis.entity_table[base_classes[i]].object_size(), simple));
    for (uint32_t k : catchables)
        if (!k)
            return 0;
    OwnedBuffer array_name;
    ms_text(array_name.get(), "_CTA");
    ms_decimal(array_name.get(), catchables.size());
    common::buffer_append(array_name.get(), encoding.data(), encoding.size());
    OwnedArray<uint8_t> bytes;
    OwnedArray<cc::RawRelocation> relocations;
    ms_put32(bytes, static_cast<uint32_t>(catchables.size()));
    for (uint32_t k : catchables) {
        relocations.append({.offset = static_cast<uint32_t>(bytes.size()),
                            .reference = k,
                            .addend = 0,
                            .size = 4,
                            .image_relative = true});
        ms_put32(bytes, 0);
    }
    uint32_t array = ms_data_object(array_name, bytes, relocations);

    /* the ThrowInfo: { attributes, destructor, forward compatibility, &array } */
    OwnedBuffer info_name;
    ms_text(info_name.get(), "_TI1");
    common::buffer_append(info_name.get(), encoding.data(), encoding.size());
    bytes.clear();
    relocations.clear();
    ms_put32(bytes, 0);
    if (destructor_symbol)
        relocations.append({.offset = static_cast<uint32_t>(bytes.size()),
                            .reference = destructor_symbol,
                            .addend = 0,
                            .size = 4,
                            .image_relative = true});
    ms_put32(bytes, 0);
    ms_put32(bytes, 0);
    relocations.append({.offset = static_cast<uint32_t>(bytes.size()),
                        .reference = array,
                        .addend = 0,
                        .size = 4,
                        .image_relative = true});
    ms_put32(bytes, 0);
    uint32_t info = ms_data_object(info_name, bytes, relocations);
    ms_thrown_types.append(object.unqualified());
    ms_throw_infos.append(info);
    return info;
}

} // namespace cplusplus::lowering
