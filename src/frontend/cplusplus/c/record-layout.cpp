/* vcc front end: record layout: a struct's fields placed by frontend/record-placement.h */
module;

#include <stdint.h>
#include "frontend/record-placement.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* clang's limit: a record is smaller than 2^60 bytes */
inline constexpr uint64_t record_size_limit = uint64_t{1} << 60;

/* field attrs: aligned (bytes), packed.  Returns what the field aligns the
   record to */
static uint32_t layout_bitfield_place(Context *c,
                                      frontend::RecordPlacement &record,
                                      Field *f, uint32_t asked, bool packed)
{
    frontend::BitPlace place =
        record.place_bits({.size = type_size(c, f->ty),
                           .alignment = type_alignment(c, f->ty),
                           .asked = asked,
                           .width = f->width,
                           .packed = packed});
    f->off = place.bit;
    f->align = place.alignment;
    /* Apple, x86 (no useZeroLengthBitfieldAlignment): unnamed bit-fields leave
       the record's alignment */
    bool aligns = f->name || record.units ||
                  c->o->target == pp::PpLinuxAarch64 ||
                  c->o->target == pp::PpWinArm64;
    return aligns ? place.alignment : 1;
}

static uint32_t layout_field_place(Context *c,
                                   frontend::RecordPlacement &record, Field *f,
                                   uint32_t asked, bool packed, bool *too_large)
{
    uint32_t natural = type_alignment(c, f->ty);
    if (record.units) {
        /* (arrays and typedefs resolved; clang: not an enum, pointer,
           _BitInt, _Atomic or record) */
        AstQualifiedType b = f->ty;

        while (type_is_array(c, b))
            b = type_at(c, b)->base;
        AstTypeKind k = type_kind(c, b);
        if (k >= AstTypeKind::Bool && k <= AstTypeKind::Float128 &&
            !type_at(c, b)->n && !(type_at(c, b)->flags & AstTypeFlagAtomic))
            natural = record.unit_alignment(type_size(c, b), natural);
    }
    uint64_t size = 0;
    if (!type_is_array(c, f->ty) ||
        !(type_at(c, f->ty)->flags & AstTypeFlagIncomplete))
        size = type_size(c, f->ty);
    uint32_t alignment = record.member_alignment(natural, asked, packed);
    uint64_t offset = record.next_offset(alignment);
    if (offset >= record_size_limit || size >= record_size_limit - offset) {
        *too_large = true;
        offset = size = 0;
    }
    record.take(offset, size);
    f->off = offset * 8;
    f->align = alignment;
    return alignment;
}

/* the largest alignment of a member, in bytes, that #pragma pack or -fpack-struct
   allows here (0: any) */
uint32_t packing_current(const Context *c)
{
    if (c->npack && c->pack[c->npack - 1])
        return c->pack[c->npack - 1];
    return static_cast<uint32_t>(c->o->packing);
}

/* pack: packing_current() where the record's body starts; fa[i]/fp[i]: per-field
   aligned() and packed attributes */
void layout_record(Context *c, Tag *r, uint32_t pack, const uint32_t *fa,
                   const uint8_t *fp)
{
    /* clang's RecordDecl::isMsStruct: ms_struct, #pragma ms_struct on or -mms-bitfields (Windows'
	   default), unless gcc_struct */
    bool ms = !(r->flags & AstRecordFlagGccStruct) &&
              ((r->flags & AstRecordFlagMsStruct) || c->o->ms_bitfields);
    frontend::RecordPlacement record((r->flags & AstRecordFlagUnion) != 0, ms,
                                     pack);
    uint32_t alignment = 1;
    bool too_large = false;
    for (uint32_t i = 0; i < r->nfield; i++) {
        bool packed = (r->flags & AstRecordFlagPacked) || (fp && fp[i]);
        uint32_t asked = fa ? fa[i] : 0;
        common::keep_max(
            alignment,
            r->f[i].bitfield
                ? layout_bitfield_place(c, record, &r->f[i], asked, packed)
                : layout_field_place(c, record, &r->f[i], asked, packed,
                                     &too_large));
    }
    r->ualign = alignment;
    common::keep_max(alignment, static_cast<uint32_t>(r->maxalign));
    r->size = common::valign_up(record.size, alignment);
    r->align = alignment;
    if (too_large || r->size >= record_size_limit) {
        report_error(c, r->loc,
                     "structure '%.*s' is too large, which exceeds "
                     "maximum allowed size of %llu bytes",
                     identifier_length(r->name), identifier_string(r->name),
                     static_cast<unsigned long long>(record_size_limit));
        r->size = alignment;
    }
    c->types.ty[r->ty].size = r->size;
    c->types.ty[r->ty].align = r->align;
}

} // namespace cc

} // extern "C++"
