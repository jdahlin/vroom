/*
 * The ar archive reader of common/archive-reader.h: magic, member headers,
 * long and BSD names.  It decodes; the callers decide what is an error, so a
 * field is read as the tools always read it (strtoull on the field, which
 * stops at the first space) and never past the end of the archive.
 */
#include <string_view>
#include <array>
#include "common/bytes.h"
#include "common/literal.h"
#include "common/archive-reader.h"

#include <stdlib.h>
#include <string.h>

namespace common
{

static constexpr std::string_view archive_magic = "!<arch>\n";
static constexpr std::string_view archive_thin_magic = "!<thin>\n";

common::ArchiveFormat archive_format_detect(const void *bytes, size_t size)
{
    if (size < common::VarchiveMagicSize)
        return common::ArchiveFormat::None;
    if (!memcmp(bytes, common::archive_magic.data(), common::VarchiveMagicSize))
        return common::ArchiveFormat::Regular;
    if (!memcmp(bytes, common::archive_thin_magic.data(),
                common::VarchiveMagicSize))
        return common::ArchiveFormat::Thin;
    return common::ArchiveFormat::None;
}

void archive_cursor_init(common::ArchiveCursor *cursor, const void *bytes,
                         size_t size)
{
    *cursor = VCC_LITERAL(common::ArchiveCursor,
                          .bytes = static_cast<const uint8_t *>(bytes),
                          .size = size, .offset = common::VarchiveMagicSize,
                          .thin = common::archive_format_detect(bytes, size) ==
                                  common::ArchiveFormat::Thin, );
}

/* a decimal field of the header: at most n bytes, as strtoull reads it */
static uint64_t archive_field_number(const char *field, size_t n)
{
    std::array<char, 16> text;

    memcpy(text.data(), field, n);
    text[n] = 0;
    return strtoull(text.data(), nullptr, 10);
}

static bool archive_name_is_bsd_symbol_table(const char *name, size_t length)
{
    static const auto names = std::to_array<const char *const>(
        {"__.SYMDEF", "__.SYMDEF SORTED", "__.SYMDEF_64"});

    for (const auto *i : names)
        if (strlen(i) == length && !memcmp(i, name, length))
            return true;
    return false;
}

/* a "/OFFSET" name in the cursor's "//" table */
static void archive_long_name_find(const common::ArchiveCursor *cursor,
                                   common::ArchiveMember *member)
{
    uint64_t offset = common::archive_field_number(member->header + 1, 15);
    const char *names = cursor->long_names;
    size_t end = 0;

    if (!names || offset >= cursor->long_names_size)
        return;
    /* '\n' ends a name of GNU's, a zero byte one of Microsoft's */
    end = offset;
    while (end < cursor->long_names_size && names[end] != '\n' && names[end])
        end++;
    member->name_ends_in_slash = end > offset && names[end - 1] == '/';
    member->name = names + offset;
    member->name_length = end - offset - member->name_ends_in_slash;
}

bool archive_member_next(common::ArchiveCursor *cursor,
                         common::ArchiveMember *member)
{
    if (cursor->offset > cursor->size ||
        cursor->size - cursor->offset < common::VarchiveHeaderSize)
        return false;

    const char *h =
        common::object_at<const char>(cursor->bytes) + cursor->offset;
    size_t after = cursor->size - cursor->offset -
                   common::VarchiveHeaderSize; /* bytes after the header */

    *member = VCC_LITERAL(
        common::ArchiveMember, .header = h, .header_offset = cursor->offset,
        .kind = common::ArchiveMemberKind::File,
        .name_kind = common::ArchiveNameKind::Short,
        .header_valid = h[58] == '`' && h[59] == '\n',
        .stored_size = common::archive_field_number(h + 48, 10), );
    if (h[0] == '/' && h[1] == '/' && h[2] == ' ')
        member->kind = common::ArchiveMemberKind::LongNames;
    else if (h[0] == '/' && (h[1] == ' ' || !memcmp(h, "/SYM64/", 7)))
        member->kind = common::ArchiveMemberKind::SymbolTable;
    else if (h[0] == '/' && h[1] >= '0' && h[1] <= '9')
        member->name_kind = common::ArchiveNameKind::Long;
    else if (!memcmp(h, "#1/", 3)) {
        member->name_kind = common::ArchiveNameKind::Bsd;
        cursor->bsd = true;
    }
    member->has_data =
        !cursor->thin || member->kind != common::ArchiveMemberKind::File;
    member->data_fits = member->has_data && member->stored_size <= after;
    member->size = member->stored_size;
    if (member->data_fits)
        member->data =
            common::object_at<const uint8_t>(h) + common::VarchiveHeaderSize;

    if (member->kind == common::ArchiveMemberKind::LongNames) {
        if (member->data_fits) {
            cursor->long_names = common::object_at<const char>(member->data);
            cursor->long_names_size = member->size;
        }
    } else if (member->kind == common::ArchiveMemberKind::File) {
        switch (member->name_kind) {
        case common::ArchiveNameKind::Short: {
            size_t n = 0;

            while (n < 16 && h[n] != '/')
                n++;
            if (n == 16)
                while (n && h[n - 1] == ' ')
                    n--;
            member->name = h;
            member->name_length = n;
            break;
        }
        case common::ArchiveNameKind::Long:
            common::archive_long_name_find(cursor, member);
            break;
        case common::ArchiveNameKind::Bsd: {
            uint64_t length = common::archive_field_number(h + 3, 13);

            if (length > member->stored_size) {
                member->header_valid = false;
                break;
            }
            if (!member->data_fits)
                break;
            member->name = common::object_at<const char>(member->data);
            member->name_length = strnlen(member->name, length);
            member->data += length;
            member->size -= length;
            if (common::archive_name_is_bsd_symbol_table(member->name,
                                                         member->name_length))
                member->kind = common::ArchiveMemberKind::SymbolTable;
            break;
        }
        }
    }
    return true;
}

void archive_cursor_advance(common::ArchiveCursor *cursor,
                            const common::ArchiveMember *member)
{
    uint64_t next = static_cast<uint64_t>(member->header_offset) +
                    common::VarchiveHeaderSize;

    if (member->has_data)
        next +=
            member->stored_size + (cursor->bsd ? 0 : member->stored_size & 1);
    /* (macOS' ar pads a member all the same; no header begins with '\n') */
    if (cursor->bsd && next < cursor->size && cursor->bytes[next] == '\n')
        next++;
    if (next > cursor->size) {
        cursor->offset = cursor->size + 1;
    } else {
        cursor->offset = static_cast<size_t>(next);
    }
}

} // namespace common
