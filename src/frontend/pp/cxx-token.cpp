/*
 * cxx-token.cpp: [lex.pptoken] C++'s preprocessing tokens from C's.  The
 * lexer, shared by every translation unit, knows C's; the few that C++ adds
 * are put together here, from tokens whose characters touch in the source.
 * So the look ahead crosses no new-line, and no directive runs early.
 */
#include <string.h>
#include <bit>
#include "frontend/pp/cxx.h"
#include "pp-internal.h"

namespace pp
{

/* [lex.ext]/10 and the library's literals: a suffix without '_' that clang
   reads as one token with its literal; any other is a macro's or a mistake,
   and stays apart ([ext:clang_reserved_user_defined_literal]) */
static bool library_suffix(const char *s, size_t n)
{
    static constexpr std::array<const char *, 9> suffixes = {
        "s", "sv", "h", "min", "ms", "us", "ns", "y", "d"};

    bool found = false;

    for (const char *u : suffixes)
        found |= strlen(u) == n && !memcmp(u, s, n);
    return found;
}

static void cxx_read(pp::Context *p, pp::Ptok *t)
{
    if (p->cxx_has_ahead) {
        *t = p->cxx_ahead;
        p->cxx_has_ahead = false;
        return;
    }
    pp::token_next(p, t);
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

/* the token ahead becomes part of t */
static void cxx_join(pp::Context *p, pp::Ptok *t)
{
    t->len += p->cxx_ahead.len;
    t->flags |= p->cxx_ahead.flags & lex::LexTokenFlagSpliced;
    p->cxx_has_ahead = false;
}

void cxx_token_next(pp::Context *p, pp::CxxToken *t)
{
    pp::Ptok *k = &t->token;

    t->punct = CxxPunct::None;
    t->suffix_length = 0;
    pp::cxx_read(p, k);
    /* the source is zero padded: the character after a token is readable,
       and says whether there is anything to look ahead for */
    const char *end = k->s + k->len;
    const pp::Ptok *n = nullptr;

    switch (k->kind) {
    case lex::LexTokenLessEqual:
        if ((*end == '>' || pp::cxx_replayed(p)) &&
            (n = pp::cxx_touching(p, k)) && n->kind == lex::LexTokenGreater) {
            t->punct = CxxPunct::Spaceship;
            pp::cxx_join(p, k);
        }
        return;
    case lex::LexTokenPeriod:
    case lex::LexTokenArrow:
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
        if (k->len == 2 && k->s[0] == '<' && end[0] == ':' && end[1] != ':' &&
            end[1] != '>' && (n = pp::cxx_touching(p, k)) &&
            n->kind == lex::LexTokenColon) {
            p->cxx_ahead.kind = lex::LexTokenColonColon;
            p->cxx_ahead.s = k->s + 1;
            p->cxx_ahead.len = 2;
            p->cxx_ahead.loc = k->loc + 1;
            k->kind = lex::LexTokenLess;
            k->len = 1;
        }
        return;
    default:
        break;
    }
    if (k->kind < lex::LexTokenCharacter ||
        k->kind > lex::LexTokenUtf32String ||
        (!pp::character_is_identifier(static_cast<unsigned char>(*end)) &&
         !pp::cxx_replayed(p)) ||
        !(n = pp::cxx_touching(p, k)) || n->kind != lex::LexTokenIdentifier)
        return;
    if (n->s[0] != '_' && !pp::library_suffix(n->s, n->len))
        return;
    t->suffix_length = n->len;
    pp::cxx_join(p, k);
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
    *len = k->len - i;
    return k->s + i;
}

uint32_t cxx_spelling_location(const pp::Context *p, const pp::CxxToken *t)
{
    auto s = std::bit_cast<uintptr_t>(t->token.s);

    for (uint32_t i = 0; i < p->file_count; i++) {
        const pp::FileEntry *e = &p->files[i];
        /* addresses as numbers: s may be in no file's text */
        auto src = std::bit_cast<uintptr_t>(e->lex_file->src);

        if (s >= src && s < src + e->lex_file->size)
            return e->location_base + static_cast<uint32_t>(s - src);
    }
    return 0;
}

} // namespace pp
