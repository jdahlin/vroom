/* Macro backtraces: a location inside an expansion, its notes and the fix-it mapped out of a macro. */
#include <array>
#include "common/literal.h"
#include "pp-internal.h"
#include "common/buffer.h"
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pp
{

/* the token of file entry e at offset off, or NULL */
static const lex::Token *expansion_token_at(const pp::FileEntry *e,
                                            uint32_t off, uint32_t *ix)
{
    const lex::File *f = e->lex_file;
    uint32_t n = f && f->tok ? f->ntok : 0, lo = 0, hi = n;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;

        if (f->tok[mid].off < off)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo < n && f->tok[lo].off == off) {
        *ix = lo;
        return &f->tok[lo];
    }
    return nullptr;
}

/*
 * A token from a macro expansion carries the expansion's location: the
 * macro's name (object-like) or the invocation's ')' (function-like).  Find
 * the macro and the invocation's range [*b, *ee).
 */
static const pp::Macro *expansion_find(pp::Context *p, uint32_t loc,
                                       uint32_t *b, uint32_t *ee)
{
    const pp::FileEntry *e;
    const lex::Token *t;
    uint32_t i;
    uintptr_t m;

    if (!pp::location_is_valid(p, loc, &e) ||
        !(t = pp::expansion_token_at(e, loc - e->location_base, &i)))
        return nullptr;
    *ee = loc + t->len;
    if (t->kind == lex::LEX_TOKEN_RIGHT_PAREN) {
        int depth = 0;

        for (;; i--) {
            if (e->lex_file->tok[i].kind == lex::LEX_TOKEN_RIGHT_PAREN)
                depth++;
            else if (e->lex_file->tok[i].kind == lex::LEX_TOKEN_LEFT_PAREN &&
                     !--depth)
                break;
            if (!i)
                return nullptr;
        }
        if (!i)
            return nullptr;
        t = &e->lex_file->tok[i - 1];
    }
    if (t->kind != lex::LEX_TOKEN_IDENTIFIER ||
        !(m = pp::macro_table_get(p, t->id) & ~static_cast<uintptr_t>(1)))
        return nullptr;
    *b = e->location_base + t->off;
    return reinterpret_cast<const pp::Macro *>(m);
}

/* loc is in the expansion of an object-like macro (-Wexpansion-to-defined) */
VPRIV bool location_is_object_macro(pp::Context *p, uint32_t loc)
{
    uint32_t b, ee;
    const pp::FileEntry *e;
    const pp::Macro *m;

    if (!pp::location_is_valid(p, loc, &e) ||
        (loc - e->location_base + 7 <= e->lex_file->size &&
         !memcmp(e->lex_file->src + (loc - e->location_base), "defined", 7)))
        return false; /* spelled here */
    m = pp::expansion_find(p, loc, &b, &ee);
    return m && m->kind == pp::PP_MACRO_OBJECT_LIKE;
}

/* "expanded from macro 'M'" at the body token spelled like the diagnosed one (the last #define before) */

static void expansion_note_scan(pp::Context *p, pp::diag_record *top,
                                pp::diag_record *after, const pp::Macro *m,
                                uint32_t before, const char *ms, uint32_t mlen,
                                bool rng)
{
    uint32_t loc = 0, len = 0;

    for (uint32_t i = 0; i < p->file_count; i++) {
        const lex::File *f = p->files[i].lex_file;
        const lex::Token *q;

        if (!f || !f->tok)
            continue;
        q = f->tok;
        for (uint32_t k = 2; k < f->ntok; k++) {
            uint32_t b = k + 1, pb = 0, pe = 0, hit = 0, first = 0;

            if (!(q[k].kind == lex::LEX_TOKEN_IDENTIFIER &&
                  q[k].id == m->name && q[k - 1].id == cc::KW_define &&
                  q[k - 2].kind == lex::LEX_TOKEN_HASH &&
                  (q[k - 2].flags & lex::LEX_TOKEN_FLAG_LINE_START) &&
                  (p->files[i].location_base + q[k].off < before ||
                   f == &p->builtin_file))) /* <built-in> comes first */
                continue;
            if (b < f->ntok && q[b].kind == lex::LEX_TOKEN_LEFT_PAREN &&
                !(q[b].flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE) &&
                !(q[b].flags & lex::LEX_TOKEN_FLAG_LINE_START)) {
                pb = b + 1;
                while (b < f->ntok && q[b].kind != lex::LEX_TOKEN_RIGHT_PAREN &&
                       !(q[b].flags & lex::LEX_TOKEN_FLAG_LINE_START))
                    b++;
                pe = b++;
            }
            for (uint32_t t = b;
                 t < f->ntok && !(q[t].flags & lex::LEX_TOKEN_FLAG_LINE_START);
                 t++) {
                bool param = false;

                if (!first)
                    first = t + 1;
                for (uint32_t a = pb;
                     a < pe && q[t].kind == lex::LEX_TOKEN_IDENTIFIER; a++)
                    param |= q[a].id == q[t].id;
                if (!param && q[t].len == mlen &&
                    !memcmp(f->src + q[t].off, ms, mlen)) {
                    hit = t + 1;
                    break;
                }
            }
            if (hit || first) {
                uint32_t t = (hit ? hit : first) - 1;

                loc = p->files[i].location_base + q[t].off, len = q[t].len;
            }
        }
    }
    if (loc) {
        pp::diag_record *n = pp::diag_record_begin(
            p, pp::DIAG_LEVEL_NOTE, loc, "expanded from macro '%.*s'",
            static_cast<int>(common::intern_ents[m->name].len),
            common::intern_ents[m->name].s);

        if (len > 1 &&
            rng) /* (clang: the diagnostic's own ranges mapped into the macro; none, none) */
            pp::diag_record_label_add(p, n, loc, loc + len, nullptr);
        n->id = "note_macro_expansion_here";
        pp::diag_record_note_insert(top, after, n);
    }
}

/*
 * The macro chain to the diagnosed token (clang's "expanded from macro" backtrace): in
 * m's body, a token spelled like it (not a parameter), else a macro invoked there whose
 * own body leads to it, depth first.  pp keeps no per-token provenance (the hot path
 * stays as it is): the chain is rebuilt from the definitions when a diagnostic needs it.
 */
struct ExpansionFrame {
    const pp::Macro *m;
    const lex::Token *ft;
    uint32_t base, bi, loc, len;
};

/* a #define's site: the name's token in file entry fe */
struct macro_define_record {
    uint32_t name, loc, fe, k;
};

static int macro_definition_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const struct pp::macro_define_record *>(a),
               *y = static_cast<const struct pp::macro_define_record *>(b);

    if (x->name != y->name) {
        if (x->name < y->name) {
            return -1;
        } else {
            return 1;
        }
    } else if (x->loc < y->loc) {
        return -1;
    } else {
        return static_cast<int>(x->loc > y->loc);
    }
}

/* index the #defines of the file entries not indexed yet (when a note needs it) */
static void macro_definition_index_update(pp::Context *p)
{
    if (p->macro_definition_site_files == p->file_count)
        return;
    for (uint32_t i = p->macro_definition_site_files; i < p->file_count; i++) {
        const lex::File *f = p->files[i].lex_file;

        if (!f || !f->tok)
            continue;
        for (uint32_t k = 2; k < f->ntok; k++) {
            const lex::Token *q = f->tok;

            if (!(q[k].kind == lex::LEX_TOKEN_IDENTIFIER &&
                  q[k - 1].id == cc::KW_define &&
                  q[k - 1].kind == lex::LEX_TOKEN_IDENTIFIER &&
                  q[k - 2].kind == lex::LEX_TOKEN_HASH &&
                  (q[k - 2].flags & lex::LEX_TOKEN_FLAG_LINE_START)))
                continue;
            if (p->macro_definition_site_count ==
                p->macro_definition_site_capacity) {
                uint32_t c;
                if (p->macro_definition_site_capacity) {
                    c = p->macro_definition_site_capacity * 2;
                } else {
                    c = 1024;
                }
                auto *n = static_cast<struct pp::macro_define_record *>(
                    common::arena_alloc(
                        &p->permanent_region,
                        c * sizeof(struct pp::macro_define_record)));

                if (p->macro_definition_site_count)
                    memcpy(n, p->macro_definition_sites,
                           p->macro_definition_site_count * sizeof(*n));
                p->macro_definition_sites = n,
                p->macro_definition_site_capacity = c;
            }
            p->macro_definition_sites[p->macro_definition_site_count++] =
                VCC_LITERAL(struct pp::macro_define_record, q[k].id,
                            p->files[i].location_base + q[k].off, i, k);
        }
    }
    p->macro_definition_site_files = p->file_count;
    qsort(p->macro_definition_sites, p->macro_definition_site_count,
          sizeof(*p->macro_definition_sites), pp::macro_definition_compare);
}

/* m's body in the source: the file tokens of the last #define of its name whose tokens are
   m's (m->body is a shared copy; locations do not order files, so not "the last before") */
static const lex::Token *macro_definition_body(pp::Context *p,
                                               const pp::Macro *m,
                                               const pp::FileEntry **ep)
{
    size_t lo = 0, hi;

    pp::macro_definition_index_update(p);
    hi = p->macro_definition_site_count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;

        if (p->macro_definition_sites[mid].name <= m->name)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (size_t x = lo;
         x-- > 0 && p->macro_definition_sites[x].name == m->name;) {
        const pp::FileEntry *e = &p->files[p->macro_definition_sites[x].fe];
        const lex::Token *q = e->lex_file->tok;
        uint32_t b = p->macro_definition_sites[x].k + 1, n = e->lex_file->ntok,
                 i;

        if (b < n && q[b].kind == lex::LEX_TOKEN_LEFT_PAREN &&
            !(q[b].flags & (lex::LEX_TOKEN_FLAG_SPACE_BEFORE |
                            lex::LEX_TOKEN_FLAG_LINE_START))) {
            while (b < n && q[b].kind != lex::LEX_TOKEN_RIGHT_PAREN &&
                   !(q[b].flags & lex::LEX_TOKEN_FLAG_LINE_START))
                b++;
            b++;
        }
        if (b + m->body_count > n ||
            (m->body_count && (q[b].flags & lex::LEX_TOKEN_FLAG_LINE_START)) ||
            (b + m->body_count < n &&
             !(q[b + m->body_count].flags & lex::LEX_TOKEN_FLAG_LINE_START)))
            continue;
        for (i = 0; i < m->body_count; i++)
            if (q[b + i].kind != m->body[i].kind ||
                q[b + i].len != m->body[i].len ||
                memcmp(e->lex_file->src + q[b + i].off,
                       m->source + m->body[i].off, q[b + i].len))
                break;
        if (i == m->body_count) {
            *ep = e;
            return q + b;
        }
    }
    return nullptr;
}

static int expansion_chain_build(pp::Context *p, const pp::Macro *m,
                                 const char *ms, uint32_t mlen, uint32_t before,
                                 pp::ExpansionFrame *out, int n, int cap,
                                 int *budget)
{
    const pp::FileEntry *e;
    const lex::Token *ft;

    if (n >= cap || !m->body_count || --*budget < 0 ||
        !(ft = pp::macro_definition_body(p, m, &e)))
        return -1;
    for (uint32_t i = m->body_count;
         i-- > 0;) { /* the last one: clang agrees more often (kernel) */
        const lex::Token *t = &m->body[i];

        if ((!m->parameter_indices || !m->parameter_indices[i]) &&
            t->len == mlen && !memcmp(m->source + t->off, ms, mlen)) {
            out[n] = VCC_LITERAL(pp::ExpansionFrame, m, ft, e->location_base, i,
                                 e->location_base + ft[i].off, t->len);
            return n + 1;
        }
    }
    for (uint32_t i = 0; i < m->body_count; i++) {
        const lex::Token *t = &m->body[i];
        uintptr_t v;
        const pp::Macro *x;
        int r;

        if (t->kind != lex::LEX_TOKEN_IDENTIFIER ||
            (m->parameter_indices && m->parameter_indices[i]) ||
            !(v = pp::macro_table_get(p, t->id) & ~static_cast<uintptr_t>(1)))
            continue;
        x = reinterpret_cast<const pp::Macro *>(v);
        if (x == m || x->kind == pp::PP_MACRO_BUILTIN ||
            (x->kind == pp::PP_MACRO_FUNCTION_LIKE &&
             (i + 1 >= m->body_count ||
              m->body[i + 1].kind != lex::LEX_TOKEN_LEFT_PAREN)))
            continue;
        if ((r = pp::expansion_chain_build(p, x, ms, mlen, before, out, n + 1,
                                           cap, budget)) > 0) {
            uint32_t len = t->len;

            if (x->kind ==
                pp::PP_MACRO_FUNCTION_LIKE) { /* clang: the range is the whole invocation */
                int depth = 0;

                for (uint32_t k = i + 1; k < m->body_count; k++) {
                    depth += ft[k].kind == lex::LEX_TOKEN_LEFT_PAREN;
                    if (ft[k].kind == lex::LEX_TOKEN_RIGHT_PAREN && !--depth) {
                        len = ft[k].off + ft[k].len - ft[i].off;
                        break;
                    }
                }
            }
            out[n] = VCC_LITERAL(pp::ExpansionFrame, m, ft, e->location_base, i,
                                 e->location_base + ft[i].off, len);
            return r;
        }
    }
    return -1;
}

/* clang: an operand range in an argument of the invocation at b is shown in the note on the
   parameter's use in the body (with its parentheses), the use nearest the diagnosed token */
static void expansion_argument_spans(pp::Context *p, pp::diag_record *k,
                                     const pp::ExpansionFrame *f, uint32_t b,
                                     const pp::diag_record_span *os, int nos)
{
    const pp::FileEntry *e;
    const lex::Token *t;
    uint32_t ix;
    std::array<uint32_t, 64> ab;
    std::array<uint32_t, 64> ae;
    uint32_t na = 0;
    int depth = 0;

    if (!f->m->parameter_indices || !pp::location_is_valid(p, b, &e) ||
        !(t = pp::expansion_token_at(e, b - e->location_base, &ix)) ||
        ix + 1 >= e->lex_file->ntok ||
        e->lex_file->tok[ix + 1].kind != lex::LEX_TOKEN_LEFT_PAREN)
        return;
    for (uint32_t i = ix + 1; i < e->lex_file->ntok && na < 64; i++) {
        const lex::Token *q = &e->lex_file->tok[i];

        if (q->kind == lex::LEX_TOKEN_LEFT_PAREN && !depth++) {
            ab[na] = UINT32_MAX;
            continue;
        }
        if ((q->kind == lex::LEX_TOKEN_RIGHT_PAREN && !--depth) ||
            (q->kind == lex::LEX_TOKEN_COMMA && depth == 1)) {
            na++;
            if (!depth)
                break;
            ab[na] = UINT32_MAX;
            continue;
        }
        if (ab[na] == UINT32_MAX)
            ab[na] = e->location_base + q->off;
        ae[na] = e->location_base + q->off + q->len;
    }
    for (int s = 0; s < nos; s++) {
        uint32_t a = 0, best = UINT32_MAX, bd = UINT32_MAX;

        while (a < na &&
               !(ab[a] != UINT32_MAX && os[s].b >= ab[a] && os[s].b < ae[a]))
            a++;
        if (a == na)
            continue;
        for (uint32_t i = 0; i < f->m->body_count; i++) {
            uint32_t d;
            if (i > f->bi) {
                d = i - f->bi;
            } else {
                d = f->bi - i;
            }

            if (f->m->parameter_indices[i] == a + 1 && d < bd)
                best = i, bd = d;
        }
        if (best == UINT32_MAX)
            continue;
        {
            uint32_t lo = best, hi = best;

            if (lo > 0 && hi + 1 < f->m->body_count &&
                f->ft[lo - 1].kind == lex::LEX_TOKEN_LEFT_PAREN &&
                f->ft[hi + 1].kind == lex::LEX_TOKEN_RIGHT_PAREN)
                lo--, hi++;
            pp::diag_record_label_add(p, k, f->base + f->ft[lo].off,
                                      f->base + f->ft[hi].off + f->ft[hi].len,
                                      nullptr);
        }
    }
}

/* ---- the expansion as text (vcc's help line): the definitions with the arguments put in ---- */

enum { PP_EXPANSION_ARGUMENTS_MAX = 16, XS = 240 };
struct xstr {
    char s[pp::XS];
    uint32_t n;
};

static void expansion_text_append(xstr *x, const char *s, uint32_t n)
{
    if (x->n + n >= pp::XS)
        n = x->n < pp::XS - 1 ? pp::XS - 1 - x->n : 0,
        x->n = pp::XS; /* (too long: dropped) */
    memcpy(x->s + (x->n < pp::XS ? x->n : pp::XS - 1 - n), s, n);
    if (x->n < pp::XS)
        x->n += n;
}

/* body tokens [lo, hi) of f with parameters replaced by a[0..na) ('#' and '##' as the
   preprocessor does them; spaces as in the definition) */
static void expansion_text_build(const pp::ExpansionFrame *f, uint32_t lo,
                                 uint32_t hi, const xstr *a, uint32_t na,
                                 xstr *out)
{
    const pp::Macro *m = f->m;
    bool pp_paste_tokens = false;

    for (uint32_t i = lo; i < hi; i++) {
        const lex::Token *t = &f->ft[i];
        uint32_t pi;
        if (m->parameter_indices) {
            pi = m->parameter_indices[i];
        } else {
            pi = 0;
        }

        if (t->kind == lex::LEX_TOKEN_HASH_HASH &&
            m->kind == pp::PP_MACRO_FUNCTION_LIKE) {
            pp_paste_tokens = true;
            continue;
        }
        if (i > lo && (t->flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE) &&
            !pp_paste_tokens && out->n)
            pp::expansion_text_append(out, " ", 1);
        pp_paste_tokens = false;
        if (t->kind == lex::LEX_TOKEN_HASH &&
            m->kind == pp::PP_MACRO_FUNCTION_LIKE && i + 1 < hi &&
            m->parameter_indices && m->parameter_indices[i + 1]) {
            uint32_t k = m->parameter_indices[i + 1] - 1;

            pp::expansion_text_append(out, "\"", 1);
            for (uint32_t j = 0; k < na && j < a[k].n; j++) {
                if (a[k].s[j] == '"' || a[k].s[j] == '\\')
                    pp::expansion_text_append(out, "\\", 1);
                pp::expansion_text_append(out, &a[k].s[j], 1);
            }
            pp::expansion_text_append(out, "\"", 1);
            i++;
            continue;
        }
        if (pi && pi - 1 < na)
            pp::expansion_text_append(out, a[pi - 1].s, a[pi - 1].n);
        else if (!pi)
            pp::expansion_text_append(out, m->source + m->body[i].off, t->len);
    }
}

/* the arguments of the invocation in tokens [b, e) of q (b: the '('), each as text: from the
   source (f NULL, spaces collapsed) or from f's body with f's arguments in */
static uint32_t xargs(const lex::Token *q, const char *src, uint32_t b,
                      uint32_t e, const pp::ExpansionFrame *f, const xstr *fa,
                      uint32_t fna, const pp::Macro *callee, xstr *out)
{
    uint32_t na = 0, s0 = b + 1;
    int depth = 0;

    for (uint32_t i = b; i < e; i++) {
        if (q[i].kind == lex::LEX_TOKEN_LEFT_PAREN)
            depth++;
        if ((q[i].kind == lex::LEX_TOKEN_RIGHT_PAREN && !--depth) ||
            (q[i].kind == lex::LEX_TOKEN_COMMA && depth == 1 &&
             !((callee->flags & pp::PP_MACRO_FLAG_VARIADIC) &&
               na + 1 >= callee->parameter_count))) {
            if (na == pp::PP_EXPANSION_ARGUMENTS_MAX)
                return na;
            out[na].n = 0;
            if (f)
                pp::expansion_text_build(f, s0, i, fa, fna, &out[na]);
            else
                for (uint32_t k = s0; k < i; k++) {
                    if (k > s0 &&
                        (q[k].flags & (lex::LEX_TOKEN_FLAG_SPACE_BEFORE |
                                       lex::LEX_TOKEN_FLAG_LINE_START)))
                        pp::expansion_text_append(&out[na], " ", 1);
                    pp::expansion_text_append(&out[na], src + q[k].off,
                                              q[k].len);
                }
            na++, s0 = i + 1;
            if (!depth)
                return na;
        }
    }
    return na;
}

/* "the expansion of 'M' here: `...`" on the innermost note; false: nothing to add */
static bool expansion_help_build(pp::Context *p, pp::diag_record *k,
                                 const pp::ExpansionFrame *fr, int n,
                                 uint32_t b)
{
    xstr a[2][pp::PP_EXPANSION_ARGUMENTS_MAX], out = {.n = 0};
    uint32_t na = 0, ix;
    const pp::FileEntry *e;
    int cur = 0;

    if (!fr[n - 1].m->parameter_count && n == 1)
        return false; /* (an object-like macro: its body is shown already) */
    if (!pp::location_is_valid(p, b, &e) ||
        !pp::expansion_token_at(e, b - e->location_base, &ix))
        return false;
    if (fr[0].m->kind == pp::PP_MACRO_FUNCTION_LIKE) {
        if (ix + 1 >= e->lex_file->ntok ||
            e->lex_file->tok[ix + 1].kind != lex::LEX_TOKEN_LEFT_PAREN)
            return false;
        na = xargs(e->lex_file->tok, e->lex_file->src, ix + 1,
                   e->lex_file->ntok, nullptr, nullptr, 0, fr[0].m, a[cur]);
    }
    for (int i = 0; i + 1 < n;
         i++) { /* the next level's arguments, from this level's body */
        uint32_t nb = fr[i].bi, nn = 0;

        if (fr[i + 1].m->kind == pp::PP_MACRO_FUNCTION_LIKE)
            nn = xargs(fr[i].ft, nullptr, nb + 1, fr[i].m->body_count, &fr[i],
                       a[cur], na, fr[i + 1].m, a[!cur]);
        cur = !cur, na = nn;
    }
    pp::expansion_text_build(&fr[n - 1], 0, fr[n - 1].m->body_count, a[cur], na,
                             &out);
    if (out.n >= pp::XS || !out.n)
        return false;
    pp::diag_record_help_set(
        p, k, "the expansion of '%.*s' here: `%.*s`",
        static_cast<int>(common::intern_ents[fr[n - 1].m->name].len),
        common::intern_ents[fr[n - 1].m->name].s, static_cast<int>(out.n),
        out.s);
    return true;
}

static void expansion_note_add(pp::Context *p, pp::diag_record *top,
                               pp::diag_record *after, const pp::Macro *m,
                               uint32_t before, const char *ms, uint32_t mlen,
                               const pp::diag_record_span *os, int nos,
                               bool rng)
{
    std::array<pp::ExpansionFrame, 64> fr;
    int budget = 4096, n = pp::expansion_chain_build(p, m, ms, mlen, before,
                                                     fr.data(), 0, 64, &budget);
    int lim = p->options->macro_bt_limit ? p->options->macro_bt_limit : 6,
        head = n, tail = 0;

    if (n <= 0) {
        pp::expansion_note_scan(p, top, after, m, before, ms, mlen, rng);
        return;
    }
    /* clang's records (the text styles decide what to show: vcc's folds the middle frames) */
    if (lim > 0 &&
        n > lim) /* clang: the first half and the last, "skipping N" between */
        head = (lim + 1) / 2, tail = lim / 2;
    for (int i = 0; i < n; i++) {
        pp::diag_record *k;

        if (i == head && tail) {
            k = pp::diag_record_begin(
                p, pp::DIAG_LEVEL_NOTE, UINT32_MAX,
                "(skipping %d expansions in backtrace; use "
                "-fmacro-backtrace-limit=0 to see all)",
                n - head - tail);
            pp::diag_record_note_insert(top, after, k), after = k;
            i = n - tail;
        }
        k = pp::diag_record_begin(
            p, pp::DIAG_LEVEL_NOTE, fr[static_cast<size_t>(i)].loc,
            "expanded from macro '%.*s'",
            static_cast<int>(
                common::intern_ents[fr[static_cast<size_t>(i)].m->name].len),
            common::intern_ents[fr[static_cast<size_t>(i)].m->name].s);
        if (rng) /* (clang: the diagnostic's own ranges mapped into the macro) */
            pp::diag_record_label_add(p, k, fr[static_cast<size_t>(i)].loc,
                                      fr[static_cast<size_t>(i)].loc +
                                          fr[static_cast<size_t>(i)].len,
                                      nullptr);
        k->id = "note_macro_expansion_here";
        pp::diag_record_note_insert(top, after, k), after = k;
        if (n == 1 && nos)
            pp::expansion_argument_spans(p, k, &fr[0], before, os, nos);
        if (i == n - 1)
            pp::expansion_help_build(
                p, k, fr.data(), n,
                before); /* (vcc's text and JSON; clang's text has no help) */
    }
}

VPRIV bool fixit_is_in_macro(const pp::Context *p, uint32_t b, uint32_t e)
{
    const pp::FileEntry *f;
    const char *s;
    uint32_t i, j, n, at;

    if (e <= b || !pp::location_is_valid(p, b, &f) ||
        e - f->location_base > f->lex_file->size)
        return false;
    s = f->lex_file->src, n = f->lex_file->size, at = b - f->location_base;
    for (i = at; i > 0 && (isalnum(static_cast<unsigned char>(s[i - 1])) ||
                           s[i - 1] == '_' || s[i - 1] == '$');
         i--)
        ;
    for (j = at; j < n && (isalnum(static_cast<unsigned char>(s[j])) ||
                           s[j] == '_' || s[j] == '$');
         j++)
        ;
    if (j <= i || isdigit(static_cast<unsigned char>(s[i])) ||
        e - f->location_base > j)
        return false;
    {
        uint32_t id = common::intern_find(s + i, j - i,
                                          common::intern_hash(s + i, j - i));

        return id && (pp::macro_table_get(p, id) & ~static_cast<uintptr_t>(1));
    }
}

int location_is_in_macro(const pp::Context *p, uint32_t loc)
{
    return pp::fixit_is_in_macro(p, loc, loc + 1);
}

int macro_name_is_defined(const pp::Context *p, const char *name)
{
    size_t n = strlen(name);
    uint32_t id = common::intern_find(name, n, common::intern_hash(name, n));

    return id && (pp::macro_table_get(p, id) & ~static_cast<uintptr_t>(1));
}

VPRIV void expansion_notes_adjust(pp::Context *p, pp::diag_record *top,
                                  pp::diag_record *d)
{
    const pp::Macro *xm;
    uint32_t b, ee;
    bool any = false;

    std::array<pp::diag_record_span, 8> os;
    int nos = 0;
    bool had = d->nspan > 0; /* (ranges of its own, before the invocation's) */

    if (!d->ms || d->loc == UINT32_MAX ||
        !(xm = pp::expansion_find(p, d->loc, &b, &ee)))
        return;
    d->loc = b;
    if (d->nspan > 8)
        d->nspan = 8;
    for (uint32_t i = 0; i < d->nspan; i++)
        if (d->span[i].b > b && d->span[i].b < ee) /* (in an argument) */
            os[static_cast<size_t>(nos++)] = d->span[i];
    for (uint32_t i = 0; i < d->nspan; i++) {
        if (d->span[i].b >= b && d->span[i].b <= ee)
            d->span[i].b = b, d->span[i].e = ee;
        any = true;
    }
    if (!any && (isalnum(static_cast<unsigned char>(d->ms[0])) ||
                 d->ms[0] == '_')) /* (clang: a name has a range, '{' not) */
        pp::diag_record_label_add(p, d, b, ee, nullptr);
    pp::expansion_note_add(p, top, d, xm, b, d->ms, d->mlen, os.data(), nos,
                           had);
}

} // namespace pp
