/* conditional.c: conditional assembly: .if, .ifdef, .ifc, .elseif, .else, .endif and their relatives.
 *
 * The conditions are one stack in the context (depth AS_CONDITIONS_MAX) shared by all frames, so an
 * .if may be closed in another macro expansion; an .if still open at the end of the input is
 * reported by as_end.  While the top is ignored the statement loop (as_statement_assemble) skips every
 * statement except the conditional directives themselves, which it hands to as_directive_conditional
 * first, so an ignored branch is never parsed and cannot report errors.  A misplaced .else or .endif
 * fails the assembly with MC's message. */
module;

#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module as;

import :internal;

extern "C++" {

namespace as
{

/* ---------------------------------------------------------------- conditionals */

int condition_is_ignored(as::Context *a)
{
    return a->condition_count &&
           a->conditions[a->condition_count - 1].is_ignored;
}

static int condition_push(as::Context *a, int met)
{
    if (a->condition_count >= AS_CONDITIONS_MAX)
        return as::error_report(a, "conditionals nested too deeply");
    int parent = as::condition_is_ignored(a);
    as::Condition *c = &a->conditions[a->condition_count++];
    c->kind = 1;
    c->is_met = static_cast<uint8_t>(!parent && met);
    c->is_ignored = static_cast<uint8_t>(parent || !met);
    return 0;
}

as::Text text_trim(const char *p, const char *e)
{
    p = as::whitespace_skip(p, e);
    while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
        e--;
    return VCC_LITERAL(as::Text, p, (uint32_t)(e - p));
}

/* .ifc/.ifnc operand: quoted string or text up to ',' */
static as::Text condition_string_parse(const char **pp, const char *e)
{
    const char *p = as::whitespace_skip(*pp, e);
    if (p < e && *p == '\'') { /* GNU allows quotes; MC: string token */
    }
    if (p < e && *p == '"') {
        const char *s = ++p;
        while (p < e && *p != '"')
            p++;
        as::Text r = {.text = s, .length = static_cast<uint32_t>(p - s)};
        if (p < e)
            p++;
        *pp = p;
        return r;
    }
    const char *s = p;
    while (p < e && *p != ',')
        p++;
    *pp = p;
    return as::text_trim(s, p);
}

/* conditional directives; returns 1 if w was one */
int directive_conditional(as::Context *a, as::Text w, const char *p,
                          const char *e, int *rc)
{
    if (w.length < 3 || w.text[0] != '.' ||
        (w.text[1] != 'e' && w.text[1] != 'i'))
        return 0;
    *rc = 0;
    if (as::text_equals(w, ".endif")) {
        if (!a->condition_count) {
            *rc = as::error_report(
                a, "Encountered a .endif that doesn't follow an .if or .else");
            return 1;
        }
        a->condition_count--;
        return 1;
    }
    if (as::text_equals(w, ".else")) {
        if (!a->condition_count ||
            a->conditions[a->condition_count - 1].kind == 3) {
            *rc = as::error_report(
                a,
                "Encountered a .else that doesn't follow an .if or an .elseif");
            return 1;
        }
        as::Condition *c = &a->conditions[a->condition_count - 1];
        int parent = a->condition_count > 1 &&
                     a->conditions[a->condition_count - 2].is_ignored;
        c->kind = 3;
        c->is_ignored = static_cast<uint8_t>(parent || c->is_met);
        return 1;
    }
    if (as::text_equals(w, ".elseif")) {
        if (!a->condition_count ||
            a->conditions[a->condition_count - 1].kind == 3) {
            *rc = as::error_report(
                a,
                "Encountered a .elseif that doesn't follow an .if or .elseif");
            return 1;
        }
        as::Condition *c = &a->conditions[a->condition_count - 1];
        int parent = a->condition_count > 1 &&
                     a->conditions[a->condition_count - 2].is_ignored;
        c->kind = 2;
        if (parent || c->is_met) {
            c->is_ignored = 1;
            return 1;
        }
        int64_t v = 0;
        if (as::expression_absolute_parse(a, &p, e, &v)) {
            *rc = -1;
            return 1;
        }
        c->is_met = v != 0;
        c->is_ignored = !c->is_met;
        return 1;
    }
    if (memcmp(w.text, ".if", 3))
        return 0;
    as::Text k = {.text = w.text + 3, .length = w.length - 3};
    if (as::condition_is_ignored(a)) { /* any .if* nests */
        if (k.length == 0 || as::text_equals(k, "ne") ||
            as::text_equals(k, "eq") || as::text_equals(k, "gt") ||
            as::text_equals(k, "ge") || as::text_equals(k, "lt") ||
            as::text_equals(k, "le") || as::text_equals(k, "def") ||
            as::text_equals(k, "ndef") || as::text_equals(k, "notdef") ||
            as::text_equals(k, "b") || as::text_equals(k, "nb") ||
            as::text_equals(k, "c") || as::text_equals(k, "nc") ||
            as::text_equals(k, "eqs") || as::text_equals(k, "nes")) {
            *rc = as::condition_push(a, 0);
            return 1;
        }
        return 0;
    }
    int met = 0;
    if (k.length == 0 || as::text_equals(k, "ne") || as::text_equals(k, "eq") ||
        as::text_equals(k, "gt") || as::text_equals(k, "ge") ||
        as::text_equals(k, "lt") || as::text_equals(k, "le")) {
        int64_t v = 0;
        if (as::expression_absolute_parse(a, &p, e, &v)) {
            *rc = -1;
            return 1;
        }
        if (k.length == 0 || as::text_equals(k, "ne"))
            met = v != 0;
        else if (as::text_equals(k, "eq"))
            met = v == 0;
        else if (as::text_equals(k, "gt"))
            met = v > 0;
        else if (as::text_equals(k, "ge"))
            met = v >= 0;
        else if (as::text_equals(k, "lt"))
            met = v < 0;
        else
            met = v <= 0;
    } else if (as::text_equals(k, "def") || as::text_equals(k, "ndef") ||
               as::text_equals(k, "notdef")) {
        as::Text n{};
        if (as::name_parse(a, &p, e, &n)) {
            *rc = -1;
            return 1;
        }
        uint32_t y = obj::elf_sym_lookup(a->object, n.text, n.length);
        int def = y && (obj::elf_symp(a->object, y)->flags & obj::EsymDefined);
        if (as::text_equals(k, "def")) {
            met = def;
        } else {
            met = static_cast<int>(!def);
        }
    } else if (as::text_equals(k, "b") || as::text_equals(k, "nb")) {
        as::Text t = as::text_trim(p, e);
        if (as::text_equals(k, "b")) {
            met = static_cast<int>(t.length == 0);
        } else {
            met = static_cast<int>(t.length != 0);
        }
    } else if (as::text_equals(k, "c") || as::text_equals(k, "nc")) {
        as::Text x = as::condition_string_parse(&p, e);
        p = as::whitespace_skip(p, e);
        if (p >= e || *p != ',') {
            *rc = as::error_report(
                a, "expected comma after first string for '.ifc' directive");
            return 1;
        }
        p++;
        as::Text y = as::condition_string_parse(&p, e);
        int eq = x.length == y.length && !memcmp(x.text, y.text, x.length);
        if (as::text_equals(k, "c")) {
            met = eq;
        } else {
            met = static_cast<int>(!eq);
        }
    } else if (as::text_equals(k, "eqs") || as::text_equals(k, "nes")) {
        as::Text x = as::condition_string_parse(&p, e);
        p = as::whitespace_skip(p, e);
        if (p < e && *p == ',')
            p++;
        as::Text y = as::condition_string_parse(&p, e);
        int eq = x.length == y.length && !memcmp(x.text, y.text, x.length);
        if (as::text_equals(k, "eqs")) {
            met = eq;
        } else {
            met = static_cast<int>(!eq);
        }
    } else
        return 0;
    *rc = as::condition_push(a, met);
    return 1;
}

} // namespace as

} // extern "C++"
