/*
 * vtest --check hash-tables: the tree has one hash table, common/hash-table.h.
 *
 * On the text without comments and literals, what a table written by hand
 * has:
 *   - the step of a probe, `i = (i + 1) & mask`, whatever the names;
 *   - a slot or a bucket chosen by a hash, `slots[hash & mask]` or
 *     `table[h >> shift]`, the hash a name that is `h` or has `hash` in it.
 * A file that has to have one is in `exceptions`, with how many such places it
 * has and why: one more is refused, and so is a row that is out of date.
 */
#include <algorithm>
#include <array>
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Exception {
    const char *path;
    int places;
    const char *why;
};
constexpr std::array exceptions = {
    Exception{.path = "src/common/intern.cpp",
              .places = 2,
              .why = "the identifier table: lock-free, and grows meanwhile"},
    Exception{.path = "src/include/common/intern.h",
              .places = 1,
              .why = "a cache: a slot has the name met last"},
    Exception{.path = "src/frontend/c/replay.cpp",
              .places = 1,
              .why = "lock-free counters by key: they are written in place"},
    Exception{.path = "src/frontend/cplusplus/lexer/floating-point-literal.cpp",
              .places = 1,
              .why = "a cache: a slot has the literal met last"},
    Exception{.path = "src/frontend/lex/lex.cpp",
              .places = 1,
              .why =
                  "the files' chains: a stale file is hidden by a newer one"},
    Exception{.path = "src/frontend/pp/dircache.cpp",
              .places = 1,
              .why = "the directories' chains, as the files'"},
    Exception{.path = "src/frontend/pp/header-cache-store.cpp",
              .places = 1,
              .why = "a cache: a slot has the chunk met last"},
    Exception{.path = "src/frontend/pp/include.cpp",
              .places = 2,
              .why = "lock-free, and an answer of an older epoch is replaced"},
    Exception{.path = "src/ld/global-symbols.cpp",
              .places = 2,
              .why = "lock-free, and gives each name the next dense id"},
};

constexpr std::array<const char *, 5> skipped = {
    "src/test/", "src/headers/", "src/runtime/", "src/third_party/",
    "src/include/common/hash-table.h"};
constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};

/* code being read */
struct Reader {
    const char *at, *end;
    bool take(char c)
    {
        at = skip_space(at, end);
        if (at == end || *at != c)
            return false;
        at++;
        return true;
    }
    /* the word there, its length 0 if there is none */
    size_t word(const char **start)
    {
        at = skip_space(at, end);
        *start = at;
        at = word_end(at, end);
        return static_cast<size_t>(at - *start);
    }
};

/* `name = (name + 1) &` with the `=` at p; `& ~` rounds up, `&&` is a condition */
bool is_probe_step(const char *text, const char *p, const char *end)
{
    const char *last = p;
    while (last > text && is_space(last[-1]))
        last--;
    const char *name = last;
    while (name > text && is_word(name[-1]))
        name--;
    auto length = static_cast<size_t>(last - name);
    Reader r = {.at = p + 1, .end = end};
    const char *stepped = nullptr;
    if (!length || !r.take('('))
        return false;
    if (r.word(&stepped) != length || memcmp(stepped, name, length) != 0)
        return false;
    const char *one = nullptr;
    if (!r.take('+'))
        return false;
    size_t digits = r.word(&one);
    if (!word_is(one, digits, "1") || !r.take(')'))
        return false;
    return r.take('&') && !r.take('&') && !r.take('~');
}

/* `[hash &` or `[h >>` with the `[` at p; not `& 15`, a digit's */
bool is_slot_of_hash(const char *p, const char *end)
{
    constexpr const char *hash = "hash";
    Reader r = {.at = p + 1, .end = end};
    const char *name = nullptr;
    size_t length = r.word(&name);
    const char *stop = name + length;
    if (!word_is(name, length, "h") &&
        std::search(name, stop, hash, hash + strlen(hash)) == stop)
        return false;
    if (r.take('>'))
        return r.take('>');
    if (!r.take('&'))
        return false;
    r.at = skip_space(r.at, end);
    return r.at == end || *r.at < '0' || *r.at > '9';
}

const Exception *exception_of(const char *path)
{
    for (const Exception &e : exceptions)
        if (!strcmp(e.path, path))
            return &e;
    return nullptr;
}

void print_line(Context &c, const SourceFile &f, size_t position, int line)
{
    const char *first = f.text + position, *last = first;
    while (first > f.text && first[-1] != '\n')
        first--;
    while (*last && *last != '\n')
        last++;
    first = skip_space(first, last);
    c.print("%s:%d: %.*s", f.path, line, static_cast<int>(last - first), first);
}

int run_hash_tables(Context &c)
{
    Selection s{.prefix = "src/",
                .suffixes = suffixes.data(),
                .suffix_count = suffixes.size(),
                .skips = skipped.data(),
                .skip_count = skipped.size()};
    int found = 0;
    bool outdated = false;
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (!selected(s, f.path))
            continue;
        common::vector<size_t> places;
        char *code = mask_code(f.text, f.size, ' ', 1, false);
        const char *end = code + f.size;
        for (const char *p = code; p < end; p++)
            if ((*p == '=' && is_probe_step(code, p, end)) ||
                (*p == '[' && is_slot_of_hash(p, end)))
                places.push_back(static_cast<size_t>(p - code));
        free(code);
        int allowed = 0;
        if (const Exception *e = exception_of(f.path))
            allowed = e->places;
        if (std::ssize(places) == allowed)
            continue;
        if (std::ssize(places) < allowed) {
            c.print("%s: %d places, its row in check-hash-tables.cpp says %d",
                    f.path, static_cast<int>(places.size()), allowed);
            outdated = true;
            continue;
        }
        LineCounter lines = {.text = f.text};
        for (int k = 0; k < std::ssize(places); k++)
            print_line(c, f, places[k], lines.at(places[k]));
        found += static_cast<int>(places.size()) - allowed;
    }
    const char *instead = "";
    if (found)
        instead = ": use common/hash-table.h (unordered_map, unordered_set, "
                  "HashIndex)";
    c.print("hash-tables: %d written by hand%s", found, instead);
    return verdict(found || outdated);
}

Check hash_tables = {.name = "hash-tables",
                     .about = "no hash table but common/hash-table.h's",
                     .run = run_hash_tables};
CheckRegistration hash_tables_registration(&hash_tables);

} // namespace

} // namespace vtest_check
