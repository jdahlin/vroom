/*
 * unwind-arm64.cpp: Windows arm64 unwind information (.xdata and the second
 * word of .pdata) from the .seh_* directives, for platform/win/unwind.cpp.
 *
 * A record, all of it words (Microsoft, "ARM64 exception handling", ".xdata
 * records", https://learn.microsoft.com/en-us/cpp/build/arm64-exception-handling):
 *
 *   Function Length / 4 (18 bits) | Vers (2) | X (1) | E (1) |
 *       Epilog Count (5) | Code Words (5)
 *   when both counts are 0: Extended Epilog Count (16) | Extended Code Words (8)
 *   per epilogue: Epilog Start Offset / 4 (18) | 0 (4) | Epilog Start Index (10)
 *   the unwind codes, the last instruction's of the prologue first, to a word
 *   with X: the exception handler's RVA; its data follows
 *
 * The packed forms (E, and .pdata's flags) are not used.  An epilogue whose
 * codes are the end of the prologue's, or another's, names those.  The lengths
 * and offsets are label differences the layout resolves
 * (RVccCoffWords18): a function may have alignment inside.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/span.h"
#include "obj/obj.h"

module obj;

import :internal;

extern "C++" {

namespace obj
{

namespace
{
/* unwind codes ("Unwind codes") */
constexpr uint8_t code_nop = 0xe3;
constexpr uint8_t code_end = 0xe4;

/* the most words of codes and epilogues a record says without the second
   header word */
constexpr uint32_t short_count_max = 31;
constexpr uint32_t code_words_max = 255;
constexpr uint32_t start_index_max = 1023;

using Bytes = obj::Vector<uint8_t>;

/* where the bytes from `first` on are in the codes before them, else first */
uint32_t shared_start(const Bytes &bytes, uint32_t first)
{
    const uint32_t n = bytes.size() - first;
    for (uint32_t at = 0; at + n <= first; at++) {
        if (memcmp(bytes.data() + at, bytes.data() + first, n) != 0)
            continue;
        return at;
    }
    return first;
}

void word_append(obj::ElfObj *o, uint32_t frag, uint32_t value)
{
    common::bytes_store(obj::elf_grow(o, frag, 4), value, 4);
}

/* a word whose low 18 bits are (label - begin) / 4 */
void distance_append(obj::ElfObj *o, uint32_t frag, uint32_t value,
                     uint32_t label, uint32_t begin)
{
    uint64_t at = obj::elf_frag(o, frag)->size;
    uint8_t *p = obj::elf_grow(o, frag, 4);
    common::bytes_store(p, value, 4);
    obj::elf_fixup(o, frag, at, p, RVccCoffWords18,
                   {.add = label, .sub = begin, .c = 0});
}
} // namespace

const char *coff_seh_arm64_code(obj::ElfObj *o, const uint8_t *bytes,
                                uint32_t length)
{
    if (const char *bad = obj::coff_seh_check(o))
        return bad;
    obj::CoffState *c = o->coff;
    obj::CoffSehFrame *f = &c->frames[static_cast<uint32_t>(c->current)];
    if (f->prolog_end && !f->in_epilogue)
        return "an unwind code outside a prologue or epilogue";
    obj::CoffSehArm64Code code = {.bytes = {},
                                  .length = static_cast<uint8_t>(length)};
    memcpy(code.bytes, bytes, length);
    c->arm64_codes.push_back(code);
    if (!f->in_epilogue)
        f->count_of_ops++;
    else
        c->arm64_epilogues[c->arm64_epilogues.size() - 1].count++;
    return nullptr;
}

const char *coff_arm64_unwind_info_write(obj::ElfObj *o, obj::CoffSehFrame *f,
                                         uint32_t frag, uint32_t end)
{
    obj::CoffState *c = o->coff;
    Bytes bytes{common::RegionAllocator{&o->arena}};
    auto append = [&](uint32_t k) {
        for (uint8_t byte :
             common::vspan(c->arm64_codes[k].bytes, c->arm64_codes[k].length))
            bytes.push_back(byte);
    };
    for (uint32_t k = f->count_of_ops; k-- > 0;)
        append(f->first + k);
    bytes.push_back(code_end);
    const uint32_t epilogues = c->arm64_epilogues.size() - f->first_epilogue;
    auto *starts = static_cast<uint32_t *>(common::region_push(
        &o->arena, sizeof(uint32_t) * (size_t{epilogues} + 1), 8));
    for (uint32_t i = 0; i < epilogues; i++) {
        const auto &epilogue = c->arm64_epilogues[f->first_epilogue + i];
        const uint32_t first = bytes.size();
        for (uint32_t k = 0; k < epilogue.count; k++)
            append(epilogue.first + k);
        bytes.push_back(code_end);
        starts[i] = shared_start(bytes, first);
        if (starts[i] != first)
            bytes.resize(first);
        if (starts[i] > start_index_max)
            return "too many unwind codes in a function";
    }
    while (bytes.size() % 4)
        bytes.push_back(code_nop);
    const uint32_t words = bytes.size() / 4;
    if (words > code_words_max || epilogues > UINT16_MAX)
        return "too many unwind codes in a function";
    const bool handler = f->handles_unwind || f->handles_except;
    uint32_t header = static_cast<uint32_t>(handler) << 20;
    const bool extended =
        words > short_count_max || epilogues > short_count_max;
    if (!extended)
        header |= epilogues << 22 | words << 27;
    distance_append(o, frag, header, end, f->begin_address);
    if (extended)
        word_append(o, frag, epilogues | words << 16);
    for (uint32_t i = 0; i < epilogues; i++)
        distance_append(o, frag, starts[i] << 22,
                        c->arm64_epilogues[f->first_epilogue + i].label,
                        f->begin_address);
    obj::elf_bytes(o, frag, bytes.data(), bytes.size());
    return nullptr;
}

} // namespace obj

} // extern "C++"
