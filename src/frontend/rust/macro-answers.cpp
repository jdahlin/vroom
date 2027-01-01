/* macro-answers.cpp - macros' answers in a crate's file: macro-answers.h. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/archive-reader.h"

module rust;

import :internal;

extern "C++" {

namespace rust
{

static constexpr std::string_view beginning = "vroom macros 1\n";

MacroAnswers::~MacroAnswers()
{
    for (port::FileMapping &file : files)
        port::file_unmap(&file);
}

void MacroAnswers::read_member(std::string_view text)
{
    const std::string_view made_by(
        static_cast<const char *>(static_cast<const void *>(identity.data())),
        identity.size());
    if (!text.starts_with(beginning))
        return;
    text.remove_prefix(beginning.size());
    if (!text.starts_with(made_by))
        return;
    text.remove_prefix(made_by.size());
    Key key{};
    constexpr size_t before = sizeof(key) + sizeof(uint32_t);
    while (text.size() >= before) {
        memcpy(key.data(), text.data(), sizeof(key));
        const uint32_t size =
            common::vbytes_load_u32(text.data() + sizeof(key));
        text.remove_prefix(before);
        if (size > text.size())
            return;
        known[key] = text.substr(0, size);
        text.remove_prefix(size);
    }
}

void MacroAnswers::read(const char *directory, std::string_view paths)
{
    while (!paths.empty()) {
        const char *path = paths.data();
        paths.remove_prefix(strlen(path) + 1);
        port::FileMapping file{};
        if (!file_mapped(directory, path, file))
            continue;
        files.push_back(file);
        common::ArchiveCursor cursor{};
        common::archive_cursor_init(&cursor, file.p, file.n);
        common::ArchiveMember member{};
        if (common::archive_format_detect(file.p, file.n) !=
            common::ArchiveFormat::Regular)
            continue;
        while (common::archive_member_next(&cursor, &member) &&
               member.header_valid && member.data_fits) {
            if (member.kind == common::ArchiveMemberKind::File)
                read_member({static_cast<const char *>(
                                 static_cast<const void *>(member.data)),
                             member.size});
            common::archive_cursor_advance(&cursor, &member);
        }
    }
}

std::string_view MacroAnswers::find(const Key &key) const
{
    const auto found = known.find(key);
    if (found == known.end())
        return {};
    return found->second;
}

void MacroAnswers::keep(const Key &key, const OwnedArray<uint8_t> &messages)
{
    kept.append_range(key);
    std::array<uint8_t, sizeof(uint32_t)> size{};
    common::vbytes_store_u32(size.data(), messages.size());
    kept.append_range(size);
    kept.append_range(messages);
}

void MacroAnswers::write(common::Buffer &out) const
{
    if (kept.empty())
        return;
    common::buffer_append(&out, beginning.data(), beginning.size());
    common::buffer_append(&out, identity.data(), identity.size());
    common::buffer_append(&out, kept.data(), kept.size());
}

} // namespace rust

} // extern "C++"
