/*
 * vtest --check cxx-spec-anchors: whether the C++ front end's rules stay anchored to the standard.
 *
 * The front end is written against work/spec/cxx-spec: a function implements a paragraph and
 * cites it ([label]/N), and where it follows clang instead of the standard it says so with
 * [ext:NAME] or [impl.clang].  Two findings:
 *
 *   uncited   a function definition of at least 40 lines in the analysis directories whose body
 *             and leading comment cite no [label] at all
 *   clang     a comment that says what clang does ("clang accepts", "as clang", ...) with no
 *             [ext:...] or [impl...] label in the same comment: an unmarked deviation
 *
 * What is there today is src/scripts/cxx-spec-anchors.baseline, one "check file function" per line.
 * --check fails on a finding not listed and on a listed one that is gone (a fix removes its
 * line); --bless rewrites the list.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr const char *frontend = "src/frontend/cplusplus/";
constexpr int default_minimum_lines = 40;
/* the directories of analysis by the standard's clauses (not the lexer, parser, dumps, ABI or
   lowering, which have their own references) */
constexpr std::array<const char *, 9> clause_directories = {
    "basic",  "class",    "declaration", "exception", "expression",
    "module", "overload", "statement",   "template"};

struct Line {
    const char *p;
    size_t n;
};

struct Finding {
    const char *kind; /* "uncited" or "clang" */
    const char *file; /* relative to the front end */
    char *function;
    int line;
};

bool in_class(char c) /* [\w:<>,\s*&] */
{
    return is_word(c) || is_space(c) || c == ':' || c == '<' || c == '>' ||
           c == ',' || c == '*' || c == '&';
}

bool starts_ident(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

/* ^[A-Za-z_][\w:<>,\s*&]*$ */
bool ident_line(const Line &l)
{
    if (!l.n || !starts_ident(l.p[0]))
        return false;
    bool all = true;
    for (size_t i = 1; i < l.n; i++)
        all = all && in_class(l.p[i]);
    return all;
}

bool blank(const Line &l)
{
    bool all = true;
    for (size_t i = 0; i < l.n; i++)
        all = all && is_space(l.p[i]);
    return all;
}

size_t trimmed_end(const Line &l)
{
    size_t n = l.n;
    while (n && is_space(l.p[n - 1]))
        n--;
    return n;
}

bool ends_with_text(const Line &l, size_t n, const char *suffix)
{
    size_t m = strlen(suffix);
    return n >= m && !memcmp(l.p + n - m, suffix, m);
}

bool line_starts_with(const Line &l, const char *prefix)
{
    size_t m = strlen(prefix);
    return l.n >= m && !memcmp(l.p, prefix, m);
}

bool lstripped_starts_with(const Line &l, const char *prefix)
{
    size_t i = 0;
    while (i < l.n && is_space(l.p[i]))
        i++;
    size_t m = strlen(prefix);
    return l.n - i >= m && !memcmp(l.p + i, prefix, m);
}

/* `~?\w+\s*\(` at q: the name's bounds */
bool name_at(const Line &l, size_t q, size_t *start, size_t *length)
{
    size_t from = q;
    if (q < l.n && l.p[q] == '~')
        q++;
    size_t w = q;
    while (w < l.n && is_word(l.p[w]))
        w++;
    if (w == q)
        return false;
    size_t after = w;
    while (after < l.n && is_space(l.p[after]))
        after++;
    if (after >= l.n || l.p[after] != '(')
        return false;
    *start = from;
    *length = w - from;
    return true;
}

/* DEFINITION: ^[A-Za-z_][\w:<>,\s*&]*?\b((?:\w+::)?)(~?\w+)\s*\( : the name, and whether the
   group before it is `parser::` */
bool definition(const Line &l, size_t *name, size_t *length, bool *parser_scope)
{
    if (!l.n || !starts_ident(l.p[0]))
        return false;
    for (size_t k = 1; k < l.n; k++) {
        if (k > 1 && !in_class(l.p[k - 1]))
            break;
        if (is_word(l.p[k - 1]) == is_word(l.p[k]))
            continue;
        size_t w = k;
        while (w < l.n && is_word(l.p[w]))
            w++;
        if (w > k && w + 1 < l.n && l.p[w] == ':' && l.p[w + 1] == ':' &&
            name_at(l, w + 2, name, length)) {
            *parser_scope = word_is(l.p + k, w - k, "parser");
            return true;
        }
        if (name_at(l, k, name, length)) {
            *parser_scope = false;
            return true;
        }
    }
    return false;
}

bool skipped_keyword(const Line &l)
{
    static constexpr std::array<const char *, 6> words = {
        "if", "for", "while", "switch", "return", "else"};
    bool found = false;
    for (const char *w : words)
        found = found || line_starts_with(l, w);
    return found;
}

struct Function {
    char *name;
    int start, first,
        end; /* line indices; start is the leading comment's first line */
};

bool continues_comment(const Line &l)
{
    if (blank(l))
        return false;
    return lstripped_starts_with(l, "/*") || lstripped_starts_with(l, "*") ||
           lstripped_starts_with(l, "//") ||
           ends_with_text(l, trimmed_end(l), "*/") ||
           line_starts_with(l, "   ");
}

/* each function defined at the start of a line, with its leading comment */
void functions_of(common::vector<Line> &lines, common::vector<Function> *out)
{
    int count = static_cast<int>(lines.size());
    int i = 0;
    while (i < count) {
        const Line &line = lines[i];
        size_t name = 0, length = 0;
        bool parser_scope = false;
        size_t line_end = trimmed_end(line);
        if (!definition(line, &name, &length, &parser_scope) ||
            ends_with_text(line, line_end, ";") || skipped_keyword(line)) {
            i++;
            continue;
        }
        int j = i;
        while (j < count) {
            const Line &l = lines[j];
            bool brace = l.n == 1 && l.p[0] == '{';
            if (brace || ends_with_text(l, l.n, ") {") ||
                ends_with_text(l, trimmed_end(l), ";"))
                break;
            j++;
        }
        if (j >= count ||
            ends_with_text(lines[j], trimmed_end(lines[j]), ";")) {
            i++;
            continue;
        }
        int end = j;
        while (end < count && !(lines[end].n == 1 && lines[end].p[0] == '}'))
            end++;
        int start = i;
        if (start > 0 && ident_line(lines[start - 1]))
            start--;
        while (start > 0 && !blank(lines[start - 1]) &&
               continues_comment(lines[start - 1]))
            start--;
        int next = end + 1;
        if (!parser_scope) {
            Function &f = out->emplace_back();
            f.name = static_cast<char *>(malloc(length + 1));
            memcpy(f.name, line.p + name, length);
            f.name[length] = 0;
            f.start = start;
            f.first = i;
            f.end = end;
        }
        i = next;
    }
}

/* \[(?!impl[.:])[a-z][a-z0-9_.:-]*\] anywhere in the line */
bool has_citation(const Line &l)
{
    for (size_t i = 0; i + 2 < l.n; i++) {
        if (l.p[i] != '[')
            continue;
        const char *p = l.p + i + 1;
        size_t rest = l.n - i - 1;
        if (rest >= 5 && !memcmp(p, "impl", 4) && (p[4] == '.' || p[4] == ':'))
            continue;
        if (!(p[0] >= 'a' && p[0] <= 'z'))
            continue;
        size_t k = 1;
        while (k < rest &&
               ((p[k] >= 'a' && p[k] <= 'z') || (p[k] >= '0' && p[k] <= '9') ||
                p[k] == '_' || p[k] == '.' || p[k] == ':' || p[k] == '-'))
            k++;
        if (k < rest && p[k] == ']')
            return true;
    }
    return false;
}

/* \[(ext[.:]|impl[.:]) */
bool has_marker(const char *c, size_t n)
{
    for (size_t i = 0; i + 4 < n; i++) {
        if (c[i] != '[')
            continue;
        if (!memcmp(c + i + 1, "ext", 3) &&
            (c[i + 4] == '.' || c[i + 4] == ':'))
            return true;
        if (i + 5 < n && !memcmp(c + i + 1, "impl", 4) &&
            (c[i + 5] == '.' || c[i + 5] == ':'))
            return true;
    }
    return false;
}

char lower(char c)
{
    if (c >= 'A' && c <= 'Z')
        return static_cast<char>(c - 'A' + 'a');
    return c;
}

/* the text at p (of n bytes left) is WORD, ignoring case */
bool at_ci(const char *p, size_t n, const char *word)
{
    size_t m = strlen(word);
    if (n < m)
        return false;
    for (size_t i = 0; i < m; i++)
        if (lower(p[i]) != word[i])
            return false;
    return true;
}

/* \b after a word that ends at p[m-1], and a following "::" excluded when COLONS */
bool word_boundary_after(const char *p, size_t n, size_t m, bool colons)
{
    if (m < n && is_word(p[m]))
        return false;
    if (colons && m + 1 < n && p[m] == ':' && p[m + 1] == ':')
        return false;
    return true;
}

/* "as clang", "like clang" (not before ::), "clang['s] does|accepts|..." */
bool says_what_clang_does(const char *c, size_t n)
{
    static constexpr std::array<const char *, 10> verbs = {
        "does",  "accepts", "rejects", "answers", "counts",
        "keeps", "treats",  "reports", "gives",   "has it"};
    for (size_t i = 0; i < n; i++) {
        if (i > 0 && is_word(c[i - 1]))
            continue;
        const char *p = c + i;
        size_t left = n - i;
        if (at_ci(p, left, "as clang") && word_boundary_after(p, left, 8, true))
            return true;
        if (at_ci(p, left, "like clang") &&
            word_boundary_after(p, left, 10, true))
            return true;
        if (!at_ci(p, left, "clang"))
            continue;
        size_t q = 5;
        if (at_ci(p + q, left - q, "'s"))
            q += 2;
        if (q >= left || p[q] != ' ')
            continue;
        q++;
        for (const char *v : verbs)
            if (at_ci(p + q, left - q, v) &&
                word_boundary_after(p + q, left - q, strlen(v), false))
                return true;
    }
    return false;
}

bool analysed_file(const char *path, const char **relative)
{
    size_t n = strlen(frontend);
    if (strncmp(path, frontend, n) || !ends_with(path, ".cpp"))
        return false;
    const char *rel = path + n;
    *relative = rel;
    bool in_parser = !strncmp(rel, "parser/", 7);
    bool in_sema = !strncmp(rel, "sema/", 5);
    if (!in_parser && !in_sema)
        return false;
    const char *below = rel + 5;
    if (in_parser)
        below = rel + 7;
    const char *slash = strchr(below, '/');
    if (!slash)
        return in_sema; /* sema's own files; the parser's machinery is not checked */
    bool found = false;
    for (const char *d : clause_directories)
        found = found || word_is(below, static_cast<size_t>(slash - below), d);
    return found;
}

void split_lines(const SourceFile &f, common::vector<Line> *lines)
{
    const char *p = f.text;
    const char *end = f.text + f.size;
    for (;;) {
        const char *newline = static_cast<const char *>(
            memchr(p, '\n', static_cast<size_t>(end - p)));
        Line &l = lines->emplace_back();
        l.p = p;
        if (!newline) {
            l.n = static_cast<size_t>(end - p);
            break;
        }
        l.n = static_cast<size_t>(newline - p);
        p = newline + 1;
    }
}

std::array<char, 2> no_function = {'-', 0};

bool string_less(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

int run_anchors(Context &c)
{
    common::vector<Finding> found;
    int minimum_lines = default_minimum_lines;
    if (c.lines > 0)
        minimum_lines = c.lines;
    for (int fi = 0; fi < std::ssize(c.tree); fi++) {
        const SourceFile &f = c.tree[fi];
        const char *rel = nullptr;
        if (!analysed_file(f.path, &rel))
            continue;
        common::vector<Line> lines;
        split_lines(f, &lines);
        common::vector<Function> functions;
        functions_of(lines, &functions);
        /* owner of each line (1-based), for the comments' findings */
        char **owner =
            static_cast<char **>(calloc(lines.size() + 3, sizeof(char *)));
        for (int k = 0; k < std::ssize(functions); k++) {
            const Function &fn = functions[k];
            for (int row = fn.start;
                 row <= fn.end && row + 1 < std::ssize(lines) + 3; row++)
                owner[row + 1] = fn.name;
            if (fn.end - fn.first + 1 < minimum_lines)
                continue;
            bool cited = false;
            for (int row = fn.start; row <= fn.end && row < std::ssize(lines);
                 row++)
                cited = cited || has_citation(lines[row]);
            if (cited)
                continue;
            Finding &x = found.emplace_back();
            x.kind = "uncited";
            x.file = rel;
            x.function = fn.name;
            x.line = fn.first + 1;
        }
        const char *end = f.text + f.size;
        LineCounter counter{.text = f.text};
        for (const char *p = f.text; p + 1 < end;) {
            if (p[0] != '/' || p[1] != '*') {
                p++;
                continue;
            }
            const char *q = p + 2;
            while (q + 1 < end && !(q[0] == '*' && q[1] == '/'))
                q++;
            if (q + 1 >= end) {
                p++;
                continue;
            }
            auto length = static_cast<size_t>(q + 2 - p);
            if (says_what_clang_does(p, length) && !has_marker(p, length)) {
                int line = counter.at(static_cast<size_t>(p - f.text));
                Finding &x = found.emplace_back();
                x.kind = "clang";
                x.file = rel;
                x.function = owner[line];
                if (!x.function)
                    x.function = no_function.data();
                x.line = line;
            }
            p = q + 2;
        }
        free(owner);
    }
    common::vector<char *> keys;
    int uncited = 0, clang = 0;
    for (int k = 0; k < std::ssize(found); k++) {
        const Finding &x = found[k];
        keys.push_back(
            vtest_suite::text_format("%s %s %s", x.kind, x.file, x.function));
        if (!strcmp(x.kind, "uncited"))
            uncited++;
        else
            clang++;
    }
    std::sort(keys.begin(), keys.end(), string_less);
    int distinct = 0;
    for (int k = 0; k < std::ssize(keys); k++)
        if (k == 0 || strcmp(keys[k - 1], keys[k]))
            keys[distinct++] = keys[k];
    keys.resize(static_cast<size_t>(distinct));
    if (c.bless) {
        char *path = c.path("src/scripts/cxx-spec-anchors.baseline");
        FILE *out = fopen(path, "w");
        free(path);
        if (!out)
            return 2;
        fprintf(
            out,
            "# vtest --check cxx-spec-anchors --bless: what is there today\n");
        for (int k = 0; k < distinct; k++)
            fprintf(out, "%s\n", keys[k]);
        fclose(out);
        c.print("cxx-spec-anchors: %d findings written", distinct);
        return 0;
    }
    common::vector<char *> listed;
    baseline_read(c, "cxx-spec-anchors", &listed);
    std::sort(listed.begin(), listed.end(), string_less);
    int fresh = 0;
    for (int k = 0; k < std::ssize(found); k++) {
        const Finding &x = found[k];
        char *key =
            vtest_suite::text_format("%s %s %s", x.kind, x.file, x.function);
        bool known = false;
        for (int m = 0; m < std::ssize(listed) && !known; m++)
            known = !strcmp(listed[m], key);
        free(key);
        if (known)
            continue;
        if (!strcmp(x.kind, "uncited"))
            c.print("%s%s:%d: function %s of %d+ lines cites no [label]",
                    frontend, x.file, x.line, x.function, minimum_lines);
        else
            c.print("%s%s:%d: a comment says what clang does without "
                    "[ext:...] or [impl...]",
                    frontend, x.file, x.line);
        fresh++;
    }
    int stale = 0;
    for (int m = 0; m < std::ssize(listed); m++) {
        bool present = false;
        for (int k = 0; k < std::ssize(keys) && !present; k++)
            present = !strcmp(listed[m], keys[k]);
        if (present)
            continue;
        c.print("stale: %s (fixed: remove its line, or --bless)", listed[m]);
        stale++;
    }
    c.print("cxx-spec-anchors: uncited %d, clang %d; %d new, %d stale", uncited,
            clang, fresh, stale);
    return verdict(c.check && (fresh || stale));
}

Check anchors = {.name = "cxx-spec-anchors",
                 .about =
                     "the C++ front end's rules stay anchored to the standard",
                 .run = run_anchors};
CheckRegistration anchors_registration(&anchors);

} // namespace

} // namespace vtest_check
