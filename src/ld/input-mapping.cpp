/* Mapping input files and reading archives into the list of pending members. */
module;

#include <stdio.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- loading ---------------- */

uint8_t *file_map(ld::Context *ctx, const char *path, size_t *size)
{
    if (const GivenInput *given = ld::input_take(ld::files_given, path)) {
        *size = given->size;
        return const_cast<uint8_t *>(given->size ? given->bytes
                                                 : common::text_bytes(""));
    }
    port::File fd = port::file_open_read_at(ctx->options.directory_fd, path);
    if (fd < 0) {
        ld::error_report(ctx, "cannot open %s: %s", path, strerror(errno));
        ld::input_seen(ld::files_given, path, nullptr, 0);
        return nullptr;
    }
    port::FileMapping m{};
    port::FileStat st{};
    if (!port::file_map_fd(fd, &m, &st)) {
        ld::error_report(ctx, "cannot mmap %s", path);
        return nullptr;
    }
    *size = m.n;
    ld::input_seen(ld::files_given, path, m.n ? m.p : common::text_bytes(""),
                   m.n);
    if (m.n)
        ld::file_map_record(const_cast<uint8_t *>(m.p), m.n);
    return m.n ? const_cast<uint8_t *>(m.p)
               : const_cast<uint8_t *>(common::text_bytes(
                     "")); /* an empty file is not a failure */
}

/* the members of the archive at path into the pending list: by path for a thin archive, else as
   "path(member)" with their bytes in the mapping */
void archive_add(ld::Context *ctx, const char *path, const uint8_t *b, size_t n)
{
    common::ArchiveCursor cursor{};
    common::archive_cursor_init(&cursor, b, n);
    const char *dir = "";
    const char *slash = strrchr(path, '/');
    if (cursor.thin && slash)
        dir = ld::script_text_duplicate(path, slash + 1);
    common::ArchiveMember m{};
    for (; common::archive_member_next(&cursor, &m);
         common::archive_cursor_advance(&cursor, &m)) {
        if (!m.header_valid) {
            ld::error_report(ctx,
                             "%s: invalid archive member header at offset %zu",
                             path, m.header_offset);
            return;
        }
        if (m.kind == common::ArchiveMemberKind::LongNames && !m.data_fits) {
            ld::error_report(ctx, "%s: archive member // is truncated", path);
            return;
        }
        if (m.kind != common::ArchiveMemberKind::File)
            continue;
        if (!m.name) {
            int field = 16;
            while (field && m.header[field - 1] == ' ')
                field--;
            ld::error_report(ctx, "%s: invalid long name offset %.*s", path,
                             field, m.header);
            return;
        }
        const char *name =
            ld::script_text_duplicate(m.name, m.name + m.name_length);
        if (cursor.thin) {
            char *full = static_cast<char *>(
                ld::region_alloc(strlen(dir) + strlen(name) + 1));
            const char *__src = nullptr;
            if (name[0] == '/') {
                __src = "";
            } else {
                __src = dir;
            }
            strcpy(full, __src);
            strcat(full, name);
            ctx->inputs.pending.push_back((
                VCC_LITERAL(ld::PendingMember, .path = full, .archive = path)));
        } else {
            if (!m.data_fits) {
                ld::error_report(
                    ctx, "%s(%s): archive member goes past the end of the file",
                    path, name);
                return;
            }
            char *full = static_cast<char *>(
                ld::region_alloc(strlen(path) + strlen(name) + 3));
            sprintf(full, "%s(%s)", path, name);
            ctx->inputs.pending.push_back(
                (VCC_LITERAL(ld::PendingMember, .path = full, .archive = path,
                             .file_bytes = m.data, .size = m.size)));
        }
    }
}

} // namespace ld

} // extern "C++"
