/* Validation of a relocatable ELF input (every offset and size is checked before use) and its parsing into an Obj. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* the bytes of a relocation's field (0: none, 4: an instruction) */
static uint32_t relocation_width(uint32_t type, uint16_t machine)
{
    if (machine == 62) /* x86-64: the fields relocation.inc writes */
        switch (type) {
        case R_X86_64_NONE:
            return 0;
        case R_X86_64_64:
        case R_X86_64_PC64:
        case R_X86_64_TPOFF64:
        case R_X86_64_DTPOFF64:
        case R_X86_64_SIZE64:
            return 8;
        case R_X86_64_16:
        case R_X86_64_PC16:
            return 2;
        case R_X86_64_8:
        case R_X86_64_PC8:
            return 1;
        default:
            return 4;
        }
    switch (type) {
    case ld::R_AARCH64_NONE:
        return 0;
    case ld::R_AARCH64_ABS64:
    case ld::R_AARCH64_PREL64:
    case ld::R_AARCH64_TLS_DTPREL64:
        return 8;
    case ld::R_AARCH64_ABS16:
    case ld::R_AARCH64_PREL16:
        return 2;
    default:
        return 4;
    }
}

/* a string table: in the file, NUL-terminated */
static bool string_table_is_valid(const ld::Object *o, uint32_t k)
{
    const ld::elf_section_header *h = &o->section_headers[k];

    return h->sh_type == ld::SHT_STRTAB && h->sh_size &&
           o->file_bytes[h->sh_offset + h->sh_size - 1] == 0;
}

/* every offset, index and size the later passes use, checked once (as lld's
 * ObjFile: the message names what is wrong; the object is then dropped) */
VPRIV bool object_is_valid(ld::Context *ctx, ld::Object *o,
                           const ld::elf_file_header *eh)
{
#define LD_OBJECT_INVALID(...)                                                 \
    do {                                                                       \
        if (!ctx->inputs.quiet)                                                \
            ld::error_report(ctx, __VA_ARGS__);                                \
        return false;                                                          \
    } while (0)
    uint64_t n = o->size;

    if (eh->e_shoff == 0 || eh->e_shentsize != sizeof(ld::elf_section_header) ||
        eh->e_shoff % 8 || eh->e_shoff > n ||
        n - eh->e_shoff < sizeof(ld::elf_section_header))
        LD_OBJECT_INVALID("%s: invalid section header table offset", o->path);
    o->section_headers = reinterpret_cast<const ld::elf_section_header *>(
        o->file_bytes + eh->e_shoff);
    /* more than 0xff00 sections: the count in sh[0].sh_size, the index in sh_link */
    uint64_t nsh;
    if (eh->e_shnum) {
        nsh = eh->e_shnum;
    } else {
        nsh = o->section_headers[0].sh_size;
    }
    uint32_t shstrndx;
    if (eh->e_shstrndx == ld::SHN_XINDEX) {
        shstrndx = o->section_headers[0].sh_link;
    } else {
        shstrndx = eh->e_shstrndx;
    }

    if (nsh == 0 || nsh > (n - eh->e_shoff) / sizeof(ld::elf_section_header))
        LD_OBJECT_INVALID(
            "%s: section header table goes past the end of the file", o->path);
    o->section_header_count = static_cast<uint32_t>(nsh);
    for (uint32_t s = 0; s < o->section_header_count;
         s++) { /* (0 too: shstrndx and sh_link may name it) */
        const ld::elf_section_header *h = &o->section_headers[s];

        if (h->sh_type != ld::SHT_NOBITS && h->sh_type != ld::SHT_NULL &&
            !common::checked_range(h->sh_offset, h->sh_size, n))
            LD_OBJECT_INVALID("%s: section %u goes past the end of the file",
                              o->path, s);
        if (h->sh_addralign & (h->sh_addralign - 1))
            LD_OBJECT_INVALID(
                "%s: section %u: sh_addralign is not a power of 2", o->path, s);
        /* both are 32 bits in an input section, as lld's */
        if (h->sh_addralign > UINT32_MAX)
            LD_OBJECT_INVALID("%s: section %u: sh_addralign is too large",
                              o->path, s);
        if (h->sh_entsize > UINT32_MAX)
            LD_OBJECT_INVALID("%s: section %u: sh_entsize is too large",
                              o->path, s);
    }
    if (shstrndx >= o->section_header_count ||
        !ld::string_table_is_valid(o, shstrndx))
        LD_OBJECT_INVALID("%s: invalid section name string table", o->path);
    o->section_name_table = reinterpret_cast<const char *>(o->file_bytes) +
                            o->section_headers[shstrndx].sh_offset;
    uint64_t shstrsz = o->section_headers[shstrndx].sh_size;
    const ld::elf_section_header *symtab = nullptr;

    for (uint32_t s = 0; s < o->section_header_count; s++) {
        const ld::elf_section_header *h = &o->section_headers[s];

        if (h->sh_name >= shstrsz)
            LD_OBJECT_INVALID("%s: section %u: invalid sh_name", o->path, s);
        if (h->sh_type == ld::SHT_SYMTAB) {
            if (symtab)
                LD_OBJECT_INVALID("%s: more than one SHT_SYMTAB", o->path);
            symtab = h;
        }
    }
    uint64_t nsym = 0, strsz = 0;

    if (symtab) {
        if (symtab->sh_offset % 8 || symtab->sh_size % sizeof(ld::elf_symbol))
            LD_OBJECT_INVALID("%s: invalid SHT_SYMTAB", o->path);
        if (symtab->sh_link >= o->section_header_count ||
            !ld::string_table_is_valid(o, symtab->sh_link))
            LD_OBJECT_INVALID("%s: invalid symbol string table", o->path);
        nsym = symtab->sh_size / sizeof(ld::elf_symbol);
        if (nsym > UINT32_MAX || symtab->sh_info > nsym ||
            (nsym && symtab->sh_info == 0))
            LD_OBJECT_INVALID("%s: invalid sh_info in symbol table", o->path);
        strsz = o->section_headers[symtab->sh_link].sh_size;
        const auto *y = reinterpret_cast<const ld::elf_symbol *>(
            o->file_bytes + symtab->sh_offset);

        for (auto &symbol : common::vspan(y, nsym)) {
            if (symbol.st_name >= strsz)
                LD_OBJECT_INVALID("%s: invalid symbol name offset", o->path);
            uint16_t x = symbol.st_shndx;

            if (x == ld::SHN_XINDEX)
                LD_OBJECT_INVALID("%s: SHN_XINDEX symbols are not supported",
                                  o->path);
            if (x != ld::SHN_UNDEF && x < 0xff00 &&
                x >= o->section_header_count)
                LD_OBJECT_INVALID("%s: invalid section index: %u", o->path, x);
        }
    }
    for (uint32_t s = 0; s < o->section_header_count; s++) {
        const ld::elf_section_header *h = &o->section_headers[s];

        if (h->sh_type == ld::SHT_GROUP) {
            if (h->sh_offset % 4 || h->sh_size % 4 || h->sh_size < 4 ||
                !symtab || h->sh_link >= o->section_header_count ||
                &o->section_headers[h->sh_link] != symtab || h->sh_info >= nsym)
                LD_OBJECT_INVALID("%s: invalid SHT_GROUP section %u", o->path,
                                  s);
            const auto *w = reinterpret_cast<const uint32_t *>(o->file_bytes +
                                                               h->sh_offset);

            for (uint64_t k = 1; k < h->sh_size / 4; k++)
                if (w[k] == 0 || w[k] >= o->section_header_count)
                    LD_OBJECT_INVALID(
                        "%s: invalid section index in group section %u",
                        o->path, s);
            continue;
        }
        if (h->sh_type != ld::SHT_RELA)
            continue;
        if (h->sh_offset % 8 || h->sh_size % sizeof(ld::elf_rela) ||
            h->sh_info >= o->section_header_count)
            LD_OBJECT_INVALID("%s: invalid relocation section %u", o->path, s);
        const ld::elf_section_header *t = &o->section_headers[h->sh_info];
        const auto *r = reinterpret_cast<const ld::elf_rela *>(o->file_bytes +
                                                               h->sh_offset);

        for (uint64_t k = 0; k < h->sh_size / sizeof(ld::elf_rela); k++) {
            if ((r[k].r_info >> 32) >= nsym && (r[k].r_info >> 32))
                LD_OBJECT_INVALID(
                    "%s: invalid symbol index in relocation section %u",
                    o->path, s);
            uint32_t w = ld::relocation_width(
                static_cast<uint32_t>(r[k].r_info), eh->e_machine);

            if (t->sh_type != ld::SHT_NOBITS &&
                (r[k].r_offset > t->sh_size || t->sh_size - r[k].r_offset < w))
                LD_OBJECT_INVALID(
                    "%s: relocation at 0x%llx is past the end of section %u",
                    o->path, (unsigned long long)r[k].r_offset, h->sh_info);
        }
    }
    return true;
#undef LD_OBJECT_INVALID
}

VPRIV void object_parse(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::Object *o = ctx->inputs.objects.v[i];
    if (!o->file_bytes) {
        o->file_bytes = ld::file_map(ctx, o->path, &o->size);
        o->mapped = true;
        if (!o->file_bytes)
            return;
    }
    if ((reinterpret_cast<uintptr_t>(o->file_bytes) & 7) && !o->mapped) {
        /* a member of a regular archive (at 4 mod 8, after its header): the headers need 8-byte alignment */
        auto *c = static_cast<uint8_t *>(ld::region_alloc(o->size));

        memcpy(c, o->file_bytes, o->size);
        o->file_bytes = c;
    }
    const auto *eh =
        reinterpret_cast<const ld::elf_file_header *>(o->file_bytes);
    if (o->size < sizeof(ld::elf_file_header) ||
        memcmp(eh->e_ident, "\177ELF", 4) || eh->e_ident[4] != 2 ||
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
        const char *selected;
        if (eh->e_machine == 62) {
            selected = "x86-64";
        } else {
            selected = "AArch64";
        }
        const char *selected_2;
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
        ctx->inputs.x86 =
            true; /* (one machine for all inputs: checked above) */
    if (!ld::object_is_valid(ctx, o, eh)) {
        o->file_bytes = nullptr;
        return;
    }
    switch (ld::compact_relocations_expand(ctx, o)) {
    case ld::LD_CREL_NONE:
        break;
    case ld::LD_CREL_INVALID:
        o->file_bytes = nullptr;
        return;
    case ld::LD_CREL_EXPANDED:
        /* again, for the decoded entries */
        eh = reinterpret_cast<const ld::elf_file_header *>(o->file_bytes);
        if (!ld::object_is_valid(ctx, o, eh)) {
            o->file_bytes = nullptr;
            return;
        }
        break;
    }
    for (auto &section_header :
         common::vspan(o->section_headers, o->section_header_count)) {
        if (section_header.sh_type == ld::SHT_SYMTAB) {
            o->symbols = reinterpret_cast<const ld::elf_symbol *>(
                o->file_bytes + section_header.sh_offset);
            o->symbol_count = static_cast<uint32_t>(section_header.sh_size /
                                                    sizeof(ld::elf_symbol));
            o->first_global_index = section_header.sh_info;
            o->string_table =
                reinterpret_cast<const char *>(o->file_bytes) +
                o->section_headers[section_header.sh_link].sh_offset;
        }
    }
    if (o->symbol_count > o->first_global_index)
        o->global_slots = static_cast<uint32_t *>(ld::region_alloc(
            (o->symbol_count - o->first_global_index) * sizeof(uint32_t)));
}

} // namespace ld
