/*
 * The standard's grammar as the C++ checks read it: work/spec/cxx-spec's subclauses and bnf
 * blocks, the extensions' grammar rows, and the Python-like string helpers (str.split,
 * ' '.join) over UTF-8 that both need.  Shared by check-spec-refs.cpp and
 * check-gen-syntax-views.cpp.
 */
#include <algorithm>
#include <array>
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "spec-grammar.h"

namespace vtest_check
{

namespace spec_grammar
{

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
static bool bnf_head(const char *s, bool leading, char **name, bool *one_of)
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

static void commit_production(Spec &spec, const char *name, const char *label,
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

static void note_one_of_text(Spec &spec, const char *name, const char *text)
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

static void block_productions(Spec &spec, const char *label, char *block)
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

/* ---- the extensions ---- */

static bool word_char_at(const char *p)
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

} // namespace spec_grammar

} // namespace vtest_check
