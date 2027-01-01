/* library-image.cpp - the library as it was read, in a file: library-image.h. */
module;

#include <algorithm>
#include <array>
#include <bit>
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

constinit thread_local ImageRegion *image_region = nullptr;

/* ---- the region ---- */

void ImageRegion::open(size_t first)
{
    common::region_init(&taken, std::bit_cast<void *>(base), capacity,
                        "Rust's library is too large for its image");
    taken.used = first;
}

size_t &ImageRegion::size_before(void *p)
{
    return *static_cast<size_t *>(
        static_cast<void *>(static_cast<uint8_t *>(p) - unit));
}

size_t ImageRegion::size_of(void *p)
{
    return size_before(p);
}

void *ImageRegion::allocate(size_t bytes)
{
    constexpr uint32_t most_looked_at = 8;
    bytes = common::valign_up(std::max(bytes, unit), unit);
    void **from = &free_of(bytes);
    for (uint32_t i = 0; *from && i < most_looked_at; i++) {
        void *found = *from;
        if (size_of(found) >= bytes) {
            *from = *static_cast<void **>(found);
            return found;
        }
        from = static_cast<void **>(found);
    }
    if (bytes >= least_split)
        if (void *found = split(bytes))
            return found;
    auto *block =
        static_cast<uint8_t *>(common::region_push(&taken, unit + bytes, unit));
    size_before(block + unit) = bytes;
    return block + unit;
}

/* the first `bytes` of a larger block, whose rest is one of its own: what an
   array leaves as it grows is enough for many blocks of a pool */
void *ImageRegion::split(size_t bytes)
{
    for (size_t of = static_cast<size_t>(std::bit_width(bytes)) + 1;
         of < free.size(); of++) {
        void *found = free[of];
        if (!found)
            continue;
        const size_t size = size_of(found);
        free[of] = *static_cast<void **>(found);
        size_before(found) = bytes;
        void *rest = static_cast<uint8_t *>(found) + bytes + unit;
        size_before(rest) = size - bytes - unit;
        release(rest);
        return found;
    }
    return nullptr;
}

void ImageRegion::release(void *p)
{
    void *&first = free_of(size_of(p));
    *static_cast<void **>(p) = first;
    first = p;
}

void *NodeMemory::move(void *p, size_t bytes)
{
    /* (an array that was there before the region) */
    if (p && !ImageRegion::has(p))
        return common::HeapAllocator::reallocate(p, bytes);
    if (p && ImageRegion::size_of(p) >= bytes)
        return p;
    void *made = allocate(bytes);
    if (p) {
        memcpy(made, p, ImageRegion::size_of(p));
        release(p);
    }
    return made;
}

/* ---- the file ---- */

struct LibraryImage::Header {
    std::array<char, 16> mark;
    Identity identity;
    size_t size; /* of the file */
    Unit *unit;
    /* the compiler's own data is where it was */
    const Literal *own;
};

static constexpr std::array<char, 16> image_mark = {"vroom rust lib1"};
/* the header's */
static constexpr size_t first_page = 4096;

static void *image_start()
{
    return std::bit_cast<void *>(ImageRegion::base);
}

/* the compiler is linked for an address, a low one: its data is at the same
   place in each process */
static bool is_at_fixed_address()
{
    return std::bit_cast<uintptr_t>(&no_literal) >> 32 == 0;
}

LibraryImage::LibraryImage(const CompileOptions &options, int target)
    : path(options.library_image)
{
    static_assert(sizeof(Header) <= first_page);
    if (options.crates_image && !options.externals.empty())
        crates_path = options.crates_image;
    if ((path || crates_path) && is_at_fixed_address()) {
        if (crates_path) {
            of_crates = crates_identity(options, target);
            loaded = loaded_crates =
                load(crates_path, of_crates, options.directory);
        }
        if (loaded_crates) {
            forget_macros(*made);
            return;
        }
        if (path) {
            identity = library_identity(options, target);
            loaded = load(path, identity, options.directory);
        }
        if (loaded && !crates_path)
            return;
        if (!open_region() && loaded)
            return;
    }
    if (loaded)
        return;
    if (!mapped) {
        made = &own.emplace();
        return;
    }
    made = new (common::OwnedPlacement{}, region.allocate(sizeof(Unit))) Unit;
}

/* what is allocated from here on is in the range, behind what was loaded */
bool LibraryImage::open_region()
{
    const size_t before = common::valign_up(mapped, port::page_size());
    if (!port::memory_map_at(static_cast<uint8_t *>(image_start()) + before,
                             ImageRegion::capacity - before))
        return false;
    mapped = ImageRegion::capacity;
    region.open(std::max(before, first_page));
    image_region = &region;
    return true;
}

LibraryImage::~LibraryImage()
{
    image_region = nullptr;
    if (!mapped)
        return;
    made->~Unit();
    port::memory_unmap(image_start(), mapped);
}

void write_library_identity(const CompileOptions &options, int target,
                            bool has_checks, OwnedArray<char> &out)
{
    std::array<char, 4096> program{};
    port::FileStat st{};
    if (port::process_executable(program.data(), program.size()) <= 0 ||
        port::path_stat(program.data(), &st))
        st = {};
    Checks checks;
    if (has_checks)
        checks = options.checks;
    const auto numbers = std::to_array<uint64_t>(
        {st.st_dev, st.st_ino, static_cast<uint64_t>(st.st_size),
         static_cast<uint64_t>(st.st_mtim.tv_sec),
         static_cast<uint64_t>(st.st_mtim.tv_nsec),
         static_cast<uint64_t>(target), uint64_t{options.is_msvc},
         uint64_t{options.panic_aborts},
         static_cast<uint64_t>(options.debug_format),
         uint64_t{checks.has_debug_assertions}, uint64_t{checks.overflow},
         uint64_t{checks.contracts}, uint64_t{checks.misuse}});
    const auto *bytes =
        static_cast<const char *>(static_cast<const void *>(numbers.data()));
    out.append_range(std::string_view(bytes, sizeof(numbers)));
    if (options.sysroot)
        out.append_range(std::string_view(options.sysroot));
    out.push_back('\0');
}

LibraryImage::Identity
LibraryImage::library_identity(const CompileOptions &options, int target)
{
    OwnedArray<char> all;
    write_library_identity(options, target, true, all);
    all.append_range(library_condition(options.configuration));
    Identity made{};
    common::digest_blake3(all.data(), all.size(), made.data(), made.size());
    return made;
}

/* all that the crates are read by, and what else there is of this compilation
   by then: its options for the crate itself */
LibraryImage::Identity
LibraryImage::crates_identity(const CompileOptions &options, int target)
{
    OwnedArray<char> all;
    write_library_identity(options, target, true, all);
    std::string_view directory;
    if (options.directory)
        directory = options.directory;
    for (const std::string_view text :
         {directory, options.configuration, options.externals, options.levels,
          options.paths}) {
        const auto size = std::bit_cast<std::array<char, 8>>(
            static_cast<uint64_t>(text.size()));
        all.append_range(size);
        all.append_range(text);
    }
    const auto numbers = std::to_array<uint32_t>(
        {options.edition, static_cast<uint32_t>(options.part),
         uint32_t{options.is_library}, uint32_t{options.is_macros},
         uint32_t{options.is_test}});
    all.append_range(std::bit_cast<std::array<char, sizeof(numbers)>>(numbers));
    Identity made{};
    common::digest_blake3(all.data(), all.size(), made.data(), made.size());
    return made;
}

/* false: there is none, or not of what is asked for and the files that are
   there */
bool LibraryImage::load(const char *from, const Identity &wanted,
                        const char *directory)
{
    const int fd = port::file_open_read(from);
    if (fd < 0)
        return false;
    port::FileStat st{};
    Header header{};
    const bool is_ours =
        !port::file_stat(fd, &st) &&
        port::file_read_bytes(fd, &header, sizeof(header)) ==
            static_cast<intptr_t>(sizeof(header)) &&
        header.mark == image_mark && header.identity == wanted &&
        header.size == static_cast<uint64_t>(st.st_size) &&
        header.size <= ImageRegion::capacity && header.own == &no_literal;
    if (is_ours && port::file_map_private_at(fd, image_start(), header.size)) {
        mapped = header.size;
        made = header.unit;
    }
    port::file_close(fd);
    if (!mapped)
        return false;
    bool is_current = true;
    for (const OwnedArray<SourceText> *files :
         {&made->sources, &made->program_files})
        for (const SourceText &file : *files)
            is_current = is_current && file.is_as_noted(directory);
    if (is_current)
        return true;
    port::memory_unmap(image_start(), mapped);
    mapped = 0;
    return false;
}

/* (to a name of its own first: another compilation may read the file, or write
   it too) */
bool LibraryImage::write(const char *to, const Identity &of) const
{
    auto *header = static_cast<Header *>(image_start());
    *header = {.mark = image_mark,
               .identity = of,
               .size = region.size(),
               .unit = made,
               .own = &no_literal};
    std::array<char, 4096> beside{};
    const int length =
        snprintf(beside.data(), beside.size(), "%s.%d", to, port::process_id());
    if (static_cast<size_t>(length) >= beside.size()) {
        errno = ENAMETOOLONG;
        return false;
    }
    const int fd = port::file_create_exclusive(beside.data());
    if (fd < 0)
        return false;
    bool is_written = port::file_write_all(fd, header, header->size);
    is_written = !port::file_close(fd) && is_written;
    is_written = is_written && !port::path_rename(beside.data(), to);
    if (!is_written) {
        const int saved = errno;
        port::path_remove(beside.data());
        errno = saved;
    }
    return is_written;
}

bool LibraryImage::finish(bool is_right)
{
    if (!image_region)
        return true;
    /* (as large as the library's largest file) */
    made->read_tokens.release();
    if (!crates_path)
        image_region = nullptr;
    if (loaded || !path || !is_right || write(path, identity))
        return true;
    image_region = nullptr;
    made->say("couldn't write the library's image `%s`: %s", path,
              strerror(errno));
    return false;
}

void LibraryImage::keep_crates(bool is_right)
{
    if (!image_region)
        return;
    made->read_tokens.release();
    image_region = nullptr;
    if (!is_right)
        return;
    /* (cargo makes the directory, but rustc does too) */
    std::array<char, 4096> directory{};
    const std::string_view file = crates_path;
    const size_t end = file.rfind('/');
    if (end != std::string_view::npos && end < directory.size()) {
        memcpy(directory.data(), file.data(), end);
        port::path_make_directory(directory.data());
    }
    static_cast<void>(write(crates_path, of_crates));
}

} // namespace rust

} // extern "C++"
