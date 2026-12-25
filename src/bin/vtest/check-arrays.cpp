/*
 * vtest --check arrays: the tree has one growable array, common/vector.h.
 *
 * On the text without comments and literals, what an array grown by hand has:
 *   - a call of realloc() or reallocarray();
 *   - a capacity that doubles: a name that starts or ends with `cap`, or ends
 *     in `capacity` or `room`, beside `* 2`, `2 *` or `*= 2`.
 * A file that has to have one is in `exceptions`, with how many such places it
 * has and why: one more is refused, and so is a row that is out of date.
 */
#include <algorithm>
#include <array>
#include <string_view>
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Exception {
    const char *path;
    int places;
    const char *why;
};
constexpr std::array exceptions = {
    Exception{.path = "src/driver/job-buffer.cpp",
              .places = 1,
              .why = "a job's output: pages of a region that jobs reuse"},
    Exception{.path = "src/frontend/c/literal.cpp",
              .places = 1,
              .why = "the pieces of one string literal, on the stack up to 8"},
    Exception{.path = "src/frontend/c/node.cpp",
              .places = 2,
              .why = "IdList: on the stack up to 16, copied by the block"},
    Exception{.path = "src/frontend/lex/lex.cpp",
              .places = 1,
              .why = "a queue: grows into a ring in its order"},
    Exception{.path = "src/frontend/pp/directive.cpp",
              .places = 1,
              .why = "a macro's parameters, on the stack until many"},
    Exception{.path = "src/frontend/pp/text-output.cpp",
              .places = 1,
              .why = "the -E text: pages kept for the next job"},
    Exception{.path = "src/include/common/allocator.h",
              .places = 1,
              .why = "the heap allocator itself"},
    Exception{.path = "src/include/common/buffer.h",
              .places = 3,
              .why = "the byte buffer"},
    Exception{.path = "src/include/common/scratch.h",
              .places = 1,
              .why = "a block sized for each use, its contents not kept"},
    Exception{.path = "src/include/common/softfloat.h",
              .places = 3,
              .why = "the digits of a big decimal, inline until long"},
    Exception{.path = "src/include/frontend/cplusplus/owned.h",
              .places = 3,
              .why = "the C++ front end's array: page snapshots, checked by "
                     "its index type"},
    Exception{.path = "src/include/host-windows/host/posix-missing.h",
              .places = 4,
              .why = "getline() and the like for Windows"},
    Exception{.path = "src/include/port/job-regions.h",
              .places = 2,
              .why = "the regions themselves"},
    Exception{.path = "src/ld/input-load.cpp",
              .places = 1,
              .why = "a table's size, set once"},
    Exception{.path = "src/port/task.cpp",
              .places = 1,
              .why = "a queue: grows into a ring in its order"},
};

constexpr std::array<const char *, 5> skipped = {
    "src/test/", "src/headers/", "src/runtime/", "src/third_party/",
    "src/include/common/vector.h"};
constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};

bool is_capacity(std::string_view name)
{
    return name.starts_with("cap") || name.ends_with("cap") ||
           name.ends_with("capacity") || name.ends_with("room");
}

bool is_reallocation(std::string_view name)
{
    return name == "realloc" || name == "reallocarray";
}

/* the word that ends before p, spaces skipped */
std::string_view word_before(const char *text, const char *p)
{
    while (p > text && is_space(p[-1]))
        p--;
    const char *last = p;
    while (p > text && is_word(p[-1]))
        p--;
    return {p, static_cast<size_t>(last - p)};
}

/* the name a chain `a->b.c` at p ends in, spaces skipped */
std::string_view name_after(const char *p, const char *end)
{
    std::string_view name;
    while (true) {
        p = skip_space(p, end);
        const char *last = word_end(p, end);
        name = {p, static_cast<size_t>(last - p)};
        p = last;
        if (end - p > 1 && *p == '.')
            p++;
        else if (end - p > 2 &&
                 ((p[0] == '-' && p[1] == '>') || (p[0] == ':' && p[1] == ':')))
            p += 2;
        else
            return name;
    }
}

/* the `*` at p doubles a capacity */
bool is_doubling(const char *text, const char *p, const char *end)
{
    std::string_view before = word_before(text, p);
    if (before == "2")
        return is_capacity(name_after(p + 1, end));
    if (!is_capacity(before))
        return false;
    p++;
    if (p < end && *p == '=')
        p++;
    return name_after(p, end) == "2";
}

const Exception *exception_of(const char *path)
{
    for (const Exception &e : exceptions)
        if (!strcmp(e.path, path))
            return &e;
    return nullptr;
}

void print_line(Context &c, const SourceFile &f, size_t position, int line)
{
    const char *first = f.text + position, *last = first;
    while (first > f.text && first[-1] != '\n')
        first--;
    while (*last && *last != '\n')
        last++;
    first = skip_space(first, last);
    c.print("%s:%d: %.*s", f.path, line, static_cast<int>(last - first), first);
}

int run_arrays(Context &c)
{
    Selection s{.prefix = "src/",
                .suffixes = suffixes.data(),
                .suffix_count = suffixes.size(),
                .skips = skipped.data(),
                .skip_count = skipped.size()};
    int found = 0;
    bool outdated = false;
    for (const SourceFile &f : c.tree) {
        if (!selected(s, f.path))
            continue;
        common::vector<size_t> places;
        char *code = mask_code(f.text, f.size, ' ', 1, false);
        const char *end = code + f.size;
        for (const char *p = code; p < end; p++)
            if ((*p == '*' && is_doubling(code, p, end)) ||
                (*p == '(' && is_reallocation(word_before(code, p))))
                places.push_back(static_cast<size_t>(p - code));
        free(code);
        int allowed = 0;
        if (const Exception *e = exception_of(f.path))
            allowed = e->places;
        if (std::ssize(places) == allowed)
            continue;
        if (std::ssize(places) < allowed) {
            c.print("%s: %d places, its row in check-arrays.cpp says %d",
                    f.path, static_cast<int>(places.size()), allowed);
            outdated = true;
            continue;
        }
        LineCounter lines = {.text = f.text};
        for (size_t place : places)
            print_line(c, f, place, lines.at(place));
        found += static_cast<int>(places.size()) - allowed;
    }
    const char *instead = "";
    if (found)
        instead = ": use common/vector.h (vector, Owned<vector>), for text "
                  "common/buffer.h";
    c.print("arrays: %d grown by hand%s", found, instead);
    return verdict(found || outdated);
}

Check arrays = {.name = "arrays",
                .about = "no growable array but common/vector.h's",
                .run = run_arrays};
CheckRegistration arrays_registration(&arrays);

} // namespace

} // namespace vtest_check
