/*
 * windows-unwind-tables-test.cpp: every C file of the Windows run-time library it is given (vccrt.lib) has
 * unwind tables.  Windows takes a function without one for a leaf, so an exception that passes a frame of
 * the library's handler would be unwound wrongly.
 */
#include <stdint.h>
#include <stdio.h>
#include <string_view>

#include "common/archive-reader.h"
#include "common/bytes.h"
#include "port/file.h"
#include "../common/check.h"

namespace
{

enum : size_t { HeaderSize = 20, SectionSize = 40 };

/* the size of a COFF object's sections called `name` */
uint64_t section_size(const uint8_t *object, size_t size, std::string_view name)
{
    if (size < HeaderSize)
        return 0;
    uint64_t total = 0;
    size_t at = HeaderSize + size_t{common::vbytes_load_u16(object + 16)};
    for (uint32_t i = common::vbytes_load_u16(object + 2); i && at + SectionSize <= size; i--) {
        const char *text = reinterpret_cast<const char *>(object + at);
        const std::string_view field(text, 8);
        if (field.substr(0, field.find('\0')) == name)
            total += common::vbytes_load_u32(object + at + 16);
        at += SectionSize;
    }
    return total;
}

} // namespace

int main(int argc, char **argv)
{
    port::FileMapping library;
    port::FileStat stat;

    if (argc != 2 || !port::file_map(argv[1], &library, &stat)) {
        fprintf(stderr, "usage: windows-unwind-tables-test LIBRARY\n");
        return 2;
    }
    common::ArchiveCursor cursor;
    common::ArchiveMember member;
    int files = 0;
    archive_cursor_init(&cursor, library.p, library.n);
    while (archive_member_next(&cursor, &member)) {
        archive_cursor_advance(&cursor, &member);
        if (member.kind != common::ArchiveMemberKind::File || !member.data_fits || !member.name)
            continue;
        const std::string_view name(member.name, member.name_length);
        if (!name.ends_with(".c.obj") || !section_size(member.data, member.size, ".text"))
            continue;
        files++;
        if (!section_size(member.data, member.size, ".pdata")) {
            fprintf(stderr, "%.*s has no unwind tables\n", static_cast<int>(name.size()), name.data());
            check_failures++;
        }
    }
    CHECK(files > 5);
    return check_failures != 0;
}
