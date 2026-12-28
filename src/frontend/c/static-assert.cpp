/* vcc front end: _Static_assert and the notes of a failed one */
module;

#include <array>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/attributes.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* the layout of record t as a note at its definition (D5.3): its size, where the
   padding is, and the size in alignment order when that is smaller */
static VCOLD void static_assert_layout_note(cc::Context *c,
                                            cc::AstQualifiedType t)
{
    const cc::Tag *g = &c->types.tags[cc::type_at(c, t)->aux];
    std::array<char, 96> b;
    int npad = 0;
    uint64_t end = 0, sorted = 0;
    bool flex = false, bits = false;
    diag::Record *d = nullptr;

    if (!g->nfield || !cc::type_complete(c, t))
        return;
    d = diag::record_begin(pp::diagnostics(c->p), diag::LevelNote, g->loc,
                           "'%s' is %llu bytes (alignment %u)",
                           cc::tyname(c, t),
                           static_cast<unsigned long long>(g->size), g->align);
    d->id = "vcc_record_layout";
    for (uint32_t i = 0; i < g->nfield; i++) {
        const cc::Field *f = &g->f[i];
        uint64_t sz = 0;
        if (f->bitfield) {
            sz = 0;
        } else if (cc::type_is_array(c, f->ty) &&
                   !cc::type_complete(c, f->ty)) {
            sz = 0;
        } else {
            sz = cc::type_size(c, f->ty);
        }

        bits |= f->bitfield != 0;
        flex |= !f->bitfield && cc::type_is_array(c, f->ty) &&
                !cc::type_complete(c, f->ty);
        if (!(g->flags & cc::AstRecordFlagUnion) && !f->bitfield &&
            f->off / 8 > end && i) {
            const cc::Field *pf = &g->f[i - 1];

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
    if (!(g->flags & cc::AstRecordFlagUnion) && g->size > end) {
        npad++;
        snprintf(b.data(), sizeof b, "%llu bytes of padding at the end",
                 static_cast<unsigned long long>(g->size - end));
        diag::record_label_add(
            pp::diagnostics(c->p), d, g->f[g->nfield - 1].loc,
            pp::token_end_find(c->p, g->f[g->nfield - 1].loc), b.data());
    }
    /* the members in decreasing alignment (no bit-fields, no flexible array) */
    if (npad && !bits && !flex && !(g->flags & cc::AstRecordFlagUnion) &&
        !g->maxalign) {
        std::array<uint32_t, 64> al;
        uint32_t n = g->nfield < 64 ? g->nfield : 0;

        for (uint32_t i = 0; i < n; i++)
            al[i] = cc::type_alignment(c, g->f[i].ty);
        for (uint32_t a = 64; a && n; a /= 2)
            for (uint32_t i = 0; i < n; i++)
                if (al[i] == a)
                    sorted =
                        valign_up(sorted, a) + cc::type_size(c, g->f[i].ty);
        sorted = valign_up(sorted, g->align);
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
static VCOLD void static_assert_sizeof_layouts(cc::Context *c, diag::Span r)
{
    size_t len = 0;
    const char *t = pp::source_text(c->p, r.b, r.e, &len), *e = nullptr;
    int shown = 0;

    if (!t)
        return;
    e = t + len;
    for (const char *q = t; q + 6 <= e && shown < 2; q++) {
        const char *n = nullptr;
        bool tagged = false;
        uint32_t id = 0, s = 0;
        cc::AstQualifiedType ty = 0;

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
        if (tagged && (s = cc::tag_lookup(c, id)))
            ty = cc::ast_qualified_type(c->types.tags[c->syms[s].val].ty, 0);
        else if (!tagged && (s = cc::symbol_lookup(c, id)) &&
                 c->syms[s].kind == cc::AstSymbolTypedef)
            ty = c->syms[s].ty;
        if (ty && cc::type_is_record(c, ty)) {
            cc::static_assert_layout_note(c, ty);
            shown++;
        }
    }
}

/* an integer literal as written (clang's IntegerLiteral), not a folded constant */
static bool static_assert_is_integer_literal(cc::Context *c, uint32_t e)
{
    diag::Span r = cc::node_range(c, e);
    size_t len = 0;
    const char *t = pp::source_text(c->p, r.b, r.e, &len);

    return cc::node_at(c, e)->op == cc::AstNodeNumber && t && len &&
           *t >= '0' && *t <= '9';
}

/* clang's findFailedBooleanCondition: the failing operand of a chain of && */
static uint32_t static_assert_failed_term(cc::Context *c, uint32_t e)
{
    for (;;) {
        I128 a = 0;

        while (cc::node_at(c, e)->op == cc::AstNodeCast && !c->span[e].e)
            e = cc::node_at(c, e)->a;
        if (cc::node_at(c, e)->op != cc::AstNodeLogicalAnd)
            return e;
        if (cc::constant_integer(c, cc::node_at(c, e)->a, &a) && !a) {
            e = cc::node_at(c, e)->a;
        } else {
            e = cc::node_at(c, e)->b;
        }
    }
}

/* "static assertion failed": the requirement that failed, its operands' values, and
   the layout of the records whose sizes it compares */
static VCOLD VNOINLINE void
static_assert_failure_report(cc::Context *c, uint32_t e, const char *msg)
{
    diag::Span r{};
    size_t len = 0;
    const char *t = nullptr;

    e = cc::static_assert_failed_term(c, e);
    r = cc::node_range(c, e);
    t = pp::source_text(c->p, r.b, r.e, &len);
    if (!t)
        t = "", len = 0;
    if (cc::static_assert_is_integer_literal(
            c, e)) { /* clang: a literal is no requirement */
        const char *selected = nullptr;
        if (msg[0]) {
            selected = ": ";
        } else {
            selected = "";
        }
        cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                   "static assertion failed%s%s", selected, msg);
        return;
    }
    {
        diag::Record *d = nullptr;

        diag::report_site_pc = port::return_address();
        cc::report_error_limit(c), c->errors++, c->ndiag++;
        const char *selected_2 = nullptr;
        if (msg[0]) {
            selected_2 = ": ";
        } else {
            selected_2 = "";
        }
        d = diag::record_begin(
            pp::diagnostics(c->p), diag::LevelError, r.b,
            "static assertion failed due to requirement '%.*s'%s%s",
            static_cast<int>(len), t, selected_2, msg);
        diag::record_label_add(pp::diagnostics(c->p), d, r.b, r.e, nullptr);
        /* a size that is the target's: say what it is on the other one */
        if (memmem(t, len, "long double", 11))
            diag::record_help_set(pp::diagnostics(c->p), d,
                                  "'long double' has 8 bytes on Apple (it is "
                                  "'double') and 16 on Arm Linux (binary128)");
        diag::record_emit(pp::diagnostics(c->p), d);
    }
    while (cc::node_at(c, e)->op == cc::AstNodeCast && !c->span[e].e)
        e = cc::node_at(c, e)->a;
    if (cc::node_at(c, e)->op == cc::AstNodeBinary &&
        lex::token_is_comparison(cc::node_at(c, e)->aux)) {
        I128 a = 0, b = 0;

        if (cc::constant_integer(c, cc::node_at(c, e)->a, &a) &&
            cc::constant_integer(c, cc::node_at(c, e)->b, &b) &&
            !(cc::static_assert_is_integer_literal(c, cc::node_at(c, e)->a) &&
              cc::static_assert_is_integer_literal(
                  c, cc::node_at(c, e)->b))) { /* clang: nothing to evaluate */
            std::array<diag::Span, 2> rr = {r, r};
            size_t ol = 0;
            const char *op = pp::source_text(
                c->p, cc::node_at(c, e)->loc,
                pp::token_end_find(c->p, cc::node_at(c, e)->loc), &ol);

            if (op)
                cc::report(c, "note", cc::node_at(c, e)->loc, rr.data(), 2,
                           nullptr, 0,
                           "expression evaluates to '%lld %.*s %lld'",
                           static_cast<long long>(a), static_cast<int>(ol), op,
                           static_cast<long long>(b));
        }
    }
    cc::static_assert_sizeof_layouts(c, r);
}

void static_assert_parse(cc::Context *c)
{
    uint32_t loc = cc::tok(c)->loc, n = 0, e = 0, open = 0;
    I128 v = 0;
    char msg[256] = "";

    cc::next(c);
    open = cc::token_expect_left_paren(c);
    e = cc::assignment_parse(c);
    n = cc::node_rvalue(c, e);
    if (!cc::constant_integer(c, n, &v)) {
        cc::report_error(c, loc,
                         "static assertion expression is not an integral "
                         "constant expression");
        v = 1;
    }
    if (cc::token_accept(c, lex::LexTokenComma)) {
        size_t k = 0;

        while (cc::token_kind_is_string(cc::tok(c)->kind)) {
            std::array<char, 256> b;
            size_t l = 0;

            cc::token_spelling(cc::tok(c), b.data(), sizeof(b));
            l = strlen(b.data());
            /* the literal's text without its quotes (escapes as written) */
            if (l >= 2 && b[l - 1] == '"') {
                const char *q = strchr(b.data(), '"') + 1;

                l = static_cast<size_t>(b.data() + l - 1 - q);
                if (k + l < sizeof(msg))
                    memcpy(msg + k, q, l), k += l;
            }
            cc::next(c);
        }
        msg[k] = 0;
    }
    if (!v && !cc::node_is_error(
                  c, e)) /* (clang: nothing for an invalid condition) */
        cc::static_assert_failure_report(c, e, msg);
    cc::token_expect_match(c, lex::LexTokenRightParen, open);
    cc::token_expect_semicolon(c, "after static_assert");
}

} // namespace cc

} // extern "C++"
