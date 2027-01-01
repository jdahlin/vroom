/* expression.c: assembler expressions, GNU as's operators and precedence, evaluated to an as_value:
 * a constant, or symbol + constant, or a difference of two symbols; anything the layout must settle is
 * deferred as a temporary symbol that the object resolves (elf_expr_sym).
 *
 * Callers choose between as_expression_absolute_parse (the result must be a constant, else an error)
 * and as_expression_value_parse (a relocatable value is fine).  Folding (as_value_fold) only merges
 * what is known now: absolute symbols, equal symbols and two symbols defined in the same frag; a
 * difference across frags stays a value for the fixup or variable-item code.  Parsing never allocates
 * outside the context and reports through as_error_report. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module as;

import :internal;

extern "C++" {

namespace as
{

/* ---------------------------------------------------------------- expressions */

int value_is_absolute(as::Context *a, as::Value *v)
{
    (void)a;
    return !v->add && !v->sub;
}

/* fold add - sub when both are in the same frag (or absolute) */
void value_fold(as::Context *a, as::Value *v)
{
    obj::ElfObj *o = a->object;
    if (v->add) {
        obj::ElfSym *y = obj::elf_symp(o, v->add);
        if (y->flags & obj::EsymAbs) {
            v->c = static_cast<int64_t>(static_cast<uint64_t>(v->c) + y->value);
            v->add = 0;
        }
    }
    if (v->sub) {
        obj::ElfSym *y = obj::elf_symp(o, v->sub);
        if (y->flags & obj::EsymAbs) {
            v->c = static_cast<int64_t>(static_cast<uint64_t>(v->c) - y->value);
            v->sub = 0;
        }
    }
    if (v->add && v->sub) {
        obj::ElfSym *x = obj::elf_symp(o, v->add),
                    *y = obj::elf_symp(o, v->sub);
        if (v->add == v->sub) {
            v->add = v->sub = 0;
            return;
        }
        if ((x->flags & obj::EsymDefined) && (y->flags & obj::EsymDefined) &&
            x->frag == y->frag) {
            v->c +=
                static_cast<int64_t>(x->value) - static_cast<int64_t>(y->value);
            v->add = v->sub = 0;
        }
    }
}

/* v is a temporary defined by a deferred expression (elf_expr_sym) */
static int value_is_deferred_symbol(as::Context *a, const as::Value *v)
{
    int op = 0;
    obj::ElfVal x{}, y{};
    return v->add && !v->sub && !v->c &&
           obj::elf_expr_get(a->object, v->add, &op, &x, &y);
}

/* a value the layout settles: a constant, a label difference, a deferred expression */
int value_is_deferrable(as::Context *a, const as::Value *v)
{
    return as::value_is_absolute(a, const_cast<as::Value *>(v)) ||
           (v->add && v->sub) || as::value_is_deferred_symbol(a, v);
}

/* x op y as a temporary the layout defines (x and y deferrable) */
static void value_defer_operation(as::Context *a, int op, as::Value *x,
                                  const as::Value *y)
{
    uint32_t t = as::symbol_temporary(a);
    obj::elf_expr_sym(a->object, t, op, *x, *y);
    *x = VCC_LITERAL(as::Value, t, 0, 0);
}

struct ExpressionReader {
    as::Context *context;
    const char *cursor, *end;
};

static int expression_parse(as::ExpressionReader *l, as::Value *v);

static int number_parse(as::ExpressionReader *l, as::Value *v)
{
    const char *p = l->cursor, *e = l->end;
    uint64_t x = 0;
    if (p + 1 < e && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        const char *s = p;
        while (p < e && as::char_is_hex_digit(static_cast<unsigned char>(*p))) {
            x = x * 16 + static_cast<uint64_t>(common::hex_digit_value(*p));
            p++;
        }
        if (p == s)
            return as::error_report(l->context, "invalid hexadecimal number");
    } else if (p + 2 < e && p[0] == '0' && (p[1] == 'b' || p[1] == 'B') &&
               (p[2] == '0' || p[2] == '1')) {
        p += 2;
        while (p < e && (*p == '0' || *p == '1'))
            x = x * 2 + static_cast<uint64_t>(*p++ - '0');
    } else {
        const char *s = p;
        while (p < e && as::char_is_digit(static_cast<unsigned char>(*p)))
            p++;
        /* local label reference */
        if (p < e && (*p == 'b' || *p == 'f') &&
            (p + 1 >= e ||
             !as::char_is_identifier(static_cast<unsigned char>(p[1])))) {
            uint32_t num = 0;
            for (const char *q = s; q < p; q++)
                num = num * 10 + static_cast<uint32_t>(*q - '0');
            as::NumericLabel *nl = &l->context->numeric_labels[num];
            uint32_t y = 0;
            if (*p == 'b') {
                if (!nl->current)
                    return as::error_report(l->context,
                                            "directional label undefined");
                y = nl->current;
            } else {
                if (!nl->forward)
                    nl->forward = as::symbol_temporary(l->context);
                y = nl->forward;
            }
            l->cursor = p + 1;
            *v = VCC_LITERAL(as::Value, y, 0, 0);
            as::value_fold(l->context, v);
            return 0;
        }
        if (s[0] == '0' && p - s > 1) { /* octal */
            for (const char *q = s + 1; q < p; q++)
                x = x * 8 + static_cast<uint64_t>(*q - '0');
        } else {
            for (const char *q = s; q < p; q++)
                x = x * 10 + static_cast<uint64_t>(*q - '0');
        }
    }
    /* U, L, UL, ULL ... after a number: accepted and ignored, as MC (C headers' constants in .S) */
    {
        const char *q = p;
        while (q < e && (*q == 'u' || *q == 'U' || *q == 'l' || *q == 'L'))
            q++;
        if (q > p &&
            (q >= e || !as::char_is_identifier(static_cast<unsigned char>(*q))))
            p = q;
    }
    l->cursor = p;
    *v = VCC_LITERAL(as::Value, 0, 0, (int64_t)x);
    return 0;
}

/* the register named [s, end) as a value, the same for the same register: a hash
   of its name in lower case */
static as::Value register_value(const char *s, const char *end)
{
    uint64_t h = common::fnv1a_seed;
    for (; s < end; s++)
        h = common::hash_fnv1a_byte(h, static_cast<uint8_t>(as::char_to_lower(
                                           static_cast<unsigned char>(*s))));
    return VCC_LITERAL(as::Value, 0, 0, (int64_t)(h >> 2) | ((int64_t)1 << 61));
}

static int expression_primary_parse(as::ExpressionReader *l, as::Value *v)
{
    as::Context *a = l->context;
    l->cursor = as::whitespace_skip(l->cursor, l->end);
    if (l->cursor >= l->end)
        return as::error_report(a, "unexpected end of expression");
    char c = *l->cursor;
    if (c == '(') {
        l->cursor++;
        if (as::expression_parse(l, v))
            return -1;
        l->cursor = as::whitespace_skip(l->cursor, l->end);
        if (l->cursor >= l->end || *l->cursor != ')')
            return as::error_report(a, "expected ')' in expression");
        l->cursor++;
        return 0;
    }
    if (c == '-' || c == '~' || c == '!' || c == '+') {
        l->cursor++;
        if (as::expression_primary_parse(l, v))
            return -1;
        if (c == '+')
            return 0;
        if (c == '-') {
            if (v->add && v->sub) {
                uint32_t t = v->add;
                v->add = v->sub;
                v->sub = t;
                v->c = static_cast<int64_t>(0 - static_cast<uint64_t>(v->c));
                return 0;
            }
            if (as::value_is_deferred_symbol(a, v)) {
                as::Value z = {.add = 0, .sub = 0, .c = 0}, y = *v;
                *v = z;
                as::value_defer_operation(a, '-', v, &y);
                return 0;
            }
            if (!as::value_is_absolute(a, v))
                return as::error_report(a, "unsupported negation of a symbol");
            v->c = static_cast<int64_t>(0 - static_cast<uint64_t>(v->c));
            return 0;
        }
        if (as::value_is_deferred_symbol(a, v) ||
            (v->add && v->sub)) { /* ~x = x ^ -1, !x = x == 0 */
            as::Value k = {.add = 0, .sub = 0, .c = c == '~' ? -1 : 0};
            int selected = 0;
            if (c == '~') {
                selected = '^';
            } else {
                selected = 'E';
            }
            as::value_defer_operation(a, selected, v, &k);
            if (c == '!') {
                as::Value one = {.add = 0, .sub = 0, .c = 0};
                as::Value m = *v;
                *v = one;
                as::value_defer_operation(a, '-', v, &m);
            } /* (GNU !: 1, not -1) */
            return 0;
        }
        if (!as::value_is_absolute(a, v))
            return as::error_report(a, "expected absolute expression");
        if (c == '~') {
            v->c = ~v->c;
        } else {
            v->c = static_cast<int64_t>(!v->c);
        }
        return 0;
    }
    if (c == '%' && a->object->machine == obj::EmX8664) {
        /* a register as a value (.if \\reg == %rsp): its name's hash, the same for the same register */
        const char *p = l->cursor + 1, *s = p;
        while (p < l->end &&
               (as::char_is_identifier(static_cast<unsigned char>(*p)) ||
                as::char_is_digit(static_cast<unsigned char>(*p))))
            p++;
        if (p == s)
            return as::error_report(a, "unknown token in expression");
        l->cursor = p;
        *v = as::register_value(s, p);
        return 0;
    }
    if (as::char_is_digit(static_cast<unsigned char>(c)))
        return as::number_parse(l, v);
    if (c == '\'') {
        const char *p = l->cursor + 1;
        if (p >= l->end)
            return as::error_report(a, "bad character literal");
        int64_t x = 0;
        if (*p == '\\' && p + 1 < l->end) {
            p++;
            switch (*p) {
            case 'n':
                x = '\n';
                break;
            case 't':
                x = '\t';
                break;
            case '0':
                x = 0;
                break;
            default:
                x = static_cast<unsigned char>(*p);
            }
        } else
            x = static_cast<unsigned char>(*p);
        p++;
        if (p < l->end && *p == '\'')
            p++;
        l->cursor = p;
        *v = VCC_LITERAL(as::Value, 0, 0, x);
        return 0;
    }
    if (c == '.' &&
        (l->cursor + 1 >= l->end ||
         !as::char_is_identifier(static_cast<unsigned char>(l->cursor[1])))) {
        l->cursor++;
        *v = VCC_LITERAL(as::Value, as::label_temporary_define(a), 0, 0);
        return 0;
    }
    if (as::char_is_identifier_start(static_cast<unsigned char>(c)) ||
        c == '"' ||
        ((c == '@') && as::names_have_at(a) &&
         !as::at_is_specifier(l->cursor + 1, l->end))) {
        const char *s = nullptr, *p = nullptr;
        if (c == '"') {
            s = l->cursor + 1;
            p = s;
            while (p < l->end && *p != '"')
                p++;
            if (p >= l->end)
                return as::error_report(a, "unterminated quoted symbol");
            l->cursor = p + 1;
        } else {
            s = l->cursor;
            p = s;
            while (p < l->end &&
                   (as::char_is_identifier(static_cast<unsigned char>(*p)) ||
                    ((*p == '@') && as::names_have_at(a) &&
                     (p == s || !as::at_is_specifier(p + 1, l->end)))))
                p++;
            l->cursor = p;
        }
        uint32_t y = as::symbol_intern(a, s, static_cast<size_t>(p - s));
        *v = VCC_LITERAL(as::Value, y, 0, 0);
        if (!a->register_aliases.empty()) {
            const char *rn = as::register_alias_find(a, y);
            if (rn) { /* an alias of a register: as the register */
                *v = as::register_value(rn, rn + strlen(rn));
                return 0;
            }
        }
        if (!a->variables.empty()) {
            as::Variable *vr = as::variable_slot_find(a, y, 0);
            /* (COFF: a variable naming a symbol stays itself; at the end it is that symbol's alias, MC) */
            if (vr && vr->value.add != static_cast<uint32_t>(-1) &&
                !(a->is_coff && vr->value.add && !vr->value.sub))
                *v = vr->value;
        }
        as::value_fold(a, v);
        return 0;
    }
    return as::error_report(a, "unknown token in expression");
}

/* GNU precedences as MC uses them */
static int operator_parse(as::ExpressionReader *l, int *op)
{
    const char *p = as::whitespace_skip(l->cursor, l->end), *e = l->end;
    if (p >= e)
        return 0;
    char c = p[0], d = p + 1 < e ? p[1] : 0;
    int prec = 0, len = 1;
    switch (c) {
    case '&':
        if (d == '&') {
            *op = 'A';
            prec = 2;
            len = 2;
        } else {
            *op = '&';
            prec = 5;
        }
        break;
    case '|':
        if (d == '|') {
            *op = 'O';
            prec = 1;
            len = 2;
        } else {
            *op = '|';
            prec = 5;
        }
        break;
    case '=':
        if (d == '=') {
            *op = 'E';
            prec = 3;
            len = 2;
        } else
            return 0;
        break;
    case '!':
        if (d == '=') {
            *op = 'N';
            prec = 3;
            len = 2;
        } else {
            *op = '!';
            prec = 5;
        }
        break;
    case '<':
        if (d == '<') {
            *op = 'L';
            prec = 6;
            len = 2;
        } else if (d == '=') {
            *op = 'l';
            prec = 3;
            len = 2;
        } else if (d == '>') {
            *op = 'N';
            prec = 3;
            len = 2;
        } else {
            *op = '<';
            prec = 3;
        }
        break;
    case '>':
        if (d == '>') {
            *op = 'R';
            prec = 6;
            len = 2;
        } else if (d == '=') {
            *op = 'g';
            prec = 3;
            len = 2;
        } else {
            *op = '>';
            prec = 3;
        }
        break;
    case '+':
        *op = '+';
        prec = 4;
        break;
    case '-':
        *op = '-';
        prec = 4;
        break;
    case '^':
        *op = '^';
        prec = 5;
        break;
    case '*':
        *op = '*';
        prec = 6;
        break;
    case '/':
        *op = '/';
        prec = 6;
        break;
    case '%':
        *op = '%';
        prec = 6;
        break;
    default:
        return 0;
    }
    l->cursor = p + len;
    return prec;
}

static int operator_apply(as::Context *a, int op, as::Value *x, as::Value *y)
{
    if (op == '+' || op == '-') {
        as::Value r = *y;
        if ((as::value_is_deferred_symbol(a, x) ||
             as::value_is_deferred_symbol(a, y)) &&
            as::value_is_deferrable(a, x) && as::value_is_deferrable(a, y)) {
            as::value_defer_operation(a, op, x, y);
            return 0;
        }
        if (op == '-') {
            r.add = y->sub;
            r.sub = y->add;
            r.c = static_cast<int64_t>(0 - static_cast<uint64_t>(y->c));
        }
        if ((x->add && r.add) || (x->sub && r.sub)) {
            /* try to cancel: x.add - r.sub etc. handled by fold below */
            as::Value t = {.add = x->add, .sub = r.sub, .c = 0},
                      u = {.add = r.add, .sub = x->sub, .c = 0};
            as::value_fold(a, &t);
            as::value_fold(a, &u);
            if (t.add && t.sub && u.add && u.sub) {
                if (as::value_is_deferrable(a, x) &&
                    as::value_is_deferrable(a, y)) {
                    as::value_defer_operation(a, op, x, y);
                    return 0;
                } /* (a-b) - (c-d) across frags */
                return as::error_report(
                    a, "expression too complex for a relocation");
            }
            as::Value res = {
                .add = 0,
                .sub = 0,
                .c = static_cast<int64_t>(
                    static_cast<uint64_t>(x->c) + static_cast<uint64_t>(r.c) +
                    static_cast<uint64_t>(t.c) + static_cast<uint64_t>(u.c))};
            if (t.add)
                res.add = t.add;
            if (t.sub)
                res.sub = t.sub;
            if (u.add) {
                if (res.add)
                    return as::error_report(a, "expression too complex");
                res.add = u.add;
            }
            if (u.sub) {
                if (res.sub)
                    return as::error_report(a, "expression too complex");
                res.sub = u.sub;
            }
            *x = res;
            as::value_fold(a, x);
            return 0;
        }
        if (!(x->add)) {
            x->add = r.add;
        }
        if (!(x->sub)) {
            x->sub = r.sub;
        }
        x->c = static_cast<int64_t>(static_cast<uint64_t>(x->c) +
                                    static_cast<uint64_t>(r.c));
        as::value_fold(a, x);
        return 0;
    }
    if (!as::value_is_absolute(a, x) || !as::value_is_absolute(a, y)) {
        /* (label difference) op constant, e.g. (end - start) >> 5 with end not yet placed:
		   a temporary symbol that gets its value once the layout is known */
        int diff_x = as::value_is_deferrable(a, x),
            diff_y = as::value_is_deferrable(a, y);
        if (!diff_x || !diff_y || !strchr("*/%LR&|^!AOEN<>lg", op))
            return as::error_report(a, "expected absolute expression");
        uint32_t t = as::symbol_temporary(a);
        obj::elf_expr_sym(a->object, t, op, *x, *y);
        *x = VCC_LITERAL(as::Value, t, 0, 0);
        return 0;
    }
    int64_t p = x->c, q = y->c, r = 0;
    switch (op) {
    case '*':
        r = static_cast<int64_t>(static_cast<uint64_t>(p) *
                                 static_cast<uint64_t>(q));
        break;
    case '/':
    case '%':
        if (!obj::elf_expr_op(op, p, q, &r))
            return as::error_report(a, "division by zero");
        break;
    case 'L':
        r = static_cast<int64_t>(static_cast<uint64_t>(p) << (q & 63));
        break;
    case 'R':
        r = static_cast<int64_t>(static_cast<uint64_t>(p) >> (q & 63));
        break;
    case '&':
        r = p & q;
        break;
    case '|':
        r = p | q;
        break;
    case '^':
        r = p ^ q;
        break;
    case '!':
        r = p | ~q;
        break;
    case 'A':
        r = p && q;
        break;
    case 'O':
        r = p || q;
        break;
    case 'E': {
        if (p == q) {
            r = -1;
        } else {
            r = 0;
        }
    } break;
    case 'N': {
        if (p != q) {
            r = -1;
        } else {
            r = 0;
        }
    } break;
    case '<': {
        if (p < q) {
            r = -1;
        } else {
            r = 0;
        }
    } break;
    case '>': {
        if (p > q) {
            r = -1;
        } else {
            r = 0;
        }
    } break;
    case 'l': {
        if (p <= q) {
            r = -1;
        } else {
            r = 0;
        }
    } break;
    case 'g': {
        if (p >= q) {
            r = -1;
        } else {
            r = 0;
        }
    } break;
    default:
        return as::error_report(a, "bad operator");
    }
    x->c = r;
    return 0;
}

/* an operator's precedence in an operand of Intel syntax, where a sum comes
   before shifts and those before &, ^ and |, each on its own (clang's
   X86AsmParser).  Directives keep the others */
static int intel_precedence(int op)
{
    switch (op) {
    case '*':
    case '/':
    case '%':
        return 7;
    case '+':
    case '-':
        return 6;
    case 'L':
    case 'R':
        return 5;
    case '&':
        return 3;
    case '^':
    case '!':
        return 2;
    case '|':
    case 'O':
    case 'A':
        return 1;
    default:
        return 4;
    }
}

static int expression_precedence_parse(as::ExpressionReader *l, as::Value *v,
                                       int minp)
{
    if (as::expression_primary_parse(l, v))
        return -1;
    for (;;) {
        const char *save = l->cursor;
        int op = 0, p = as::operator_parse(l, &op);
        if (p && l->context->x64_intel_operand)
            p = as::intel_precedence(op);
        if (!p || p < minp) {
            l->cursor = save;
            return 0;
        }
        as::Value r;
        if (as::expression_precedence_parse(l, &r, p + 1))
            return -1;
        if (as::operator_apply(l->context, op, v, &r))
            return -1;
    }
}

static int expression_parse(as::ExpressionReader *l, as::Value *v)
{
    return as::expression_precedence_parse(l, v, 1);
}

int expression_absolute_parse(as::Context *a, const char **pp, const char *e,
                              int64_t *out)
{
    as::ExpressionReader l = {.context = a, .cursor = *pp, .end = e};
    as::Value v;
    if (as::expression_parse(&l, &v))
        return -1;
    *pp = l.cursor;
    if (!as::value_is_absolute(a, &v))
        return as::error_report(a, "expected absolute expression");
    *out = v.c;
    return 0;
}

int expression_value_parse(as::Context *a, const char **pp, const char *e,
                           as::Value *v)
{
    as::ExpressionReader l = {.context = a, .cursor = *pp, .end = e};
    if (as::expression_parse(&l, v))
        return -1;
    *pp = l.cursor;
    return 0;
}

} // namespace as

} // extern "C++"
