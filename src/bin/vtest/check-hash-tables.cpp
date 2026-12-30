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

constexpr std::array exceptions = {
    Exception{.path = "src/port/intern.cpp",
              .places = 2,
              .why = "the identifier table: lock-free, and grows meanwhile"},
    Exception{.path = "src/include/port/intern.h",
              .places = 1,
              .why = "a cache: a slot has the name met last"},
    Exception{.path = "src/frontend/cplusplus/c/replay.cpp",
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

void find(const char *text, const char *end, common::vector<size_t> *places)
{
    for (const char *p = text; p < end; p++)
        if ((*p == '=' && is_probe_step(text, p, end)) ||
            (*p == '[' && is_slot_of_hash(p, end)))
            places->push_back(static_cast<size_t>(p - text));
}

int run_hash_tables(Context &c)
{
    return refuse_code(
        c, {.name = "hash-tables",
            .source = "check-hash-tables.cpp",
            .header = "src/include/common/hash-table.h",
            .what = "written by hand",
            .instead = "use common/hash-table.h (unordered_map, unordered_set, "
                       "HashIndex)",
            .exceptions = common::vspan(exceptions.data(), exceptions.size()),
            .find = find});
}

Check hash_tables = {.name = "hash-tables",
                     .about = "no hash table but common/hash-table.h's",
                     .run = run_hash_tables};
CheckRegistration hash_tables_registration(&hash_tables);

} // namespace

} // namespace vtest_check
