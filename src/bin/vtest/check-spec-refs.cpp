/*
 * vtest --check spec-refs: the C++ front end's citations and grammar against work/spec/cxx-spec
 * (doc/PLAN-cxx-spec.md, Conventions).
 *
 *   vtest --check spec-refs [-v] [--missing CLAUSE] [--rules CLAUSE] [--abi-missing LABEL]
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
 *             (work/spec/itanium-abi-index.md), and every production of its mangling grammar a
 *             comment quotes after one (`<x> ::= alternative`) is one of that section's
 *   ext       the extensions' grammar (parser/ext/grammar.h) and every [ext:NAME]
 *   mangler   no mangler file spells a terminal of the encoder's tables or writes a byte itself
 *
 * work/spec is $VCC_SPEC or ROOT/work/spec; the check needs it (a missing one is an error, not a
 * skip: the test is only registered where it exists).  Exit status 1 if a citation or a quoted
 * production is wrong.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include <host/posix.h>
#include "source-check.h"
#include "spec-grammar.h"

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

/* ---- comments of a source file ---- */

struct CommentLine {
    int n = 0;
    char *s = nullptr;
};

common::vector<CommentLine> comment_lines(const Lines &file)
{
    common::vector<CommentLine> out;
    bool inside = false;
    Lines copy = file;
    for (int i = 0; i < std::ssize(copy.v); i++) {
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
        CommentLine &c = out.emplace_back();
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
    common::vector<char *> alternatives;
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

common::vector<QuotedProduction>
quoted_productions(common::vector<CommentLine> lines)
{
    common::vector<QuotedProduction> found;
    int i = 0;
    while (i < std::ssize(lines)) {
        char *name = nullptr;
        bool one_of = false;
        if (!head_four(lines[i].s, &name, &one_of)) {
            i++;
            continue;
        }
        common::vector<char *> alternatives;
        int j = i + 1;
        while (j < std::ssize(lines) && !strncmp(lines[j].s, "        ", 8) &&
               lines[j].s[8] && !space_at(lines[j].s + 8) &&
               lines[j].n == lines[j - 1].n + 1) {
            if (one_of) {
                common::vector<char *> words;
                split_words(normalize(lines[j].s), &words);
                for (int k = 0; k < std::ssize(words); k++)
                    alternatives.push_back(words[k]);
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
                alternatives.push_back(dup_n(a + b, e - b));
            }
            j++;
        }
        if (!alternatives.empty()) {
            QuotedProduction &q = found.emplace_back();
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
    common::vector<char *> sentences;
    common::vector<unsigned char> hit;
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

void add_sentence(common::vector<Group> *groups, const char *label, int para,
                  char *text)
{
    for (int i = static_cast<int>(groups->size()) - 1;
         i >= 0 && !strcmp((*groups)[i].label, label); i--) {
        if ((*groups)[i].para == para) {
            (*groups)[i].sentences.push_back(text);
            (*groups)[i].hit.push_back(0);
            return;
        }
    }
    Group &g = groups->emplace_back();
    g.label = vtest_suite::text_dup(label);
    g.para = para;
    g.order = static_cast<int>(groups->size());
    g.sentences.push_back(text);
    g.hit.push_back(0);
}

void spec_rules(Spec &spec, common::vector<Group> *groups)
{
    for (int i = 0; i < std::ssize(spec.subclauses); i++) {
        Subclause &sc = spec.subclauses[i];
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
        common::vector<size_t> marks;
        for (size_t at = 0; at < w; at++) {
            if ((at == 0 || t2[at - 1] == '\n') && t2[at] == '*' &&
                t2[at + 1] == '*') {
                size_t d = at + 2;
                if (t2[d] >= '0' && t2[d] <= '9') {
                    while (t2[d] >= '0' && t2[d] <= '9')
                        d++;
                    if (t2[d] == '*' && t2[d + 1] == '*')
                        marks.push_back(at);
                }
            }
        }
        for (int m = 0; m < std::ssize(marks); m++) {
            size_t at = marks[m];
            size_t d = at + 2;
            int para = 0;
            while (t2[d] >= '0' && t2[d] <= '9')
                para = para * 10 + (t2[d++] - '0');
            size_t body_start = d + 2;
            size_t body_end = w;
            if (m + 1 < std::ssize(marks))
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

Group *find_group(common::vector<Group> &groups, const char *label, int para)
{
    int lo = 0, hi = static_cast<int>(groups.size());
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        Group &g = groups[mid];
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
            return &groups[mid];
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
    size_t da = std::max(a.start, q) - std::min(a.start, q);
    size_t db = std::max(b.start, q) - std::min(b.start, q);
    return da < db;
}

void quoted_rules(const common::vector<CommentLine> &comments,
                  common::vector<Group> &groups)
{
    common::vector<CommentLine> lines = comments;
    common::vector<char *> blocks;
    common::vector<char *> block;
    int start = 0;
    for (int i = 0; i <= std::ssize(lines); i++) {
        if (i < std::ssize(lines) && !block.empty() &&
            lines[i].n == start + static_cast<int>(block.size())) {
            block.push_back(lines[i].s);
            continue;
        }
        if (!block.empty()) {
            size_t total = 1;
            for (int k = 0; k < std::ssize(block); k++)
                total += strlen(block[k]) + 1;
            char *joined = static_cast<char *>(malloc(total));
            size_t at = 0;
            for (int k = 0; k < std::ssize(block); k++) {
                if (k)
                    joined[at++] = ' ';
                size_t l = strlen(block[k]);
                memcpy(joined + at, block[k], l);
                at += l;
            }
            joined[at] = 0;
            blocks.push_back(norm_ws(joined));
        }
        if (i == std::ssize(lines))
            break;
        block = common::vector<char *>{};
        block.push_back(lines[i].s);
        start = lines[i].n;
    }
    char *last_label = nullptr;
    for (int bi = 0; bi < std::ssize(blocks); bi++) {
        const char *text = blocks[bi];
        size_t n = strlen(text);
        common::vector<Mark> marks;
        for (size_t i = 0; i < n;) {
            Citation c;
            size_t after = 0;
            if (citation_at(text, i, &c, &after)) {
                if (!not_subclause(c.label)) {
                    last_label = c.label;
                    Mark &m = marks.emplace_back();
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
            common::vector<Mark> copy = marks;
            for (int k = 0; k < std::ssize(copy); k++)
                covered =
                    covered || (i >= copy[k].start &&
                                i < copy[k].start + strlen(copy[k].label) + 4);
            if (!covered) {
                Mark &m = marks.emplace_back();
                m.start = i;
                m.label = last_label;
                m.para = v;
            }
        }
        if (marks.empty())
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
            common::vector<int> order;
            for (int k = 0; k < std::ssize(marks); k++)
                order.push_back(k);
            for (int x = 1; x < std::ssize(order); x++) {
                int moving = order[x];
                int y = x;
                while (y > 0 && mark_nearer(marks[moving], marks[order[y - 1]],
                                            qstart)) {
                    order[y] = order[y - 1];
                    y--;
                }
                order[y] = moving;
            }
            for (int x = 0; x < std::ssize(order); x++) {
                Mark &m = marks[order[x]];
                Group *g = find_group(groups, m.label, m.para);
                if (!g)
                    continue;
                bool any = false;
                for (int s = 0; s < std::ssize(g->sentences); s++) {
                    char *sentence = g->sentences[s];
                    char *trimmed = strip_chars(sentence, " .");
                    if (strstr(sentence, quote) || strstr(quote, trimmed)) {
                        g->hit[s] = 1;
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
    common::vector<AbiAlt> alts;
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
    for (int i = 0; i < std::ssize(copy.pairs); i++)
        if (!strcmp(copy.pairs[i].nonterminal, nt) &&
            !strcmp(copy.pairs[i].alternative, alt))
            return true;
    return false;
}

ExtSet *ext_set(common::vector<ExtSet> *sets, const char *name, bool create)
{
    for (int i = 0; i < std::ssize(*sets); i++)
        if (!strcmp((*sets)[i].name, name))
            return &(*sets)[i];
    if (!create)
        return nullptr;
    ExtSet &s = sets->emplace_back();
    s.name = vtest_suite::text_dup(name);
    return &sets->back();
}

/* ---- the mangler's letters ---- */

void mangling_letters(Context &c, common::vector<char *> *errors)
{
    common::vector<char *> codes;
    static constexpr std::array<const char *, 3> tables = {
        "productions.h", "operators.h", "builtin-types.h"};
    for (const char *name : tables) {
        char *path = vtest_suite::text_format(
            "%s/src/include/frontend/itanium/%s", c.root, name);
        size_t length = 0;
        char *text = vtest_suite::file_text(path, &length);
        if (!text) {
            errors->push_back(vtest_suite::text_format(
                "src/include/frontend/itanium/%s: the letter table is "
                "missing",
                name));
            continue;
        }
        int rows = 0;
        /* each row's `.encoding = "CODE"` */
        const char *const field = ".encoding";
        for (const char *p = strstr(text, field); p; p = strstr(p, field)) {
            p += strlen(field);
            while (space_at(p))
                p += space_at(p);
            if (*p != '=')
                continue;
            p++;
            while (space_at(p))
                p += space_at(p);
            if (*p != '"')
                continue;
            p++;
            const char *e = p;
            while (*e && *e != '"')
                e++;
            if (*e == '"') {
                add_unique(&codes, dup_n(p, static_cast<size_t>(e - p)));
                rows++;
            }
        }
        /* a renamed table or row syntax must not pass as "no letters" */
        if (!rows)
            errors->push_back(vtest_suite::text_format(
                "src/include/frontend/itanium/%s: no row with .encoding",
                name));
    }
    common::vector<char *> files;
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const char *path = c.tree[i].path;
        bool wanted =
            starts_with(path, "src/frontend/cplusplus/sema/lower/mangling") &&
            ends_with(path, ".cpp");
        if (!strcmp(path, "src/frontend/cplusplus/c/mangle.cpp"))
            wanted = true;
        if (wanted)
            files.push_back(c.tree[i].path);
    }
    std::sort(files.begin(), files.end(), string_less);
    for (int fi = 0; fi < std::ssize(files); fi++) {
        const char *rel = files[fi];
        const SourceFile *sf = nullptr;
        for (int i = 0; i < std::ssize(c.tree); i++)
            if (!strcmp(c.tree[i].path, rel))
                sf = &c.tree[i];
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
        for (int n = 0; n < std::ssize(lines.v); n++) {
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
                    errors->push_back(vtest_suite::text_format(
                        "%s:%d: \"%s\" is a terminal of the mangler's tables: "
                        "name it, the encoder writes it",
                        rel, n + 1, content));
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
                errors->push_back(
                    vtest_suite::text_format("%s:%d: the builder writes no "
                                             "byte itself (itanium_encoder)",
                                             rel, n + 1));
        }
    }
}

struct Clause {
    char *name = nullptr;
    common::vector<char *> names;
};

int run_refs(Context &c)
{
    const char *missing = nullptr, *rules_clause = nullptr,
               *abi_missing = nullptr, *ext_missing = nullptr;
    common::vector<char *> named;
    for (int i = 0; i < std::ssize(c.files); i++) {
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
        if (target && i + 1 < std::ssize(c.files))
            *target = c.files[++i];
        else
            named.push_back(c.files[i]);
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
        c.print("cxx-spec-refs: no %s; src/scripts/fetch-testsuites.sh spec "
                "makes it",
                spec.dir);
        return 1;
    }
    load_spec(spec);
    common::vector<Group> groups;
    spec_rules(spec, &groups);
    std::sort(groups.begin(), groups.end(), group_less);

    /* the ABI */
    common::vector<char *> abi_sections;
    char *abi_index =
        vtest_suite::text_format("%s/itanium-abi-index.md", spec_dir);
    size_t length = 0;
    char *text = vtest_suite::file_text(abi_index, &length);
    if (text) {
        Lines l = split_lines(text, length);
        for (int i = 0; i < std::ssize(l.v); i++) {
            /* - LABEL: FILE NUMBER TITLE */
            char *line = l.v[i];
            char *colon = strchr(line, ':');
            if (!starts_with(line, "- ") || !colon)
                continue;
            *colon = 0;
            line += 2;
            abi_sections.push_back(line);
        }
    }
    if (abi_sections.empty()) {
        c.print("spec-refs: no %s: run src/scripts/itanium-abi.py", abi_index);
        return 1;
    }
    common::vector<AbiSection> abi;
    char *abi_grammar =
        vtest_suite::text_format("%s/itanium-abi-grammar.md", spec_dir);
    text = vtest_suite::file_text(abi_grammar, &length);
    if (text) {
        Lines l = split_lines(text, length);
        char *label = nullptr;
        for (int i = 0; i < std::ssize(l.v); i++) {
            /* ## LABEL, then - NONTERMINAL ::= ALTERNATIVE */
            char *line = l.v[i];
            if (starts_with(line, "## ")) {
                label = line + 3;
                continue;
            }
            char *is = strstr(line, " ::= ");
            if (!label || !starts_with(line, "- ") || !is)
                continue;
            *is = 0;
            AbiSection *s = nullptr;
            for (int k = 0; k < std::ssize(abi); k++)
                if (!strcmp(abi[k].label, label))
                    s = &abi[k];
            if (!s) {
                AbiSection &n = abi.emplace_back();
                n.label = label;
                s = &abi.back();
            }
            AbiAlt &a = s->alts.emplace_back();
            a.nonterminal = line + 2;
            a.alternative = is + 5;
        }
    }
    common::vector<AbiKey> abi_quoted;

    /* the extensions */
    common::vector<ExtName> extensions;
    char *ext_index_path =
        c.path("src/include/frontend/cplusplus/extensions.h");
    text = vtest_suite::file_text(ext_index_path, &length);
    if (text)
        extension_index(text, &extensions);
    common::vector<ExtRow> rows;
    text = vtest_suite::file_text(
        c.path("src/frontend/cplusplus/parser/ext/grammar.h"), &length);
    if (text)
        extension_grammar(text, &rows);
    common::vector<ExtSet> ext_productions;
    const char *ext_rel = "src/frontend/cplusplus/parser/ext/grammar.h";
    int errors = 0;
    {
        common::vector<char *> defined, used;
        for (int i = 0; i < std::ssize(rows); i++)
            add_unique(&defined, rows[i].nonterminal);
        for (int i = 0; i < std::ssize(rows); i++) {
            ExtRow r = rows[i];
            char *where = vtest_suite::text_format("%s:%d", ext_rel, r.line);
            const char *vendor = nullptr;
            const char *name = nullptr;
            for (int k = 0; k < std::ssize(extensions); k++)
                if (!strcmp(extensions[k].enumerator, r.extension)) {
                    vendor = extensions[k].vendor;
                    name = extensions[k].name;
                }
            if (!vendor) {
                c.print("%s: Extension::%s is no extension of extensions.h",
                        where, r.extension);
                errors++;
                continue;
            }
            /* (cited as [ext:NAME]) */
            r.extension = vtest_suite::text_dup(name);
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
                ExtPair &pair = set->pairs.emplace_back();
                pair.nonterminal = r.nonterminal;
                pair.alternative = a;
            }
            if (std_production && has(std_production->alternatives, a)) {
                c.print("%s: %s: \"%s\" is the standard's already", where,
                        r.nonterminal, r.alternative);
                errors++;
            }
            common::vector<char *> symbols;
            split_words(a, &symbols);
            for (int k = 0; k < std::ssize(symbols); k++) {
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
                            "ext/grammar.h",
                            where, symbol);
                    errors++;
                }
            }
        }
        common::vector<char *> unused;
        for (int i = 0; i < std::ssize(defined); i++)
            if (!find_production(spec, defined[i]) && !has(used, defined[i]))
                unused.push_back(defined[i]);
        std::sort(unused.begin(), unused.end(), string_less);
        for (int i = 0; i < std::ssize(unused); i++) {
            c.print("%s: %s is defined but no other production uses it",
                    ext_rel, unused[i]);
            errors++;
        }
    }
    common::vector<ExtKey> ext_quoted;

    /* the files */
    common::vector<char *> files;
    if (!named.empty()) {
        files = named;
    } else {
        for (int i = 0; i < std::ssize(c.tree); i++) {
            const char *p = c.tree[i].path;
            bool wanted = false;
            if (starts_with(p, "src/frontend/cplusplus/"))
                wanted = ends_with(p, ".cpp") || ends_with(p, ".h");
            else if (starts_with(p, "src/include/frontend/itanium/"))
                wanted =
                    !strchr(p + strlen("src/include/frontend/itanium/"), '/');
            if (wanted)
                files.push_back(c.tree[i].path);
        }
        std::sort(files.begin(), files.end(), string_less);
    }
    int citations = 0, productions = 0, abi_citations = 0, abi_quotes = 0,
        ext_citations = 0;
    common::vector<char *> quoted_names;
    for (int fi = 0; fi < std::ssize(files); fi++) {
        const char *rel = files[fi];
        const char *content = nullptr;
        size_t size = 0;
        for (int i = 0; i < std::ssize(c.tree) && !content; i++) {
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
        common::vector<CommentLine> comments = comment_lines(lines);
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
                            "work/spec/itanium-abi-index.md",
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
            for (int i = 0; i < std::ssize(comments); i++) {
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
                for (int k = 0; k < std::ssize(abi); k++)
                    if (!strcmp(abi[k].label, section))
                        sec = k;
                bool present = false;
                if (sec >= 0) {
                    AbiSection &as = abi[sec];
                    for (int k = 0; k < std::ssize(as.alts); k++)
                        present =
                            present ||
                            (!strcmp(as.alts[k].nonterminal, nonterminal) &&
                             !strcmp(as.alts[k].alternative, alt));
                }
                if (present) {
                    bool seen = false;
                    for (int k = 0; k < std::ssize(abi_quoted); k++)
                        seen =
                            seen ||
                            (abi_quoted[k].section == sec &&
                             !strcmp(abi_quoted[k].nonterminal, nonterminal) &&
                             !strcmp(abi_quoted[k].alternative, alt));
                    if (!seen) {
                        AbiKey &key = abi_quoted.emplace_back();
                        key.section = sec;
                        key.nonterminal = nonterminal;
                        key.alternative = alt;
                    }
                    if (c.verbose)
                        c.print("%s:%d: %s ::= %s [abi:%s]", rel, n,
                                nonterminal, alt, section);
                } else {
                    const char *elsewhere = nullptr;
                    for (int k = 0; k < std::ssize(abi) && !elsewhere; k++) {
                        AbiSection &as = abi[k];
                        for (int m = 0; m < std::ssize(as.alts); m++)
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
                for (int k = 0; k < std::ssize(extensions); k++)
                    known = known || !strcmp(extensions[k].name, name);
                if (!known) {
                    c.print("%s:%d: [ext:%s] is no extension of extensions.h",
                            rel, el.at(static_cast<size_t>(m - content)), name);
                    errors++;
                }
                p = after;
            }
        }
        /* the extension of each comment line */
        common::vector<char *> contexts;
        {
            bool inside = false;
            char *current = nullptr;
            for (int i = 0; i < std::ssize(lines.v); i++) {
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
                contexts.push_back(marker);
            }
        }
        common::vector<QuotedProduction> quoted = quoted_productions(comments);
        for (int qi = 0; qi < std::ssize(quoted); qi++) {
            QuotedProduction &q = quoted[qi];
            productions++;
            char *extension = nullptr;
            if (q.line >= 1 && q.line <= std::ssize(contexts))
                extension = contexts[q.line - 1];
            bool ext_known = false;
            if (extension)
                for (int k = 0; k < std::ssize(extensions); k++)
                    ext_known =
                        ext_known || !strcmp(extensions[k].name, extension);
            if (ext_known) {
                ExtSet *added = ext_set(&ext_productions, extension, false);
                Production *std_production = find_production(spec, q.name);
                for (int k = 0; k < std::ssize(q.alternatives); k++) {
                    char *x = q.alternatives[k];
                    if (!strcmp(x, "..."))
                        continue;
                    char *nx = normalize(x);
                    if (added && ext_pair_has(*added, q.name, nx)) {
                        bool seen = false;
                        for (int m = 0; m < std::ssize(ext_quoted); m++)
                            seen =
                                seen ||
                                (!strcmp(ext_quoted[m].extension, extension) &&
                                 !strcmp(ext_quoted[m].nonterminal, q.name) &&
                                 !strcmp(ext_quoted[m].alternative, nx));
                        if (!seen) {
                            ExtKey &key = ext_quoted.emplace_back();
                            key.extension = extension;
                            key.nonterminal = q.name;
                            key.alternative = nx;
                        }
                    } else if (!std_production ||
                               !has(std_production->alternatives, nx)) {
                        c.print("%s:%d: %s: \"%s\" is neither the standard's "
                                "nor one [ext:%s] adds (ext/grammar.h)",
                                rel, q.line, q.name, x, extension);
                        errors++;
                    }
                }
                continue;
            }
            Production *prod = find_production(spec, q.name);
            if (!prod) {
                bool paper = false;
                for (int k = 0; k < std::ssize(comments) && !paper; k++) {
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
            common::vector<char *> wrong;
            for (int k = 0; k < std::ssize(q.alternatives); k++) {
                char *x = q.alternatives[k];
                if (!strcmp(x, "..."))
                    continue;
                if (!has(prod->alternatives, normalize(x)))
                    wrong.push_back(x);
            }
            if (prod->one_of && !wrong.empty()) {
                size_t total = 1;
                for (int k = 0; k < std::ssize(q.alternatives); k++)
                    total += strlen(q.alternatives[k]);
                char *joined = static_cast<char *>(malloc(total));
                size_t at = 0;
                for (int k = 0; k < std::ssize(q.alternatives); k++) {
                    size_t l = strlen(q.alternatives[k]);
                    memcpy(joined + at, q.alternatives[k], l);
                    at += l;
                }
                joined[at] = 0;
                const char *want = one_of_text(spec, q.name);
                if (want && !strcmp(joined, want))
                    wrong = common::vector<char *>{};
            }
            for (int k = 0; k < std::ssize(wrong); k++) {
                c.print("%s:%d: %s: \"%s\" is none of the alternatives of [%s]",
                        rel, q.line, q.name, wrong[k], prod->label);
                errors++;
            }
            if (c.verbose && wrong.empty())
                c.print("%s:%d: %s [%s]: %d of %d alternatives", rel, q.line,
                        q.name, prod->label,
                        static_cast<int>(q.alternatives.size()),
                        static_cast<int>(prod->alternatives.size()));
        }
    }
    /* coverage per clause */
    common::vector<Clause> by_clause;
    for (int i = 0; i < std::ssize(spec.grammar); i++) {
        Production &p = spec.grammar[i];
        Subclause *sc = find_subclause(spec, p.label);
        const char *dir = "?";
        if (sc)
            dir = sc->dir;
        Clause *cl = nullptr;
        for (int k = 0; k < std::ssize(by_clause); k++)
            if (!strcmp(by_clause[k].name, dir))
                cl = &by_clause[k];
        if (!cl) {
            Clause &n = by_clause.emplace_back();
            n.name = vtest_suite::text_dup(dir);
            cl = &by_clause.back();
        }
        add_unique(&cl->names, p.name);
    }
    common::vector<char *> clause_names;
    for (int i = 0; i < std::ssize(by_clause); i++)
        clause_names.push_back(by_clause[i].name);
    std::sort(clause_names.begin(), clause_names.end(), string_less);
    c.print("%d citations, %d of the ABI, %d of extensions, %d quoted "
            "productions, %d of the ABI's grammar, %d wrong",
            citations, abi_citations, ext_citations, productions, abi_quotes,
            errors);
    {
        char *row = vtest_suite::text_dup("");
        for (int i = 0; i < std::ssize(clause_names); i++) {
            Clause *cl = nullptr;
            for (int k = 0; k < std::ssize(by_clause); k++)
                if (!strcmp(by_clause[k].name, clause_names[i]))
                    cl = &by_clause[k];
            int have = 0;
            for (int k = 0; k < std::ssize(cl->names); k++)
                if (has(quoted_names, cl->names[k]))
                    have++;
            const char *sep = ", ";
            if (i == 0)
                sep = "";
            row = vtest_suite::text_format("%s%s%s %d/%d", row, sep,
                                           clause_names[i], have,
                                           static_cast<int>(cl->names.size()));
        }
        c.print("nonterminals quoted, by clause: %s", row);
    }
    {
        char *row = vtest_suite::text_dup("");
        bool first = true;
        for (const char *clause : rule_clauses) {
            int total = 0, have = 0;
            for (int i = 0; i < std::ssize(groups); i++) {
                Subclause *sc = find_subclause(spec, groups[i].label);
                if (!sc || strcmp(sc->top, clause))
                    continue;
                total += static_cast<int>(groups[i].sentences.size());
                for (int k = 0; k < std::ssize(groups[i].hit); k++)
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
        for (int s = 0; s < std::ssize(abi); s++) {
            int have = 0;
            AbiSection &as = abi[s];
            total += static_cast<int>(as.alts.size());
            for (int k = 0; k < std::ssize(as.alts); k++) {
                for (int m = 0; m < std::ssize(abi_quoted); m++)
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
                row = vtest_suite::text_format(
                    "%s%s%s %d/%d", row, sep, as.label, have,
                    static_cast<int>(as.alts.size()));
            }
        }
        if (first)
            c.print("ABI alternatives quoted: %d/%d",
                    static_cast<int>(abi_quoted.size()), total);
        else
            c.print("ABI alternatives quoted: %d/%d, by section: %s",
                    static_cast<int>(abi_quoted.size()), total, row);
    }
    {
        common::vector<char *> names;
        for (int i = 0; i < std::ssize(ext_productions); i++)
            names.push_back(ext_productions[i].name);
        std::sort(names.begin(), names.end(), string_less);
        char *row = vtest_suite::text_dup("");
        int total = 0;
        for (int i = 0; i < std::ssize(names); i++) {
            ExtSet *set = ext_set(&ext_productions, names[i], false);
            int have = 0;
            for (int k = 0; k < std::ssize(set->pairs); k++)
                for (int m = 0; m < std::ssize(ext_quoted); m++)
                    if (!strcmp(ext_quoted[m].extension, names[i]) &&
                        !strcmp(ext_quoted[m].nonterminal,
                                set->pairs[k].nonterminal) &&
                        !strcmp(ext_quoted[m].alternative,
                                set->pairs[k].alternative)) {
                        have++;
                        break;
                    }
            total += static_cast<int>(set->pairs.size());
            const char *sep = ", ";
            if (i == 0)
                sep = "";
            row = vtest_suite::text_format("%s%s%s %d/%d", row, sep, names[i],
                                           have,
                                           static_cast<int>(set->pairs.size()));
        }
        if (names.empty())
            c.print("extension productions quoted: %d/%d",
                    static_cast<int>(ext_quoted.size()), total);
        else
            c.print("extension productions quoted: %d/%d, by extension: %s",
                    static_cast<int>(ext_quoted.size()), total, row);
    }
    if (ext_missing) {
        ExtSet *set = ext_set(&ext_productions, ext_missing, false);
        if (set) {
            common::vector<ExtPair> sorted = set->pairs;
            for (int i = 1; i < std::ssize(sorted); i++) {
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
            for (int i = 0; i < std::ssize(sorted); i++) {
                bool seen = false;
                for (int m = 0; m < std::ssize(ext_quoted); m++)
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
        for (int s = 0; s < std::ssize(abi); s++) {
            if (strcmp(abi[s].label, abi_missing))
                continue;
            for (int k = 0; k < std::ssize(abi[s].alts); k++) {
                bool seen = false;
                for (int m = 0; m < std::ssize(abi_quoted); m++)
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
        for (int i = 0; i < std::ssize(groups); i++) {
            Subclause *sc = find_subclause(spec, groups[i].label);
            if (!sc || strcmp(sc->top, rules_clause))
                continue;
            for (int k = 0; k < std::ssize(groups[i].sentences); k++) {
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
        for (int k = 0; k < std::ssize(by_clause); k++) {
            if (strcmp(by_clause[k].name, missing))
                continue;
            common::vector<char *> names = by_clause[k].names;
            std::sort(names.begin(), names.end(), string_less);
            for (int i = 0; i < std::ssize(names); i++)
                if (!has(quoted_names, names[i]))
                    c.print("  %s [%s]", names[i],
                            find_production(spec, names[i])->label);
        }
    }
    common::vector<char *> letters;
    mangling_letters(c, &letters);
    for (int i = 0; i < std::ssize(letters); i++)
        c.print("%s", letters[i]);
    return verdict(errors || !letters.empty());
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
