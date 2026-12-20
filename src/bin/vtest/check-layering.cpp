/*
 * vtest --check cxx-layering: the C++ front end's parse and sema halves stay apart.
 *
 * Semantic analysis is in src/frontend/cplusplus/sema/; parser/ and the phases before it
 * (lexer/, preprocessor/, intro/) may not include its headers (frontend/cplusplus/sema.h,
 * frontend/cplusplus/sema/ headers).  A parser file that needs an answer only analysis has asks
 * through a VPRIV function declared in cplusplus-internal.h.  The unit layer (emit/) and the
 * ABI's data (abi/) never include the old C-AST lowering (lower/): they are what remains when
 * it is deleted (doc/PLAN-cxx-emit.md, U5).  The rewritten analysis (sema2/) uses nothing of the
 * old one: it includes none of its headers either (doc/PLAN-sema2.md).
 */
#include <array>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 4> parser_directories = {
    "parser", "intro", "lexer", "preprocessor"};
constexpr std::array<const char *, 2> keep_apart = {"emit", "abi"};
constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};
constexpr const char *frontend = "src/frontend/cplusplus/";

/* the text after the opening quote or angle bracket of an `#include` that starts a line
   (leading space allowed), to the end of the line */
struct Include {
    const char *path = nullptr;
    const char *line_end = nullptr;
    char open = 0;
};

bool include_of(const char *line, const char *end, Include *out)
{
    const char *p = skip_space(line, end);
    if (p >= end || *p != '#')
        return false;
    p = skip_space(p + 1, end);
    if (end - p < 7 || memcmp(p, "include", 7))
        return false;
    p = skip_space(p + 7, end);
    if (p >= end || (*p != '"' && *p != '<'))
        return false;
    out->open = *p;
    out->path = p + 1;
    out->line_end = end;
    return true;
}

/* the path as far as one of the closing characters, or -1 when the line has none */
ptrdiff_t path_length(const Include &i, const char *closers)
{
    for (const char *p = i.path; p < i.line_end; p++)
        if (strchr(closers, *p))
            return static_cast<ptrdiff_t>(p - i.path);
    return -1;
}

bool includes_sema(const Include &i)
{
    ptrdiff_t found = path_length(i, "\"");
    if (i.open != '"' || found < 0)
        return false;
    auto length = static_cast<size_t>(found);
    static constexpr const char *own = "frontend/cplusplus/sema";
    size_t own_length = strlen(own);
    if (length >= own_length && !memcmp(i.path, own, own_length)) {
        const char *rest = i.path + own_length;
        size_t rest_length = length - own_length;
        if (word_is(rest, rest_length, ".h"))
            return true;
        if (rest_length >= 1 && rest[0] == '/')
            return true;
    }
    size_t k = 0;
    while (k < length && (i.path[k] == '.' || i.path[k] == '/'))
        k++;
    return length - k >= 5 && !memcmp(i.path + k, "sema/", 5);
}

/* a path component start where `lower/...` or exactly `lower.h` begins */
bool includes_lowering(const Include &i)
{
    ptrdiff_t found = path_length(i, "\">");
    if (found < 0)
        return false;
    auto length = static_cast<size_t>(found);
    for (size_t k = 0; k < length; k++) {
        if (k != 0 && i.path[k - 1] != '/')
            continue;
        size_t rest = length - k;
        if (rest >= 6 && !memcmp(i.path + k, "lower/", 6))
            return true;
        if (word_is(i.path + k, rest, "lower.h"))
            return true;
    }
    return false;
}

bool in_directory(const char *path, const char *directory)
{
    size_t n = strlen(frontend);
    if (strncmp(path, frontend, n))
        return false;
    size_t m = strlen(directory);
    return !strncmp(path + n, directory, m) && path[n + m] == '/';
}

/* the include lines of one file, in order */
struct IncludeLines {
    const char *p;
    const char *end;
    int number = 0;
    explicit IncludeLines(const SourceFile &f) : p(f.text), end(f.text + f.size)
    {
    }
    bool next(Include *inc)
    {
        while (p < end) {
            number++;
            const char *newline = static_cast<const char *>(
                memchr(p, '\n', static_cast<size_t>(end - p)));
            const char *stop = end;
            if (newline)
                stop = newline;
            const char *line = p;
            p = stop + 1;
            if (!newline)
                p = end;
            if (include_of(line, stop, inc))
                return true;
        }
        return false;
    }
};

bool source_suffix(const char *path)
{
    bool found = false;
    for (const char *s : suffixes)
        found = found || ends_with(path, s);
    return found;
}

int run_layering(Context &c)
{
    int parser_files = 0, sema_includes = 0, apart_files = 0, lowered = 0;
    for (const char *top : keep_apart) {
        bool exists = false;
        for (int i = 0; i < c.tree.n && !exists; i++)
            exists = in_directory(c.tree[i].path, top);
        if (!exists) {
            c.print("cxx-layering: %s%s is not a directory: the check would "
                    "pass on an empty scan",
                    frontend, top);
            return 1;
        }
    }
    for (const char *top : parser_directories) {
        for (int i = 0; i < c.tree.n; i++) {
            const SourceFile &f = c.tree[i];
            if (!source_suffix(f.path) || !in_directory(f.path, top))
                continue;
            parser_files++;
            Include inc;
            IncludeLines lines(f);
            while (lines.next(&inc)) {
                if (!includes_sema(inc))
                    continue;
                c.print("%s:%d: a parser file includes semantic analysis "
                        "(move the code to sema/, or ask through "
                        "cplusplus-internal.h)",
                        f.path, lines.number);
                sema_includes++;
            }
        }
    }
    for (const char *top : keep_apart) {
        for (int i = 0; i < c.tree.n; i++) {
            const SourceFile &f = c.tree[i];
            if (!source_suffix(f.path) || !in_directory(f.path, top))
                continue;
            apart_files++;
            Include inc;
            IncludeLines lines(f);
            while (lines.next(&inc)) {
                if (!includes_lowering(inc))
                    continue;
                c.print("%s:%d: includes the C-AST lowering (lower/), which is "
                        "deleted at U6",
                        f.path, lines.number);
                lowered++;
            }
        }
    }
    int sema2_files = 0, sema2_includes = 0;
    for (int i = 0; i < c.tree.n; i++) {
        const SourceFile &f = c.tree[i];
        if (!source_suffix(f.path) || !in_directory(f.path, "sema2"))
            continue;
        sema2_files++;
        Include inc;
        IncludeLines lines(f);
        while (lines.next(&inc)) {
            if (!includes_sema(inc))
                continue;
            c.print("%s:%d: sema2 includes the old analysis (it uses none of "
                    "it: doc/PLAN-sema2.md)",
                    f.path, lines.number);
            sema2_includes++;
        }
    }
    c.print("cxx-layering: %d parser files, %d include(s) of sema; %d emit/abi "
            "files, %d include(s) of lower/; %d sema2 files, %d include(s) of "
            "sema",
            parser_files, sema_includes, apart_files, lowered, sema2_files,
            sema2_includes);
    if (sema_includes || lowered || sema2_includes)
        return 1;
    return 0;
}

Check layering = {
    .name = "cxx-layering",
    .about =
        "no parser or sema2 file includes sema; emit/ and abi/ do not include "
        "lower/",
    .run = run_layering};
CheckRegistration layering_registration(&layering);

} // namespace

} // namespace vtest_check
