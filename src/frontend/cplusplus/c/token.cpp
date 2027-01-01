/* vcc front end: the parser's token window over pp_token_next, and the diagnostics of a missing token */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"
#include "port/stack-guard.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

std::array<uint8_t, KwEnd> keyword_class;
std::array<uint16_t, KwEnd> keyword_map_gnu, keyword_map_c23, keyword_map_iso,
    keyword_map_gnu89, keyword_map_c89;
constinit thread_local const uint16_t *keyword_map = keyword_map_gnu.data();
/* the edition's, with __declspec */
static constinit thread_local std::array<uint16_t, KwEnd> keyword_map_declspec =
    {};

static const std::array<uint16_t, KwEnd> &
keyword_map_of_edition(const Options &options)
{
    if (options.std == 23)
        return keyword_map_c23;
    if (options.std == 89)
        return options.strict_std ? keyword_map_c89 : keyword_map_gnu89;
    return options.strict_std ? keyword_map_iso : keyword_map_gnu;
}

void keyword_map_choose(const Options &options)
{
    const std::array<uint16_t, KwEnd> &map = keyword_map_of_edition(options);
    keyword_map = map.data();
    if (!options.declspec)
        return;
    /* one pair of parentheses apart, it is __attribute__ */
    keyword_map_declspec = map;
    keyword_map_declspec[KW___declspec] = KW___attribute__;
    keyword_map_declspec[KW__declspec] = KW___attribute__;
    keyword_map = keyword_map_declspec.data();
}

void keyword_table_init()
{
    static const auto types = std::to_array<const uint16_t>({
        KW_void,          KW_char,        KW_short,        KW_int,
        KW_long,          KW_float,       KW_double,       KW_signed,
        KW_unsigned,      KW__Bool,       KW__Complex,     KW___complex__,
        KW___complex,     KW_struct,      KW_union,        KW_enum,
        KW_const,         KW_volatile,    KW_restrict,     KW__Atomic,
        KW_typeof,        KW___typeof__,  KW___typeof,     KW___typeof_unqual__,
        KW___const__,     KW___const,     KW___signed__,   KW___signed,
        KW___volatile__,  KW___volatile,  KW___restrict__, KW___restrict,
        KW___int128,      KW__BitInt,     KW__ExtInt,      KW__Float16,
        KW___bf16,        KW___fp16,      KW___float128,   KW__Alignas,
        KW___attribute__, KW___attribute, KW___auto_type,
    });
    static const auto decls = std::to_array<const uint16_t>({
        KW_typedef,
        KW_extern,
        KW_static,
        KW_auto,
        KW_register,
        KW_inline,
        KW___inline__,
        KW___inline,
        KW__Noreturn,
        KW__Thread_local,
        KW___thread,
        KW__Static_assert,
    });

    for (int i = KW_auto; i <= KW_thread_local; i++)
        keyword_class[static_cast<size_t>(i)] = CcKeywordClassKeyword;
    /* C23 keywords that are plain identifiers in gnu11 */
    keyword_class[KW_bool] = keyword_class[KW_true] = keyword_class[KW_false] =
        0;
    keyword_class[KW_nullptr] = keyword_class[KW_alignof] =
        keyword_class[KW_alignas] = 0;
    keyword_class[KW_thread_local] = keyword_class[KW_static_assert] = 0;
    keyword_class[KW_typeof_unqual] = keyword_class[KW_constexpr] = 0;
    for (auto type : types)
        keyword_class[type] |=
            CcKeywordClassStartsType | CcKeywordClassStartsDeclaration;
    for (auto decl : decls)
        keyword_class[decl] |= CcKeywordClassStartsDeclaration;
    for (uint32_t i = 0; i < KwEnd; i++)
        keyword_map_gnu[i] = keyword_map_c23[i] =
            (keyword_class[i] & CcKeywordClassKeyword)
                ? static_cast<uint16_t>(i)
                : 0;
    /* Legacy Clang spelling is the same type in every language mode. */
    keyword_map_gnu[KW__ExtInt] = keyword_map_c23[KW__ExtInt] = KW__BitInt;
    /* C23 keywords: the GNU keyword with the same meaning, or their own */
    keyword_map_c23[KW_bool] = KW__Bool;
    keyword_map_c23[KW_alignas] = KW__Alignas;
    keyword_map_c23[KW_alignof] = KW__Alignof;
    keyword_map_c23[KW_static_assert] = KW__Static_assert;
    keyword_map_c23[KW_thread_local] = KW__Thread_local;
    keyword_map_c23[KW_typeof_unqual] = KW___typeof_unqual__;
    keyword_map_c23[KW_true] = KW_true;
    keyword_map_c23[KW_false] = KW_false;
    keyword_map_c23[KW_nullptr] = KW_nullptr;
    keyword_map_c23[KW_constexpr] = KW_constexpr;
    keyword_class[KW_constexpr] =
        CcKeywordClassKeyword |
        CcKeywordClassStartsDeclaration; /* (reached only through cc_keyword_map_c23) */
    keyword_class[KW_true] = keyword_class[KW_false] =
        keyword_class[KW_nullptr] = CcKeywordClassKeyword;
    /* -std=c89..c17: GNU's own spellings are identifiers (clang: typeof, asm) */
    keyword_map_iso = keyword_map_gnu;
    keyword_map_iso[KW_typeof] = keyword_map_iso[KW_asm] = 0;
    /* C99's keywords are identifiers in C90; `inline` is one of GNU C90's */
    keyword_map_gnu89 = keyword_map_gnu;
    keyword_map_c89 = keyword_map_iso;
    keyword_map_gnu89[KW_restrict] = 0;
    keyword_map_c89[KW_restrict] = 0;
    keyword_map_c89[KW_inline] = 0;
}

VNOINLINE void token_fetch_directive(Context *c, pp::Ptok *t)
{
    do {
        if (declaration_cache_is_stale(c)) [[unlikely]]
            declaration_cache_materialize(
                c); /* (the pragma acts on the real state) */
        pragma_parse(c, t);
        if (c->lz_on) [[unlikely]]
            token_fetch_lazy(c, t);
        else
            pp::token_next(c->p, t);
    } while (t->kind == pp::PpTokenKindDirectiveLine);
}

/* a lazy body's next token (lazy.c), LEX_TOKEN_EOF after its '}' */
VNOINLINE void token_fetch_lazy(Context *c, pp::Ptok *t)
{

    if (c->lz_hc && c->lzz.k <= c->lzz.close) {
        pp::lazy_body_token_get(c->p, &c->lzz, t);
        c->lze = t->loc; /* (the LEX_TOKEN_EOF's location) */
        return;
    }
    if (c->lz_hc) {
        memset(t, 0, sizeof(*t));
        t->kind = lex::LexTokenEof;
        t->s = "";
        t->loc = c->lze;
        return;
    }
    if (c->lzc >= c->lze) {
        memset(t, 0, sizeof(*t));
        t->kind = lex::LexTokenEof;
        t->s = "";
        if (c->lze) {
            t->loc = c->lzt[c->lze - 1].loc;
        } else {
            t->loc = 0;
        }
        return;
    }
    const LazyToken *z = &c->lzt[c->lzc++];
    t->kind = z->kind;
    t->flags = z->flags;
    t->loc = z->loc;
    t->ctr = 0;
    t->len = z->len;
    if (z->kind == lex::LexTokenIdentifier) {
        t->id = z->v;
        t->s = port::intern_ents[z->v].s;
    } else {
        t->id = 0;
        t->s = c->lzs + z->v;
    }
}

void token_fetch_out_of_line(Context *c, pp::Ptok *t)
{
    token_fetch(c, t);
}

pp::Ptok *token_peek(Context *c, int k)
{
    /* tk[0..ntk) may point into pp's tmp arena: keep it while looking ahead */
    if (c->ntk <= k) {
        pp::temporary_hold(c->p, 1);
        while (c->ntk <= k)
            token_fetch(c, &c->tk[c->ntk++]);
        pp::temporary_hold(c->p, 0);
    }
    return &c->tk[k];
}

/* drop tk[0] with lookahead queued: fixed-size copies (a libc memmove costs more) */
VNOINLINE void token_next_shift(Context *c)
{
    c->tk[0] = c->tk[1];
    if (c->ntk > 2) {
        c->tk[1] = c->tk[2];
        if (c->ntk > 3)
            c->tk[2] = c->tk[3];
    }
    c->ntk--;
}

const char *token_spelling(const pp::Ptok *t, char *buf, size_t cap)
{
    size_t n = 0;
    char *tmp = VALLOCA(char, t->len + 1);

    if (t->kind == lex::LexTokenEof)
        return "end of file";
    const char *s = pp::token_spell(t, tmp, &n);
    if (n >= cap)
        n = cap - 1;
    memcpy(buf, s, n);
    buf[n] = 0;
    return buf;
}

/* the failure path out of line: tokspell's buffer (a VLA) made every call set up a frame */
/* clang's ExpectAndConsume: a missing punctuator is reported at the end of the
   previous token, with the insertion as a fix-it (the closers of a delimiter pair
   are cc_token_expect_match: at the token, as clang's BalancedDelimiterTracker) */
VNOINLINE VCOLD VNORETURN void token_expect_fail(Context *c, const char *what)
{
    size_t n = strlen(what);

    if (n >= 3 && n <= 5 && what[0] == '\'' && what[n - 1] == '\'' &&
        c->previous.loc && !(c->previous.flags & pp::PpTokenFlagFromMacro)) {
        uint32_t e = pp::token_end_find(c->p, c->previous.loc);
        char *s = static_cast<char *>(heap_allocate(c, n - 1));
        diag::Fixit fx = {
            .b = e, .e = e, .s = s, .app = diag::ApplicabilityMaybe};

        memcpy(s, what + 1, n - 2), s[n - 2] = 0;
        report(c, "error", e, {}, common::vspan(&fx, 1), "expected %s", what);
        recovery_jump(c);
    }
    report_fatal(c, c->tk[0].loc, "expected %s", what);
}

VNOINLINE VCOLD VNORETURN void token_expect_here_fail(Context *c,
                                                      const char *what)
{
    report(c, "error", c->tk[0].loc, {}, {}, "expected %s", what);
    recovery_jump(c);
}

/* clang's "expected '(' after 'if'": at the token, for the statements' conditions */
VNOINLINE VCOLD VNORETURN void token_expect_left_paren_fail(Context *c,
                                                            const char *kw)
{
    report(c, "error", c->tk[0].loc, {}, {}, "expected '(' after '%s'", kw);
    recovery_jump(c);
}

/* "expected ';' after X": reported at the end of the previous token with a
   fix-it, like clang; parsing goes on as if the ';' were there.  True when the ';'
   is missing and nothing stands in for it (clang's ExpectAndConsumeSemi failing) */
/* a ';' inserted after the previous token: machine-applicable at the end of a line (the next
   token starts one, and is no '{' that would begin a function's body), a guess otherwise
   ("struct s a b", "int fint x)": the mutation corpus, D6) */
int token_semicolon_approximate(Context *c)
{
    if ((c->tk[0].flags & lex::LexTokenFlagLineStart) &&
        c->tk[0].kind != lex::LexTokenLeftBrace) {
        return diag::ApplicabilityMachine;
    }
    return diag::ApplicabilityMaybe;
}

bool token_expect_semicolon(Context *c, const char *after)
{
    uint32_t e = 0;
    diag::Fixit fx{};

    if (c->tk[0].kind == lex::LexTokenSemicolon) [[likely]] {
        next(c);
        return false;
    }
    if ((c->tk[0].kind == lex::LexTokenRightParen ||
         c->tk[0].kind == lex::LexTokenRightSquare) &&
        token_peek(c, 1)->kind == lex::LexTokenSemicolon) {
        /* clang: "f);": the stray ')' (or ']') and the ';' are consumed */
        diag::Fixit fx2 = {
            .b = c->tk[0].loc,
            .e = c->tk[0].loc + 1,
            .s = "",
            .app = diag::ApplicabilityMaybe}; /* (or a '(' was lost) */

        report(
            c, "error", c->tk[0].loc, {},
            common::vspan(&fx2, !(c->tk[0].flags & pp::PpTokenFlagFromMacro)),
            "extraneous '%s' before ';'",
            c->tk[0].kind == lex::LexTokenRightParen ? ")" : "]");
        next(c), next(c);
        return false;
    }
    if (c->for_head) {
        /* clang: at the token, no fix-it, on as if it were there */
        report(c, "error", c->tk[0].loc, {}, {},
               "expected ';' in 'for' statement specifier");
        return false;
    }
    if (c->tk[0].kind == lex::LexTokenComma ||
        c->tk[0].kind == lex::LexTokenColon) {
        /* clang's common typo: ',' or ':' for ';', replaced; parsing goes on after it */
        e = c->tk[0].loc;
        fx = VCC_LITERAL(diag::Fixit, e, pp::token_end_find(c->p, e), ";",
                         diag::ApplicabilityMachine);
        report(c, "error", e, {}, common::vspan(&fx, 1), "expected ';' %s",
               after);
        next(c);
        return false;
    }
    e = pp::token_end_find(c->p, c->previous.loc);
    fx = VCC_LITERAL(diag::Fixit, e, e, ";",
                     (uint8_t)(token_semicolon_approximate(c)));
    report(c, "error", e, {}, common::vspan(&fx, 1), "expected ';' %s", after);
    return true;
}

/* clang's isNotExpressionStart: after a ',' this ends the expression, the ',' being a
   typo for ';' (cc_token_expect_semicolon reports it) */
bool token_is_not_expression_start(Context *c, const pp::Ptok *t)
{

    if (t->kind == lex::LexTokenLeftBrace || t->kind == lex::LexTokenRightBrace)
        return true;
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    int kw = token_keyword(t);
    if (kw == KW_for || kw == KW_while || kw == KW_if || kw == KW_else ||
        kw == KW_goto)
        return true;
    if (kw == KW___extension__ || kw == KW___attribute__ ||
        kw == KW___attribute)
        return false;
    return token_is_declaration_start(c, t);
}

/* could t start a declarator after a ',' in a declaration (clang's MightBeDeclarator) */
static bool token_might_be_declarator(Context *c, const pp::Ptok *t)
{

    if (t->kind == lex::LexTokenStar || t->kind == lex::LexTokenLeftParen ||
        t->kind == lex::LexTokenLeftSquare)
        return true;
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    int kw = token_keyword(t);
    if (kw == KW___attribute__ || kw == KW___attribute)
        return true;
    return !kw && !symbol_is_typedef_identifier(c, t->id);
}

/* clang's ParseDeclGroup: a ',' that ends a line, followed by something that cannot
   start a declarator, was meant as ';'.  Reported and consumed: the declaration ends */
bool declaration_comma_typo(Context *c)
{
    uint32_t l = c->tk[0].loc;

    if (c->tk[0].kind != lex::LexTokenComma)
        return false;
    const pp::Ptok *t = token_peek(c, 1);
    if (!(t->flags & lex::LexTokenFlagLineStart) ||
        token_might_be_declarator(c, t))
        return false;
    diag::Fixit fx = VCC_LITERAL(diag::Fixit, l, pp::token_end_find(c->p, l),
                                 ";", diag::ApplicabilityMachine);
    report(c, "error", l, {}, common::vspan(&fx, 1),
           "expected ';' at end of declaration");
    next(c);
    return true;
}

} // namespace cc

} // extern "C++"
