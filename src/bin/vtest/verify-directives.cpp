#include "verify-directives.h"
#include "common/buffer.h"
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
                 (n == 15 && !memcmp(p, "-fno-exceptions", 15)) ||
                 (n == 15 && !memcmp(p, "-fenable-matrix", 15)) ||
                 (n > 5 && !memcmp(p, "-fms-", 5) && !memchr(p, '=', n));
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
    /* (a test of ours without a RUN line is checked too) */
    if (!strstr(source, "RUN:")) {
        out->push_back(text_dup("expected"));
        return true;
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

/* the N bytes at TEXT are one of PREFIXES */
bool names(const common::vector<char *> &prefixes, const char *text, size_t n)
{
    int found = 0;
    for (const char *prefix : prefixes)
        found += strlen(prefix) == n && !memcmp(prefix, text, n);
    return found > 0;
}

constexpr const char *error_kind = "-error";

/* an "-error" directive at AT, on LINE: the line it names goes to OUT */
void directive_read(const char *source, const char *at, int line,
                    const common::vector<char *> &prefixes, VerifyLines *out)
{
    const char *start = at;
    while (start > source && (isalnum(static_cast<unsigned char>(start[-1])) ||
                              start[-1] == '-' || start[-1] == '_'))
        start--;
    if (!names(prefixes, start, static_cast<size_t>(at - start)))
        return;
    const char *p = at + strlen(error_kind);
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
    int found = 0;
    for (int each : lines)
        found += each == line;
    return found > 0;
}

/* the directive's name when the line at AT is one, else "" */
char *directive_name(const char *at)
{
    at += strspn(at, " \t");
    if (*at != '#')
        return text_dup("");
    at++;
    at += strspn(at, " \t");
    return text_format(
        "%.*s", static_cast<int>(strspn(at, "abcdefghijklmnopqrstuvwxyz")), at);
}

bool is_conditional(const char *directive)
{
    return !strncmp(directive, "if", 2) || !strncmp(directive, "el", 2) ||
           !strcmp(directive, "endif");
}

/* the length of the line at AT, with those that a backslash at its end continues it on; LINES: how many */
size_t directive_length(const char *at, int *lines)
{
    size_t n = strcspn(at, "\n");
    *lines = 1;
    while (n && at[n - 1] == '\\' && at[n]) {
        n += 1 + strcspn(at + n + 1, "\n");
        ++*lines;
    }
    return n;
}

/* the line that a directive at AT, on LINE, counts from: of a // comment that a backslash continues, its first */
int comment_line(const char *source, const char *at, int line)
{
    const char *start = at;
    while (start > source && start[-1] != '\n')
        start--;
    int first = line;
    while (start - source > 1 && start[-2] == '\\') {
        const char *previous = start - 1;
        while (previous > source && previous[-1] != '\n')
            previous--;
        first--;
        const char *comment = strstr(previous, "//");
        if (comment && comment < start)
            line = first;
        start = previous;
    }
    return line;
}

/* the name that stands for the lines after the conditional directive on LINE */
char *region_name(int line)
{
    return text_format("vtest_region_%d;", line);
}

/* the words of a RUN line with %S and %p as the test's directory */
char *directory_substituted(const char *run)
{
    char *out = text_dup(run);
    for (char *p = out; *p; p++)
        if (*p == '%' && (p[1] == 'S' || p[1] == 'p')) {
            *p = '.';
            memmove(p + 1, p + 2, strlen(p + 2) + 1);
        }
    return out;
}

void run_add(const char *options, bool x86, common::vector<TestRun> *out)
{
    char *standard = cxx20(options);
    if (!standard)
        return;
    char *defines = defines_of(options);
    for (const TestRun &run : *out)
        if (!strcmp(run.standard, standard) && !strcmp(run.defines, defines))
            return;
    TestRun &run = out->emplace_back();
    run.standard = standard;
    run.defines = defines;
    run.x86 = x86;
}

} // namespace

char *conditional_text(const char *source)
{
    common::Buffer out = {};
    int line = 1;
    for (const char *at = source; *at;) {
        int lines = 1;
        const size_t n = directive_length(at, &lines);
        const char *directive = directive_name(at);
        const bool conditional = is_conditional(directive);
        /* (#pragma push_macro and pop_macro too) */
        bool kept = conditional || !strcmp(directive, "define") ||
                    !strcmp(directive, "undef") ||
                    !strncmp(directive, "include", 7);
        if (!strcmp(directive, "pragma")) {
            const char *macro = strstr(at, "_macro");
            kept = macro && macro < at + n;
        }
        if (kept) {
            common::buffer_append(&out, at, n);
            common::buffer_append(&out, "\n", 1);
        }
        if (conditional) {
            const char *name = region_name(line);
            common::buffer_append(&out, name, strlen(name));
            common::buffer_append(&out, "\n", 1);
        }
        line += lines;
        at += n;
        at += *at == '\n';
    }
    const char *end = region_name(0);
    common::buffer_append(&out, end, strlen(end));
    common::buffer_append(&out, "\n", 1);
    return out.p;
}

void runs_read(const char *source, common::vector<TestRun> *out)
{
    constexpr const char *run_marker = "//% run ";
    for (const char *at = source; (at = strstr(at, "RUN:")); at += 4) {
        char *run = run_text(at + 4);
        if (strstr(run, "%clang_cc1") && strstr(run, "%s"))
            run_add(directory_substituted(run), false, out);
    }
    if (const char *at = strstr(source, run_marker))
        run_add(text_format("%.*s", static_cast<int>(strcspn(at, "\n")), at),
                true, out);
    if (!strstr(source, "RUN:"))
        run_add("-std=c++20", false, out);
}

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
                       const char *defines, const char *preprocessed,
                       VerifyLines *out)
{
    common::vector<char *> prefixes;
    /* (region 0 is the end of the text: preprocessing got there) */
    if (!strstr(preprocessed, region_name(0)) ||
        !prefixes_find(source, standard, defines, &prefixes))
        return;
    out->known = true;
    int line = 1;
    bool active = true;
    int conditional = 0; /* the line of the last conditional directive */
    int until = 0;       /* ... and the last one of its text */
    for (const char *at = source; *at; at++) {
        if (at == source || at[-1] == '\n') {
            line += at != source;
            if (conditional && line > until) {
                active = strstr(preprocessed, region_name(conditional));
                conditional = 0;
            }
            if (is_conditional(directive_name(at))) {
                conditional = line;
                (void)directive_length(at, &until);
                until += line - 1;
            }
        }
        if (active && !strncmp(at, error_kind, strlen(error_kind)))
            directive_read(source, at, comment_line(source, at, line), prefixes,
                           out);
    }
}

} // namespace vtest_suite
