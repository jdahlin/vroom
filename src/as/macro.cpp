/* macro.c: .macro, .purgem, .rept, .irp/.irpc and .exitm: macros are expanded as text, as MC does,
 * and the expansion is parsed again as a new frame.
 *
 * A macro's body points into the source text, so the text passed to as_snippet_assemble must stay valid
 * until as_end.  A call compiles the body once into a template (pieces and argument slots, as_template)
 * and then appends each expansion to the context's expansion_text stack, which as_frame_pop unwinds to
 * the frame's mark.  Nesting is limited by AS_FRAMES_MAX and reported as an error, and so is a
 * missing .endm or .endr.  \@ counts instantiations through a->macro_instance_count; .altmacro changes the argument
 * syntax (a->altmacro_mode). */
#include <algorithm>
#include <array>
#include "common/literal.h"
#include "as-internal.h"
#include "common/span.h"

namespace as
{

/* ---------------------------------------------------------------- macros */

VPRIV as::Macro *macro_find(as::Context *a, const char *s, size_t n)
{
    uint32_t h = common::hash_bytes(s, n) & a->macro_mask;
    for (as::Macro *m = a->macro_table[h]; m; m = m->next)
        if (m->name.length == n && !memcmp(m->name.text, s, n))
            return m;
    return nullptr;
}

/* first word of a statement */
VPRIV as::Text text_first_word(const char *p, const char *e)
{
    p = as::whitespace_skip(p, e);
    const char *s = p;
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
        p++;
    return VCC_LITERAL(as::Text, s, (uint32_t)(p - s));
}

static int directive_is_loop(as::Text w)
{
    return as::text_equals(w, ".rept") || as::text_equals(w, ".irp") ||
           as::text_equals(w, ".irpc") || as::text_equals(w, ".rep");
}

/* Collect a macro-like body from the current frame up to the matching
 * .endm (macro = 1) or .endr.  Returns the raw text. */
static int macro_body_collect(as::Context *a, int macro, as::Text *body)
{
    as::Frame *f = &a->frames[a->frame_count - 1];
    const char *start = f->cursor;
    int depth = 0;
    while (f->cursor < f->end) {
        const char *raw, *s;
        size_t n = as::statement_next(a, f, &raw, &s);
        const char *t = as::whitespace_skip(s, s + n);
        if (t == s + n || *t != '.')
            continue;
        as::Text w = as::text_first_word(t, s + n);
        if (macro) {
            if (as::text_equals(w, ".endm") ||
                as::text_equals(w, ".endmacro")) {
                if (!depth) {
                    *body =
                        VCC_LITERAL(as::Text, start, (uint32_t)(raw - start));
                    return 0;
                }
                depth--;
            } else if (as::text_equals(w, ".macro"))
                depth++;
        } else {
            if (as::text_equals(w, ".endr")) {
                if (!depth) {
                    *body =
                        VCC_LITERAL(as::Text, start, (uint32_t)(raw - start));
                    return 0;
                }
                depth--;
            } else if (as::directive_is_loop(w))
                depth++;
        }
    }
    return as::error_report(a, macro ? "no matching '.endmacro' in definition"
                                     : "no matching '.endr' in definition");
}

/* parseMacroArgument: one argument as MC tokenises it, written as the text
 * the expansion will insert (strings unquoted unless vararg). */
static int text_is_operator_start(const char *p, const char *e)
{
    char c = *p;
    switch (c) {
    case '+':
    case '-':
    case '~':
    case '/':
    case '*':
    case '=':
    case '|':
    case '^':
    case '&':
    case '!':
    case '<':
    case '>':
        return 1;
    case '.':
        return !(p + 1 < e &&
                 as::char_is_identifier(static_cast<unsigned char>(p[1])));
    }
    return 0;
}
static int operator_length(const char *p, const char *e)
{
    char c = p[0], d = p + 1 < e ? p[1] : 0;
    if ((c == '=' && d == '=') || (c == '|' && d == '|') ||
        (c == '&' && d == '&') || (c == '!' && d == '=') ||
        (c == '<' && (d == '=' || d == '<' || d == '>')) ||
        (c == '>' && (d == '=' || d == '>')))
        return 2;
    return 1;
}

/* as_macro_argument_parse when the argument is a contiguous piece of the text (no
 * string, no blanks around an operator, no error): *out points into the
 * text.  Returns 0 if as_macro_argument_parse must do it. */
static int macro_argument_parse_plain(const char **pp, const char *e,
                                      int vararg, as::Text *out)
{
    const char *p = *pp, *end;
    if (vararg) {
        p = as::whitespace_skip(p, e);
        const char *q = e;
        while (q > p && (q[-1] == ' ' || q[-1] == '\t'))
            q--;
        *pp = e;
        *out = VCC_LITERAL(as::Text, p, (uint32_t)(q - p));
        return 1;
    }
    const char *s = p;
    int depth = 0;
    for (;;) {
        if (depth == 0) {
            if (p < e && *p == ',') {
                end = p;
                break;
            }
            if (p < e && (*p == ' ' || *p == '\t')) {
                end = p;
                p = as::whitespace_skip(p, e);
                if (p < e && as::text_is_operator_start(p, e))
                    return 0;
                break;
            }
            if (p < e && as::text_is_operator_start(p, e)) {
                if (*p == '=' && p + 1 < e && p[1] != '=')
                    return 0;
                p += as::operator_length(p, e);
                if (p < e && (*p == ' ' || *p == '\t' || *p == '\r' ||
                              *p == '\f' || *p == '\v'))
                    return 0;
                continue;
            }
        }
        if (p >= e) {
            end = p;
            break;
        }
        char c = *p;
        if (c == '(')
            depth++;
        else if (c == ')' && depth)
            depth--;
        if (c == '"')
            return 0;
        if (c == ' ' || c == '\t') {
            p = as::whitespace_skip(p, e);
            continue;
        }
        if (as::char_is_identifier(static_cast<unsigned char>(c))) {
            while (p < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*p)))
                p++;
            continue;
        }
        if (c == '=' && depth == 0)
            return 0;
        p++;
    }
    if (depth)
        return 0;
    *pp = p;
    *out = VCC_LITERAL(as::Text, s, (uint32_t)(end - s));
    return 1;
}

static int macro_argument_parse(as::Context *a, const char **pp, const char *e,
                                int vararg, as::Text *out)
{
    const char *p = *pp;
    char *buf = static_cast<char *>(
        as::region_alloc(&a->expansion_text, static_cast<size_t>(e - p) + 1));
    size_t n = 0;
    if (vararg) {
        p = as::whitespace_skip(p, e);
        const char *q = e;
        while (q > p && (q[-1] == ' ' || q[-1] == '\t'))
            q--;
        memcpy(buf, p, static_cast<size_t>(q - p));
        n = static_cast<size_t>(q - p);
        *pp = e;
        *out = VCC_LITERAL(as::Text, buf, (uint32_t)n);
        return 0;
    }
    int depth = 0;
    for (;;) {
        int space = 0;
        if (depth == 0) {
            if (p < e && *p == ',')
                break;
            if (p < e && (*p == ' ' || *p == '\t')) {
                p = as::whitespace_skip(p, e);
                space = 1;
            }
            if (p < e && as::text_is_operator_start(p, e)) {
                if (*p == '=' && p + 1 < e && p[1] != '=')
                    return as::error_report(
                        a, "unexpected token in macro instantiation");
                int k = as::operator_length(p, e);
                memcpy(buf + n, p, static_cast<size_t>(k));
                n += static_cast<size_t>(k);
                p += k;
                p = as::whitespace_skip(p, e);
                continue;
            }
            if (space)
                break;
        }
        if (p >= e)
            break;
        char c = *p;
        if (c == '(')
            depth++;
        else if (c == ')' && depth)
            depth--;
        if (c == '"') {
            const char *s = ++p;
            while (p < e && *p != '"') {
                if (*p == '\\' && p + 1 < e)
                    p++;
                p++;
            }
            memcpy(buf + n, s, static_cast<size_t>(p - s));
            n += static_cast<size_t>(p - s);
            if (p < e)
                p++;
            continue;
        }
        if (c == ' ' || c == '\t') {
            const char *s = p;
            p = as::whitespace_skip(p, e);
            memcpy(buf + n, s, static_cast<size_t>(p - s));
            n += static_cast<size_t>(p - s);
            continue;
        }
        if (as::char_is_identifier(static_cast<unsigned char>(c))) {
            const char *s = p;
            while (p < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*p)))
                p++;
            memcpy(buf + n, s, static_cast<size_t>(p - s));
            n += static_cast<size_t>(p - s);
            continue;
        }
        if (c == '=' && depth == 0)
            return as::error_report(a,
                                    "unexpected token in macro instantiation");
        buf[n++] = c;
        p++;
    }
    if (depth)
        return as::error_report(a, "unbalanced parentheses in argument");
    vregion_truncate(&a->expansion_text,
                     (size_t)((uint8_t *)buf - a->expansion_text.base) + n);
    *pp = p;
    *out = VCC_LITERAL(as::Text, buf, (uint32_t)n);
    return 0;
}

/* expandMacro: body with \param, \@, \+, \() substitutions.  The body is
 * compiled once into pieces (r is the region for them), then each
 * expansion is copies. */
static as::Template
template_compile(as::Context *a, common::Region *r, as::Text body,
                 common::VspanRange<const as::MacroParameter> ps, int at)
{
    const char *b = body.text;
    size_t n = body.length, nbs = 0;
    for (const char *q = b; (q = static_cast<const char *>(memchr(
                                 q, '\\', static_cast<size_t>(b + n - q))));
         q++)
        nbs++;
    as::Template t = {
        .pieces = static_cast<as::TemplatePiece *>(
            as::region_alloc(r, sizeof(as::TemplatePiece) * (nbs + 1))),
        .count = 0};
    size_t lit = 0, i = 0;
    while (i < n) {
        const char *q = static_cast<const char *>(memchr(b + i, '\\', n - i));
        if (!q)
            break;
        i = static_cast<size_t>(q - b);
        if (i + 1 == n)
            break;
        int32_t k;
        size_t skip;
        if (at && b[i + 1] == '@')
            k = -2, skip = 2;
        else if (b[i + 1] == '+')
            k = -3, skip = 2;
        else if (b[i + 1] == '(' && i + 2 < n && b[i + 2] == ')')
            k = -1, skip = 3;
        else {
            size_t pos = i + 1, j = pos;
            while (j < n &&
                   as::char_is_identifier(static_cast<unsigned char>(b[j])))
                j++;
            uint32_t m;
            for (m = 0; m < ps.size(); m++)
                if (ps[m].name.length == j - pos &&
                    !memcmp(ps[m].name.text, b + pos, j - pos))
                    break;
            if (m == ps.size()) {
                i = pos;
                continue;
            } /* '\' and the name stay as they are */
            k = static_cast<int32_t>(m), skip = j - i;
        }
        t.pieces[t.count++] = VCC_LITERAL(as::TemplatePiece, (uint32_t)lit,
                                          (uint32_t)(i - lit), k);
        i += skip;
        lit = i;
    }
    if (lit < n)
        t.pieces[t.count++] = VCC_LITERAL(as::TemplatePiece, (uint32_t)lit,
                                          (uint32_t)(n - lit), -1);
    (void)a;
    return t;
}

/* .altmacro: a parameter name is replaced wherever it stands as a whole
 * identifier, with or without the backslash */
static as::Template
template_compile_altmacro(common::Region *r, as::Text body,
                          common::VspanRange<const as::MacroParameter> ps)
{
    const char *b = body.text;
    size_t n = body.length;
    as::Template t = {
        .pieces = static_cast<as::TemplatePiece *>(
            as::region_alloc(r, sizeof(as::TemplatePiece) * (n / 2 + 2))),
        .count = 0};
    size_t lit = 0, i = 0;
    while (i < n) {
        size_t st = i;
        int bs = b[i] == '\\';
        if (bs)
            i++;
        if (i < n && as::char_is_identifier(static_cast<unsigned char>(b[i])) &&
            (bs || st == 0 ||
             !as::char_is_identifier(static_cast<unsigned char>(b[st - 1])))) {
            size_t j = i;
            while (j < n &&
                   as::char_is_identifier(static_cast<unsigned char>(b[j])))
                j++;
            uint32_t m;
            for (m = 0; m < ps.size(); m++)
                if (ps[m].name.length == j - i &&
                    !memcmp(ps[m].name.text, b + i, j - i))
                    break;
            if (m < ps.size()) {
                t.pieces[t.count++] =
                    VCC_LITERAL(as::TemplatePiece, (uint32_t)lit,
                                (uint32_t)(st - lit), (int32_t)m);
                lit = j;
            }
            i = j;
            continue;
        }
        if (!bs)
            i++;
    }
    if (lit < n)
        t.pieces[t.count++] = VCC_LITERAL(as::TemplatePiece, (uint32_t)lit,
                                          (uint32_t)(n - lit), -1);
    return t;
}

/* an .altmacro argument: %expr is its value in decimal, <text> is text with
 * !c standing for c */
static int macro_argument_parse_altmacro(as::Context *a, const char **pp,
                                         const char *e, as::Text *out)
{
    const char *p = *pp;
    if (*p == '%') {
        p++;
        int64_t v;
        if (as::expression_absolute_parse(a, &p, e, &v))
            return -1;
        std::array<char, 24> buf;
        int k =
            snprintf(buf.data(), sizeof buf, "%lld", static_cast<long long>(v));
        *out = as::text_duplicate(a, buf.data(), static_cast<size_t>(k));
    } else {
        char *o = static_cast<char *>(
            as::region_alloc(&a->definitions, static_cast<size_t>(e - p) + 1));
        size_t n = 0;
        for (p++; p < e && *p != '>'; p++) {
            if (*p == '!' && p + 1 < e)
                p++;
            o[n++] = *p;
        }
        if (p >= e)
            return as::error_report(a, "expected '>'");
        p++;
        *out = VCC_LITERAL(as::Text, o, (uint32_t)n);
    }
    *pp = p;
    return 0;
}

static char *unsigned_format(char *o, uint32_t v)
{
    std::array<char, 10> tmp;
    int k = 0;
    do
        tmp[static_cast<size_t>(k++)] = static_cast<char>('0' + v % 10),
        v /= 10;
    while (v);
    while (k)
        *o++ = tmp[static_cast<size_t>(--k)];
    return o;
}

/* copy n bytes to o, which may be overwritten up to 16 bytes past n (the
 * expansion stack has room); short copies are one 16-byte load when that
 * stays in the source's page */
static inline void text_copy_overrun(char *o, const char *s, size_t n)
{
#ifdef __aarch64__
    if (n <= 16 && ((uintptr_t)s & 4095) <= 4096 - 16) {
        vst1q_u8((uint8_t *)o, vld1q_u8((const uint8_t *)s));
        return;
    }
#endif
    memcpy(o, s, n);
}

static size_t template_expand(as::Context *a, char *o, const char *b,
                              as::Template t, const as::Text *args,
                              uint32_t count)
{
    char *o0 = o;
    for (const auto &piece : common::vspan(t.pieces, t.count)) {
        const as::TemplatePiece *p = &piece;
        as::text_copy_overrun(o, b + p->offset, p->length);
        o += p->length;
        if (p->argument_index >= 0) {
            as::text_copy_overrun(o, args[p->argument_index].text,
                                  args[p->argument_index].length);
            o += args[p->argument_index].length;
        } else if (p->argument_index == -2)
            o = as::unsigned_format(o, a->macro_instance_count);
        else if (p->argument_index == -3)
            o = as::unsigned_format(o, count);
    }
    return static_cast<size_t>(o - o0);
}

static size_t template_expand_bound(as::Text body,
                                    common::VspanRange<const as::Text> args)
{
    size_t m = 0;
    for (const auto &arg : args)
        m = std::max<size_t>(arg.length, m);
    return body.length * (m + 12) + 16;
}

VPRIV int directive_macro(as::Context *a, const char *p, const char *e)
{
    as::Text name;
    /* names from file text (not a->statement_buffer) stay valid; others are copied */
    int keep =
        a->frames[a->frame_count - 1].kind == as::AsFrameFile &&
        !(reinterpret_cast<const uint8_t *>(p) >= a->statement_buffer.base &&
          reinterpret_cast<const uint8_t *>(p) <
              a->statement_buffer.base + a->statement_buffer.cap);
    p = as::whitespace_skip(p, e);
    const char *s = p;
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
        p++;
    if (p == s)
        return as::error_report(a, "expected identifier in '.macro' directive");
    name = keep ? VCC_LITERAL(as::Text, s, (uint32_t)(p - s))
                : as::text_duplicate(a, s, static_cast<size_t>(p - s));
    std::array<as::MacroParameter, 64> ps;
    uint32_t np = 0;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',')
        p = as::whitespace_skip(p + 1, e);
    while (p < e) {
        if (np >= 64)
            return as::error_report(a, "too many macro parameters");
        as::MacroParameter *q = &ps[np++];
        memset(q, 0, sizeof *q);
        s = p;
        while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
            p++;
        if (p == s)
            return as::error_report(
                a, "expected identifier in '.macro' directive");
        q->name = keep ? VCC_LITERAL(as::Text, s, (uint32_t)(p - s))
                       : as::text_duplicate(a, s, static_cast<size_t>(p - s));
        p = as::whitespace_skip(p, e);
        if (p < e && *p == ':') {
            p = as::whitespace_skip(p + 1, e);
            s = p;
            while (p < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*p)))
                p++;
            as::Text qq = {.text = s, .length = static_cast<uint32_t>(p - s)};
            if (as::text_equals(qq, "req"))
                q->is_required = 1;
            else if (as::text_equals(qq, "vararg"))
                q->is_variadic = 1;
            else
                return as::error_report(a, "invalid macro parameter qualifier");
            p = as::whitespace_skip(p, e);
        }
        if (p < e && *p == '=') {
            p = as::whitespace_skip(p + 1, e);
            as::Text d;
            size_t mark = a->expansion_text.used;
            if (as::macro_argument_parse(a, &p, e, 0, &d))
                return -1;
            q->default_value = as::text_duplicate(a, d.text, d.length);
            vregion_truncate(&a->expansion_text, mark);
            p = as::whitespace_skip(p, e);
        }
        if (p < e && *p == ',')
            p = as::whitespace_skip(p + 1, e);
    }
    as::Text body;
    if (as::macro_body_collect(a, 1, &body))
        return -1;
    auto *m = static_cast<as::Macro *>(
        as::region_alloc(&a->definitions, sizeof(as::Macro)));
    m->name = name;
    m->params = static_cast<as::MacroParameter *>(as::region_alloc(
        &a->definitions, sizeof(as::MacroParameter) * (np ? np : 1)));
    memcpy(m->params, ps.data(), sizeof(as::MacroParameter) * np);
    m->parameter_count = np;
    /* file text outlives the macro (as_snippet_assemble's contract); expansions do not */
    m->body = a->frames[a->frame_count - 1].kind == as::AsFrameFile
                  ? body
                  : as::text_duplicate(a, body.text, body.length);
    m->invocation_count = 0;
    m->asm_template = VCC_LITERAL(as::Template, 0, 0);
    if (a->macro_count * 2 >= a->macro_mask) {
        uint32_t nm = a->macro_mask * 2 + 1;
        auto **t = static_cast<as::Macro **>(
            as::region_alloc(&a->definitions, sizeof(as::Macro *) * (nm + 1)));
        memset(t, 0, sizeof *t * (nm + 1));
        for (uint32_t i = 0; i <= a->macro_mask; i++)
            for (as::Macro *x = a->macro_table[i], *nx; x; x = nx) {
                nx = x->next;
                uint32_t h =
                    common::hash_bytes(x->name.text, x->name.length) & nm;
                x->next = t[h];
                t[h] = x;
            }
        a->macro_table = t;
        a->macro_mask = nm;
    }
    uint32_t h = common::hash_bytes(name.text, name.length) & a->macro_mask;
    for (as::Macro *x = a->macro_table[h]; x; x = x->next)
        if (x->name.length == name.length &&
            !memcmp(x->name.text, name.text, name.length))
            return as::error_report(a, "macro '%.*s' is already defined",
                                    static_cast<int>(name.length), name.text);
    m->next = a->macro_table[h];
    a->macro_table[h] = m;
    a->macro_count++;
    return 0;
}

VPRIV int directive_purgem(as::Context *a, const char *p, const char *e)
{
    as::Text n = as::text_first_word(p, e);
    uint32_t h = common::hash_bytes(n.text, n.length) & a->macro_mask;
    for (as::Macro **pm = &a->macro_table[h]; *pm; pm = &(*pm)->next)
        if ((*pm)->name.length == n.length &&
            !memcmp((*pm)->name.text, n.text, n.length)) {
            *pm = (*pm)->next;
            a->macro_count--;
            return 0;
        }
    return as::error_report(a, "macro '%.*s' is not defined",
                            static_cast<int>(n.length), n.text);
}

VPRIV int macro_invoke(as::Context *a, as::Macro *m, const char *p,
                       const char *e)
{
    size_t mark = a->expansion_text.used;
    std::array<as::Text, 64> args;
    std::array<uint8_t, 64> set = {0};
    uint32_t np = m->parameter_count, pi = 0;
    p = as::whitespace_skip(p, e);
    int hasvararg = np && m->params[np - 1].is_variadic;
    for (uint32_t k = 0; k < np; k++)
        args[k] = VCC_LITERAL(as::Text, "", 0);
    if (p < e) {
        for (;;) {
            /* keyword argument? */
            const char *q = p;
            while (q < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*q)))
                q++;
            const char *r = as::whitespace_skip(q, e);
            int kw = q > p && r < e && *r == '=' && !(r + 1 < e && r[1] == '=');
            uint32_t k;
            if (kw) {
                for (k = 0; k < np; k++)
                    if (m->params[k].name.length ==
                            static_cast<uint32_t>(q - p) &&
                        !memcmp(m->params[k].name.text, p,
                                static_cast<size_t>(q - p)))
                        break;
                if (k == np)
                    return as::error_report(a,
                                            "parameter named '%.*s' does not "
                                            "exist for macro '%.*s'",
                                            static_cast<int>(q - p), p,
                                            static_cast<int>(m->name.length),
                                            m->name.text);
                p = as::whitespace_skip(r + 1, e);
            } else {
                if (pi >= np) {
                    if (!np)
                        return as::error_report(
                            a, "too many positional arguments");
                    return as::error_report(a, "too many positional arguments");
                }
                k = pi++;
            }
            /* the arguments are used before the statement text changes */
            int va = hasvararg && k == np - 1;
            if (a->altmacro_mode && p < e && (*p == '%' || *p == '<')) {
                if (as::macro_argument_parse_altmacro(a, &p, e, &args[k]))
                    return -1;
            } else if (!as::macro_argument_parse_plain(&p, e, va, &args[k]) &&
                       as::macro_argument_parse(a, &p, e, va, &args[k]))
                return -1;
            set[k] = 1;
            p = as::whitespace_skip(p, e);
            if (p >= e)
                break;
            if (*p == ',') {
                p = as::whitespace_skip(p + 1, e);
                if (p >= e) {
                    if (pi < np)
                        set[pi] = 1, args[pi] = VCC_LITERAL(as::Text, "", 0);
                    break;
                }
            }
        }
    }
    for (uint32_t k = 0; k < np; k++) {
        if (set[k] && args[k].length)
            continue;
        if (!set[k] || !args[k].length) {
            if (m->params[k].default_value.length &&
                !(set[k] && args[k].length))
                args[k] = m->params[k].default_value;
            else if (m->params[k].is_required && !set[k])
                return as::error_report(
                    a,
                    "missing value for required parameter "
                    "'%.*s' in macro '%.*s'",
                    static_cast<int>(m->params[k].name.length),
                    m->params[k].name.text, static_cast<int>(m->name.length),
                    m->name.text);
            else if (m->params[k].is_required && !args[k].length)
                return as::error_report(
                    a,
                    "missing value for required parameter "
                    "'%.*s' in macro '%.*s'",
                    static_cast<int>(m->params[k].name.length),
                    m->params[k].name.text, static_cast<int>(m->name.length),
                    m->name.text);
        }
    }
    as::Template tt;
    if (a->altmacro_mode)
        tt = as::template_compile_altmacro(&a->definitions, m->body,
                                           common::vspan(m->params, np));
    else {
        if (!m->asm_template.pieces)
            m->asm_template = as::template_compile(
                a, &a->definitions, m->body, common::vspan(m->params, np), 1);
        tt = m->asm_template;
    }
    char *o = static_cast<char *>(as::region_alloc(
        &a->expansion_text,
        as::template_expand_bound(m->body, common::vspan(args.data(), np))));
    size_t n = as::template_expand(a, o, m->body.text, tt, args.data(),
                                   m->invocation_count);
    vregion_truncate(&a->expansion_text,
                     (size_t)((uint8_t *)o - a->expansion_text.base) + n);
    a->macro_instance_count++;
    m->invocation_count++;
    return as::frame_push(a, o, n, as::AsFrameMacro, mark);
}

VPRIV int directive_rept(as::Context *a, const char *p, const char *e)
{
    int64_t cnt;
    if (as::expression_absolute_parse(a, &p, e, &cnt))
        return -1;
    if (cnt < 0)
        return as::error_report(a, "Count is negative");
    uint32_t at;
    if (a->frame_count) {
        at = a->frames[a->frame_count - 1].statement_line;
    } else {
        at = 0;
    } /* (the .rept line, not .endr's) */
    as::Text body;
    if (as::macro_body_collect(a, 0, &body))
        return -1;
    size_t mark = a->expansion_text.used;
    as::Template t = as::template_compile(a, &a->expansion_text, body, {}, 0);
    char *o = static_cast<char *>(as::region_alloc(
        &a->expansion_text, as::template_expand_bound(body, {}) *
                                static_cast<size_t>(cnt ? cnt : 1)));
    size_t n = 0;
    for (int64_t i = 0; i < cnt; i++)
        n += as::template_expand(a, o + n, body.text, t, nullptr, 0);
    vregion_truncate(&a->expansion_text,
                     (size_t)((uint8_t *)o - a->expansion_text.base) + n);
    if (as::frame_push(a, o, n, as::AsFrameLoop, mark))
        return -1;
    a->frames[a->frame_count - 1].caller_line = at;
    return 0;
}

VPRIV int directive_irp(as::Context *a, const char *p, const char *e, int chars)
{
    p = as::whitespace_skip(p, e);
    const char *s = p;
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
        p++;
    if (p == s)
        return as::error_report(a, "expected identifier in '.irp' directive");
    as::MacroParameter par;
    memset(&par, 0, sizeof par);
    par.name = VCC_LITERAL(as::Text, s, (uint32_t)(p - s));
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ',')
        return as::error_report(a, "expected comma");
    p = as::whitespace_skip(p + 1, e);
    size_t mark = a->expansion_text.used;
    std::array<as::Text, 1024> vals;
    uint32_t nv = 0;
    for (;;) {
        if (nv >= 1024)
            return as::error_report(a, "too many .irp values");
        if (as::macro_argument_parse(a, &p, e, 0, &vals[nv++]))
            return -1;
        p = as::whitespace_skip(p, e);
        if (p >= e)
            break;
        if (*p == ',')
            p = as::whitespace_skip(p + 1, e);
    }
    as::Text body;
    /* the param name lives in a->statement_buffer, which as_macro_body_collect overwrites */
    par.name = as::text_duplicate(a, par.name.text, par.name.length);
    uint32_t at;
    if (a->frame_count) {
        at = a->frames[a->frame_count - 1].statement_line;
    } else {
        at = 0;
    }
    if (as::macro_body_collect(a, 0, &body))
        return -1;
    if (chars) {
        as::Text v = vals[0];
        nv = 0;
        std::array<as::Text, 1024> cv;
        for (uint32_t i = 0; i < v.length && i < 1024; i++)
            cv[nv++] = VCC_LITERAL(as::Text, v.text + i, 1);
        memcpy(vals.data(), cv.data(), sizeof(as::Text) * nv);
    }
    size_t tot = 0;
    for (const auto &val : common::vspan(vals.data(), nv))
        tot += as::template_expand_bound(body, common::vspan(&val, 1));
    as::Template t = as::template_compile(a, &a->expansion_text, body,
                                          common::vspan(&par, 1), 1);
    char *o =
        static_cast<char *>(as::region_alloc(&a->expansion_text, tot + 1));
    size_t n = 0;
    for (const auto &val : common::vspan(vals.data(), nv))
        n += as::template_expand(a, o + n, body.text, t, &val, 0);
    vregion_truncate(&a->expansion_text,
                     (size_t)((uint8_t *)o - a->expansion_text.base) + n);
    if (as::frame_push(a, o, n, as::AsFrameLoop, mark))
        return -1;
    a->frames[a->frame_count - 1].caller_line = at;
    return 0;
}

VPRIV int directive_exitm(as::Context *a)
{
    for (int i = a->frame_count - 1; i >= 0; i--) {
        if (a->frames[i].kind == as::AsFrameMacro) {
            a->condition_count = static_cast<int>(a->frames[i].condition_count);
            while (a->frame_count > i)
                as::frame_pop(a);
            return 0;
        }
    }
    return as::error_report(
        a, "unexpected '.exitm' in file, no current macro definition");
}

} // namespace as
