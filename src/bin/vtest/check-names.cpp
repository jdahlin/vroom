/*
 * vtest --check type-names: types and enumerators are CamelCase (doc/STYLE.md), on the
 * text; the names that are not today are in src/scripts/type-names.baseline, `file name` per line, and
 * none may be added.  FILE... checks only those (the pre-commit hook); --bless rewrites the list.
 *
 * vtest --check cxx-nullptr: no nullptr in the C++ front end (Optional, CheckedSpan or "" instead);
 * it stays in the containers and where it names the null pointer type.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

/* ---- type-names ---- */

constexpr std::array<const char *, 4> skipped = {
    "src/test/", "src/headers/", "src/runtime/", "src/scripts/env/"};
constexpr std::array<const char *, 2> type_suffixes = {".cpp", ".h"};

/* names the language or the library looks up by their spelling */
constexpr std::array<const char *, 5> protocol = {
    "difference_type", "iterator_concept", "value_type", "native_handle_type",
    "type_"};
/* the standard library's, which a type of common/ that stands in for one of its has (doc/STYLE.md) */
constexpr std::array<const char *, 13> standard = {
    "vector",      "unordered_map", "unordered_set",  "hash",
    "equal_to",    "iterator",      "const_iterator", "key_type",
    "mapped_type", "size_type",     "allocator_type", "hasher",
    "key_equal"};

struct ProtocolOf {
    const char *path;
    const char *name;
};
/* port/thread.h names `type` and `decay` after the traits; `using type =` is a trait's; ssize_t is POSIX's */
constexpr std::array<ProtocolOf, 4> protocol_of = {{
    {.path = "src/include/host-windows/host/posix.h", .name = "ssize_t"},
    {.path = "src/include/port/thread.h", .name = "type"},
    {.path = "src/include/port/thread.h", .name = "decay"},
    {.path = "src/include/frontend/cplusplus/sema.h", .name = "type"},
}};

bool camel(const char *name, size_t length)
{
    if (!length || name[0] < 'A' || name[0] > 'Z')
        return false;
    bool all_letters_upper = true;
    for (size_t i = 0; i < length; i++) {
        char c = name[i];
        if (!is_word(c) || c == '_')
            return false;
        if (!(c >= 'A' && c <= 'Z'))
            all_letters_upper = false;
    }
    return !(length > 1 && all_letters_upper);
}

struct Name {
    char *file;
    char *name;
};

int compare_names(const Name &a, const Name &b)
{
    int c = strcmp(a.file, b.file);
    if (c)
        return c;
    return strcmp(a.name, b.name);
}

bool name_less(const Name &a, const Name &b)
{
    return compare_names(a, b) < 0;
}

struct Names {
    common::vector<Name> list;
    const char *file = nullptr;
    void note(const char *name, size_t length)
    {
        if (camel(name, length))
            return;
        for (const char *p : protocol)
            if (word_is(name, length, p))
                return;
        if (starts_with(file, "src/include/common/") ||
            ends_with(file, "/hash-table.h"))
            for (const char *p : standard)
                if (word_is(name, length, p))
                    return;
        for (const ProtocolOf &p : protocol_of)
            if (!strcmp(p.path, file) && word_is(name, length, p.name))
                return;
        Name &n = list.emplace_back();
        n.file = vtest_suite::text_dup(file);
        n.name = static_cast<char *>(malloc(length + 1));
        memcpy(n.name, name, length);
        n.name[length] = 0;
    }
};

bool at_word(const char *code, const char *p, const char *end, const char *word)
{
    size_t length = strlen(word);
    if (static_cast<size_t>(end - p) < length || memcmp(p, word, length))
        return false;
    if (p > code && is_word(p[-1]))
        return false;
    return p + length == end || !is_word(p[length]);
}

/* struct|class|union|enum [class|struct] [[attr]] NAME [final] [: bases] { */
bool definition_at(const char *p, const char *end, const char **name,
                   size_t *length, const char **stop)
{
    static constexpr std::array<const char *, 4> keywords = {"struct", "class",
                                                             "union", "enum"};
    for (const char *k : keywords) {
        size_t kl = strlen(k);
        if (static_cast<size_t>(end - p) < kl || memcmp(p, k, kl))
            continue;
        const char *q = p + kl;
        if (q >= end || !is_space(*q))
            continue;
        /* enum class|struct first, then plain enum (the regular expression's backtracking) */
        std::array<const char *, 2> starts = {q, nullptr};
        if (!strcmp(k, "enum")) {
            const char *r = skip_space(q, end);
            for (const char *w : {"class", "struct"}) {
                size_t wl = strlen(w);
                if (static_cast<size_t>(end - r) > wl && !memcmp(r, w, wl) &&
                    is_space(r[wl])) {
                    starts = {r + wl, q};
                    break;
                }
            }
        }
        for (const char *from : starts) {
            if (!from || from >= end || !is_space(*from))
                continue;
            const char *r = skip_space(from, end);
            if (end - r >= 2 && r[0] == '[' && r[1] == '[') {
                const char *close = r + 2;
                while (close < end && *close != ']')
                    close++;
                if (close + 1 < end && close[1] == ']')
                    r = skip_space(close + 2, end);
                else
                    continue;
            }
            const char *n = r;
            const char *ne = word_end(n, end);
            if (ne == n)
                continue;
            const char *t = skip_space(ne, end);
            if (end - t >= 5 && !memcmp(t, "final", 5)) {
                const char *after = skip_space(t + 5, end);
                /* `final` is taken only when the rest matches, else it is a name's end */
                if (after < end && (*after == '{' || *after == ':'))
                    t = after;
            }
            if (t < end && *t == ':' && !(t + 1 < end && t[1] == ':')) {
                t++;
                while (t < end && !strchr(";{()=", *t))
                    t++;
            }
            if (t < end && *t == '{') {
                *name = n;
                *length = static_cast<size_t>(ne - n);
                *stop = t + 1;
                return true;
            }
        }
    }
    return false;
}

/* the names in an enumerator-list: the first word of each top-level comma piece */
void enumerators_of(const char *body, size_t length, Names *found)
{
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i <= length; i++) {
        bool separator = false;
        if (i == length) {
            separator = depth == 0;
        } else if (body[i] == '(' || body[i] == '[') {
            depth++;
        } else if (body[i] == ')' || body[i] == ']') {
            depth--;
        } else if (body[i] == ',' && depth == 0) {
            separator = true;
        }
        if (!separator)
            continue;
        const char *end = body + i;
        const char *p = skip_space(body + start, end);
        if (p < end && (is_word(*p) && !(*p >= '0' && *p <= '9'))) {
            const char *word = p;
            p = word_end(p, end);
            auto word_length = static_cast<size_t>(p - word);
            p = skip_space(p, end);
            if (p == end || *p == '=' || *p == '[')
                found->note(word, word_length);
        }
        start = i + 1;
    }
}

void names_of(const SourceFile &f, Names *found)
{
    char *code = mask_code(f.text, f.size, ' ', 1, true);
    const char *end = code + f.size;
    found->file = f.path;
    /* definitions and enum bodies and aliases are three scans, as three findall calls */
    for (const char *p = code; p < end;) {
        const char *name = nullptr;
        const char *stop = nullptr;
        size_t length = 0;
        if ((p == code || !is_word(p[-1])) && is_word(*p) &&
            definition_at(p, end, &name, &length, &stop)) {
            found->note(name, length);
            p = stop;
        } else {
            p++;
        }
    }
    for (const char *p = code; p < end; p++) {
        if (!at_word(code, p, end, "using") || p + 5 >= end || !is_space(p[5]))
            continue;
        const char *name = skip_space(p + 5, end);
        const char *stop = word_end(name, end);
        const char *eq = skip_space(stop, end);
        if (stop > name && eq < end && *eq == '=')
            found->note(name, static_cast<size_t>(stop - name));
    }
    for (const char *p = code; p < end;) {
        if (!at_word(code, p, end, "enum")) {
            p++;
            continue;
        }
        const char *q = p + 4;
        while (q < end && !strchr(";{()=", *q))
            q++;
        const char *open = q;
        if (open >= end || *open != '{') {
            p += 4;
            continue;
        }
        const char *close = open + 1;
        while (close < end && *close != '{' && *close != '}')
            close++;
        if (close >= end || *close != '}') {
            p += 4;
            continue;
        }
        enumerators_of(open + 1, static_cast<size_t>(close - open - 1), found);
        p = close + 1;
    }
    free(code);
}

bool relative_path(const Context &c, const char *argument, char **out)
{
    const char *p = argument;
    size_t root_length = strlen(c.root);
    if (!strncmp(p, c.root, root_length) && p[root_length] == '/')
        p += root_length + 1;
    while (p[0] == '.' && p[1] == '/')
        p += 2;
    *out = vtest_suite::text_dup(p);
    return true;
}

int run_type_names(Context &c)
{
    Selection s{.suffixes = type_suffixes.data(),
                .suffix_count = type_suffixes.size(),
                .skips = skipped.data(),
                .skip_count = skipped.size()};
    Names found;
    bool only_some = !c.files.empty() && !c.bless;
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (!selected(s, f.path))
            continue;
        bool wanted = !only_some;
        for (int k = 0; k < std::ssize(c.files) && !wanted; k++) {
            char *relative = nullptr;
            relative_path(c, c.files[k], &relative);
            wanted = !strcmp(relative, f.path);
            free(relative);
        }
        if (wanted)
            names_of(f, &found);
    }
    std::sort(found.list.begin(), found.list.end(), name_less);
    int distinct = 0;
    for (int i = 0; i < std::ssize(found.list); i++)
        if (i == 0 || compare_names(found.list[i - 1], found.list[i]))
            found.list[distinct++] = found.list[i];
    found.list.resize(static_cast<size_t>(distinct));
    if (c.bless) {
        char *path = c.path("src/scripts/type-names.baseline");
        FILE *f = fopen(path, "w");
        free(path);
        if (!f)
            return 2;
        for (int i = 0; i < distinct; i++)
            fprintf(f, "%s %s\n", found.list[i].file, found.list[i].name);
        fclose(f);
        c.print("type-names: %d names listed", distinct);
        return 0;
    }
    common::vector<char *> known;
    baseline_read(c, "type-names", &known);
    int fresh = 0;
    for (int i = 0; i < distinct; i++) {
        char *key = vtest_suite::text_format("%s %s", found.list[i].file,
                                             found.list[i].name);
        bool listed = false;
        for (int k = 0; k < std::ssize(known) && !listed; k++)
            listed = !strcmp(known[k], key);
        free(key);
        if (listed)
            continue;
        c.print("%s: %s: a type or enumerator is CamelCase (FooBar, "
                "Foo::BazBoz)",
                found.list[i].file, found.list[i].name);
        fresh++;
    }
    c.print("type-names: %d not CamelCase, %d new", distinct, fresh);
    return verdict(fresh > 0);
}

/* ---- cxx-nullptr ---- */

constexpr std::array<const char *, 3> nullptr_allowed = {
    "src/include/frontend/cplusplus/owned.h",
    "src/include/frontend/cplusplus/stable-array.h",
    "src/include/frontend/cplusplus/optional.h"};
constexpr std::array<const char *, 3> nullptr_suffixes = {".cpp", ".h", ".inc"};

/* where a scan of a line starts: inside a block comment, or inside a raw string until CLOSING */
struct LineState {
    bool block = false;
    bool raw = false;
    std::array<char, 24> closing = {};
    size_t closing_length = 0;
};

bool is_alnum(char c)
{
    return is_word(c) && c != '_';
}

/* the index after the literal that opens at line[i], or -1 when the line ends inside it */
ptrdiff_t literal_end(const char *line, size_t n, size_t i)
{
    char quote = line[i];
    i++;
    while (i < n) {
        if (line[i] == '\\')
            i += 2;
        else if (line[i] == quote)
            return static_cast<ptrdiff_t>(i + 1);
        else
            i++;
    }
    return -1;
}

/* the ' at line[i] is inside a number (1'000, 0x1'F), not the start of a character literal */
bool digit_separator(const char *line, size_t i)
{
    size_t j = i;
    while (j > 0 && (is_alnum(line[j - 1]) || line[j - 1] == '_' ||
                     line[j - 1] == '\'' || line[j - 1] == '.'))
        j--;
    return j < i && line[j] >= '0' && line[j] <= '9';
}

/* the raw string opening at line[i] (R", u8R", LR", ...): its closing `)delim"` and the index
   after the opening `(` */
bool raw_open(const char *line, size_t n, size_t i, LineState *state,
              size_t *after)
{
    size_t j = i;
    while (j > 0 && is_word(line[j - 1]))
        j--;
    size_t prefix = i - j;
    bool known =
        word_is(line + j, prefix, "R") || word_is(line + j, prefix, "u8R") ||
        word_is(line + j, prefix, "uR") || word_is(line + j, prefix, "UR") ||
        word_is(line + j, prefix, "LR");
    if (!known)
        return false;
    size_t paren = i + 1;
    while (paren < n && line[paren] != '(')
        paren++;
    if (paren >= n || paren - (i + 1) > 16)
        return false;
    state->closing_length = 0;
    state->closing[state->closing_length++] = ')';
    for (size_t k = i + 1; k < paren; k++)
        state->closing[state->closing_length++] = line[k];
    state->closing[state->closing_length++] = '"';
    *after = paren + 1;
    return true;
}

const char *find_text(const char *line, size_t n, size_t from,
                      const char *needle, size_t needle_length)
{
    for (size_t i = from; i + needle_length <= n; i++)
        if (!memcmp(line + i, needle, needle_length))
            return line + i;
    return nullptr;
}

/* the line without comments and string or character literals; the state at its end */
size_t code_of(const char *line, size_t n, LineState *state, char *code)
{
    size_t out = 0;
    size_t i = 0;
    while (i < n) {
        if (state->raw) {
            const char *end = find_text(line, n, i, state->closing.data(),
                                        state->closing_length);
            if (!end)
                return out;
            i = static_cast<size_t>(end - line) + state->closing_length;
            state->raw = false;
            code[out++] = ' ';
        } else if (state->block) {
            const char *end = find_text(line, n, i, "*/", 2);
            if (!end)
                return out;
            state->block = false;
            i = static_cast<size_t>(end - line) + 2;
        } else if (i + 1 < n && line[i] == '/' && line[i + 1] == '*') {
            state->block = true;
            i += 2;
        } else if (i + 1 < n && line[i] == '/' && line[i + 1] == '/') {
            break;
        } else if (line[i] == '\'' && digit_separator(line, i)) {
            i++;
        } else if (line[i] == '"') {
            size_t after = 0;
            if (raw_open(line, n, i, state, &after)) {
                state->raw = true;
                i = after;
                continue;
            }
            ptrdiff_t end = literal_end(line, n, i);
            if (end < 0)
                break;
            code[out++] = ' ';
            i = static_cast<size_t>(end);
        } else if (line[i] == '\'') {
            ptrdiff_t end = literal_end(line, n, i);
            if (end < 0)
                break;
            code[out++] = ' ';
            i = static_cast<size_t>(end);
        } else {
            code[out++] = line[i++];
        }
    }
    return out;
}

/* `nullptr` that is not decltype(nullptr) or nullptr_t */
bool has_nullptr_use(const char *code, size_t n, char *scratch)
{
    size_t m = 0;
    for (size_t i = 0; i < n;) {
        if (n - i >= 17 && !memcmp(code + i, "decltype(nullptr)", 17)) {
            i += 17;
        } else if (n - i >= 9 && !memcmp(code + i, "nullptr_t", 9)) {
            i += 9;
        } else {
            scratch[m++] = code[i++];
        }
    }
    for (size_t i = 0; i + 7 <= m; i++) {
        if (memcmp(scratch + i, "nullptr", 7))
            continue;
        bool before = i == 0 || !is_word(scratch[i - 1]);
        bool after = i + 7 == m || !is_word(scratch[i + 7]);
        if (before && after)
            return true;
    }
    return false;
}

bool path_less(const SourceFile *a, const SourceFile *b)
{
    return strcmp(a->path, b->path) < 0;
}

int run_nullptr(Context &c)
{
    common::vector<const SourceFile *> files;
    Selection s{.prefix = "src/",
                .suffixes = nullptr_suffixes.data(),
                .suffix_count = nullptr_suffixes.size(),
                .skips = nullptr_allowed.data(),
                .skip_count = nullptr_allowed.size()};
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (selected(s, f.path) &&
            (starts_with(f.path, "src/frontend/cplusplus/") ||
             starts_with(f.path, "src/include/frontend/cplusplus/")))
            files.push_back(&f);
    }
    std::sort(files.begin(), files.end(), path_less);
    int found = 0;
    for (int i = 0; i < std::ssize(files); i++) {
        const SourceFile &f = *files[i];
        LineState state;
        char *code = static_cast<char *>(malloc(f.size + 1));
        char *scratch = static_cast<char *>(malloc(f.size + 1));
        int number = 0;
        const char *p = f.text;
        const char *end = f.text + f.size;
        while (p < end) {
            const char *newline = static_cast<const char *>(
                memchr(p, '\n', static_cast<size_t>(end - p)));
            const char *stop = end;
            if (newline)
                stop = newline + 1;
            auto n = static_cast<size_t>(stop - p);
            number++;
            size_t length = code_of(p, n, &state, code);
            if (has_nullptr_use(code, length, scratch)) {
                const char *first = skip_space(p, stop);
                const char *last = stop;
                while (last > first && is_space(last[-1]))
                    last--;
                c.print("%s:%d: %.*s", f.path, number,
                        static_cast<int>(last - first), first);
                found++;
            }
            p = stop;
        }
        free(code);
        free(scratch);
    }
    if (!found) {
        c.print("cxx-nullptr: 0");
        return 0;
    }
    c.print(
        "cxx-nullptr: %d lines with nullptr: use Optional, CheckedSpan or \"\"",
        found);
    return verdict(c.check);
}

Check type_names = {
    .name = "type-names",
    .about = "types and enumerators are CamelCase, none beyond the baseline",
    .run = run_type_names};
CheckRegistration type_names_registration(&type_names);
Check cxx_nullptr = {.name = "cxx-nullptr",
                     .about = "no nullptr in the C++ front end",
                     .run = run_nullptr};
CheckRegistration cxx_nullptr_registration(&cxx_nullptr);

} // namespace

} // namespace vtest_check
