/* library-object.cpp - what the library's object defines: library-object.h. */
module;

#include <array>
#include <errno.h>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* the compiler, what the library is read by, and the files */
void LibraryObject::write_mark(const Unit &unit, const CompileOptions &options,
                               OwnedArray<char> &out)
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
    std::array<uint8_t, 16> digest{};
    common::digest_blake3(all.data(), all.size(), digest.data(), digest.size());
    out.append_range(std::string_view("__rust_library_"));
    for (const uint8_t byte : digest) {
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

bool LibraryObject::open(Unit &unit, const CompileOptions &options)
{
    const char *directory = options.directory;
    if (!directory)
        directory = ".";
    std::array<char, 4096> path{};
    port::MappedFile file;
    port::FileStat st{};
    const Location at{.at = unit.sources[unit.main_source].base};
    if (!port::vpath_join(directory, options.library_object, path.data(),
                          path.size()) ||
        !port::file_map(path.data(), &file, &st)) {
        unit.error(at, nullptr, "Rust's library cannot be read from `%s`: %s",
                   options.library_object, strerror(errno));
        return false;
    }
    OwnedArray<char> mark;
    write_mark(unit, options, mark);
    if (read({static_cast<const char *>(static_cast<const void *>(file.p)),
              file.n}) &&
        has(mark))
        return true;
    symbols.clear();
    unit.error(at, nullptr,
               "`%s` is not Rust's library as this compiler and these options "
               "have it; -Zbuild-library makes it",
               options.library_object);
    return false;
}

} // namespace rust

} // extern "C++"
