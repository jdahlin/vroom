/* vcc front end: record layout (clang's ItaniumRecordLayoutBuilder, AArch64) */
#include <algorithm>
#include "common/keep-extremum.h"
#include <bit>
#include "cc-internal.h"

namespace cc
{

/* ---------------- record layout (clang ItaniumRecordLayoutBuilder, AArch64) ---------------- */

static uint64_t layout_align_to(uint64_t v, uint64_t a)
{
    if (a) {
        return (v + a - 1) / a * a;
    }
    return v;
}

struct RecordLayout {
    bool is_union, packed, ms_struct;
    uint64_t last_unit; /* Microsoft bit-field storage-unit size, or zero */
    uint64_t max_field_align; /* bits; #pragma pack */
    uint64_t data_size, size; /* bits */
    uint64_t unfilled;        /* bits unfilled in the last bit-field unit */
    uint64_t align, unpacked_align; /* bits */
    uint64_t padded_field_size;
    bool too_large; /* a field ends past record_size_limit */
};

/* clang's limit: a record is smaller than 2^60 bytes (here in bits) */
inline constexpr uint64_t record_size_limit = uint64_t{1} << 63;

static void layout_update(cc::RecordLayout *l, uint64_t a, uint64_t ua)
{
    common::keep_max(l->align, a);
    common::keep_max(l->unpacked_align, ua);
}

/* field attrs: aligned (bytes), packed */
static void layout_bitfield_place(cc::Context *c, cc::RecordLayout *l,
                                  cc::Field *f, uint32_t fattr_align,
                                  bool fpacked)
{
    bool packed = l->packed || fpacked;
    uint64_t fsize = f->width;
    uint64_t unit = cc::type_size(c, f->ty) * 8;
    uint64_t falign = static_cast<uint64_t>(cc::type_alignment(c, f->ty)) * 8;
    uint64_t off = 0, ufalign = 0,
             explicit_align = static_cast<uint64_t>(fattr_align) * 8;
    uint64_t ufoff = 0;
    uint64_t mfa = l->max_field_align;

    if (l->ms_struct) {
        falign = unit;
        if (l->last_unit != unit || l->unfilled < fsize) {
            if (!l->last_unit && !fsize)
                falign = 1; /* zero-width after a non-bitfield has no effect */
            l->unfilled = 0;
            l->last_unit = 0;
        }
    }
    if (l->is_union) {
        off = 0;
    } else {
        off = l->data_size - l->unfilled;
    }
    /* AArch64: useBitFieldTypeAlignment and useZeroLengthBitfieldAlignment */
    ufalign = falign;
    if (packed && fsize != 0)
        falign = 1; /* bits: a packed bit-field starts anywhere */
    if (explicit_align) {
        if (!(falign > explicit_align)) {
            falign = explicit_align;
        }
        if (!(ufalign > explicit_align)) {
            ufalign = explicit_align;
        }
    }
    if (mfa && fsize) {
        if (!(ufalign < mfa)) {
            ufalign = mfa;
        }
        if (packed)
            falign = ufalign;
        else {
            if (!(falign < mfa)) {
                falign = mfa;
            }
        }
    }
    if (l->ms_struct && l->is_union)
        falign = ufalign = 1;
    ufoff = off;
    if (l->ms_struct) {
        if (!fsize || fsize > l->unfilled) {
            off = cc::layout_align_to(off, falign);
            l->unfilled = 0;
        }
    } else {
        bool allow_pad = mfa == 0;

        bool exp = explicit_align &&
                   (mfa == 0 ||
                    explicit_align <= mfa); /* useExplicitBitFieldAlignment */

        if (fsize == 0 || (allow_pad && (off & (falign - 1)) + fsize > unit))
            off = cc::layout_align_to(off, falign);
        else if (exp)
            off = cc::layout_align_to(off, explicit_align);
        if (fsize == 0 || (allow_pad && (ufoff & (ufalign - 1)) + fsize > unit))
            ufoff = cc::layout_align_to(ufoff, ufalign);
        else if (exp)
            ufoff = cc::layout_align_to(ufoff, explicit_align);
    }
    f->off = off;
    f->align = static_cast<uint32_t>((falign + 7) / 8);
    if (l->is_union) {
        uint64_t rs = 0;
        if (l->ms_struct) {
            if (fsize) {
                rs = unit;
            } else {
                rs = 8;
            }
        } else {
            rs = cc::layout_align_to(fsize, 8);
        }

        common::keep_max(l->data_size, rs);
    } else if (l->ms_struct && fsize) {
        if (!l->unfilled)
            l->data_size = off + unit, l->unfilled = unit;
        l->unfilled -= fsize;
        l->last_unit = unit;
    } else {
        uint64_t ns = off + fsize;

        l->last_unit = 0;

        l->data_size = cc::layout_align_to(ns, 8);
        l->unfilled = l->data_size - ns;
    }
    common::keep_max(l->size, l->data_size);
    if (!l->ms_struct && c->o->target != pp::PpLinuxAarch64 && !f->name)
        falign = ufalign =
            8; /* Apple (no useZeroLengthBitfieldAlignment): unnamed bit-fields leave the record's alignment */
    cc::layout_update(l, falign, ufalign);
}

static void layout_field_place(cc::Context *c, cc::RecordLayout *l,
                               cc::Field *f, uint32_t fattr_align, bool fpacked)
{
    uint64_t off = 0, fsize = 0, falign = 0, ualign = 0, palign = 8;
    bool packed = false;

    if (f->bitfield) {
        cc::layout_bitfield_place(c, l, f, fattr_align, fpacked);
        return;
    }
    if (l->is_union) {
        off = 0;
    } else {
        off = l->data_size;
    }
    l->unfilled = 0;
    l->last_unit = 0;
    falign = static_cast<uint64_t>(cc::type_alignment(c, f->ty)) * 8;
    if (l->ms_struct) {
        /* ms_struct (MinGW's default): a builtin scalar type, arrays and typedefs resolved, is
		   aligned to its size when that is a power of 2, whatever a typedef says (clang: not an
		   enum, pointer, _BitInt, _Atomic or record) */
        cc::AstQualifiedType b = f->ty;
        int k = 0;

        while (cc::type_is_array(c, b))
            b = AST_TYPE(c, b)->base;
        k = AST_TYPE_KIND(c, b);
        if (k >= cc::AstTypeBool && k <= cc::AstTypeFloat128 &&
            !AST_TYPE(c, b)->n &&
            !(AST_TYPE(c, b)->flags & cc::AstTypeFlagAtomic)) {
            uint64_t sz = cc::type_size(c, b) * 8u;

            if (sz > falign && std::has_single_bit(sz))
                falign = sz;
        }
    }
    if (cc::type_is_array(c, f->ty) &&
        (AST_TYPE(c, f->ty)->flags & cc::AstTypeFlagIncomplete)) {
        fsize = 0;
    } else {
        fsize = cc::type_size(c, f->ty) * 8;
    }
    packed = l->packed || fpacked;
    ualign = falign;
    if (fattr_align) {
        uint64_t m = static_cast<uint64_t>(fattr_align) * 8;

        if (!(palign > m)) {
            palign = m;
        }
        if (!(ualign > m)) {
            ualign = m;
        }
    }
    if (l->max_field_align) {
        if (!(palign < l->max_field_align)) {
            palign = l->max_field_align;
        }
        if (!(ualign < l->max_field_align)) {
            ualign = l->max_field_align;
        }
    }
    if (packed) {
        falign = palign;
    } else {
        falign = ualign;
    }
    off = cc::layout_align_to(off, falign);
    if (off >= record_size_limit || fsize >= record_size_limit - off) {
        l->too_large = true;
        off = fsize = 0;
    }
    f->off = off;
    f->align = static_cast<uint32_t>((falign + 7) / 8);
    if (l->is_union) {
        common::keep_max(l->data_size, fsize);
    } else {
        l->data_size = off + fsize;
    }
    common::keep_max(l->padded_field_size, off + fsize);
    common::keep_max(l->size, l->data_size);
    cc::layout_update(l, falign, ualign);
}

/* fa[i]/fp[i]: per-field aligned() and packed attributes */
CC_PRIVATE void layout_record(cc::Context *c, cc::Tag *r, const uint32_t *fa,
                              const uint8_t *fp)
{
    /* clang's RecordDecl::isMsStruct: ms_struct, #pragma ms_struct on or -mms-bitfields (Windows'
	   default), unless gcc_struct */
    bool ms = !(r->flags & cc::AstRecordFlagGccStruct) &&
              ((r->flags & cc::AstRecordFlagMsStruct) || c->o->ms_bitfields);
    cc::RecordLayout l = {.is_union = (r->flags & cc::AstRecordFlagUnion) != 0,
                          .packed = (r->flags & cc::AstRecordFlagPacked) != 0,
                          .ms_struct = ms,
                          .align = 8,
                          .unpacked_align = 8};

    if (c->npack && c->pack[c->npack - 1])
        l.max_field_align = static_cast<uint64_t>(c->pack[c->npack - 1]) * 8;
    for (uint32_t i = 0; i < r->nfield; i++)
        cc::layout_field_place(c, &l, &r->f[i], fa ? fa[i] : 0,
                               fp ? fp[i] : false);
    r->ualign = static_cast<uint32_t>(l.align / 8);
    if (r->maxalign)
        cc::layout_update(&l, static_cast<uint64_t>(r->maxalign) * 8,
                          static_cast<uint64_t>(r->maxalign) * 8);
    common::keep_max(l.size, l.padded_field_size);
    l.size = cc::layout_align_to(l.size, l.align);
    if (l.too_large || l.size >= record_size_limit) {
        cc::report_error(
            c, r->loc,
            "structure '%.*s' is too large, which exceeds "
            "maximum allowed size of %llu bytes",
            CC_IDENTIFIER(r->name),
            static_cast<unsigned long long>(record_size_limit / 8));
        l.size = l.align;
    }
    r->size = l.size / 8;
    r->align = static_cast<uint32_t>(l.align / 8);
    c->types.ty[r->ty].size = r->size;
    c->types.ty[r->ty].align = r->align;
}

} // namespace cc
