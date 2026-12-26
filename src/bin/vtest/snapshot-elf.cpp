/*
 * What a snapshot probe records of an ELF64 object (snapshot formats ElfSummary and ObjectSections):
 *   ElfSummary      "reloc TYPE SYMBOL" for each relocation that is a GOT or TLS kind (aarch64), and
 *                   "sym NAME TYPE BIND VISIBILITY" for each symbol that is not a section or file
 *                   symbol, nor a local label (.L, $), as sorted unique lines; numbers, not names
 *   ObjectSections  "NAME SECTION WRITABLE" for each defined data object symbol: an absolute pointer in
 *                   .rodata prevents a PIE link even when the relocation kind is right
 * The checked-in expectations were made from clang's objects by the same rules.
 */
#include "collect.h"
#include "common/digest.h"
#include <algorithm>
#include <array>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* the aarch64 relocation types whose names have GOT or TLS in them (llvm's AArch64.def) */
constexpr std::array<uint32_t, 155> got_or_tls_types = {
    25,  26,  27,  28,  80,  81,  82,  83,   84,   85,   86,   87,  88,
    89,  90,  91,  92,  93,  94,  95,  96,   97,   98,   99,   100, 101,
    102, 103, 104, 105, 106, 107, 108, 109,  110,  111,  112,  113, 114,
    115, 116, 117, 118, 119, 120, 121, 122,  123,  124,  125,  126, 127,
    184, 185, 186, 187, 300, 301, 302, 303,  304,  305,  306,  307, 308,
    309, 310, 311, 312, 313, 315, 512, 513,  514,  515,  516,  517, 518,
    519, 520, 521, 522, 523, 524, 525, 526,  527,  528,  529,  530, 531,
    532, 533, 534, 535, 536, 537, 538, 539,  540,  541,  542,  543, 544,
    545, 546, 547, 548, 549, 550, 551, 552,  553,  554,  555,  556, 557,
    558, 559, 560, 561, 562, 563, 564, 565,  566,  567,  568,  569, 570,
    571, 572, 573, 581, 582, 583, 584, 585,  586,  587,  588,  589, 590,
    591, 592, 593, 594, 595, 596, 597, 1028, 1029, 1030, 1031, 1043};

int compare_lines(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

template <class T>
bool read_at(const char *file, size_t length, uint64_t offset, T *out)
{
    if (offset > length || sizeof(T) > length - offset)
        return false;
    memcpy(out, file + offset, sizeof(T));
    return true;
}

/* behind what text holds already: an object may have thousands of symbols, so no text is made anew per piece */
void text_add(common::vector<char> *text, const char *piece)
{
    for (; *piece; piece++)
        text->push_back(*piece);
}

char *lines_text(common::vector<char *> *lines)
{
    qsort(lines->data(), lines->size(), sizeof(char *), compare_lines);
    common::vector<char> text;
    for (int i = 0; i < std::ssize(*lines); i++)
        if (!i || strcmp((*lines)[i], (*lines)[i - 1])) {
            text_add(&text, (*lines)[i]);
            text_add(&text, "\n");
        }
    text.push_back(0);
    return text.data();
}

bool skipped_name(const char *name)
{
    return !*name || !strncmp(name, ".L", 2) || *name == '$';
}

} // namespace

/* "NAME HEX" for each object symbol in a section with contents: the bytes of the data (long double
   arrays on x86-64: the six padding bytes of the 16 an x87 value takes are not part of the value, so zeroed) */
char *elf_data_text(const char *path, bool x87_padding_masked)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    if (!file || !read_at(file, length, 0, &header) ||
        memcmp(file, ELFMAG, SELFMAG))
        return text_dup("(not an ELF64 object)\n");
    common::vector<Elf64_Shdr> sections;
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr s = {};
        read_at(file, length,
                header.e_shoff + static_cast<uint64_t>(i) * sizeof s, &s);
        sections.push_back(s);
    }
    common::vector<char *> lines;
    for (int i = 0; i < std::ssize(sections); i++) {
        const Elf64_Shdr &table = sections[i];
        if (table.sh_type != SHT_SYMTAB || table.sh_link >= sections.size())
            continue;
        const Elf64_Shdr &strings = sections[static_cast<int>(table.sh_link)];
        for (uint64_t k = 1; k < table.sh_size / sizeof(Elf64_Sym); k++) {
            Elf64_Sym sym = {};
            if (!read_at(file, length, table.sh_offset + k * sizeof sym, &sym))
                break;
            if (ELF64_ST_TYPE(sym.st_info) != STT_OBJECT || !sym.st_shndx ||
                sym.st_shndx >= std::ssize(sections))
                continue;
            const Elf64_Shdr &data = sections[sym.st_shndx];
            if (data.sh_type != SHT_PROGBITS ||
                data.sh_offset + sym.st_value + sym.st_size > length)
                continue;
            const char *name = file + strings.sh_offset + sym.st_name;
            char *hex = text_dup("");
            const char *bytes = file + data.sh_offset + sym.st_value;
            for (uint64_t b = 0; b < sym.st_size; b++) {
                unsigned value = static_cast<unsigned char>(bytes[b]);
                if (x87_padding_masked && b % 16 >= 10 &&
                    (!strcmp(name, "lit") || !strcmp(name, "ex_ld")))
                    value = 0;
                hex = text_format("%s%02x", hex, value);
            }
            lines.push_back(text_format("%s %s", name, hex));
        }
    }
    free(file);
    return lines_text(&lines);
}

/* A local label (.L...) without its numbers (.LCPI88_0, .L.str.91): they count the function's symbol index or the
   strings before it, which depend on the declarations before them */
static void pool_label_add(common::vector<char> *text, const char *name)
{
    if (strncmp(name, ".L", 2)) {
        text_add(text, name);
        return;
    }
    bool in_number = false;
    for (const char *at = name; *at; at++) {
        if (*at >= '0' && *at <= '9') {
            if (!in_number)
                text->push_back('#');
            in_number = true;
            continue;
        }
        in_number = false;
        text->push_back(*at);
    }
}

/* the object by what it holds, not by where its pieces are: each section's name, type, flags, size and SHA-256, and each
   symbol in table order (pool labels without their number); equal text = the same object up to the labels' numbers */
char *elf_canonical_text(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    if (!file || !read_at(file, length, 0, &header) ||
        memcmp(file, ELFMAG, SELFMAG)) {
        free(file);
        return text_dup("(not an ELF64 object)\n");
    }
    common::vector<Elf64_Shdr> sections;
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr s = {};
        read_at(file, length,
                header.e_shoff + static_cast<uint64_t>(i) * sizeof s, &s);
        sections.push_back(s);
    }
    const Elf64_Shdr &names = sections[header.e_shstrndx];
    common::vector<char> text;
    std::array<char, 128> numbers = {};
    for (int i = 0; i < std::ssize(sections); i++) {
        const Elf64_Shdr &s = sections[i];
        if (s.sh_type == SHT_STRTAB && i != header.e_shstrndx)
            continue;
        if (s.sh_type == SHT_SYMTAB) {
            const Elf64_Shdr &strings = sections[static_cast<int>(s.sh_link)];
            for (uint64_t k = 0; k < s.sh_size / sizeof(Elf64_Sym); k++) {
                Elf64_Sym sym = {};
                if (!read_at(file, length, s.sh_offset + k * sizeof sym, &sym))
                    break;
                text_add(&text, "sym ");
                pool_label_add(&text, file + strings.sh_offset + sym.st_name);
                snprintf(numbers.data(), numbers.size(),
                         " %d %d %d %llu %llu\n", sym.st_info, sym.st_other,
                         sym.st_shndx,
                         static_cast<unsigned long long>(sym.st_value),
                         static_cast<unsigned long long>(sym.st_size));
                text_add(&text, numbers.data());
            }
            continue;
        }
        if (s.sh_type == SHT_STRTAB)
            continue;
        std::array<uint8_t, 32> digest = {};
        if (s.sh_type != SHT_NOBITS && s.sh_offset + s.sh_size <= length)
            common::digest_sha256(file + s.sh_offset, s.sh_size, digest.data());
        text_add(&text, "section ");
        text_add(&text, file + names.sh_offset + s.sh_name);
        snprintf(numbers.data(), numbers.size(), " %u %llu %llu ", s.sh_type,
                 static_cast<unsigned long long>(s.sh_flags),
                 static_cast<unsigned long long>(s.sh_size));
        text_add(&text, numbers.data());
        for (uint8_t b : digest) {
            snprintf(numbers.data(), numbers.size(), "%02x", b);
            text_add(&text, numbers.data());
        }
        text_add(&text, "\n");
    }
    free(file);
    text.push_back(0);
    return text.data();
}

char *elf_section_digest(const char *path, const char *section)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    if (!file || !read_at(file, length, 0, &header) ||
        memcmp(file, ELFMAG, SELFMAG)) {
        free(file);
        return nullptr;
    }
    Elf64_Shdr names = {};
    read_at(file, length,
            header.e_shoff +
                static_cast<uint64_t>(header.e_shstrndx) * sizeof names,
            &names);
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr s = {};
        read_at(file, length,
                header.e_shoff + static_cast<uint64_t>(i) * sizeof s, &s);
        if (strcmp(file + names.sh_offset + s.sh_name, section) ||
            s.sh_offset + s.sh_size > length)
            continue;
        std::array<uint8_t, 32> digest = {};
        common::digest_sha256(file + s.sh_offset, s.sh_size, digest.data());
        char *text = text_dup("");
        for (uint8_t b : digest)
            text = text_format("%s%02x", text, b);
        free(file);
        return text;
    }
    free(file);
    return nullptr;
}

char *elf_summary_text(const char *path, bool sections_only)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    if (!file || !read_at(file, length, 0, &header) ||
        memcmp(file, ELFMAG, SELFMAG))
        return text_dup("(not an ELF64 object)\n");
    common::vector<Elf64_Shdr> sections;
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr s = {};
        read_at(file, length,
                header.e_shoff + static_cast<uint64_t>(i) * sizeof s, &s);
        sections.push_back(s);
    }
    const Elf64_Shdr &names = sections[header.e_shstrndx];
    common::vector<char *> lines;
    for (int i = 0; i < std::ssize(sections); i++) {
        const Elf64_Shdr &table = sections[i];
        if (table.sh_type != SHT_SYMTAB || table.sh_link >= sections.size())
            continue;
        const Elf64_Shdr &strings = sections[static_cast<int>(table.sh_link)];
        for (uint64_t k = 1; k < table.sh_size / sizeof(Elf64_Sym); k++) {
            Elf64_Sym sym = {};
            if (!read_at(file, length, table.sh_offset + k * sizeof sym, &sym))
                break;
            const char *name = file + strings.sh_offset + sym.st_name;
            int type = ELF64_ST_TYPE(sym.st_info);
            if (type == STT_SECTION || type == STT_FILE || skipped_name(name))
                continue;
            if (!sections_only) {
                lines.push_back(text_format("sym %s %d %d %d", name, type,
                                            ELF64_ST_BIND(sym.st_info),
                                            sym.st_other & 3));
                continue;
            }
            if (type == STT_OBJECT && sym.st_shndx &&
                sym.st_shndx < std::ssize(sections)) {
                const Elf64_Shdr &target = sections[sym.st_shndx];
                lines.push_back(text_format(
                    "%s %s %d", name, file + names.sh_offset + target.sh_name,
                    static_cast<int>(target.sh_flags & SHF_WRITE)));
            }
        }
    }
    if (!sections_only) {
        for (int i = 0; i < std::ssize(sections); i++) {
            const Elf64_Shdr &rela = sections[i];
            if (rela.sh_type != SHT_RELA || rela.sh_link >= sections.size())
                continue;
            const Elf64_Shdr &table = sections[static_cast<int>(rela.sh_link)];
            const Elf64_Shdr &strings =
                sections[static_cast<int>(table.sh_link)];
            for (uint64_t k = 0; k < rela.sh_size / sizeof(Elf64_Rela); k++) {
                Elf64_Rela r = {};
                Elf64_Sym sym = {};
                if (!read_at(file, length, rela.sh_offset + k * sizeof r, &r) ||
                    !read_at(file, length,
                             table.sh_offset +
                                 ELF64_R_SYM(r.r_info) * sizeof sym,
                             &sym))
                    continue;
                auto type = static_cast<uint32_t>(ELF64_R_TYPE(r.r_info));
                if (!std::binary_search(got_or_tls_types.begin(),
                                        got_or_tls_types.end(), type))
                    continue;
                const char *name = file + strings.sh_offset + sym.st_name;
                if (ELF64_ST_TYPE(sym.st_info) == STT_SECTION)
                    name =
                        file + names.sh_offset + sections[sym.st_shndx].sh_name;
                lines.push_back(text_format("reloc %u %s", type, name));
            }
        }
    }
    free(file);
    return lines_text(&lines);
}

} // namespace vtest_suite
