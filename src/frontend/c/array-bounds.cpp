/* vcc front end: -Warray-bounds and its text art */
module;

#include <array>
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

/* -Warray-bounds as a picture (GCC's -fdiagnostics-text-art): the array's elements as cells,
   the index's cell outside them, "..." for what lies between:

     +-----+-----+-----+-----+     +-----+
     | [0] | [1] | [2] | [3] | ... | [6] |
     +-----+-----+-----+-----+     +-----+
     '- 'a': 4 x 'int', 16 bytes -'
                                     ^ index 6: bytes 24..27, 8 bytes past the end   */
static void array_bounds_art_repeat(common::Buffer *a, const char *s, int k)
{
    for (int i = 0; i < k; i++)
        common::buffer_string_append(a, s);
}

static VCOLD VNOINLINE void
array_bounds_art_draw(cc::Context *c, diag::Record *d, const char *nm, int nml,
                      long long n, long long i, long long esz, const char *ety)
{
    bool u = diag::art_style(pp::diagnostics(c->p)) == 2;
    const char *h = u ? "\xe2\x94\x80" : "-", *v = u ? "\xe2\x94\x82" : "|";
    const char *cn[2][3] = {{u ? "\xe2\x94\x8c" : "+", u ? "\xe2\x94\xac" : "+",
                             u ? "\xe2\x94\x90" : "+"},
                            {u ? "\xe2\x94\x94" : "+", u ? "\xe2\x94\xb4" : "+",
                             u ? "\xe2\x94\x98" : "+"}};
    std::array<long long, 8> cell;
    std::array<bool, 8> dots = {false};
    int nc = 0, w = 5, oob = -1, gap = 0, col = 0, ab = -1, ae = 0, ob = 0,
        ll = 0;
    std::array<char, 2048> buf;
    std::array<char, 160> t;
    common::Buffer a = {};
    common::buffer_inline(&a, buf.data(), buf.size());

    if (i < 0)
        gap = i < -1, oob = nc, cell[static_cast<size_t>(nc++)] = i;
    for (long long k = 0; k < n && k < 4;
         k++, nc++) { /* [0] [1] [2] [3], or [0] [1] ... [n-1] */
        dots[static_cast<size_t>(nc)] = n > 4 && k == 2;
        if (n > 4 && k == 3) {
            cell[static_cast<size_t>(nc)] = n - 1;
        } else {
            cell[static_cast<size_t>(nc)] = k;
        }
    }
    if (i >= n)
        gap = i > n, oob = nc, cell[static_cast<size_t>(nc++)] = i;
    for (auto entry : common::vspan(cell.data(), nc)) {
        int l = snprintf(t.data(), sizeof t, "[%lld]", entry) + 2;

        common::keep_max(w, l);
    }
    /* top, names, bottom: two groups (the array, the index's cell), "..." between when apart */
    for (int row = 0; row < 3; row++) {
        col = 0;
        for (int k = 0; k < nc; k++) {
            bool first = k == 0 || k == oob || k - 1 == oob,
                 last = k == nc - 1 || k + 1 == oob || k == oob;

            if (first && k) {
                const char *selected = nullptr;
                if (!gap) {
                    selected = " ";
                } else if (row == 1) {
                    selected = " ... ";
                } else {
                    selected = "     ";
                }
                common::buffer_string_append(&a, selected);
                if (gap) {
                    col += 5;
                } else {
                    col += 1;
                }
            }
            if (k == oob)
                ob = col + 1 + w / 2;
            else if (ab < 0)
                ab = col;
            if (row == 1) {
                int l = 0;
                if (dots[static_cast<size_t>(k)]) {
                    l = snprintf(t.data(), sizeof t, "...");
                } else {
                    l = snprintf(t.data(), sizeof t, "[%lld]",
                                 cell[static_cast<size_t>(k)]);
                }

                if (first)
                    common::buffer_string_append(&a, v);
                cc::array_bounds_art_repeat(&a, " ", (w - l) / 2);
                common::buffer_string_append(&a, t.data());
                cc::array_bounds_art_repeat(&a, " ", w - l - (w - l) / 2);
                common::buffer_string_append(&a, v);
            } else {
                if (first)
                    common::buffer_string_append(&a, cn[row / 2][0]);
                cc::array_bounds_art_repeat(&a, h, w);
                int selected_2 = 0;
                if (last) {
                    selected_2 = 2;
                } else {
                    selected_2 = 1;
                }
                common::buffer_string_append(&a, cn[row / 2][selected_2]);
            }
            col += w + 1 + first;
            if (k != oob)
                ae = col;
        }
        common::buffer_string_append(&a, "\n");
    }
    /* the array's extent under its cells, then the index under its cell */
    ll = snprintf(t.data(), sizeof t, " '%.*s': %lld x '%s', %lld bytes ", nml,
                  nm, n, ety, n * esz);
    if (ll >= static_cast<int>(sizeof t))
        ll = static_cast<int>(sizeof t) - 1,
        t[static_cast<size_t>(ll - 1)] = ' ';
    cc::array_bounds_art_repeat(&a, " ", ab);
    if (ae - ab >= ll + 4) {
        int l = (ae - ab - ll - 2) / 2;

        const char *selected_3 = nullptr;
        if (u) {
            selected_3 = "\xe2\x95\xb0";
        } else {
            selected_3 = "'";
        }
        common::buffer_string_append(&a, selected_3);
        cc::array_bounds_art_repeat(&a, h, l);
        common::buffer_string_append(&a, t.data());
        cc::array_bounds_art_repeat(&a, h, ae - ab - ll - 2 - l);
        const char *selected_4 = nullptr;
        if (u) {
            selected_4 = "\xe2\x95\xaf";
        } else {
            selected_4 = "'";
        }
        common::buffer_string_append(&a, selected_4);
    } else {
        t[static_cast<size_t>(ll - 1)] = 0;
        common::buffer_string_append(&a, t.data() + 1);
    }
    common::buffer_string_append(&a, "\n");
    cc::array_bounds_art_repeat(&a, " ", ob);
    if (i == n)
        snprintf(t.data(), sizeof t,
                 "^ index %lld: bytes %lld..%lld, just past the end", i,
                 i * esz, i * esz + esz - 1);
    else if (i > n)
        snprintf(t.data(), sizeof t,
                 "^ index %lld: bytes %lld..%lld, %lld byte%s past the end", i,
                 i * esz, i * esz + esz - 1, (i - n) * esz,
                 (i - n) * esz == 1 ? "" : "s");
    else
        snprintf(t.data(), sizeof t,
                 "^ index %lld: bytes %lld..%lld, %lld byte%s before the start",
                 i, i * esz, i * esz + esz - 1, -i * esz,
                 -i * esz == 1 ? "" : "s");
    common::buffer_string_append(&a, t.data());
    diag::record_art_set(pp::diagnostics(c->p), d, a.p, a.n);
    common::buffer_release(&a);
}

/* -Warray-bounds: a[CONST] outside a's array type (addr: &a[n] may point one past the end) */
void array_bounds_warn(cc::Context *c, uint32_t n, bool addr)
{
    const cc::Node *x = cc::node_at(c, n);
    uint32_t a = 0, s = 0;
    const cc::Ctype *at = nullptr;
    cc::Value cv{};
    I128 i = 0;

    if (x->op != cc::AstNodeIndex ||
        (x->flags & cc::AstNodeFlagBoundsChecked) || c->dead)
        return;
    cc::node_at(c, n)->flags |= cc::AstNodeFlagBoundsChecked;
    a = x->a;
    if (cc::node_at(c, a)->op != cc::AstNodeCast ||
        cc::node_at(c, a)->aux != cc::AstCastArrayDecay)
        return;
    a = cc::node_at(c, a)->a;
    at = cc::type_at(c, cc::node_at(c, a)->ty);
    if (at->kind != cc::AstTypeArray ||
        (at->flags & (cc::AstTypeFlagVla | cc::AstTypeFlagIncomplete)) ||
        at->n < 2 || !cc::eval(c, x->b, &cv) || cv.kind != cc::CcValueInteger)
        return;
    if (cc::node_at(c, a)->op == cc::AstNodeVariable)
        s = cc::node_at(c, a)->a;
    else if (cc::node_at(c, a)->op != cc::AstNodeMember)
        return;
    i = cv.i;
    if (i >= 0 && (i < static_cast<I128>(at->n) ||
                   (addr && i == static_cast<I128>(at->n))))
        return;
    {
        std::array<diag::Span, 2> r = {cc::node_range(c, a),
                                       cc::node_range(c, x->b)};
        diag::Record *d = nullptr;

        if (i < 0)
            d = cc::report_warning_begin(
                c, "array-bounds", true, nullptr, r[0].b,
                "array index %lld is before the beginning of the array",
                static_cast<long long>(i));
        else
            d = cc::report_warning_begin(
                c, "array-bounds", true, nullptr, r[0].b,
                "array index %lld is past the end of "
                "the array (that has type '%s')",
                static_cast<long long>(i),
                cc::type_array_name(c, cc::node_at(c, a)->ty));
        if (!d)
            return;
        diag::record_label_add(pp::diagnostics(c->p), d, r[1].b, r[1].e,
                               nullptr);
        if (diag::art_style(pp::diagnostics(c->p)) && i > -(1LL << 40) &&
            i < (1LL << 40)) {
            size_t len = 0;
            const char *src = pp::source_text(c->p, r[0].b, r[0].e, &len);
            int m = 0;
            const char *nm = nullptr;
            if (s) {
                nm = cc::identifier_name(c->syms[s].name, &m);
            } else {
                nm = nullptr;
            }

            if (!s && src && len <= 32 && !memchr(src, '\n', len))
                nm = src, m = static_cast<int>(len);
            if (nm)
                cc::array_bounds_art_draw(
                    c, d, nm, m, static_cast<long long>(at->n),
                    static_cast<long long>(i),
                    static_cast<long long>(cc::type_size(c, at->base)),
                    cc::tyname(c, at->base));
        }
        if (s) {
            int m = 0;
            const char *nm = cc::identifier_name(c->syms[s].name, &m);

            uint32_t selected = 0;
            if (c->syms[s].ple) {
                selected = c->syms[s].plb;
            } else {
                selected = c->syms[s].loc;
            }
            diag::record_note_add(pp::diagnostics(c->p), d, selected,
                                  "array '%.*s' declared here", m, nm);
        } else { /* a member */
            const cc::Field *f =
                &c->types.tags[cc::node_at(c, a)->b].f[cc::node_at(c, a)->c];
            int m = 0;
            const char *nm = cc::identifier_name(f->name, &m);
            uint32_t at0 = f->loc;
            size_t len = 0;
            const char *t = nullptr;

            /* clang: at the declaration's start, after the ';', '{' or '}' before it */
            for (uint32_t k = 256; k && !t; k /= 2)
                if (f->loc >= k)
                    t = pp::source_text(c->p, f->loc - k, f->loc, &len);
            if (t) {
                size_t j = len;

                while (j && t[j - 1] != ';' && t[j - 1] != '{' &&
                       t[j - 1] != '}')
                    j--;
                while (j < len && (t[j] == ' ' || t[j] == '\t' || t[j] == '\n'))
                    j++;
                if (j && j < len)
                    at0 = f->loc - static_cast<uint32_t>(len - j);
            }
            diag::record_note_add(pp::diagnostics(c->p), d, at0,
                                  "array '%.*s' declared here", m, nm);
        }
        cc::report_runtime(c, d); /* (clang: DiagRuntimeBehavior) */
    }
}

} // namespace cc

} // extern "C++"
