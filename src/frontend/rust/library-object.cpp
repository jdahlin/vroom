/* library-object.cpp - what the library's object defines: library-object.h. */
module;

#include <algorithm>
#include <array>
#include <errno.h>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/archive-reader.h"
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* the compiler, what the library is read by, and the files */
LibraryObject::Identity
LibraryObject::identity_of(const Unit &unit, const CompileOptions &options)
{
    OwnedArray<char> all;
    write_library_identity(options, unit.target, !unit.has_newer_library, all);
    for (const SourceText &source : unit.sources) {
        /* (one that a program asks for, as `test`, is not in the object) */
        if (!source.file || !unit.is_in_core({.at = source.base}) ||
            unit.is_of_late_crate(source.base))
            continue;
        const auto numbers = std::to_array<uint64_t>(
            {source.device, source.file, static_cast<uint64_t>(source.size),
             static_cast<uint64_t>(source.modified.tv_sec),
             static_cast<uint64_t>(source.modified.tv_nsec)});
        const auto *bytes = static_cast<const char *>(
            static_cast<const void *>(numbers.data()));
        all.append_range(std::string_view(bytes, sizeof(numbers)));
    }
    Identity digest{};
    common::digest_blake3(all.data(), all.size(), digest.data(), digest.size());
    return digest;
}

void LibraryObject::write_mark(const Unit &unit, const Identity &identity,
                               const Module *crate, OwnedArray<char> &out)
{
    if (crate) {
        out.append_range(std::string_view("__rust_crate_"));
        out.append_range(unit.written(crate->name));
        out.push_back('_');
    } else {
        out.append_range(std::string_view("__rust_library_"));
    }
    for (const uint8_t byte : identity) {
        constexpr std::string_view digits = "0123456789abcdef";
        out.push_back(digits[byte >> 4]);
        out.push_back(digits[byte & 15]);
    }
}

bool LibraryObject::has(const OwnedArray<char> &name) const
{
    return symbols.contains(common::digest_xxh3(name.data(), name.size()));
}

/* a run of `count` T at `at` of the file, or null: it ends before */
template <class T>
static const T *part_of(std::string_view file, uint64_t at, uint64_t count = 1)
{
    if (at > file.size() || count > (file.size() - at) / sizeof(T) ||
        at % alignof(T))
        return nullptr;
    return static_cast<const T *>(static_cast<const void *>(file.data() + at));
}

/* the global symbols that a 64-bit ELF object defines; false: it is none */
bool LibraryObject::read(std::string_view file)
{
    struct FileHeader {
        std::array<char, 16> mark;
        uint16_t type, machine;
        uint32_t version;
        uint64_t entry, programs, sections;
        uint32_t flags;
        uint16_t size, program_size, program_count;
        uint16_t section_size, section_count, names;
    };
    struct SectionHeader {
        uint32_t name, type;
        uint64_t flags, address, at, size;
        uint32_t link, info;
        uint64_t align, entry_size;
    };
    struct SymbolEntry {
        uint32_t name;
        uint8_t info, other;
        uint16_t section;
        uint64_t value, size;
    };
    constexpr std::string_view mark = "\x7f"
                                      "ELF\x02\x01";
    constexpr uint32_t is_symbols = 2, local = 0;
    const auto *header = part_of<FileHeader>(file, 0);
    if (!header || !file.starts_with(mark))
        return false;
    const auto *first = part_of<SectionHeader>(file, header->sections);
    if (!first)
        return false;
    /* (as many sections as there are functions do not fit into the header) */
    uint64_t count = header->section_count;
    if (!count)
        count = first->size;
    const auto *sections =
        part_of<SectionHeader>(file, header->sections, count);
    if (!sections)
        return false;
    for (uint64_t i = 0; i < count; i++) {
        const SectionHeader &table = sections[i];
        if (table.type != is_symbols || table.link >= count)
            continue;
        const uint64_t entries = table.size / sizeof(SymbolEntry);
        const auto *all = part_of<SymbolEntry>(file, table.at, entries);
        const SectionHeader &names = sections[table.link];
        const char *text = part_of<char>(file, names.at, names.size);
        if (!all || !text || !names.size || text[names.size - 1])
            return false;
        symbols.reserve(static_cast<uint32_t>(
            entries - std::min<uint64_t>(table.info, entries)));
        for (uint64_t s = table.info; s < entries; s++)
            if (all[s].section && all[s].info >> 4 != local &&
                all[s].name < names.size) {
                const std::string_view name = text + all[s].name;
                symbols.insert(common::digest_xxh3(name.data(), name.size()));
            }
    }
    return true;
}

bool LibraryObject::read_member(std::string_view file)
{
    common::ArchiveCursor cursor{};
    common::archive_cursor_init(&cursor, file.data(), file.size());
    common::ArchiveMember member{};
    bool is_read = false;
    while (!is_read && common::archive_member_next(&cursor, &member)) {
        if (!member.header_valid || (member.has_data && !member.data_fits))
            return false;
        if (member.kind == common::ArchiveMemberKind::File && member.has_data) {
            /* (in the archive it begins at any even place) */
            OwnedArray<uint64_t> aligned;
            aligned.resize(member.size / sizeof(uint64_t) + 1);
            memcpy(aligned.data(), member.data, member.size);
            is_read = read({static_cast<const char *>(
                                static_cast<const void *>(aligned.data())),
                            member.size});
        }
        common::archive_cursor_advance(&cursor, &member);
    }
    return is_read;
}

bool LibraryObject::read_path(const char *directory, const char *path,
                              bool &is_object)
{
    port::MappedFile file;
    if (!file_mapped(directory, path, file))
        return false;
    const std::string_view text(
        static_cast<const char *>(static_cast<const void *>(file.p)), file.n);
    if (common::archive_format_detect(text.data(), text.size()) ==
        common::ArchiveFormat::Regular)
        is_object = read_member(text);
    else
        is_object = read(text);
    return true;
}

bool LibraryObject::has_crate(const Module *root) const
{
    for (const Module *crate : crates)
        if (crate == root)
            return true;
    return false;
}

/* (a crate without one, or with one of another compiler's, is no error: its
   functions are made here) */
void LibraryObject::open_crates(const Unit &unit, const CompileOptions &options)
{
    const Identity identity = identity_of(unit, options);
    std::string_view rest = options.crate_objects;
    while (!rest.empty()) {
        LibraryObject one;
        bool is_object = false;
        const bool is_read =
            one.read_path(options.directory, rest.data(), is_object);
        rest.remove_prefix(strlen(rest.data()) + 1);
        if (!is_read || !is_object)
            continue;
        for (const Module *crate : unit.source_crates) {
            OwnedArray<char> mark;
            write_mark(unit, identity, crate, mark);
            if (!one.has(mark))
                continue;
            crates.push_back(crate);
            for (const uint64_t symbol : one.symbols)
                symbols.insert(symbol);
        }
    }
}

bool LibraryObject::open(Unit &unit, const CompileOptions &options)
{
    const Location at{.at = unit.sources[unit.main_source].base};
    bool is_object = false;
    if (!read_path(options.directory, options.library_object, is_object)) {
        unit.error(at, nullptr, "Rust's library cannot be read from `%s`: %s",
                   options.library_object, strerror(errno));
        return false;
    }
    OwnedArray<char> mark;
    write_mark(unit, identity_of(unit, options), nullptr, mark);
    if (is_object && has(mark)) {
        open_crates(unit, options);
        return true;
    }
    symbols.clear();
    unit.error(at, nullptr,
               "`%s` is not Rust's library as this compiler and these options "
               "have it; -Zbuild-library makes it",
               options.library_object);
    return false;
}

} // namespace rust

} // extern "C++"
