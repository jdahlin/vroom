/* Validation of a relocatable ELF input (every offset and size is checked before use) and its parsing into an Obj. */
module;

#include "common/bytes.h"
#include "common/attributes.h"
#include <stdarg.h>
#include <atomic>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* the bytes of a relocation's field (0: none, 4: an instruction) */
static uint32_t relocation_width(uint32_t type, uint16_t machine)
{
    if (machine == 62) /* x86-64: the fields relocation.inc writes */
        switch (type) {
        case RX8664None:
            return 0;
        case RX866464:
        case RX8664Pc64:
        case RX8664Tpoff64:
        case RX8664Dtpoff64:
        case RX8664Size64:
            return 8;
        case RX866416:
        case RX8664Pc16:
            return 2;
        case RX86648:
        case RX8664Pc8:
            return 1;
        default:
            return 4;
        }
    switch (type) {
    case ld::RAarch64None:
        return 0;
    case ld::RAarch64Abs64:
    case ld::RAarch64Prel64:
    case ld::RAarch64TlsDtprel64:
        return 8;
    case ld::RAarch64Abs16:
    case ld::RAarch64Prel16:
        return 2;
    default:
        return 4;
    }
}

/* the contents of a section of 32-bit words */
static const uint32_t *section_words(const ld::Object *o,
                                     const ld::ElfSectionHeader *h)
{
    return common::object_at<const uint32_t>(o->file_bytes + h->sh_offset);
}

/* a string table: in the file, NUL-terminated */
static bool string_table_is_valid(const ld::Object *o, uint32_t k)
{
    const ld::ElfSectionHeader *h = &o->section_headers[k];

    return h->sh_type == ld::ShtStrtab && h->sh_size &&
           o->file_bytes[h->sh_offset + h->sh_size - 1] == 0;
}

VFORMAT(2, 3)
static bool object_invalid(ld::Context *ctx, const char *fmt, ...)
{
    va_list ap{};

    if (ctx->inputs.quiet)
        return false;
    va_start(ap, fmt);
    ld::diagnostic_report(&ctx->diagnostics, "error", fmt, ap);
    va_end(ap);
    return false;
}

/* every offset, index and size the later passes use, checked once (as lld's
 * ObjFile: the message names what is wrong; the object is then dropped) */
bool object_is_valid(ld::Context *ctx, ld::Object *o,
                     const ld::ElfFileHeader *eh)
{
    uint64_t n = o->size;

    if (eh->e_shoff == 0 || eh->e_shentsize != sizeof(ld::ElfSectionHeader) ||
        eh->e_shoff % 8 || eh->e_shoff > n ||
        n - eh->e_shoff < sizeof(ld::ElfSectionHeader))
        return object_invalid(ctx, "%s: invalid section header table offset",
                              o->path);
    o->section_headers = common::object_at<const ld::ElfSectionHeader>(
        o->file_bytes + eh->e_shoff);
    /* more than 0xff00 sections: the count in sh[0].sh_size, the index in sh_link */
    uint64_t nsh = 0;
    if (eh->e_shnum) {
        nsh = eh->e_shnum;
    } else {
        nsh = o->section_headers[0].sh_size;
    }
    uint32_t shstrndx = 0;
    if (eh->e_shstrndx == ld::ShnXindex) {
        shstrndx = o->section_headers[0].sh_link;
    } else {
        shstrndx = eh->e_shstrndx;
    }

    if (nsh == 0 || nsh > (n - eh->e_shoff) / sizeof(ld::ElfSectionHeader))
        return object_invalid(
            ctx, "%s: section header table goes past the end of the file",
            o->path);
    o->section_header_count = static_cast<uint32_t>(nsh);
    for (uint32_t s = 0; s < o->section_header_count;
         s++) { /* (0 too: shstrndx and sh_link may name it) */
        const ld::ElfSectionHeader *h = &o->section_headers[s];

        if (h->sh_type != ld::ShtNobits && h->sh_type != ld::ShtNull &&
            !common::checked_range(h->sh_offset, h->sh_size, n))
            return object_invalid(
                ctx, "%s: section %u goes past the end of the file", o->path,
                s);
        if (std::popcount(h->sh_addralign) > 1)
            return object_invalid(
                ctx, "%s: section %u: sh_addralign is not a power of 2",
                o->path, s);
        /* both are 32 bits in an input section, as lld's */
        if (h->sh_addralign > UINT32_MAX)
            return object_invalid(
                ctx, "%s: section %u: sh_addralign is too large", o->path, s);
        if (h->sh_entsize > UINT32_MAX)
            return object_invalid(
                ctx, "%s: section %u: sh_entsize is too large", o->path, s);
    }
    if (shstrndx >= o->section_header_count ||
        !ld::string_table_is_valid(o, shstrndx))
        return object_invalid(ctx, "%s: invalid section name string table",
                              o->path);
    o->section_name_table = common::object_at<const char>(o->file_bytes) +
                            o->section_headers[shstrndx].sh_offset;
    uint64_t shstrsz = o->section_headers[shstrndx].sh_size;
    const ld::ElfSectionHeader *symtab = nullptr, *extended = nullptr;

    for (uint32_t s = 0; s < o->section_header_count; s++) {
        const ld::ElfSectionHeader *h = &o->section_headers[s];

        if (h->sh_name >= shstrsz)
            return object_invalid(ctx, "%s: section %u: invalid sh_name",
                                  o->path, s);
        if (h->sh_type == ld::ShtSymtab) {
            if (symtab)
                return object_invalid(ctx, "%s: more than one SHT_SYMTAB",
                                      o->path);
            symtab = h;
        }
        if (h->sh_type == ld::ShtSymtabShndx)
            extended = h;
    }
    uint64_t nsym = 0, strsz = 0;

    if (symtab) {
        if (symtab->sh_offset % 8 || symtab->sh_size % sizeof(ld::ElfSymbol))
            return object_invalid(ctx, "%s: invalid SHT_SYMTAB", o->path);
        if (symtab->sh_link >= o->section_header_count ||
            !ld::string_table_is_valid(o, symtab->sh_link))
            return object_invalid(ctx, "%s: invalid symbol string table",
                                  o->path);
        nsym = symtab->sh_size / sizeof(ld::ElfSymbol);
        if (nsym > UINT32_MAX || symtab->sh_info > nsym ||
            (nsym && symtab->sh_info == 0))
            return object_invalid(ctx, "%s: invalid sh_info in symbol table",
                                  o->path);
        strsz = o->section_headers[symtab->sh_link].sh_size;
        const auto *y = common::object_at<const ld::ElfSymbol>(
            o->file_bytes + symtab->sh_offset);

        const uint32_t *indices = nullptr;
        if (extended) {
            if (extended->sh_offset % 4 ||
                extended->sh_size != nsym * sizeof(uint32_t) ||
                extended->sh_link >= o->section_header_count ||
                &o->section_headers[extended->sh_link] != symtab)
                return object_invalid(ctx, "%s: invalid SHT_SYMTAB_SHNDX",
                                      o->path);
            indices = section_words(o, extended);
        }
        for (const auto &symbol : common::vspan(y, nsym)) {
            if (symbol.st_name >= strsz)
                return object_invalid(ctx, "%s: invalid symbol name offset",
                                      o->path);
            uint32_t x = symbol.st_shndx;

            if (x == ld::ShnXindex) {
                if (!indices)
                    return object_invalid(ctx,
                                          "%s: SHN_XINDEX without a "
                                          "SHT_SYMTAB_SHNDX section",
                                          o->path);
                x = indices[&symbol - y];
                if (x == ld::ShnUndef || x >= o->section_header_count)
                    return object_invalid(ctx, "%s: invalid section index: %u",
                                          o->path, x);
            } else if (x != ld::ShnUndef && x < ld::ShnLoreserve &&
                       x >= o->section_header_count)
                return object_invalid(ctx, "%s: invalid section index: %u",
                                      o->path, x);
        }
    }
    for (uint32_t s = 0; s < o->section_header_count; s++) {
        const ld::ElfSectionHeader *h = &o->section_headers[s];

        if (h->sh_type == ld::ShtGroup) {
            if (h->sh_offset % 4 || h->sh_size % 4 || h->sh_size < 4 ||
                !symtab || h->sh_link >= o->section_header_count ||
                &o->section_headers[h->sh_link] != symtab || h->sh_info >= nsym)
                return object_invalid(ctx, "%s: invalid SHT_GROUP section %u",
                                      o->path, s);
            const auto *w = section_words(o, h);

            for (uint64_t k = 1; k < h->sh_size / 4; k++)
                if (w[k] == 0 || w[k] >= o->section_header_count)
                    return object_invalid(
                        ctx, "%s: invalid section index in group section %u",
                        o->path, s);
            continue;
        }
        if (h->sh_type != ld::ShtRela)
            continue;
        if (h->sh_offset % 8 || h->sh_size % sizeof(ld::ElfRela) ||
            h->sh_info >= o->section_header_count)
            return object_invalid(ctx, "%s: invalid relocation section %u",
                                  o->path, s);
        const ld::ElfSectionHeader *t = &o->section_headers[h->sh_info];
        const auto *r =
            common::object_at<const ld::ElfRela>(o->file_bytes + h->sh_offset);
        /* (its size is that of what it holds: once that is read) */
        const bool is_sized =
            t->sh_type != ld::ShtNobits && !(t->sh_flags & ld::ShfCompressed);

        for (uint64_t k = 0; k < h->sh_size / sizeof(ld::ElfRela); k++) {
            if ((r[k].r_info >> 32) >= nsym && (r[k].r_info >> 32))
                return object_invalid(
                    ctx, "%s: invalid symbol index in relocation section %u",
                    o->path, s);
            uint32_t w = ld::relocation_width(
                static_cast<uint32_t>(r[k].r_info), eh->e_machine);

            if (is_sized &&
                (r[k].r_offset > t->sh_size || t->sh_size - r[k].r_offset < w))
                return object_invalid(
                    ctx,
                    "%s: relocation at 0x%llx is past the end of section %u",
                    o->path, (unsigned long long)r[k].r_offset, h->sh_info);
        }
    }
    return true;
}

void object_parse(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects[i];
    if (!o->file_bytes) {
        o->file_bytes = ld::file_map(ctx, o->path, &o->size);
        o->mapped = true;
        if (!o->file_bytes)
            return;
    }
    if ((std::bit_cast<uintptr_t>(o->file_bytes) & 7) && !o->mapped) {
        /* a member of a regular archive (at 4 mod 8, after its header): the headers need 8-byte alignment */
        auto *c = static_cast<uint8_t *>(ld::region_alloc(o->size));

        memcpy(c, o->file_bytes, o->size);
        o->file_bytes = c;
    }
    const auto *eh = common::object_at<const ld::ElfFileHeader>(o->file_bytes);
    if (o->size < sizeof(ld::ElfFileHeader) ||
        memcmp(eh->e_ident.data(), "\177ELF", 4) || eh->e_ident[4] != 2 ||
        eh->e_ident[5] != 1) {
        ld::error_report(ctx, "%s: not an ELF64 little-endian file", o->path);
        o->file_bytes = nullptr;
        return;
    }
    if (eh->e_type != 1 || (eh->e_machine != 183 && eh->e_machine != 62)) {
        ld::error_report(ctx, "%s: not an AArch64 or x86-64 relocatable object",
                         o->path);
        o->file_bytes = nullptr;
        return;
    }
    uint16_t m0 = 0;

    if (!std::atomic_compare_exchange_strong(&ctx->inputs.machine, &m0,
                                             eh->e_machine) &&
        m0 != eh->e_machine) {
        const char *selected = nullptr;
        if (eh->e_machine == 62) {
            selected = "x86-64";
        } else {
            selected = "AArch64";
        }
        const char *selected_2 = nullptr;
        if (m0 == 62) {
            selected_2 = "x86-64";
        } else {
            selected_2 = "AArch64";
        }
        ld::error_report(
            ctx, "%s is incompatible with the other inputs (%s, not %s)",
            o->path, selected, selected_2);
        o->file_bytes = nullptr;
        return;
    }
    if (eh->e_machine == 62)
        ctx->inputs.x86.store(
            true,
            std::
                memory_order_relaxed); /* (one machine for all inputs: checked above) */
    if (!ld::object_is_valid(ctx, o, eh)) {
        o->file_bytes = nullptr;
        return;
    }
    using Expand = ld::Rewritten (*)(ld::Context *, ld::Object *);
    static constexpr std::array<Expand, 2> forms = {
        ld::compressed_sections_expand, ld::compact_relocations_expand};
    for (const Expand expand : forms) {
        const ld::Rewritten rewritten = expand(ctx, o);
        if (rewritten == ld::Rewritten::No)
            continue;
        /* again, for what is new in it */
        if (rewritten == ld::Rewritten::Invalid ||
            !ld::object_is_valid(
                ctx, o,
                common::object_at<const ld::ElfFileHeader>(o->file_bytes))) {
            o->file_bytes = nullptr;
            return;
        }
    }
    for (const auto &section_header :
         common::vspan(o->section_headers, o->section_header_count)) {
        if (section_header.sh_type == ld::ShtSymtab) {
            o->symbols = common::object_at<const ld::ElfSymbol>(
                o->file_bytes + section_header.sh_offset);
            o->symbol_count = static_cast<uint32_t>(section_header.sh_size /
                                                    sizeof(ld::ElfSymbol));
            o->first_global_index = section_header.sh_info;
            o->string_table =
                common::object_at<const char>(o->file_bytes) +
                o->section_headers[section_header.sh_link].sh_offset;
        }
        if (section_header.sh_type == ld::ShtSymtabShndx)
            o->extended_section_indices = section_words(o, &section_header);
    }
    if (ctx->options.relocatable && o->extended_section_indices)
        ld::error_report(ctx,
                         "%s: more than 65279 sections not supported "
                         "with -r",
                         o->path);
    if (o->symbol_count > o->first_global_index)
        o->global_slots = static_cast<uint32_t *>(ld::region_alloc(
            (o->symbol_count - o->first_global_index) * sizeof(uint32_t)));
}

} // namespace ld

} // extern "C++"
