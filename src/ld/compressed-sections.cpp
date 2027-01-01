/* SHF_COMPRESSED sections (gcc's and clang's -gz): an object that has some is
 * rewritten in memory with what they hold behind it, so that the rest of the
 * linker reads one form.  The output's are not compressed. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "common/inflate.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* [gabi] Section Compression: in front of a compressed section's bytes */
struct ElfCompressionHeader {
    uint32_t ch_type, ch_reserved;
    uint64_t ch_size, ch_addralign;
};
static constexpr uint32_t compress_zlib = 1, compress_zstd = 2;

/* the header of section s; false: said why it cannot be read */
static bool compression_header_read(ld::Context *ctx, const ld::Object *o,
                                    uint32_t s, ld::ElfCompressionHeader *to)
{
    const ld::ElfSectionHeader *h = &o->section_headers[s];
    const char *name = o->section_name_table + h->sh_name;

    if ((h->sh_flags & ld::ShfAlloc) || h->sh_type == ld::ShtNobits ||
        h->sh_size < sizeof *to) {
        ld::error_report(ctx, "%s:(%s): invalid compressed section", o->path,
                         name);
        return false;
    }
    memcpy(to, o->file_bytes + h->sh_offset, sizeof *to);
    if (to->ch_type != compress_zlib) {
        ld::error_report(ctx,
                         to->ch_type == compress_zstd
                             ? "%s:(%s): compressed with zstd, which vlink "
                               "cannot read (zlib it can)"
                             : "%s:(%s): unknown compression type (%u)",
                         o->path, name, to->ch_type);
        return false;
    }
    /* (a size that no input of this length has would only take memory) */
    if (to->ch_size / common::inflate_ratio_max > h->sh_size) {
        ld::error_report(ctx, "%s:(%s): invalid compressed section", o->path,
                         name);
        return false;
    }
    return true;
}

/* its section headers are validated already; not what depends on a compressed
 * section's size */
ld::Rewritten compressed_sections_expand(ld::Context *ctx, ld::Object *o)
{
    const size_t start = common::valign_up(o->size, size_t{8});
    size_t size = start;
    bool any = false;

    for (uint32_t s = 0; s < o->section_header_count; s++) {
        ld::ElfCompressionHeader header{};
        if (!(o->section_headers[s].sh_flags & ld::ShfCompressed))
            continue;
        if (!compression_header_read(ctx, o, s, &header))
            return ld::Rewritten::Invalid;
        any = true;
        size = common::valign_up(size + header.ch_size, size_t{8});
    }
    if (!any)
        return ld::Rewritten::No;

    auto *copy = static_cast<uint8_t *>(ld::region_alloc(size));
    ld::ElfSectionHeader *headers = ld::object_copy(o, copy);
    size_t at = start;
    for (uint32_t s = 0; s < o->section_header_count; s++) {
        ld::ElfSectionHeader *h = &headers[s];
        if (!(h->sh_flags & ld::ShfCompressed))
            continue;
        ld::ElfCompressionHeader header{};
        const uint8_t *from = o->file_bytes + h->sh_offset;
        memcpy(&header, from, sizeof header);
        if (!common::zlib_decompress({from + sizeof header, from + h->sh_size},
                                     {copy + at, copy + at + header.ch_size})) {
            ld::error_report(ctx, "%s:(%s): cannot decompress the section",
                             o->path, o->section_name_table + h->sh_name);
            return ld::Rewritten::Invalid;
        }
        h->sh_flags &= ~static_cast<uint64_t>(ld::ShfCompressed);
        h->sh_offset = at;
        h->sh_size = header.ch_size;
        h->sh_addralign = header.ch_addralign;
        at = common::valign_up(at + header.ch_size, size_t{8});
    }
    ld::object_replace(o, copy, size);
    return ld::Rewritten::Yes;
}

} // namespace ld

} // extern "C++"
