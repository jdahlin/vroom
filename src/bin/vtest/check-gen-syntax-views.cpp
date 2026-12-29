/*
 * vtest --gen syntax-views [--check]: the C++ front end's typed views of the syntax tree, three
 * headers:
 *
 *   src/include/frontend/cplusplus/syntax-view-declarations.h   the views declared, which sum
 *       each converts to, and SyntaxRef's accessors (its base SyntaxRefViews); syntax.h includes it
 *   src/include/frontend/cplusplus/syntax-views.h               the views; syntax.h ends with it
 *   src/frontend/cplusplus/dump/syntax-conformance-tables.h     what -fcxx-dump=syntax-conformance
 *       checks a tree against
 *
 * from
 *
 *   src/include/frontend/cplusplus/syntax-kinds.h     the node kinds, by the nonterminal each is
 *   work/spec/cxx-spec/ (every .md)                   the standard's bnf blocks
 *   src/frontend/cplusplus/parser/ext/grammar.h       the extensions' productions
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
 * gen-syntax-views-data.h: choices of the parser the grammar does not say, each with its reason
 * in the C++ front end's documentation.  The standard's text is work/spec/cxx-spec ($VCC_SPEC).
 */
#include <algorithm>
#include <array>
#include <bit>
#include <stdarg.h>
#include <stdio.h>
#include <host/posix.h>
#include "common/hash-table.h"
#include "gen-syntax-views-data.h"
#include "spec-grammar.h"

namespace vtest_check
{

namespace
{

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
    common::vector<char *> alternatives;
};

struct Strs {
    common::vector<char *> v;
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

using StrMap = common::Owned<common::unordered_map<common::StringKey, int>>;

common::StringKey text_key(const char *text)
{
    return common::string_key(text, static_cast<uint32_t>(strlen(text)));
}
void put(StrMap &map, const char *key, int value)
{
    map.insert_or_assign(text_key(vtest_suite::text_dup(key)), value);
}
int get(const StrMap &map, const char *key) /* the value, or -1 */
{
    auto at = map.find(text_key(key));
    if (at == map.end())
        return -1;
    return at->second;
}

/* ---- the grammar ---- */

struct Grammar {
    common::vector<Nonterminal> g;
    StrMap g_index;
    common::vector<Kind> kinds;
    StrMap kind_of;      /* nonterminal -> kind index */
    StrMap kind_by_name; /* kind name -> index */
    common::vector<KSet> memo;
    common::vector<char> memo_set;

    int gi(const char *nt)
    {
        return get(g_index, nt);
    }
    bool in_g(const char *nt)
    {
        return gi(nt) >= 0;
    }
    Nonterminal &at(const char *nt)
    {
        return g[gi(nt)];
    }
};

Grammar grammar;

bool in_stack(const common::vector<char *> &stack, const char *nt)
{
    common::vector<char *> copy = stack;
    for (int i = 0; i < std::ssize(copy); i++)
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
    common::vector<char *> t;
    split_words(alternative, &t);
    if (strict || is_always_node(nt)) {
        if (std::ssize(t) == 1 && grammar.in_g(t[0]))
            return t[0];
        return nullptr;
    }
    common::vector<char *> required;
    for (int i = 0; i < std::ssize(t); i++)
        if (!ends_opt(t[i]))
            required.push_back(t[i]);
    if (required.empty()) {
        for (int i = 0; i < std::ssize(t); i++) {
            char *b = base_of(t[i]);
            if (grammar.in_g(b))
                required.push_back(b);
        }
    }
    if (std::ssize(required) == 1 && grammar.in_g(required[0]))
        return required[0];
    return nullptr;
}

KSet member_kinds(const char *nt, common::vector<char *> &stack)
{
    int idx = grammar.gi(nt);
    if (idx >= 0 && grammar.memo_set[idx])
        return grammar.memo[idx];
    KSet out;
    if (in_stack(stack, nt))
        return out;
    int k = get(grammar.kind_of, nt);
    if (k >= 0)
        out.add(k);
    for (const TextPair &p : extra_members) {
        if (!strcmp(p.first, nt)) {
            int e = get(grammar.kind_by_name, p.second);
            if (e >= 0)
                out.add(e);
        }
    }
    if (idx >= 0) {
        common::vector<char *> alts = grammar.g[idx].alternatives;
        stack.push_back(const_cast<char *>(nt));
        for (int i = 0; i < std::ssize(alts); i++) {
            char *s = single(alts[i], nt, false);
            if (s)
                out.unite(member_kinds(s, stack));
        }
        stack.pop_back();
    }
    if (stack.empty() && idx >= 0) {
        grammar.memo[idx] = out;
        grammar.memo_set[idx] = 1;
    }
    return out;
}

KSet kinds_of(const char *nt)
{
    common::vector<char *> stack;
    return member_kinds(nt, stack);
}

bool transparent(const char *nt)
{
    return get(grammar.kind_of, nt) < 0 && kinds_of(nt).empty();
}

/* the nonterminals of the alternatives that make nodes, as the tree has them */
void symbols_of(const common::vector<char *> &alternatives,
                common::vector<char *> &stack, common::vector<Strs> *rows)
{
    common::vector<char *> alts = alternatives;
    for (int i = 0; i < std::ssize(alts); i++) {
        Strs row;
        common::vector<char *> words;
        split_words(alts[i], &words);
        for (int k = 0; k < std::ssize(words); k++) {
            char *b = base_of(words[k]);
            if (!grammar.in_g(b))
                continue;
            bool keep = get(grammar.kind_of, b) >= 0 || in_stack(stack, b);
            if (!keep) {
                KSet ks = kinds_of(b);
                keep = !ks.empty() && !transparent(b);
            }
            if (keep) {
                row.v.push_back(b);
                continue;
            }
            stack.push_back(b);
            common::vector<Strs> inner;
            symbols_of(grammar.at(b).alternatives, stack, &inner);
            stack.pop_back();
            for (int m = 0; m < std::ssize(inner); m++)
                for (int x = 0; x < std::ssize(inner[m].v); x++)
                    row.v.push_back(inner[m].v[x]);
        }
        rows->push_back(row);
    }
}

bool derives_identifier(const char *nt, common::vector<char *> &stack)
{
    if (!strcmp(nt, "identifier"))
        return true;
    if (in_stack(stack, nt) || !grammar.in_g(nt))
        return false;
    common::vector<char *> alts = grammar.at(nt).alternatives;
    for (int i = 0; i < std::ssize(alts); i++) {
        common::vector<char *> words;
        split_words(alts[i], &words);
        common::vector<char *> t;
        for (int k = 0; k < std::ssize(words); k++)
            if (!ends_opt(words[k]))
                t.push_back(words[k]);
        if (std::ssize(t) == 1 && !strcmp(t[0], "identifier"))
            return true;
        char *s = single(alts[i], nt, false);
        if (s) {
            stack.push_back(const_cast<char *>(nt));
            bool r = derives_identifier(s, stack);
            stack.pop_back();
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

bool derives_token(const char *nt, common::vector<char *> &stack)
{
    if (in_stack(stack, nt) || !grammar.in_g(nt))
        return !grammar.in_g(nt);
    common::vector<char *> alts = grammar.at(nt).alternatives;
    for (int i = 0; i < std::ssize(alts); i++) {
        common::vector<char *> words;
        split_words(alts[i], &words);
        common::vector<char *> t;
        for (int k = 0; k < std::ssize(words); k++)
            if (!ends_opt(words[k]))
                t.push_back(words[k]);
        if (std::ssize(t) != 1)
            continue;
        if (!grammar.in_g(t[0])) {
            if (token_shape(t[0]))
                return true;
            continue;
        }
        stack.push_back(const_cast<char *>(nt));
        bool r = derives_token(t[0], stack);
        stack.pop_back();
        if (r)
            return true;
    }
    return false;
}

bool derives_token_top(const char *nt)
{
    common::vector<char *> stack;
    return derives_token(nt, stack);
}

/* the token positions of an alternative that get an accessor */
void tokens_of(const char *alternative, common::vector<char *> *out)
{
    common::vector<char *> words;
    split_words(alternative, &words);
    for (int i = 0; i < std::ssize(words); i++) {
        char *b = base_of(words[i]);
        if (!strcmp(b, "string-literal")) {
            out->push_back(vtest_suite::text_dup("string_literal"));
        } else if (!strcmp(b, "identifier")) {
            out->push_back(vtest_suite::text_dup("identifier"));
        } else if (grammar.in_g(b)) {
            common::vector<char *> stack;
            if (derives_identifier(b, stack))
                out->push_back(vtest_suite::text_dup("identifier"));
        }
    }
}

common::vector<char *> sorted_copy(const common::vector<char *> &in)
{
    common::vector<char *> out = in;
    std::sort(out.begin(), out.end(), string_less);
    return out;
}

common::vector<char *> own_alternatives(const char *nt)
{
    common::vector<char *> out;
    common::vector<char *> alts = grammar.at(nt).alternatives;
    for (int i = 0; i < std::ssize(alts); i++)
        if (!single(alts[i], nt, true))
            out.push_back(alts[i]);
    return sorted_copy(out);
}

/* the element of a list nonterminal, or null */
char *list_element(const char *nt)
{
    if (!grammar.in_g(nt))
        return nullptr;
    common::vector<char *> alts = grammar.at(nt).alternatives;
    common::vector<char *> singles;
    for (int i = 0; i < std::ssize(alts); i++) {
        char *s = single(alts[i], nt, false);
        if (s)
            singles.push_back(s);
    }
    if (std::ssize(singles) != 1)
        return nullptr;
    char *e = singles[0];
    char *a1 = vtest_suite::text_format("%s %s", nt, e);
    char *a2 = vtest_suite::text_format("%s , %s", nt, e);
    int rest = 0;
    bool within = true;
    for (int i = 0; i < std::ssize(alts); i++) {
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

/* the rows of a table of TEXT, the lines that start with PREFIX after their indentation
   ({.keyword = StandardKeyword::): each as NAME, "SPELLING", its enumerator and its FIELD
   (.spelling = "SPELLING") */
void table_rows(const char *text, const char *prefix, const char *field,
                common::vector<char *> *rows)
{
    size_t pl = strlen(prefix);
    char *field_start = vtest_suite::text_format(".%s = \"", field);
    for (const char *p = text; *p;) {
        const char *e = strchr(p, '\n');
        size_t n = strlen(p);
        if (e)
            n = static_cast<size_t>(e - p);
        const char *q = p;
        while (*q == ' ')
            q++;
        if (!strncmp(q, prefix, pl)) {
            const char *name = q + pl;
            const char *z = name;
            while (is_word(*z))
                z++;
            const char *spelling = strstr(z, field_start);
            if (spelling && spelling < p + n) {
                spelling += strlen(field_start) - 1;
                const char *close = strchr(spelling + 1, '"');
                rows->push_back(vtest_suite::text_format(
                    "%.*s, %.*s", static_cast<int>(z - name), name,
                    static_cast<int>(close + 1 - spelling), spelling));
            }
        }
        if (!e)
            break;
        p = e + 1;
    }
    free(field_start);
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
    common::vector<char *> names;
};

/* type -> names declared in syntax.h's SyntaxExtra<type> */
void extras(const char *text, common::vector<Extra> *out)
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
        Extra &e = out->emplace_back();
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

const Extra *extra_of(const common::vector<Extra> &list, const char *type)
{
    common::vector<Extra> copy = list;
    for (int i = 0; i < std::ssize(copy); i++)
        if (!strcmp(copy[i].type, type))
            return &list[i];
    return nullptr;
}

bool extra_has(const common::vector<Extra> &list, const char *type,
               const char *name)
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
    common::vector<char *> alternatives;
    common::vector<char *> slots;
    common::vector<Strs> patterns;
    common::vector<int> anchors;
};

struct TypeViews {
    char *type = nullptr;
    common::vector<View> views;
};

struct Sum {
    char *type = nullptr;
    common::vector<int> kinds; /* sorted by name */
    KSet set;
};

struct Accessor {
    char *name = nullptr;
    char *type = nullptr;
};

struct TypeAccessors {
    char *type = nullptr;
    common::vector<Accessor> accessors;
    common::vector<char *> tokens;
};

struct Binding {
    char *key = nullptr;
    char *value = nullptr;
};

bool kind_name_less(int a, int b)
{
    return strcmp(grammar.kinds[a].name, grammar.kinds[b].name) < 0;
}

common::vector<int> kinds_sorted_by_name(const KSet &s)
{
    common::vector<int> out;
    for (int i = 0; i < std::ssize(grammar.kinds); i++)
        if (s.has(i))
            out.push_back(i);
    std::sort(out.begin(), out.end(), kind_name_less);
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

common::vector<char *> kind_type;
common::vector<Sum> sums;
common::vector<Binding> nt_type; /* insertion order */
StrMap nt_type_index;
common::vector<Binding> lists; /* type -> element nonterminal */
common::vector<char *> types;
common::vector<Extra> extra;
common::vector<char *> extension_keywords;
common::vector<TokenSpelling> tables;

Sum *find_sum(const char *t)
{
    for (int i = 0; i < std::ssize(sums); i++)
        if (!strcmp(sums[i].type, t))
            return &sums[i];
    return nullptr;
}

const char *list_element_of_type(const char *t)
{
    for (int i = 0; i < std::ssize(lists); i++)
        if (!strcmp(lists[i].key, t))
            return lists[i].value;
    return nullptr;
}

const char *type_of_nt(const char *nt)
{
    int i = get(nt_type_index, nt);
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
    for (int i = 0; i < std::ssize(spec.grammar); i++) {
        Production &p = spec.grammar[i];
        if (p.one_of)
            continue;
        Nonterminal &n = grammar.g.emplace_back();
        n.name = p.name;
        n.alternatives = p.alternatives;
        put(grammar.g_index, p.name, static_cast<int>(grammar.g.size()) - 1);
    }
    char *ext_text =
        read_text(c, "src/frontend/cplusplus/parser/ext/grammar.h");
    if (!ext_text)
        return 1;
    common::vector<ExtRow> rows;
    extension_grammar(ext_text, &rows);
    for (int i = 0; i < std::ssize(rows); i++) {
        if (!rows[i].alternative || !*rows[i].alternative)
            continue;
        int idx = grammar.gi(rows[i].nonterminal);
        if (idx < 0) {
            Nonterminal &n = grammar.g.emplace_back();
            n.name = rows[i].nonterminal;
            put(grammar.g_index, n.name,
                static_cast<int>(grammar.g.size()) - 1);
            idx = static_cast<int>(grammar.g.size()) - 1;
        }
        add_unique(&grammar.g[idx].alternatives,
                   normalize(rows[i].alternative));
    }
    for (int i = 0; i < std::ssize(grammar.g); i++) {
        grammar.memo.emplace_back();
        grammar.memo_set.push_back(0);
    }
    char *kinds_text =
        read_text(c, "src/include/frontend/cplusplus/syntax-kinds.h");
    if (!kinds_text)
        return 1;
    {
        common::vector<char *> krows;
        table_rows(kinds_text, "{.kind = SyntaxKind::", "nonterminal", &krows);
        for (int i = 0; i < std::ssize(krows); i++) {
            char *nt = row_spelling(krows[i], nullptr);
            if (!nt)
                continue;
            Kind &k = grammar.kinds.emplace_back();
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
            put(grammar.kind_of, nt,
                static_cast<int>(grammar.kinds.size()) - 1);
            put(grammar.kind_by_name, name,
                static_cast<int>(grammar.kinds.size()) - 1);
        }
    }
    int nkinds = static_cast<int>(grammar.kinds.size());
    if (nkinds > static_cast<int>(kind_words) * 64) {
        c.print("gen-syntax-views: %d node kinds: raise kind_words", nkinds);
        return 1;
    }
    char *syntax_h = read_text(c, "src/include/frontend/cplusplus/syntax.h");
    if (!syntax_h)
        return 1;
    extras(syntax_h, &extra);
    char *extension_keywords_text =
        read_text(c, "src/frontend/cplusplus/parser/ext/extension-keywords.h");
    char *operators_text =
        read_text(c, "src/include/frontend/cplusplus/operator-or-punctuator.h");
    char *keywords_text =
        read_text(c, "src/include/frontend/cplusplus/keywords.h");
    if (!extension_keywords_text || !operators_text || !keywords_text)
        return 1;
    {
        common::vector<char *> r;
        table_rows(extension_keywords_text,
                   "{.keyword = ExtensionKeyword::", "spelling", &r);
        for (int i = 0; i < std::ssize(r); i++) {
            char *s = row_spelling(r[i], nullptr);
            if (s)
                add_unique(&extension_keywords, s);
        }
    }
    {
        common::vector<char *> r;
        table_rows(operators_text, "{.op = PreprocessingOpOrPunc::", "spelling",
                   &r);
        for (int i = 0; i < std::ssize(r); i++) {
            char *name = nullptr;
            char *s = row_spelling(r[i], &name);
            if (!s)
                continue;
            bool seen = false;
            for (int k = 0; k < std::ssize(tables); k++)
                seen = seen || !strcmp(tables[k].spelling, s);
            if (!seen) {
                TokenSpelling &t = tables.emplace_back();
                t.spelling = s;
                t.what = vtest_suite::text_dup("Punctuator");
                t.enumerator =
                    vtest_suite::text_format("PreprocessingOpOrPunc::%s", name);
            }
        }
        common::vector<char *> k;
        table_rows(keywords_text, "{.keyword = StandardKeyword::", "spelling",
                   &k);
        for (int i = 0; i < std::ssize(k); i++) {
            char *name = nullptr;
            char *s = row_spelling(k[i], &name);
            if (!s)
                continue;
            bool seen = false;
            for (int m = 0; m < std::ssize(tables); m++)
                seen = seen || !strcmp(tables[m].spelling, s);
            if (!seen) {
                TokenSpelling &t = tables.emplace_back();
                t.spelling = s;
                t.what = vtest_suite::text_dup("Keyword");
                t.enumerator =
                    vtest_suite::text_format("StandardKeyword::%s", name);
            }
        }
    }

    /* the type of each node kind, and of each nonterminal with kinds */
    {
        common::vector<char *> missing;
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
                    missing.push_back(grammar.kinds[i].name);
                if (own)
                    kind_type.push_back(vtest_suite::text_dup(own));
                else
                    kind_type.push_back(grammar.kinds[i].name);
            } else {
                kind_type.push_back(camel(grammar.kinds[i].name));
            }
        }
        if (!missing.empty()) {
            char *list = vtest_suite::text_dup("");
            for (int i = 0; i < std::ssize(missing); i++) {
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
            int k = get(grammar.kind_by_name, p.first);
            if (k < 0 || kinds_of(grammar.kinds[k].nt).count() < 2) {
                c.print("gen-syntax-views: OWN names %s, which is no sum",
                        p.first);
                return 1;
            }
        }
    }
    {
        common::vector<char *> names;
        for (int i = 0; i < std::ssize(grammar.g); i++)
            names.push_back(grammar.g[i].name);
        std::sort(names.begin(), names.end(), string_less);
        for (int i = 0; i < std::ssize(names); i++) {
            char *nt = names[i];
            KSet ks = kinds_of(nt);
            if (ks.empty())
                continue;
            if (ks.count() == 1) {
                int only = -1;
                for (int k = 0; k < nkinds; k++)
                    if (ks.has(k))
                        only = k;
                Binding &b = nt_type.emplace_back();
                b.key = nt;
                b.value = kind_type[only];
                put(nt_type_index, nt, static_cast<int>(nt_type.size()) - 1);
                continue;
            }
            char *t = camel(snake(nt));
            Binding &b = nt_type.emplace_back();
            b.key = nt;
            b.value = t;
            put(nt_type_index, nt, static_cast<int>(nt_type.size()) - 1);
            int slot = -1;
            for (int s = 0; s < std::ssize(sums); s++)
                if (!strcmp(sums[s].type, t))
                    slot = s;
            if (slot < 0) {
                sums.emplace_back().type = t;
                slot = static_cast<int>(sums.size()) - 1;
            }
            sums[slot].set = ks;
            sums[slot].kinds = kinds_sorted_by_name(ks);
            char *e = list_element(nt);
            if (e && grammar.in_g(e) && !kinds_of(e).empty() &&
                get(grammar.kind_of, nt) >= 0 &&
                !name_in(nt, not_lists.data(), not_lists.size())) {
                int l = -1;
                for (int m = 0; m < std::ssize(lists); m++)
                    if (!strcmp(lists[m].key, t))
                        l = m;
                if (l < 0) {
                    lists.emplace_back().key = t;
                    l = static_cast<int>(lists.size()) - 1;
                }
                lists[l].value = e;
            }
        }
        for (int i = 0; i < nkinds; i++) {
            if (get(nt_type_index, grammar.kinds[i].nt) < 0) {
                Binding &b = nt_type.emplace_back();
                b.key = grammar.kinds[i].nt;
                b.value = kind_type[i];
                put(nt_type_index, b.key, static_cast<int>(nt_type.size()) - 1);
            }
        }
    }
    for (int i = 0; i < nkinds; i++)
        add_unique(&types, kind_type[i]);
    for (int i = 0; i < std::ssize(sums); i++)
        add_unique(&types, sums[i].type);
    std::sort(types.begin(), types.end(), string_less);
    {
        common::vector<char *> clash;
        for (int i = 0; i < std::ssize(sums); i++)
            for (int k = 0; k < nkinds; k++)
                if (!strcmp(kind_type[k], sums[i].type))
                    add_unique(&clash, sums[i].type);
        if (!clash.empty()) {
            std::sort(clash.begin(), clash.end(), string_less);
            char *list = vtest_suite::text_dup("");
            for (int i = 0; i < std::ssize(clash); i++) {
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
    for (int i = 0; i < std::ssize(grammar.kinds); i++)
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
    common::vector<char *> values;
    bool list = false;
};

struct ViewRow {
    char *nt = nullptr;
    char *method = nullptr;
    common::vector<char *> alternatives;
    common::vector<NameBind> names;
};

bool view_row_less(const ViewRow &a, const ViewRow &b)
{
    int c = strcmp(a.nt, b.nt);
    if (c)
        return c < 0;
    return strcmp(a.method, b.method) < 0;
}

NameBind *name_for(common::vector<NameBind> &names, const char *symbol)
{
    for (int i = 0; i < std::ssize(names); i++)
        if (!strcmp(names[i].symbol, symbol))
            return &names[i];
    return nullptr;
}

bool is_punctuator_class(const char *b)
{
    return name_in(b, punctuator_classes.data(), punctuator_classes.size());
}

const TokenSpelling *table_for(const char *spelling)
{
    for (int i = 0; i < std::ssize(tables); i++)
        if (!strcmp(tables[i].spelling, spelling))
            return &tables[i];
    return nullptr;
}

/* node type -> its alternative views, from alternative_views: each pattern a list of C++
   SyntaxPatternItem initializers */
bool alternative_views_of(Context &c, common::vector<TypeViews> *out)
{
    common::vector<ViewRow> rows;
    for (const char *text : alternative_views) {
        common::vector<char *> fields;
        char *copy = vtest_suite::text_dup(text);
        for (char *rest = copy, *f = nullptr; (f = strsep(&rest, "\t"));)
            fields.push_back(f);
        ViewRow &r = rows.emplace_back();
        r.nt = fields[0];
        r.method = fields[1];
        for (int i = 2; i < std::ssize(fields); i++) {
            char *f = fields[i];
            if (f[0] != '@') {
                r.alternatives.push_back(f);
                continue;
            }
            char *eq = strrchr(f, '=');
            NameBind &nb = r.names.emplace_back();
            nb.symbol = dup_n(f + 1, static_cast<size_t>(eq - f - 1));
            char *value = eq + 1;
            size_t vl = strlen(value);
            if (vl && value[vl - 1] == '|') {
                nb.list = true;
                char *list = dup_n(value, vl - 1);
                for (char *rest = list, *v = nullptr; (v = strsep(&rest, "|"));)
                    nb.values.push_back(v);
            } else {
                nb.values.push_back(value);
            }
        }
    }
    std::sort(rows.begin(), rows.end(), view_row_less);
    for (int ri = 0; ri < std::ssize(rows); ri++) {
        ViewRow &row = rows[ri];
        int k = get(grammar.kind_of, row.nt);
        if (k < 0 || !grammar.in_g(row.nt)) {
            c.print("gen-syntax-views: ALTERNATIVES names %s, which makes "
                    "no node",
                    row.nt);
            return false;
        }
        char *t = kind_type[k];
        View view;
        common::vector<char *> alternatives = row.alternatives;
        for (int ai = 0; ai < std::ssize(alternatives); ai++) {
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
            common::vector<char *> seen_symbols;
            common::vector<int> seen_counts;
            common::vector<char *> words;
            split_words(a, &words);
            for (int si = 0; si < std::ssize(words); si++) {
                bool optional = ends_opt(words[si]);
                char *b = base_of(words[si]);
                NameBind *bound = name_for(row.names, b);
                int seen = 0;
                int seen_slot = -1;
                for (int m = 0; m < std::ssize(seen_symbols); m++)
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
                    seen_symbols.push_back(b);
                    seen_counts.push_back(1);
                } else {
                    seen_counts[seen_slot]++;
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
                        common::vector<int> ks = kinds_sorted_by_name(known);
                        for (int x = 0; x < std::ssize(ks); x++) {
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
                    for (int m = 0; m < std::ssize(view.slots); m++)
                        if (!strcmp(view.slots[m], slot_name))
                            at = m;
                    if (at < 0) {
                        view.slots.push_back(slot_name);
                        at = static_cast<int>(view.slots.size()) - 1;
                    }
                    slot = at;
                }
                char *tail = vtest_suite::text_dup("");
                if (accepts)
                    tail = vtest_suite::text_format(", .accepts=%s", accepts);
                const char *opt = "false";
                if (optional)
                    opt = "true";
                items.v.push_back(vtest_suite::text_format(
                    "{.what=SyntaxPatternItem::What::%s, .optional=%s, "
                    ".token=%s, "
                    ".value=%s, .slot=%d%s}",
                    what, opt, token, value, slot, tail));
            }
            view.patterns.push_back(items);
            int anchor = -1;
            for (int i = 0; i < std::ssize(words); i++) {
                if (ends_opt(words[i]))
                    break;
                char *b = base_of(words[i]);
                if (!grammar.in_g(b) && strcmp(b, "identifier") &&
                    strcmp(b, "string-literal")) {
                    anchor = i;
                    break;
                }
            }
            view.anchors.push_back(anchor);
            view.alternatives.push_back(a);
        }
        view.method = row.method;
        view.type = vtest_suite::text_format("%s%s", t, camel(row.method));
        TypeViews *tv = nullptr;
        for (int i = 0; i < std::ssize(*out); i++)
            if (!strcmp((*out)[i].type, t))
                tv = &(*out)[i];
        if (!tv) {
            out->emplace_back().type = t;
            tv = &out->back();
        }
        tv->views.push_back(view);
    }
    return true;
}

/* a generated header's start: what it is, its includes (null: none), the namespace opened */
void write_head(Context &o, const char *about, const char *includes)
{
    w(o, "/* generated by vtest --gen syntax-views from syntax-kinds.h, the "
         "standard's grammar");
    w(o, "   (work/spec/cxx-spec) and ext/grammar.h: do not edit */");
    wf(o, "/* %s */", about);
    w(o, "#pragma once");
    w(o, "");
    if (includes) {
        w(o, includes);
        w(o, "");
    }
    w(o, "namespace cplusplus");
    w(o, "{");
    w(o, "");
}

void write_tail(Context &o)
{
    w(o, "");
    w(o, "} // namespace cplusplus");
}

/* SyntaxRef::name(), declared in its base */
void write_accessor(Context &o, const char *type, const char *name)
{
    wf(o, "inline %s SyntaxRefViews::%s() const", type, name);
    w(o, "{");
    wf(o, "    return static_cast<const SyntaxRef &>(*this).as<%s>();", type);
    w(o, "}");
}

/* the header at RELATIVE is TEXT: written, or with --check compared */
int deliver(Context &c, const char *relative, Context &text)
{
    char *target = c.path(relative);
    if (c.check) {
        size_t length = 0;
        char *current = vtest_suite::file_text(target, &length);
        if (!current || length != text.out.n ||
            memcmp(current, text.out.p, length)) {
            c.print("%s is out of date: run vtest --gen syntax-views",
                    relative);
            return 1;
        }
        return 0;
    }
    FILE *f = fopen(target, "w");
    if (!f)
        return 2;
    fwrite(text.out.p, 1, text.out.n, f);
    fclose(f);
    return 0;
}

void write_alternative_view(Context &o, const char *t, const View &v)
{
    View view = v;
    int n = static_cast<int>(view.slots.size());
    w(o, "");
    char *joined = vtest_suite::text_dup("");
    for (int i = 0; i < std::ssize(view.alternatives); i++) {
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
    for (int i = 0; i < std::ssize(view.patterns); i++) {
        wf(o, "        static const std::array<SyntaxPatternItem, %d> a%d = {{",
           static_cast<int>(view.patterns[i].v.size()), i);
        for (int k = 0; k < std::ssize(view.patterns[i].v); k++)
            wf(o, "            %s,", view.patterns[i].v[k]);
        w(o, "        }};");
    }
    char *list = vtest_suite::text_dup("");
    char *counts = vtest_suite::text_dup("");
    char *anchors = vtest_suite::text_dup("");
    for (int i = 0; i < std::ssize(view.patterns); i++) {
        const char *sep = ", ";
        if (!i)
            sep = "";
        list = vtest_suite::text_format("%s%sa%d.data()", list, sep, i);
        counts = vtest_suite::text_format(
            "%s%s%d", counts, sep, static_cast<int>(view.patterns[i].v.size()));
        anchors =
            vtest_suite::text_format("%s%s%d", anchors, sep, view.anchors[i]);
    }
    int alternative_count = static_cast<int>(view.patterns.size());
    wf(o,
       "        static const std::array<const SyntaxPatternItem *, %d> "
       "alternatives = {%s};",
       alternative_count, list);
    wf(o, "        static const std::array<uint32_t, %d> counts = {%s};",
       alternative_count, counts);
    wf(o, "        static const std::array<int8_t, %d> anchors = {%s};",
       alternative_count, anchors);
    wf(o,
       "        match(n, alternatives.data(), counts.data(), anchors.data(), "
       "%d);",
       alternative_count);
    w(o, "    }");
    for (int i = 0; i < std::ssize(view.slots); i++) {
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
    if (std::ssize(x->kinds) != std::ssize(y->kinds))
        return std::ssize(x->kinds) < std::ssize(y->kinds);
    return strcmp(a, b) < 0;
}

TypeViews *views_for(common::vector<TypeViews> &table, const char *t)
{
    for (int i = 0; i < std::ssize(table); i++)
        if (!strcmp(table[i].type, t))
            return &table[i];
    return nullptr;
}

TypeAccessors *accessors_for(common::vector<TypeAccessors> &table,
                             const char *t)
{
    for (int i = static_cast<int>(table.size()) - 1; i >= 0; i--)
        if (!strcmp(table[i].type, t))
            return &table[i];
    return nullptr;
}

int generate(Context &c)
{
    int nkinds = static_cast<int>(grammar.kinds.size());
    /* child accessors of each node kind */
    common::vector<TypeAccessors> accessor_table;
    for (int i = 0; i < nkinds; i++) {
        const char *nt = grammar.kinds[i].nt;
        char *t = kind_type[i];
        TypeAccessors ta;
        ta.type = t;
        if (!grammar.in_g(nt)) {
            accessor_table.push_back(ta);
            continue;
        }
        KSet mk = kinds_of(nt);
        common::vector<char *> alternatives;
        if (mk.count() == 1)
            alternatives = sorted_copy(grammar.at(nt).alternatives);
        else
            alternatives = own_alternatives(nt);
        common::vector<Binding> symbols_seen;
        common::vector<KSet> symbol_kinds;
        common::vector<char *> repeated;
        common::vector<Strs> rows;
        common::vector<char *> stack;
        symbols_of(alternatives, stack, &rows);
        for (int r = 0; r < std::ssize(rows); r++) {
            common::vector<char *> seen;
            for (int x = 0; x < std::ssize(rows[r].v); x++) {
                char *b = rows[r].v[x];
                KSet ks = kinds_of(b);
                if (ks.empty())
                    continue;
                if (has(seen, b))
                    add_unique(&repeated, b);
                seen.push_back(b);
                int at = -1;
                for (int m = 0; m < std::ssize(symbols_seen); m++)
                    if (!strcmp(symbols_seen[m].key, b))
                        at = m;
                if (at < 0) {
                    symbols_seen.emplace_back().key = b;
                    symbol_kinds.push_back(ks);
                } else {
                    symbol_kinds[at] = ks;
                }
            }
        }
        common::vector<int> order;
        for (int m = 0; m < std::ssize(symbols_seen); m++)
            order.push_back(m);
        for (int x = 1; x < std::ssize(order); x++) {
            int moving = order[x];
            int y = x;
            while (y > 0 && strcmp(symbols_seen[order[y - 1]].key,
                                   symbols_seen[moving].key) > 0) {
                order[y] = order[y - 1];
                y--;
            }
            order[y] = moving;
        }
        for (int oi = 0; oi < std::ssize(order); oi++) {
            int m = order[oi];
            const char *b = symbols_seen[m].key;
            if (has(repeated, b))
                continue;
            bool overlaps = false;
            for (int o = 0; o < std::ssize(symbols_seen); o++)
                overlaps = overlaps || (strcmp(symbols_seen[o].key, b) &&
                                        symbol_kinds[m].meets(symbol_kinds[o]));
            if (overlaps)
                continue;
            char *name = snake(b);
            if (extra_has(extra, t, name))
                continue;
            Accessor &a = ta.accessors.emplace_back();
            a.name = name;
            a.type = vtest_suite::text_dup(type_of_nt(b));
        }
        /* token accessors: a token kind at most once in each alternative */
        common::vector<Binding> counts;
        common::vector<int> count_values;
        for (int ai = 0; ai < std::ssize(alternatives); ai++) {
            common::vector<char *> row;
            tokens_of(alternatives[ai], &row);
            for (int x = 0; x < std::ssize(row); x++) {
                int n = 0;
                for (int y = 0; y < std::ssize(row); y++)
                    if (!strcmp(row[y], row[x]))
                        n++;
                int at = -1;
                for (int m = 0; m < std::ssize(counts); m++)
                    if (!strcmp(counts[m].key, row[x]))
                        at = m;
                if (at < 0) {
                    counts.emplace_back().key = row[x];
                    count_values.push_back(n);
                } else if (n > count_values[at]) {
                    count_values[at] = n;
                }
            }
        }
        common::vector<int> corder;
        for (int m = 0; m < std::ssize(counts); m++)
            corder.push_back(m);
        for (int x = 1; x < std::ssize(corder); x++) {
            int moving = corder[x];
            int y = x;
            while (y > 0 &&
                   strcmp(counts[corder[y - 1]].key, counts[moving].key) > 0) {
                corder[y] = corder[y - 1];
                y--;
            }
            corder[y] = moving;
        }
        for (int oi = 0; oi < std::ssize(corder); oi++) {
            int m = corder[oi];
            const char *tok = counts[m].key;
            if (count_values[m] != 1 || extra_has(extra, t, tok))
                continue;
            bool named = false;
            for (int x = 0; x < std::ssize(ta.accessors); x++)
                named = named || !strcmp(ta.accessors[x].name, tok);
            if (!named)
                ta.tokens.push_back(vtest_suite::text_dup(tok));
        }
        accessor_table.push_back(ta);
    }
    common::vector<TypeViews> alternative_table;
    if (!alternative_views_of(c, &alternative_table))
        return 1;
    common::vector<char *> alt_types;
    for (int i = 0; i < std::ssize(alternative_table); i++)
        alt_types.push_back(alternative_table[i].type);
    std::sort(alt_types.begin(), alt_types.end(), string_less);
    int words = (nkinds + 63) / 64;
    /* syntax-view-declarations.h */
    Context declarations;
    write_head(declarations,
               "syntax-view-declarations.h: the views of the syntax tree "
               "declared (syntax-views.h\n"
               "   defines them), which sum each converts to, and SyntaxRef's "
               "accessors",
               nullptr);
    for (int i = 0; i < std::ssize(types); i++)
        wf(declarations, "struct %s;", types[i]);
    for (int i = 0; i < std::ssize(alt_types); i++) {
        TypeViews *tv = views_for(alternative_table, alt_types[i]);
        for (int k = 0; k < std::ssize(tv->views); k++)
            wf(declarations, "struct %s;", tv->views[k].type);
    }
    w(declarations, "");
    w(declarations, "/* whether a view of type From converts to the sum To */");
    w(declarations, "template <class From, class To> inline constexpr bool "
                    "syntax_converts = false;");
    w(declarations,
      "/* a member of a sum, or a sum within it, converts to the sum */");
    {
        common::vector<char *> sum_names;
        for (int i = 0; i < std::ssize(sums); i++)
            sum_names.push_back(sums[i].type);
        std::sort(sum_names.begin(), sum_names.end(), string_less);
        for (int i = 0; i < std::ssize(sum_names); i++) {
            Sum *s = find_sum(sum_names[i]);
            common::vector<char *> members;
            for (int k = 0; k < std::ssize(s->kinds); k++)
                if (strcmp(kind_type[s->kinds[k]], s->type))
                    add_unique(&members, kind_type[s->kinds[k]]);
            std::sort(members.begin(), members.end(), string_less);
            common::vector<char *> subsums;
            for (int k = 0; k < std::ssize(sums); k++)
                if (strcmp(sums[k].type, s->type) &&
                    sums[k].set.subset_of(s->set))
                    subsums.push_back(sums[k].type);
            std::sort(subsums.begin(), subsums.end(), string_less);
            for (int k = 0; k < std::ssize(members); k++)
                wf(declarations,
                   "template <> inline constexpr bool syntax_converts<%s, %s> "
                   "= true;",
                   members[k], s->type);
            for (int k = 0; k < std::ssize(subsums); k++)
                wf(declarations,
                   "template <> inline constexpr bool syntax_converts<%s, %s> "
                   "= true;",
                   subsums[k], s->type);
        }
    }
    w(declarations, "");
    /* nonterminals by their snake names, stably */
    common::vector<OrderedNt> nt_order;
    for (int i = 0; i < std::ssize(nt_type); i++) {
        OrderedNt &x = nt_order.emplace_back();
        x.snake_name = snake(nt_type[i].key);
        x.index = i;
    }
    std::sort(nt_order.begin(), nt_order.end(), ordered_nt_less);
    common::vector<int> kind_order;
    for (int i = 0; i < nkinds; i++)
        kind_order.push_back(i);
    std::sort(kind_order.begin(), kind_order.end(), kind_name_less);
    w(declarations,
      "/* SyntaxRef's base: SyntaxRef::name(), the node as that view, {} "
      "if it is not one */");
    w(declarations, "struct SyntaxRefViews {");
    {
        common::vector<char *> seen;
        for (int i = 0; i < std::ssize(nt_order); i++) {
            const char *t = nt_type[nt_order[i].index].value;
            char *name = nt_order[i].snake_name;
            if (has(seen, name))
                continue;
            seen.push_back(name);
            wf(declarations, "    %s %s() const;", t, name);
        }
        for (int i = 0; i < std::ssize(kind_order); i++) {
            const char *t = kind_type[kind_order[i]];
            char *name = type_to_name(t);
            if (has(seen, name) || find_sum(t))
                continue;
            seen.push_back(name);
            wf(declarations, "    %s %s() const;", t, name);
        }
    }
    w(declarations, "};");
    write_tail(declarations);
    /* syntax-views.h */
    Context o;
    write_head(o,
               "syntax-views.h: the views of the syntax tree; syntax.h ends "
               "with this header",
               "#include <array>\n\n#include \"frontend/cplusplus/syntax.h\"");
    for (int ti = 0; ti < std::ssize(types); ti++) {
        const char *t = types[ti];
        Sum *sum = find_sum(t);
        w(o, "");
        if (sum) {
            common::vector<char *> nts;
            for (int i = 0; i < std::ssize(nt_type); i++)
                if (!strcmp(nt_type[i].value, t))
                    nts.push_back(nt_type[i].key);
            std::sort(nts.begin(), nts.end(), string_less);
            char *a = vtest_suite::text_dup("");
            for (int i = 0; i < std::ssize(nts); i++) {
                const char *sep = ", ";
                if (!i)
                    sep = "";
                a = vtest_suite::text_format("%s%s%s", a, sep, nts[i]);
            }
            char *b = vtest_suite::text_dup("");
            for (int i = 0; i < std::ssize(sum->kinds); i++) {
                const char *sep = ", ";
                if (!i)
                    sep = "";
                b = vtest_suite::text_format("%s%s%s", b, sep,
                                             grammar.kinds[sum->kinds[i]].name);
            }
            wf(o, "/* %s: one of %s */", a, b);
        } else {
            common::vector<int> ks = kinds_sorted_by_name(kinds_of_type(t));
            char *a = vtest_suite::text_dup("");
            for (int i = 0; i < std::ssize(ks); i++) {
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
            for (int i = 0; i < std::ssize(ta->accessors); i++)
                wf(o, "    %s %s() const;", ta->accessors[i].type,
                   ta->accessors[i].name);
            for (int i = 0; i < std::ssize(ta->tokens); i++)
                wf(o, "    SyntaxElement %s() const;", ta->tokens[i]);
        }
        TypeViews *tv = views_for(alternative_table, t);
        if (tv) {
            for (int i = 0; i < std::ssize(tv->views); i++) {
                char *joined = vtest_suite::text_dup("");
                for (int k = 0; k < std::ssize(tv->views[i].alternatives);
                     k++) {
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
    for (int ti = 0; ti < std::ssize(types); ti++) {
        const char *t = types[ti];
        Sum *sum = find_sum(t);
        w(o, "");
        wf(o, "inline bool %s::accepts(SyntaxKind k)", t);
        w(o, "{");
        KSet ks = kinds_of_type(t);
        common::vector<int> sorted_kinds = kinds_sorted_by_name(ks);
        if (std::ssize(sorted_kinds) == 1) {
            wf(o, "    return k == SyntaxKind::%s;",
               camel(grammar.kinds[sorted_kinds[0]].name));
        } else {
            wf(o, "    static const std::array<uint64_t, %d> kinds = {%s};",
               words, bits_inner(ks, words));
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
            for (int i = 0; i < std::ssize(sum->kinds); i++) {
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
            for (int i = 0; i < std::ssize(ta->accessors); i++) {
                w(o, "");
                wf(o, "inline %s %s::%s() const", ta->accessors[i].type, t,
                   ta->accessors[i].name);
                w(o, "{");
                wf(o, "    return first<%s>();", ta->accessors[i].type);
                w(o, "}");
            }
            for (int i = 0; i < std::ssize(ta->tokens); i++) {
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
    for (int i = 0; i < std::ssize(alt_types); i++) {
        TypeViews *tv = views_for(alternative_table, alt_types[i]);
        for (int k = 0; k < std::ssize(tv->views); k++)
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
        common::vector<char *> within;
        for (int i = 0; i < std::ssize(sums); i++)
            if (sums[i].set.has(k) && strcmp(sums[i].type, kind_type[k]))
                within.push_back(sums[i].type);
        std::sort(within.begin(), within.end(), sum_less);
        char *list = vtest_suite::text_dup("");
        for (int i = 0; i < std::ssize(within); i++) {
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
        common::vector<char *> seen;
        for (int i = 0; i < std::ssize(nt_order); i++) {
            const char *t = nt_type[nt_order[i].index].value;
            char *name = nt_order[i].snake_name;
            if (has(seen, name))
                continue;
            seen.push_back(name);
            w(o, "");
            write_accessor(o, t, name);
        }
        for (int i = 0; i < std::ssize(kind_order); i++) {
            const char *t = kind_type[kind_order[i]];
            char *name = type_to_name(t);
            if (has(seen, name) || find_sum(t))
                continue;
            seen.push_back(name);
            w(o, "");
            write_accessor(o, t, name);
        }
    }
    write_tail(o);
    /* syntax-conformance-tables.h: the conformance check's tables
       (dump/syntax.cpp) */
    Context conformance;
    write_head(conformance,
               "syntax-conformance-tables.h: what "
               "-fcxx-dump=syntax-conformance checks a tree against",
               "/* (it is included after a module declaration: the file that "
               "includes it has\n   <array> and the syntax) */");
    w(conformance,
      "/* per node kind, the kinds its productions allow as a child node");
    w(conformance, "   ((unparsed) and (erroneous) anywhere) */");
    wf(conformance,
       "inline constexpr EnumArray<SyntaxKind, std::array<uint64_t, %d>>",
       words);
    w(conformance, "    syntax_allowed_children = {{");
    for (int k = 0; k < nkinds; k++) {
        const char *nt = grammar.kinds[k].nt;
        KSet allowed;
        if (grammar.in_g(nt)) {
            int u = get(grammar.kind_by_name, "unparsed");
            int e = get(grammar.kind_by_name, "erroneous");
            if (u >= 0)
                allowed.add(u);
            if (e >= 0)
                allowed.add(e);
            common::vector<char *> alternatives = grammar.at(nt).alternatives;
            if (kinds_of(nt).count() > 1)
                alternatives = own_alternatives(nt);
            common::vector<Strs> rows;
            common::vector<char *> stack;
            symbols_of(alternatives, stack, &rows);
            for (int r = 0; r < std::ssize(rows); r++)
                for (int x = 0; x < std::ssize(rows[r].v); x++)
                    allowed.unite(kinds_of(rows[r].v[x]));
            for (const TextPair &p : known_children)
                if (!strcmp(p.first, nt))
                    allowed.unite(kinds_of(p.second));
        } else {
            for (int i = 0; i < nkinds; i++)
                allowed.add(i);
        }
        wf(conformance, "    %s, /* %s */", bits_text(allowed, words),
           grammar.kinds[k].name);
    }
    w(conformance, "}};");
    w(conformance,
      "/* the list kinds: a child of the same kind is a list not flattened */");
    {
        KSet list_kinds;
        for (int i = 0; i < std::ssize(nt_type); i++) {
            int k = get(grammar.kind_of, nt_type[i].key);
            if (k >= 0 && list_element_of_type(nt_type[i].value))
                list_kinds.add(k);
        }
        wf(conformance,
           "inline constexpr std::array<uint64_t, %d> syntax_list_kinds = %s;",
           words, bits_text(list_kinds, words));
    }
    w(conformance,
      "/* a node of a kind with alternative views: whether one of them "
      "reads it");
    w(conformance, "   (true for the other kinds) */");
    w(conformance, "inline bool syntax_alternative_matches(SyntaxRef n)");
    w(conformance, "{");
    w(conformance, "    switch (n.kind()) {");
    for (int i = 0; i < std::ssize(alt_types); i++) {
        int k = -1;
        for (int m = 0; m < nkinds && k < 0; m++)
            if (!strcmp(kind_type[m], alt_types[i]))
                k = m;
        wf(conformance,
           "    case SyntaxKind::%s:", camel(grammar.kinds[k].name));
        TypeViews *tv = views_for(alternative_table, alt_types[i]);
        char *cond = vtest_suite::text_dup("");
        for (int v = 0; v < std::ssize(tv->views); v++) {
            const char *sep = " || ";
            if (!v)
                sep = "";
            cond = vtest_suite::text_format("%s%sstatic_cast<bool>(%s(n))",
                                            cond, sep, tv->views[v].type);
        }
        wf(conformance, "        return %s;", cond);
    }
    w(conformance, "    default:");
    w(conformance, "        return true;");
    w(conformance, "    }");
    w(conformance, "}");
    write_tail(conformance);
    int status = 0;
    status = std::max(
        status,
        deliver(c, "src/include/frontend/cplusplus/syntax-view-declarations.h",
                declarations));
    status = std::max(
        status, deliver(c, "src/include/frontend/cplusplus/syntax-views.h", o));
    status = std::max(
        status,
        deliver(c, "src/frontend/cplusplus/dump/syntax-conformance-tables.h",
                conformance));
    return status;
}

Check gen_syntax_views = {
    .name = "gen-syntax-views",
    .about = "syntax-views.h, syntax-view-declarations.h: the typed views of "
             "the C++ syntax tree",
    .run = run_syntax_views,
    .in_all = false};
CheckRegistration gen_syntax_views_registration(&gen_syntax_views);

} // namespace

} // namespace vtest_check
