/*
 * vtest --check std-headers: the C++ library headers vcc's sources may include (vtest --check std-headers
 * before it): every `#include <name>` without a '.' is one, and only ALLOWED may be included;
 * the inserters and stream iterators, and the compiler builtins that are expressions of
 * their own (clang-query has no matcher for them), stay out of the sources.
 *   --list prints each C++ library include of src/.
 */
#include <array>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 16> allowed_headers = {
    "utility",         "bit",     "type_traits",
    "concepts",        "limits",  "initializer_list",
    "cstdint",         "cstddef", "array",
    "algorithm",       "atomic",  "optional",
    "source_location", "ranges",  "string_view",
    "variant"};

/* directories whose files are not part of vcc: test inputs, the compiled program's headers and
   run-time library, the host-only tools that link clang or Alive2, and vbuild */
constexpr std::array<const char *, 6> exempt = {
    "src/test/",       "src/headers/",
    "src/runtime/",    "src/tools/clang-builtins/",
    "src/bin/vbuild/", "src/bin/virprove/"};

constexpr std::array<const char *, 6> suffixes = {".c", ".cpp", ".cppm",
                                                  ".h", ".hpp", ".inc"};

constexpr std::array<const char *, 3> builtin_wrappers = {
    "src/include/port/cpu.h", "src/include/host-posix/host/cpu.h",
    "src/include/host-windows/host/cpu.h"};

constexpr std::array<const char *, 10> banned_names = {
    "istream_iterator",     "ostream_iterator",
    "istreambuf_iterator",  "ostreambuf_iterator",
    "back_insert_iterator", "front_insert_iterator",
    "insert_iterator",      "back_inserter",
    "front_inserter",       "inserter"};

struct ExpressionBuiltin {
    const char *name;
    const char *instead;
};
constexpr std::array<ExpressionBuiltin, 11> expression_builtins = {{
    {.name = "offsetof", .instead = "offsetof from <stddef.h>"},
    {.name = "va_arg", .instead = "va_arg from <stdarg.h>"},
    {.name = "bit_cast", .instead = "std::bit_cast"},
    {.name = "shufflevector", .instead = "a named wrapper"},
    {.name = "FILE", .instead = "std::source_location"},
    {.name = "FILE_NAME", .instead = "std::source_location"},
    {.name = "LINE", .instead = "std::source_location"},
    {.name = "COLUMN", .instead = "std::source_location"},
    {.name = "FUNCTION", .instead = "port::caller_function (port/cpu.h)"},
    {.name = "FUNCSIG", .instead = "std::source_location"},
    {.name = "source_location", .instead = "std::source_location"},
}};

bool header_allowed(const char *name, size_t length)
{
    bool found = false;
    for (const char *a : allowed_headers)
        found = found || word_is(name, length, a);
    return found;
}

/* the banned names after the std scope, anywhere: the match has no word boundary before `std` */
void banned_names_in(Context &c, const SourceFile &f, int *bad)
{
    LineCounter lines{.text = f.text};
    const char *end = f.text + f.size;
    for (const char *p = f.text; (p = static_cast<const char *>(memchr(
                                      p, 's', static_cast<size_t>(end - p))));
         p++) {
        if (end - p < 5 || memcmp(p, "std::", 5))
            continue;
        const char *name = p + 5;
        const char *stop = word_end(name, end);
        for (const char *b : banned_names) {
            if (!word_is(name, static_cast<size_t>(stop - name), b))
                continue;
            c.print("%s:%d: std::%s streams or allocates "
                    "(doc/RESEARCH-std-freestanding.md)",
                    f.path, lines.at(static_cast<size_t>(p - f.text)), b);
            (*bad)++;
        }
    }
}

/* __builtin_NAME( outside comments and literals */
void expression_builtins_in(Context &c, const SourceFile &f, int *bad)
{
    char *code = mask_code(f.text, f.size, 'x', 0, false);
    LineCounter lines{.text = code};
    const char *end = code + f.size;
    for (const char *p = code; (p = static_cast<const char *>(memchr(
                                    p, '_', static_cast<size_t>(end - p))));
         p++) {
        if (end - p < 10 || memcmp(p, "__builtin_", 10))
            continue;
        if (p > code && is_word(p[-1]))
            continue;
        const char *name = p + 10;
        const char *stop = word_end(name, end);
        const char *paren = skip_space(stop, end);
        if (paren >= end || *paren != '(')
            continue;
        for (const ExpressionBuiltin &b : expression_builtins) {
            if (!word_is(name, static_cast<size_t>(stop - name), b.name))
                continue;
            c.print("%s:%d: __builtin_%s: use %s (.clang-tidy's "
                    "custom-no-raw-builtin covers the call forms)",
                    f.path, lines.at(static_cast<size_t>(p - code)), b.name,
                    b.instead);
            (*bad)++;
        }
    }
    free(code);
}

/* the includes of a file as the pattern ^\s*#\s*include\s*<([^>.]+)>: (line, name) */
void includes_of(Context &c, const SourceFile &f, int *bad, bool list)
{
    const char *begin = f.text;
    const char *end = f.text + f.size;
    LineCounter lines{.text = f.text};
    const char *p = begin;
    while (p < end) {
        /* a line start from p on */
        const char *q = skip_space(p, end);
        bool matched = false;
        const char *after = nullptr;
        if (q < end && *q == '#') {
            q = skip_space(q + 1, end);
            if (end - q >= 7 && !memcmp(q, "include", 7)) {
                q = skip_space(q + 7, end);
                if (q < end && *q == '<') {
                    const char *name = q + 1;
                    const char *stop = name;
                    while (stop < end && *stop != '>' && *stop != '.')
                        stop++;
                    if (stop > name && stop < end && *stop == '>') {
                        matched = true;
                        after = stop + 1;
                        const char *first = name;
                        const char *last = stop;
                        while (first < last && is_space(*first))
                            first++;
                        while (last > first && is_space(last[-1]))
                            last--;
                        int line = lines.at(static_cast<size_t>(p - begin));
                        if (list)
                            c.print("%s:%d: <%.*s>", f.path, line,
                                    static_cast<int>(last - first), first);
                        if (!header_allowed(
                                first, static_cast<size_t>(last - first))) {
                            c.print(
                                "%s:%d: <%.*s> is not an allowed C++ "
                                "library header (vtest --check std-headers, "
                                "doc/RESEARCH-std-freestanding.md)",
                                f.path, line, static_cast<int>(last - first),
                                first);
                            (*bad)++;
                        }
                    }
                }
            }
        }
        /* the next line start: `^` of the pattern matches there only */
        const char *scan_from = p;
        if (matched)
            scan_from = after;
        const char *newline = static_cast<const char *>(
            memchr(scan_from, '\n', static_cast<size_t>(end - scan_from)));
        if (!newline)
            break;
        p = newline + 1;
    }
}

int run_std_headers(Context &c)
{
    Selection s{.suffixes = suffixes.data(),
                .suffix_count = suffixes.size(),
                .skips = exempt.data(),
                .skip_count = exempt.size()};
    int bad = 0;
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (!selected(s, f.path))
            continue;
        banned_names_in(c, f, &bad);
        bool wrapper = false;
        for (const char *w : builtin_wrappers)
            if (!strcmp(f.path, w))
                wrapper = true;
        if (!wrapper)
            expression_builtins_in(c, f, &bad);
        includes_of(c, f, &bad, c.list);
    }
    return verdict(bad > 0);
}

Check std_headers = {.name = "std-headers",
                     .about = "no C++ library header outside the allowlist, no "
                              "raw builtin expressions",
                     .run = run_std_headers};
CheckRegistration std_headers_registration(&std_headers);

} // namespace

} // namespace vtest_check
