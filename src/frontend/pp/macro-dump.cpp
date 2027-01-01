/* vcc preprocessor: printing macros: -dM (all defined), -dD (as #define/#undef appear), predefined ones */
module;

#include <string_view>

#include <array>

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* -dM: every defined macro as "#define NAME[(params)] body\n", sorted by
 * name as clang prints them; builtins (__FILE__, __has_*) are left out.
 * The text is malloc'ed. */
/* whether identifier x's name sorts before y's, bytewise */
static bool macro_name_before(uint32_t x, uint32_t y)
{
    const port::Vident &a = port::intern_ents[x], &b = port::intern_ents[y];
    int c = memcmp(a.s, b.s, std::min(a.len, b.len));
    if (c)
        return c < 0;
    return a.len < b.len;
}

static void macro_dump_token(common::Buffer *b, const char *src,
                             const lex::Token *t)
{
    std::array<char, 256> tmp;

    if (t->flags & lex::LexTokenFlagSpliced) {
        /* without the line splices, as clang (a long string literal: a heap copy) */
        char *w = static_cast<char *>(
            t->len <= sizeof(tmp) ? tmp.data() : malloc(t->len + 16));
        size_t l = lex::token_spell(src, t, w);

        common::buffer_append(b, w, l);
        if (w != tmp.data())
            free(w);
    } else {
        common::buffer_append(b, src + t->off, t->len);
    }
}

/* one macro as "#define NAME[(params)] body\n" (-dM, -dD) */
static void macro_dump_one(common::Buffer *b, uint32_t id, const pp::Macro *m)
{
    common::buffer_append(b, "#define ", 8);
    common::buffer_append(b, port::intern_ents[id].s,
                          port::intern_ents[id].len);
    if (m->kind == pp::PpMacroFunctionLike) {
        /* spelled from kinds and ids: a canonical copy's src is its body's text only */
        for (uint32_t j = 0; j < m->parameter_list_count; j++) {
            const lex::Token *q = &m->parameter_list[j];

            if (q->kind == lex::LexTokenIdentifier)
                common::buffer_append(b, port::intern_ents[q->id].s,
                                      port::intern_ents[q->id].len);
            else
                common::buffer_append(b,
                                      q->kind == lex::LexTokenLeftParen    ? "("
                                      : q->kind == lex::LexTokenRightParen ? ")"
                                      : q->kind == lex::LexTokenComma ? ","
                                                                      : "...",
                                      q->kind == lex::LexTokenEllipsis ? 3 : 1);
        }
    }
    common::buffer_append(b, " ", 1);
    for (uint32_t j = 0; j < m->body_count; j++) {
        if (j && (m->body[j].flags & lex::LexTokenFlagSpaceBefore))
            common::buffer_append(b, " ", 1);
        pp::macro_dump_token(b, m->source, &m->body[j]);
    }
    common::buffer_append(b, "\n", 1);
}

/* -dD: the directive in the output, where it is (clang's spelling) */
static void macro_define_event_print(pp::Context *p, uint32_t id,
                                     const pp::Macro *m)
{
    common::Buffer b = {};

    if (m) {
        pp::macro_dump_one(&b, id, m);
    } else {
        common::buffer_append(&b, "#undef ", 7);
        common::buffer_append(&b, port::intern_ents[id].s,
                              port::intern_ents[id].len);
        common::buffer_append(&b, "\n", 1);
    }
    if (p->output_column)
        pp::output_append_character(p, '\n');
    pp::output_append(p, b.p, b.n);
    p->output_column = 0;
    free(b.p);
}

/* the predefined macros, as clang prints them: those clang predefines in its
 * order (dd_order) with their final <built-in> value, then the rest of
 * <built-in>'s directives (the command line's -D/-U) one by one */
void macro_define_events_flush(pp::Context *p)
{
    auto *done = static_cast<uint8_t *>(calloc(p->define_events.size() + 1, 1));

    p->define_events_printed = 1;
    for (int k = 0; k < p->options->ndd_order; k++) {
        /* (hashed by words: 16 bytes are read of a shorter name) */
        const std::string_view name = p->options->dd_order[k];
        std::array<char, 128> s{};
        if (name.size() + 16 > s.size())
            continue;
        memcpy(s.data(), name.data(), name.size());
        uint32_t id = port::intern_find(
                     s.data(), name.size(),
                     port::intern_hash(s.data(), name.size())),
                 any = 0;

        for (uint32_t i = 0; id && i < p->define_events.size(); i++)
            if (p->define_events[i].id == id)
                done[i] = 1, any = 1;
        if (any && pp::macro_table_get(p, id))
            pp::macro_define_event_print(p, id,
                                         pp::macro_table_get(p, id).macro());
    }
    for (uint32_t i = 0; i < p->define_events.size(); i++)
        if (!done[i])
            pp::macro_define_event_print(p, p->define_events[i].id,
                                         p->define_events[i].m);
    free(done);
    p->define_events.release();
}

/* -dD: a #define (m) or #undef (NULL) in the text, where it is; <built-in>'s
 * are kept for pp_macro_define_events_flush */
void macro_define_event_record(pp::Context *p, uint32_t id, const pp::Macro *m,
                               bool builtin)
{
    if (builtin && !p->define_events_printed) {
        p->define_events.push_back({.id = id, .m = m});
        return;
    }
    if (!p->define_events_printed)
        pp::macro_define_events_flush(p);
    pp::macro_define_event_print(p, id, m);
}

int macros_dump(pp::Context *p, char **out, size_t *len)
{
    common::vector<uint32_t> ids;
    common::Buffer b = {};

    for (uint32_t d = 0; d < PP_MACRO_DIRECTORY_SIZE; d++) {
        const pp::MacroEntry *pg = p->macro_directory[d];

        if (!pg)
            continue;
        for (uint32_t k = 0; k < PP_MACRO_PAGE_SIZE; k++) {
            const auto *m = pg[k].macro();

            if (!m || m->kind == pp::PpMacroBuiltin)
                continue;
            ids.push_back(d << PP_MACRO_PAGE_BITS | k);
        }
    }
    std::sort(ids.begin(), ids.end(), pp::macro_name_before);
    for (uint32_t id : ids) {
        const auto *m = pp::macro_table_get(p, id).macro();
        pp::macro_dump_one(&b, id, m);
    }
    ids.release();
    common::buffer_append(&b, "", 0); /* (no macro: an empty text) */
    *out = b.p;
    *len = b.n;
    return 0;
}

} // namespace pp

} // extern "C++"
