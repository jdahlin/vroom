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

uint8_t keyword_class[cc::KwEnd];
uint16_t keyword_map_gnu[cc::KwEnd], keyword_map_c23[cc::KwEnd],
    keyword_map_iso[cc::KwEnd], keyword_map_gnu89[cc::KwEnd],
    keyword_map_c89[cc::KwEnd];
constinit thread_local const uint16_t *keyword_map = cc::keyword_map_gnu;

void keyword_table_init()
{
    static const auto types = std::to_array<const uint16_t>({
        cc::KW_void,         cc::KW_char,          cc::KW_short,
        cc::KW_int,          cc::KW_long,          cc::KW_float,
        cc::KW_double,       cc::KW_signed,        cc::KW_unsigned,
        cc::KW__Bool,        cc::KW__Complex,      cc::KW___complex__,
        cc::KW___complex,    cc::KW_struct,        cc::KW_union,
        cc::KW_enum,         cc::KW_const,         cc::KW_volatile,
        cc::KW_restrict,     cc::KW__Atomic,       cc::KW_typeof,
        cc::KW___typeof__,   cc::KW___typeof,      cc::KW___typeof_unqual__,
        cc::KW___const__,    cc::KW___const,       cc::KW___signed__,
        cc::KW___signed,     cc::KW___volatile__,  cc::KW___volatile,
        cc::KW___restrict__, cc::KW___restrict,    cc::KW___int128,
        cc::KW__BitInt,      cc::KW__ExtInt,       cc::KW__Float16,
        cc::KW___bf16,       cc::KW___fp16,        cc::KW___float128,
        cc::KW__Alignas,     cc::KW___attribute__, cc::KW___attribute,
        cc::KW___auto_type,
    });
    static const auto decls = std::to_array<const uint16_t>({
        cc::KW_typedef,
        cc::KW_extern,
        cc::KW_static,
        cc::KW_auto,
        cc::KW_register,
        cc::KW_inline,
        cc::KW___inline__,
        cc::KW___inline,
        cc::KW__Noreturn,
        cc::KW__Thread_local,
        cc::KW___thread,
        cc::KW__Static_assert,
    });

    for (int i = cc::KW_auto; i <= cc::KW_thread_local; i++)
        cc::keyword_class[i] = cc::CcKeywordClassKeyword;
    /* C23 keywords that are plain identifiers in gnu11 */
    cc::keyword_class[cc::KW_bool] = cc::keyword_class[cc::KW_true] =
        cc::keyword_class[cc::KW_false] = 0;
    cc::keyword_class[cc::KW_nullptr] = cc::keyword_class[cc::KW_alignof] =
        cc::keyword_class[cc::KW_alignas] = 0;
    cc::keyword_class[cc::KW_thread_local] =
        cc::keyword_class[cc::KW_static_assert] = 0;
    cc::keyword_class[cc::KW_typeof_unqual] =
        cc::keyword_class[cc::KW_constexpr] = 0;
    for (auto type : types)
        cc::keyword_class[type] |=
            cc::CcKeywordClassStartsType | cc::CcKeywordClassStartsDeclaration;
    for (auto decl : decls)
        cc::keyword_class[decl] |= cc::CcKeywordClassStartsDeclaration;
    for (int i = 0; i < cc::KwEnd; i++)
        cc::keyword_map_gnu[i] = cc::keyword_map_c23[i] =
            (cc::keyword_class[i] & cc::CcKeywordClassKeyword)
                ? static_cast<uint16_t>(i)
                : 0;
    /* Legacy Clang spelling is the same type in every language mode. */
    cc::keyword_map_gnu[cc::KW__ExtInt] = cc::keyword_map_c23[cc::KW__ExtInt] =
        cc::KW__BitInt;
    /* C23 keywords: the GNU keyword with the same meaning, or their own */
    cc::keyword_map_c23[cc::KW_bool] = cc::KW__Bool;
    cc::keyword_map_c23[cc::KW_alignas] = cc::KW__Alignas;
    cc::keyword_map_c23[cc::KW_alignof] = cc::KW__Alignof;
    cc::keyword_map_c23[cc::KW_static_assert] = cc::KW__Static_assert;
    cc::keyword_map_c23[cc::KW_thread_local] = cc::KW__Thread_local;
    cc::keyword_map_c23[cc::KW_typeof_unqual] = cc::KW___typeof_unqual__;
    cc::keyword_map_c23[cc::KW_true] = cc::KW_true;
    cc::keyword_map_c23[cc::KW_false] = cc::KW_false;
    cc::keyword_map_c23[cc::KW_nullptr] = cc::KW_nullptr;
    cc::keyword_map_c23[cc::KW_constexpr] = cc::KW_constexpr;
    cc::keyword_class[cc::KW_constexpr] =
        cc::CcKeywordClassKeyword |
        cc::CcKeywordClassStartsDeclaration; /* (reached only through cc_keyword_map_c23) */
    cc::keyword_class[cc::KW_true] = cc::keyword_class[cc::KW_false] =
        cc::keyword_class[cc::KW_nullptr] = cc::CcKeywordClassKeyword;
    /* -std=c89..c17: GNU's own spellings are identifiers (clang: typeof, asm) */
    memcpy(cc::keyword_map_iso, cc::keyword_map_gnu,
           sizeof(cc::keyword_map_iso));
    cc::keyword_map_iso[cc::KW_typeof] = cc::keyword_map_iso[cc::KW_asm] = 0;
    /* C99's keywords are identifiers in C90; `inline` is one of GNU C90's */
    memcpy(cc::keyword_map_gnu89, cc::keyword_map_gnu,
           sizeof(cc::keyword_map_gnu89));
    memcpy(cc::keyword_map_c89, cc::keyword_map_iso,
           sizeof(cc::keyword_map_c89));
    cc::keyword_map_gnu89[cc::KW_restrict] = 0;
    cc::keyword_map_c89[cc::KW_restrict] = 0;
    cc::keyword_map_c89[cc::KW_inline] = 0;
}

VNOINLINE void token_fetch_directive(cc::Context *c, pp::Ptok *t)
{
    do {
        if (cc::declaration_cache_is_stale(c)) [[unlikely]]
            cc::declaration_cache_materialize(
                c); /* (the pragma acts on the real state) */
        cc::pragma_parse(c, t);
        if (c->lz_on) [[unlikely]]
            cc::token_fetch_lazy(c, t);
        else
            pp::token_next(c->p, t);
    } while (t->kind == pp::PpTokenKindDirectiveLine);
}

/* a lazy body's next token (lazy.c), LEX_TOKEN_EOF after its '}' */
VNOINLINE void token_fetch_lazy(cc::Context *c, pp::Ptok *t)
{
    const cc::LazyToken *z = nullptr;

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
    z = &c->lzt[c->lzc++];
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

void token_fetch_out_of_line(cc::Context *c, pp::Ptok *t)
{
    cc::token_fetch(c, t);
}

pp::Ptok *token_peek(cc::Context *c, int k)
{
    /* tk[0..ntk) may point into pp's tmp arena: keep it while looking ahead */
    if (c->ntk <= k) {
        pp::temporary_hold(c->p, 1);
        while (c->ntk <= k)
            cc::token_fetch(c, &c->tk[c->ntk++]);
        pp::temporary_hold(c->p, 0);
    }
    return &c->tk[k];
}

/* drop tk[0] with lookahead queued: fixed-size copies (a libc memmove costs more) */
VNOINLINE void token_next_shift(cc::Context *c)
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
    const char *s = nullptr;

    if (t->kind == lex::LexTokenEof)
        return "end of file";
    s = pp::token_spell(t, tmp, &n);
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
VNOINLINE VCOLD VNORETURN void token_expect_fail(cc::Context *c,
                                                 const char *what)
{
    size_t n = strlen(what);

    if (n >= 3 && n <= 5 && what[0] == '\'' && what[n - 1] == '\'' &&
        c->previous.loc && !(c->previous.flags & pp::PpTokenFlagFromMacro)) {
        uint32_t e = pp::token_end_find(c->p, c->previous.loc);
        char *s = static_cast<char *>(cc::heap_allocate(c, n - 1));
        diag::Fixit fx = {
            .b = e, .e = e, .s = s, .app = diag::ApplicabilityMaybe};

        memcpy(s, what + 1, n - 2), s[n - 2] = 0;
        cc::report(c, "error", e, nullptr, 0, &fx, 1, "expected %s", what);
        cc::recovery_jump(c);
    }
    cc::report_fatal(c, c->tk[0].loc, "expected %s", what);
}

VNOINLINE VCOLD VNORETURN void token_expect_here_fail(cc::Context *c,
                                                      const char *what)
{
    cc::report(c, "error", c->tk[0].loc, nullptr, 0, nullptr, 0, "expected %s",
               what);
    cc::recovery_jump(c);
}

/* clang's "expected '(' after 'if'": at the token, for the statements' conditions */
VNOINLINE VCOLD VNORETURN void token_expect_left_paren_fail(cc::Context *c,
                                                            const char *kw)
{
    cc::report(c, "error", c->tk[0].loc, nullptr, 0, nullptr, 0,
               "expected '(' after '%s'", kw);
    cc::recovery_jump(c);
}

/* "expected ';' after X": reported at the end of the previous token with a
   fix-it, like clang; parsing goes on as if the ';' were there.  True when the ';'
   is missing and nothing stands in for it (clang's ExpectAndConsumeSemi failing) */
/* a ';' inserted after the previous token: machine-applicable at the end of a line (the next
   token starts one, and is no '{' that would begin a function's body), a guess otherwise
   ("struct s a b", "int fint x)": the mutation corpus, D6) */
int token_semicolon_approximate(cc::Context *c)
{
    if ((c->tk[0].flags & lex::LexTokenFlagLineStart) &&
        c->tk[0].kind != lex::LexTokenLeftBrace) {
        return diag::ApplicabilityMachine;
    }
    return diag::ApplicabilityMaybe;
}

bool token_expect_semicolon(cc::Context *c, const char *after)
{
    uint32_t e = 0;
    diag::Fixit fx{};

    if (c->tk[0].kind == lex::LexTokenSemicolon) [[likely]] {
        cc::next(c);
        return false;
    }
    if ((c->tk[0].kind == lex::LexTokenRightParen ||
         c->tk[0].kind == lex::LexTokenRightSquare) &&
        cc::token_peek(c, 1)->kind == lex::LexTokenSemicolon) {
        /* clang: "f);": the stray ')' (or ']') and the ';' are consumed */
        diag::Fixit fx2 = {
            .b = c->tk[0].loc,
            .e = c->tk[0].loc + 1,
            .s = "",
            .app = diag::ApplicabilityMaybe}; /* (or a '(' was lost) */

        const char *selected = nullptr;
        if (c->tk[0].kind == lex::LexTokenRightParen) {
            selected = ")";
        } else {
            selected = "]";
        }
        cc::report(c, "error", c->tk[0].loc, nullptr, 0, &fx2,
                   !(c->tk[0].flags & pp::PpTokenFlagFromMacro),
                   "extraneous '%s' before ';'", selected);
        cc::next(c), cc::next(c);
        return false;
    }
    if (c->for_head) {
        /* clang: at the token, no fix-it, on as if it were there */
        cc::report(c, "error", c->tk[0].loc, nullptr, 0, nullptr, 0,
                   "expected ';' in 'for' statement specifier");
        return false;
    }
    if (c->tk[0].kind == lex::LexTokenComma ||
        c->tk[0].kind == lex::LexTokenColon) {
        /* clang's common typo: ',' or ':' for ';', replaced; parsing goes on after it */
        e = c->tk[0].loc;
        fx = VCC_LITERAL(diag::Fixit, e, pp::token_end_find(c->p, e), ";",
                         diag::ApplicabilityMachine);
        cc::report(c, "error", e, nullptr, 0, &fx, 1, "expected ';' %s", after);
        cc::next(c);
        return false;
    }
    e = pp::token_end_find(c->p, c->previous.loc);
    fx = VCC_LITERAL(diag::Fixit, e, e, ";",
                     (uint8_t)(cc::token_semicolon_approximate(c)));
    cc::report(c, "error", e, nullptr, 0, &fx, 1, "expected ';' %s", after);
    return true;
}

/* clang's isNotExpressionStart: after a ',' this ends the expression, the ',' being a
   typo for ';' (cc_token_expect_semicolon reports it) */
bool token_is_not_expression_start(cc::Context *c, const pp::Ptok *t)
{
    int kw = 0;

    if (t->kind == lex::LexTokenLeftBrace || t->kind == lex::LexTokenRightBrace)
        return true;
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    kw = cc::token_keyword(t);
    if (kw == cc::KW_for || kw == cc::KW_while || kw == cc::KW_if ||
        kw == cc::KW_else || kw == cc::KW_goto)
        return true;
    if (kw == cc::KW___extension__ || kw == cc::KW___attribute__ ||
        kw == cc::KW___attribute)
        return false;
    return cc::token_is_declaration_start(c, t);
}

/* could t start a declarator after a ',' in a declaration (clang's MightBeDeclarator) */
static bool token_might_be_declarator(cc::Context *c, const pp::Ptok *t)
{
    int kw = 0;

    if (t->kind == lex::LexTokenStar || t->kind == lex::LexTokenLeftParen ||
        t->kind == lex::LexTokenLeftSquare)
        return true;
    if (t->kind != lex::LexTokenIdentifier)
        return false;
    kw = cc::token_keyword(t);
    if (kw == cc::KW___attribute__ || kw == cc::KW___attribute)
        return true;
    return !kw && !cc::symbol_is_typedef_identifier(c, t->id);
}

/* clang's ParseDeclGroup: a ',' that ends a line, followed by something that cannot
   start a declarator, was meant as ';'.  Reported and consumed: the declaration ends */
bool declaration_comma_typo(cc::Context *c)
{
    uint32_t l = c->tk[0].loc;
    const pp::Ptok *t = nullptr;
    diag::Fixit fx{};

    if (c->tk[0].kind != lex::LexTokenComma)
        return false;
    t = cc::token_peek(c, 1);
    if (!(t->flags & lex::LexTokenFlagLineStart) ||
        cc::token_might_be_declarator(c, t))
        return false;
    fx = VCC_LITERAL(diag::Fixit, l, pp::token_end_find(c->p, l), ";",
                     diag::ApplicabilityMachine);
    cc::report(c, "error", l, nullptr, 0, &fx, 1,
               "expected ';' at end of declaration");
    cc::next(c);
    return true;
}

} // namespace cc

} // extern "C++"
