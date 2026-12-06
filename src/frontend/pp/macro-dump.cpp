/* vcc preprocessor: printing macros: -dM (all defined), -dD (as #define/#undef appear), predefined ones */
#include "pp-internal.h"

namespace pp
{

/* -dM: every defined macro as "#define NAME[(params)] body\n", sorted by
 * name as clang prints them; builtins (__FILE__, __has_*) are left out.
 * The text is malloc'ed. */
static int macro_name_compare(const void *a, const void *b)
{
    const common::Vident
        *x = &common::intern_ents[*static_cast<const uint32_t *>(a)],
        *y = &common::intern_ents[*static_cast<const uint32_t *>(b)];
    size_t selected;
    if (x->len < y->len) {
        selected = x->len;
    } else {
        selected = y->len;
    }
    int c = memcmp(x->s, y->s, selected);

    if (c) {
        return c;
    } else {
        return (x->len > y->len) - (x->len < y->len);
    }
}

static void macro_dump_append(char **b, size_t *n, size_t *cap, const char *s,
                              size_t l)
{
    if (*n + l + 1 > *cap) {
        *cap = (*n + l + 1) * 2;
        *b = static_cast<char *>(realloc(*b, *cap));
    }
    memcpy(*b + *n, s, l);
    *n += l;
}

static void macro_dump_token(char **b, size_t *n, size_t *cap, const char *src,
                             const lex::Token *t)
{
    char tmp[256];

    if (t->flags & lex::LexTokenFlagSpliced) {
        /* without the line splices, as clang (a long string literal: a heap copy) */
        char *w = static_cast<char *>(
            t->len <= sizeof(tmp) ? tmp : malloc(t->len + 16));
        size_t l = lex::token_spell(src, t, w);

        pp::macro_dump_append(b, n, cap, w, l);
        if (w != tmp)
            free(w);
    } else {
        pp::macro_dump_append(b, n, cap, src + t->off, t->len);
    }
}

/* one macro as "#define NAME[(params)] body\n" (-dM, -dD) */
static void macro_dump_one(char **bp, size_t *np, size_t *capp, uint32_t id,
                           const pp::Macro *m)
{
    pp::macro_dump_append(bp, np, capp, "#define ", 8);
    pp::macro_dump_append(bp, np, capp, common::intern_ents[id].s,
                          common::intern_ents[id].len);
    if (m->kind == pp::PpMacroFunctionLike) {
        /* spelled from kinds and ids: a canonical copy's src is its body's text only */
        for (uint32_t j = 0; j < m->parameter_list_count; j++) {
            const lex::Token *q = &m->parameter_list[j];

            if (q->kind == lex::LexTokenIdentifier)
                pp::macro_dump_append(bp, np, capp,
                                      common::intern_ents[q->id].s,
                                      common::intern_ents[q->id].len);
            else
                pp::macro_dump_append(bp, np, capp,
                                      q->kind == lex::LexTokenLeftParen    ? "("
                                      : q->kind == lex::LexTokenRightParen ? ")"
                                      : q->kind == lex::LexTokenComma ? ","
                                                                      : "...",
                                      q->kind == lex::LexTokenEllipsis ? 3 : 1);
        }
    }
    pp::macro_dump_append(bp, np, capp, " ", 1);
    for (uint32_t j = 0; j < m->body_count; j++) {
        if (j && (m->body[j].flags & lex::LexTokenFlagSpaceBefore))
            pp::macro_dump_append(bp, np, capp, " ", 1);
        pp::macro_dump_token(bp, np, capp, m->source, &m->body[j]);
    }
    pp::macro_dump_append(bp, np, capp, "\n", 1);
}

/* -dD: the directive in the output, where it is (clang's spelling) */
static void macro_define_event_print(pp::Context *p, uint32_t id,
                                     const pp::Macro *m)
{
    char *b = nullptr;
    size_t n = 0, cap = 0;

    if (m) {
        pp::macro_dump_one(&b, &n, &cap, id, m);
    } else {
        pp::macro_dump_append(&b, &n, &cap, "#undef ", 7);
        pp::macro_dump_append(&b, &n, &cap, common::intern_ents[id].s,
                              common::intern_ents[id].len);
        pp::macro_dump_append(&b, &n, &cap, "\n", 1);
    }
    if (p->output_column)
        pp::output_append_character(p, '\n');
    pp::output_append(p, b, n);
    p->output_column = 0;
    free(b);
}

/* the predefined macros, as clang prints them: those clang predefines in its
 * order (dd_order) with their final <built-in> value, then the rest of
 * <built-in>'s directives (the command line's -D/-U) one by one */
VPRIV void macro_define_events_flush(pp::Context *p)
{
    auto *done = static_cast<uint8_t *>(calloc(p->define_event_count + 1, 1));

    p->define_events_printed = 1;
    for (int k = 0; k < p->options->ndd_order; k++) {
        const char *s = p->options->dd_order[k];
        uint32_t id = common::intern_find(s, strlen(s),
                                          common::intern_hash(s, strlen(s))),
                 any = 0;

        for (uint32_t i = 0; id && i < p->define_event_count; i++)
            if (p->define_events[i].id == id)
                done[i] = 1, any = 1;
        if (any && pp::macro_table_get(p, id))
            pp::macro_define_event_print(
                p, id,
                reinterpret_cast<const pp::Macro *>(
                    pp::macro_table_get(p, id) & ~static_cast<uintptr_t>(1)));
    }
    for (uint32_t i = 0; i < p->define_event_count; i++)
        if (!done[i])
            pp::macro_define_event_print(p, p->define_events[i].id,
                                         p->define_events[i].m);
    free(done);
    free(p->define_events);
    p->define_events = nullptr;
}

/* -dD: a #define (m) or #undef (NULL) in the text, where it is; <built-in>'s
 * are kept for pp_macro_define_events_flush */
VPRIV void macro_define_event_record(pp::Context *p, uint32_t id,
                                     const pp::Macro *m, bool builtin)
{
    if (builtin && !p->define_events_printed) {
        if (p->define_event_count == p->define_event_capacity)
            p->define_events =
                static_cast<__typeof__(p->define_events)>(realloc(
                    p->define_events,
                    (p->define_event_capacity =
                         p->define_event_capacity ? 2 * p->define_event_capacity
                                                  : 1024) *
                        sizeof(*p->define_events)));
        p->define_events[p->define_event_count].id = id;
        p->define_events[p->define_event_count++].m = m;
        return;
    }
    if (!p->define_events_printed)
        pp::macro_define_events_flush(p);
    pp::macro_define_event_print(p, id, m);
}

int macros_dump(pp::Context *p, char **out, size_t *len)
{
    uint32_t *ids = nullptr, nid = 0, capid = 0;
    char *b = nullptr;
    size_t n = 0, cap = 0;

    for (uint32_t d = 0; d < PP_MACRO_DIRECTORY_SIZE; d++) {
        const uintptr_t *pg = p->macro_directory[d];

        if (!pg)
            continue;
        for (uint32_t k = 0; k < PP_MACRO_PAGE_SIZE; k++) {
            const auto *m = reinterpret_cast<const pp::Macro *>(
                pg[k] & ~static_cast<uintptr_t>(1));

            if (!m || m->kind == pp::PpMacroBuiltin)
                continue;
            if (nid == capid)
                ids = static_cast<uint32_t *>(realloc(
                    ids, (capid = capid ? capid * 2 : 1024) * sizeof(*ids)));
            ids[nid++] = d << PP_MACRO_PAGE_BITS | k;
        }
    }
    qsort(ids, nid, sizeof(*ids), pp::macro_name_compare);
    for (uint32_t i = 0; i < nid; i++) {
        const auto *m = reinterpret_cast<const pp::Macro *>(
            pp::macro_table_get(p, ids[i]) & ~static_cast<uintptr_t>(1));
        pp::macro_dump_one(&b, &n, &cap, ids[i], m);
    }
    free(ids);
    *out = static_cast<char *>(b ? b : calloc(1, 1));
    *len = n;
    return 0;
}

} // namespace pp
