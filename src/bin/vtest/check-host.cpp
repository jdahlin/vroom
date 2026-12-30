/*
 * vtest --check host-portability: what keeps vcc's own sources buildable by MSVC
 * (doc/PLAN-msvc-host.md), as text rules over src/ (the AST rules are the custom-win-* checks of
 * .clang-tidy).  Host-specific code lives in src/include/host-posix and host-windows, port/ and
 * platform/; everything else is written against the neutral names.
 *
 *   vtest --check host-portability            findings per rule
 *   vtest --check host-portability --check    fail on a rule marked enforced
 *   vtest --check host-portability -v         every finding
 *
 * A rule is enforced once its count is zero; fixing the last finding of a pending rule turns it
 * on in the same commit.  A rule is a hand-written matcher at one text position; one pass over a
 * file's text (comments and literals blanked) offers each position to the rules.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 9> skipped = {
    "src/include/frontend/lex/keywords.h",
    "src/frontend/cplusplus/c/token.cpp",
    "src/frontend/cplusplus/c/declaration-specifiers.cpp",
    "src/test/",
    "src/headers/",
    "src/runtime/",
    "src/tools/",
    "src/include/host-posix/",
    "src/include/host-windows/"};
/* may name the host */
constexpr std::array<const char *, 4> hostish = {
    "src/port/", "src/include/port/", "src/platform/", "src/arch/"};
constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};

enum class Rule : int {
    GnuAttribute,
    DeclspecOrMsKeyword,
    Int128,
    Typeof,
    ThreadKeyword,
    InlineAsm,
    CaseRange,
    ArrayDesignator,
    Elvis,
    ExtensionKeyword,
    PragmaGnu,
    PosixHeader,
    HostMacro,
    LongSize,
    PrintfLong,
    HardcodedPath,
    PathSeparator,
    GetenvHome,
    Alloca,
    FlexibleArray,
    RestrictGnu,
    BuiltinExpectEtc,
    VlaSizeofFlex,
    PosixNameWithoutPort,
    Count
};
constexpr int rule_count = static_cast<int>(Rule::Count);

struct RuleInfo {
    const char *name;
    bool everywhere; /* applies in the host-ish directories too */
    bool enforced;
    const char *why;
};

constexpr std::array<RuleInfo, rule_count> rules = {{
    {.name = "gnu-attribute",
     .everywhere = true,
     .enforced = true,
     .why = "use the V* macros of common/attributes.h or [[...]]"},
    {.name = "declspec-or-ms-keyword",
     .everywhere = false,
     .enforced = false,
     .why = "the host headers own MSVC spellings"},
    {.name = "int128",
     .everywhere = true,
     .enforced = false,
     .why = "common::Int128 / UInt128 (common/int128.h)"},
    {.name = "typeof",
     .everywhere = true,
     .enforced = false,
     .why = "decltype"},
    {.name = "thread-keyword",
     .everywhere = true,
     .enforced = false,
     .why = "thread_local"},
    {.name = "inline-asm",
     .everywhere = false,
     .enforced = false,
     .why = "an intrinsic or a wrapper in port/cpu.h"},
    {.name = "case-range",
     .everywhere = true,
     .enforced = true,
     .why = "a comparison or one label per value"},
    {.name = "array-designator",
     .everywhere = true,
     .enforced = false,
     .why = "common::indexed_table"},
    {.name = "elvis",
     .everywhere = true,
     .enforced = true,
     .why = "common::nonzero_or"},
    {.name = "extension-keyword",
     .everywhere = true,
     .enforced = true,
     .why = "plain C++"},
    {.name = "pragma-gnu",
     .everywhere = false,
     .enforced = false,
     .why = "Windows has no such pragma; remove it or put it in a host header"},
    {.name = "posix-header",
     .everywhere = false,
     .enforced = false,
     .why = "behind port:: (host-posix / host-windows)"},
    {.name = "host-macro",
     .everywhere = false,
     .enforced = false,
     .why = "a host header decides; code asks port:: for the answer"},
    {.name = "long-size",
     .everywhere = false,
     .enforced = false,
     .why = "long is 32 bits on Windows: int32_t, int64_t, intptr_t, size_t"},
    {.name = "printf-long",
     .everywhere = false,
     .enforced = false,
     .why = "PRId64/PRIu64 or %zu: long is 32 bits on Windows"},
    {.name = "hardcoded-path",
     .everywhere = false,
     .enforced = false,
     .why = "a temp-directory, null-device or search-path function of port::"},
    {.name = "path-separator",
     .everywhere = false,
     .enforced = false,
     .why = "port::path separators accept both"},
    {.name = "getenv-home",
     .everywhere = false,
     .enforced = false,
     .why = "port:: (home directory, temp directory)"},
    {.name = "alloca",
     .everywhere = false,
     .enforced = false,
     .why = "VALLOCA"},
    {.name = "flexible-array",
     .everywhere = false,
     .enforced = false,
     .why = "a pointer into the same allocation"},
    {.name = "restrict-gnu",
     .everywhere = true,
     .enforced = false,
     .why = "drop it, or a macro in common/attributes.h"},
    {.name = "builtin-expect-etc",
     .everywhere = false,
     .enforced = false,
     .why = "<bit>, std::unreachable, port/cpu.h"},
    {.name = "vla-sizeof-flex",
     .everywhere = false,
     .enforced = false,
     .why = "a variable-length array: VALLOCA"},
    {.name = "posix-name-without-port",
     .everywhere = false,
     .enforced = false,
     .why = "behind port:: (processes, signals and sockets are H2b)"},
}};

struct Hit {
    char *file;
    int line;
    std::array<char, 52> text;
};

struct Tally {
    int count = 0;
    common::vector<Hit> hits;
};

/* one text being scanned: the buffer, the end, and per-rule end of the last match */
struct Scan {
    const char *t = nullptr;
    const char *end = nullptr;
    std::array<const char *, rule_count> cursor = {};
    const SourceFile *file = nullptr;
    bool host = false; /* a directory that may name the host */
    std::array<Tally, rule_count> *tallies = nullptr;
    LineCounter lines = {};
};

bool word_begins(const Scan &s, const char *p)
{
    return p == s.t || !is_word(p[-1]);
}

const char *literal(const char *p, const char *end, const char *text)
{
    size_t n = strlen(text);
    if (static_cast<size_t>(end - p) < n || memcmp(p, text, n))
        return nullptr;
    return p + n;
}

bool next_is(const char *p, const char *end, char c)
{
    return p < end && *p == c;
}

void record(Scan &s, Rule rule, const char *from, const char *to)
{
    int index = static_cast<int>(rule);
    Tally &tally = (*s.tallies)[static_cast<size_t>(index)];
    tally.count++;
    s.cursor[static_cast<size_t>(index)] = to;
    Hit &h = tally.hits.emplace_back();
    h.file = s.file->path;
    h.line = s.lines.at(static_cast<size_t>(from - s.t));
    /* group(0).strip()[:50] */
    while (from < to && is_space(*from))
        from++;
    while (to > from && is_space(to[-1]))
        to--;
    auto n = static_cast<size_t>(to - from);
    n = std::min<size_t>(n, 50);
    memcpy(h.text.data(), from, n);
    h.text[n] = 0;
}

bool free_to_match(const Scan &s, Rule rule, const char *from)
{
    if (s.host && !rules[static_cast<size_t>(rule)].everywhere)
        return false;
    return from >= s.cursor[static_cast<size_t>(rule)];
}

const char *skip_space_to(const Scan &s, const char *p)
{
    return skip_space(p, s.end);
}

/* ---- the matchers: at p, the trigger; each records its match ---- */

void rule_underscore_anywhere(Scan &s, const char *p)
{
    /* __attribute__ \s* (( ; __declspec|__forceinline|__cdecl|__stdcall ; __u?int128(_t)? \b */
    if (const char *q = literal(p, s.end, "__attribute__")) {
        q = skip_space_to(s, q);
        if (q + 1 < s.end && q[0] == '(' && q[1] == '(' &&
            free_to_match(s, Rule::GnuAttribute, p))
            record(s, Rule::GnuAttribute, p, q + 2);
    }
    static constexpr std::array<const char *, 4> ms = {
        "__declspec", "__forceinline", "__cdecl", "__stdcall"};
    for (const char *m : ms)
        if (const char *q = literal(p, s.end, m)) {
            if (free_to_match(s, Rule::DeclspecOrMsKeyword, p))
                record(s, Rule::DeclspecOrMsKeyword, p, q);
            break;
        }
    const char *q = p + 2;
    if (next_is(q, s.end, 'u'))
        q++;
    if (const char *r = literal(q, s.end, "int128")) {
        const char *with_t = literal(r, s.end, "_t");
        if (with_t && (with_t == s.end || !is_word(*with_t)))
            r = with_t;
        else if (r < s.end && is_word(*r))
            r = nullptr;
        if (r && free_to_match(s, Rule::Int128, p))
            record(s, Rule::Int128, p, r);
    }
}

void rule_word(Scan &s, const char *p)
{
    const char *stop = word_end(p, s.end);
    auto n = static_cast<size_t>(stop - p);
    if (word_is(p, n, "_MSC_VER") &&
        free_to_match(s, Rule::DeclspecOrMsKeyword, p))
        record(s, Rule::DeclspecOrMsKeyword, p, stop);
    if (word_is(p, n, "__typeof__") || word_is(p, n, "__typeof")) {
        if (free_to_match(s, Rule::Typeof, p))
            record(s, Rule::Typeof, p, stop);
    } else if (word_is(p, n, "typeof")) {
        const char *q = skip_space_to(s, stop);
        if (next_is(q, s.end, '(') && free_to_match(s, Rule::Typeof, p))
            record(s, Rule::Typeof, p, q + 1);
    }
    if ((word_is(p, n, "__thread") || word_is(p, n, "_Thread_local")) &&
        free_to_match(s, Rule::ThreadKeyword, p))
        record(s, Rule::ThreadKeyword, p, stop);
    if (word_is(p, n, "__asm__") || word_is(p, n, "__asm")) {
        if (free_to_match(s, Rule::InlineAsm, p))
            record(s, Rule::InlineAsm, p, stop);
    } else if (word_is(p, n, "asm") && stop < s.end && is_space(*stop)) {
        const char *q = skip_space_to(s, stop);
        if (const char *v = literal(q, s.end, "volatile")) {
            if ((v == s.end || !is_word(*v)) &&
                free_to_match(s, Rule::InlineAsm, p))
                record(s, Rule::InlineAsm, p, v);
        }
    }
    if (word_is(p, n, "__extension__") || word_is(p, n, "__auto_type") ||
        word_is(p, n, "__label__")) {
        if (free_to_match(s, Rule::ExtensionKeyword, p))
            record(s, Rule::ExtensionKeyword, p, stop);
    }
    if ((word_is(p, n, "__restrict_") || word_is(p, n, "__restrict__")) &&
        free_to_match(s, Rule::RestrictGnu, p))
        record(s, Rule::RestrictGnu, p, stop);
    if (word_is(p, n, "alloca")) {
        const char *q = skip_space_to(s, stop);
        if (next_is(q, s.end, '(') && free_to_match(s, Rule::Alloca, p))
            record(s, Rule::Alloca, p, q + 1);
    }
    if (n >= 10 && !memcmp(p, "__builtin_", 10)) {
        static constexpr std::array<const char *, 12> prefixes = {
            "expect", "unreachable", "assume",      "prefetch",
            "trap",   "clz",         "ctz",         "popcount",
            "bswap",  "constant_p",  "choose_expr", "types_compatible_p"};
        bool known = false;
        for (const char *x : prefixes)
            known = known || literal(p + 10, stop, x) != nullptr;
        if (known && free_to_match(s, Rule::BuiltinExpectEtc, p))
            record(s, Rule::BuiltinExpectEtc, p, stop);
    }
    /* case LABEL ... LABEL: a range */
    if (word_is(p, n, "case") && stop < s.end && is_space(*stop)) {
        const char *r = stop + 1;
        const char *dots = nullptr;
        while (r < s.end && *r != ':' && *r != ';') {
            if (!dots && r + 2 < s.end && r[0] == '.' && r[1] == '.' &&
                r[2] == '.')
                dots = r;
            r++;
        }
        if (dots && r < s.end && *r == ':' &&
            free_to_match(s, Rule::CaseRange, p))
            record(s, Rule::CaseRange, p, r + 1);
    }
    if (word_is(p, n, "sizeof")) {
        const char *q = skip_space_to(s, stop);
        if (next_is(q, s.end, '(')) {
            q = skip_space_to(s, q + 1);
            const char *u = literal(q, s.end, "unsigned");
            if (u && u < s.end && is_space(*u))
                q = skip_space_to(s, u);
            if (const char *l = literal(q, s.end, "long")) {
                l = skip_space_to(s, l);
                if (next_is(l, s.end, ')') &&
                    free_to_match(s, Rule::LongSize, p))
                    record(s, Rule::LongSize, p, l + 1);
            }
        }
    }
}

/* the tail of `long\s+(?:int\s+)?\w+\s*[;=,)]` after "long": the match end, or null */
const char *long_tail(const Scan &s, const char *q)
{
    if (q >= s.end || !is_space(*q))
        return nullptr;
    q = skip_space_to(s, q);
    std::array<const char *, 2> attempts = {nullptr, q};
    const char *i = literal(q, s.end, "int");
    if (i && i < s.end && is_space(*i))
        attempts[0] = skip_space_to(s, i);
    for (const char *from : attempts) {
        if (!from)
            continue;
        const char *w = word_end(from, s.end);
        if (w == from)
            continue;
        const char *after = skip_space_to(s, w);
        if (after < s.end && strchr(";=,)", *after))
            return after + 1;
    }
    return nullptr;
}

void rule_word_more(Scan &s, const char *p)
{
    const char *stop = word_end(p, s.end);
    auto n = static_cast<size_t>(stop - p);
    /* \b(?:unsigned\s+)?long\s+(?:int\s+)?\w+\s*[;=,)] */
    const char *after_long = nullptr;
    if (word_is(p, n, "unsigned") && stop < s.end && is_space(*stop)) {
        const char *q = skip_space_to(s, stop);
        const char *l = literal(q, s.end, "long");
        if (l)
            after_long = l;
    } else if (word_is(p, n, "long")) {
        after_long = stop;
    }
    if (after_long) {
        if (const char *e = long_tail(s, after_long)) {
            if (free_to_match(s, Rule::LongSize, p))
                record(s, Rule::LongSize, p, e);
        }
    }
    /* \bchar\s+\w+\s*\[\s*(?!\d)[A-Za-z_(][^\]]*[a-z_>)\]]\s*\+\s*\d+\s*\]\s*;  */
    if (word_is(p, n, "char") && stop < s.end && is_space(*stop)) {
        const char *q = skip_space_to(s, stop);
        const char *name_end = word_end(q, s.end);
        const char *b = skip_space_to(s, name_end);
        if (name_end > q && next_is(b, s.end, '[')) {
            const char *c0 = skip_space_to(s, b + 1);
            if (c0 < s.end &&
                ((is_word(*c0) && !(*c0 >= '0' && *c0 <= '9')) || *c0 == '(')) {
                const char *e = c0 + 1;
                while (e < s.end && *e != ']')
                    e++;
                for (const char *x = e; e < s.end && x > c0; x--) {
                    char c = *x;
                    bool tail_class = (c >= 'a' && c <= 'z') || c == '_' ||
                                      c == '>' || c == ')' || c == ']';
                    if (tail_class) {
                        const char *y = skip_space_to(s, x + 1);
                        if (next_is(y, s.end, '+')) {
                            y = skip_space_to(s, y + 1);
                            const char *d = y;
                            while (d < s.end && *d >= '0' && *d <= '9')
                                d++;
                            if (d > y) {
                                d = skip_space_to(s, d);
                                if (next_is(d, s.end, ']')) {
                                    d = skip_space_to(s, d + 1);
                                    if (next_is(d, s.end, ';') &&
                                        free_to_match(s, Rule::VlaSizeofFlex,
                                                      p)) {
                                        record(s, Rule::VlaSizeofFlex, p,
                                               d + 1);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    /* going down, the characters after x must be space, + or digits */
                    bool allowed =
                        is_space(c) || c == '+' || (c >= '0' && c <= '9');
                    if (x != e && !allowed)
                        break;
                }
            }
        }
    }
    static constexpr std::array<const char *, 36> posix_names = {
        "fork",        "vfork",           "execv",     "execvp",
        "execve",      "execl",           "execlp",    "waitpid",
        "pipe",        "pipe2",           "dup",       "dup2",
        "posix_spawn", "posix_spawnp",    "kqueue",    "kevent",
        "signalfd",    "pthread_sigmask", "sigaction", "mprotect",
        "madvise",     "mincore",         "sysconf",   "sched_getaffinity",
        "dlopen",      "dlsym",           "flock",     "fnmatch",
        "readlink",    "symlink",         "fsync",     "fdatasync",
        "isatty",      "getpid",          "writev",    "readv"};
    bool posix = n > 6 && !memcmp(p, "epoll_", 6);
    for (const char *name : posix_names)
        posix = posix || word_is(p, n, name);
    if (posix) {
        const char *q = skip_space_to(s, stop);
        if (next_is(q, s.end, '(') &&
            free_to_match(s, Rule::PosixNameWithoutPort, p))
            record(s, Rule::PosixNameWithoutPort, p, q + 1);
    }
}

/* defined\s*\(\s*__NAME__\s*\)  and  #\s*if(def|ndef)?\s+!?\s*__NAME__\b  */
bool macro_name(const char *p, const char *end, bool all, const char **after)
{
    static constexpr std::array<const char *, 10> names = {
        "linux__", "APPLE__", "x86_64__", "aarch64__", "GNUC__",
        "clang__", "ELF__",   "MACH__",   "unix__",    "FreeBSD__"};
    size_t limit = 10;
    if (!all)
        limit = 6;
    for (size_t i = 0; i < limit; i++)
        if (const char *q = literal(p, end, names[i])) {
            *after = q;
            return true;
        }
    return false;
}

void rule_defined(Scan &s, const char *p)
{
    const char *q = literal(p, s.end, "defined");
    if (!q)
        return;
    q = skip_space_to(s, q);
    if (!next_is(q, s.end, '('))
        return;
    q = skip_space_to(s, q + 1);
    q = literal(q, s.end, "__");
    const char *after = nullptr;
    if (!q || !macro_name(q, s.end, true, &after))
        return;
    after = skip_space_to(s, after);
    if (next_is(after, s.end, ')') && free_to_match(s, Rule::HostMacro, p))
        record(s, Rule::HostMacro, p, after + 1);
}

void rule_hash(Scan &s, const char *p)
{
    const char *q = skip_space_to(s, p + 1);
    if (const char *g = literal(q, s.end, "pragma")) {
        if (g < s.end && is_space(*g)) {
            g = skip_space_to(s, g);
            const char *end_of = literal(g, s.end, "GCC");
            if (!end_of)
                end_of = literal(g, s.end, "clang");
            if (end_of && (end_of == s.end || !is_word(*end_of)) &&
                free_to_match(s, Rule::PragmaGnu, p))
                record(s, Rule::PragmaGnu, p, end_of);
        }
    }
    const char *i = literal(q, s.end, "if");
    if (!i)
        return;
    std::array<const char *, 2> tails = {nullptr, i};
    if (const char *d = literal(i, s.end, "def"))
        tails[0] = d;
    else if (const char *nd = literal(i, s.end, "ndef"))
        tails[0] = nd;
    for (const char *t : tails) {
        if (!t || t >= s.end || !is_space(*t))
            continue;
        const char *r = skip_space_to(s, t);
        if (next_is(r, s.end, '!'))
            r++;
        r = skip_space_to(s, r);
        r = literal(r, s.end, "__");
        const char *after = nullptr;
        if (r && macro_name(r, s.end, false, &after) &&
            (after == s.end || !is_word(*after))) {
            if (free_to_match(s, Rule::HostMacro, p))
                record(s, Rule::HostMacro, p, after);
            return;
        }
    }
}

void rule_percent(Scan &s, const char *p)
{
    const char *q = p + 1;
    while (q < s.end && strchr("-+ #0123456789.", *q) && *q)
        q++;
    if (next_is(q, s.end, 'l') && q + 1 < s.end &&
        (q[1] == 'd' || q[1] == 'u' || q[1] == 'x') &&
        (q + 2 == s.end || !is_word(q[2])) &&
        free_to_match(s, Rule::PrintfLong, p))
        record(s, Rule::PrintfLong, p, q + 2);
}

void rule_quote(Scan &s, const char *p)
{
    const char *q = literal(p, s.end, "'/'");
    if (!q)
        return;
    q = skip_space_to(s, q);
    if (q < s.end && (*q == ')' || *q == ';' || *q == ',') &&
        free_to_match(s, Rule::PathSeparator, p))
        record(s, Rule::PathSeparator, p, q + 1);
}

void rule_getenv(Scan &s, const char *p)
{
    const char *q = literal(p, s.end, "getenv(\"");
    if (!q)
        return;
    static constexpr std::array<const char *, 4> names = {"HOME", "USER",
                                                          "SHELL", "TMPDIR"};
    for (const char *n : names)
        if (const char *e = literal(q, s.end, n)) {
            if (const char *close = literal(e, s.end, "\")")) {
                if (free_to_match(s, Rule::GetenvHome, p))
                    record(s, Rule::GetenvHome, p, close);
                return;
            }
        }
}

void rule_question(Scan &s, const char *p)
{
    const char *q = skip_space_to(s, p + 1);
    if (next_is(q, s.end, ':') && free_to_match(s, Rule::Elvis, p))
        record(s, Rule::Elvis, p, q + 1);
}

/* ^\s*\[[^\]\n]+\]\s*=(?!=) and \w\s*\[\s*\]\s*; , both found at the '[' */
void rule_bracket(Scan &s, const char *p)
{
    /* the array designator */
    const char *r = p;
    while (r > s.t && is_space(r[-1]))
        r--;
    const char *lo = r;
    lo = std::max(s.cursor[static_cast<size_t>(Rule::ArrayDesignator)], lo);
    const char *start = nullptr;
    if (lo == s.t || lo[-1] == '\n') {
        start = lo;
    } else {
        const char *nl = static_cast<const char *>(
            memchr(lo, '\n', static_cast<size_t>(p - lo)));
        if (nl)
            start = nl + 1;
    }
    if (start) {
        const char *q = p + 1;
        while (q < s.end && *q != ']' && *q != '\n')
            q++;
        if (q > p + 1 && next_is(q, s.end, ']')) {
            q = skip_space_to(s, q + 1);
            if (next_is(q, s.end, '=') && !next_is(q + 1, s.end, '=') &&
                free_to_match(s, Rule::ArrayDesignator, start))
                record(s, Rule::ArrayDesignator, start, q + 1);
        }
    }
    /* the flexible array member: a word character, then []; */
    if (r > s.t && is_word(r[-1])) {
        const char *q = skip_space_to(s, p + 1);
        if (next_is(q, s.end, ']')) {
            q = skip_space_to(s, q + 1);
            if (next_is(q, s.end, ';') &&
                free_to_match(s, Rule::FlexibleArray, r - 1))
                record(s, Rule::FlexibleArray, r - 1, q + 1);
        }
    }
}

bool posix_header_name(const char *p, size_t n)
{
    static constexpr std::array<const char *, 23> plain = {
        "unistd",   "pthread",   "dlfcn",  "poll",    "spawn",   "signal",
        "fcntl",    "dirent",    "sched",  "termios", "fnmatch", "glob",
        "libgen",   "strings",   "syslog", "netdb",   "elf",     "execinfo",
        "ucontext", "semaphore", "pwd",    "grp",     "utime"};
    static constexpr std::array<const char *, 19> sys = {
        "mman",     "stat", "types", "wait",   "socket", "un",       "uio",
        "resource", "time", "file",  "epoll",  "event",  "signalfd", "syscall",
        "sysctl",   "auxv", "ioctl", "select", "param"};
    bool found = false;
    for (const char *x : plain)
        found = found || word_is(p, n, x);
    if (found)
        return true;
    if (n > 4 && !memcmp(p, "sys/", 4)) {
        const char *rest = p + 4;
        size_t m = n - 4;
        for (const char *x : sys)
            found = found || word_is(rest, m, x);
        return found;
    }
    /* PREFIX/[a-z_]+ and linux/[a-z_/]+ and pthread/[a-z]+ */
    static constexpr std::array<const char *, 5> dirs = {
        "netinet/", "arpa/", "linux/", "mach/", "pthread/"};
    for (const char *d : dirs) {
        size_t dl = strlen(d);
        if (n <= dl || memcmp(p, d, dl))
            continue;
        bool ok = true;
        for (size_t i = dl; i < n; i++) {
            char c = p[i];
            bool letter = c >= 'a' && c <= 'z';
            if (!strcmp(d, "pthread/"))
                ok = ok && letter;
            else if (!strcmp(d, "linux/"))
                ok = ok && (letter || c == '_' || c == '/');
            else
                ok = ok && (letter || c == '_');
        }
        if (ok)
            return true;
    }
    return false;
}

/* the two rules that read the raw text, comments and strings included */
void raw_rules(Scan &s)
{
    for (const char *p = s.t; p < s.end; p++) {
        if (*p == '#') {
            const char *q = skip_space_to(s, p + 1);
            q = literal(q, s.end, "include");
            if (!q)
                continue;
            q = skip_space_to(s, q);
            if (!next_is(q, s.end, '<'))
                continue;
            const char *name = q + 1;
            const char *dot = name;
            while (dot < s.end && *dot != '.' && *dot != '>' && *dot != '\n')
                dot++;
            const char *close = literal(dot, s.end, ".h>");
            if (close && dot > name &&
                posix_header_name(name, static_cast<size_t>(dot - name)) &&
                free_to_match(s, Rule::PosixHeader, p))
                record(s, Rule::PosixHeader, p, close);
        } else if (*p == '"' && p + 1 < s.end && p[1] == '/') {
            static constexpr std::array<const char *, 9> names = {
                "dev/null", "tmp", "proc", "sys", "usr",
                "etc",      "bin", "lib",  "var"};
            for (const char *n : names)
                if (const char *e = literal(p + 2, s.end, n)) {
                    if (e < s.end && (*e == '/' || *e == '"') &&
                        free_to_match(s, Rule::HardcodedPath, p))
                        record(s, Rule::HardcodedPath, p, e + 1);
                    break;
                }
        }
    }
}

void scan_code(Scan &s)
{
    for (const char *p = s.t; p < s.end; p++) {
        char c = *p;
        if (c == '_' && p + 1 < s.end && p[1] == '_')
            rule_underscore_anywhere(s, p);
        if (is_word(c) && word_begins(s, p)) {
            rule_word(s, p);
            rule_word_more(s, p);
        }
        switch (c) {
        case 'd':
            rule_defined(s, p);
            break;
        case 'g':
            rule_getenv(s, p);
            break;
        case '#':
            rule_hash(s, p);
            break;
        case '%':
            rule_percent(s, p);
            break;
        case '\'':
            rule_quote(s, p);
            break;
        case '?':
            rule_question(s, p);
            break;
        case '[':
            rule_bracket(s, p);
            break;
        default:
            break;
        }
    }
}

bool under(const char *path, const char *const *prefixes, size_t count)
{
    bool found = false;
    for (size_t i = 0; i < count; i++)
        found = found || starts_with(path, prefixes[i]);
    return found;
}

int run_host(Context &c)
{
    Selection sel{.suffixes = suffixes.data(),
                  .suffix_count = suffixes.size(),
                  .skips = skipped.data(),
                  .skip_count = skipped.size()};
    std::array<Tally, rule_count> tallies;
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (!selected(sel, f.path))
            continue;
        bool host = under(f.path, hostish.data(), hostish.size());
        char *code = mask_code(f.text, f.size, '\x01', 1, false);
        for (int pass = 0; pass < 2; pass++) {
            Scan s{.t = code,
                   .end = code + f.size,
                   .cursor = {},
                   .file = &f,
                   .host = host,
                   .tallies = &tallies,
                   .lines = {}};
            if (pass == 1)
                s.t = f.text;
            s.end = s.t + f.size;
            s.lines.text = s.t;
            for (auto &cur : s.cursor)
                cur = s.t;
            if (pass == 0)
                scan_code(s);
            else
                raw_rules(s);
        }
        free(code);
    }
    bool failed = false;
    for (int r = 0; r < rule_count; r++) {
        const RuleInfo &info = rules[static_cast<size_t>(r)];
        const Tally &t = tallies[static_cast<size_t>(r)];
        const char *mark = "pending";
        if (info.enforced)
            mark = "ENFORCED";
        c.print("%5d  %-26s %-9s %s", t.count, info.name, mark, info.why);
        if (c.verbose)
            for (int k = 0; k < std::ssize(t.hits); k++)
                c.print("        %s:%d  %s", t.hits[k].file, t.hits[k].line,
                        t.hits[k].text.data());
        if (t.count && info.enforced) {
            failed = true;
            for (int k = 0; k < std::ssize(t.hits) && k < 20; k++)
                c.print("        %s:%d  %s", t.hits[k].file, t.hits[k].line,
                        t.hits[k].text.data());
        }
    }
    return verdict(failed && c.check);
}

Check host = {.name = "host-portability",
              .about = "what keeps vcc's own sources buildable by MSVC",
              .run = run_host};
CheckRegistration host_registration(&host);

} // namespace

} // namespace vtest_check
