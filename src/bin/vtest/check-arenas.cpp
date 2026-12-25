/*
 * vtest --check arenas: the tree has two bump allocators, common/region.h over
 * reserved address space and common/block-arena.h, which takes blocks as it
 * fills.
 *
 * On the text without comments and literals, what one written by hand has: the
 * header of its blocks, a structure with a pointer to its own type and nothing
 * else but sizes (`used`, `cap`, `size` and the like).  A file that has to have one is in
 * `exceptions`, with how many such places it has and why.  (One over address
 * space has nothing to be known by: a review finds it.)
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
    Exception{.path = "src/include/obj/obj.h",
              .places = 1,
              .why = "a section's bytes in pieces, in the object's region"},
};

constexpr std::array<std::string_view, 10> integers = {
    "size_t",   "uint8_t", "uint16_t", "uint32_t",  "uint64_t",
    "unsigned", "int",     "long",     "ptrdiff_t", "bool"};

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

constexpr std::array<std::string_view, 9> sizes = {
    "size", "used", "cap", "capacity", "room", "bytes", "length", "end", "at"};

enum class Member { Link, Size, Other };

/* every name declared in `a = 0, b` is a size's */
bool names_sizes(const char *p, const char *end)
{
    while (true) {
        std::string_view name = next_name(&p, end);
        if (std::ranges::find(sizes, name) == sizes.end())
            return false;
        p = std::find(p, end, ',');
        if (p == end)
            return true;
        p++;
    }
}

/* what the declaration [p, end) of a member of `structure` declares */
Member member_kind(const char *p, const char *end, std::string_view structure)
{
    if (std::find(p, end, '(') != end)
        return Member::Other;
    bool pointer = std::find(p, end, '*') != end;
    std::string_view type = next_name(&p, end);
    if (type == "struct" || type == "std")
        type = next_name(&p, end);
    if (pointer && type == structure)
        return Member::Link;
    if (!pointer && std::ranges::find(integers, type) != integers.end() &&
        names_sizes(p, end))
        return Member::Size;
    return Member::Other;
}

/* the structure whose name starts at p is a block's header */
bool is_block_header(const char *p, const char *end)
{
    std::string_view name = next_name(&p, end);
    if (name == "alignas") {
        p = std::find(p, end, ')');
        if (p == end)
            return false;
        p++;
        name = next_name(&p, end);
    }
    p = skip_space(p, end);
    if (name.empty() || p == end || *p != '{')
        return false;
    p++;
    bool linked = false;
    while (true) {
        p = skip_space(p, end);
        if (p == end)
            return false;
        if (*p == '}')
            return linked;
        const char *stop = std::find(p, end, ';');
        Member kind = member_kind(p, stop, name);
        if (stop == end || kind == Member::Other)
            return false;
        linked = linked || kind == Member::Link;
        p = stop + 1;
    }
}

void find(const char *text, const char *end, common::vector<size_t> *places)
{
    for (const char *p = text; p < end; p++) {
        if (!is_word(*p))
            continue;
        const char *stop = word_end(p, end);
        std::string_view word = {p, static_cast<size_t>(stop - p)};
        if ((word == "struct" || word == "class") && is_block_header(stop, end))
            places->push_back(static_cast<size_t>(p - text));
        p = stop - 1;
    }
}

int run_arenas(Context &c)
{
    return refuse_code(
        c, {.name = "arenas",
            .source = "check-arenas.cpp",
            .header = "src/include/common/block-arena.h",
            .what = "written by hand",
            .instead = "use common/block-arena.h (BlockArena), or "
                       "common/region.h over reserved address space",
            .exceptions = common::vspan(exceptions.data(), exceptions.size()),
            .find = find});
}

Check arenas = {.name = "arenas",
                .about = "no bump allocator but common/'s two",
                .run = run_arenas};
CheckRegistration arenas_registration(&arenas);

} // namespace

} // namespace vtest_check
