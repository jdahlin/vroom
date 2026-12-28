/*
 * The WebAssembly C ABI (tool-conventions BasicCABI.md, as clang's
 * WebAssemblyABIInfo applies it): how a C type is passed and returned.
 *
 * - A scalar of up to 8 bytes is one value: i32 for an integer or pointer of
 *   up to 4 bytes, i64 above, f32, f64.
 * - __int128, a _BitInt of 65 to 128 bits and binary128 (long double,
 *   __float128) are two i64 as an argument, low word first, and come back in
 *   memory the caller provides, its address the first parameter.
 * - An empty record passes nothing.  A record with one member of scalar type
 *   and no padding (through nested records and arrays of one element) is
 *   that member.  Every other record, a _Complex among them, is the address
 *   of the caller's copy as an argument, and comes back in the caller's
 *   memory as a result.
 * - An unnamed argument of a variadic call is in a buffer the caller makes,
 *   whose address is one more parameter, the last: what is a value above is
 *   there at its alignment, what is by address is its address.
 */
#include <algorithm>
#include "../../../codegen/codegen-internal.h"
#include "../../../codegen/walk/walk.h"
#include "arch/wasm/features.h"
namespace codegen
{

namespace
{
bool wasm_abi_is_empty(cc::Unit *c, cc::AstQualifiedType t);

/* clang's isEmptyField: an unnamed bit-field, or a member (through arrays)
   that is an empty record */
bool wasm_abi_field_is_empty(cc::Unit *c, const cc::Field &field)
{
    if (field.bitfield)
        return !field.name;
    cc::AstQualifiedType t = field.ty;
    while (codegen_type_is_array(c, t)) {
        if (!ast_type(c, t)->n)
            return true;
        t = ast_type(c, t)->base;
    }
    return codegen_type_is_record(c, t) && wasm_abi_is_empty(c, t);
}

/* clang's isEmptyRecord: every field is empty */
bool wasm_abi_is_empty(cc::Unit *c, cc::AstQualifiedType t)
{
    const cc::Tag *tag = &c->types.tags[ast_type(c, t)->aux];

    return std::ranges::all_of(tag->fields_range(), [c](const auto &field) {
        return wasm_abi_field_is_empty(c, field);
    });
}

/* clang's isSingleElementStruct: the one member the record, a union too, is
   passed as */
bool wasm_abi_single_element(cc::Unit *c, cc::AstQualifiedType t,
                             cc::AstQualifiedType *element)
{
    const cc::Ctype *type = ast_type(c, t);
    const cc::Tag *tag = &c->types.tags[type->aux];
    bool found = false;

    if (!codegen_type_is_record(c, t) ||
        (tag->flags & (cc::AstRecordFlagFlexible | cc::AstRecordFlagComplex)))
        return false;
    for (const auto &field : tag->fields_range()) {
        cc::AstQualifiedType member = field.ty;

        if (wasm_abi_field_is_empty(c, field))
            continue;
        /* (a bit-field counts as its declared type, as in clang) */
        if (found)
            return false;
        while (codegen_type_is_array(c, member)) {
            if (ast_type(c, member)->n != 1)
                return false;
            member = ast_type(c, member)->base;
        }
        if (codegen_type_is_record(c, member)) {
            if (!wasm_abi_single_element(c, member, element))
                return false;
        } else {
            *element = member;
        }
        found = true;
    }
    /* (no padding around it) */
    return found && codegen_type_size(c, *element) == codegen_type_size(c, t);
}
} // namespace

VPRIV void wasm_abi_classify(cc::Unit *c, cc::AstQualifiedType t,
                             WalkArgument *a, bool unnamed)
{
    uint64_t size = codegen_type_size(c, t);

    memset(a, 0, sizeof *a);
    a->is_unnamed = unnamed;
    a->align = std::max(codegen_type_alignment(c, t), uint32_t{1});
    if (codegen_type_is_record(c, t)) {
        cc::AstQualifiedType element = t;

        a->is_record = true;
        if (!size || wasm_abi_is_empty(c, t))
            return;
        /* (clang's useFirstFieldIfTransparentUnion: a transparent union
           is passed as its first member) */
        bool as_member = false;
        if (ast_type(c, t)->flags & cc::AstTypeFlagTransparent) {
            const cc::Tag *tag = &c->types.tags[ast_type(c, t)->aux];

            auto fields = tag->fields_range();

            if (fields.begin() != fields.end()) {
                element = (*fields.begin()).ty;
                as_member = !codegen_type_is_record(c, element) &&
                            codegen_type_size(c, element) == size;
            }
        }
        if (!as_member && !wasm_abi_single_element(c, t, &element)) {
            a->is_in_memory = true;
            a->size = size;
            return;
        }
        /* (the member's bytes are the record's: its slot is read as it is) */
        t = element;
        a->is_single_element = true;
    }
    int k = ast_type_kind(c, t);
    if (codegen_type_is_array(c, t) || codegen_type_is_bitint_big(c, t) ||
        (codegen_type_is_vector(c, t) && size != 16) || size > 16) {
        /* (a _BitInt over 128 bits, as clang where it has them; a vector that
           is not one v128: in memory, which no other compiler defines) */
        a->is_in_memory = true;
        a->size = size;
        return;
    }
    a->size = size;
    if (codegen_type_is_externref(c, t)) {
        a->is_externref = true;
        a->eightbyte_count = 1;
        a->classes[0] = a->classes[1] = WalkArgumentInteger;
        return;
    }
    if (codegen_type_is_vector(c, t)) {
        /* (a record that is its one vector or binary128 member is that
           value in every way: 16 bytes in its slot) */
        a->is_record = false;
        a->is_vector = true;
        a->is_simd = (c->o->wasm_features & ::wasm::FeatureSimd128) != 0;
        a->eightbyte_count = 1;
        a->classes[0] = a->classes[1] = WalkArgumentSse;
        return;
    }
    if (k == cc::AstTypeLongDouble || k == cc::AstTypeFloat128) {
        /* (binary128's value is a vector of 16 bytes, SPEC-vir.md 7.6; its
           alignment is the type's: 8 for emscripten, where an unnamed one
           follows a double without padding) */
        a->is_record = false;
        a->is_vector = true;
        a->eightbyte_count = 1;
        a->classes[0] = a->classes[1] = WalkArgumentSse;
        return;
    }
    if (size > 8) {
        a->align = 16;
        a->eightbyte_count = 2;
        a->classes[0] = a->classes[1] = WalkArgumentInteger;
        return;
    }
    a->eightbyte_count = 1;
    a->classes[0] = a->classes[1] = WalkArgumentInteger;
    if (codegen_type_is_float(c, t))
        a->classes[0] = a->classes[1] = WalkArgumentSse;
}

namespace
{
char wasm_abi_piece_letter(const WalkArgument &piece)
{
    if (piece.is_externref)
        return 'e';
    if (piece.classes[0] == WalkArgumentSse) {
        if (piece.size == 4)
            return 'f';
        return 'd';
    }
    if (piece.eightbyte_count == 1 && piece.size <= 4)
        return 'i';
    return 'l';
}

char wasm_abi_address_letter(const cc::Unit *c)
{
    if (c->o->target == pp::PpWasm32)
        return 'i';
    return 'l';
}
} // namespace

VPRIV void wasm_abi_parameter_letters(cc::Unit *c, cc::AstQualifiedType t,
                                      common::vector<char> *letters)
{
    WalkArgument a{};

    wasm_abi_classify(c, t, &a, false);
    if (a.is_in_memory) {
        letters->push_back(wasm_abi_address_letter(c));
    } else if (a.is_simd) {
        letters->push_back('v');
    } else if (a.is_vector) {
        letters->push_back('l');
        letters->push_back('l');
    } else {
        for (int piece = 0; piece < a.eightbyte_count; piece++)
            letters->push_back(wasm_abi_piece_letter(a));
    }
}

VPRIV void wasm_abi_function_signature(cc::Unit *c, cc::AstQualifiedType type,
                                       common::vector<char> *parameters,
                                       char *result)
{
    const cc::Ctype *function = ast_type(c, type);
    const char address = wasm_abi_address_letter(c);
    WalkArgument a{};

    parameters->clear();
    *result = 0;
    if (ast_type_kind(c, function->base) != cc::AstTypeVoid) {
        wasm_abi_classify(c, function->base, &a, false);
        if (a.is_simd)
            *result = 'v';
        else if (a.is_in_memory || a.is_vector || a.eightbyte_count > 1)
            parameters->push_back(address);
        else if (a.eightbyte_count)
            *result = wasm_abi_piece_letter(a);
    }
    for (uint32_t i = 0; i < function->n; i++)
        wasm_abi_parameter_letters(c, c->types.params[function->aux + i],
                                   parameters);
    if (function->flags & cc::AstTypeFlagVariadic)
        parameters->push_back(address);
}

} // namespace codegen
