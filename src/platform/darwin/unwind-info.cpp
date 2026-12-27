/* unwind-info.cpp: the __unwind_info section, which the unwinder searches by a function's address:
 * a header, the personality routines, an index of second-level pages by their first function, the
 * LSDA table (function, LSDA), then the pages.
 *
 * The pages are of the regular kind (8 bytes a function), so that the section's size follows from
 * the counts and is known before the layout gives addresses.
 *
 * The layout: unwind_info_section_header and its relatives in
 *   https://github.com/llvm/llvm-project/blob/main/libunwind/include/mach-o/compact_unwind_encoding.h */
#include "unwind-info.h"
#include <algorithm>

namespace ld
{

namespace
{
constexpr uint32_t header_size = 28;
constexpr uint32_t index_entry_size = 12;
constexpr uint32_t lsda_entry_size = 8;
constexpr uint32_t page_header_size = 8;
constexpr uint32_t page_entry_size = 8;
constexpr uint32_t page_entries = (4096 - page_header_size) / page_entry_size;
constexpr uint32_t page_regular = 2;
} // namespace

static uint32_t page_count(uint32_t ranges)
{
    return (ranges + page_entries - 1) / page_entries;
}

static uint32_t index_offset(uint32_t personalities)
{
    return header_size + 4 * personalities;
}

static uint32_t lsda_offset(uint32_t ranges, uint32_t personalities)
{
    return index_offset(personalities) +
           index_entry_size * (page_count(ranges) + 1);
}

uint64_t unwind_info_size(uint32_t ranges, uint32_t lsdas,
                          uint32_t personalities)
{
    return uint64_t{lsda_offset(ranges, personalities)} +
           uint64_t{lsda_entry_size} * lsdas +
           uint64_t{page_header_size} * page_count(ranges) +
           uint64_t{page_entry_size} * ranges;
}

void unwind_info_append(common::Buffer *out,
                        const common::vector<UnwindRange> &ranges, uint32_t end,
                        const common::vector<uint32_t> &personalities)
{
    uint32_t count = ranges.size();
    uint32_t pages = page_count(count);
    uint32_t lsdas = 0;
    for (const UnwindRange &range : ranges)
        if (range.lsda)
            lsdas++;
    uint32_t lsda_at = lsda_offset(count, personalities.size());
    uint32_t page_at = lsda_at + lsda_entry_size * lsdas;

    /* the header; there are no common encodings: compressed pages use them */
    common::buffer_value_append<uint32_t>(out, 1); /* version */
    common::buffer_value_append<uint32_t>(out, header_size);
    common::buffer_value_append<uint32_t>(out, 0);
    common::buffer_value_append<uint32_t>(out, header_size);
    common::buffer_value_append<uint32_t>(out, personalities.size());
    common::buffer_value_append<uint32_t>(out,
                                          index_offset(personalities.size()));
    common::buffer_value_append<uint32_t>(out, pages + 1);
    for (uint32_t personality : personalities)
        common::buffer_value_append(out, personality);

    uint32_t lsda_next = lsda_at; /* the page's first function's */
    for (uint32_t i = 0; i < count; i++) {
        if (i % page_entries == 0) {
            common::buffer_value_append(out, ranges[i].function);
            common::buffer_value_append(out, page_at);
            common::buffer_value_append(out, lsda_next);
            page_at += page_header_size + page_entry_size * page_entries;
        }
        if (ranges[i].lsda)
            lsda_next += lsda_entry_size;
    }
    common::buffer_value_append(out, end);
    common::buffer_value_append<uint32_t>(out, 0);
    common::buffer_value_append(out, lsda_next);

    for (const UnwindRange &range : ranges) {
        if (!range.lsda)
            continue;
        common::buffer_value_append(out, range.function);
        common::buffer_value_append(out, range.lsda);
    }

    for (uint32_t i = 0; i < count; i++) {
        if (i % page_entries == 0) {
            uint32_t here = std::min(count - i, page_entries);
            common::buffer_value_append<uint32_t>(out, page_regular);
            common::buffer_value_append<uint16_t>(out, page_header_size);
            common::buffer_value_append(out, static_cast<uint16_t>(here));
        }
        common::buffer_value_append(out, ranges[i].function);
        common::buffer_value_append(out, ranges[i].encoding);
    }
}

} // namespace ld
