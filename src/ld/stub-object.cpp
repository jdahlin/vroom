/* The in-memory stub object that defines the symbols the -O0 kernel references only in dead branches. */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- stubs for unresolved symbols (-O0 dead branches) ---------------- */

VPRIV int string_cmp(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

/*
 * The -O0 kernel references symbols that only exist in configurations
 * where -O2 would have deleted the reference.  vroom-ld retried the link
 * with an assembled stub object: each symbol becomes 64 zero bytes in
 * .data (writable so static keys work, NX so stray calls trap).  The same
 * object is synthesized here, in memory, so the result is identical to
 * that retry without running anything.
 */
VPRIV ld::Object *stub_object_create(ld::Context *ctx, const char **names,
                                     uint32_t n)
{
    size_t strsz = 1 + 3;
    for (auto name : common::vspan(names, n))
        strsz += strlen(name) + 1;
    size_t datasz = 64 * static_cast<size_t>(n);
    uint8_t *b = static_cast<uint8_t *>(ld::region_alloc(
        sizeof(ld::elf_file_header) + 5 * sizeof(ld::elf_section_header) +
        (n + 2) * sizeof(ld::elf_symbol) + strsz + 64 + datasz));
    ld::elf_file_header *eh = reinterpret_cast<ld::elf_file_header *>(b);
    ld::elf_section_header *sh = reinterpret_cast<ld::elf_section_header *>(
        b + sizeof(ld::elf_file_header));
    ld::elf_symbol *sy = reinterpret_cast<ld::elf_symbol *>(sh + 5);
    char *str = reinterpret_cast<char *>(sy + n + 2);
    char *shstr = str + strsz;
    memcpy(eh->e_ident, "\177ELF\2\1\1", 7);
    eh->e_type = 1;
    if (ctx->inputs.x86) {
        eh->e_machine = 62;
    } else {
        eh->e_machine = 183;
    }
    eh->e_shoff = sizeof(ld::elf_file_header);
    eh->e_shnum = 5;
    eh->e_shstrndx = 1;
    /* shstr: "\0.text\0.data\0.symtab\0" in a small separate buffer */
    memcpy(shstr, "\0.text\0.data\0.symtab\0.strtab\0", 30);
    sh[1] = VCC_LITERAL(ld::elf_section_header, .sh_name = 22,
                        .sh_type = ld::SHT_STRTAB,
                        .sh_offset = (uint64_t)(shstr - (char *)b),
                        .sh_size = 30, .sh_addralign = 1);
    sh[2] = VCC_LITERAL(
        ld::elf_section_header, .sh_name = 1, .sh_type = ld::SHT_PROGBITS,
        .sh_flags = ld::SHF_ALLOC | ld::SHF_EXECINSTR, .sh_addralign = 4);
    sh[3] = VCC_LITERAL(ld::elf_section_header, .sh_name = 7,
                        .sh_type = ld::SHT_PROGBITS,
                        .sh_flags = ld::SHF_ALLOC | ld::SHF_WRITE,
                        .sh_offset = (uint64_t)(shstr + 32 - (char *)b),
                        .sh_size = datasz, .sh_addralign = 16);
    sh[4] = VCC_LITERAL(
        ld::elf_section_header, .sh_name = 13, .sh_type = ld::SHT_SYMTAB,
        .sh_offset = (uint64_t)((uint8_t *)sy - b),
        .sh_size = (n + 2) * sizeof(ld::elf_symbol), .sh_link = 1, .sh_info = 2,
        .sh_addralign = 8, .sh_entsize = sizeof(ld::elf_symbol));
    /* the symbol strtab shares section 1 in the real object; here it's separate memory */
    str[0] = 0;
    memcpy(str + 1, "$d", 3);
    size_t so = 4;
    sy[1] = VCC_LITERAL(ld::elf_symbol, .st_name = 1,
                        .st_info = ld::STB_LOCAL << 4 | ld::STT_NOTYPE,
                        .st_shndx = 3);
    for (uint32_t i = 0; i < n; i++) {
        size_t l = strlen(names[i]);
        memcpy(str + so, names[i], l + 1);
        sy[i + 2] = VCC_LITERAL(ld::elf_symbol, .st_name = (uint32_t)so,
                                .st_info = ld::STB_GLOBAL << 4 | ld::STT_NOTYPE,
                                .st_shndx = 3, .st_value = 64 * (uint64_t)i);
        so += l + 1;
    }
    ld::Object *o = static_cast<ld::Object *>(ld::region_alloc(sizeof *o));
    o->path = "<vroom-stubs>";
    o->file_bytes = b;
    o->size = static_cast<size_t>(reinterpret_cast<uint8_t *>(shstr) + 32 +
                                  datasz - b);
    o->section_headers = sh;
    o->section_header_count = 5;
    o->section_name_table = shstr;
    o->symbols = sy;
    o->symbol_count = n + 2;
    o->first_global_index = 2;
    o->string_table = str;
    o->global_slots =
        static_cast<uint32_t *>(ld::region_alloc(n * sizeof(uint32_t)));
    return o;
}

} // namespace ld
