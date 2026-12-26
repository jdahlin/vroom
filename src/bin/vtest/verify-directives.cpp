#include "verify-directives.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

char *cxx20(const char *options)
{
    const char *last = nullptr;
    for (const char *p = strstr(options, "-std="); p;
         p = strstr(p + 5, "-std="))
        last = p;
    if (!last)
        return nullptr;
    size_t n = strcspn(last, " ");
    char *mode = text_format("%.*s", static_cast<int>(n), last);
    for (const char *edition : {"-std=c++20", "-std=c++2a"})
        if (!strcmp(mode, edition))
            return text_dup("-std=c++20");
    for (const char *edition : {"-std=gnu++20", "-std=gnu++2a"})
        if (!strcmp(mode, edition))
            return text_dup("-std=gnu++20");
    return nullptr;
}

char *defines_of(const char *options)
{
    char *out = text_dup("");
    for (const char *p = options; *p;) {
        while (*p == ' ')
            p++;
        const char *end = strchr(p, ' ');
        if (!end)
            end = p + strlen(p);
        auto n = static_cast<size_t>(end - p);
        bool include = (n == 8 && !memcmp(p, "-isystem", 8)) ||
                       (n == 2 && !memcmp(p, "-I", 2));
        if (include && *end) {
            /* the option and its directory */
            const char *word = end + 1;
            end = strchr(word, ' ');
            if (!end)
                end = word + strlen(word);
            n = static_cast<size_t>(end - p);
        }
        /* -DX, -UX, -IDIR, -isystemDIR, or one with its word */
        bool joined =
            n > 2 && p[0] == '-' && (p[1] == 'D' || p[1] == 'U' || p[1] == 'I');
        joined = joined || (n > 8 && !memcmp(p, "-isystem", 8));
        /* -Wno-X, -Werror=X and -pedantic-errors decide which of clang's
           warnings are errors */
        joined = joined || (n == 16 && !memcmp(p, "-pedantic-errors", 16)) ||
                 (n > 5 && !memcmp(p, "-Wno-", 5)) ||
                 (n > 8 && !memcmp(p, "-Werror=", 8)) ||
                 (n == 8 && !memcmp(p, "-fblocks", 8)) ||
                 (n == 15 && !memcmp(p, "-fenable-matrix", 15)) ||
                 (n > 5 && !memcmp(p, "-fms-", 5));
        if (include || joined)
            out = text_format("%s %.*s", out, static_cast<int>(n), p);
        p = end;
    }
    return out;
}

namespace
{

/* the rest of a RUN line at AT, with the RUN lines that a backslash at its end continues it on */
char *run_text(const char *at)
{
    char *text = text_dup("");
    while (true) {
        size_t n = strcspn(at, "\n");
        size_t kept = n;
        while (kept && isspace(static_cast<unsigned char>(at[kept - 1])))
            kept--;
        const bool more = kept && at[kept - 1] == '\\';
        if (more)
            kept--;
        text = text_format("%s%.*s", text, static_cast<int>(kept), at);
        if (!more || !at[n])
            return text;
        const char *line = at + n + 1;
        const char *next = strstr(line, "RUN:");
        if (!next || next > line + strcspn(line, "\n"))
            return text;
        at = next + 4;
    }
}

/* DEFINES without its include directories, which the record and the RUN line spell differently */
char *without_directories(const char *defines)
{
    char *out = text_dup("");
    char *rest = text_dup(defines);
    bool directory = false;
    for (char *word = nullptr; (word = strsep(&rest, " "));) {
        const bool include =
            !strncmp(word, "-I", 2) || !strncmp(word, "-isystem", 8);
        if (*word && !include && !directory)
            out = text_format("%s %s", out, word);
        directory = !strcmp(word, "-I") || !strcmp(word, "-isystem");
    }
    return out;
}

/* the prefixes of a RUN line's -verify and -verify=A,B, added to OUT; false: something else checks its output */
bool prefixes_add(const char *run, common::vector<char *> *out)
{
    bool verified = false;
    char *rest = text_dup(run);
    for (char *word = nullptr; (word = strsep(&rest, " "));) {
        if (!strcmp(word, "-verify")) {
            verified = true;
            out->push_back(text_dup("expected"));
        } else if (!strncmp(word, "-verify=", 8)) {
            verified = true;
            char *list = word + 8;
            for (char *prefix = nullptr; (prefix = strsep(&list, ","));)
                out->push_back(prefix);
        }
    }
    /* (a run without -verify must succeed: it expects no error) */
    return verified || (!strstr(run, "not ") && !strstr(run, "FileCheck"));
}

/* the prefixes of the runs in STANDARD with DEFINES; false: none, or not all are known */
bool prefixes_find(const char *source, const char *standard,
                   const char *defines, common::vector<char *> *out)
{
    char *wanted = without_directories(defines);
    bool found = false;
    bool known = true;
    for (const char *at = source; (at = strstr(at, "RUN:")); at += 4) {
        char *run = run_text(at + 4);
        /* (a RUN line without a -std= is a run in the language the record took it in) */
        char *mode = cxx20(run);
        if (!mode && strstr(run, "-std="))
            continue;
        if (mode && strcmp(mode, standard))
            continue;
        if (!strstr(run, "%s") ||
            strcmp(without_directories(defines_of(run)), wanted))
            continue;
        found = true;
        known = prefixes_add(run, out) && known;
    }
    return found && known;
}

/* the line of the marker NAME ("// #name"), 0 if there is none */
int marker_line(const char *source, const char *name)
{
    char *wanted = text_format("#%s", name);
    size_t n = strlen(wanted);
    for (const char *at = source; (at = strstr(at, wanted)); at += n) {
        if (at == source || at[-1] == '@' ||
            isalnum(static_cast<unsigned char>(at[n])) || at[n] == '_' ||
            at[n] == '-')
            continue;
        int line = 1;
        const char *start = source;
        for (const char *p = source; p < at; p++)
            if (*p == '\n') {
                line++;
                start = p + 1;
            }
        const char *comment = strstr(start, "//");
        const char *block = strstr(start, "/*");
        if ((comment && comment < at) || (block && block < at))
            return line;
    }
    return 0;
}

/* the line that "@..." at *AT names, read past; 0: another file's, or any */
int location_read(const char *source, const char **at, int line)
{
    const char *p = *at + 1;
    size_t n = strcspn(p, " \t{");
    char *text = text_format("%.*s", static_cast<int>(n), p);
    *at = p + n;
    if (*text == '#')
        return marker_line(source, text + 1);
    if (strchr(text, ':') || *text == '*')
        return 0;
    int number = atoi(text);
    if (*text == '+' || *text == '-')
        return line + number;
    return number;
}

/* PREFIX is of warnings alone in SOURCE: a note of its is a warning's, not an error's */
bool of_warnings(const char *source, const char *prefix)
{
    const char *error = text_format("%s-error", prefix);
    for (const char *at = source; (at = strstr(at, error)); at++)
        if (at == source || (!isalnum(static_cast<unsigned char>(at[-1])) &&
                             at[-1] != '-' && at[-1] != '_'))
            return false;
    return true;
}

/* a directive of kind KIND ("-error") at AT, on LINE: the line it names goes to OUT */
void directive_read(const char *source, const char *at, const char *kind,
                    int line, const common::vector<char *> &prefixes,
                    VerifyLines *out)
{
    const char *start = at;
    while (start > source && (isalnum(static_cast<unsigned char>(start[-1])) ||
                              start[-1] == '-' || start[-1] == '_'))
        start--;
    bool known = false;
    for (const char *prefix : prefixes)
        known = known || (strlen(prefix) == static_cast<size_t>(at - start) &&
                          !strncmp(prefix, start, strlen(prefix)) &&
                          !of_warnings(source, prefix));
    if (!known)
        return;
    const char *p = at + strlen(kind);
    if (!strncmp(p, "-re", 3))
        p += 3;
    int named = line;
    if (*p == '@') {
        named = location_read(source, &p, line);
        out->elsewhere = out->elsewhere || !named;
    }
    while (*p == ' ' || *p == '\t')
        p++;
    const bool optional = *p == '0';
    p += strspn(p, "0123456789+-* \t");
    if (strncmp(p, "{{", 2) || !named)
        return;
    if (optional)
        out->any.push_back(named);
    else
        out->some.push_back(named);
}

bool has(const common::vector<int> &lines, int line)
{
    for (int each : lines)
        if (each == line)
            return true;
    return false;
}

} // namespace

LineExpectation VerifyLines::at(int line) const
{
    if (!known || (line == 0 && elsewhere))
        return LineExpectation::Unknown;
    if (has(some, line))
        return LineExpectation::Some;
    if (has(any, line))
        return LineExpectation::Any;
    return LineExpectation::None;
}

void verify_lines_read(const char *source, const char *standard,
                       const char *defines, VerifyLines *out)
{
    common::vector<char *> prefixes;
    if (!prefixes_find(source, standard, defines, &prefixes))
        return;
    out->known = true;
    int line = 1;
    for (const char *at = source; *at; at++) {
        if (*at == '\n')
            line++;
        if (*at != '-')
            continue;
        for (const char *kind : {"-error", "-note"})
            if (!strncmp(at, kind, strlen(kind)))
                directive_read(source, at, kind, line, prefixes, out);
    }
}

} // namespace vtest_suite
