/* ms-exceptions.cpp: throw-expressions on the Microsoft ABI (lower-internal.h; doc/PLAN-msvc.md EW1) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/*
 * [ext:microsoft] What cl.exe's runtime reads of a throw: _CxxThrowException(object, &ThrowInfo), the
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

/* the ThrowInfo of a type thrown by value that is a scalar or a trivial class without bases: its
   symbol, 0 (a refusal made) for anything else */
uint32_t CLowering::ms_throw_info(QualifiedType object, TokenIndex at,
                                  uint64_t size)
{
    const Type &r = analysis.type_table[object.unqualified()];
    bool simple = true;
    if (r.kind == Type::Kind::ClassType) {
        simple = false;
        uint32_t bases = 0;
        for (EntityIndex b :
             analysis.bases_of(analysis.entity_table[r.entity])) {
            (void)b;
            bases++;
        }
        QualifiedType element;
        if (bases ||
            analysis.entity_table[r.entity].details().virtual_base_count ||
            analysis.dynamic_of(r.entity))
            return fail("a thrown class with bases or virtual functions on "
                        "the Microsoft ABI",
                        at);
        if (element_destructor(object, element) ||
            !analysis.trivial_copy_constructor(r.entity))
            return fail("a thrown class that is not trivial on the Microsoft "
                        "ABI",
                        at);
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
    cc::AstQualifiedType vp = pointer_to(void_type);

    /* the type descriptor: ??_R0 <name> @8 = { &type_info::`vftable', 0, ".<name>\0" } */
    OwnedBuffer descriptor_name;
    ms_text(descriptor_name.get(), "??_R0");
    common::buffer_append(descriptor_name.get(), encoding.data(),
                          encoding.size());
    ms_text(descriptor_name.get(), "@8");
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

    /* the CatchableType: { properties, &descriptor, {0, -1, 0}, size, copy constructor } */
    OwnedBuffer catchable_name;
    ms_text(catchable_name.get(), "_CT");
    common::buffer_append(catchable_name.get(), descriptor_name.data(),
                          descriptor_name.size());
    ms_decimal(catchable_name.get(), size);
    bytes.clear();
    relocations.clear();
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
    ms_put32(bytes, 0);
    ms_put32(bytes, 0xffffffffu);
    ms_put32(bytes, 0);
    ms_put32(bytes, static_cast<uint32_t>(size));
    ms_put32(bytes, 0);
    uint32_t catchable = ms_data_object(catchable_name, bytes, relocations);

    /* the CatchableTypeArray: { 1, &catchable } */
    OwnedBuffer array_name;
    ms_text(array_name.get(), "_CTA1");
    common::buffer_append(array_name.get(), encoding.data(), encoding.size());
    bytes.clear();
    relocations.clear();
    ms_put32(bytes, 1);
    relocations.append({.offset = static_cast<uint32_t>(bytes.size()),
                        .reference = catchable,
                        .addend = 0,
                        .size = 4,
                        .image_relative = true});
    ms_put32(bytes, 0);
    uint32_t catchables = ms_data_object(array_name, bytes, relocations);

    /* the ThrowInfo: { attributes, destructor, forward compatibility, &array } */
    OwnedBuffer info_name;
    ms_text(info_name.get(), "_TI1");
    common::buffer_append(info_name.get(), encoding.data(), encoding.size());
    bytes.clear();
    relocations.clear();
    ms_put32(bytes, 0);
    ms_put32(bytes, 0);
    ms_put32(bytes, 0);
    relocations.append({.offset = static_cast<uint32_t>(bytes.size()),
                        .reference = catchables,
                        .addend = 0,
                        .size = 4,
                        .image_relative = true});
    ms_put32(bytes, 0);
    uint32_t info = ms_data_object(info_name, bytes, relocations);
    ms_thrown_types.append(object.unqualified());
    ms_throw_infos.append(info);
    return info;
}

/*
 * [except.throw]/3 on the Microsoft ABI: ({ T tmp = the initialization; _CxxThrowException(&tmp,
 * &ThrowInfo); }); the runtime copies the object out of tmp.  A rethrow is _CxxThrowException(0, 0).
 */
uint32_t CLowering::ms_throw_expression(const SemanticNode &n)
{
    auto throw_exception_node = n.as<SemanticNode::Kind::ThrowException>();
    cc::AstQualifiedType vp = pointer_to(void_type);
    std::array<cc::AstQualifiedType, 2> parameters = {vp, vp};
    if (!throw_exception_node.initialization()) {
        cc::AstQualifiedType size_type =
            cc::ast_builder_type_basic(cc::AstTypeLong);
        uint32_t none = cast(cc::ast_builder_integer(c, size_type, 0), vp,
                             cc::AstCastIntegerToPointer);
        std::array<uint32_t, 2> arguments = {none, none};
        return runtime_call(cxx_throw_exception, "_CxxThrowException",
                            void_type, {parameters.data(), 2},
                            {arguments.data(), 2});
    }
    QualifiedType object = throw_exception_node.thrown();
    cc::AstQualifiedType t = type(object, n.at), pointer = pointer_to(t);
    uint32_t info = ms_throw_info(object, n.at, analysis.size_of_type(object));
    if (!info)
        return 0;
    cc::ast_builder_symbol_flags_add(c, info, cc::AstSymbolFlagUsed);
    uint32_t info_object =
        c_variable(c, info, cc::ast_builder_type_array(c, vp, 1, true));
    address_taken(info_object);
    OwnedArray<uint32_t> items;
    uint32_t tmp = c_local(c, t);
    items.append(c_declare(c, tmp));
    uint32_t p = c_local(c, pointer);
    items.append(c_declare(c, p));
    uint32_t tmp_object = c_variable(c, tmp, t);
    address_taken(tmp_object);
    items.append(c_statement(c, assign(pointer, c_variable(c, p, pointer),
                                       address_of(tmp_object, pointer))));
    {
        Allocation bound(*this, p, pointer, count_symbol);
        uint32_t done = initialize_into(
            p, object, t, throw_exception_node.initialization(), true);
        if (!done)
            return 0;
        items.append(c_statement(c, done));
    }
    std::array<uint32_t, 2> arguments = {
        cast(c_variable(c, p, pointer), vp, cc::AstCastPointerToPointer),
        cast(cast(info_object, pointer_to(vp), cc::AstCastArrayDecay), vp,
             cc::AstCastPointerToPointer)};
    uint32_t thrown =
        runtime_call(cxx_throw_exception, "_CxxThrowException", void_type,
                     {parameters.data(), 2}, {arguments.data(), 2});
    if (!thrown)
        return 0;
    items.append(c_statement(c, thrown));
    return statement_expression(void_type, block(items));
}

} // namespace cplusplus::lowering
