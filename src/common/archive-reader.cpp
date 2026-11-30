/*
 * The ar archive reader of common/archive-reader.h: magic, member headers,
 * long and BSD names.  It decodes; the callers decide what is an error, so a
 * field is read as the tools always read it (strtoull on the field, which
 * stops at the first space) and never past the end of the archive.
 */
#include "common/literal.h"
#include "common/archive-reader.h"

#include <stdlib.h>
#include <string.h>

namespace common
{

static const char archive_magic[] = "!<arch>\n",
                  archive_thin_magic[] = "!<thin>\n";

common::ArchiveFormat archive_format_detect(const void *bytes, size_t size)
{
    if (size < common::VARCHIVE_MAGIC_SIZE)
        return common::VARCHIVE_FORMAT_NONE;
    if (!memcmp(bytes, common::archive_magic, common::VARCHIVE_MAGIC_SIZE))
        return common::VARCHIVE_FORMAT_REGULAR;
    if (!memcmp(bytes, common::archive_thin_magic, common::VARCHIVE_MAGIC_SIZE))
        return common::VARCHIVE_FORMAT_THIN;
    return common::VARCHIVE_FORMAT_NONE;
}

void archive_cursor_init(common::ArchiveCursor *cursor, const void *bytes,
                         size_t size)
{
    *cursor =
        VCC_LITERAL(common::ArchiveCursor, .bytes = (const uint8_t *)bytes,
                    .size = size, .offset = common::VARCHIVE_MAGIC_SIZE,
                    .thin = common::archive_format_detect(bytes, size) ==
                            common::VARCHIVE_FORMAT_THIN, );
}

/* a decimal field of the header: at most n bytes, as strtoull reads it */
static uint64_t archive_field_number(const char *field, size_t n)
{
    char text[16];

    memcpy(text, field, n);
    text[n] = 0;
    return strtoull(text, nullptr, 10);
}

static bool archive_name_is_bsd_symbol_table(const char *name, size_t length)
{
    static const char *const names[] = {"__.SYMDEF", "__.SYMDEF SORTED",
                                        "__.SYMDEF_64"};

    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (strlen(names[i]) == length && !memcmp(names[i], name, length))
            return true;
    return false;
}

/* a "/OFFSET" name in the cursor's "//" table */
static void archive_long_name_find(const common::ArchiveCursor *cursor,
                                   common::ArchiveMember *member)
{
    uint64_t offset = common::archive_field_number(member->header + 1, 15);
    const char *names = cursor->long_names;
    size_t end;

    if (!names || offset >= cursor->long_names_size)
        return;
    for (end = offset; end < cursor->long_names_size && names[end] != '\n';
         end++)
        ;
    member->name_ends_in_slash = end > offset && names[end - 1] == '/';
    member->name = names + offset;
    member->name_length = end - offset - member->name_ends_in_slash;
}

bool archive_member_next(common::ArchiveCursor *cursor,
                         common::ArchiveMember *member)
{
    if (cursor->offset > cursor->size ||
        cursor->size - cursor->offset < common::VARCHIVE_HEADER_SIZE)
        return false;

    const char *h =
        reinterpret_cast<const char *>(cursor->bytes) + cursor->offset;
    size_t after = cursor->size - cursor->offset -
                   common::VARCHIVE_HEADER_SIZE; /* bytes after the header */

    *member = VCC_LITERAL(
        common::ArchiveMember, .header = h, .header_offset = cursor->offset,
        .kind = common::VARCHIVE_MEMBER_FILE,
        .name_kind = common::VARCHIVE_NAME_SHORT,
        .header_valid = h[58] == '`' && h[59] == '\n',
        .stored_size = common::archive_field_number(h + 48, 10), );
    if (h[0] == '/' && h[1] == '/' && h[2] == ' ')
        member->kind = common::VARCHIVE_MEMBER_LONG_NAMES;
    else if (h[0] == '/' && (h[1] == ' ' || !memcmp(h, "/SYM64/", 7)))
        member->kind = common::VARCHIVE_MEMBER_SYMBOL_TABLE;
    else if (h[0] == '/' && h[1] >= '0' && h[1] <= '9')
        member->name_kind = common::VARCHIVE_NAME_LONG;
    else if (!memcmp(h, "#1/", 3)) {
        member->name_kind = common::VARCHIVE_NAME_BSD;
        cursor->bsd = true;
    }
    member->has_data =
        !cursor->thin || member->kind != common::VARCHIVE_MEMBER_FILE;
    member->data_fits = member->has_data && member->stored_size <= after;
    member->size = member->stored_size;
    if (member->data_fits)
        member->data =
            reinterpret_cast<const uint8_t *>(h) + common::VARCHIVE_HEADER_SIZE;

    if (member->kind == common::VARCHIVE_MEMBER_LONG_NAMES) {
        if (member->data_fits) {
            cursor->long_names = reinterpret_cast<const char *>(member->data);
            cursor->long_names_size = member->size;
        }
    } else if (member->kind == common::VARCHIVE_MEMBER_FILE) {
        switch (member->name_kind) {
        case common::VARCHIVE_NAME_SHORT: {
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
        case common::VARCHIVE_NAME_LONG:
            common::archive_long_name_find(cursor, member);
            break;
        case common::VARCHIVE_NAME_BSD: {
            uint64_t length = common::archive_field_number(h + 3, 13);

            if (length > member->stored_size) {
                member->header_valid = false;
                break;
            }
            if (!member->data_fits)
                break;
            member->name = reinterpret_cast<const char *>(member->data);
            member->name_length = strnlen(member->name, length);
            member->data += length;
            member->size -= length;
            if (common::archive_name_is_bsd_symbol_table(member->name,
                                                         member->name_length))
                member->kind = common::VARCHIVE_MEMBER_SYMBOL_TABLE;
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
                    common::VARCHIVE_HEADER_SIZE;

    if (member->has_data)
        next +=
            member->stored_size + (cursor->bsd ? 0 : member->stored_size & 1);
    if (next > cursor->size) {
        cursor->offset = cursor->size + 1;
    } else {
        cursor->offset = static_cast<size_t>(next);
    }
}

} // namespace common
