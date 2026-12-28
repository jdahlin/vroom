/*
 * The #include and import lines of a source file, as text: what vtest --check layering scans.
 */
#ifndef VCC_BIN_VTEST_INCLUDE_LINES_H
#define VCC_BIN_VTEST_INCLUDE_LINES_H

#include <stddef.h>
#include <string.h>
#include <string_view>
#include "source-check.h"

namespace vtest_check
{

/* an `import NAME;` in place of an #include */
inline constexpr char import_mark = 'i';

/* the text after the opening quote or angle bracket of an `#include` that starts a line
   (leading space allowed), to the end of the line; or, `open` being import_mark, from the
   name on of an `import` or `export import` of a module, not of the module's own partition */
struct Include {
    const char *path = nullptr;
    const char *line_end = nullptr;
    char open = 0;
};

inline bool include_of(const char *line, const char *end, Include *out)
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

inline bool import_of(const char *line, const char *end, Include *out)
{
    const char *p = line;
    for (std::string_view word : {"export", "import"}) {
        auto length = static_cast<size_t>(end - p);
        if (!std::string_view(p, length).starts_with(word)) {
            if (word == "import")
                return false;
            continue;
        }
        const char *after = p + word.size();
        p = skip_space(after, end);
        if (p == after)
            return false;
    }
    if (p >= end || !is_word(*p))
        return false;
    *out = {.path = p, .line_end = end, .open = import_mark};
    return true;
}

/* the path as far as one of the closing characters, or -1 when the line has none */
inline ptrdiff_t path_length(const Include &i, const char *closers)
{
    for (const char *p = i.path; p < i.line_end; p++)
        if (strchr(closers, *p))
            return static_cast<ptrdiff_t>(p - i.path);
    return -1;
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
            if (include_of(line, stop, inc) || import_of(line, stop, inc))
                return true;
        }
        return false;
    }
};

} // namespace vtest_check

#endif
