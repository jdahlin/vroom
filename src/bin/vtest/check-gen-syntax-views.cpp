/*
 * vtest --gen syntax-views [--check]: the C++ front end's typed views of the syntax tree
 * (src/include/frontend/cplusplus/syntax-views.inc, which syntax.h includes;
 * vtest --gen syntax-views before it), from
 *
 *   src/frontend/cplusplus/parser/syntax-kinds.inc   the node kinds, by the nonterminal each is
 *   work/spec/cxx-spec/ (every .md)                   the standard's bnf blocks
 *   src/frontend/cplusplus/parser/ext/grammar.inc     the extensions' productions
 *
 * Each node kind gets a view type, CamelCase.  A nonterminal whose positions can hold nodes of
 * several kinds (an alternative that is a single nonterminal makes no node of its own:
 * [dcl.pre]'s declaration is a function-definition, a simple-declaration, ...) gets a sum type of
 * that name, with accepts() true for each kind and visit() calling a visitor with the kind's own
 * view; such a nonterminal that also has a node of its own (additive-expression's a + b) names
 * that node's view in own_names.  A list nonterminal (X-seq: X | X-seq X, X-list: X | X-list , X)
 * gets a range of its elements whether it is a node or the one element.  A node's child
 * accessors come from its productions: one for each nonterminal whose kinds no other
 * nonterminal of the production shares (the first child of those kinds), so that a position is
 * known by the kind of what is there, and identifier() and string_literal() where an alternative
 * has at most one of that token; the others are hand-written in syntax.h (SyntaxExtra<T>).
 *
 * The tables (own_names, always_node, extra_members, known_children, alternative_views) are
 * gen-syntax-views-data.inc: choices of the parser the grammar does not say, each with its reason
 * in the C++ front end's documentation.  The standard's text is work/spec/cxx-spec ($VCC_SPEC).
 */
#include <algorithm>
#include <array>
#include <bit>
#include <stdarg.h>
#include <stdio.h>
#include <host/posix.h>
#include "spec-grammar.h"

namespace vtest_check
{

namespace
{

struct TextPair {
    const char *first;
    const char *second;
};

#include "gen-syntax-views-data.inc"

constexpr size_t kind_words = 16;

/* a set of node kinds, by index */
struct KSet {
    std::array<uint64_t, kind_words> w = {};
    void add(int i)
    {
        w[static_cast<size_t>(i) / 64] |= 1ull << (i % 64);
    }
    bool has(int i) const
    {
        return (w[static_cast<size_t>(i) / 64] >> (i % 64)) & 1;
    }
    void unite(const KSet &o)
    {
        for (size_t i = 0; i < kind_words; i++)
            w[i] |= o.w[i];
    }
    bool meets(const KSet &o) const
    {
        for (size_t i = 0; i < kind_words; i++)
            if (w[i] & o.w[i])
                return true;
        return false;
    }
    int count() const
    {
        int n = 0;
        for (uint64_t x : w)
            n += std::popcount(x);
        return n;
    }
    bool subset_of(const KSet &o) const /* proper */
    {
        bool proper = false;
        for (size_t i = 0; i < kind_words; i++) {
            if (w[i] & ~o.w[i])
                return false;
            if (w[i] != o.w[i])
                proper = true;
        }
        return proper;
    }
    bool empty() const
    {
        return count() == 0;
    }
};

struct Kind {
    char *name = nullptr; /* kind: the nonterminal's words, with underscores */
    char *nt = nullptr;
};

struct Nonterminal {
    char *name = nullptr;
    Array<char *> alternatives;
};

struct Strs {
    Array<char *> v;
};

/* ---- names ---- */

char *camel(const char *s)
{
    size_t n = strlen(s);
    char *r = static_cast<char *>(malloc(n + 1));
    size_t k = 0;
    bool start = true;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '_') {
            start = true;
            continue;
        }
        char ch = s[i];
        if (start && ch >= 'a' && ch <= 'z')
            ch = static_cast<char>(ch - 32);
        start = false;
        r[k++] = ch;
    }
    r[k] = 0;
    return r;
}

char *snake(const char *nt)
{
    size_t n = strlen(nt);
    char *r = static_cast<char *>(malloc(n + 2));
    size_t k = 0;
    bool pending = false;
    for (size_t i = 0; i < n; i++) {
        char ch = nt[i];
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch + 32);
        bool keep = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
        if (keep) {
            if (pending && k)
                r[k++] = '_';
            pending = false;
            r[k++] = ch;
        } else {
            pending = true;
        }
    }
    r[k] = 0;
    return r;
}

/* camel-case type to snake: an underscore before each capital but the first */
char *type_to_name(const char *t)
{
    size_t n = strlen(t);
    char *r = static_cast<char *>(malloc(n * 2 + 1));
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        char ch = t[i];
        if (ch >= 'A' && ch <= 'Z') {
            if (i)
                r[k++] = '_';
            ch = static_cast<char>(ch + 32);
        }
        r[k++] = ch;
    }
    r[k] = 0;
    return r;
}

char *plural(const char *name)
{
    size_t n = strlen(name);
    if (n && name[n - 1] == 'y' &&
        !(n >= 2 &&
          (name[n - 2] == 'a' || name[n - 2] == 'e' || name[n - 2] == 'o')))
        return vtest_suite::text_format("%.*sies", static_cast<int>(n - 1),
                                        name);
    if (n && (name[n - 1] == 's' || name[n - 1] == 'x'))
        return vtest_suite::text_format("%ses", name);
    return vtest_suite::text_format("%ss", name);
}

bool ends_opt(const char *s)
{
    return ends_with(s, "_opt");
}

char *base_of(const char *symbol)
{
    if (ends_opt(symbol))
        return dup_n(symbol, strlen(symbol) - 4);
    return vtest_suite::text_dup(symbol);
}

/* ---- a string-keyed index ---- */

struct StrMap {
    Array<char *> keys;
    Array<int> values;
    Array<int> table;
    int mask = 0;
    static uint32_t hash(const char *s)
    {
        uint32_t h = 2166136261u;
        for (; *s; s++)
            h = (h ^ static_cast<unsigned char>(*s)) * 16777619u;
        return h;
    }
    void rebuild()
    {
        int cap = 1024;
        while (cap < keys.n * 2 + 2)
            cap *= 2;
        table = Array<int>{};
        for (int i = 0; i < cap; i++)
            table.add() = -1;
        mask = cap - 1;
        for (int i = 0; i < keys.n; i++) {
            auto h =
                static_cast<int>(hash(keys[i]) & static_cast<uint32_t>(mask));
            while (table[h] >= 0)
                h = (h + 1) & mask;
            table[h] = i;
        }
    }
    int find(const char *key)
    {
        if (!table.n)
            return -1;
        auto h = static_cast<int>(hash(key) & static_cast<uint32_t>(mask));
        while (table[h] >= 0) {
            if (!strcmp(keys[table[h]], key))
                return table[h];
            h = (h + 1) & mask;
        }
        return -1;
    }
    /* put KEY -> VALUE; the index of the entry */
    int put(const char *key, int value)
    {
        int at = find(key);
        if (at >= 0) {
            values.v[at] = value;
            return at;
        }
        keys.add() = vtest_suite::text_dup(key);
        values.add() = value;
        if (keys.n * 2 + 2 > table.n)
            rebuild();
        else {
            auto h = static_cast<int>(hash(key) & static_cast<uint32_t>(mask));
            while (table[h] >= 0)
                h = (h + 1) & mask;
            table[h] = keys.n - 1;
        }
        return keys.n - 1;
    }
    int get(const char *key) /* the value, or -1 */
    {
        int at = find(key);
        if (at < 0)
            return -1;
        return values[at];
    }
};

/* ---- the grammar ---- */

struct Grammar {
    Array<Nonterminal> g;
    StrMap g_index;
    Array<Kind> kinds;
    StrMap kind_of;      /* nonterminal -> kind index */
    StrMap kind_by_name; /* kind name -> index */
    Array<KSet> memo;
    Array<char> memo_set;

    int gi(const char *nt)
    {
        return g_index.get(nt);
    }
    bool in_g(const char *nt)
    {
        return gi(nt) >= 0;
    }
    Nonterminal &at(const char *nt)
    {
        return g.v[gi(nt)];
    }
};

Grammar grammar;

bool in_stack(const Array<char *> &stack, const char *nt)
{
    Array<char *> copy = stack;
    for (int i = 0; i < copy.n; i++)
        if (!strcmp(copy[i], nt))
            return true;
    return false;
}

bool name_in(const char *name, const char *const *list, size_t n)
{
    bool found = false;
    for (size_t i = 0; i < n; i++)
        found = found || !strcmp(name, list[i]);
    return found;
}

bool is_always_node(const char *nt)
{
    return nt && name_in(nt, always_node.data(), always_node.size());
}

/* the nonterminal an alternative of NT passes on, or null */
char *single(const char *alternative, const char *nt, bool strict)
{
    Array<char *> t;
    split_words(alternative, &t);
    if (strict || is_always_node(nt)) {
        if (t.n == 1 && grammar.in_g(t[0]))
            return t[0];
        return nullptr;
    }
    Array<char *> required;
    for (int i = 0; i < t.n; i++)
        if (!ends_opt(t[i]))
            required.add() = t[i];
    if (!required.n) {
        for (int i = 0; i < t.n; i++) {
            char *b = base_of(t[i]);
            if (grammar.in_g(b))
                required.add() = b;
        }
    }
    if (required.n == 1 && grammar.in_g(required[0]))
        return required[0];
    return nullptr;
}

KSet member_kinds(const char *nt, Array<char *> &stack)
{
    int idx = grammar.gi(nt);
    if (idx >= 0 && grammar.memo_set[idx])
        return grammar.memo[idx];
    KSet out;
    if (in_stack(stack, nt))
        return out;
    int k = grammar.kind_of.get(nt);
    if (k >= 0)
        out.add(k);
    for (const TextPair &p : extra_members) {
        if (!strcmp(p.first, nt)) {
            int e = grammar.kind_by_name.get(p.second);
            if (e >= 0)
                out.add(e);
        }
    }
    if (idx >= 0) {
        Array<char *> alts = grammar.g[idx].alternatives;
        stack.add() = const_cast<char *>(nt);
        for (int i = 0; i < alts.n; i++) {
            char *s = single(alts[i], nt, false);
            if (s)
                out.unite(member_kinds(s, stack));
        }
        stack.n--;
    }
    if (!stack.n && idx >= 0) {
        grammar.memo.v[idx] = out;
        grammar.memo_set.v[idx] = 1;
    }
    return out;
}

KSet kinds_of(const char *nt)
{
    Array<char *> stack;
    return member_kinds(nt, stack);
}

bool transparent(const char *nt)
{
    return grammar.kind_of.get(nt) < 0 && kinds_of(nt).empty();
}

/* the nonterminals of the alternatives that make nodes, as the tree has them */
void symbols_of(const Array<char *> &alternatives, Array<char *> &stack,
                Array<Strs> *rows)
{
    Array<char *> alts = alternatives;
    for (int i = 0; i < alts.n; i++) {
        Strs row;
        Array<char *> words;
        split_words(alts[i], &words);
        for (int k = 0; k < words.n; k++) {
            char *b = base_of(words[k]);
            if (!grammar.in_g(b))
                continue;
            bool keep = grammar.kind_of.get(b) >= 0 || in_stack(stack, b);
            if (!keep) {
                KSet ks = kinds_of(b);
                keep = !ks.empty() && !transparent(b);
            }
            if (keep) {
                row.v.add() = b;
                continue;
            }
            stack.add() = b;
            Array<Strs> inner;
            symbols_of(grammar.at(b).alternatives, stack, &inner);
            stack.n--;
            for (int m = 0; m < inner.n; m++)
                for (int x = 0; x < inner[m].v.n; x++)
                    row.v.add() = inner[m].v[x];
        }
        rows->add() = row;
    }
}

bool derives_identifier(const char *nt, Array<char *> &stack)
{
    if (!strcmp(nt, "identifier"))
        return true;
    if (in_stack(stack, nt) || !grammar.in_g(nt))
        return false;
    Array<char *> alts = grammar.at(nt).alternatives;
    for (int i = 0; i < alts.n; i++) {
        Array<char *> words;
        split_words(alts[i], &words);
        Array<char *> t;
        for (int k = 0; k < words.n; k++)
            if (!ends_opt(words[k]))
                t.add() = words[k];
        if (t.n == 1 && !strcmp(t[0], "identifier"))
            return true;
        char *s = single(alts[i], nt, false);
        if (s) {
            stack.add() = const_cast<char *>(nt);
            bool r = derives_identifier(s, stack);
            stack.n--;
            if (r)
                return true;
        }
    }
    return false;
}

bool token_shape(const char *s) /* ^[a-z_][a-z0-9_-]*$ */
{
    if (!((*s >= 'a' && *s <= 'z') || *s == '_'))
        return false;
    for (s++; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') ||
              *s == '_' || *s == '-'))
            return false;
    return true;
}

bool derives_token(const char *nt, Array<char *> &stack)
{
    if (in_stack(stack, nt) || !grammar.in_g(nt))
        return !grammar.in_g(nt);
    Array<char *> alts = grammar.at(nt).alternatives;
    for (int i = 0; i < alts.n; i++) {
        Array<char *> words;
        split_words(alts[i], &words);
        Array<char *> t;
        for (int k = 0; k < words.n; k++)
            if (!ends_opt(words[k]))
                t.add() = words[k];
        if (t.n != 1)
            continue;
        if (!grammar.in_g(t[0])) {
            if (token_shape(t[0]))
                return true;
            continue;
        }
        stack.add() = const_cast<char *>(nt);
        bool r = derives_token(t[0], stack);
        stack.n--;
        if (r)
            return true;
    }
    return false;
}

bool derives_token_top(const char *nt)
{
    Array<char *> stack;
    return derives_token(nt, stack);
}

/* the token positions of an alternative that get an accessor */
void tokens_of(const char *alternative, Array<char *> *out)
{
    Array<char *> words;
    split_words(alternative, &words);
    for (int i = 0; i < words.n; i++) {
        char *b = base_of(words[i]);
        if (!strcmp(b, "string-literal")) {
            out->add() = vtest_suite::text_dup("string_literal");
        } else if (!strcmp(b, "identifier")) {
            out->add() = vtest_suite::text_dup("identifier");
        } else if (grammar.in_g(b)) {
            Array<char *> stack;
            if (derives_identifier(b, stack))
                out->add() = vtest_suite::text_dup("identifier");
        }
    }
}

Array<char *> sorted_copy(const Array<char *> &in)
{
    Array<char *> out = in;
    std::sort(out.v, out.v + out.n, string_less);
    return out;
}

Array<char *> own_alternatives(const char *nt)
{
    Array<char *> out;
    Array<char *> alts = grammar.at(nt).alternatives;
    for (int i = 0; i < alts.n; i++)
        if (!single(alts[i], nt, true))
            out.add() = alts[i];
    return sorted_copy(out);
}

/* the element of a list nonterminal, or null */
char *list_element(const char *nt)
{
    if (!grammar.in_g(nt))
        return nullptr;
    Array<char *> alts = grammar.at(nt).alternatives;
    Array<char *> singles;
    for (int i = 0; i < alts.n; i++) {
        char *s = single(alts[i], nt, false);
        if (s)
            singles.add() = s;
    }
    if (singles.n != 1)
        return nullptr;
    char *e = singles[0];
    char *a1 = vtest_suite::text_format("%s %s", nt, e);
    char *a2 = vtest_suite::text_format("%s , %s", nt, e);
    int rest = 0;
    bool within = true;
    for (int i = 0; i < alts.n; i++) {
        if (!strcmp(alts[i], e))
            continue;
        rest++;
        within = within && (!strcmp(alts[i], a1) || !strcmp(alts[i], a2));
    }
    if (rest && within)
        return e;
    return nullptr;
}

/* ---- the sources ---- */

char *read_text(Context &c, const char *relative)
{
    size_t length = 0;
    char *text = vtest_suite::file_text(c.path(relative), &length);
    if (!text)
        c.print("gen-syntax-views: cannot read %s", relative);
    return text;
}

/* the lines of TEXT that start with MACRO( and then a word: calls EACH with the rest of the line */
void macro_rows(const char *text, const char *macro, Array<char *> *rows)
{
    size_t ml = strlen(macro);
    for (const char *p = text; *p;) {
        const char *e = strchr(p, '\n');
        size_t n = strlen(p);
        if (e)
            n = static_cast<size_t>(e - p);
        if (n > ml + 1 && !strncmp(p, macro, ml) && p[ml] == '(')
            rows->add() = dup_n(p + ml + 1, n - ml - 1);
        if (!e)
            break;
        p = e + 1;
    }
}

/* NAME, "SPELLING" at the start of ROW: the spelling, or null (the regex \w+, "([^"]+)") */
char *row_spelling(const char *row, char **name)
{
    const char *p = row;
    if (!is_word(*p))
        return nullptr;
    while (is_word(*p))
        p++;
    if (name)
        *name = dup_n(row, static_cast<size_t>(p - row));
    if (strncmp(p, ", \"", 3))
        return nullptr;
    p += 3;
    const char *e = p;
    while (*e && *e != '"')
        e++;
    if (e == p || *e != '"')
        return nullptr;
    return dup_n(p, static_cast<size_t>(e - p));
}

struct Extra {
    char *type = nullptr;
    Array<char *> names;
};

/* type -> names declared in syntax.h's SyntaxExtra<type> */
void extras(const char *text, Array<Extra> *out)
{
    static constexpr const char *head = "template <>";
    for (const char *p = strstr(text, head); p; p = strstr(p + 1, head)) {
        const char *q = p + 11;
        while (is_space(*q))
            q++;
        if (strncmp(q, "struct SyntaxExtra<", 19))
            continue;
        q += 19;
        const char *w = q;
        while (is_word(*q))
            q++;
        if (q == w || *q != '>')
            continue;
        char *type = dup_n(w, static_cast<size_t>(q - w));
        q++;
        while (is_space(*q))
            q++;
        if (*q != ':')
            continue;
        q++;
        while (is_space(*q))
            q++;
        if (strncmp(q, "SyntaxExtraBase", 15))
            continue;
        q += 15;
        while (is_space(*q))
            q++;
        if (*q != '{')
            continue;
        q++;
        const char *end = strstr(q, "\n};");
        if (!end)
            continue;
        Extra &e = out->add();
        e.type = type;
        for (const char *r = q; r < end; r++) {
            if (*r != '(' || r == q || !is_word(r[-1]))
                continue;
            const char *s = r;
            while (s > q && is_word(s[-1]))
                s--;
            const char *t = r + 1;
            while (t < end && *t != '(' && *t != ')')
                t++;
            if (t < end && *t == ')' && !strncmp(t, ") const", 7))
                add_unique(&e.names, dup_n(s, static_cast<size_t>(r - s)));
        }
    }
}

const Extra *extra_of(const Array<Extra> &list, const char *type)
{
    Array<Extra> copy = list;
    for (int i = 0; i < copy.n; i++)
        if (!strcmp(copy[i].type, type))
            return &list.v[i];
    return nullptr;
}

bool extra_has(const Array<Extra> &list, const char *type, const char *name)
{
    const Extra *e = extra_of(list, type);
    return e && has(e->names, name);
}

struct TokenSpelling {
    char *spelling = nullptr;
    char *what = nullptr;
    char *enumerator = nullptr;
};

/* ---- the output ---- */

struct Slot {
    char *name = nullptr;
    int count = 0;
};

struct View {
    char *method = nullptr;
    char *type = nullptr;
    Array<char *> alternatives;
    Array<char *> slots;
    Array<Strs> patterns;
    Array<int> anchors;
};

struct TypeViews {
    char *type = nullptr;
    Array<View> views;
};

struct Sum {
    char *type = nullptr;
    Array<int> kinds; /* sorted by name */
    KSet set;
};

struct Accessor {
    char *name = nullptr;
    char *type = nullptr;
};

struct TypeAccessors {
    char *type = nullptr;
    Array<Accessor> accessors;
    Array<char *> tokens;
};

struct Binding {
    char *key = nullptr;
    char *value = nullptr;
};

bool kind_name_less(int a, int b)
{
    return strcmp(grammar.kinds[a].name, grammar.kinds[b].name) < 0;
}

Array<int> kinds_sorted_by_name(const KSet &s)
{
    Array<int> out;
    for (int i = 0; i < grammar.kinds.n; i++)
        if (s.has(i))
            out.add() = i;
    std::sort(out.v, out.v + out.n, kind_name_less);
    return out;
}

char *bits_inner(const KSet &s, int words)
{
    char *r = vtest_suite::text_dup("");
    for (int i = 0; i < words; i++) {
        const char *sep = ", ";
        if (!i)
            sep = "";
        r = vtest_suite::text_format(
            "%s%s0x%llxu", r, sep,
            static_cast<unsigned long long>(s.w[static_cast<size_t>(i)]));
    }
    return r;
}

char *bits_text(const KSet &s, int words)
{
    return vtest_suite::text_format("{%s}", bits_inner(s, words));
}

void w(Context &out, const char *text)
{
    out.print("%s", text);
}

VFORMAT(2, 3) void wf(Context &out, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    char *text = nullptr;
    if (vasprintf(&text, format, args) < 0)
        abort();
    va_end(args);
    out.print("%s", text);
    free(text);
}

int generate(Context &c);

Array<char *> kind_type;
Array<Sum> sums;
Array<Binding> nt_type; /* insertion order */
StrMap nt_type_index;
Array<Binding> lists; /* type -> element nonterminal */
Array<char *> types;
Array<Extra> extra;
Array<char *> extension_keywords;
Array<TokenSpelling> tables;

Sum *find_sum(const char *t)
{
    for (int i = 0; i < sums.n; i++)
        if (!strcmp(sums[i].type, t))
            return &sums.v[i];
    return nullptr;
}

const char *list_element_of_type(const char *t)
{
    for (int i = 0; i < lists.n; i++)
        if (!strcmp(lists[i].key, t))
            return lists[i].value;
    return nullptr;
}

const char *type_of_nt(const char *nt)
{
    int i = nt_type_index.get(nt);
    if (i < 0)
        return nullptr;
    return nt_type[i].value;
}

int run_syntax_views(Context &c)
{
    /* the grammar: the standard's, then the extensions' alternatives */
    const char *env = getenv("VCC_SPEC");
    char *spec_dir = nullptr;
    if (env && *env)
        spec_dir = vtest_suite::text_dup(env);
    else
        spec_dir = vtest_suite::text_format("%s/work/spec", c.root);
    Spec spec;
    spec.dir = vtest_suite::text_format("%s/cxx-spec", spec_dir);
    char *readme = vtest_suite::text_format("%s/README.md", spec.dir);
    if (access(readme, 0) != 0) {
        c.print("gen-syntax-views: no %s; src/scripts/fetch-testsuites.sh spec "
                "makes it",
                spec.dir);
        return 1;
    }
    load_spec(spec);
    for (int i = 0; i < spec.grammar.n; i++) {
        Production &p = spec.grammar.v[i];
        if (p.one_of)
            continue;
        Nonterminal &n = grammar.g.add();
        n.name = p.name;
        n.alternatives = p.alternatives;
        grammar.g_index.put(p.name, grammar.g.n - 1);
    }
    char *ext_text =
        read_text(c, "src/frontend/cplusplus/parser/ext/grammar.inc");
    if (!ext_text)
        return 1;
    Array<ExtRow> rows;
    extension_grammar(ext_text, &rows);
    for (int i = 0; i < rows.n; i++) {
        if (!rows[i].alternative || !*rows[i].alternative)
            continue;
        int idx = grammar.gi(rows[i].nonterminal);
        if (idx < 0) {
            Nonterminal &n = grammar.g.add();
            n.name = rows[i].nonterminal;
            grammar.g_index.put(n.name, grammar.g.n - 1);
            idx = grammar.g.n - 1;
        }
        add_unique(&grammar.g.v[idx].alternatives,
                   normalize(rows[i].alternative));
    }
    for (int i = 0; i < grammar.g.n; i++) {
        grammar.memo.add();
        grammar.memo_set.add() = 0;
    }
    char *kinds_text =
        read_text(c, "src/frontend/cplusplus/parser/syntax-kinds.inc");
    if (!kinds_text)
        return 1;
    {
        Array<char *> krows;
        macro_rows(kinds_text, "SYNTAX_NODE", &krows);
        for (int i = 0; i < krows.n; i++) {
            char *nt = row_spelling(krows[i], nullptr);
            if (!nt)
                continue;
            Kind &k = grammar.kinds.add();
            k.nt = nt;
            /* nt.strip('()').replace('-', '_') */
            size_t a = 0, z = strlen(nt);
            while (a < z && (nt[a] == '(' || nt[a] == ')'))
                a++;
            while (z > a && (nt[z - 1] == '(' || nt[z - 1] == ')'))
                z--;
            char *name = dup_n(nt + a, z - a);
            for (char *p = name; *p; p++)
                if (*p == '-')
                    *p = '_';
            k.name = name;
            grammar.kind_of.put(nt, grammar.kinds.n - 1);
            grammar.kind_by_name.put(name, grammar.kinds.n - 1);
        }
    }
    int nkinds = grammar.kinds.n;
    if (nkinds > static_cast<int>(kind_words) * 64) {
        c.print("gen-syntax-views: %d node kinds: raise kind_words", nkinds);
        return 1;
    }
    char *syntax_h = read_text(c, "src/include/frontend/cplusplus/syntax.h");
    if (!syntax_h)
        return 1;
    extras(syntax_h, &extra);
    char *extension_keywords_text = read_text(
        c, "src/frontend/cplusplus/parser/ext/extension-keywords.inc");
    char *operators_text =
        read_text(c, "src/frontend/cplusplus/lexer/operator-or-punctuator.inc");
    char *keywords_text =
        read_text(c, "src/frontend/cplusplus/parser/keywords.inc");
    if (!extension_keywords_text || !operators_text || !keywords_text)
        return 1;
    {
        Array<char *> r;
        macro_rows(extension_keywords_text, "EXTENSION_KEYWORD", &r);
        for (int i = 0; i < r.n; i++) {
            char *s = row_spelling(r[i], nullptr);
            if (s)
                add_unique(&extension_keywords, s);
        }
    }
    {
        Array<char *> r;
        macro_rows(operators_text, "PREPROCESSING_OP_OR_PUNC", &r);
        for (int i = 0; i < r.n; i++) {
            char *name = nullptr;
            char *s = row_spelling(r[i], &name);
            if (!s)
                continue;
            bool seen = false;
            for (int k = 0; k < tables.n; k++)
                seen = seen || !strcmp(tables[k].spelling, s);
            if (!seen) {
                TokenSpelling &t = tables.add();
                t.spelling = s;
                t.what = vtest_suite::text_dup("Punctuator");
                t.enumerator =
                    vtest_suite::text_format("PreprocessingOpOrPunc::%s", name);
            }
        }
        Array<char *> k;
        macro_rows(keywords_text, "STANDARD_KEYWORD", &k);
        for (int i = 0; i < k.n; i++) {
            char *name = nullptr;
            char *s = row_spelling(k[i], &name);
            if (!s)
                continue;
            bool seen = false;
            for (int m = 0; m < tables.n; m++)
                seen = seen || !strcmp(tables[m].spelling, s);
            if (!seen) {
                TokenSpelling &t = tables.add();
                t.spelling = s;
                t.what = vtest_suite::text_dup("Keyword");
                t.enumerator =
                    vtest_suite::text_format("StandardKeyword::%s", name);
            }
        }
    }

    /* the type of each node kind, and of each nonterminal with kinds */
    {
        Array<char *> missing;
        for (int i = 0; i < nkinds; i++) {
            const char *nt = grammar.kinds[i].nt;
            KSet ks;
            if (grammar.in_g(nt))
                ks = kinds_of(nt);
            else
                ks.add(i);
            const char *own = nullptr;
            for (const TextPair &p : own_names)
                if (!strcmp(p.first, grammar.kinds[i].name))
                    own = p.second;
            if (ks.count() > 1) {
                if (!own)
                    missing.add() = grammar.kinds[i].name;
                if (own)
                    kind_type.add() = vtest_suite::text_dup(own);
                else
                    kind_type.add() = grammar.kinds[i].name;
            } else {
                kind_type.add() = camel(grammar.kinds[i].name);
            }
        }
        if (missing.n) {
            char *list = vtest_suite::text_dup("");
            for (int i = 0; i < missing.n; i++) {
                const char *sep = " ";
                if (!i)
                    sep = "";
                list =
                    vtest_suite::text_format("%s%s%s", list, sep, missing[i]);
            }
            c.print("gen-syntax-views: sums with a node of their own, name "
                    "it in OWN: %s",
                    list);
            return 1;
        }
        for (const TextPair &p : own_names) {
            int k = grammar.kind_by_name.get(p.first);
            if (k < 0 || kinds_of(grammar.kinds[k].nt).count() < 2) {
                c.print("gen-syntax-views: OWN names %s, which is no sum",
                        p.first);
                return 1;
            }
        }
    }
    {
        Array<char *> names;
        for (int i = 0; i < grammar.g.n; i++)
            names.add() = grammar.g[i].name;
        std::sort(names.v, names.v + names.n, string_less);
        for (int i = 0; i < names.n; i++) {
            char *nt = names[i];
            KSet ks = kinds_of(nt);
            if (ks.empty())
                continue;
            if (ks.count() == 1) {
                int only = -1;
                for (int k = 0; k < nkinds; k++)
                    if (ks.has(k))
                        only = k;
                Binding &b = nt_type.add();
                b.key = nt;
                b.value = kind_type[only];
                nt_type_index.put(nt, nt_type.n - 1);
                continue;
            }
            char *t = camel(snake(nt));
            Binding &b = nt_type.add();
            b.key = nt;
            b.value = t;
            nt_type_index.put(nt, nt_type.n - 1);
            int slot = -1;
            for (int s = 0; s < sums.n; s++)
                if (!strcmp(sums[s].type, t))
                    slot = s;
            if (slot < 0) {
                sums.add().type = t;
                slot = sums.n - 1;
            }
            sums.v[slot].set = ks;
            sums.v[slot].kinds = kinds_sorted_by_name(ks);
            char *e = list_element(nt);
            if (e && grammar.in_g(e) && !kinds_of(e).empty() &&
                grammar.kind_of.get(nt) >= 0 &&
                !name_in(nt, not_lists.data(), not_lists.size())) {
                int l = -1;
                for (int m = 0; m < lists.n; m++)
                    if (!strcmp(lists[m].key, t))
                        l = m;
                if (l < 0) {
                    lists.add().key = t;
                    l = lists.n - 1;
                }
                lists.v[l].value = e;
            }
        }
        for (int i = 0; i < nkinds; i++) {
            if (nt_type_index.get(grammar.kinds[i].nt) < 0) {
                Binding &b = nt_type.add();
                b.key = grammar.kinds[i].nt;
                b.value = kind_type[i];
                nt_type_index.put(b.key, nt_type.n - 1);
            }
        }
    }
    for (int i = 0; i < nkinds; i++)
        add_unique(&types, kind_type[i]);
    for (int i = 0; i < sums.n; i++)
        add_unique(&types, sums[i].type);
    std::sort(types.v, types.v + types.n, string_less);
    {
        Array<char *> clash;
        for (int i = 0; i < sums.n; i++)
            for (int k = 0; k < nkinds; k++)
                if (!strcmp(kind_type[k], sums[i].type))
                    add_unique(&clash, sums[i].type);
        if (clash.n) {
            std::sort(clash.v, clash.v + clash.n, string_less);
            char *list = vtest_suite::text_dup("");
            for (int i = 0; i < clash.n; i++) {
                const char *sep = ", ";
                if (!i)
                    sep = "";
                list =
                    vtest_suite::text_format("%s%s'%s'", list, sep, clash[i]);
            }
            c.print("gen-syntax-views: a node view and a sum of one name: [%s]",
                    list);
            return 1;
        }
    }
    return generate(c);
}

KSet kinds_of_type(const char *t)
{
    Sum *s = find_sum(t);
    if (s)
        return s->set;
    KSet ks;
    for (int i = 0; i < grammar.kinds.n; i++)
        if (!strcmp(kind_type[i], t))
            ks.add(i);
    return ks;
}

char *py_repr(const char *s)
{
    char quote = '\'';
    if (strchr(s, '\'') && !strchr(s, '"'))
        quote = '"';
    return vtest_suite::text_format("%c%s%c", quote, s, quote);
}

struct NameBind {
    char *symbol = nullptr;
    Array<char *> values;
    bool list = false;
};

struct ViewRow {
    char *nt = nullptr;
    char *method = nullptr;
    Array<char *> alternatives;
    Array<NameBind> names;
};

bool view_row_less(const ViewRow &a, const ViewRow &b)
{
    int c = strcmp(a.nt, b.nt);
    if (c)
        return c < 0;
    return strcmp(a.method, b.method) < 0;
}

NameBind *name_for(Array<NameBind> &names, const char *symbol)
{
    for (int i = 0; i < names.n; i++)
        if (!strcmp(names[i].symbol, symbol))
            return &names.v[i];
    return nullptr;
}

bool is_punctuator_class(const char *b)
{
    return name_in(b, punctuator_classes.data(), punctuator_classes.size());
}

const TokenSpelling *table_for(const char *spelling)
{
    for (int i = 0; i < tables.n; i++)
        if (!strcmp(tables[i].spelling, spelling))
            return &tables.v[i];
    return nullptr;
}

/* node type -> its alternative views, from alternative_views: each pattern a list of C++
   SyntaxPatternItem initializers */
bool alternative_views_of(Context &c, Array<TypeViews> *out)
{
    Array<ViewRow> rows;
    for (const char *text : alternative_views) {
        Array<char *> fields;
        char *copy = vtest_suite::text_dup(text);
        for (char *rest = copy, *f = nullptr; (f = strsep(&rest, "\t"));)
            fields.add() = f;
        ViewRow &r = rows.add();
        r.nt = fields[0];
        r.method = fields[1];
        for (int i = 2; i < fields.n; i++) {
            char *f = fields[i];
            if (f[0] != '@') {
                r.alternatives.add() = f;
                continue;
            }
            char *eq = strrchr(f, '=');
            NameBind &nb = r.names.add();
            nb.symbol = dup_n(f + 1, static_cast<size_t>(eq - f - 1));
            char *value = eq + 1;
            size_t vl = strlen(value);
            if (vl && value[vl - 1] == '|') {
                nb.list = true;
                char *list = dup_n(value, vl - 1);
                for (char *rest = list, *v = nullptr; (v = strsep(&rest, "|"));)
                    nb.values.add() = v;
            } else {
                nb.values.add() = value;
            }
        }
    }
    std::sort(rows.v, rows.v + rows.n, view_row_less);
    for (int ri = 0; ri < rows.n; ri++) {
        ViewRow &row = rows.v[ri];
        int k = grammar.kind_of.get(row.nt);
        if (k < 0 || !grammar.in_g(row.nt)) {
            c.print("gen-syntax-views: ALTERNATIVES names %s, which makes "
                    "no node",
                    row.nt);
            return false;
        }
        char *t = kind_type[k];
        View view;
        Array<char *> alternatives = row.alternatives;
        for (int ai = 0; ai < alternatives.n; ai++) {
            char *a = alternatives[ai];
            bool beyond = a[0] == '+';
            while (*a == '+')
                a++;
            if (!beyond && !has(grammar.at(row.nt).alternatives, a)) {
                c.print("gen-syntax-views: %s has no alternative %s", row.nt,
                        py_repr(a));
                return false;
            }
            Strs items;
            Array<char *> seen_symbols;
            Array<int> seen_counts;
            Array<char *> words;
            split_words(a, &words);
            for (int si = 0; si < words.n; si++) {
                bool optional = ends_opt(words[si]);
                char *b = base_of(words[si]);
                NameBind *bound = name_for(row.names, b);
                int seen = 0;
                int seen_slot = -1;
                for (int m = 0; m < seen_symbols.n; m++)
                    if (!strcmp(seen_symbols[m], b))
                        seen_slot = m;
                if (seen_slot >= 0)
                    seen = seen_counts[seen_slot];
                char *slot_name = nullptr;
                if (bound) {
                    if (bound->list)
                        slot_name = bound->values[seen];
                    else
                        slot_name = bound->values[0];
                }
                if (seen_slot < 0) {
                    seen_symbols.add() = b;
                    seen_counts.add() = 1;
                } else {
                    seen_counts.v[seen_slot]++;
                }
                const char *what = nullptr;
                char *value = nullptr;
                const char *token = nullptr;
                char *accepts = nullptr;
                if (grammar.in_g(b)) {
                    KSet known;
                    for (const TextPair &p : known_children)
                        if (!strcmp(p.first, row.nt))
                            known.unite(kinds_of(p.second));
                    KSet own = kinds_of(b);
                    for (size_t x = 0; x < kind_words; x++)
                        known.w[x] &= ~own.w[x];
                    if (!own.empty() && !known.empty()) {
                        char *list = vtest_suite::text_dup("");
                        Array<int> ks = kinds_sorted_by_name(known);
                        for (int x = 0; x < ks.n; x++) {
                            const char *sep = " || ";
                            if (!x)
                                sep = "";
                            list = vtest_suite::text_format(
                                "%s%sk == SyntaxKind::%s", list, sep,
                                camel(grammar.kinds[ks[x]].name));
                        }
                        accepts = vtest_suite::text_format(
                            "*+[](SyntaxKind k) { return %s::accepts(k) || %s; "
                            "}",
                            type_of_nt(b), list);
                    } else if (!own.empty()) {
                        accepts = vtest_suite::text_format("%s::accepts",
                                                           type_of_nt(b));
                    } else if (!derives_token_top(b)) {
                        c.print("gen-syntax-views: %s in %s makes no node "
                                "of its own",
                                b, py_repr(a));
                        return false;
                    }
                    if (!slot_name)
                        slot_name = snake(b);
                    what = "Nonterminal";
                    value = vtest_suite::text_dup("0");
                    token = "false";
                    if (derives_token_top(b))
                        token = "true";
                } else if (is_punctuator_class(b)) {
                    what = "PunctuatorAny";
                    value = vtest_suite::text_dup("0");
                    token = "false";
                    if (!slot_name)
                        slot_name = snake(b);
                } else if (has(extension_keywords, b)) {
                    what = "AnyKeyword";
                    value = vtest_suite::text_dup("0");
                    token = "false";
                } else if (!strcmp(b, "identifier")) {
                    what = "Identifier";
                    value = vtest_suite::text_dup("0");
                    token = "false";
                } else if (!strcmp(b, "string-literal")) {
                    what = "StringLiteral";
                    value = vtest_suite::text_dup("0");
                    token = "false";
                } else if (table_for(b)) {
                    const TokenSpelling *ts = table_for(b);
                    what = ts->what;
                    value = vtest_suite::text_format("static_cast<uint8_t>(%s)",
                                                     ts->enumerator);
                    token = "false";
                } else {
                    c.print("gen-syntax-views: token %s of %s is no "
                            "punctuator or keyword",
                            py_repr(b), py_repr(a));
                    return false;
                }
                if (!strcmp(b, "identifier") || !strcmp(b, "string-literal") ||
                    is_punctuator_class(b) || has(extension_keywords, b))
                    accepts = nullptr;
                int slot = -1;
                if (slot_name) {
                    int at = -1;
                    for (int m = 0; m < view.slots.n; m++)
                        if (!strcmp(view.slots[m], slot_name))
                            at = m;
                    if (at < 0) {
                        view.slots.add() = slot_name;
                        at = view.slots.n - 1;
                    }
                    slot = at;
                }
                char *tail = vtest_suite::text_dup("");
                if (accepts)
                    tail = vtest_suite::text_format(", .accepts=%s", accepts);
                const char *opt = "false";
                if (optional)
                    opt = "true";
                items.v.add() = vtest_suite::text_format(
                    "{.what=SyntaxPatternItem::What::%s, .optional=%s, "
                    ".token=%s, "
                    ".value=%s, .slot=%d%s}",
                    what, opt, token, value, slot, tail);
            }
            view.patterns.add() = items;
            int anchor = -1;
            for (int i = 0; i < words.n; i++) {
                if (ends_opt(words[i]))
                    break;
                char *b = base_of(words[i]);
                if (!grammar.in_g(b) && strcmp(b, "identifier") &&
                    strcmp(b, "string-literal")) {
                    anchor = i;
                    break;
                }
            }
            view.anchors.add() = anchor;
            view.alternatives.add() = a;
        }
        view.method = row.method;
        view.type = vtest_suite::text_format("%s%s", t, camel(row.method));
        TypeViews *tv = nullptr;
        for (int i = 0; i < out->n; i++)
            if (!strcmp(out->v[i].type, t))
                tv = &out->v[i];
        if (!tv) {
            out->add().type = t;
            tv = &out->v[out->n - 1];
        }
        tv->views.add() = view;
    }
    return true;
}

void write_alternative_view(Context &o, const char *t, const View &v)
{
    View view = v;
    int n = view.slots.n;
    w(o, "");
    char *joined = vtest_suite::text_dup("");
    for (int i = 0; i < view.alternatives.n; i++) {
        const char *sep = "; ";
        if (!i)
            sep = "";
        joined = vtest_suite::text_format("%s%s%s", joined, sep,
                                          view.alternatives[i]);
    }
    wf(o, "/* %s::%s(): %s */", t, view.method, joined);
    wf(o, "struct %s : SyntaxAlternative<%d> {", view.type, n);
    wf(o, "    %s() = default;", view.type);
    wf(o, "    explicit %s(SyntaxRef n)", view.type);
    w(o, "    {");
    for (int i = 0; i < view.patterns.n; i++) {
        wf(o, "        static const SyntaxPatternItem a%d[] = {", i);
        for (int k = 0; k < view.patterns[i].v.n; k++)
            wf(o, "            %s,", view.patterns[i].v[k]);
        w(o, "        };");
    }
    char *list = vtest_suite::text_dup("");
    char *counts = vtest_suite::text_dup("");
    char *anchors = vtest_suite::text_dup("");
    for (int i = 0; i < view.patterns.n; i++) {
        const char *sep = ", ";
        if (!i)
            sep = "";
        list = vtest_suite::text_format("%s%sa%d", list, sep, i);
        counts = vtest_suite::text_format("%s%s%d", counts, sep,
                                          view.patterns[i].v.n);
        anchors =
            vtest_suite::text_format("%s%s%d", anchors, sep, view.anchors[i]);
    }
    wf(o,
       "        static const SyntaxPatternItem *const alternatives[] = {%s};",
       list);
    wf(o, "        static const uint32_t counts[] = {%s};", counts);
    wf(o, "        static const int8_t anchors[] = {%s};", anchors);
    wf(o, "        match(n, alternatives, counts, anchors, %d);",
       view.patterns.n);
    w(o, "    }");
    for (int i = 0; i < view.slots.n; i++) {
        wf(o, "    SyntaxElement %s() const", view.slots[i]);
        w(o, "    {");
        wf(o, "        return slots[%d];", i);
        w(o, "    }");
    }
    w(o, "};");
    w(o, "");
    wf(o, "inline %s %s::%s() const", view.type, t, view.method);
    w(o, "{");
    wf(o, "    return %s(*this);", view.type);
    w(o, "}");
}

struct OrderedNt {
    char *snake_name = nullptr;
    int index = 0;
};

bool ordered_nt_less(const OrderedNt &a, const OrderedNt &b)
{
    int c = strcmp(a.snake_name, b.snake_name);
    if (c)
        return c < 0;
    return a.index < b.index;
}

bool sum_less(const char *a, const char *b)
{
    Sum *x = find_sum(a);
    Sum *y = find_sum(b);
    if (x->kinds.n != y->kinds.n)
        return x->kinds.n < y->kinds.n;
    return strcmp(a, b) < 0;
}

TypeViews *views_for(Array<TypeViews> &table, const char *t)
{
    for (int i = 0; i < table.n; i++)
        if (!strcmp(table[i].type, t))
            return &table.v[i];
    return nullptr;
}

TypeAccessors *accessors_for(Array<TypeAccessors> &table, const char *t)
{
    for (int i = table.n - 1; i >= 0; i--)
        if (!strcmp(table[i].type, t))
            return &table.v[i];
    return nullptr;
}

int generate(Context &c)
{
    int nkinds = grammar.kinds.n;
    /* child accessors of each node kind */
    Array<TypeAccessors> accessor_table;
    for (int i = 0; i < nkinds; i++) {
        const char *nt = grammar.kinds[i].nt;
        char *t = kind_type[i];
        TypeAccessors ta;
        ta.type = t;
        if (!grammar.in_g(nt)) {
            accessor_table.add() = ta;
            continue;
        }
        KSet mk = kinds_of(nt);
        Array<char *> alternatives;
        if (mk.count() == 1)
            alternatives = sorted_copy(grammar.at(nt).alternatives);
        else
            alternatives = own_alternatives(nt);
        Array<Binding> symbols_seen;
        Array<KSet> symbol_kinds;
        Array<char *> repeated;
        Array<Strs> rows;
        Array<char *> stack;
        symbols_of(alternatives, stack, &rows);
        for (int r = 0; r < rows.n; r++) {
            Array<char *> seen;
            for (int x = 0; x < rows[r].v.n; x++) {
                char *b = rows[r].v[x];
                KSet ks = kinds_of(b);
                if (ks.empty())
                    continue;
                if (has(seen, b))
                    add_unique(&repeated, b);
                seen.add() = b;
                int at = -1;
                for (int m = 0; m < symbols_seen.n; m++)
                    if (!strcmp(symbols_seen[m].key, b))
                        at = m;
                if (at < 0) {
                    symbols_seen.add().key = b;
                    symbol_kinds.add() = ks;
                } else {
                    symbol_kinds.v[at] = ks;
                }
            }
        }
        Array<int> order;
        for (int m = 0; m < symbols_seen.n; m++)
            order.add() = m;
        for (int x = 1; x < order.n; x++) {
            int moving = order[x];
            int y = x;
            while (y > 0 && strcmp(symbols_seen[order[y - 1]].key,
                                   symbols_seen[moving].key) > 0) {
                order[y] = order[y - 1];
                y--;
            }
            order[y] = moving;
        }
        for (int oi = 0; oi < order.n; oi++) {
            int m = order[oi];
            const char *b = symbols_seen[m].key;
            if (has(repeated, b))
                continue;
            bool overlaps = false;
            for (int o = 0; o < symbols_seen.n; o++)
                overlaps = overlaps || (strcmp(symbols_seen[o].key, b) &&
                                        symbol_kinds[m].meets(symbol_kinds[o]));
            if (overlaps)
                continue;
            char *name = snake(b);
            if (extra_has(extra, t, name))
                continue;
            Accessor &a = ta.accessors.add();
            a.name = name;
            a.type = vtest_suite::text_dup(type_of_nt(b));
        }
        /* token accessors: a token kind at most once in each alternative */
        Array<Binding> counts;
        Array<int> count_values;
        for (int ai = 0; ai < alternatives.n; ai++) {
            Array<char *> row;
            tokens_of(alternatives[ai], &row);
            for (int x = 0; x < row.n; x++) {
                int n = 0;
                for (int y = 0; y < row.n; y++)
                    if (!strcmp(row[y], row[x]))
                        n++;
                int at = -1;
                for (int m = 0; m < counts.n; m++)
                    if (!strcmp(counts[m].key, row[x]))
                        at = m;
                if (at < 0) {
                    counts.add().key = row[x];
                    count_values.add() = n;
                } else if (n > count_values[at]) {
                    count_values.v[at] = n;
                }
            }
        }
        Array<int> corder;
        for (int m = 0; m < counts.n; m++)
            corder.add() = m;
        for (int x = 1; x < corder.n; x++) {
            int moving = corder[x];
            int y = x;
            while (y > 0 &&
                   strcmp(counts[corder[y - 1]].key, counts[moving].key) > 0) {
                corder[y] = corder[y - 1];
                y--;
            }
            corder[y] = moving;
        }
        for (int oi = 0; oi < corder.n; oi++) {
            int m = corder[oi];
            const char *tok = counts[m].key;
            if (count_values[m] != 1 || extra_has(extra, t, tok))
                continue;
            bool named = false;
            for (int x = 0; x < ta.accessors.n; x++)
                named = named || !strcmp(ta.accessors[x].name, tok);
            if (!named)
                ta.tokens.add() = vtest_suite::text_dup(tok);
        }
        accessor_table.add() = ta;
    }
    Array<TypeViews> alternative_table;
    if (!alternative_views_of(c, &alternative_table))
        return 1;
    Array<char *> alt_types;
    for (int i = 0; i < alternative_table.n; i++)
        alt_types.add() = alternative_table[i].type;
    std::sort(alt_types.v, alt_types.v + alt_types.n, string_less);
    Context o;
    int words = (nkinds + 63) / 64;
    w(o,
      "/* generated by vtest --gen syntax-views from parse/syntax-kinds.inc,");
    w(o, "   the standard's grammar (work/spec/cxx-spec) and ext/grammar.inc: "
         "do not edit */");
    w(o, "");
    w(o, "#ifdef SYNTAX_VIEWS_DECLARE");
    for (int i = 0; i < types.n; i++)
        wf(o, "struct %s;", types[i]);
    for (int i = 0; i < alt_types.n; i++) {
        TypeViews *tv = views_for(alternative_table, alt_types[i]);
        for (int k = 0; k < tv->views.n; k++)
            wf(o, "struct %s;", tv->views[k].type);
    }
    w(o, "/* a member of a sum, or a sum within it, converts to the sum */");
    {
        Array<char *> sum_names;
        for (int i = 0; i < sums.n; i++)
            sum_names.add() = sums[i].type;
        std::sort(sum_names.v, sum_names.v + sum_names.n, string_less);
        for (int i = 0; i < sum_names.n; i++) {
            Sum *s = find_sum(sum_names[i]);
            Array<char *> members;
            for (int k = 0; k < s->kinds.n; k++)
                if (strcmp(kind_type[s->kinds[k]], s->type))
                    add_unique(&members, kind_type[s->kinds[k]]);
            std::sort(members.v, members.v + members.n, string_less);
            Array<char *> subsums;
            for (int k = 0; k < sums.n; k++)
                if (strcmp(sums[k].type, s->type) &&
                    sums[k].set.subset_of(s->set))
                    subsums.add() = sums[k].type;
            std::sort(subsums.v, subsums.v + subsums.n, string_less);
            for (int k = 0; k < members.n; k++)
                wf(o,
                   "template <> inline constexpr bool syntax_converts<%s, %s> "
                   "= true;",
                   members[k], s->type);
            for (int k = 0; k < subsums.n; k++)
                wf(o,
                   "template <> inline constexpr bool syntax_converts<%s, %s> "
                   "= true;",
                   subsums[k], s->type);
        }
    }
    w(o, "#endif");
    w(o, "");
    /* nonterminals by their snake names, stably */
    Array<OrderedNt> nt_order;
    for (int i = 0; i < nt_type.n; i++) {
        OrderedNt &x = nt_order.add();
        x.snake_name = snake(nt_type[i].key);
        x.index = i;
    }
    std::sort(nt_order.v, nt_order.v + nt_order.n, ordered_nt_less);
    Array<int> kind_order;
    for (int i = 0; i < nkinds; i++)
        kind_order.add() = i;
    std::sort(kind_order.v, kind_order.v + kind_order.n, kind_name_less);
    w(o, "#ifdef SYNTAX_VIEWS_ACCESSORS");
    w(o, "/* SyntaxRef::name(): the node as that view, {} if it is not one */");
    {
        Array<char *> seen;
        for (int i = 0; i < nt_order.n; i++) {
            const char *t = nt_type[nt_order[i].index].value;
            char *name = nt_order[i].snake_name;
            if (has(seen, name))
                continue;
            seen.add() = name;
            wf(o, "%s %s() const;", t, name);
        }
        for (int i = 0; i < kind_order.n; i++) {
            const char *t = kind_type[kind_order[i]];
            char *name = type_to_name(t);
            if (has(seen, name) || find_sum(t))
                continue;
            seen.add() = name;
            wf(o, "%s %s() const;", t, name);
        }
    }
    w(o, "#endif");
    w(o, "");
    w(o, "#ifdef SYNTAX_VIEWS_DEFINE");
    for (int ti = 0; ti < types.n; ti++) {
        const char *t = types[ti];
        Sum *sum = find_sum(t);
        w(o, "");
        if (sum) {
            Array<char *> nts;
            for (int i = 0; i < nt_type.n; i++)
                if (!strcmp(nt_type[i].value, t))
                    nts.add() = nt_type[i].key;
            std::sort(nts.v, nts.v + nts.n, string_less);
            char *a = vtest_suite::text_dup("");
            for (int i = 0; i < nts.n; i++) {
                const char *sep = ", ";
                if (!i)
                    sep = "";
                a = vtest_suite::text_format("%s%s%s", a, sep, nts[i]);
            }
            char *b = vtest_suite::text_dup("");
            for (int i = 0; i < sum->kinds.n; i++) {
                const char *sep = ", ";
                if (!i)
                    sep = "";
                b = vtest_suite::text_format("%s%s%s", b, sep,
                                             grammar.kinds[sum->kinds[i]].name);
            }
            wf(o, "/* %s: one of %s */", a, b);
        } else {
            Array<int> ks = kinds_sorted_by_name(kinds_of_type(t));
            char *a = vtest_suite::text_dup("");
            for (int i = 0; i < ks.n; i++) {
                const char *sep = ", ";
                if (!i)
                    sep = "";
                a = vtest_suite::text_format("%s%s%s", a, sep,
                                             grammar.kinds[ks[i]].nt);
            }
            wf(o, "/* the %s node */", a);
        }
        wf(o, "struct %s : SyntaxExtra<%s> {", t, t);
        wf(o, "    using SyntaxExtra<%s>::SyntaxExtra;", t);
        if (!sum)
            wf(o, "    %s() = default;", t);
        w(o, "    /* a node of one of its kinds, as this view: the kind is "
             "checked */");
        wf(o, "    %s(const SyntaxRef &r,", t);
        w(o,
          "        std::source_location at = std::source_location::current())");
        wf(o, "        : SyntaxExtra<%s>(r)", t);
        w(o, "    {");
        w(o, "        narrow(!r || accepts(r.kind()), at);");
        w(o, "    }");
        wf(o, "    %s(const SyntaxElement &e,", t);
        w(o,
          "        std::source_location at = std::source_location::current())");
        wf(o, "        : SyntaxExtra<%s>(e)", t);
        w(o, "    {");
        w(o, "        narrow(!e.is_token() && (!e || accepts(e.kind())), at);");
        w(o, "    }");
        if (sum) {
            wf(o, "    %s() = default;", t);
            w(o, "    template <class V>");
            wf(o, "        requires syntax_converts<V, %s>", t);
            wf(o, "    %s(V v) : SyntaxExtra<%s>(v.index())", t, t);
            w(o, "    {");
            w(o, "    }");
        }
        w(o, "    static bool accepts(SyntaxKind k);");
        if (sum) {
            w(o, "    template <class F> decltype(auto) visit(F &&f) const;");
            w(o, "    template <class T, class... M>");
            w(o, "    decltype(auto) visit(T *self, M... members) const");
            w(o, "    {");
            w(o, "        return visit(Overloaded{bind_member(self, "
                 "members)...});");
            w(o, "    }");
        }
        const char *list_e = list_element_of_type(t);
        if (list_e)
            wf(o, "    SyntaxRange<%s> %s() const;", type_of_nt(list_e),
               plural(snake(list_e)));
        TypeAccessors *ta = accessors_for(accessor_table, t);
        if (ta) {
            for (int i = 0; i < ta->accessors.n; i++)
                wf(o, "    %s %s() const;", ta->accessors[i].type,
                   ta->accessors[i].name);
            for (int i = 0; i < ta->tokens.n; i++)
                wf(o, "    SyntaxElement %s() const;", ta->tokens[i]);
        }
        TypeViews *tv = views_for(alternative_table, t);
        if (tv) {
            for (int i = 0; i < tv->views.n; i++) {
                char *joined = vtest_suite::text_dup("");
                for (int k = 0; k < tv->views[i].alternatives.n; k++) {
                    const char *sep = "; ";
                    if (!k)
                        sep = "";
                    joined = vtest_suite::text_format(
                        "%s%s%s", joined, sep, tv->views[i].alternatives[k]);
                }
                wf(o, "    /* %s */", joined);
                wf(o, "    %s %s() const;", tv->views[i].type,
                   tv->views[i].method);
            }
        }
        w(o, "};");
    }
    w(o, "");
    /* definitions */
    for (int ti = 0; ti < types.n; ti++) {
        const char *t = types[ti];
        Sum *sum = find_sum(t);
        w(o, "");
        wf(o, "inline bool %s::accepts(SyntaxKind k)", t);
        w(o, "{");
        KSet ks = kinds_of_type(t);
        Array<int> sorted_kinds = kinds_sorted_by_name(ks);
        if (sorted_kinds.n == 1) {
            wf(o, "    return k == SyntaxKind::%s;",
               camel(grammar.kinds[sorted_kinds[0]].name));
        } else {
            wf(o, "    static const uint64_t kinds[] = {%s};",
               bits_inner(ks, words));
            w(o, "    return syntax_kind_in(k, kinds);");
        }
        w(o, "}");
        if (sum) {
            w(o, "");
            wf(o, "template <class F> decltype(auto) %s::visit(F &&f) const",
               t);
            w(o, "{");
            w(o, "    return syntax_visit(*this, f);");
            w(o, "}");
        }
        const char *list_e = list_element_of_type(t);
        if (list_e) {
            const char *et = type_of_nt(list_e);
            Sum *esum = find_sum(et);
            char *cond = vtest_suite::text_dup("");
            bool first = true;
            for (int i = 0; i < sum->kinds.n; i++) {
                int k = sum->kinds[i];
                if (!strcmp(kind_type[k], et))
                    continue;
                if (esum && esum->set.has(k))
                    continue;
                const char *sep = " || ";
                if (first)
                    sep = "";
                first = false;
                cond =
                    vtest_suite::text_format("%s%sis(SyntaxKind::%s)", cond,
                                             sep, camel(grammar.kinds[k].name));
            }
            w(o, "");
            wf(o, "inline SyntaxRange<%s> %s::%s() const", et, t,
               plural(snake(list_e)));
            w(o, "{");
            w(o, "    if (!*this)");
            w(o, "        return {};");
            wf(o, "    if (%s)", cond);
            w(o, "        return {children(), size()};");
            wf(o, "    return SyntaxRange<%s>(child());", et);
            w(o, "}");
        }
        TypeAccessors *ta = accessors_for(accessor_table, t);
        if (ta) {
            for (int i = 0; i < ta->accessors.n; i++) {
                w(o, "");
                wf(o, "inline %s %s::%s() const", ta->accessors[i].type, t,
                   ta->accessors[i].name);
                w(o, "{");
                wf(o, "    return first<%s>();", ta->accessors[i].type);
                w(o, "}");
            }
            for (int i = 0; i < ta->tokens.n; i++) {
                w(o, "");
                wf(o, "inline SyntaxElement %s::%s() const", t, ta->tokens[i]);
                w(o, "{");
                const char *kind = "Literal";
                if (!strcmp(ta->tokens[i], "identifier"))
                    kind = "Identifier";
                wf(o, "    return token_of_kind(TokenKind::%s);", kind);
                w(o, "}");
            }
        }
    }
    w(o, "");
    for (int i = 0; i < alt_types.n; i++) {
        TypeViews *tv = views_for(alternative_table, alt_types[i]);
        for (int k = 0; k < tv->views.n; k++)
            write_alternative_view(o, alt_types[i], tv->views[k]);
    }
    w(o, "/* the view of s's kind if that kind is a member of S, else s itself "
         "*/");
    w(o, "template <class S, class F> decltype(auto) syntax_visit(const S &s, "
         "F &f)");
    w(o, "{");
    w(o, "    if (!s)");
    w(o, "        return f(s);");
    w(o, "    switch (s.kind()) {");
    for (int k = 0; k < nkinds; k++) {
        wf(o, "    case SyntaxKind::%s:", camel(grammar.kinds[k].name));
        wf(o, "        if constexpr (syntax_converts<%s, S>)", kind_type[k]);
        Array<char *> within;
        for (int i = 0; i < sums.n; i++)
            if (sums[i].set.has(k) && strcmp(sums[i].type, kind_type[k]))
                within.add() = sums[i].type;
        std::sort(within.v, within.v + within.n, sum_less);
        char *list = vtest_suite::text_dup("");
        for (int i = 0; i < within.n; i++) {
            const char *sep = ", ";
            if (!i)
                sep = "";
            list = vtest_suite::text_format("%s%s%s", list, sep, within[i]);
        }
        wf(o, "            return syntax_call<%s>(f, %s(s.index()));", list,
           kind_type[k]);
        w(o, "        break;");
    }
    w(o, "    default:");
    w(o, "        break;");
    w(o, "    }");
    w(o, "    return f(s);");
    w(o, "}");
    w(o, "");
    {
        Array<char *> seen;
        for (int i = 0; i < nt_order.n; i++) {
            const char *t = nt_type[nt_order[i].index].value;
            char *name = nt_order[i].snake_name;
            if (has(seen, name))
                continue;
            seen.add() = name;
            w(o, "");
            wf(o, "inline %s SyntaxRef::%s() const", t, name);
            w(o, "{");
            wf(o, "    return as<%s>();", t);
            w(o, "}");
        }
        for (int i = 0; i < kind_order.n; i++) {
            const char *t = kind_type[kind_order[i]];
            char *name = type_to_name(t);
            if (has(seen, name) || find_sum(t))
                continue;
            seen.add() = name;
            w(o, "");
            wf(o, "inline %s SyntaxRef::%s() const", t, name);
            w(o, "{");
            wf(o, "    return as<%s>();", t);
            w(o, "}");
        }
    }
    w(o, "#endif");
    w(o, "");
    /* the conformance check's tables (dump/syntax.cpp) */
    w(o, "#ifdef SYNTAX_VIEWS_CONFORMANCE");
    w(o, "/* per node kind, the kinds its productions allow as a child node");
    w(o, "   ((unparsed) and (erroneous) anywhere) */");
    wf(o, "static constexpr EnumArray<SyntaxKind, uint64_t[%d]>", words);
    w(o, "    syntax_allowed_children = {{");
    for (int k = 0; k < nkinds; k++) {
        const char *nt = grammar.kinds[k].nt;
        KSet allowed;
        if (grammar.in_g(nt)) {
            int u = grammar.kind_by_name.get("unparsed");
            int e = grammar.kind_by_name.get("erroneous");
            if (u >= 0)
                allowed.add(u);
            if (e >= 0)
                allowed.add(e);
            Array<char *> alternatives = grammar.at(nt).alternatives;
            if (kinds_of(nt).count() > 1)
                alternatives = own_alternatives(nt);
            Array<Strs> rows;
            Array<char *> stack;
            symbols_of(alternatives, stack, &rows);
            for (int r = 0; r < rows.n; r++)
                for (int x = 0; x < rows[r].v.n; x++)
                    allowed.unite(kinds_of(rows[r].v[x]));
            for (const TextPair &p : known_children)
                if (!strcmp(p.first, nt))
                    allowed.unite(kinds_of(p.second));
        } else {
            for (int i = 0; i < nkinds; i++)
                allowed.add(i);
        }
        wf(o, "    %s, /* %s */", bits_text(allowed, words),
           grammar.kinds[k].name);
    }
    w(o, "}};");
    w(o,
      "/* the list kinds: a child of the same kind is a list not flattened */");
    {
        KSet list_kinds;
        for (int i = 0; i < nt_type.n; i++) {
            int k = grammar.kind_of.get(nt_type[i].key);
            if (k >= 0 && list_element_of_type(nt_type[i].value))
                list_kinds.add(k);
        }
        wf(o, "static const uint64_t syntax_list_kinds[%d] = %s;", words,
           bits_text(list_kinds, words));
    }
    w(o, "/* a node of a kind with alternative views: whether one of them "
         "reads it");
    w(o, "   (true for the other kinds) */");
    w(o, "static bool syntax_alternative_matches(SyntaxRef n)");
    w(o, "{");
    w(o, "    switch (n.kind()) {");
    for (int i = 0; i < alt_types.n; i++) {
        int k = -1;
        for (int m = 0; m < nkinds && k < 0; m++)
            if (!strcmp(kind_type[m], alt_types[i]))
                k = m;
        wf(o, "    case SyntaxKind::%s:", camel(grammar.kinds[k].name));
        TypeViews *tv = views_for(alternative_table, alt_types[i]);
        char *cond = vtest_suite::text_dup("");
        for (int v = 0; v < tv->views.n; v++) {
            const char *sep = " || ";
            if (!v)
                sep = "";
            cond = vtest_suite::text_format("%s%sstatic_cast<bool>(%s(n))",
                                            cond, sep, tv->views[v].type);
        }
        wf(o, "        return %s;", cond);
    }
    w(o, "    default:");
    w(o, "        return true;");
    w(o, "    }");
    w(o, "}");
    w(o, "#endif");
    char *target = c.path("src/include/frontend/cplusplus/syntax-views.inc");
    if (c.check) {
        size_t length = 0;
        char *current = vtest_suite::file_text(target, &length);
        if (!current || length != o.out_size ||
            memcmp(current, o.out, length)) {
            c.print("src/include/frontend/cplusplus/syntax-views.inc is out of "
                    "date: run vtest --gen syntax-views");
            return 1;
        }
        return 0;
    }
    FILE *f = fopen(target, "w");
    if (!f)
        return 2;
    fwrite(o.out, 1, o.out_size, f);
    fclose(f);
    return 0;
}

Check gen_syntax_views = {
    .name = "gen-syntax-views",
    .about = "syntax-views.inc: the typed views of the C++ syntax tree",
    .run = run_syntax_views,
    .in_all = false};
CheckRegistration gen_syntax_views_registration(&gen_syntax_views);

} // namespace

} // namespace vtest_check
