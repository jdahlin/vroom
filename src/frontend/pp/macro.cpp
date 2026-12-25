/* vcc preprocessor: the macro table, #define, content-canonical macros */
#include "common/attributes.h"
#include "pp-internal.h"

/* ---- content-canonical macros (definitions in the main file and <built-in>) ---- */

constexpr auto PP_MACRO_CANONICAL_TABLE_BITS = 18;

namespace pp
{
static std::atomic<const pp::Macro *>
    macro_canonical_table[1u << PP_MACRO_CANONICAL_TABLE_BITS];
const lex::Token macro_empty_body[1] = {0};

static uint32_t macro_hash(const pp::Macro *m)
{
    uint64_t h = m->name * 0x9E3779B97F4A7C15ull ^
                 (static_cast<uint64_t>(m->kind) << 8 | m->flags |
                  static_cast<uint64_t>(m->parameter_count) << 16);

    for (uint32_t j = 0; j < m->body_count; j++) {
        const lex::Token *v = &m->body[j];
        auto x = static_cast<uint32_t>(
            v->kind | (v->flags & (lex::LexTokenFlagSpaceBefore |
                                   lex::LexTokenFlagSpliced))
                          << 8);

        if (m->parameter_indices)
            x |= m->parameter_indices[j] << 16;

        h = (h ^ x) * 0x100000001B3ull;
        h = (h ^ common::intern_hash(m->source + v->off, v->len)) *
            0x100000001B3ull;
    }
    return static_cast<uint32_t>(h ^ h >> 32);
}

static bool macro_is_same(const pp::Macro *a, const pp::Macro *b)
{
    if (a->name != b->name || a->kind != b->kind || a->flags != b->flags ||
        a->parameter_count != b->parameter_count ||
        a->body_count != b->body_count ||
        !a->parameter_indices != !b->parameter_indices)
        return false;
    for (uint32_t j = 0; j < a->body_count; j++) {
        const lex::Token *x = &a->body[j], *y = &b->body[j];

        if (x->kind != y->kind || x->len != y->len ||
            ((x->flags ^ y->flags) &
             (lex::LexTokenFlagSpaceBefore | lex::LexTokenFlagSpliced)) ||
            (a->parameter_indices &&
             a->parameter_indices[j] != b->parameter_indices[j]) ||
            memcmp(a->source + x->off, b->source + y->off, x->len))
            return false;
    }
    return true;
}

/* the shared macro equal to m (m's body may be in per-TU memory) */
static const pp::Macro *macro_canonical_get(const pp::Macro *m)
{
    uint32_t h = pp::macro_hash(m);
    pp::Macro *c = nullptr;

    for (uint32_t i = h >> (32 - PP_MACRO_CANONICAL_TABLE_BITS), k = 0; k < 64;
         i = (i + 1) & ((1u << PP_MACRO_CANONICAL_TABLE_BITS) - 1), k++) {
        const pp::Macro *e = std::atomic_load_explicit(
            &pp::macro_canonical_table[i], std::memory_order_acquire);

        if (!e) {
            if (!c) {
                /* a copy in shared memory: body tokens rebased on a copy of their text */
                uint32_t lo;
                if (m->body_count) {
                    lo = m->body[0].off;
                } else {
                    lo = 0;
                }
                uint32_t hi;
                if (m->body_count) {
                    hi = m->body[m->body_count - 1].off +
                         m->body[m->body_count - 1].len;
                } else {
                    hi = 0;
                }
                char *t =
                    static_cast<char *>(pp::shared_allocate(hi - lo + 64));
                auto *v = static_cast<lex::Token *>(
                    m->body_count
                        ? pp::shared_allocate(m->body_count *
                                              sizeof(lex::Token))
                        : VUNCONST(lex::Token *, pp::macro_empty_body));

                memcpy(t, m->source + lo, hi - lo);
                memset(t + (hi - lo), 0, 64);
                for (uint32_t j = 0; j < m->body_count; j++) {
                    v[j] = m->body[j];
                    v[j].off -= lo;
                }
                c = static_cast<pp::Macro *>(pp::shared_allocate(sizeof(*c)));
                *c = *m;
                c->body = v;
                c->source = t;
                c->hash = h;
                if (m->parameter_list_count) {
                    /* -dM spells the parameters from these tokens: they live in the TU's buffer, which the
                       next job reuses */
                    auto *q = static_cast<lex::Token *>(pp::shared_allocate(
                        m->parameter_list_count * sizeof(lex::Token)));

                    memcpy(q, m->parameter_list,
                           m->parameter_list_count * sizeof(lex::Token));
                    c->parameter_list = q;
                }
                if (m->parameter_indices) {
                    auto *x = static_cast<uint32_t *>(pp::shared_allocate(
                        sizeof(uint32_t) * (m->body_count + 1)));

                    memcpy(x, m->parameter_indices,
                           sizeof(uint32_t) * m->body_count);
                    c->parameter_indices = x;
                }
            }
            if (std::atomic_compare_exchange_strong_explicit(
                    &pp::macro_canonical_table[i], &e, c,
                    std::memory_order_acq_rel, std::memory_order_acquire))
                return c;
        }
        if (e->hash == h && pp::macro_is_same(e, m))
            return e;
    }
    return nullptr; /* table crowded here: keep the per-TU one */
}

/* -Wvariadic-macros (-pedantic): "#define M(args...)"; out of line, pp_macro_define() is hot */
static VNOINLINE VCOLD void macro_named_variadic_warn(pp::Context *p,
                                                      pp::PpContext *c,
                                                      const lex::Token *vt,
                                                      uint32_t b, uint32_t e)
{
    for (uint32_t i = b + 2; i + 1 < e && vt[i].kind != lex::LexTokenRightParen;
         i++)
        if (vt[i].kind == lex::LexTokenIdentifier &&
            vt[i + 1].kind == lex::LexTokenEllipsis) {
            static constexpr const char *const g[] = {"pedantic", nullptr};
            pp::DiagInfo d = {.what = "warning",
                              .loc = c->location + vt[i + 1].off,
                              .r = nullptr,
                              .nr = 0,
                              .fx = nullptr,
                              .nfx = 0,
                              .ms = nullptr,
                              .mlen = 0};

            if (pp::diag_warning_report(
                    p, "variadic-macros", false, g, &d,
                    "named variadic macros are a GNU extension"))
                PP_HEADER_CACHE_REGION_REJECT(
                    p); /* (a replay would not say it) */
            return;
        }
}

/* __VA_OPT__ ( content ), checked where the macro is defined; name: the
   offset of its name */
static bool va_opt_check(pp::Context *p, const pp::PpContext *c,
                         const pp::Macro *m, uint32_t name)
{
    const lex::Token *t = m->body;

    for (uint32_t i = 0; i < m->body_count; i++) {
        if (t[i].kind != lex::LexTokenIdentifier || t[i].id != cc::KwVaOpt)
            continue;
        if (i + 1 >= m->body_count || t[i + 1].kind != lex::LexTokenLeftParen) {
            PP_ERROR(p, c->location + t[i].off,
                     "missing '(' following __VA_OPT__");
            return false;
        }
        uint32_t e = i + 2, depth = 0;

        for (; e < m->body_count; e++) {
            if (t[e].kind == lex::LexTokenIdentifier &&
                t[e].id == cc::KwVaOpt) {
                PP_ERROR(p, c->location + t[e].off,
                         "__VA_OPT__ cannot be nested within its own "
                         "replacement tokens");
                return false;
            }
            if (t[e].kind == lex::LexTokenLeftParen)
                depth++;
            else if (t[e].kind == lex::LexTokenRightParen && !depth--)
                break;
        }
        if (e >= m->body_count) {
            PP_ERROR(p, c->location + name, "unterminated __VA_OPT__ argument");
            return false;
        }
        if (e > i + 2 && t[i + 2].kind == lex::LexTokenHashHash) {
            PP_ERROR(p, c->location + t[i + 2].off,
                     "'##' cannot appear at start of __VA_OPT__ argument");
            return false;
        }
        if (e > i + 2 && t[e - 1].kind == lex::LexTokenHashHash) {
            PP_ERROR(p, c->location + t[e - 1].off,
                     "'##' cannot appear at end of __VA_OPT__ argument");
            return false;
        }
        i = e;
    }
    return true;
}

static VNOINLINE VCOLD void unused_macro_add(pp::Context *p, uint32_t id,
                                             uint32_t loc)
{
    if (p->unused_macro_count == p->unused_macro_capacity) {
        uint32_t capacity = p->unused_macro_capacity * 2 + 32;
        auto *grown = static_cast<pp::UnusedMacro *>(common::arena_alloc(
            &p->permanent_region, capacity * sizeof(pp::UnusedMacro)));

        if (p->unused_macro_count)
            memcpy(grown, p->unused_macros,
                   p->unused_macro_count * sizeof(pp::UnusedMacro));
        p->unused_macros = grown;
        p->unused_macro_capacity = capacity;
    }
    p->unused_macros[p->unused_macro_count++] = {.id = id, .loc = loc};
}

/* the candidate of id, taken off the list: its place in the source, or 0 */
static uint32_t unused_macro_take(pp::Context *p, uint32_t id)
{
    for (uint32_t i = 0; i < p->unused_macro_count; i++)
        if (p->unused_macros[i].id == id) {
            uint32_t loc = p->unused_macros[i].loc;

            p->unused_macro_count--;
            memmove(p->unused_macros + i, p->unused_macros + i + 1,
                    (p->unused_macro_count - i) * sizeof(pp::UnusedMacro));
            return loc;
        }
    return 0;
}

static void unused_macro_warn(pp::Context *p, uint32_t loc)
{
    pp::DiagInfo d = {.what = "warning",
                      .loc = loc,
                      .r = nullptr,
                      .nr = 0,
                      .fx = nullptr,
                      .nfx = 0,
                      .ms = nullptr,
                      .mlen = 0};

    /* (the level is the one where the macro is defined) */
    pp::diag_warning_report(p, "unused-macros", false, nullptr, &d,
                            "macro is not used");
}

VPRIV VNOINLINE void unused_macro_used(pp::Context *p, uint32_t id)
{
    pp::unused_macro_take(p, id);
}

VPRIV VNOINLINE void unused_macro_end(pp::Context *p, uint32_t id)
{
    if (uint32_t loc = pp::unused_macro_take(p, id))
        pp::unused_macro_warn(p, loc);
}

VPRIV VNOINLINE VCOLD void unused_macros_report(pp::Context *p)
{
    uint32_t n = p->unused_macro_count;

    p->unused_macro_count = 0;
    for (uint32_t i = 0; i < n; i++)
        pp::unused_macro_warn(p, p->unused_macros[i].loc);
}

static bool dollar_starts_name(const char *source, const lex::Token &t)
{
    return t.kind == lex::LexTokenIdentifier && t.len > 1 &&
           !(t.flags & lex::LexTokenFlagSpliced) && source[t.off] == '$' &&
           source[t.off + 1] != '$' &&
           !(source[t.off + 1] >= '0' && source[t.off + 1] <= '9');
}

/*
 * assembler-with-cpp: a body's "$name" as '$' and name (dollar_split, for the
 * names that are parameters or pasted).  Returns the tokens [0, *e], [*b, *e)
 * the definition, or vt where no token is split.
 */
static VNOINLINE const lex::Token *
macro_body_dollars_split(pp::Context *p, const char *source,
                         const lex::Token *vt, uint32_t *b, uint32_t *e)
{
    uint32_t split = 0;
    for (uint32_t i = *b + 1; i < *e; i++)
        split += uint32_t{dollar_starts_name(source, vt[i])};
    if (!split)
        return vt;
    auto *out = static_cast<lex::Token *>(common::arena_alloc(
        &p->permanent_region, (*e - *b + split + 1) * sizeof(lex::Token)));
    uint32_t n = 0;
    for (uint32_t i = *b; i <= *e; i++) {
        lex::Token t = vt[i];
        if (i > *b && i < *e && dollar_starts_name(source, t)) {
            lex::Token dollar = t;
            dollar.len = 1;
            dollar.id = 0;
            dollar.kind = lex::LexTokenUnknown;
            out[n++] = dollar;
            t.off++;
            t.len--;
            t.id = common::intern_copy(source + t.off, t.len);
            t.flags &= static_cast<uint8_t>(
                ~(lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore));
        }
        out[n++] = t;
    }
    *b = 0;
    *e = n - 1;
    return out;
}

VPRIV void macro_define(pp::Context *p, pp::PpContext *c, uint32_t b,
                        uint32_t e)
{
    const lex::Token *vt = c->lexed_tokens;
    const pp::Macro *m;
    const char *err;
    uint32_t eoff;
    bool site = c->lex_file != &p->builtin_file &&
                c->file_index != 0; /* a header: one macro per directive */
    std::atomic<const pp::Macro *> *slot;
    if (site) {
        slot = &VUNCONST(pp::Skeleton *, c->skeleton)
                    ->macros[c->next_directive - 1];
    } else {
        slot = nullptr;
    }

    if (b >= e || vt[b].kind != lex::LexTokenIdentifier) {
        PP_ERROR(p, c->location + vt[b - 1].off,
                 "macro name must be an identifier");
        return;
    }
    if (vt[b].id == cc::KW_defined) {
        PP_ERROR(p, c->location + vt[b].off,
                 "'defined' cannot be used as a macro name");
        return;
    }
    if (pp::alternative_token_macro_name(p, vt[b].id, c->location + vt[b].off))
        return;
    if (p->options->asm_mode) {
        const lex::Token *split =
            pp::macro_body_dollars_split(p, c->source, vt, &b, &e);
        if (split != vt) {
            /* (C's definition at this place has other tokens) */
            site = false;
            slot = nullptr;
            vt = split;
        }
    }
    if (slot) {
        m = std::atomic_load_explicit(slot, std::memory_order_acquire);
    } else {
        m = nullptr;
    }
    if (!m || (m->flags & pp::PpMacroFlagUnknownToken))
        [[unlikely]] /* -Winvalid-pp-token (a cached site knows it has none) */
        for (uint32_t i = b + 1; i < e; i++)
            if (vt[i].kind == lex::LexTokenUnknown) [[unlikely]]
                pp::token_invalid_report(p, c->source + vt[i].off, vt[i].len,
                                         c->location + vt[i].off);
    if (!m) {
        /* a cached header's record knows a definition by its address: one
           shared by its site, or one no later TU's can have.  C makes the
           others canonical below; C++ keeps its own (where they are written)
           and allocates them shared */
        bool shared = site || p->options->cxx;
        auto *n = static_cast<pp::Macro *>(
            shared
                ? pp::shared_allocate(sizeof(pp::Macro))
                : common::arena_alloc(&p->permanent_region, sizeof(pp::Macro)));

        void *(*selected)(void *, size_t);
        if (shared) {
            selected = pp::memory_shared_allocate;
        } else {
            selected = pp::memory_permanent_allocate;
        }
        err = pp::define_parse(vt, b, e, n, selected, &p->permanent_region,
                               &eoff);
        if (err) {
            /* pp_define_parse's two messages, each a format of its own (its id) */
            if (err[0] == '\'')
                PP_ERROR(
                    p, c->location + vt[eoff].off,
                    "'##' cannot appear at either end of a macro expansion");
            else
                PP_ERROR(p, c->location + vt[eoff].off,
                         "invalid macro parameter list");
            return;
        }
        if ((n->flags & pp::PpMacroFlagVaOpt) &&
            (n->flags & pp::PpMacroFlagVariadic) &&
            !pp::va_opt_check(p, c, n, vt[b].off))
            return;
        n->source = c->source;
        if (!n->body_count)
            n->body = pp::macro_empty_body;
        if ((n->flags & pp::PpMacroFlagBadHash) && !p->options->asm_mode) {
            /* clang points after the '#' */
            if (eoff + 1 < e)
                eoff++;
            PP_ERROR(p, c->location + vt[eoff].off,
                     "'#' is not followed by a macro parameter");
            return;
        }
        if (site) {
            const pp::Macro *z = nullptr;

            if (!std::atomic_compare_exchange_strong_explicit(
                    slot, &z, n, std::memory_order_acq_rel,
                    std::memory_order_acquire))
                n = VUNCONST(pp::Macro *,
                             z); /* the same definition, built by another TU */
            m = n;
        } else {
            /* C++ keeps its own, whose text says where a token is written
               (cxx_spelling_location) */
            if (!p->options->cxx)
                m = pp::macro_canonical_get(n);
            if (!m)
                m = n;
        }
    } else if ((m->flags & pp::PpMacroFlagBadHash) && !p->options->asm_mode) {
        /* cached by an assembler TU; body offsets are this file's */
        uint32_t j = 0;

        while (j < m->body_count &&
               !(m->body[j].kind == lex::LexTokenHash &&
                 !(j + 1 < m->body_count && m->parameter_indices &&
                   m->parameter_indices[j + 1]) &&
                 !(j + 1 < m->body_count &&
                   m->body[j + 1].kind == lex::LexTokenIdentifier &&
                   m->body[j + 1].id == cc::KwVaOpt)))
            j++;
        PP_ERROR(p,
                 c->location + (j < m->body_count ? m->body[j].off : vt[b].off),
                 "'#' is not followed by a macro parameter");
        return;
    }
    if (((m->flags & pp::PpMacroFlagVariadic) && p->options->nwargs) &&
        c->lex_file != &p->builtin_file &&
        pp::warning_is_possible(p, pp::PpWarningVariadicMacro)) [[unlikely]]
        pp::macro_named_variadic_warn(p, c, vt, b, e);
    if (p->options->cxx && p->options->nwargs &&
        c->lex_file != &p->builtin_file &&
        pp::warning_is_possible(p, pp::PpWarningKeywordMacro)) [[unlikely]]
        pp::macro_keyword_warn(p, m, c->location + vt[b].off);
    {
        /* -Wmacro-redefined: a different definition replacing a live one */
        pp::MacroEntry o = pp::macro_table_get(p, m->name);
        const pp::Macro *om = o.macro();

        if (o && !o.disabled() && om != m && !om->builtin &&
            !pp::macro_is_same(om, m)) [[unlikely]] {
            uint32_t nloc = c->location + vt[b].off;
            pp::DiagSpan r = {.b = nloc, .e = nloc + vt[b].len};
            pp::DiagInfo d = {.what = "warning",
                              .loc = nloc,
                              .r = &r,
                              .nr = 0,
                              .fx = nullptr,
                              .nfx = 0,
                              .ms = nullptr,
                              .mlen = 0};

            /* (in <built-in>: the predefines are exempt, -D on the command line is not, as clang) */
            if ((c->lex_file != &p->builtin_file ||
                 vt[b].off >= p->options->predef_cmdl) &&
                pp::diag_warning_report(p, "macro-redefined", true, nullptr, &d,
                                        "'%.*s' macro redefined",
                                        static_cast<int>(vt[b].len),
                                        c->source + vt[b].off))
                pp::macro_note_at(p, om, nloc, "previous definition is here");
        }
    }
    if (p->unused_macro_count) [[unlikely]]
        pp::unused_macro_end(p, m->name);
    if (p->prefix) [[unlikely]]
        pp::prefix_macro_defined(p, m->name);
    pp::macro_define_record(p, m->name, m);
    if (c->type == pp::PpContextFile && c->file_index == p->main_file_index &&
        c->lex_file != &p->builtin_file &&
        pp::warning_is_possible(p, pp::PpWarningUnusedMacros)) [[unlikely]]
        pp::unused_macro_add(p, m->name, c->location + vt[b].off);
    if (p->options->dump_defines) [[unlikely]]
        pp::macro_define_event_record(p, m->name, m,
                                      c->lex_file == &p->builtin_file);
}

} // namespace pp
