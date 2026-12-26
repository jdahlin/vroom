/*
 * The symbols an object defines, as the text of a NAME.symbols file: one line per function or data symbol,
 * sorted bytewise, "NAME BINDING[ comdat][ hidden|protected]".  BINDING is global, local or weak; comdat
 * says the symbol's section is a member of a section group; hidden and protected are the non-default
 * visibilities.  Section symbols, file symbols, names that start with '.' or '$' or GCC_except_table, absolute, common and
 * undefined symbols and symbols in sections that are not loaded are left out.  The C++ front end's tests
 * keep the list clang -O0 gives (the data a compiler's names are checked against): expect.cpp's sibling.
 */
#include "collect.h"
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

bool within(size_t length, uint64_t offset, uint64_t size)
{
    return offset <= length && size <= length - offset;
}

/* the T that is in the file at OFFSET (the caller has checked the range) */
template <class T> T read_at(const char *file, uint64_t offset)
{
    T value{};
    memcpy(&value, file + offset, sizeof value);
    return value;
}

int compare_lines(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

} // namespace

/* every symbol name of the object's symbol table (defined or not), one per line, '\n' around the list */
char *object_all_names(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    if (!file || length < sizeof(Elf64_Ehdr))
        return nullptr;
    Elf64_Ehdr header;
    memcpy(&header, file, sizeof header);
    if (memcmp(file, ELFMAG, SELFMAG) ||
        header.e_shoff +
                static_cast<size_t>(header.e_shnum) * sizeof(Elf64_Shdr) >
            length)
        return nullptr;
    char *names = text_dup("\n");
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr s;
        memcpy(&s, file + header.e_shoff + static_cast<size_t>(i) * sizeof s,
               sizeof s);
        if (s.sh_type != SHT_SYMTAB || s.sh_link >= header.e_shnum)
            continue;
        Elf64_Shdr strtab;
        memcpy(&strtab,
               file + header.e_shoff +
                   static_cast<size_t>(s.sh_link) * sizeof strtab,
               sizeof strtab);
        if (s.sh_offset + s.sh_size > length ||
            strtab.sh_offset + strtab.sh_size > length)
            return nullptr;
        for (size_t k = 0; k + sizeof(Elf64_Sym) <= s.sh_size;
             k += sizeof(Elf64_Sym)) {
            Elf64_Sym sym;
            memcpy(&sym, file + s.sh_offset + k, sizeof sym);
            if (sym.st_name >= strtab.sh_size || !sym.st_name)
                continue;
            names = text_format("%s%s\n", names,
                                file + strtab.sh_offset + sym.st_name);
        }
    }
    free(file);
    return names;
}

/* the text (malloc'ed) of the object's symbol list, or null with the reason in *why */
char *object_symbols_text(const char *path, const char **why)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    *why = "the object cannot be read";
    if (!file)
        return nullptr;
    *why = "not an ELF64 object";
    if (length < sizeof(Elf64_Ehdr) || memcmp(file, ELFMAG, SELFMAG)) {
        free(file);
        return nullptr;
    }
    const auto header = read_at<Elf64_Ehdr>(file, 0);
    if (!within(length, header.e_shoff,
                static_cast<uint64_t>(header.e_shnum) * sizeof(Elf64_Shdr))) {
        free(file);
        return nullptr;
    }
    common::vector<Elf64_Shdr> sections;
    for (int i = 0; i < header.e_shnum; i++)
        sections.push_back(read_at<Elf64_Shdr>(
            file,
            header.e_shoff + static_cast<uint64_t>(i) * sizeof(Elf64_Shdr)));
    int count = header.e_shnum;
    /* the sections that are members of a group */
    common::vector<bool> grouped;
    for (int i = 0; i < count; i++)
        grouped.push_back(false);
    for (int i = 0; i < count; i++) {
        const Elf64_Shdr &s = sections[i];
        if (s.sh_type != SHT_GROUP || !within(length, s.sh_offset, s.sh_size))
            continue;
        for (uint64_t w = 1; w < s.sh_size / 4; w++) {
            auto member = read_at<uint32_t>(file, s.sh_offset + w * 4);
            if (member < static_cast<uint32_t>(count))
                grouped[static_cast<int>(member)] = true;
        }
    }
    common::vector<char *> lines;
    for (int i = 0; i < count; i++) {
        const Elf64_Shdr &table = sections[i];
        if (table.sh_type != SHT_SYMTAB ||
            !within(length, table.sh_offset, table.sh_size) ||
            table.sh_link >= static_cast<uint32_t>(count))
            continue;
        const Elf64_Shdr &strings = sections[static_cast<int>(table.sh_link)];
        if (!within(length, strings.sh_offset, strings.sh_size))
            continue;
        const char *names = file + strings.sh_offset;
        for (uint64_t k = 1; k < table.sh_size / sizeof(Elf64_Sym); k++) {
            const auto sym = read_at<Elf64_Sym>(
                file, table.sh_offset + k * sizeof(Elf64_Sym));
            int type = ELF64_ST_TYPE(sym.st_info);
            if (type == STT_SECTION || type == STT_FILE ||
                sym.st_shndx == SHN_UNDEF || sym.st_shndx >= SHN_LORESERVE ||
                sym.st_shndx >= count || sym.st_name >= strings.sh_size)
                continue;
            if (!(sections[sym.st_shndx].sh_flags & SHF_ALLOC))
                continue;
            const char *name = names + sym.st_name;
            if (!*name || *name == '.' || *name == '$')
                continue;
            /* (clang's label of an exception table on x86-64: a name no program has) */
            if (!strncmp(name, "GCC_except_table", 16))
                continue;
            const char *binding = "local";
            if (ELF64_ST_BIND(sym.st_info) == STB_GLOBAL)
                binding = "global";
            if (ELF64_ST_BIND(sym.st_info) == STB_WEAK)
                binding = "weak";
            /* (clang puts an inline variable's guard in the variable's group, vcc in one of its own) */
            const char *group = "";
            if (grouped[sym.st_shndx] &&
                !(!strncmp(name, "_ZGV", 4) && strncmp(name, "_ZGVZ", 5)))
                group = " comdat";
            const char *visibility = "";
            if ((sym.st_other & 3) == STV_HIDDEN)
                visibility = " hidden";
            if ((sym.st_other & 3) == STV_PROTECTED)
                visibility = " protected";
            lines.push_back(
                text_format("%s %s%s%s\n", name, binding, group, visibility));
        }
    }
    qsort(lines.data(), lines.size(), sizeof(char *), compare_lines);
    size_t total = 1;
    for (int i = 0; i < std::ssize(lines); i++)
        total += strlen(lines[i]);
    char *text = static_cast<char *>(malloc(total));
    size_t at = 0;
    for (int i = 0; i < std::ssize(lines); i++) {
        size_t n = strlen(lines[i]);
        memcpy(text + at, lines[i], n);
        at += n;
        free(lines[i]);
    }
    text[at] = 0;
    free(lines.data());
    free(grouped.data());
    free(sections.data());
    free(file);
    return text;
}

} // namespace vtest_suite
