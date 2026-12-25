/*
 * vtest --check bytes: bytes in memory are read, written and aligned by
 * common/bytes.h, and LEB128 is written by common/leb128.h.
 *
 * On the text without comments and literals, what a helper written by hand has:
 *   - a value rounded up to a multiple, `(v + a - 1) / a * a` or
 *     `(v + a - 1) & ~(a - 1)`, a any name;
 *   - a value stored a byte at a time in a loop,
 *     `static_cast<uint8_t>(v >> (8 * i));`;
 *   - the step of an LEB128 loop, `v >>= 7`.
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
    Exception{.path = "src/arch/x64/codegen/simd.cpp",
              .places = 1,
              .why = "each byte goes to an offset of its own"},
    Exception{.path = "src/bin/vtest/suite-vlink-pe-bad.cpp",
              .places = 1,
              .why = "stops at the end of the input it damages"},
    Exception{.path = "src/include/common/leb128.h",
              .places = 4,
              .why = "LEB128 itself"},
};

/* code being read */
struct Reader {
    const char *at, *end;
    bool take(char c)
    {
        at = skip_space(at, end);
        if (at == end || *at != c)
            return false;
        at++;
        return true;
    }
    std::string_view word()
    {
        at = skip_space(at, end);
        const char *start = at;
        at = word_end(at, end);
        return {start, static_cast<size_t>(at - start)};
    }
    bool take(std::string_view text)
    {
        return std::ranges::all_of(text, [&](char c) { return take(c); });
    }
    /* `static_cast<T>`, if it is there */
    void cast()
    {
        Reader ahead = *this;
        if (ahead.word() == "static_cast" && ahead.take('<') &&
            !ahead.word().empty() && ahead.take('>'))
            *this = ahead;
    }
};

/* from a `+`: + a - 1) / a * a, or & ~(a - 1), or & -a */
bool is_rounding_up(Reader r)
{
    if (!r.take('+'))
        return false;
    const std::string_view to = r.word();
    if (to.empty() || !r.take('-') || r.word() != "1" || !r.take(')'))
        return false;
    Reader divided = r;
    if (divided.take('/') && divided.word() == to && divided.take('*') &&
        divided.word() == to)
        return true;
    if (!r.take('&'))
        return false;
    if (r.take('-')) {
        r.cast();
        r.take('(');
        return r.word() == to;
    }
    if (!r.take('~'))
        return false;
    r.cast();
    return r.take('(') && r.word() == to && r.take('-') && r.word() == "1";
}

/* from a `>>`: >> (8 * i)); or >> 8 * i); in a cast to a byte */
bool is_byte_of_loop(const char *text, Reader r)
{
    const char *start = r.at;
    if (!r.take(">>"))
        return false;
    const bool grouped = r.take('(');
    if (r.word() != "8" || !r.take('*'))
        return false;
    const std::string_view index = r.word();
    if (index.empty() || (index[0] >= '0' && index[0] <= '9') ||
        (grouped && !r.take(')')) || !r.take(')') || !r.take(';'))
        return false;
    while (start > text && start[-1] != ';' && start[-1] != '{')
        start--;
    /* what is stored: the cast right after the `=` */
    const char *cast = std::find(start, r.at, '=');
    if (cast == r.at)
        return false;
    Reader stored{.at = cast + 1, .end = r.at};
    return stored.word() == "static_cast" && stored.take('<') &&
           stored.word() == "uint8_t" && stored.take('>');
}

/* `>>= 7` */
bool is_leb128_step(Reader r)
{
    return r.take(">>=") && r.word() == "7";
}

void find(const char *text, const char *end, common::vector<size_t> *places)
{
    for (const char *p = text; p < end; p++) {
        Reader r{.at = p, .end = end};
        if ((*p == '+' && is_rounding_up(r)) ||
            (*p == '>' && (is_byte_of_loop(text, r) || is_leb128_step(r))))
            places->push_back(static_cast<size_t>(p - text));
    }
}

int run_bytes(Context &c)
{
    return refuse_code(
        c, {.name = "bytes",
            .source = "check-bytes.cpp",
            .header = "src/include/common/bytes.h",
            .what = "written by hand",
            .instead = "use common/bytes.h (valign_up, align_up_power, "
                       "bytes_store) and common/leb128.h",
            .exceptions = common::vspan(exceptions.data(), exceptions.size()),
            .find = find});
}

Check bytes = {.name = "bytes",
               .about = "no byte store, rounding up or LEB128 but "
                        "common/bytes.h's and common/leb128.h's",
               .run = run_bytes};
CheckRegistration bytes_registration(&bytes);

} // namespace

} // namespace vtest_check
