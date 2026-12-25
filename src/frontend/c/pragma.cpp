/* vcc front end: #pragma pack, weak, visibility, ms_struct and STDC */
#include <array>
#include <bit>
#include <string_view>
#include "common/hash.h"
#include "common/literal.h"
#include "cc-internal.h"

namespace cc
{

/* #pragma pack as clang: pack(AST_NODE), pack(), push[, id][, AST_NODE], pop[, id][, AST_NODE],
   show.  pack[npack-1] is the current value (bytes, 0: default), the entries
   below are saved ones, packid[i] the label of pack[i] (0: none).  A
   malformed pragma or a value other than 0/1/2/4/8/16 is ignored whole. */
static int pragma_pack_word_parse(const char **ps, const char *e,
                                  const char **w)
{
    const char *s = *ps;
    int n = 0;

    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    *w = s;
    while (s < e && (((*s | 32) >= 'a' && (*s | 32) <= 'z') ||
                     (*s >= '0' && *s <= '9') || *s == '_' || *s == '\''))
        s++, n++;
    *ps = s;
    return n;
}

static void pragma_pack_set(cc::Context *c, uint32_t v)
{
    if (!c->npack)
        c->pack[0] = 0, c->packid[0] = 0, c->npack = 1;
    c->pack[c->npack - 1] = v;
}

static void pragma_pack_parse(cc::Context *c, const char *s, const char *e)
{
    const char *w = nullptr, *it[3];
    int n = 0, len[3], ni = 0, push = 0, pop = 0;
    uint64_t id = 0;
    long v = -1;

    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    if (s == e || *s++ != '(')
        return;
    for (;;) {
        n = cc::pragma_pack_word_parse(&s, e, &w);
        while (s < e && (*s == ' ' || *s == '\t'))
            s++;
        if (n) {
            if (ni == 3)
                return;
            it[ni] = w, len[ni++] = n;
        }
        if (s < e && *s == ')')
            break;
        if (s == e || *s != ',' || !n)
            return;
        s++;
    }
    for (int i = 0; i < ni; i++) {
        if (it[i][0] >= '0' && it[i][0] <= '9') {
            char *x = nullptr;
            if (v >= 0)
                return;
            char *digits = VALLOCA(char, len[i] + 1);
            size_t used = 0;

            for (int k = 0; k < len[i]; k++)
                if (it[i][k] != '\'') /* a C23 digit separator */
                    digits[used++] = it[i][k];
            digits[used] = 0;
            v = strtol(digits, &x, 0);
            if (x != digits + used ||
                (v && (v < 0 || v > 16 ||
                       !std::has_single_bit(static_cast<unsigned long>(v)))))
                return;
        } else if (i == 0 && len[i] == 4 && !memcmp(it[i], "push", 4))
            push = 1;
        else if (i == 0 && len[i] == 3 && !memcmp(it[i], "pop", 3))
            pop = 1;
        else if (i == 0 && len[i] == 4 && !memcmp(it[i], "show", 4)) {
            if (ni != 1)
                return;
            return;
        } else if ((push || pop) && !id && v < 0) {
            id = common::hash_fnv1a(it[i], static_cast<size_t>(len[i])) | 1;
        } else
            return;
    }
    if (!push && !pop) {
        if (ni > 1)
            return;
        uint32_t selected = 0;
        if (v < 0) {
            selected = 0;
        } else {
            selected = static_cast<uint32_t>(v);
        }
        cc::pragma_pack_set(c, selected);
        return;
    }
    if (push) {
        uint32_t cur = 0;
        if (c->npack) {
            cur = c->pack[c->npack - 1];
        } else {
            cur = 0;
        }
        if (!c->npack)
            c->pack[0] = 0, c->npack = 1;
        if (c->npack == 64)
            return;
        c->packid[c->npack - 1] = id;
        c->pack[c->npack] = cur, c->packid[c->npack] = 0;
        c->npack++;
    } else if (c->npack > 1) {
        if (!id)
            c->npack--;
        else
            for (int i = c->npack - 2; i >= 0; i--)
                if (c->packid[i] == id) {
                    c->npack = i + 1;
                    break;
                }
        c->packid[c->npack - 1] = 0;
    }
    if (v >= 0)
        cc::pragma_pack_set(c, static_cast<uint32_t>(v));
}

/* the code after this pragma reads the floating-point environment, its rounding mode or its
   exceptions: Microsoft's fenv_access(on) and float_control(except, on), clang fp
   exceptions(strict) or (maytrap); STDC FENV_ACCESS is pragma_stdc_parse's */
static bool pragma_reads_environment(const char *s, const char *e)
{
    std::array<char, 128> kept = {};
    size_t length = 0;

    for (; s < e && length < kept.size(); s++)
        if (*s != ' ' && *s != '\t')
            kept[length++] = *s;
    const std::string_view text(kept.data(), length);
    if (text.starts_with("clangfp"))
        return text.contains("exceptions(strict)") ||
               text.contains("exceptions(maytrap)");
    return text.starts_with("fenv_access(on") ||
           text.starts_with("float_control(except,on");
}

/* the word at *s, spaces and tabs skipped before and after it */
static std::string_view pragma_word_take(const char **s, const char *e)
{
    const char *p = *s;

    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    const char *b = p;
    while (p < e && *p != ' ' && *p != '\t')
        p++;
    std::string_view word(b, static_cast<size_t>(p - b));
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    *s = p;
    return word;
}

/* #pragma STDC FP_CONTRACT and FENV_ACCESS (C11 6.10.6p2): in force to the end of the compound
   statement, or of the file; compound_statement_parse puts the outer state back */
static void pragma_stdc_parse(cc::Context *c, const char *s, const char *e)
{
    std::string_view name = pragma_word_take(&s, e),
                     value = pragma_word_take(&s, e);
    unsigned state = c->fp_state;

    if (value != "ON" && value != "OFF" && value != "DEFAULT")
        return;
    if (name == "FP_CONTRACT") {
        state &= ~static_cast<unsigned>(cc::AstBodyFlagNoContraction |
                                        cc::AstBodyFlagContraction);
        if (value == "OFF")
            state |= cc::AstBodyFlagNoContraction;
        else if (value == "ON")
            state |= cc::AstBodyFlagContraction;
    } else if (name == "FENV_ACCESS") {
        state &= ~static_cast<unsigned>(cc::AstBodyFlagFenvAccess);
        if (value == "ON")
            state |= cc::AstBodyFlagFenvAccess;
    } else {
        return;
    }
    if (c->dr_on) [[unlikely]]
        cc::replay_pragma_log(c, 2);
    c->fp_state = static_cast<uint8_t>(state);
    c->fp_state_seen |= c->fp_state;
}

/* #pragma: STDC, pack and weak change semantics; the rest is ignored here */
CC_PRIVATE void pragma_parse(cc::Context *c, const pp::Ptok *t)
{
    const char *s = t->s, *e = t->s + t->len;

    if (static_cast<size_t>(e - s) < 11 || memcmp(s, "pragma", 6))
        return;
    s += 6;
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    if (e - s > 5 && !memcmp(s, "STDC", 4) && (s[4] == ' ' || s[4] == '\t')) {
        cc::pragma_stdc_parse(c, s + 4, e);
        return;
    }
    if (e - s >= 4 && !memcmp(s, "weak", 4) &&
        (e - s == 4 || s[4] == ' ' || s[4] == '\t')) {
        if (c->dr_on) [[unlikely]]
            cc::replay_pragma_log(c, 1);
        cc::pragma_weak_parse(c, s + 4, e, t->s, t->loc, false);
        return;
    }
    constexpr std::string_view rename = "redefine_extname";
    std::string_view text(s, static_cast<size_t>(e - s));
    if (text.starts_with(rename) &&
        (text.size() == rename.size() || text[rename.size()] == ' ' ||
         text[rename.size()] == '\t')) {
        if (c->dr_on) [[unlikely]]
            cc::replay_pragma_log(c, 1);
        cc::pragma_weak_parse(c, s + rename.size(), e, t->s, t->loc, true);
        return;
    }
    if (e - s > 14 && !memcmp(s, "GCC visibility", 14)) {
        /* #pragma GCC visibility push(hidden) / pop: the default for later declarations */
        const char *q = s + 14;

        while (q < e && (*q == ' ' || *q == '\t'))
            q++;
        if (e - q >= 3 && !memcmp(q, "pop", 3)) {
            if (c->nvis)
                c->nvis--;
        } else if (e - q >= 4 && !memcmp(q, "push", 4)) {
            const char *a = static_cast<const char *>(
                           (memchr(q, '(', static_cast<size_t>(e - q)))),
                       *b = static_cast<const char *>(
                           (a ? memchr(a, ')', static_cast<size_t>(e - a))
                              : nullptr));

            if (a && b && c->nvis < 16) {
                size_t n = 0;
                char *keep = nullptr;

                for (a++; a < b && (*a == ' ' || *a == '\t'); a++)
                    ;
                while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
                    b--;
                n = static_cast<size_t>(b - a);
                keep = static_cast<char *>(cc::heap_allocate(c, n + 1));
                memcpy(keep, a, n);
                keep[n] = 0;
                c->strs[c->nstr] = VCC_LITERAL(Cstr, keep, (uint32_t)(n + 1), 1,
                                               lex::LexTokenString);
                c->visstk[c->nvis++] =
                    ++c->nstr; /* (string index + 1, as attrs.visibility) */
            }
        }
        return;
    }
    /* (off is the default, and does not take back what a function before it was) */
    if (cc::pragma_reads_environment(s, e))
        c->floating_environment = true;
    if (e - s >= 9 && !memcmp(s, "ms_struct", 9) &&
        (e - s == 9 || s[9] == ' ' || s[9] == '\t')) {
        if (c->dr_on) [[unlikely]]
            cc::replay_pragma_log(c, 2);
        s += 9;
        while (s < e && (*s == ' ' || *s == '\t'))
            s++;
        c->ms_struct = e - s >= 2 && !memcmp(s, "on", 2);
        return;
    }
    if (static_cast<size_t>(e - s) < 4 || memcmp(s, "pack", 4))
        return;
    if (c->dr_on) [[unlikely]]
        cc::replay_pragma_log(c, 2);
    cc::pragma_pack_parse(c, s + 4, e);
}

} // namespace cc
