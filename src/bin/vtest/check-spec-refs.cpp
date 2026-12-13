/*
 * vtest check spec-refs: the C++ front end's citations and grammar against work/spec/cxx-spec
 * (PLAN-cxx-spec.md L2, PLAN-cxx-parse.md V1; the Python script before it).
 *
 *   vtest check spec-refs [-v] [--missing CLAUSE] [--rules CLAUSE] [--abi-missing LABEL]
 *                         [--ext-missing NAME] [FILE...]
 *
 *   refs      every [label]/N (and [label]/N.M) in src/frontend/cplusplus names a subclause of
 *             work/spec/cxx-spec and a paragraph N it has
 *   grammar   every production quoted in a comment,
 *                 nonterminal:
 *                     alternative
 *             is the standard's: each alternative quoted is one of the alternatives of that
 *             nonterminal's bnf block (spaces, the subscript opt written _opt, and quotes around
 *             terminals do not count).  Quoting some alternatives is allowed.  A production
 *             quoted after an [ext:NAME] citation in the same comment may also be one the
 *             extension NAME adds.
 *   coverage  per clause, the nonterminals of the standard that some comment quotes
 *   rules     per clause, the rules ("shall", "ill-formed" sentences of a paragraph) a comment
 *             quotes, of all of the clause's
 *   abi       every [abi:anchor] names a section of the Itanium C++ ABI
 *             (work/spec/itanium-abi-index.tsv), and every production of its mangling grammar a
 *             comment quotes after one (`<x> ::= alternative`) is one of that section's
 *   ext       the extensions' grammar (parser/ext/grammar.inc) and every [ext:NAME]
 *   mangler   no mangler file spells a terminal of the encoder's tables or writes a byte itself
 *
 * work/spec is $VCC_SPEC or ROOT/work/spec; the check needs it (a missing one is an error, not a
 * skip: the test is only registered where it exists).  Exit status 1 if a citation or a quoted
 * production is wrong.
 */
#include <algorithm>
#include <array>
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 8> not_subclauses = {
    "ext.gnu",    "ext.clang", "ext.microsoft",  "ext.vcc",
    "impl.clang", "impl.gnu",  "impl.microsoft", "impl.vcc"};
constexpr std::array<const char *, 9> rule_clauses = {
    "basic",  "class", "dcl",  "except", "expr",
    "module", "over",  "stmt", "temp"};

/* ---- strings: Python's str.split() and friends over UTF-8 ---- */

/* the byte length of the white space character at p (Python's str.isspace), 0 if none */
size_t space_at(const char *p)
{
    auto c = static_cast<unsigned char>(p[0]);
    if ((c >= 9 && c <= 13) || (c >= 0x1c && c <= 0x20))
        return 1;
    if (c == 0xC2 && (static_cast<unsigned char>(p[1]) == 0xA0 ||
                      static_cast<unsigned char>(p[1]) == 0x85))
        return 2;
    if (c == 0xE2 && p[1] != 0) {
        auto d = static_cast<unsigned char>(p[1]);
        auto e = static_cast<unsigned char>(p[2]);
        if (d == 0x80 &&
            ((e >= 0x80 && e <= 0x8A) || e == 0xA8 || e == 0xA9 || e == 0xAF))
            return 3;
        if (d == 0x81 && e == 0x9F)
            return 3;
    }
    if (c == 0xE3 && static_cast<unsigned char>(p[1]) == 0x80 &&
        static_cast<unsigned char>(p[2]) == 0x80)
        return 3;
    if (c == 0xE1 && static_cast<unsigned char>(p[1]) == 0x9A &&
        static_cast<unsigned char>(p[2]) == 0x80)
        return 3;
    return 0;
}

char *dup_n(const char *s, size_t n)
{
    char *r = static_cast<char *>(malloc(n + 1));
    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

void split_words(const char *s, Array<char *> *out)
{
    const char *p = s;
    while (*p) {
        size_t w = space_at(p);
        if (w) {
            p += w;
            continue;
        }
        const char *start = p;
        while (*p && !space_at(p))
            p++;
        out->add() = dup_n(start, static_cast<size_t>(p - start));
    }
}

/* ' '.join(s.split()) */
char *norm_ws(const char *s)
{
    size_t n = strlen(s);
    char *r = static_cast<char *>(malloc(n + 1));
    size_t k = 0;
    const char *p = s;
    bool first = true;
    while (*p) {
        size_t w = space_at(p);
        if (w) {
            p += w;
            continue;
        }
        if (!first)
            r[k++] = ' ';
        first = false;
        while (*p && !space_at(p))
            r[k++] = *p++;
    }
    r[k] = 0;
    return r;
}

char *replace_all(const char *s, const char *from, const char *to)
{
    size_t fl = strlen(from), tl = strlen(to);
    size_t cap = strlen(s) * (tl / fl + 1) + 1;
    char *r = static_cast<char *>(malloc(cap + 1));
    size_t k = 0;
    while (*s) {
        if (!strncmp(s, from, fl)) {
            memcpy(r + k, to, tl);
            k += tl;
            s += fl;
        } else {
            r[k++] = *s++;
        }
    }
    r[k] = 0;
    return r;
}

char *strip_chars(const char *s,
                  const char *set) /* a set of ASCII characters */
{
    size_t n = strlen(s);
    size_t a = 0;
    while (a < n && strchr(set, s[a]))
        a++;
    while (n > a && strchr(set, s[n - 1]))
        n--;
    return dup_n(s + a, n - a);
}

size_t code_points(const char *s)
{
    size_t n = 0;
    for (; *s; s++)
        if ((static_cast<unsigned char>(*s) & 0xC0) != 0x80)
            n++;
    return n;
}

bool has(const Array<char *> &list, const char *s)
{
    Array<char *> copy = list;
    for (int i = 0; i < copy.n; i++)
        if (!strcmp(copy[i], s))
            return true;
    return false;
}

void add_unique(Array<char *> *list, char *s)
{
    if (!has(*list, s))
        list->add() = s;
}

bool string_less(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

/* normalize an alternative: terminals' quotes do not count, opt written _opt */
char *normalize(const char *alternative)
{
    char *a = replace_all(alternative, "'\xe2\x82\x92\xe2\x82\x9a\xe2\x82\x9c",
                          "\xe2\x82\x92\xe2\x82\x9a\xe2\x82\x9c'");
    a = replace_all(a, "'_opt", "_opt'");
    a = replace_all(a, "'", " ");
    a = replace_all(a, "\xe2\x82\x92\xe2\x82\x9a\xe2\x82\x9c", "_opt");
    return norm_ws(a);
}

/* ---- files ---- */

bool is_directory(const char *path)
{
    struct stat st = {};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

void walk(const char *dir, const char *suffix, Array<char *> *out)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    Array<char *> names;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.')
            continue;
        names.add() = vtest_suite::text_dup(e->d_name);
    }
    closedir(d);
    std::sort(names.v, names.v + names.n, string_less);
    for (int i = 0; i < names.n; i++) {
        char *path = vtest_suite::text_format("%s/%s", dir, names[i]);
        if (is_directory(path))
            walk(path, suffix, out);
        else if (ends_with(path, suffix))
            out->add() = path;
    }
}

struct Lines {
    Array<char *> v; /* without the newline */
};

Lines split_lines(const char *text, size_t size)
{
    Lines l;
    size_t i = 0;
    while (i < size) {
        size_t e = i;
        while (e < size && text[e] != '\n')
            e++;
        size_t n = e - i;
        if (n && text[i + n - 1] == '\r')
            n--;
        l.v.add() = dup_n(text + i, n);
        i = e + 1;
    }
    return l;
}

/* ---- the standard ---- */

struct Subclause {
    char *label = nullptr;
    char *path = nullptr;
    char *top = nullptr; /* its first directory under cxx-spec */
    char *dir = nullptr; /* its directory's name */
    bool loaded = false;
    Array<int> paragraphs;
};

struct Production {
    char *name = nullptr;
    char *label = nullptr;
    bool one_of = false;
    Array<char *> alternatives;
};

struct OneOfText {
    char *name = nullptr;
    char *text = nullptr;
};

struct Spec {
    char *dir = nullptr; /* cxx-spec */
    Array<Subclause> subclauses;
    Array<Production> grammar;
    Array<OneOfText> one_of_texts;
};

Subclause *find_subclause(Spec &s, const char *label)
{
    for (int i = 0; i < s.subclauses.n; i++)
        if (!strcmp(s.subclauses[i].label, label))
            return &s.subclauses.v[i];
    return nullptr;
}

Production *find_production(Spec &s, const char *name)
{
    for (int i = 0; i < s.grammar.n; i++)
        if (!strcmp(s.grammar[i].name, name))
            return &s.grammar.v[i];
    return nullptr;
}

bool paragraph_exists(Subclause *sc, int para)
{
    if (!sc->loaded) {
        sc->loaded = true;
        size_t length = 0;
        char *text = vtest_suite::file_text(sc->path, &length);
        if (text) {
            for (size_t i = 0; i < length; i++) {
                if (i && text[i - 1] != '\n')
                    continue;
                if (text[i] != '*' || text[i + 1] != '*')
                    continue;
                size_t k = i + 2;
                if (text[k] < '0' || text[k] > '9')
                    continue;
                int v = 0;
                while (text[k] >= '0' && text[k] <= '9')
                    v = v * 10 + (text[k++] - '0');
                if (text[k] == '*' && text[k + 1] == '*')
                    sc->paragraphs.add() = v;
            }
        }
    }
    for (int i = 0; i < sc->paragraphs.n; i++)
        if (sc->paragraphs[i] == para)
            return true;
    return false;
}

/* `Name:` or `Name: one of` alone on a line; LEADING allows indentation */
bool bnf_head(const char *s, bool leading, char **name, bool *one_of)
{
    const char *p = s;
    if (leading) {
        if (!space_at(p))
            return false;
        while (space_at(p))
            p += space_at(p);
    }
    if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')))
        return false;
    const char *e = p + 1;
    while (is_word(*e) || *e == '-')
        e++;
    if (*e != ':')
        return false;
    const char *q = e + 1;
    while (space_at(q))
        q += space_at(q);
    bool one = false;
    if (!strncmp(q, "one of", 6)) {
        one = true;
        q += 6;
        while (space_at(q))
            q += space_at(q);
    }
    if (*q)
        return false;
    *name = dup_n(p, static_cast<size_t>(e - p));
    *one_of = one;
    return true;
}

void commit_production(Spec &spec, const char *name, const char *label,
                       bool one_of, const Array<char *> &alts)
{
    Production *p = find_production(spec, name);
    if (!p) {
        Production &n = spec.grammar.add();
        n.name = vtest_suite::text_dup(name);
        n.label = vtest_suite::text_dup(label);
        n.one_of = one_of;
        p = &spec.grammar.v[spec.grammar.n - 1];
    }
    Array<char *> copy = alts;
    for (int i = 0; i < copy.n; i++)
        add_unique(&p->alternatives, copy[i]);
}

void note_one_of_text(Spec &spec, const char *name, const char *text)
{
    for (int i = 0; i < spec.one_of_texts.n; i++) {
        if (!strcmp(spec.one_of_texts[i].name, name)) {
            spec.one_of_texts[i].text = vtest_suite::text_format(
                "%s%s", spec.one_of_texts[i].text, text);
            return;
        }
    }
    OneOfText &t = spec.one_of_texts.add();
    t.name = vtest_suite::text_dup(name);
    t.text = vtest_suite::text_dup(text);
}

const char *one_of_text(Spec &spec, const char *name)
{
    for (int i = 0; i < spec.one_of_texts.n; i++)
        if (!strcmp(spec.one_of_texts[i].name, name))
            return spec.one_of_texts[i].text;
    return nullptr;
}

void block_productions(Spec &spec, const char *label, char *block)
{
    Lines lines = split_lines(block, strlen(block));
    lines.v.add() = vtest_suite::text_dup("");
    char *name = nullptr;
    bool one_of = false;
    Array<char *> alternatives;
    /* split('\n') of a block that ends in a newline: the empty tail is a line too */
    if (strlen(block) && block[strlen(block) - 1] == '\n')
        lines.v.add() = vtest_suite::text_dup("");
    for (int i = 0; i < lines.v.n; i++) {
        char *line = lines.v[i];
        char *head_name = nullptr;
        bool head_one = false;
        bool head = bnf_head(line, false, &head_name, &head_one);
        if (!head && !name)
            head = bnf_head(line, true, &head_name, &head_one);
        bool blank = true;
        for (const char *p = line; *p; p += space_at(p) ? space_at(p) : 1)
            if (!space_at(p)) {
                blank = false;
                break;
            }
        if (head) {
            if (name)
                commit_production(spec, name, label, one_of, alternatives);
            name = head_name;
            alternatives = Array<char *>{};
            one_of = head_one;
        } else if (line[0] == ' ' && !blank && name) {
            if (one_of) {
                char *n = normalize(line);
                Array<char *> words;
                split_words(n, &words);
                for (int k = 0; k < words.n; k++)
                    alternatives.add() = words[k];
                char *joined = replace_all(n, " ", "");
                note_one_of_text(spec, name, joined);
            } else {
                alternatives.add() = normalize(line);
            }
        } else if (blank && name) {
            commit_production(spec, name, label, one_of, alternatives);
            name = nullptr;
            alternatives = Array<char *>{};
        }
    }
}

void load_spec(Spec &spec)
{
    Array<char *> files;
    walk(spec.dir, ".md", &files);
    size_t dir_length = strlen(spec.dir);
    for (int i = 0; i < files.n; i++) {
        char *path = files[i];
        const char *rel = path + dir_length + 1;
        const char *slash = strchr(rel, '/');
        const char *base = strrchr(path, '/') + 1;
        Subclause &sc = spec.subclauses.add();
        sc.label = dup_n(base, strlen(base) - 3);
        sc.path = path;
        if (slash)
            sc.top = dup_n(rel, static_cast<size_t>(slash - rel));
        else
            sc.top = vtest_suite::text_dup("");
        const char *last = strrchr(path, '/');
        const char *prev = last;
        while (prev > path && prev[-1] != '/')
            prev--;
        sc.dir = dup_n(prev, static_cast<size_t>(last - prev));
    }
    for (int i = 0; i < spec.subclauses.n; i++) {
        Subclause &sc = spec.subclauses.v[i];
        if (!strcmp(sc.top, "gram") || !strcmp(sc.top, "lib"))
            continue;
        size_t length = 0;
        char *text = vtest_suite::file_text(sc.path, &length);
        if (!text)
            continue;
        for (size_t at = 0; at < length;) {
            bool line_start = at == 0 || text[at - 1] == '\n';
            if (line_start && !strncmp(text + at, "```bnf\n", 7)) {
                size_t body = at + 7;
                size_t close = body;
                bool found = false;
                for (; close < length; close++) {
                    if ((close == 0 || text[close - 1] == '\n') &&
                        !strncmp(text + close, "```", 3)) {
                        found = true;
                        break;
                    }
                }
                if (found) {
                    block_productions(spec, sc.label,
                                      dup_n(text + body, close - body));
                    at = close + 3;
                    continue;
                }
            }
            at++;
        }
    }
}

/* ---- comments of a source file ---- */

struct CommentLine {
    int n = 0;
    char *s = nullptr;
};

Array<CommentLine> comment_lines(const Lines &file)
{
    Array<CommentLine> out;
    bool inside = false;
    Lines copy = file;
    for (int i = 0; i < copy.v.n; i++) {
        const char *s = copy.v[i];
        char *work = nullptr;
        if (!inside) {
            const char *open = strstr(s, "/*");
            if (open) {
                inside = true;
                s = open + 2;
            }
        }
        if (!inside)
            continue;
        work = vtest_suite::text_dup(s);
        char *end = strstr(work, "*/");
        bool ended = end != nullptr;
        if (ended)
            *end = 0;
        const char *p = work;
        while (space_at(p))
            p += space_at(p);
        if (*p == '*') {
            p++;
            if (*p == ' ')
                p++;
            work = vtest_suite::text_dup(p);
        }
        CommentLine &c = out.add();
        c.n = i + 1;
        c.s = work;
        if (ended)
            inside = false;
    }
    return out;
}

struct QuotedProduction {
    int line = 0;
    char *name = nullptr;
    Array<char *> alternatives;
};

bool head_four(const char *s, char **name, bool *one_of)
{
    if (strncmp(s, "    ", 4))
        return false;
    const char *p = s + 4;
    if (!(*p >= 'a' && *p <= 'z'))
        return false;
    const char *e = p + 1;
    while ((*e >= 'a' && *e <= 'z') || (*e >= '0' && *e <= '9') || *e == '-')
        e++;
    if (*e != ':')
        return false;
    const char *q = e + 1;
    while (space_at(q))
        q += space_at(q);
    bool one = false;
    if (!strncmp(q, "one of", 6)) {
        one = true;
        q += 6;
        while (space_at(q))
            q += space_at(q);
    }
    if (*q)
        return false;
    *name = dup_n(p, static_cast<size_t>(e - p));
    *one_of = one;
    return true;
}

Array<QuotedProduction> quoted_productions(Array<CommentLine> lines)
{
    Array<QuotedProduction> found;
    int i = 0;
    while (i < lines.n) {
        char *name = nullptr;
        bool one_of = false;
        if (!head_four(lines[i].s, &name, &one_of)) {
            i++;
            continue;
        }
        Array<char *> alternatives;
        int j = i + 1;
        while (j < lines.n && !strncmp(lines[j].s, "        ", 8) &&
               lines[j].s[8] && !space_at(lines[j].s + 8) &&
               lines[j].n == lines[j - 1].n + 1) {
            if (one_of) {
                Array<char *> words;
                split_words(normalize(lines[j].s), &words);
                for (int k = 0; k < words.n; k++)
                    alternatives.add() = words[k];
            } else {
                char *t = norm_ws(lines[j].s);
                /* strip(): the line's own leading and trailing space only */
                const char *a = lines[j].s;
                size_t len = strlen(a);
                size_t b = 0;
                while (b < len && space_at(a + b))
                    b += space_at(a + b);
                size_t e = len;
                while (e > b && (a[e - 1] == ' ' || a[e - 1] == '\t' ||
                                 a[e - 1] == '\r'))
                    e--;
                (void)t;
                alternatives.add() = dup_n(a + b, e - b);
            }
            j++;
        }
        if (alternatives.n) {
            QuotedProduction &q = found.add();
            q.line = lines[i].n;
            q.name = name;
            q.alternatives = alternatives;
        }
        i = std::max(j, i + 1);
    }
    return found;
}

/* ---- citations ---- */

struct Citation {
    size_t start = 0;
    char *label = nullptr;
    int para = 0;
};

bool not_subclause(const char *label)
{
    bool found = false;
    for (const char *n : not_subclauses)
        found = found || !strcmp(label, n);
    return found;
}

/* [label]/N or [label]/N.M at text[i]; the end through *after */
bool citation_at(const char *text, size_t i, Citation *c, size_t *after)
{
    if (text[i] != '[' || !(text[i + 1] >= 'a' && text[i + 1] <= 'z'))
        return false;
    size_t k = i + 1;
    while ((text[k] >= 'a' && text[k] <= 'z') ||
           (text[k] >= '0' && text[k] <= '9') || text[k] == '.')
        k++;
    if (text[k] != ']' || k - i - 1 < 2)
        return false;
    char last = text[k - 1];
    if (!((last >= 'a' && last <= 'z') || (last >= '0' && last <= '9')))
        return false;
    if (text[k + 1] != '/' || text[k + 2] < '0' || text[k + 2] > '9')
        return false;
    size_t d = k + 2;
    int v = 0;
    while (text[d] >= '0' && text[d] <= '9') {
        if (v < 100000000)
            v = v * 10 + (text[d] - '0');
        d++;
    }
    if (text[d] == '.' && text[d + 1] >= '0' && text[d + 1] <= '9') {
        d++;
        while (text[d] >= '0' && text[d] <= '9')
            d++;
    }
    c->start = i;
    c->label = dup_n(text + i + 1, k - i - 1);
    c->para = v;
    *after = d;
    return true;
}

/* [abi:NAME] (kind 0) or [ext:NAME] (kind 1) at or after p */
const char *find_tag(const char *p, int kind, char **name, const char **after)
{
    const char *prefix = "[abi:";
    if (kind == 1)
        prefix = "[ext:";
    for (; *p; p++) {
        if (strncmp(p, prefix, 5))
            continue;
        const char *s = p + 5;
        bool ok = false;
        if (kind == 0)
            ok = (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9');
        else
            ok = *s >= 'a' && *s <= 'z';
        if (!ok)
            continue;
        const char *e = s + 1;
        for (;;) {
            char ch = *e;
            bool rest = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
            if (kind == 0)
                rest = rest || ch == '.' || ch == '_' || ch == '-';
            else
                rest = rest || ch == '_';
            if (!rest)
                break;
            e++;
        }
        if (*e != ']')
            continue;
        *name = dup_n(s, static_cast<size_t>(e - s));
        *after = e + 1;
        return p;
    }
    return nullptr;
}

/* ---- rules ---- */

struct Group {
    char *label = nullptr;
    int para = 0;
    int order = 0;
    Array<char *> sentences;
    Array<unsigned char> hit;
};

char *plain(const char *text)
{
    /* [[x]](u) -> [x] */
    size_t n = strlen(text);
    char *a = static_cast<char *>(malloc(n + 1));
    size_t k = 0;
    for (size_t i = 0; i < n;) {
        if (text[i] == '[' && text[i + 1] == '[') {
            size_t j = i + 2, e = j;
            while (text[e] && text[e] != ']')
                e++;
            if (e > j && text[e] == ']' && text[e + 1] == ']' &&
                text[e + 2] == '(') {
                size_t m = e + 3;
                while (text[m] && text[m] != ')')
                    m++;
                if (text[m] == ')') {
                    a[k++] = '[';
                    memcpy(a + k, text + j, e - j);
                    k += e - j;
                    a[k++] = ']';
                    i = m + 1;
                    continue;
                }
            }
        }
        a[k++] = text[i++];
    }
    a[k] = 0;
    /* [x](u) -> x */
    char *b = static_cast<char *>(malloc(k + 1));
    size_t q = 0;
    for (size_t i = 0; i < k;) {
        if (a[i] == '[') {
            size_t j = i + 1, e = j;
            while (a[e] && a[e] != ']')
                e++;
            if (e > j && a[e] == ']' && a[e + 1] == '(') {
                size_t m = e + 2;
                while (a[m] && a[m] != ')')
                    m++;
                if (a[m] == ')') {
                    memcpy(b + q, a + j, e - j);
                    q += e - j;
                    i = m + 1;
                    continue;
                }
            }
        }
        b[q++] = a[i++];
    }
    b[q] = 0;
    /* the marks out */
    char *c = static_cast<char *>(malloc(q + 1));
    size_t w = 0;
    for (size_t i = 0; i < q;) {
        auto ch = static_cast<unsigned char>(b[i]);
        if (ch == '*' || ch == '`' || ch == '"') {
            i++;
            continue;
        }
        if (ch == 0xE2 && static_cast<unsigned char>(b[i + 1]) == 0x80) {
            auto t = static_cast<unsigned char>(b[i + 2]);
            if (t == 0x9C || t == 0x9D || t == 0x98 || t == 0x99) {
                i += 3;
                continue;
            }
        }
        c[w++] = b[i++];
    }
    c[w] = 0;
    char *d = replace_all(c, "\xe2\x82\x92\xe2\x82\x9a\xe2\x82\x9c", "_opt");
    for (char *p = d; *p; p++)
        if (*p >= 'A' && *p <= 'Z')
            *p = static_cast<char>(*p + 32);
    return norm_ws(d);
}

bool has_rule_words(const char *s)
{
    if (strstr(s, "ill-formed"))
        return true;
    for (const char *p = strstr(s, "shall"); p; p = strstr(p + 1, "shall")) {
        bool before = p == s || !is_word(p[-1]);
        bool after = !is_word(p[5]);
        if (before && after)
            return true;
    }
    return false;
}

bool group_less(const Group &a, const Group &b)
{
    int c = strcmp(a.label, b.label);
    if (c)
        return c < 0;
    if (a.para != b.para)
        return a.para < b.para;
    return a.order < b.order;
}

void add_sentence(Array<Group> *groups, const char *label, int para, char *text)
{
    for (int i = groups->n - 1; i >= 0 && !strcmp(groups->v[i].label, label);
         i--) {
        if (groups->v[i].para == para) {
            groups->v[i].sentences.add() = text;
            groups->v[i].hit.add() = 0;
            return;
        }
    }
    Group &g = groups->add();
    g.label = vtest_suite::text_dup(label);
    g.para = para;
    g.order = groups->n;
    g.sentences.add() = text;
    g.hit.add() = 0;
}

void spec_rules(Spec &spec, Array<Group> *groups)
{
    for (int i = 0; i < spec.subclauses.n; i++) {
        Subclause &sc = spec.subclauses.v[i];
        bool wanted = false;
        for (const char *c : rule_clauses)
            wanted = wanted || !strcmp(sc.top, c);
        if (!wanted)
            continue;
        size_t length = 0;
        char *raw = vtest_suite::file_text(sc.path, &length);
        if (!raw)
            continue;
        /* fenced blocks out */
        char *t1 = static_cast<char *>(malloc(length + 2));
        size_t k = 0;
        for (size_t at = 0; at < length;) {
            if ((at == 0 || raw[at - 1] == '\n') &&
                !strncmp(raw + at, "```", 3)) {
                size_t close = at + 3;
                bool found = false;
                for (; close < length; close++) {
                    if (raw[close - 1] == '\n' &&
                        !strncmp(raw + close, "```", 3)) {
                        found = true;
                        break;
                    }
                }
                if (found) {
                    t1[k++] = ' ';
                    at = close + 3;
                    continue;
                }
            }
            t1[k++] = raw[at++];
        }
        t1[k] = 0;
        /* notes and examples out */
        char *t2 = static_cast<char *>(malloc(k + 2));
        size_t w = 0;
        for (size_t at = 0; at < k;) {
            if (t1[at] == '[' && t1[at + 1] == '*') {
                size_t m = 0;
                if (!strncmp(t1 + at + 2, "Note", 4))
                    m = at + 6;
                else if (!strncmp(t1 + at + 2, "Example", 7))
                    m = at + 9;
                if (m) {
                    while (t1[m] && t1[m] != '*')
                        m++;
                    if (t1[m] == '*' && t1[m + 1] == ':') {
                        size_t e = m + 2;
                        size_t endpos = 0;
                        bool done = false;
                        for (; e < k && !done; e++) {
                            if (!strncmp(t1 + e, "\xe2\x80\x94 *end ", 9)) {
                                if (!strncmp(t1 + e + 9, "note*]", 6)) {
                                    endpos = e + 15;
                                    done = true;
                                } else if (!strncmp(t1 + e + 9, "example*]",
                                                    9)) {
                                    endpos = e + 18;
                                    done = true;
                                }
                            }
                        }
                        if (done) {
                            t2[w++] = ' ';
                            at = endpos;
                            continue;
                        }
                    }
                }
            }
            t2[w++] = t1[at++];
        }
        t2[w] = 0;
        /* paragraphs: line-start **N** */
        Array<size_t> marks;
        for (size_t at = 0; at < w; at++) {
            if ((at == 0 || t2[at - 1] == '\n') && t2[at] == '*' &&
                t2[at + 1] == '*') {
                size_t d = at + 2;
                if (t2[d] >= '0' && t2[d] <= '9') {
                    while (t2[d] >= '0' && t2[d] <= '9')
                        d++;
                    if (t2[d] == '*' && t2[d + 1] == '*')
                        marks.add() = at;
                }
            }
        }
        for (int m = 0; m < marks.n; m++) {
            size_t at = marks[m];
            size_t d = at + 2;
            int para = 0;
            while (t2[d] >= '0' && t2[d] <= '9')
                para = para * 10 + (t2[d++] - '0');
            size_t body_start = d + 2;
            size_t body_end = w;
            if (m + 1 < marks.n)
                body_end = marks[m + 1];
            char *body = dup_n(t2 + body_start, body_end - body_start);
            /* up to the first line that starts with # */
            for (size_t b = 0; body[b]; b++) {
                if ((b == 0 || body[b - 1] == '\n') && body[b] == '#') {
                    body[b] = 0;
                    break;
                }
            }
            char *flat = norm_ws(body);
            size_t fl = strlen(flat);
            size_t from = 0;
            for (size_t b = 0; b <= fl; b++) {
                bool cut = b == fl;
                if (!cut && flat[b] == ' ' && b > 0 &&
                    (flat[b - 1] == '.' || flat[b - 1] == ':')) {
                    char nx = flat[b + 1];
                    cut = (nx >= 'A' && nx <= 'Z') || nx == '[' || nx == '*' ||
                          nx == '`';
                }
                if (!cut)
                    continue;
                char *sentence = dup_n(flat + from, b - from);
                from = b + 1;
                if (has_rule_words(sentence))
                    add_sentence(groups, sc.label, para, plain(sentence));
            }
        }
    }
}

Group *find_group(Array<Group> &groups, const char *label, int para)
{
    int lo = 0, hi = groups.n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        Group &g = groups.v[mid];
        int c = strcmp(g.label, label);
        if (!c) {
            if (g.para < para)
                c = -1;
            else if (g.para > para)
                c = 1;
        }
        if (c < 0)
            lo = mid + 1;
        else if (c > 0)
            hi = mid;
        else
            return &groups.v[mid];
    }
    return nullptr;
}

struct Mark {
    size_t start = 0;
    char *label = nullptr;
    int para = 0;
};

bool mark_nearer(const Mark &a, const Mark &b, size_t q)
{
    size_t da = a.start > q ? a.start - q : q - a.start;
    size_t db = b.start > q ? b.start - q : q - b.start;
    return da < db;
}

void quoted_rules(const Array<CommentLine> &comments, Array<Group> &groups)
{
    Array<CommentLine> lines = comments;
    Array<char *> blocks;
    Array<char *> block;
    int start = 0;
    for (int i = 0; i <= lines.n; i++) {
        if (i < lines.n && block.n && lines[i].n == start + block.n) {
            block.add() = lines[i].s;
            continue;
        }
        if (block.n) {
            size_t total = 1;
            for (int k = 0; k < block.n; k++)
                total += strlen(block[k]) + 1;
            char *joined = static_cast<char *>(malloc(total));
            size_t at = 0;
            for (int k = 0; k < block.n; k++) {
                if (k)
                    joined[at++] = ' ';
                size_t l = strlen(block[k]);
                memcpy(joined + at, block[k], l);
                at += l;
            }
            joined[at] = 0;
            blocks.add() = norm_ws(joined);
        }
        if (i == lines.n)
            break;
        block = Array<char *>{};
        block.add() = lines[i].s;
        start = lines[i].n;
    }
    char *last_label = nullptr;
    for (int bi = 0; bi < blocks.n; bi++) {
        const char *text = blocks[bi];
        size_t n = strlen(text);
        Array<Mark> marks;
        for (size_t i = 0; i < n;) {
            Citation c;
            size_t after = 0;
            if (citation_at(text, i, &c, &after)) {
                if (!not_subclause(c.label)) {
                    last_label = c.label;
                    Mark &m = marks.add();
                    m.start = c.start;
                    m.label = c.label;
                    m.para = c.para;
                }
                i = after;
            } else {
                i++;
            }
        }
        for (size_t i = 0; i < n; i++) {
            if (text[i] != '/')
                continue;
            if (i > 0 && (is_word(text[i - 1]) || text[i - 1] == ']' ||
                          text[i - 1] == '/'))
                continue;
            if (text[i + 1] < '0' || text[i + 1] > '9')
                continue;
            size_t d = i + 1;
            int v = 0;
            while (text[d] >= '0' && text[d] <= '9') {
                if (v < 100000000)
                    v = v * 10 + (text[d] - '0');
                d++;
            }
            size_t e = d;
            if (text[e] == '.' && text[e + 1] >= '0' && text[e + 1] <= '9') {
                e++;
                while (text[e] >= '0' && text[e] <= '9')
                    e++;
            }
            if (is_word(text[e]))
                e = d; /* \b failed with the fraction: without it */
            if (is_word(text[e]))
                continue;
            if (!last_label)
                continue;
            bool covered = false;
            Array<Mark> copy = marks;
            for (int k = 0; k < copy.n; k++)
                covered =
                    covered || (i >= copy[k].start &&
                                i < copy[k].start + strlen(copy[k].label) + 4);
            if (!covered) {
                Mark &m = marks.add();
                m.start = i;
                m.label = last_label;
                m.para = v;
            }
        }
        if (!marks.n)
            continue;
        for (size_t i = 0; i < n; i++) {
            if (text[i] != '"')
                continue;
            size_t e = i + 1;
            while (text[e] && text[e] != '"')
                e++;
            if (text[e] != '"')
                continue;
            char *inner = dup_n(text + i + 1, e - i - 1);
            if (code_points(inner) < 8)
                continue;
            size_t qstart = i;
            i = e;
            char *quote = plain(inner);
            /* strip(' .,;:…') */
            size_t ql = strlen(quote);
            size_t a = 0;
            while (a < ql) {
                if (strchr(" .,;:", quote[a]))
                    a++;
                else if (!strncmp(quote + a, "\xe2\x80\xa6", 3))
                    a += 3;
                else
                    break;
            }
            size_t z = ql;
            while (z > a) {
                if (strchr(" .,;:", quote[z - 1]))
                    z--;
                else if (z >= a + 3 &&
                         !strncmp(quote + z - 3, "\xe2\x80\xa6", 3))
                    z -= 3;
                else
                    break;
            }
            quote = dup_n(quote + a, z - a);
            if (code_points(quote) < 8)
                continue;
            /* the citations nearest the quote first (a stable selection) */
            Array<int> order;
            for (int k = 0; k < marks.n; k++)
                order.add() = k;
            for (int x = 1; x < order.n; x++) {
                int moving = order[x];
                int y = x;
                while (y > 0 && mark_nearer(marks[moving], marks[order[y - 1]],
                                            qstart)) {
                    order[y] = order[y - 1];
                    y--;
                }
                order[y] = moving;
            }
            for (int x = 0; x < order.n; x++) {
                Mark &m = marks.v[order[x]];
                Group *g = find_group(groups, m.label, m.para);
                if (!g)
                    continue;
                bool any = false;
                for (int s = 0; s < g->sentences.n; s++) {
                    char *sentence = g->sentences[s];
                    char *trimmed = strip_chars(sentence, " .");
                    if (strstr(sentence, quote) || strstr(quote, trimmed)) {
                        g->hit.v[s] = 1;
                        any = true;
                    }
                }
                if (any)
                    break;
            }
        }
    }
}

/* ---- the Itanium ABI's tables ---- */

struct AbiAlt {
    char *nonterminal = nullptr;
    char *alternative = nullptr;
};

struct AbiSection {
    char *label = nullptr;
    Array<AbiAlt> alts;
};

struct AbiKey {
    int section = 0;
    char *nonterminal = nullptr;
    char *alternative = nullptr;
};

char *abi_alternative(const char *text)
{
    char *copy = vtest_suite::text_dup(text);
    char *hash = strchr(copy, '#');
    if (hash)
        *hash = 0;
    return norm_ws(copy);
}

/* ---- the extensions ---- */

struct ExtRow {
    int line = 0;
    char *extension = nullptr;
    char *nonterminal = nullptr;
    char *alternative = nullptr; /* null for TERMINALS */
};

struct ExtName {
    char *name = nullptr;
    char *vendor = nullptr;
};

struct ExtPair {
    char *nonterminal = nullptr;
    char *alternative = nullptr;
};

struct ExtSet {
    char *name = nullptr;
    Array<ExtPair> pairs;
};

struct ExtKey {
    char *extension = nullptr;
    char *nonterminal = nullptr;
    char *alternative = nullptr;
};

bool word_char_at(const char *p)
{
    return is_word(*p);
}

void extension_index(const char *text, Array<ExtName> *out)
{
    for (const char *p = text; *p; p++) {
        if (p != text && p[-1] != '\n')
            continue;
        if (strncmp(p, "EXTENSION(", 10))
            continue;
        const char *q = p + 10;
        if (!word_char_at(q))
            continue;
        while (word_char_at(q))
            q++;
        if (*q != ',')
            continue;
        q++;
        while (space_at(q))
            q += space_at(q);
        if (*q != '"')
            continue;
        const char *name = ++q;
        while (word_char_at(q))
            q++;
        if (q == name || *q != '"')
            continue;
        char *n = dup_n(name, static_cast<size_t>(q - name));
        q++;
        if (*q != ',')
            continue;
        q++;
        while (space_at(q))
            q += space_at(q);
        const char *vendor = q;
        while (word_char_at(q))
            q++;
        if (q == vendor || *q != ',')
            continue;
        bool found = false;
        for (int i = 0; i < out->n; i++)
            if (!strcmp(out->v[i].name, n)) {
                out->v[i].vendor =
                    dup_n(vendor, static_cast<size_t>(q - vendor));
                found = true;
            }
        if (!found) {
            ExtName &e = out->add();
            e.name = n;
            e.vendor = dup_n(vendor, static_cast<size_t>(q - vendor));
        }
    }
}

void extension_grammar(const char *text, Array<ExtRow> *rows)
{
    LineCounter lc;
    lc.text = text;
    const char *p = text;
    while (*p) {
        if (p != text && p[-1] != '\n') {
            p++;
            continue;
        }
        bool production = !strncmp(p, "PRODUCTION(", 11);
        bool terminals = !strncmp(p, "TERMINALS(", 10);
        if (!production && !terminals) {
            p++;
            continue;
        }
        const char *q = p + 10;
        if (production)
            q++;
        while (space_at(q))
            q += space_at(q);
        const char *ext = q;
        while (word_char_at(q))
            q++;
        if (q == ext || *q != ',') {
            p++;
            continue;
        }
        char *extension = dup_n(ext, static_cast<size_t>(q - ext));
        q++;
        while (space_at(q))
            q += space_at(q);
        if (*q != '"') {
            p++;
            continue;
        }
        const char *nt = ++q;
        while (*q && *q != '"')
            q++;
        if (q == nt || *q != '"') {
            p++;
            continue;
        }
        char *nonterminal = dup_n(nt, static_cast<size_t>(q - nt));
        q++;
        if (*q != ',') {
            p++;
            continue;
        }
        q++;
        while (space_at(q))
            q += space_at(q);
        char *value = vtest_suite::text_dup("");
        int literals = 0;
        bool ok = true;
        while (*q == '"') {
            const char *s = ++q;
            while (*q && *q != '"') {
                if (*q == '\\' && q[1])
                    q++;
                q++;
            }
            if (*q != '"') {
                ok = false;
                break;
            }
            char *piece = dup_n(s, static_cast<size_t>(q - s));
            value = vtest_suite::text_format("%s%s", value, piece);
            literals++;
            q++;
            while (space_at(q))
                q += space_at(q);
        }
        if (!ok || !literals || *q != ')') {
            p++;
            continue;
        }
        ExtRow &r = rows->add();
        r.line = lc.at(static_cast<size_t>(p - text));
        r.extension = extension;
        r.nonterminal = nonterminal;
        if (production)
            r.alternative = replace_all(value, "\\\"", "\"");
        p = q + 1;
    }
}

bool nonterminal_shape(const char *s)
{
    /* ^[a-z][a-z0-9]*(-[a-z0-9]+)+$ */
    if (!(*s >= 'a' && *s <= 'z'))
        return false;
    s++;
    while ((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))
        s++;
    int groups = 0;
    while (*s == '-') {
        s++;
        const char *start = s;
        while ((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9'))
            s++;
        if (s == start)
            return false;
        groups++;
    }
    return *s == 0 && groups > 0;
}

bool ext_pair_has(const ExtSet &set, const char *nt, const char *alt)
{
    ExtSet copy = set;
    for (int i = 0; i < copy.pairs.n; i++)
        if (!strcmp(copy.pairs[i].nonterminal, nt) &&
            !strcmp(copy.pairs[i].alternative, alt))
            return true;
    return false;
}

ExtSet *ext_set(Array<ExtSet> *sets, const char *name, bool create)
{
    for (int i = 0; i < sets->n; i++)
        if (!strcmp(sets->v[i].name, name))
            return &sets->v[i];
    if (!create)
        return nullptr;
    ExtSet &s = sets->add();
    s.name = vtest_suite::text_dup(name);
    return &sets->v[sets->n - 1];
}

/* ---- the mangler's letters ---- */

void mangling_letters(Context &c, Array<char *> *errors)
{
    Array<char *> codes;
    static constexpr std::array<const char *, 3> tables = {
        "productions.inc", "operators.inc", "builtin-types.inc"};
    for (const char *name : tables) {
        char *path = vtest_suite::text_format(
            "%s/src/include/frontend/itanium/%s", c.root, name);
        size_t length = 0;
        char *text = vtest_suite::file_text(path, &length);
        if (!text)
            continue;
        for (size_t at = 0; at < length; at++) {
            if (at && text[at - 1] != '\n')
                continue;
            const char *p = text + at;
            if (strncmp(p, "ITANIUM_", 8))
                continue;
            p += 8;
            if (!strncmp(p, "TERMINAL(", 9) || !strncmp(p, "OPERATOR(", 9))
                p += 9;
            else if (!strncmp(p, "BUILTIN_TYPE(", 13))
                p += 13;
            else
                continue;
            if (!is_word(*p))
                continue;
            while (is_word(*p))
                p++;
            if (strncmp(p, ", \"", 3))
                continue;
            p += 3;
            const char *e = p;
            while (*e && *e != '"')
                e++;
            if (*e == '"')
                add_unique(&codes, dup_n(p, static_cast<size_t>(e - p)));
        }
    }
    Array<char *> files;
    for (int i = 0; i < c.tree.n; i++) {
        const char *path = c.tree[i].path;
        static constexpr const char *dir =
            "src/frontend/cplusplus/abi/itanium/mangling/";
        bool wanted = false;
        if (starts_with(path, dir) && ends_with(path, ".cpp"))
            wanted = !strchr(path + strlen(dir), '/');
        if (!strcmp(path, "src/frontend/cplusplus/abi/itanium/mangling/"
                          "mangling-internal.h") ||
            !strcmp(path, "src/frontend/c/mangle.cpp"))
            wanted = true;
        if (wanted)
            files.add() = c.tree[i].path;
    }
    std::sort(files.v, files.v + files.n, string_less);
    for (int fi = 0; fi < files.n; fi++) {
        const char *rel = files[fi];
        const char *base = strrchr(rel, '/') + 1;
        if (!strcmp(base, "encoder.cpp"))
            continue;
        const SourceFile *sf = nullptr;
        for (int i = 0; i < c.tree.n; i++)
            if (!strcmp(c.tree[i].path, rel))
                sf = &c.tree.v[i];
        if (!sf)
            continue;
        /* comments out, newlines kept */
        char *code = dup_n(sf->text, sf->size);
        for (size_t i = 0; i < sf->size;) {
            if (code[i] == '/' && code[i + 1] == '*') {
                size_t e = i + 2;
                while (e + 1 < sf->size &&
                       !(code[e] == '*' && code[e + 1] == '/'))
                    e++;
                if (e + 1 < sf->size) {
                    for (size_t k = i; k < e + 2; k++)
                        if (code[k] != '\n')
                            code[k] = ' ';
                    i = e + 2;
                    continue;
                }
            }
            if (code[i] == '/' && code[i + 1] == '/') {
                size_t e = i;
                while (e < sf->size && code[e] != '\n')
                    e++;
                for (size_t k = i; k < e; k++)
                    code[k] = ' ';
                i = e;
                continue;
            }
            i++;
        }
        Lines lines = split_lines(code, sf->size);
        for (int n = 0; n < lines.v.n; n++) {
            const char *line = lines.v[n];
            for (const char *p = line; *p;) {
                if (*p != '"') {
                    p++;
                    continue;
                }
                const char *s = p + 1;
                const char *e = s;
                bool closed = false;
                while (*e) {
                    if (*e == '\\') {
                        if (!e[1])
                            break;
                        e += 2;
                        continue;
                    }
                    if (*e == '"') {
                        closed = true;
                        break;
                    }
                    e++;
                }
                if (!closed) {
                    p++;
                    continue;
                }
                char *content = dup_n(s, static_cast<size_t>(e - s));
                if (has(codes, content))
                    errors->add() = vtest_suite::text_format(
                        "%s:%d: \"%s\" is a terminal of the mangler's tables: "
                        "name it, the encoder writes it",
                        rel, n + 1, content);
                p = e + 1;
            }
            bool writes = false;
            for (const char *p = line; *p && !writes; p++) {
                bool boundary = p == line || !is_word(p[-1]);
                if (!boundary)
                    continue;
                if (!strncmp(p, "vbuffer_", 8)) {
                    const char *q = p + 8;
                    if (!is_word(*q))
                        continue;
                    while (is_word(*q))
                        q++;
                    if (*q != '(')
                        continue;
                    q++;
                    while (space_at(q))
                        q += space_at(q);
                    if (!strncmp(q, "out", 3) && !is_word(q[3]))
                        writes = true;
                } else if (!strncmp(p, "out->", 5)) {
                    writes = true;
                }
            }
            if (writes)
                errors->add() =
                    vtest_suite::text_format("%s:%d: the builder writes no "
                                             "byte itself (itanium_encoder)",
                                             rel, n + 1);
        }
    }
}

struct Clause {
    char *name = nullptr;
    Array<char *> names;
};

int run_refs(Context &c)
{
    const char *missing = nullptr, *rules_clause = nullptr,
               *abi_missing = nullptr, *ext_missing = nullptr;
    Array<char *> named;
    for (int i = 0; i < c.files.n; i++) {
        const char *a = c.files[i];
        const char **target = nullptr;
        if (!strcmp(a, "--missing"))
            target = &missing;
        else if (!strcmp(a, "--rules"))
            target = &rules_clause;
        else if (!strcmp(a, "--abi-missing"))
            target = &abi_missing;
        else if (!strcmp(a, "--ext-missing"))
            target = &ext_missing;
        if (target && i + 1 < c.files.n)
            *target = c.files[++i];
        else
            named.add() = c.files[i];
    }
    const char *spec_root = getenv("VCC_SPEC");
    char *spec_dir = nullptr;
    if (spec_root && *spec_root)
        spec_dir = vtest_suite::text_dup(spec_root);
    else
        spec_dir = vtest_suite::text_format("%s/work/spec", c.root);
    Spec spec;
    spec.dir = vtest_suite::text_format("%s/cxx-spec", spec_dir);
    char *readme = vtest_suite::text_format("%s/README.md", spec.dir);
    if (access(readme, 0) != 0) {
        c.print("cxx-spec-refs: no %s; bench/fetch-testsuites.sh spec makes it",
                spec.dir);
        return 1;
    }
    load_spec(spec);
    Array<Group> groups;
    spec_rules(spec, &groups);
    std::sort(groups.v, groups.v + groups.n, group_less);

    /* the ABI */
    Array<char *> abi_sections;
    char *abi_index =
        vtest_suite::text_format("%s/itanium-abi-index.tsv", spec_dir);
    size_t length = 0;
    char *text = vtest_suite::file_text(abi_index, &length);
    if (text) {
        Lines l = split_lines(text, length);
        for (int i = 0; i < l.v.n; i++) {
            char *line = l.v[i];
            if (!*line || line[0] == '#')
                continue;
            bool blank = true;
            for (const char *p = line; *p; p++)
                blank = blank && space_at(p) != 0;
            if (blank)
                continue;
            char *tab = strchr(line, '\t');
            if (tab)
                *tab = 0;
            abi_sections.add() = line;
        }
    }
    Array<AbiSection> abi;
    char *abi_grammar =
        vtest_suite::text_format("%s/itanium-abi-grammar.tsv", spec_dir);
    text = vtest_suite::file_text(abi_grammar, &length);
    if (text) {
        Lines l = split_lines(text, length);
        for (int i = 0; i < l.v.n; i++) {
            char *line = l.v[i];
            if (!*line || line[0] == '#')
                continue;
            char *t1 = strchr(line, '\t');
            if (!t1)
                continue;
            char *t2 = strchr(t1 + 1, '\t');
            if (!t2)
                continue;
            *t1 = 0;
            *t2 = 0;
            AbiSection *s = nullptr;
            for (int k = 0; k < abi.n; k++)
                if (!strcmp(abi[k].label, line))
                    s = &abi.v[k];
            if (!s) {
                AbiSection &n = abi.add();
                n.label = line;
                s = &abi.v[abi.n - 1];
            }
            AbiAlt &a = s->alts.add();
            a.nonterminal = t1 + 1;
            a.alternative = t2 + 1;
        }
    }
    Array<AbiKey> abi_quoted;

    /* the extensions */
    Array<ExtName> extensions;
    char *ext_index_path =
        c.path("src/frontend/cplusplus/parser/ext/extensions.inc");
    text = vtest_suite::file_text(ext_index_path, &length);
    if (text)
        extension_index(text, &extensions);
    Array<ExtRow> rows;
    text = vtest_suite::file_text(
        c.path("src/frontend/cplusplus/parser/ext/grammar.inc"), &length);
    if (text)
        extension_grammar(text, &rows);
    Array<ExtSet> ext_productions;
    const char *ext_rel = "src/frontend/cplusplus/parser/ext/grammar.inc";
    int errors = 0;
    {
        Array<char *> defined, used;
        for (int i = 0; i < rows.n; i++)
            add_unique(&defined, rows[i].nonterminal);
        for (int i = 0; i < rows.n; i++) {
            ExtRow r = rows[i];
            char *where = vtest_suite::text_format("%s:%d", ext_rel, r.line);
            const char *vendor = nullptr;
            for (int k = 0; k < extensions.n; k++)
                if (!strcmp(extensions[k].name, r.extension))
                    vendor = extensions[k].vendor;
            if (!vendor) {
                c.print("%s: %s is no extension of ext/extensions.inc", where,
                        r.extension);
                errors++;
                continue;
            }
            char *lower = vtest_suite::text_dup(vendor);
            for (char *p = lower; *p; p++)
                if (*p >= 'A' && *p <= 'Z')
                    *p = static_cast<char>(*p + 32);
            char *prefix = vtest_suite::text_format("%s-", lower);
            Production *std_production = find_production(spec, r.nonterminal);
            if (!std_production && !starts_with(r.nonterminal, prefix)) {
                c.print("%s: %s is neither the standard's nor begins with %s",
                        where, r.nonterminal, prefix);
                errors++;
            }
            if (!r.alternative)
                continue;
            char *a = normalize(r.alternative);
            ExtSet *set = ext_set(&ext_productions, r.extension, true);
            if (!ext_pair_has(*set, r.nonterminal, a)) {
                ExtPair &pair = set->pairs.add();
                pair.nonterminal = r.nonterminal;
                pair.alternative = a;
            }
            if (std_production && has(std_production->alternatives, a)) {
                c.print("%s: %s: \"%s\" is the standard's already", where,
                        r.nonterminal, r.alternative);
                errors++;
            }
            Array<char *> symbols;
            split_words(a, &symbols);
            for (int k = 0; k < symbols.n; k++) {
                char *symbol = symbols[k];
                size_t sl = strlen(symbol);
                if (sl >= 4 && !strcmp(symbol + sl - 4, "_opt"))
                    symbol[sl - 4] = 0;
                bool is_defined = has(defined, symbol);
                bool in_grammar = find_production(spec, symbol) != nullptr;
                if (is_defined && !in_grammar) {
                    if (strcmp(symbol, r.nonterminal))
                        add_unique(&used, symbol);
                } else if (!in_grammar && nonterminal_shape(symbol)) {
                    c.print("%s: %s is no nonterminal of the standard or of "
                            "ext/grammar.inc",
                            where, symbol);
                    errors++;
                }
            }
        }
        Array<char *> unused;
        for (int i = 0; i < defined.n; i++)
            if (!find_production(spec, defined[i]) && !has(used, defined[i]))
                unused.add() = defined[i];
        std::sort(unused.v, unused.v + unused.n, string_less);
        for (int i = 0; i < unused.n; i++) {
            c.print("%s: %s is defined but no other production uses it",
                    ext_rel, unused[i]);
            errors++;
        }
    }
    Array<ExtKey> ext_quoted;

    /* the files */
    Array<char *> files;
    if (named.n) {
        files = named;
    } else {
        for (int i = 0; i < c.tree.n; i++) {
            const char *p = c.tree[i].path;
            bool wanted = false;
            if (starts_with(p, "src/frontend/cplusplus/"))
                wanted = ends_with(p, ".cpp") || ends_with(p, ".h") ||
                         ends_with(p, ".inc");
            else if (starts_with(p, "src/include/frontend/itanium/"))
                wanted =
                    !strchr(p + strlen("src/include/frontend/itanium/"), '/');
            if (wanted)
                files.add() = c.tree[i].path;
        }
        std::sort(files.v, files.v + files.n, string_less);
    }
    int citations = 0, productions = 0, abi_citations = 0, abi_quotes = 0,
        ext_citations = 0;
    Array<char *> quoted_names;
    for (int fi = 0; fi < files.n; fi++) {
        const char *rel = files[fi];
        const char *content = nullptr;
        size_t size = 0;
        for (int i = 0; i < c.tree.n && !content; i++) {
            if (!strcmp(c.tree[i].path, rel)) {
                content = c.tree[i].text;
                size = c.tree[i].size;
            }
        }
        if (!content) {
            content = vtest_suite::file_text(c.path(rel), &size);
            if (!content) {
                c.print("%s: unreadable", rel);
                errors++;
                continue;
            }
        }
        LineCounter lc;
        lc.text = content;
        for (size_t i = 0; i < size;) {
            Citation cite;
            size_t after = 0;
            if (!citation_at(content, i, &cite, &after)) {
                i++;
                continue;
            }
            i = after;
            if (not_subclause(cite.label))
                continue;
            citations++;
            int line = lc.at(cite.start);
            Subclause *sc = find_subclause(spec, cite.label);
            if (!sc) {
                c.print("%s:%d: [%s] is no subclause of work/spec/cxx-spec",
                        rel, line, cite.label);
                errors++;
            } else if (!paragraph_exists(sc, cite.para)) {
                c.print("%s:%d: [%s] has no paragraph %d", rel, line,
                        cite.label, cite.para);
                errors++;
            }
        }
        Lines lines = split_lines(content, size);
        Array<CommentLine> comments = comment_lines(lines);
        quoted_rules(comments, groups);
        LineCounter abi_lines;
        abi_lines.text = content;
        {
            const char *p = content;
            char *name = nullptr;
            const char *after = nullptr;
            while (const char *m = find_tag(p, 0, &name, &after)) {
                abi_citations++;
                if (!has(abi_sections, name)) {
                    c.print("%s:%d: [abi:%s] is no section of "
                            "work/spec/itanium-abi-index.tsv",
                            rel, abi_lines.at(static_cast<size_t>(m - content)),
                            name);
                    errors++;
                }
                p = after;
            }
        }
        {
            char *section = nullptr;
            char *nonterminal = nullptr;
            int last = 0;
            for (int i = 0; i < comments.n; i++) {
                int n = comments[i].n;
                const char *s = comments[i].s;
                {
                    const char *p = s;
                    char *name = nullptr;
                    const char *after = nullptr;
                    while (find_tag(p, 0, &name, &after)) {
                        section = name;
                        p = after;
                    }
                }
                const char *p = s;
                if (!space_at(p)) {
                    nonterminal = nullptr;
                    continue;
                }
                while (space_at(p))
                    p += space_at(p);
                char *alternative = nullptr;
                bool first_form = false;
                if (*p == '<') {
                    const char *e = p + 1;
                    while (*e && *e != '>')
                        e++;
                    if (*e == '>' && e > p + 1) {
                        const char *q = e + 1;
                        while (space_at(q))
                            q += space_at(q);
                        if (!strncmp(q, "::=", 3)) {
                            nonterminal =
                                dup_n(p, static_cast<size_t>(e + 1 - p));
                            alternative = vtest_suite::text_dup(q + 3);
                            first_form = true;
                        }
                    }
                }
                if (!first_form) {
                    if (strncmp(p, "::=", 3) || !nonterminal || n != last + 1) {
                        nonterminal = nullptr;
                        continue;
                    }
                    alternative = vtest_suite::text_dup(p + 3);
                }
                last = n;
                char *alt = abi_alternative(alternative);
                abi_quotes++;
                if (!section) {
                    c.print("%s:%d: %s ::= %s: no [abi:label] before it says "
                            "which section it quotes",
                            rel, n, nonterminal, alt);
                    errors++;
                    continue;
                }
                int sec = -1;
                for (int k = 0; k < abi.n; k++)
                    if (!strcmp(abi[k].label, section))
                        sec = k;
                bool present = false;
                if (sec >= 0) {
                    AbiSection &as = abi.v[sec];
                    for (int k = 0; k < as.alts.n; k++)
                        present =
                            present ||
                            (!strcmp(as.alts[k].nonterminal, nonterminal) &&
                             !strcmp(as.alts[k].alternative, alt));
                }
                if (present) {
                    bool seen = false;
                    for (int k = 0; k < abi_quoted.n; k++)
                        seen =
                            seen ||
                            (abi_quoted[k].section == sec &&
                             !strcmp(abi_quoted[k].nonterminal, nonterminal) &&
                             !strcmp(abi_quoted[k].alternative, alt));
                    if (!seen) {
                        AbiKey &key = abi_quoted.add();
                        key.section = sec;
                        key.nonterminal = nonterminal;
                        key.alternative = alt;
                    }
                    if (c.verbose)
                        c.print("%s:%d: %s ::= %s [abi:%s]", rel, n,
                                nonterminal, alt, section);
                } else {
                    const char *elsewhere = nullptr;
                    for (int k = 0; k < abi.n && !elsewhere; k++) {
                        AbiSection &as = abi.v[k];
                        for (int m = 0; m < as.alts.n; m++)
                            if (!strcmp(as.alts[m].nonterminal, nonterminal) &&
                                !strcmp(as.alts[m].alternative, alt)) {
                                elsewhere = as.label;
                                break;
                            }
                    }
                    if (elsewhere)
                        c.print(
                            "%s:%d: %s ::= %s is [abi:%s]'s, not [abi:%s]'s",
                            rel, n, nonterminal, alt, elsewhere, section);
                    else
                        c.print("%s:%d: %s ::= %s is none of the alternatives "
                                "of the ABI's grammar",
                                rel, n, nonterminal, alt);
                    errors++;
                }
            }
        }
        /* [ext:NAME] */
        {
            const char *p = content;
            char *name = nullptr;
            const char *after = nullptr;
            LineCounter el;
            el.text = content;
            while (const char *m = find_tag(p, 1, &name, &after)) {
                ext_citations++;
                bool known = false;
                for (int k = 0; k < extensions.n; k++)
                    known = known || !strcmp(extensions[k].name, name);
                if (!known) {
                    c.print(
                        "%s:%d: [ext:%s] is no extension of ext/extensions.inc",
                        rel, el.at(static_cast<size_t>(m - content)), name);
                    errors++;
                }
                p = after;
            }
        }
        /* the extension of each comment line */
        Array<char *> contexts;
        {
            bool inside = false;
            char *current = nullptr;
            for (int i = 0; i < lines.v.n; i++) {
                const char *line = lines.v[i];
                const char *start = strstr(line, "/*");
                if (!inside && start) {
                    inside = true;
                    current = nullptr;
                }
                char *marker = nullptr;
                if (inside) {
                    const char *p = line;
                    char *name = nullptr;
                    const char *after = nullptr;
                    while (find_tag(p, 1, &name, &after)) {
                        current = name;
                        p = after;
                    }
                    marker = current;
                    const char *from = line;
                    if (start)
                        from = start + 2;
                    if (strstr(from, "*/"))
                        inside = false;
                }
                contexts.add() = marker;
            }
        }
        Array<QuotedProduction> quoted = quoted_productions(comments);
        for (int qi = 0; qi < quoted.n; qi++) {
            QuotedProduction &q = quoted.v[qi];
            productions++;
            char *extension = nullptr;
            if (q.line >= 1 && q.line <= contexts.n)
                extension = contexts[q.line - 1];
            bool ext_known = false;
            if (extension)
                for (int k = 0; k < extensions.n; k++)
                    ext_known =
                        ext_known || !strcmp(extensions[k].name, extension);
            if (ext_known) {
                ExtSet *added = ext_set(&ext_productions, extension, false);
                Production *std_production = find_production(spec, q.name);
                for (int k = 0; k < q.alternatives.n; k++) {
                    char *x = q.alternatives[k];
                    if (!strcmp(x, "..."))
                        continue;
                    char *nx = normalize(x);
                    if (added && ext_pair_has(*added, q.name, nx)) {
                        bool seen = false;
                        for (int m = 0; m < ext_quoted.n; m++)
                            seen =
                                seen ||
                                (!strcmp(ext_quoted[m].extension, extension) &&
                                 !strcmp(ext_quoted[m].nonterminal, q.name) &&
                                 !strcmp(ext_quoted[m].alternative, nx));
                        if (!seen) {
                            ExtKey &key = ext_quoted.add();
                            key.extension = extension;
                            key.nonterminal = q.name;
                            key.alternative = nx;
                        }
                    } else if (!std_production ||
                               !has(std_production->alternatives, nx)) {
                        c.print("%s:%d: %s: \"%s\" is neither the standard's "
                                "nor one [ext:%s] adds (ext/grammar.inc)",
                                rel, q.line, q.name, x, extension);
                        errors++;
                    }
                }
                continue;
            }
            Production *prod = find_production(spec, q.name);
            if (!prod) {
                bool paper = false;
                for (int k = 0; k < comments.n && !paper; k++) {
                    if (comments[k].n < q.line - 15 ||
                        comments[k].n > q.line + 15)
                        continue;
                    const char *s = comments[k].s;
                    for (const char *p = strchr(s, 'P'); p && !paper;
                         p = strchr(p + 1, 'P')) {
                        if (p > s && is_word(p[-1]))
                            continue;
                        const char *d = p + 1;
                        int digits = 0;
                        while (d[digits] >= '0' && d[digits] <= '9')
                            digits++;
                        if (digits != 4)
                            continue;
                        d += 4;
                        if (*d == 'R' && d[1] >= '0' && d[1] <= '9')
                            paper = true;
                    }
                }
                if (paper)
                    continue;
                c.print("%s:%d: %s is no nonterminal of n4861, and no paper is "
                        "named near it",
                        rel, q.line, q.name);
                errors++;
                continue;
            }
            add_unique(&quoted_names, prod->name);
            Array<char *> wrong;
            for (int k = 0; k < q.alternatives.n; k++) {
                char *x = q.alternatives[k];
                if (!strcmp(x, "..."))
                    continue;
                if (!has(prod->alternatives, normalize(x)))
                    wrong.add() = x;
            }
            if (prod->one_of && wrong.n) {
                size_t total = 1;
                for (int k = 0; k < q.alternatives.n; k++)
                    total += strlen(q.alternatives[k]);
                char *joined = static_cast<char *>(malloc(total));
                size_t at = 0;
                for (int k = 0; k < q.alternatives.n; k++) {
                    size_t l = strlen(q.alternatives[k]);
                    memcpy(joined + at, q.alternatives[k], l);
                    at += l;
                }
                joined[at] = 0;
                const char *want = one_of_text(spec, q.name);
                if (want && !strcmp(joined, want))
                    wrong = Array<char *>{};
            }
            for (int k = 0; k < wrong.n; k++) {
                c.print("%s:%d: %s: \"%s\" is none of the alternatives of [%s]",
                        rel, q.line, q.name, wrong[k], prod->label);
                errors++;
            }
            if (c.verbose && !wrong.n)
                c.print("%s:%d: %s [%s]: %d of %d alternatives", rel, q.line,
                        q.name, prod->label, q.alternatives.n,
                        prod->alternatives.n);
        }
    }
    /* coverage per clause */
    Array<Clause> by_clause;
    for (int i = 0; i < spec.grammar.n; i++) {
        Production &p = spec.grammar.v[i];
        Subclause *sc = find_subclause(spec, p.label);
        const char *dir = "?";
        if (sc)
            dir = sc->dir;
        Clause *cl = nullptr;
        for (int k = 0; k < by_clause.n; k++)
            if (!strcmp(by_clause[k].name, dir))
                cl = &by_clause.v[k];
        if (!cl) {
            Clause &n = by_clause.add();
            n.name = vtest_suite::text_dup(dir);
            cl = &by_clause.v[by_clause.n - 1];
        }
        add_unique(&cl->names, p.name);
    }
    Array<char *> clause_names;
    for (int i = 0; i < by_clause.n; i++)
        clause_names.add() = by_clause[i].name;
    std::sort(clause_names.v, clause_names.v + clause_names.n, string_less);
    c.print("%d citations, %d of the ABI, %d of extensions, %d quoted "
            "productions, %d of the ABI's grammar, %d wrong",
            citations, abi_citations, ext_citations, productions, abi_quotes,
            errors);
    {
        char *row = vtest_suite::text_dup("");
        for (int i = 0; i < clause_names.n; i++) {
            Clause *cl = nullptr;
            for (int k = 0; k < by_clause.n; k++)
                if (!strcmp(by_clause[k].name, clause_names[i]))
                    cl = &by_clause.v[k];
            int have = 0;
            for (int k = 0; k < cl->names.n; k++)
                if (has(quoted_names, cl->names[k]))
                    have++;
            const char *sep = ", ";
            if (i == 0)
                sep = "";
            row = vtest_suite::text_format("%s%s%s %d/%d", row, sep,
                                           clause_names[i], have, cl->names.n);
        }
        c.print("nonterminals quoted, by clause: %s", row);
    }
    {
        char *row = vtest_suite::text_dup("");
        bool first = true;
        for (const char *clause : rule_clauses) {
            int total = 0, have = 0;
            for (int i = 0; i < groups.n; i++) {
                Subclause *sc = find_subclause(spec, groups[i].label);
                if (!sc || strcmp(sc->top, clause))
                    continue;
                total += groups[i].sentences.n;
                for (int k = 0; k < groups[i].hit.n; k++)
                    have += groups[i].hit[k];
            }
            const char *sep = ", ";
            if (first)
                sep = "";
            first = false;
            row = vtest_suite::text_format("%s%s%s %d/%d", row, sep, clause,
                                           have, total);
        }
        c.print("rules quoted, by clause: %s", row);
    }
    {
        char *row = vtest_suite::text_dup("");
        int total = 0;
        bool first = true;
        for (int s = 0; s < abi.n; s++) {
            int have = 0;
            AbiSection &as = abi.v[s];
            total += as.alts.n;
            for (int k = 0; k < as.alts.n; k++) {
                for (int m = 0; m < abi_quoted.n; m++)
                    if (abi_quoted[m].section == s &&
                        !strcmp(abi_quoted[m].nonterminal,
                                as.alts[k].nonterminal) &&
                        !strcmp(abi_quoted[m].alternative,
                                as.alts[k].alternative)) {
                        have++;
                        break;
                    }
            }
            if (have) {
                const char *sep = ", ";
                if (first)
                    sep = "";
                first = false;
                row = vtest_suite::text_format("%s%s%s %d/%d", row, sep,
                                               as.label, have, as.alts.n);
            }
        }
        if (first)
            c.print("ABI alternatives quoted: %d/%d", abi_quoted.n, total);
        else
            c.print("ABI alternatives quoted: %d/%d, by section: %s",
                    abi_quoted.n, total, row);
    }
    {
        Array<char *> names;
        for (int i = 0; i < ext_productions.n; i++)
            names.add() = ext_productions[i].name;
        std::sort(names.v, names.v + names.n, string_less);
        char *row = vtest_suite::text_dup("");
        int total = 0;
        for (int i = 0; i < names.n; i++) {
            ExtSet *set = ext_set(&ext_productions, names[i], false);
            int have = 0;
            for (int k = 0; k < set->pairs.n; k++)
                for (int m = 0; m < ext_quoted.n; m++)
                    if (!strcmp(ext_quoted[m].extension, names[i]) &&
                        !strcmp(ext_quoted[m].nonterminal,
                                set->pairs[k].nonterminal) &&
                        !strcmp(ext_quoted[m].alternative,
                                set->pairs[k].alternative)) {
                        have++;
                        break;
                    }
            total += set->pairs.n;
            const char *sep = ", ";
            if (i == 0)
                sep = "";
            row = vtest_suite::text_format("%s%s%s %d/%d", row, sep, names[i],
                                           have, set->pairs.n);
        }
        if (!names.n)
            c.print("extension productions quoted: %d/%d", ext_quoted.n, total);
        else
            c.print("extension productions quoted: %d/%d, by extension: %s",
                    ext_quoted.n, total, row);
    }
    if (ext_missing) {
        ExtSet *set = ext_set(&ext_productions, ext_missing, false);
        if (set) {
            Array<ExtPair> sorted = set->pairs;
            for (int i = 1; i < sorted.n; i++) {
                ExtPair moving = sorted[i];
                int k = i;
                while (
                    k > 0 &&
                    (strcmp(sorted[k - 1].nonterminal, moving.nonterminal) >
                         0 ||
                     (!strcmp(sorted[k - 1].nonterminal, moving.nonterminal) &&
                      strcmp(sorted[k - 1].alternative, moving.alternative) >
                          0))) {
                    sorted[k] = sorted[k - 1];
                    k--;
                }
                sorted[k] = moving;
            }
            for (int i = 0; i < sorted.n; i++) {
                bool seen = false;
                for (int m = 0; m < ext_quoted.n; m++)
                    seen = seen ||
                           (!strcmp(ext_quoted[m].extension, ext_missing) &&
                            !strcmp(ext_quoted[m].nonterminal,
                                    sorted[i].nonterminal) &&
                            !strcmp(ext_quoted[m].alternative,
                                    sorted[i].alternative));
                if (!seen)
                    c.print("  %s: %s", sorted[i].nonterminal,
                            sorted[i].alternative);
            }
        }
    }
    if (abi_missing) {
        for (int s = 0; s < abi.n; s++) {
            if (strcmp(abi[s].label, abi_missing))
                continue;
            for (int k = 0; k < abi[s].alts.n; k++) {
                bool seen = false;
                for (int m = 0; m < abi_quoted.n; m++)
                    seen = seen || (abi_quoted[m].section == s &&
                                    !strcmp(abi_quoted[m].nonterminal,
                                            abi[s].alts[k].nonterminal) &&
                                    !strcmp(abi_quoted[m].alternative,
                                            abi[s].alts[k].alternative));
                if (!seen)
                    c.print("  %s ::= %s", abi[s].alts[k].nonterminal,
                            abi[s].alts[k].alternative);
            }
        }
    }
    if (rules_clause) {
        for (int i = 0; i < groups.n; i++) {
            Subclause *sc = find_subclause(spec, groups[i].label);
            if (!sc || strcmp(sc->top, rules_clause))
                continue;
            for (int k = 0; k < groups[i].sentences.n; k++) {
                if (groups[i].hit[k])
                    continue;
                const char *s = groups[i].sentences[k];
                size_t cut = 0;
                size_t points = 0;
                while (s[cut] && points < 150) {
                    cut++;
                    while ((static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80)
                        cut++;
                    points++;
                }
                c.print("  [%s]/%d: %.*s", groups[i].label, groups[i].para,
                        static_cast<int>(cut), s);
            }
        }
    }
    if (missing) {
        for (int k = 0; k < by_clause.n; k++) {
            if (strcmp(by_clause[k].name, missing))
                continue;
            Array<char *> names = by_clause[k].names;
            std::sort(names.v, names.v + names.n, string_less);
            for (int i = 0; i < names.n; i++)
                if (!has(quoted_names, names[i]))
                    c.print("  %s [%s]", names[i],
                            find_production(spec, names[i])->label);
        }
    }
    Array<char *> letters;
    mangling_letters(c, &letters);
    for (int i = 0; i < letters.n; i++)
        c.print("%s", letters[i]);
    return verdict(errors || letters.n);
}

Check spec_refs = {
    .name = "spec-refs",
    .about =
        "citations and quoted grammar of the C++ front end against work/spec",
    .run = run_refs,
    .in_all = false};
CheckRegistration spec_refs_registration(&spec_refs);

} // namespace

} // namespace vtest_check
