/* vcc front end: _Static_assert and the notes of a failed one */
module;

#include <array>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* the layout of record t as a note at its definition (D5.3): its size, where the
   padding is, and the size in alignment order when that is smaller */
static VCOLD void static_assert_layout_note(Context *c, AstQualifiedType t)
{
    const Tag *g = &c->types.tags[type_at(c, t)->aux];
    std::array<char, 96> b;
    int npad = 0;
    uint64_t end = 0, sorted = 0;
    bool flex = false, bits = false;

    if (!g->nfield || !type_complete(c, t))
        return;
    diag::Record *d =
        diag::record_begin(pp::diagnostics(c->p), diag::LevelNote, g->loc,
                           "'%s' is %llu bytes (alignment %u)", tyname(c, t),
                           static_cast<unsigned long long>(g->size), g->align);
    d->id = "vcc_record_layout";
    for (uint32_t i = 0; i < g->nfield; i++) {
        const Field *f = &g->f[i];
        uint64_t sz = f->bitfield ? 0
                      : type_is_array(c, f->ty) && !type_complete(c, f->ty)
                          ? 0
                          : type_size(c, f->ty);

        bits |= f->bitfield != 0;
        flex |=
            !f->bitfield && type_is_array(c, f->ty) && !type_complete(c, f->ty);
        if (!(g->flags & AstRecordFlagUnion) && !f->bitfield &&
            f->off / 8 > end && i) {
            const Field *pf = &g->f[i - 1];

            npad++;
            snprintf(b.data(), sizeof b, "%llu bytes of padding after this",
                     static_cast<unsigned long long>(f->off / 8 - end));
            diag::record_label_add(pp::diagnostics(c->p), d, pf->loc,
                                   pp::token_end_find(c->p, pf->loc), b.data());
        }
        if (f->bitfield) {
            uint64_t e = (f->off + f->width + 7) / 8;

            common::keep_max(end, e);
        } else if (f->off / 8 + sz > end)
            end = f->off / 8 + sz;
    }
    if (!(g->flags & AstRecordFlagUnion) && g->size > end) {
        npad++;
        snprintf(b.data(), sizeof b, "%llu bytes of padding at the end",
                 static_cast<unsigned long long>(g->size - end));
        diag::record_label_add(
            pp::diagnostics(c->p), d, g->f[g->nfield - 1].loc,
            pp::token_end_find(c->p, g->f[g->nfield - 1].loc), b.data());
    }
    /* the members in decreasing alignment (no bit-fields, no flexible array) */
    if (npad && !bits && !flex && !(g->flags & AstRecordFlagUnion) &&
        !g->maxalign) {
        std::array<uint32_t, 64> al;
        uint32_t n = g->nfield < 64 ? g->nfield : 0;

        for (uint32_t i = 0; i < n; i++)
            al[i] = type_alignment(c, g->f[i].ty);
        for (uint32_t a = 64; a && n; a /= 2)
            for (uint32_t i = 0; i < n; i++)
                if (al[i] == a)
                    sorted =
                        common::valign_up(sorted, a) + type_size(c, g->f[i].ty);
        sorted = common::valign_up(sorted, g->align);
        if (n && sorted < g->size)
            diag::record_help_set(
                pp::diagnostics(c->p), d,
                "ordering its members by decreasing alignment "
                "makes it %llu bytes",
                static_cast<unsigned long long>(sorted));
    }
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* the records named by "sizeof(struct X)" / "sizeof(T)" in the source text of r */
static VCOLD void static_assert_sizeof_layouts(Context *c, diag::Span r)
{
    size_t len = 0;
    const char *t = pp::source_text(c->p, r.b, r.e, &len), *e = {};
    int shown = 0;

    if (!t)
        return;
    e = t + len;
    for (const char *q = t; q + 6 <= e && shown < 2; q++) {
        const char *n = {};
        bool tagged = false;
        uint32_t id = 0, s = 0;
        AstQualifiedType ty = 0;

        if (memcmp(q, "sizeof", 6) ||
            (q > t &&
             (isalnum(static_cast<unsigned char>(q[-1])) || q[-1] == '_')))
            continue;
        q += 6;
        while (q < e && (*q == ' ' || *q == '\t' || *q == '('))
            q++;
        if (e - q > 7 && (!memcmp(q, "struct", 6) || !memcmp(q, "union ", 6)) &&
            (q[6] == ' ' || q[6] == '\t'))
            tagged = true, q += 6;
        while (q < e && (*q == ' ' || *q == '\t'))
            q++;
        for (n = q;
             q < e && (isalnum(static_cast<unsigned char>(*q)) || *q == '_');
             q++)
            ;
        if (q == n || !(id = port::intern_find(
                            n, static_cast<size_t>(q - n),
                            port::intern_hash(n, static_cast<size_t>(q - n)))))
            continue;
        if (tagged && (s = tag_lookup(c, id)))
            ty = ast_qualified_type(c->types.tags[c->syms[s].val].ty, 0);
        else if (!tagged && (s = symbol_lookup(c, id)) &&
                 c->syms[s].kind == AstSymbolKind::Typedef)
            ty = c->syms[s].ty;
        if (ty && type_is_record(c, ty)) {
            static_assert_layout_note(c, ty);
            shown++;
        }
    }
}

/* an integer literal as written (clang's IntegerLiteral), not a folded constant */
static bool static_assert_is_integer_literal(Context *c, uint32_t e)
{
    diag::Span r = node_range(c, e);
    size_t len = 0;
    const char *t = pp::source_text(c->p, r.b, r.e, &len);

    return node_at(c, e)->op == AstNodeKind::Number && t && len && *t >= '0' &&
           *t <= '9';
}

/* clang's findFailedBooleanCondition: the failing operand of a chain of && */
static uint32_t static_assert_failed_term(Context *c, uint32_t e)
{
    for (;;) {
        I128 a = 0;

        while (node_at(c, e)->op == AstNodeKind::Cast && !c->span[e].e)
            e = node_at(c, e)->a;
        if (node_at(c, e)->op != AstNodeKind::LogicalAnd)
            return e;
        if (constant_integer(c, node_at(c, e)->a, &a) && !a) {
            e = node_at(c, e)->a;
        } else {
            e = node_at(c, e)->b;
        }
    }
}

/* "static assertion failed": the requirement that failed, its operands' values, and
   the layout of the records whose sizes it compares */
/* the source text is the expression's own: a macro's name or a part of its
   call says nothing, and what it stood for is no longer there */
static bool static_assert_is_as_written(Context *c, std::string_view text)
{
    int depth = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '(')
            depth++;
        if (text[i] == ')' && --depth < 0)
            return false;
        size_t end = i;
        while (end < text.size() &&
               (text[end] == '_' ||
                isalnum(static_cast<unsigned char>(text[end]))))
            end++;
        if (end == i)
            continue;
        if (!isdigit(static_cast<unsigned char>(text[i])) &&
            pp::macro_id_is_defined(
                c->p, port::intern_copy(text.data() + i, end - i)))
            return false;
        i = end - 1;
    }
    return !text.empty() && !depth;
}

static VCOLD VNOINLINE void static_assert_failure_report(Context *c, uint32_t e,
                                                         const char *msg)
{
    size_t len = 0;

    e = static_assert_failed_term(c, e);
    diag::Span r = node_range(c, e);
    const char *t = pp::source_text(c->p, r.b, r.e, &len);
    if (!t)
        t = "", len = 0;
    /* clang: a literal is no requirement */
    const bool literal = static_assert_is_integer_literal(c, e);
    if (literal || !static_assert_is_as_written(c, {t, len})) {
        report(c, "error", r.b, common::vspan(&r, 1), {},
               "static assertion failed%s%s", msg[0] ? ": " : "", msg);
        if (literal)
            return;
    } else {
        diag::report_site_pc = port::return_address();
        c->errors++, c->ndiag++;
        diag::Record *d = diag::record_begin(
            pp::diagnostics(c->p), diag::LevelError, r.b,
            "static assertion failed due to requirement '%.*s'%s%s",
            static_cast<int>(len), t, msg[0] ? ": " : "", msg);
        diag::record_label_add(pp::diagnostics(c->p), d, r.b, r.e);
        /* a size that is the target's: say what it is on the other one */
        if (memmem(t, len, "long double", 11))
            diag::record_help_set(pp::diagnostics(c->p), d,
                                  "'long double' has 8 bytes on Apple (it is "
                                  "'double') and 16 on Arm Linux (binary128)");
        diag::record_emit(pp::diagnostics(c->p), d);
    }
    while (node_at(c, e)->op == AstNodeKind::Cast && !c->span[e].e)
        e = node_at(c, e)->a;
    if (node_at(c, e)->op == AstNodeKind::Binary &&
        lex::token_is_comparison(node_at(c, e)->aux)) {
        I128 a = 0, b = 0;

        if (constant_integer(c, node_at(c, e)->a, &a) &&
            constant_integer(c, node_at(c, e)->b, &b) &&
            !(static_assert_is_integer_literal(c, node_at(c, e)->a) &&
              static_assert_is_integer_literal(
                  c, node_at(c, e)->b))) { /* clang: nothing to evaluate */
            std::array<diag::Span, 2> rr = {r, r};
            report(c, "note", node_at(c, e)->loc, rr, {},
                   "expression evaluates to '%lld %s %lld'",
                   static_cast<long long>(a),
                   punctuator_spelling(node_at(c, e)->aux),
                   static_cast<long long>(b));
        }
    }
    static_assert_sizeof_layouts(c, r);
}

void static_assert_parse(Context *c)
{
    uint32_t loc = tok(c)->loc, n = 0, e = 0, open = 0;
    I128 v = 0;
    std::array<char, 256> msg = {};

    next(c);
    open = token_expect_left_paren(c);
    e = assignment_parse(c);
    n = node_rvalue(c, e);
    if (!constant_integer(c, n, &v)) {
        report_error(c, loc,
                     "static assertion expression is not an integral "
                     "constant expression");
        v = 1;
    }
    if (token_accept(c, lex::LexTokenComma)) {
        if (!v && token_kind_is_string(tok(c)->kind)) {
            const uint32_t text = literal_string_parse(c);
            const cc::Cstr &string = c->strs[node_at(c, text)->a];
            /* (a prefixed one is of wider elements) */
            if (string.esz == 1)
                snprintf(msg.data(), msg.size(), "%s", string.s);
        }
        while (token_kind_is_string(tok(c)->kind))
            next(c);
    }
    if (!v &&
        !node_is_error(c, e)) /* (clang: nothing for an invalid condition) */
        static_assert_failure_report(c, e, msg.data());
    token_expect_match(c, lex::LexTokenRightParen, open);
    token_expect_semicolon(c, "after static_assert");
}

} // namespace cc

} // extern "C++"
