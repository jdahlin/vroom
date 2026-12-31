/* vcc code generator: AAPCS64 classification, spilling around calls */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* ---------------- AAPCS64 (floating point and HFAs in v0-v7) ---------------- */

/*
 * A homogeneous floating-point or short-vector aggregate (HFA/HVA): a
 * record (nested records and arrays included) whose leaves are 1-4 of
 * the same floating type, or 1-4 short vectors (8 or 16 bytes) of the same
 * size, with no padding; a short vector alone counts as one.  Returns the
 * member size (4, 8 or 16) and sets *n, or 0.  In *base a vector size
 * carries A64_ABI_HFA_VECTOR, so floats and vectors never mix.
 */
enum { A64AbiHfaVector = 0x100 };

/* a C++ empty class: it overlaps ([[no_unique_address]]) or pads, and is no
   member of a homogeneous aggregate (clang) */
static bool a64_abi_no_data(cc::Unit *c, cc::AstQualifiedType t)
{
    const cc::Ctype *y = ast_type(c, t);

    return y->kind == cc::AstTypeKind::Struct &&
           (c->types.tags[y->aux].flags & cc::AstRecordFlagNoData);
}

static int a64_abi_hfa_scan(cc::Unit *c, cc::AstQualifiedType t, int *base,
                            uint64_t *n)
{
    const cc::Ctype *y = ast_type(c, t);

    if (y->kind == cc::AstTypeKind::Vector) {
        int b = static_cast<int>(y->size) | A64AbiHfaVector;

        if ((y->size != 8 && y->size != 16) || (*base && *base != b))
            return 0;
        *base = b;
        *n = 1;
        return 1;
    }
    if (y->kind == cc::AstTypeKind::Bfloat16 ||
        y->kind == cc::AstTypeKind::Float16 ||
        y->kind == cc::AstTypeKind::Float ||
        y->kind == cc::AstTypeKind::Double ||
        y->kind ==
            cc::AstTypeKind::LongDouble) { /* Apple: long double is 8 bytes */
        int b = static_cast<int>(y->size);

        if (*base && *base != b)
            return 0;
        *base = b;
        *n = 1;
        return 1;
    }
    if (y->kind == cc::AstTypeKind::Array) {
        uint64_t m = 0;

        if (y->flags & (cc::AstTypeFlagVla | cc::AstTypeFlagIncomplete) ||
            !a64_abi_hfa_scan(c, y->base, base, &m))
            return 0;
        *n = m * y->n;
        return y->n > 0;
    }
    if (y->kind == cc::AstTypeKind::Struct ||
        y->kind == cc::AstTypeKind::Union) {
        const cc::Tag *g = &c->types.tags[y->aux];
        uint64_t tot = 0;

        for (const auto &entry : g->fields_range()) {
            uint64_t m = 0;

            /* Empty fields and zero-width bit-fields contribute no
			   homogeneous members. Any padding they introduce is rejected
			   by the size check below. */
            if ((entry.bitfield && !entry.width) ||
                (!entry.bitfield && codegen_type_size(c, entry.ty) == 0) ||
                (!entry.bitfield && a64_abi_no_data(c, entry.ty)))
                continue;
            if (entry.bitfield || !a64_abi_hfa_scan(c, entry.ty, base, &m))
                return 0;
            if (y->kind == cc::AstTypeKind::Union) {
                common::keep_max(tot, m);
            } else
                tot += m;
        }
        *n = tot;
        return tot > 0 && *base &&
               tot * static_cast<uint64_t>(*base & ~A64AbiHfaVector) == g->size;
    }
    return 0;
}

int a64_abi_hfa_classify(cc::Unit *c, cc::AstQualifiedType t, int *n)
{
    int base = 0;
    uint64_t m = 0;

    if (codegen_type_is_bool_vector(c, t) &&
        (ast_type(c, t)->n == 64 || ast_type(c, t)->n == 128))
        return 0;
    if (!codegen_type_is_record_like(c, t) ||
        !a64_abi_hfa_scan(c, t, &base, &m) || m > 4)
        return 0;
    *n = static_cast<int>(m);
    return base & ~A64AbiHfaVector;
}

/* a homogeneous aggregate of float or double members (no vectors, no
   half or quad precision): the member size (4 or 8), else 0 */
int a64_abi_hfa_float_classify(cc::Unit *c, cc::AstQualifiedType t, int *n)
{
    int base = 0;
    uint64_t m = 0;

    if (!codegen_type_is_record_like(c, t) ||
        !a64_abi_hfa_scan(c, t, &base, &m) || m > 4 || (base != 4 && base != 8))
        return 0;
    *n = static_cast<int>(m);
    return base;
}

/* the alignment AAPCS64 passes t by: clang's unadjusted alignment (a
 * record's fields without its own aligned(), a scalar's without a typedef's);
 * Apple's ABI takes the type's alignment */
uint32_t a64_abi_type_alignment(cc::Unit *c, cc::AstQualifiedType t)
{
    const cc::Ctype *ct = ast_type(c, t);

    if (target_is_darwin(c))
        return codegen_type_alignment(c, t);
    if (codegen_type_is_record(c, t))
        return c->types.tags[ct->aux].ualign;
    return c->types.ty[ct->canon].align;
}

} // namespace codegen

} // extern "C++"
