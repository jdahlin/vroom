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
    bytes = valign_up(std::max(bytes, unit), unit);
    void **from = &free_of(bytes);
    for (uint32_t i = 0; *from && i < most_looked_at; i++) {
        void *found = *from;
        if (size_of(found) >= bytes) {
            *from = *static_cast<void **>(found);
            return found;
        }
        from = static_cast<void **>(found);
    }
    auto *block =
        static_cast<uint8_t *>(common::region_push(&taken, unit + bytes, unit));
    size_before(block + unit) = bytes;
    return block + unit;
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
    if (path && is_at_fixed_address()) {
        find_identity(options, target);
        loaded = load() && is_current(options.directory);
        if (loaded)
            return;
        if (mapped)
            port::memory_unmap(image_start(), mapped);
        mapped = 0;
        if (port::memory_map_at(image_start(), ImageRegion::capacity))
            mapped = ImageRegion::capacity;
    }
    if (!mapped) {
        made = &own.emplace();
        return;
    }
    region.open(first_page);
    image_region = &region;
    made = new (common::OwnedPlacement{}, region.allocate(sizeof(Unit))) Unit;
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

void LibraryImage::find_identity(const CompileOptions &options, int target)
{
    OwnedArray<char> all;
    write_library_identity(options, target, true, all);
    all.append_range(library_condition(options.configuration));
    common::digest_blake3(all.data(), all.size(), identity.data(),
                          identity.size());
}

bool LibraryImage::load()
{
    const int fd = port::file_open_read(path);
    if (fd < 0)
        return false;
    port::FileStat st{};
    Header header{};
    const bool is_ours =
        !port::file_stat(fd, &st) &&
        port::file_read_bytes(fd, &header, sizeof(header)) ==
            static_cast<intptr_t>(sizeof(header)) &&
        header.mark == image_mark && header.identity == identity &&
        header.size == static_cast<uint64_t>(st.st_size) &&
        header.size <= ImageRegion::capacity && header.own == &no_literal;
    if (is_ours && port::file_map_private_at(fd, image_start(), header.size)) {
        mapped = header.size;
        made = header.unit;
    }
    port::file_close(fd);
    return mapped != 0;
}

/* whether each file is the one that was read */
bool LibraryImage::is_current(const char *directory) const
{
    if (!directory)
        directory = ".";
    for (const SourceText &source : made->sources) {
        if (!source.file)
            continue;
        std::array<char, 4096> joined{};
        port::FileStat st{};
        if (!port::vpath_join(directory, source.path, joined.data(),
                              joined.size()) ||
            port::path_stat(joined.data(), &st) || st.st_dev != source.device ||
            st.st_ino != source.file || st.st_size != source.size ||
            st.st_mtim.tv_sec != source.modified.tv_sec ||
            st.st_mtim.tv_nsec != source.modified.tv_nsec)
            return false;
    }
    return true;
}

/* (to a name of its own first: another compilation may read the file, or write
   it too) */
bool LibraryImage::write() const
{
    auto *header = static_cast<Header *>(image_start());
    *header = {.mark = image_mark,
               .identity = identity,
               .size = region.size(),
               .unit = made,
               .own = &no_literal};
    std::array<char, 4096> beside{};
    const int length = snprintf(beside.data(), beside.size(), "%s.%d", path,
                                port::process_id());
    if (static_cast<size_t>(length) >= beside.size()) {
        errno = ENAMETOOLONG;
        return false;
    }
    const int fd = port::file_create_exclusive(beside.data());
    if (fd < 0)
        return false;
    bool is_written = port::file_write_all(fd, header, header->size);
    is_written = !port::file_close(fd) && is_written;
    is_written = is_written && !port::path_rename(beside.data(), path);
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
    image_region = nullptr;
    if (!is_right || write())
        return true;
    made->say("couldn't write the library's image `%s`: %s", path,
              strerror(errno));
    return false;
}

} // namespace rust

} // extern "C++"
