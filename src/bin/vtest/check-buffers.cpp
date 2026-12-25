/*
 * vtest --check buffers: the tree has one growable byte and text buffer,
 * common/buffer.h, and one loop that writes all of it, file_write_all.
 *
 * On the text without comments and literals, what one written by hand has:
 *   - a structure with a pointer to char or uint8_t, a capacity, and nothing
 *     but pointers and integers beside them;
 *   - a kept result of file_write_bytes or of a File's write(), which is how
 *     much of a short write to go on from.
 * A file that has to have one is in `exceptions`, with how many such places it
 * has and why.
 */
#include <algorithm>
#include <array>
#include <string_view>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array exceptions = {
    Exception{.path = "src/include/common/region.h",
              .places = 1,
              .why = "a bump allocator, not a buffer"},
    Exception{.path = "src/include/host-posix/host/file.h",
              .places = 1,
              .why = "file_write_chunks: the layer file_write_all is made on"},
    Exception{.path = "src/include/port/file.h",
              .places = 1,
              .why = "file_write_all itself"},
    Exception{.path = "src/include/port/job-regions.h",
              .places = 1,
              .why = "the regions themselves"},
    Exception{.path = "src/port/pure-virtual.cpp",
              .places = 1,
              .why = "the last message before the process aborts"},
};

constexpr std::array<std::string_view, 11> integers = {
    "size_t", "uint8_t",  "uint16_t", "uint32_t",  "uint64_t", "unsigned",
    "int",    "intptr_t", "long",     "ptrdiff_t", "bool"};

bool is_capacity(std::string_view name)
{
    return name.starts_with("cap") || name.ends_with("cap") ||
           name.ends_with("capacity") || name == "room";
}

/* the word at p, after spaces and the scopes before a `::` */
std::string_view next_name(const char **p, const char *end)
{
    std::string_view name;
    while (true) {
        const char *start = skip_space(*p, end);
        *p = word_end(start, end);
        name = {start, static_cast<size_t>(*p - start)};
        if (end - *p < 2 || (*p)[0] != ':' || (*p)[1] != ':')
            return name;
        *p += 2;
    }
}

struct Members {
    bool bytes = false, capacity = false;
};

/* takes in the member declaration [p, end); false: not a buffer's */
bool add_member(const char *p, const char *end, Members *members)
{
    if (std::find(p, end, '(') != end)
        return false;
    std::string_view type = next_name(&p, end);
    while (type == "const" || type == "struct")
        type = next_name(&p, end);
    p = skip_space(p, end);
    if (p < end && *p == '*') {
        if (type == "char" || type == "uint8_t")
            members->bytes = true;
        return true;
    }
    if (std::ranges::find(integers, type) == integers.end())
        return false;
    while (p < end) {
        members->capacity =
            members->capacity || is_capacity(next_name(&p, end));
        p = std::find(p, end, ',');
        if (p < end)
            p++;
    }
    return true;
}

/* the structure whose name starts at p is a buffer */
bool is_buffer(const char *p, const char *end)
{
    std::string_view name = next_name(&p, end);
    p = skip_space(p, end);
    if (name.empty() || p == end || *p != '{')
        return false;
    p++;
    Members members;
    while (true) {
        p = skip_space(p, end);
        if (p == end)
            return false;
        if (*p == '}')
            return members.bytes && members.capacity;
        if (*p == '#') { /* an #if around a member */
            p = std::find(p, end, '\n');
            continue;
        }
        const char *stop = std::find(p, end, ';');
        if (stop == end || !add_member(p, stop, &members))
            return false;
        p = stop + 1;
    }
}

/* the call whose name starts at p is what a variable is set to */
bool is_kept(const char *text, const char *p)
{
    while (p > text && (is_word(p[-1]) || p[-1] == ':' || p[-1] == '.'))
        p--;
    while (p > text && is_space(p[-1]))
        p--;
    return p > text && p[-1] == '=';
}

void find(const char *text, const char *end, common::vector<size_t> *places)
{
    for (const char *p = text; p < end; p++) {
        if (!is_word(*p))
            continue;
        const char *stop = word_end(p, end);
        std::string_view word = {p, static_cast<size_t>(stop - p)};
        if (((word == "struct" || word == "class") && is_buffer(stop, end)) ||
            ((word == "file_write_bytes" ||
              (word == "write" && p > text && p[-1] == '.')) &&
             is_kept(text, p)))
            places->push_back(static_cast<size_t>(p - text));
        p = stop - 1;
    }
}

int run_buffers(Context &c)
{
    return refuse_code(
        c, {.name = "buffers",
            .source = "check-buffers.cpp",
            .header = "src/include/common/buffer.h",
            .what = "written by hand",
            .instead = "use common/buffer.h (Buffer), and port/file.h's "
                       "file_write_all to write all of it",
            .exceptions = common::vspan(exceptions.data(), exceptions.size()),
            .find = find});
}

Check buffers = {.name = "buffers",
                 .about = "no byte or text buffer but common/buffer.h's",
                 .run = run_buffers};
CheckRegistration buffers_registration(&buffers);

} // namespace

} // namespace vtest_check
