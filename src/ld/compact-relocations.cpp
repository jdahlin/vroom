/* SHT_CREL (clang's -Wa,--crel): relocations as LEB128 deltas.  An object that
 * has such sections is rewritten in memory with SHT_RELA ones in their place,
 * so that the rest of the linker reads one form. */
module;

#include "common/bytes.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

static constexpr auto LD_SHT_CREL = 0x40000014u;

namespace ld
{

/* the number of relocations of a section; false: not CREL with addends */
static bool crel_header_read(const uint8_t **p, const uint8_t *end,
                             uint64_t *count, unsigned *shift)
{
    uint64_t header = 0;

    if (!common::leb128_unsigned_load(p, end, &header) || !(header & 4))
        return false;
    *count = header / 8;
    *shift = static_cast<unsigned>(header % 4);
    /* every entry takes at least one byte */
    return *count <= static_cast<uint64_t>(end - *p);
}

/* `count` entries at p into out; false: the section ends inside one */
static bool crel_decode(const uint8_t *p, const uint8_t *end, uint64_t count,
                        unsigned shift, ld::ElfRela *out)
{
    uint64_t offset = 0, addend = 0;
    uint32_t symbol = 0, type = 0;

    for (auto &rela : common::vspan(out, count)) {
        if (p >= end)
            return false;
        /* three flag bits, then the offset delta's low bits */
        uint8_t first = *p++;
        offset += static_cast<uint64_t>(first >> 3);
        if (first >= 0x80) {
            uint64_t high = 0;
            if (!common::leb128_unsigned_load(&p, end, &high))
                return false;
            offset += (high << 4) - (0x80 >> 3);
        }
        int64_t delta = 0;
        if (first & 1) {
            if (!common::leb128_signed_load(&p, end, &delta))
                return false;
            symbol += static_cast<uint32_t>(delta);
        }
        if (first & 2) {
            if (!common::leb128_signed_load(&p, end, &delta))
                return false;
            type += static_cast<uint32_t>(delta);
        }
        if (first & 4) {
            if (!common::leb128_signed_load(&p, end, &delta))
                return false;
            addend += static_cast<uint64_t>(delta);
        }
        rela.r_offset = offset << shift;
        rela.r_info = static_cast<uint64_t>(symbol) << 32 | type;
        rela.r_addend = static_cast<int64_t>(addend);
    }
    return true;
}

/* the object's bytes at `copy`, whose section headers may then be changed */
ld::ElfSectionHeader *object_copy(const ld::Object *o, uint8_t *copy)
{
    memcpy(copy, o->file_bytes, o->size);
    return static_cast<ld::ElfSectionHeader *>(static_cast<void *>(
        copy + (common::object_at<const uint8_t>(o->section_headers) -
                o->file_bytes)));
}

/* the copy stands for the object from now on; its mapping goes with it */
void object_replace(ld::Object *o, const uint8_t *copy, size_t size)
{
    if (o->mapped && !o->mapping) {
        o->mapping = o->file_bytes;
        o->mapping_size = o->size;
    }
    o->file_bytes = copy;
    o->size = size;
}

/* the object's CREL sections as RELA, in a copy of the file that has the
 * decoded entries behind it; its section headers are validated already */
ld::Rewritten compact_relocations_expand(ld::Context *ctx, ld::Object *o)
{
    uint64_t total = 0;
    bool any = false;

    for (uint32_t s = 0; s < o->section_header_count; s++) {
        const ld::ElfSectionHeader *h = &o->section_headers[s];
        if (h->sh_type != LD_SHT_CREL)
            continue;
        const uint8_t *p = o->file_bytes + h->sh_offset;
        uint64_t count = 0;
        unsigned shift = 0;
        if (!ld::crel_header_read(&p, p + h->sh_size, &count, &shift) ||
            !common::checked_add(total, count, &total) || total > UINT32_MAX) {
            ld::error_report(ctx, "%s: invalid or unsupported CREL section %u",
                             o->path, s);
            return ld::Rewritten::Invalid;
        }
        any = true;
    }
    if (!any)
        return ld::Rewritten::No;

    size_t start = (o->size + 7) & ~static_cast<size_t>(7);
    size_t size = start + static_cast<size_t>(total) * sizeof(ld::ElfRela);
    auto *copy = static_cast<uint8_t *>(ld::region_alloc(size));

    ld::ElfSectionHeader *headers = ld::object_copy(o, copy);
    size_t at = start;
    for (uint32_t s = 0; s < o->section_header_count; s++) {
        ld::ElfSectionHeader *h = &headers[s];
        if (h->sh_type != LD_SHT_CREL)
            continue;
        const uint8_t *p = o->file_bytes + h->sh_offset;
        const uint8_t *end = p + h->sh_size;
        uint64_t count = 0;
        unsigned shift = 0;
        ld::crel_header_read(&p, end, &count, &shift);
        if (!ld::crel_decode(
                p, end, count, shift,
                static_cast<ld::ElfRela *>(static_cast<void *>(copy + at)))) {
            ld::error_report(ctx, "%s: truncated CREL section %u", o->path, s);
            return ld::Rewritten::Invalid;
        }
        h->sh_type = ld::ShtRela;
        h->sh_offset = at;
        h->sh_size = count * sizeof(ld::ElfRela);
        h->sh_entsize = sizeof(ld::ElfRela);
        at += static_cast<size_t>(count) * sizeof(ld::ElfRela);
    }
    ld::object_replace(o, copy, size);
    return ld::Rewritten::Yes;
}

void object_unmap(ld::Object *o)
{
    if (!o->mapped || !o->file_bytes)
        return;
    if (o->mapping)
        ld::region_unmap(o->mapping, o->mapping_size);
    else
        ld::region_unmap(o->file_bytes, o->size);
}

} // namespace ld

} // extern "C++"
