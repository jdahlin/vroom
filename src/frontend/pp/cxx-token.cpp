/*
 * cxx-token.cpp: [lex.pptoken] C++'s preprocessing tokens from C's.  The
 * lexer, shared by every translation unit, knows C's; the few that C++ adds
 * are put together here, from tokens whose characters touch in the source.
 * So the look ahead crosses no new-line, and no directive runs early.
 */
module;

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* [lex.ext]/10 and the library's literals: a suffix without '_' that clang
   reads as one token with its literal; any other is a macro's or a mistake,
   and stays apart ([ext:clang_reserved_user_defined_literal]) */
static bool library_suffix(const char *s, size_t n)
{
    static constexpr std::array<const char *, 12> suffixes = {
        "s", "sv", "h", "min", "ms", "us", "ns", "y", "d", "i", "il", "if"};

    bool found = false;

    for (const char *u : suffixes)
        found |= strlen(u) == n && !memcmp(u, s, n);
    return found;
}

/* a token of a character-literal or string-literal kind */
static bool kind_is_quoted(int kind)
{
    return kind >= lex::LexTokenCharacter && kind <= lex::LexTokenUtf32String;
}

/* the identifier characters a literal's spelling ends in: the ud-suffix of
   one that ## made whole */
static uint32_t suffix_inside(const char *s, size_t n)
{
    uint32_t length = 0;

    while (length < n && pp::character_is_identifier(
                             static_cast<unsigned char>(s[n - 1 - length])))
        length++;
    return length;
}

bool literal_suffix(int cxx, int kind, const char *suffix, size_t n)
{
    if (cxx < 11 || cxx >= 98 || !pp::kind_is_quoted(kind) ||
        (*suffix >= '0' && *suffix <= '9'))
        return false;
    return *suffix == '_' || (cxx >= 14 && kind >= lex::LexTokenString &&
                              pp::library_suffix(suffix, n));
}

bool literal_suffix_touches(const pp::Context *p, const pp::Ptok *t)
{
    int cxx = p->options->cxx;

    if (!cxx)
        return false;
    /* the token before t where t was read from: a macro's first token and a
       replayed one have none */
    const pp::PpContext &c = p->contexts[p->context_depth - 1];

    if (c.index < 2 || c.type == pp::PpContextServed)
        return false;
    uint32_t i = c.index - 1;
    int kind = 0;

    if (c.type == pp::PpContextTokens) {
        const pp::Ptok &before = c.tokens[i - 1];

        if (c.tokens[i].s != t->s || before.s + before.len != t->s)
            return false;
        kind = before.kind;
    } else {
        const lex::Token *v = &c.lexed_tokens[i];

        if (c.source + v->off != t->s || v[-1].off + v[-1].len != v->off)
            return false;
        kind = v[-1].kind;
    }
    return pp::literal_suffix(cxx, kind, t->s, t->len);
}

/* [cpp.concat]/3, [lex.ext]: whether `s`, a literal of `kind` with what was
   pasted after it, is one user-defined literal, as clang lexes it again */
bool pasted_literal(int cxx, int kind, const char *s, size_t n)
{
    uint32_t length = pp::suffix_inside(s, n);

    if (!length || length == n)
        return false;
    char quote = s[n - length - 1];

    return (quote == '"' || quote == '\'') &&
           pp::literal_suffix(cxx, kind, s + n - length, length);
}

static void cxx_read(pp::Context *p, pp::Ptok *t)
{
    if (p->cxx_has_ahead) {
        *t = p->cxx_ahead;
        p->cxx_expansion = p->cxx_ahead_expansion;
        p->cxx_expansion_end = p->cxx_ahead_expansion_end;
        p->cxx_has_ahead = false;
        return;
    }
    pp::token_next(p, t);
    /* a macro's replacement is read from the macro's own context; the
       builtin macros' values and a single token are marked */
    p->cxx_expansion = 0;
    if (p->context_depth) {
        const pp::PpContext &c = p->contexts[p->context_depth - 1];

        if ((c.type == pp::PpContextLexed || c.type == pp::PpContextTokens) &&
            c.macro_to_enable)
            p->cxx_expansion = c.location;
    }
    if (!p->cxx_expansion && (t->flags & pp::PpTokenFlagFromMacro))
        p->cxx_expansion = t->loc;
    /* (clang's place of an invocation, where the C front end takes the end) */
    p->cxx_expansion_end = p->cxx_expansion;
    if (p->cxx_expansion && p->cxx_expansion == p->invocation_end)
        p->cxx_expansion = p->invocation_name;
    if (p->cxx_expansion)
        t->flags |= pp::PpTokenFlagFromMacro;
}

/* whether the last token came from a cached header's record: its spellings
   are copies, so only the locations say which tokens touch */
static bool cxx_replayed(const pp::Context *p)
{
    return p->context_depth &&
           p->contexts[p->context_depth - 1].type == pp::PpContextServed;
}

/* the token after t, if it starts where t ends; it stays ahead */
static const pp::Ptok *cxx_touching(pp::Context *p, const pp::Ptok *t)
{
    int held = p->temporary_held;
    bool replayed = pp::cxx_replayed(p);

    pp::temporary_hold(p, 1); /* t's spelling stays */
    pp::cxx_read(p, &p->cxx_ahead);
    p->cxx_ahead_expansion = p->cxx_expansion;
    p->cxx_ahead_expansion_end = p->cxx_expansion_end;
    pp::temporary_hold(p, held);
    p->cxx_has_ahead = true;
    bool apart = p->cxx_ahead.s != t->s + t->len;

    if (replayed)
        apart = p->cxx_ahead.loc != t->loc + t->len;
    if (apart || (p->cxx_ahead.flags &
                  (lex::LexTokenFlagSpaceBefore | lex::LexTokenFlagLineStart)))
        return nullptr;
    return &p->cxx_ahead;
}

/* [cpp.concat]/3: whether the token ahead is the ud-suffix written at the end
   of the literal t with an operand of ## after it: ""_a ## b is one literal */
static bool cxx_suffix_pasted_on(const pp::Context *p, const pp::Ptok *t)
{
    const pp::Ptok &n = p->cxx_ahead;
    const char *suffix = t->s + t->len;
    uint32_t length = 0;

    while (
        pp::character_is_identifier(static_cast<unsigned char>(suffix[length])))
        length++;
    /* (a pasted spelling is padded, that of a macro's replacement goes on) */
    return n.kind == lex::LexTokenIdentifier && n.loc == t->loc &&
           !n.s[n.len] &&
           !(n.flags &
             (lex::LexTokenFlagSpaceBefore | lex::LexTokenFlagLineStart)) &&
           n.len >= length && !memcmp(n.s, suffix, length);
}

/* "::" with the padding every spelling has */
static constexpr std::array<char, 32> colon_colon{"::"};

/* the token ahead becomes part of t */
static void cxx_join(pp::Context *p, pp::Ptok *t)
{
    if (p->cxx_ahead.s != t->s + t->len) [[unlikely]] {
        /* replayed: each spelling apart, so the joined one is made */
        uint32_t len = t->len + p->cxx_ahead.len;
        char *s = static_cast<char *>(
            common::region_alloc(&p->permanent_region, len + 17));

        memcpy(s, t->s, t->len);
        memcpy(s + t->len, p->cxx_ahead.s, p->cxx_ahead.len);
        memset(s + len, 0, 17);
        t->s = s;
    }
    t->len += p->cxx_ahead.len;
    t->flags |= p->cxx_ahead.flags & lex::LexTokenFlagSpliced;
    p->cxx_has_ahead = false;
}

/* [lex.pptoken]/2, [lex.comment], [lex.string]: what the lexer could not
   make a token of, said as clang says it; out of line, rare */
/* [lex.charset]: a universal-character-name outside a literal may not stand
   for a character that can be written itself, or for a control character, and
   names one */
static VNOINLINE VCOLD void cxx_ucn_report(pp::Context *p, const pp::Ptok *k)
{
    for (uint32_t i = 0; i < k->len; i++) {
        lex::UniversalCharacterName name =
            lex::universal_character_name(k->s + i, k->len - i);
        const uint32_t value = name.code_point;
        const uint32_t at = k->loc + i;

        if (!name.length)
            continue;
        if (k->s[i + 1] == 'N' && value == UINT32_MAX) {
            diag::report_at(&p->diagnostics, at + 3, "error",
                            "'%.*s' is not a valid Unicode character name",
                            static_cast<int>(name.length - 4), k->s + i + 3);
            return;
        }
        if (value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
            diag::report_at(&p->diagnostics, at, "error",
                            "invalid universal character");
            return;
        }
        if (value >= 0xa0 || value == '$' || value == '@' || value == '`')
            continue;
        if (value >= 0x20 && value < 0x7f)
            diag::report_at(&p->diagnostics, at, "error",
                            "character '%c' cannot be specified by a universal "
                            "character name",
                            static_cast<int>(value));
        else
            diag::report_at(
                &p->diagnostics, at, "error",
                "universal character name refers to a control character");
        return;
    }
}

/* [cpp.import]: no header is a header unit here; clang's words for one that
   is not */
static VNOINLINE VCOLD void cxx_import_report(pp::Context *p)
{
    int held = p->temporary_held;

    pp::temporary_hold(p, 1); /* the name's spelling stays */
    pp::cxx_read(p, &p->cxx_ahead);
    pp::temporary_hold(p, held);
    p->cxx_has_ahead = true;

    const pp::Ptok *n = &p->cxx_ahead;
    bool angled = n->kind == lex::LexTokenLess;

    if (!angled && n->kind != lex::LexTokenString)
        return;
    const char *name = n->s + 1;
    char close = '"', open = '"';

    if (angled)
        open = '<', close = '>';
    const char *end =
        static_cast<const char *>(memchr(name, close, strcspn(name, "\n")));
    int32_t directory = -1;
    const char *path = nullptr;
    const pp::IncludeAnswer *answer = nullptr;
    std::array<char, 1024> written{};
    size_t length = 0;

    if (!end || (length = static_cast<size_t>(end - name)) >= written.size())
        return;
    memcpy(written.data(), name, length);
    if (!pp::include_find(p, pp::file_context_current(p), written.data(),
                          length, angled, false, &directory, &path, &answer)) {
        diag::report_at(&p->diagnostics, n->loc, "error", "'%s' file not found",
                        written.data());
        return;
    }
    diag::report_at(
        &p->diagnostics, n->loc, "error",
        "header file %c%s%c (aka '%s') cannot be imported because it is "
        "not known to be a header unit",
        open, written.data(), close, path);
}

static VNOINLINE VCOLD void cxx_invalid_report(pp::Context *p, pp::Ptok *k)
{
    const char *s = k->s;
    uint32_t i = 0;

    if (s[0] == '/' && s[1] == '*') {
        diag::report_at(&p->diagnostics, k->loc, "error",
                        "unterminated /* comment");
        return;
    }
    if (s[0] == '\\') {
        pp::cxx_ucn_report(p, k);
        return;
    }
    while (i < 3 && (s[i] == 'u' || s[i] == '8' || s[i] == 'U' || s[i] == 'L'))
        i++;
    if (s[i] != 'R' || s[i + 1] != '"') {
        pp::token_invalid_report(p, s, k->len, k->loc);
        return;
    }
    uint32_t d = i + 2, n = 0;

    while (n <= 16 && s[d + n] && !strchr("( )\\\t\n\v\f\r\"", s[d + n]))
        n++;
    if (n > 16)
        diag::report_at(&p->diagnostics, k->loc + d + 16, "error",
                        "raw string delimiter longer than 16 characters; use "
                        "PREFIX( )PREFIX to delimit raw string");
    else if (s[d + n] == '(')
        diag::report_at(&p->diagnostics, k->loc, "error",
                        "raw string missing terminating delimiter )%.*s\"",
                        (int)n, s + d);
    else
        diag::report_at(
            &p->diagnostics, k->loc + d + n, "error",
            "invalid character '%c' in raw string delimiter; use PREFIX( "
            ")PREFIX to delimit raw string",
            s[d + n]);
}

void cxx_token_next(pp::Context *p, pp::CxxToken *t)
{
    pp::Ptok *k = &t->token;

    t->punct = CxxPunct::None;
    t->suffix_length = 0;
    t->reserved_suffix = false;
    pp::cxx_read(p, k);
    /* an unterminated comment runs to its file's end: said once, and on */
    while (k->kind == lex::LexTokenUnknown && k->len >= 2 && k->s[0] == '/' &&
           k->s[1] == '*') [[unlikely]] {
        pp::cxx_invalid_report(p, k);
        pp::cxx_read(p, k);
    }
    t->expansion = p->cxx_expansion;
    t->expansion_end = p->cxx_expansion_end;
    if (k->kind == lex::LexTokenUnknown) [[unlikely]]
        pp::cxx_invalid_report(p, k);
    else if (k->kind == lex::LexTokenIdentifier) {
        if (memchr(k->s, '\\', k->len)) [[unlikely]]
            pp::cxx_ucn_report(p, k);
        if (k->len == sizeof "__preprocessed_import" - 1 &&
            !memcmp(k->s, "__preprocessed_import", k->len)) [[unlikely]]
            pp::cxx_import_report(p);
    }
    /* the source is zero padded: the character after a token is readable,
       and says whether there is anything to look ahead for */
    const char *end = k->s + k->len;
    const pp::Ptok *n = nullptr;

    /* [lex.ccon]/1 (C++17, N4267): u8'c' is one character-literal, which
       the lexer (shared with C before C23) gives as u8 and 'c' */
    if (k->kind == lex::LexTokenIdentifier && k->len == 2 && k->s[0] == 'u' &&
        k->s[1] == '8' && p->options->cxx >= 17 && p->options->cxx < 98 &&
        (*end == '\'' || pp::cxx_replayed(p)) && (n = pp::cxx_touching(p, k)) &&
        n->kind == lex::LexTokenCharacter) {
        pp::cxx_join(p, k);
        k->kind = lex::LexTokenUtf8Character;
        end = k->s + k->len;
        n = nullptr;
    }
    switch (k->kind) {
    case lex::LexTokenLessEqual:
        if (k->len == 3) { /* (## made <=>: paste_result_cxx) */
            t->punct = CxxPunct::Spaceship;
            return;
        }
        if ((*end == '>' || pp::cxx_replayed(p)) &&
            (n = pp::cxx_touching(p, k)) && n->kind == lex::LexTokenGreater) {
            t->punct = CxxPunct::Spaceship;
            pp::cxx_join(p, k);
        }
        return;
    case lex::LexTokenPeriod:
    case lex::LexTokenArrow:
        /* (## made .* or ->*) */
        if (k->s[k->len - 1] == '*') {
            t->punct = CxxPunct::ArrowStar;
            if (k->kind == lex::LexTokenPeriod)
                t->punct = CxxPunct::PeriodStar;
            return;
        }
        if ((*end == '*' || pp::cxx_replayed(p)) &&
            (n = pp::cxx_touching(p, k)) && n->kind == lex::LexTokenStar) {
            if (k->kind == lex::LexTokenPeriod)
                t->punct = CxxPunct::PeriodStar;
            else
                t->punct = CxxPunct::ArrowStar;
            pp::cxx_join(p, k);
        }
        return;
    case lex::LexTokenLeftSquare:
        /* [lex.pptoken]/3.2: <:: not followed by : or > is < and :: */
        /* (replayed: what follows says, a :: or :> being its own token) */
        if (k->len == 2 && k->s[0] == '<' &&
            (pp::cxx_replayed(p) ||
             (end[0] == ':' && end[1] != ':' && end[1] != '>')) &&
            (n = pp::cxx_touching(p, k)) && n->kind == lex::LexTokenColon) {
            p->cxx_ahead.kind = lex::LexTokenColonColon;
            p->cxx_ahead.s = pp::colon_colon.data();
            p->cxx_ahead.len = 2;
            p->cxx_ahead.loc = k->loc + 1;
            k->kind = lex::LexTokenLess;
            k->len = 1;
        }
        return;
    default:
        break;
    }
    if (!pp::kind_is_quoted(k->kind))
        return;
    /* (## made the literal and its suffix one token) */
    t->suffix_length = pp::suffix_inside(k->s, k->len);
    if (t->suffix_length)
        return;
    bool touched =
        pp::character_is_identifier(static_cast<unsigned char>(*end));
    if (!touched && !pp::cxx_replayed(p))
        return;
    /* (a macro's name there is expanded: no ud-suffix either) */
    int cxx = p->options->cxx;
    t->reserved_suffix = touched && cxx >= 11 && cxx < 98 &&
                         !pp::cxx_replayed(p) && (*end < '0' || *end > '9');
    n = pp::cxx_touching(p, k);
    if (!n && touched && pp::cxx_suffix_pasted_on(p, k))
        n = &p->cxx_ahead;
    if (!n || n->kind != lex::LexTokenIdentifier)
        return;
    t->reserved_suffix = false;
    if (!pp::literal_suffix(cxx, k->kind, n->s, n->len)) {
        t->reserved_suffix = cxx >= 11 && cxx < 98;
        return;
    }
    t->suffix_length = n->len;
    pp::cxx_join(p, k);
}

/* whether one of s[0, n) is a backslash, or one of the few after them */
static bool backslash_near(const char *s, size_t n)
{
    if (n > 16)
        return memchr(s, '\\', n) != nullptr;
    constexpr uint64_t ones = 0x0101010101010101;
    std::array<uint64_t, 2> words;
    memcpy(words.data(), s, sizeof words);
    uint64_t found = 0;
    for (uint64_t word : words) {
        uint64_t zero = word ^ (ones * '\\');
        found |= (zero - ones) & ~zero & (ones << 7);
    }
    return found != 0;
}

/* the kinds of cxx_file_token's tokens: each always is one, or never, or it is
   to be asked what follows */
enum class FileTokenKind : uint8_t { Never, Always, Asked };
static constexpr auto file_token_kinds = [] {
    std::array<FileTokenKind, 256> made{};
    for (size_t k = lex::LexTokenLeftSquare; k < lex::LexTokenKindCount; k++)
        made[k] = FileTokenKind::Always;
    made[lex::LexTokenNumber] = FileTokenKind::Always;
    for (const int k :
         {lex::LexTokenHash, lex::LexTokenHashHash}) /* directives */
        made[static_cast<size_t>(k)] = FileTokenKind::Never;
    for (const int k : {lex::LexTokenLeftSquare, lex::LexTokenPeriod,
                        lex::LexTokenArrow, lex::LexTokenLessEqual})
        made[static_cast<size_t>(k)] = FileTokenKind::Asked;
    return made;
}();

CxxFileToken cxx_file_token(const pp::Context *p)
{
    const pp::PpContext &c = p->contexts[p->context_depth - 1];
    if (c.type != pp::PpContextFile || c.index >= c.count ||
        (c.first_flags | p->owed_spacing) || p->cxx_has_ahead ||
        !p->output_mode || p->recording.on || p->prefix) [[unlikely]]
        return {};
    const lex::Token &v = c.lexed_tokens[c.index];
    CxxFileToken found = {.token = &v,
                          .spelling = c.source + v.off,
                          .location = c.location + v.off};
    if (v.flags & lex::LexTokenFlagSpliced) [[unlikely]]
        return {};
    char after = found.spelling[v.len];
    if (v.kind == lex::LexTokenIdentifier) {
        /* (`module` and `import` may be keywords, __preprocessed_import a
           mistake, and u8 a literal's) */
        if (!v.id || v.len == 6 || v.len == 21 || after == '\'' ||
            pp::macro_table_get(p, v.id) ||
            pp::backslash_near(found.spelling, v.len))
            return {};
        return found;
    }
    FileTokenKind kind = file_token_kinds[v.kind];
    if (kind == FileTokenKind::Always) [[likely]]
        return found;
    /* <:: and .* and ->* and <=> */
    if (kind == FileTokenKind::Never ||
        v.len !=
            (v.kind == lex::LexTokenLeftSquare || v.kind == lex::LexTokenPeriod
                 ? 1U
                 : 2U) ||
        after == '*' || after == '>')
        return {};
    return found;
}

void cxx_file_token_take(pp::Context *p)
{
    p->contexts[p->context_depth - 1].index++;
    p->tokens_delivered++;
}

const char *cxx_token_spell(const pp::CxxToken *t, char *buf, size_t *len)
{
    const pp::Ptok *k = &t->token;
    const char *s = k->s;

    if (!(k->flags & lex::LexTokenFlagRawString) ||
        !(k->flags & lex::LexTokenFlagSpliced))
        return pp::token_spell(k, buf, len);
    size_t first = 0;
    size_t last = k->len - 1;
    while (first < last && s[first] != '"')
        first++;
    while (last > first && s[last] != '"')
        last--;
    size_t n = 0;
    for (size_t i = 0; i < k->len;) {
        size_t splice = 0;

        if (i < first || i > last)
            splice = pp::splice_length(s, i, k->len);
        if (splice) {
            i += splice;
            continue;
        }
        buf[n++] = s[i++];
    }
    *len = n;
    return buf;
}

const char *cxx_pragma_text(const pp::CxxToken *t, size_t *len)
{
    const pp::Ptok *k = &t->token;

    if (k->kind != pp::PpTokenKindDirectiveLine || k->len < 6 ||
        memcmp(k->s, "pragma", 6))
        return nullptr;
    size_t i = 6;

    while (i < k->len && (k->s[i] == ' ' || k->s[i] == '\t'))
        i++;
    /* a written #pragma GCC warning or error is said already (pragma_run;
       a _Pragma's is not) */
    if ((k->flags & pp::PpTokenFlagSourceText) && k->len - i > 3 &&
        !memcmp(k->s + i, "GCC", 3)) {
        const char *r = k->s + i + 3, *e = k->s + k->len;

        while (r < e && (*r == ' ' || *r == '\t'))
            r++;
        if ((e - r >= 7 && !memcmp(r, "warning", 7)) ||
            (e - r >= 5 && !memcmp(r, "error", 5)))
            return nullptr;
    }
    *len = k->len - i;
    return k->s + i;
}

uint32_t cxx_spelling_location(pp::Context *p, const pp::CxxToken *t)
{
    if (!t->expansion) /* (no macro's: it is where it was read) */
        return t->token.loc;
    if (pp::embed_spells(t->token.s)) /* (it is in no file's text) */
        return 0;
    auto s = std::bit_cast<uintptr_t>(t->token.s);
    auto within = [&](uint32_t i) {
        const pp::FileEntry *e = &p->files[i];

        if (!e->lex_file) /* (a dependency only) */
            return false;
        /* addresses as numbers: s may be in no file's text */
        auto src = std::bit_cast<uintptr_t>(e->lex_file->src);
        return s >= src && s < src + e->lex_file->size;
    };
    /* (the preprocessor's own text: pasted, stringized, a builtin's value) */
    auto made = std::bit_cast<uintptr_t>(p->temporary_region.base);

    if (s >= made && s < made + p->temporary_region.cap)
        return 0;
    /* OPTIMIZATION: a macro's tokens come in runs from one file, and the
       macros of a few files alternate (libc++'s <__config> and the header
       that uses it): the files that spelled the last ones, most recent
       first, before every file is asked.  A file entered since then may be
       one of them included again, whose newer entry the search from the end
       finds: they are forgotten */
    uint32_t found = p->file_count;
    size_t slot = 0;

    if (p->cxx_spelling_file_count != p->file_count) {
        p->cxx_spelling_files.fill(p->file_count);
        p->cxx_spelling_file_count = p->file_count;
    }
    for (; slot < p->cxx_spelling_files.size(); slot++) {
        uint32_t candidate = p->cxx_spelling_files[slot];

        if (candidate < p->file_count && within(candidate)) {
            found = candidate;
            break;
        }
    }
    if (found == p->file_count) {
        for (uint32_t i = p->file_count; i-- > 0;)
            if (within(i)) {
                found = i;
                break;
            }
        if (found == p->file_count)
            return 0;
        slot = p->cxx_spelling_files.size() - 1;
    }
    for (; slot > 0; slot--)
        p->cxx_spelling_files[slot] = p->cxx_spelling_files[slot - 1];
    p->cxx_spelling_files[0] = found;
    const pp::FileEntry *e = &p->files[found];

    return e->location_base +
           static_cast<uint32_t>(s -
                                 std::bit_cast<uintptr_t>(e->lex_file->src));
}

} // namespace pp

} // extern "C++"
