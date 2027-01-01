/*
 * image-zone.cpp: the zone, and its file (image-zone.h).
 *
 * The zone: the caller's page, then what malloc is asked for, one block behind
 * the other; from zone_base + 1 TiB on what is reserved by whole pages; at the
 * very end the stack.
 *
 * A file: a head; `about`; the program's words that changed, each with its
 * address, and those of its thread-locals, by their place in the block; a list
 * of stretches of pages; and the pages themselves, which are mapped copy on
 * write, so that a process pays for those it looks at.
 */
#include "port/image-zone.h"

#include "common/allocator.h"
#include "common/buffer.h"
#include "common/bytes.h"
#include "common/vector.h"

#if defined(__linux__) && defined(__GLIBC__) &&                                \
    (defined(__x86_64__) || defined(__aarch64__)) && !VCC_ASAN &&              \
    !defined(__SANITIZE_THREAD__)
#define ZONE_HOST true
#if defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#undef ZONE_HOST
#endif
#endif
#endif

#ifdef ZONE_HOST
#include <algorithm>
#include <array>
#include <bit>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

#include "port/memory.h"
#endif

namespace port
{

#ifdef ZONE_HOST

namespace
{

constexpr uintptr_t pages_begin = zone_base + (uintptr_t{1} << 40);
constexpr uint64_t file_magic = 0x31656e6f7a767876; /* "vxvzone1" */
/* a hole this small between two stretches is written as zeros */
constexpr size_t hole_pages = 8;

struct FileHead {
    uint64_t magic;
    uint64_t file_size; /* (one that was cut short has pages that fault) */
    uint64_t about_size;
    uint64_t data_words, thread_words, stretches;
};
struct Word {
    uintptr_t at;
    uintptr_t value;
};
struct Stretch {
    uintptr_t at;
    size_t size;
    size_t offset; /* in the file */
};
struct Range {
    uintptr_t from, to;
    bool is_code = false;
};
/* before each block; what follows is aligned to 16 */
struct BlockHead {
    size_t size;
    size_t unused;
};

struct ProgramParts {
    Range whole = {};
    Range data = {};
    Range thread = {};
    bool is_fixed = false;
};

uintptr_t heap_next, pages_next;
uintptr_t last_block;
ProgramParts program;
/* data and thread-locals as they were at zone_open */
uintptr_t *data_before, *thread_before;

/* (dl_iterate_phdr's first is the program) */
int program_part_add(struct dl_phdr_info *info, size_t /*size*/, void *to)
{
    auto &parts = *static_cast<ProgramParts *>(to);
    parts.is_fixed = info->dlpi_addr == 0;
    Range fixed = {};
    parts.whole.from = UINTPTR_MAX;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const auto &part = info->dlpi_phdr[i];
        const uintptr_t at = info->dlpi_addr + part.p_vaddr;
        if (part.p_type == PT_LOAD) {
            parts.whole.from = std::min(parts.whole.from, at);
            parts.whole.to = std::max(parts.whole.to, at + part.p_memsz);
            if (part.p_flags & PF_W)
                parts.data = {.from = at, .to = at + part.p_memsz};
        } else if (part.p_type == PT_GNU_RELRO) {
            fixed = {.from = at, .to = at + part.p_memsz};
        } else if (part.p_type == PT_TLS && info->dlpi_tls_data) {
            const auto block = std::bit_cast<uintptr_t>(info->dlpi_tls_data);
            parts.thread = {.from = block, .to = block + part.p_memsz};
        }
    }
    parts.data.from = std::max(parts.data.from, fixed.to);
    for (Range *r : {&parts.data, &parts.thread}) {
        r->from = (r->from + 7) & ~uintptr_t{7};
        r->to &= ~uintptr_t{7};
    }
    return 1;
}

uintptr_t *words_copy(Range range)
{
    void *copy = port::memory_map(range.to - range.from + 8);
    if (!copy)
        common::out_of_memory();
    memcpy(copy, std::bit_cast<const void *>(range.from),
           range.to - range.from);
    return static_cast<uintptr_t *>(copy);
}

void words_changed(Range range, const uintptr_t *before, uintptr_t base,
                   common::vector<Word> &changed)
{
    const auto *now = std::bit_cast<const uintptr_t *>(range.from);
    const size_t count = (range.to - range.from) / sizeof *now;
    for (size_t i = 0; i < count; i++)
        if (now[i] != before[i])
            changed.push_back(
                {.at = range.from + i * 8 - base, .value = now[i]});
}

/* memory that is this process's alone: all that is mapped but the program and
   the zone */
bool foreign_read(common::vector<Range> &foreign)
{
    FILE *maps = fopen("/proc/self/maps", "re");
    if (!maps)
        return false;
    std::array<char, 4352> line = {};
    while (fgets(line.data(), line.size(), maps)) {
        char *end = nullptr;
        Range r = {};
        r.from = strtoull(line.data(), &end, 16);
        r.to = strtoull(end + 1, &end, 16);
        r.is_code = end[3] == 'x'; /* " r-xp" */
        if (r.from >= program.whole.from && r.from < program.whole.to)
            continue;
        if (zone_has(std::bit_cast<const void *>(r.from)))
            continue;
        if (foreign.empty() || foreign.back().to != r.from ||
            foreign.back().is_code != r.is_code)
            foreign.push_back(r);
        else
            foreign.back().to = r.to;
    }
    (void)fclose(maps);
    return true;
}

/* (on the stack a place in code is what is left of a call that has ended: the
   live ones are the program's own) */
bool is_foreign(const common::vector<Range> &foreign, uintptr_t value,
                bool is_stack = false)
{
    if (value < foreign.front().from || value >= foreign.back().to)
        return false;
    for (const Range &r : foreign)
        if (value >= r.from && value < r.to)
            return !is_stack || !r.is_code;
    return false;
}

/* why it is no image: what the word is, and where it is */
std::array<char, 200> reason;
const char *foreign_say(uintptr_t at, uintptr_t value, const char *where)
{
    snprintf(reason.data(), reason.size(),
             "the word at %#zx (%s) points to memory of the process: %#zx",
             static_cast<size_t>(at), where, static_cast<size_t>(value));
    return reason.data();
}

/* the pages of a range that are there and not zero, as stretches */
bool stretches_find(int pagemap, Range range, size_t page,
                    common::vector<Stretch> &found)
{
    std::array<uint64_t, 4096> entries = {};
    constexpr uint64_t is_there = uint64_t{3} << 62; /* present, or swapped */
    for (uintptr_t at = range.from; at < range.to;
         at += entries.size() * page) {
        const ssize_t n = pread(pagemap, entries.data(), sizeof entries,
                                static_cast<off_t>(at / page * 8));
        if (n != static_cast<ssize_t>(sizeof entries))
            return false;
        for (size_t i = 0; i < entries.size(); i++) {
            const uintptr_t p = at + i * page;
            if (p >= range.to || !(entries[i] & is_there))
                continue;
            const auto *words = std::bit_cast<const uint64_t *>(p);
            uint64_t any = 0;
            for (size_t w = 0; w < page / 8 && !any; w++)
                any |= words[w];
            if (!any)
                continue;
            if (!found.empty() &&
                p - (found.back().at + found.back().size) <= hole_pages * page)
                found.back().size = p + page - found.back().at;
            else
                found.push_back({.at = p, .size = page, .offset = 0});
        }
    }
    return true;
}

bool write_at(int file, const void *bytes, size_t size, size_t offset)
{
    const auto *at = static_cast<const char *>(bytes);
    while (size) {
        const ssize_t n = pwrite(file, at, size, static_cast<off_t>(offset));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        at += n;
        offset += static_cast<size_t>(n);
        size -= static_cast<size_t>(n);
    }
    return true;
}

} // namespace

bool zone_possible()
{
    if (!zone_serves_malloc)
        return false;
    if (!program.whole.to)
        dl_iterate_phdr(program_part_add, &program);
    return program.is_fixed && program.thread.to && program.data.to;
}

static void *pages_reserve(size_t bytes)
{
    const size_t page = port::page_size();
    const uintptr_t at = pages_next;
    /* (a page between two: what runs over one is not in the next) */
    pages_next += common::align_up_power(bytes, page) + page;
    if (pages_next > std::bit_cast<uintptr_t>(zone_stack()))
        return nullptr;
    return std::bit_cast<void *>(at);
}

bool zone_map()
{
    void *at = port::memory_map_at(zone_root(), zone_size);
    if (!at)
        return false;
    /* (below the stack: nothing) */
    mprotect(zone_stack(), port::page_size(), PROT_NONE);
    heap_next = zone_base + zone_root_size;
    pages_next = pages_begin;
    zone_reserve = pages_reserve;
    return true;
}

void zone_open()
{
    data_before = words_copy(program.data);
    thread_before = words_copy(program.thread);
    zone_is_open = true;
}

void zone_close()
{
    zone_is_open = false;
}

void *zone_allocate(size_t bytes)
{
    if (bytes > zone_size / 4)
        return nullptr;
    const size_t size = (bytes + 15) & ~size_t{15};
    auto *head = std::bit_cast<BlockHead *>(heap_next);
    last_block = heap_next;
    heap_next += sizeof(BlockHead) + size;
    if (heap_next > pages_begin)
        return nullptr;
    head->size = size;
    return head + 1;
}

size_t zone_bytes_of(const void *p)
{
    return (static_cast<const BlockHead *>(p) - 1)->size;
}

void zone_release(void *p)
{
    auto *head = static_cast<BlockHead *>(p) - 1;
    if (!zone_is_open || std::bit_cast<uintptr_t>(head) != last_block)
        return;
    memset(p, 0, head->size);
    heap_next = last_block;
    last_block = 0;
}

void *zone_reallocate(void *p, size_t bytes)
{
    const size_t had = zone_bytes_of(p);
    if (zone_is_open &&
        std::bit_cast<uintptr_t>(p) - sizeof(BlockHead) == last_block &&
        bytes > had && bytes < zone_size / 4) {
        const size_t size = (bytes + 15) & ~size_t{15};
        heap_next += size - had;
        (static_cast<BlockHead *>(p) - 1)->size = size;
        return heap_next > pages_begin ? nullptr : p;
    }
    if (bytes <= had)
        return p;
    void *made = zone_is_open ? zone_allocate(bytes) : malloc(bytes);
    if (made)
        memcpy(made, p, had);
    return made;
}

const char *zone_write(const char *path, const void *about, size_t about_size,
                       const void *stack_used)
{
    const size_t page = port::page_size();
    common::Owned<common::vector<Word>> data, thread;
    const uintptr_t *data_was = std::exchange(data_before, nullptr);
    const uintptr_t *thread_was = std::exchange(thread_before, nullptr);
    words_changed(program.data, data_was, 0, data);
    words_changed(program.thread, thread_was, program.thread.from, thread);

    common::Owned<common::vector<Range>> foreign;
    if (!foreign_read(foreign) || foreign.empty())
        return "cannot read /proc/self/maps";
    for (const Word &w : data)
        if (is_foreign(foreign, w.value))
            return foreign_say(w.at, w.value, "data");
    for (const Word &w : thread)
        if (is_foreign(foreign, w.value))
            return foreign_say(w.at, w.value, "thread-local");

    /* (what calls that have ended left below the stack is nobody's) */
    const auto used = std::bit_cast<uintptr_t>(stack_used);
    const uintptr_t used_page = used & ~(page - 1);
    memset(std::bit_cast<void *>(used_page), 0, used - used_page);

    const int pagemap = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
    if (pagemap < 0)
        return "cannot read /proc/self/pagemap";
    common::Owned<common::vector<Stretch>> stretches;
    const std::array<Range, 3> ranges = {
        Range{.from = zone_base, .to = heap_next},
        Range{.from = pages_begin, .to = pages_next},
        Range{.from = used_page, .to = zone_base + zone_size}};
    bool is_read = true;
    for (const Range &r : ranges)
        is_read = is_read && stretches_find(pagemap, r, page, stretches);
    close(pagemap);
    if (!is_read)
        return "cannot read /proc/self/pagemap";

    FileHead head = {.magic = file_magic,
                     .file_size = 0,
                     .about_size = about_size,
                     .data_words = data.size(),
                     .thread_words = thread.size(),
                     .stretches = stretches.size()};
    const size_t about_room = common::align_up_power(about_size, 8);
    size_t offset = sizeof head + about_room +
                    (data.size() + thread.size()) * sizeof(Word) +
                    stretches.size() * sizeof(Stretch);
    offset = common::align_up_power(offset, page);
    for (Stretch &s : stretches) {
        const auto *words = std::bit_cast<const uintptr_t *>(s.at);
        for (size_t i = 0; i < s.size / 8; i++)
            if (is_foreign(foreign, words[i], s.at >= used_page))
                return foreign_say(s.at + i * 8, words[i],
                                   s.at >= used_page ? "stack" : "memory");
        s.offset = offset;
        offset += s.size;
    }
    head.file_size = offset;

    common::OwnedBuffer text;
    common::buffer_format_append(text.get(), "%s.%d", path, getpid());
    const int file =
        open(text.data(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (file < 0)
        return "cannot write the file";
    size_t at = sizeof head;
    bool is_written = write_at(file, &head, sizeof head, 0) &&
                      write_at(file, about, about_size, at);
    at += about_room;
    is_written = is_written &&
                 write_at(file, data.data(), data.size() * sizeof(Word), at);
    at += data.size() * sizeof(Word);
    is_written = is_written && write_at(file, thread.data(),
                                        thread.size() * sizeof(Word), at);
    at += thread.size() * sizeof(Word);
    is_written = is_written && write_at(file, stretches.data(),
                                        stretches.size() * sizeof(Stretch), at);
    for (const Stretch &s : stretches)
        is_written =
            is_written &&
            write_at(file, std::bit_cast<const void *>(s.at), s.size, s.offset);
    is_written = close(file) == 0 && is_written;
    if (is_written && rename(text.data(), path) == 0)
        return nullptr;
    unlink(text.data());
    return "cannot write the file";
}

bool zone_refuse(const char *path, const void *about, size_t about_size)
{
    const FileHead head = {.magic = file_magic,
                           .file_size = sizeof head + about_size,
                           .about_size = about_size,
                           .data_words = 0,
                           .thread_words = 0,
                           .stretches = 0};
    common::OwnedBuffer text;
    common::buffer_format_append(text.get(), "%s.%d", path, getpid());
    const int file =
        open(text.data(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (file < 0)
        return false;
    bool is_written = write_at(file, &head, sizeof head, 0) &&
                      write_at(file, about, about_size, sizeof head);
    is_written = close(file) == 0 && is_written;
    if (is_written && rename(text.data(), path) == 0)
        return true;
    unlink(text.data());
    return false;
}

bool zone_file_open(const char *path, ZoneFile &file)
{
    file.descriptor = open(path, O_RDONLY | O_CLOEXEC);
    if (file.descriptor < 0)
        return false;
    struct stat st = {};
    /* (it has addresses of code: nobody else may have written it) */
    if (fstat(file.descriptor, &st) == 0 && S_ISREG(st.st_mode) &&
        st.st_uid == geteuid() && !(st.st_mode & (S_IWGRP | S_IWOTH)) &&
        static_cast<size_t>(st.st_size) >= sizeof(FileHead)) {
        file.size = static_cast<size_t>(st.st_size);
        void *bytes = mmap(nullptr, file.size, PROT_READ, MAP_PRIVATE,
                           file.descriptor, 0);
        if (bytes != MAP_FAILED)
            file.bytes = static_cast<const unsigned char *>(bytes);
    }
    FileHead head = {};
    if (file.bytes)
        memcpy(&head, file.bytes, sizeof head);
    if (head.magic != file_magic || head.file_size != file.size ||
        head.about_size > file.size - sizeof head) {
        zone_file_close(file);
        return false;
    }
    file.about = file.bytes + sizeof head;
    file.about_size = head.about_size;
    return true;
}

void zone_file_close(ZoneFile &file)
{
    if (file.bytes)
        munmap(const_cast<unsigned char *>(file.bytes), file.size);
    if (file.descriptor >= 0)
        close(file.descriptor);
    file = {};
}

bool zone_load(ZoneFile &file)
{
    if (!zone_map())
        return false;
    FileHead head = {};
    memcpy(&head, file.bytes, sizeof head);
    const auto *data = std::bit_cast<const Word *>(
        file.bytes + sizeof head + ((head.about_size + 7) & ~size_t{7}));
    const Word *thread = data + head.data_words;
    const auto *stretches =
        std::bit_cast<const Stretch *>(thread + head.thread_words);
    for (size_t i = 0; i < head.stretches; i++) {
        const Stretch &s = stretches[i];
        if (mmap(std::bit_cast<void *>(s.at), s.size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_FIXED, file.descriptor,
                 static_cast<off_t>(s.offset)) == MAP_FAILED)
            common::job_fail_errno("cannot map an image");
    }
    for (size_t i = 0; i < head.data_words; i++)
        *std::bit_cast<uintptr_t *>(data[i].at) = data[i].value;
    for (size_t i = 0; i < head.thread_words; i++)
        *std::bit_cast<uintptr_t *>(program.thread.from + thread[i].at) =
            thread[i].value;
    zone_file_close(file);
    return true;
}

#else

bool zone_possible()
{
    return false;
}
bool zone_map()
{
    return false;
}
void zone_open()
{
}
void zone_close()
{
}
void *zone_allocate(size_t /*bytes*/)
{
    return nullptr;
}
void *zone_reallocate(void * /*p*/, size_t /*bytes*/)
{
    return nullptr;
}
void zone_release(void * /*p*/)
{
}
size_t zone_bytes_of(const void * /*p*/)
{
    return 0;
}
bool zone_refuse(const char * /*path*/, const void * /*about*/,
                 size_t /*about_size*/)
{
    return false;
}
const char *zone_write(const char * /*path*/, const void * /*about*/,
                       size_t /*about_size*/, const void * /*stack_used*/)
{
    return "not on this host";
}
bool zone_file_open(const char * /*path*/, ZoneFile & /*file*/)
{
    return false;
}
void zone_file_close(ZoneFile & /*file*/)
{
}
bool zone_load(ZoneFile & /*file*/)
{
    return false;
}

#endif

} // namespace port
