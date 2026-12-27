// --gc-sections in an executable: what --dynamic-list names is kept, for dlsym; debug information keeps nothing, and
// what it says of a dropped function is lld's: 0, 1 in the lists that a 0 would end, all ones in .debug_names.
#include <dlfcn.h>
#include <elf.h>
#include <stdio.h>
#include <string.h>

void nowhere();
void unused_internal()
{
    nowhere();
}

extern "C" int plugin_api()
{
    return 42;
}

extern "C" int kept()
{
    return 7;
}

asm(".section .debug_test,\"\",@progbits\n"
    ".quad _Z15unused_internalv + 5\n"
    ".quad .text._Z15unused_internalv + 5\n"
    ".quad main\n"
    ".section .debug_loc,\"\",@progbits\n"
    ".quad _Z15unused_internalv + 5\n"
    ".section .debug_ranges,\"\",@progbits\n"
    ".quad _Z15unused_internalv + 5\n"
    ".section .debug_names,\"\",@progbits\n"
    ".quad _Z15unused_internalv + 5\n"
    ".section .plain,\"\",@progbits\n"
    ".quad .text._Z15unused_internalv + 5\n"
    ".text\n");

static unsigned char image[4 << 20];

// the 8 bytes at an offset of a section of this program's file
static unsigned long section_word(const char *name, unsigned long offset)
{
    Elf64_Ehdr header;
    memcpy(&header, image, sizeof header);
    Elf64_Shdr names;
    memcpy(&names, image + header.e_shoff + header.e_shstrndx * sizeof names, sizeof names);
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr section;
        memcpy(&section, image + header.e_shoff + i * sizeof section, sizeof section);
        if (strcmp(reinterpret_cast<char *>(image) + names.sh_offset + section.sh_name, name) == 0) {
            unsigned long word;
            memcpy(&word, image + section.sh_offset + offset, sizeof word);
            return word;
        }
    }
    return 0xbad;
}

int main(int, char **argv)
{
    auto *api = reinterpret_cast<int (*)()>(dlsym(RTLD_DEFAULT, "plugin_api"));
    if (!api || api() != 42)
        return 1;
    if (dlsym(RTLD_DEFAULT, "kept"))
        return 2;
    FILE *file = fopen(argv[0], "rb");
    if (!file || !fread(image, 1, sizeof image, file))
        return 3;
    fclose(file);
    if (section_word(".debug_test", 0) != 0 || section_word(".debug_test", 8) != 0)
        return 4;
    if (section_word(".debug_test", 16) == 0)
        return 5;
    if (section_word(".debug_loc", 0) != 1 || section_word(".debug_ranges", 0) != 1)
        return 6;
    if (section_word(".debug_names", 0) != ~0ul)
        return 7;
    if (section_word(".plain", 0) != 5)
        return 8;
    return 0;
}
