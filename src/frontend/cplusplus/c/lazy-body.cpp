/* vcc front end: lazy bodies (cc::LazyToken in context.h) */
module;

#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- lazy bodies ---------------- */

static std::atomic<uint64_t> lazy_body_kept_functions, lazy_body_kept_tokens,
    lazy_body_parsed_functions, lazy_body_parsed_tokens,
    lazy_body_header_cache_functions;
static int lazy_body_disabled = -1;

void lazy_body_statistics(char *buf, size_t n)
{
    snprintf(
        buf, n,
        "lazy bodies: %llu kept (%.1f M tokens; %llu in the header "
        "cache), %llu parsed (%.1f M tokens)",
        static_cast<unsigned long long>(cc::lazy_body_kept_functions),
        cc::lazy_body_kept_tokens / 1e6,
        static_cast<unsigned long long>(cc::lazy_body_header_cache_functions),
        static_cast<unsigned long long>(cc::lazy_body_parsed_functions),
        cc::lazy_body_parsed_tokens / 1e6);
}

/* n lazy bodies appended by a declaration replay (frontend/cplusplus/c/replay.cpp): counted as kept */
void lazy_body_replayed(
    common::VspanRange<const cc::LazyFunction> lazy_function)
{
    for (const auto &function : lazy_function) {
        std::atomic_fetch_add_explicit(&cc::lazy_body_kept_functions, 1,
                                       std::memory_order_relaxed);
        std::atomic_fetch_add_explicit(&cc::lazy_body_kept_tokens,
                                       function.z.close - function.z.open + 1,
                                       std::memory_order_relaxed);
        std::atomic_fetch_add_explicit(&cc::lazy_body_header_cache_functions, 1,
                                       std::memory_order_relaxed);
    }
}

/* a definition whose code only exists if something references it, from a header */
bool lazy_body_eligible(cc::Context *c, uint32_t s, const cc::Declarator *d)
{
    const cc::Sym *y = &c->syms[s];
    const Attrs *a = nullptr;
    if (y->attrs) {
        a = &c->attr[y->attrs];
    } else {
        a = nullptr;
    }

    int off =
        std::atomic_ref(cc::lazy_body_disabled).load(std::memory_order_relaxed);

    if (off < 0) [[unlikely]] /* (threads race to set it: same value) */
        std::atomic_ref(cc::lazy_body_disabled)
            .store(off = getenv("VCC_EAGER") != nullptr,
                   std::memory_order_relaxed);
    if (!c->prototype_tags
             .empty()) /* (its parameter list declared tags the body sees: cc_function_definition_parse binds them) */
        return false;
    if (off || y->kind != cc::AstSymbolFunction ||
        y->sc != cc::AstStorageStatic ||
        (y->flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagAttributeUsed |
                     cc::AstSymbolFlagOverload)))
        return false;
    if (a && (a->used || a->constructor || a->destructor || a->alias))
        return false;
    if (c->lz_on || c->ntk != 1)
        return false; /* (lookahead past the '{': never at a definition) */
    /* (#pragma pack: cc_lazy_body_parse gives the body the value in force here, cc_lazy_function.pack) */
    return !pp::location_is_in_main_file(c->p, d->loc);
}

void lazy_body_token_append(cc::Context *c, const pp::Ptok *t)
{
    cc::LazyToken *z = &c->lzt[c->nlzt++];

    z->loc = t->loc;
    z->kind = t->kind;
    z->len = t->len;
    if (t->kind == lex::LexTokenIdentifier) {
        z->v = t->id;
        z->flags =
            t->flags &
            ~lex::
                LexTokenFlagSpliced; /* (the interned spelling has no splices) */
        z->len = port::intern_ents[t->id].len;
    } else {
        z->v = c->nlzs;
        z->flags = t->flags;
        char *d = c->lzs + c->nlzs;
        const char *q = t->s;
        uint32_t n = t->len;

        if (n <= 3)
            [[likely]] { /* punctuators, most numbers: no memcpy call (a stub on Darwin) */
            if (n)
                d[0] = q[0];
            if (n > 1)
                d[1] = q[1];
            if (n > 2)
                d[2] = q[2];
        } else {
            memcpy(d, q, n);
        }
        d[n] = 0;
        c->nlzs += t->len + 1;
    }
}

static void lazy_body_parse(cc::Context *c, uint32_t i);

/* tk[0] is the body's '{': keep the tokens through its '}' */
void lazy_body_capture(cc::Context *c, uint32_t s, const cc::Declarator *d)
{
    uint32_t i = c->nlzf++, depth = 0;
    cc::LazyFunction *function = &c->lzf[i];
    pp::Ptok t{};
    bool eof = false;

    *function =
        VCC_LITERAL(cc::LazyFunction, s, c->nlzt, 0, c->nsym, d->name, d->loc,
                    d->psyms, d->npsyms, d->plb, d->ple, 0, 0, {0},
                    c->npack ? c->pack[c->npack - 1] : 0, c->fp_state);
    if (pp::lazy_body_skip(c->p, &c->tk[0], &function->z)) {
        /* replayed from the header cache: the entry has the tokens, nothing passes through */
        function->hc = 1;
        c->syms[s].flags |= cc::AstSymbolFlagDefined | cc::AstSymbolFlagLazy;
        std::atomic_fetch_add_explicit(&cc::lazy_body_kept_functions, 1,
                                       std::memory_order_relaxed);
        std::atomic_fetch_add_explicit(&cc::lazy_body_kept_tokens,
                                       function->z.close - function->z.open + 1,
                                       std::memory_order_relaxed);
        std::atomic_fetch_add_explicit(&cc::lazy_body_header_cache_functions, 1,
                                       std::memory_order_relaxed);
        c->previous.loc = function->z.rloc;
        c->previous.flags = function->z.rflags;
        cc::token_fetch(c, &c->tk[0]);
        c->ntk = 1;
        return;
    }
    cc::lazy_body_token_append(c, &c->tk[0]); /* '{' */
    depth = 1;
    for (;;) {
        pp::token_next(
            c->p,
            &t); /* raw: #pragma comes along as PP_TOKEN_KIND_DIRECTIVE_LINE, applied when parsed */
        if (t.kind == lex::LexTokenEof) {
            eof = true;
            break;
        }
        cc::lazy_body_token_append(c, &t);
        depth += t.kind == lex::LexTokenLeftBrace;
        depth -= t.kind == lex::LexTokenRightBrace;
        if (!depth)
            break;
    }
    function->ntk = c->nlzt - function->tk;
    c->syms[s].flags |= cc::AstSymbolFlagDefined | cc::AstSymbolFlagLazy;
    std::atomic_fetch_add_explicit(&cc::lazy_body_kept_functions, 1,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&cc::lazy_body_kept_tokens, function->ntk,
                                   std::memory_order_relaxed);
    if (eof) {
        /* an unterminated body: parse it now, for clang's diagnostics */
        cc::lazy_body_parse(c, i);
        c->tk[0] = t;
        c->ntk = 1;
        return;
    }
    c->previous.loc = c->lzt[c->nlzt - 1].loc;
    c->previous.flags = c->lzt[c->nlzt - 1].flags;
    cc::token_fetch(c, &c->tk[0]);
    c->ntk = 1;
}

static void lazy_body_parse(cc::Context *c, uint32_t i)
{
    cc::LazyFunction *function = &c->lzf[i];
    std::array<pp::Ptok, 4> tk;
    int ntk = c->ntk, npack = c->npack;
    uint32_t pack0 = c->pack[0];
    uint8_t fp_state0 = c->fp_state;
    uint64_t packid0 = c->packid[0];
    uint32_t prevloc = c->previous.loc, s = function->sym;
    uint8_t prevflags = c->previous.flags;
    cc::Declarator d{};

    function->done = 1;
    memcpy(tk.data(), c->tk, sizeof(tk));
    memset(&d, 0, sizeof(d));
    d.name = function->name, d.loc = function->loc, d.psyms = function->psyms,
    d.npsyms = function->npsyms;
    d.plb = function->plb, d.ple = function->ple, d.has_func = true;
    c->lz_on = true;
    c->lz_hc = function->hc;
    c->lzz = function->z;
    c->lzc = function->tk,
    c->lze = function->hc ? function->z.base : function->tk + function->ntk;
    c->lz_wm = function->wm;
    if (function->pack) {
        c->npack = 1;
    } else {
        c->npack = 0;
    } /* the #pragma pack of the definition (MinGW-w64's headers are inside one) */
    c->pack[0] = function->pack, c->packid[0] = 0;
    c->fp_state = function->fp_state;
    cc::token_fetch(c, &c->tk[0]);
    c->ntk = 1;
    c->syms[s].flags &= static_cast<uint32_t>(
        ~(cc::AstSymbolFlagDefined | cc::AstSymbolFlagLazy));
    cc::RecoveryPoint *rec = c->rec;

    c->rec = nullptr; /* another token stream: no recovery outside the body */
    cc::function_definition_parse(c, s, &d);
    c->rec = rec;
    if (!cc::token_is(c, lex::LexTokenEof))
        cc::report_error(c, cc::tok(c)->loc, "expected end of function body");
    std::atomic_fetch_add_explicit(&cc::lazy_body_parsed_functions, 1,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(
        &cc::lazy_body_parsed_tokens,
        function->hc ? function->z.close - function->z.open + 1 : function->ntk,
        std::memory_order_relaxed);
    c->lz_on = false;
    c->lz_hc = false;
    c->lz_wm = 0;
    c->npack = npack;
    c->pack[0] = pack0, c->packid[0] = packid0;
    c->fp_state = fp_state0;
    memcpy(c->tk, tk.data(), sizeof(tk));
    c->ntk = ntk;
    c->previous.loc = prevloc;
    c->previous.flags = prevflags;
}

/* after the TU: the lazy bodies something names, until nothing new is named */
void lazy_body_closure(cc::Context *c)
{
    bool more = true;

    if (!c->nlzf)
        return;
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        const cc::Sym *y = &c->syms[c->toplevel[i]];

        if (y->attrs && c->attr[y->attrs].alias) {
            uint32_t t = cc::symbol_global_find(
                c, c->strs[c->attr[y->attrs].alias - 1].s);

            if (t)
                c->syms[t].flags |= cc::AstSymbolFlagReferenced;
        }
    }
    while (more) {
        more = false;
        for (uint32_t i = 0; i < c->nlzf; i++) {
            const cc::LazyFunction *function = &c->lzf[i];
            const cc::Sym *y = &c->syms[function->sym];
            const Attrs *a = nullptr;
            if (y->attrs) {
                a = &c->attr[y->attrs];
            } else {
                a = nullptr;
            }

            if (function->done ||
                !((y->flags &
                   (cc::AstSymbolFlagReferenced | cc::AstSymbolFlagUsed |
                    cc::AstSymbolFlagAddressTaken |
                    cc::AstSymbolFlagAttributeUsed)) ||
                  (a && (a->used || a->constructor || a->destructor))))
                continue;
            cc::lazy_body_parse(c, i);
            more = true;
        }
    }
}

} // namespace cc

} // extern "C++"
