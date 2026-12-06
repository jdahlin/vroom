/* vcc front end: -Wformat, printf format strings against their arguments (clang's CheckFormatHandler) */
#include <array>
#include "common/literal.h"
#include "cc-internal.h"
#include <ctype.h>

namespace cc
{

struct FormatTableEntry {
    char spec[6];    /* length modifier and conversion, e.g. "lld", "I64d" */
    uint8_t badlen;  /* the length modifier is invalid with the conversion */
    const char *exp; /* the expected type as clang prints it */
    uint8_t fix
        [32]; /* per argument class: 0 matches, 1 mismatch, 255 bool with %c, k: fix-it cc_format_table_fix[k - 1] */
};

#include "fmttab.inc"

/* argument classes, the columns of the table (TYPES in gen-fmttab.py) */
enum {
    CC_FORMAT_TYPE_CHAR,
    CC_FORMAT_TYPE_SCHAR,
    CC_FORMAT_TYPE_UCHAR,
    CC_FORMAT_TYPE_SHORT,
    CC_FORMAT_TYPE_USHORT,
    CC_FORMAT_TYPE_INT,
    CC_FORMAT_TYPE_UINT,
    CC_FORMAT_TYPE_LONG,
    CC_FORMAT_TYPE_ULONG,
    CC_FORMAT_TYPE_LLONG,
    CC_FORMAT_TYPE_ULLONG,
    CC_FORMAT_TYPE_FLOAT,
    CC_FORMAT_TYPE_DOUBLE,
    CC_FORMAT_TYPE_LDOUBLE,
    CC_FORMAT_TYPE_POINTER_CHAR,
    CC_FORMAT_TYPE_POINTER_CONST_CHAR,
    CC_FORMAT_TYPE_POINTER_SIGNED_CHAR,
    CC_FORMAT_TYPE_POINTER_UNSIGNED_CHAR,
    CC_FORMAT_TYPE_POINTER_VOID,
    CC_FORMAT_TYPE_POINTER_CONST_VOID,
    CC_FORMAT_TYPE_POINTER_INT,
    CC_FORMAT_TYPE_POINTER_LONG,
    CC_FORMAT_TYPE_BOOL,
    CC_FORMAT_TYPE_I128,
    CC_FORMAT_TYPE_POINTER_SHORT,
    CC_FORMAT_TYPE_POINTER_UNSIGNED_INT,
    CC_FORMAT_TYPE_POINTER_OBJECT,
    CC_FORMAT_TYPE_ENUM_UNSIGNED,
    CC_FORMAT_TYPE_ENUM_INT,
    CC_FORMAT_TYPE_U128,
    CC_FORMAT_TYPE_POINTER_LONG_LONG,
    CC_FORMAT_TYPE_POINTER_POINTER
};
_Static_assert(CC_FORMAT_TABLE_TYPE_COUNT == 32, "fmttab.inc columns");

/* t's class, -1 if the table has none for it */
static int format_check_class(cc::Context *c, cc::ast_qualified_type t)
{
    int k = AST_TYPE_KIND(c, t);

    switch (k) {
    case cc::AST_TYPE_BOOL:
        return cc::CC_FORMAT_TYPE_BOOL;
    case cc::AST_TYPE_CHAR:
        return cc::CC_FORMAT_TYPE_CHAR;
    case cc::AST_TYPE_SIGNED_CHAR:
        return cc::CC_FORMAT_TYPE_SCHAR;
    case cc::AST_TYPE_UNSIGNED_CHAR:
        return cc::CC_FORMAT_TYPE_UCHAR;
    case cc::AST_TYPE_SHORT:
        return cc::CC_FORMAT_TYPE_SHORT;
    case cc::AST_TYPE_UNSIGNED_SHORT:
        return cc::CC_FORMAT_TYPE_USHORT;
    case cc::AST_TYPE_INT:
        return cc::CC_FORMAT_TYPE_INT;
    case cc::AST_TYPE_UNSIGNED_INT:
        return cc::CC_FORMAT_TYPE_UINT;
    case cc::AST_TYPE_LONG:
        return cc::CC_FORMAT_TYPE_LONG;
    case cc::AST_TYPE_UNSIGNED_LONG:
        return cc::CC_FORMAT_TYPE_ULONG;
    case cc::AST_TYPE_LONG_LONG:
        return cc::CC_FORMAT_TYPE_LLONG;
    case cc::AST_TYPE_UNSIGNED_LONG_LONG:
        return cc::CC_FORMAT_TYPE_ULLONG;
    case cc::AST_TYPE_INT128:
        return cc::CC_FORMAT_TYPE_I128;
    case cc::AST_TYPE_UINT128:
        return cc::CC_FORMAT_TYPE_U128;
    case cc::AST_TYPE_FLOAT:
        return cc::CC_FORMAT_TYPE_FLOAT;
    case cc::AST_TYPE_DOUBLE:
        return cc::CC_FORMAT_TYPE_DOUBLE;
    case cc::AST_TYPE_LONG_DOUBLE:
        return cc::CC_FORMAT_TYPE_LDOUBLE;
    case cc::AST_TYPE_ENUM: {
        int b = AST_TYPE_KIND(c, AST_TYPE(c, t)->base);

        if (b == cc::AST_TYPE_UNSIGNED_INT) {
            return cc::CC_FORMAT_TYPE_ENUM_UNSIGNED;
        } else if (b == cc::AST_TYPE_INT) {
            return cc::CC_FORMAT_TYPE_ENUM_INT;
        } else {
            return -1;
        }
    }
    case cc::AST_TYPE_POINTER: {
        cc::ast_qualified_type p = AST_TYPE(c, t)->base;
        int pk = AST_TYPE_KIND(c, p), q = AST_QUALIFIED_TYPE_QUALIFIERS(p);

        if (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_BLOCK)
            return -1;
        if (pk == cc::AST_TYPE_POINTER)
            return cc::CC_FORMAT_TYPE_POINTER_POINTER;
        if (pk == cc::AST_TYPE_STRUCT || pk == cc::AST_TYPE_UNION ||
            pk == cc::AST_TYPE_FUNCTION || pk == cc::AST_TYPE_FLOAT ||
            pk == cc::AST_TYPE_DOUBLE)
            return cc::CC_FORMAT_TYPE_POINTER_OBJECT;
        if (q == cc::AST_QUALIFIER_CONST) {
            if (pk == cc::AST_TYPE_CHAR) {
                return cc::CC_FORMAT_TYPE_POINTER_CONST_CHAR;
            } else if (pk == cc::AST_TYPE_VOID) {
                return cc::CC_FORMAT_TYPE_POINTER_CONST_VOID;
            } else {
                return -1;
            }
        }
        if (q)
            return -1;
        switch (pk) {
        case cc::AST_TYPE_CHAR:
            return cc::CC_FORMAT_TYPE_POINTER_CHAR;
        case cc::AST_TYPE_SIGNED_CHAR:
            return cc::CC_FORMAT_TYPE_POINTER_SIGNED_CHAR;
        case cc::AST_TYPE_UNSIGNED_CHAR:
            return cc::CC_FORMAT_TYPE_POINTER_UNSIGNED_CHAR;
        case cc::AST_TYPE_VOID:
            return cc::CC_FORMAT_TYPE_POINTER_VOID;
        case cc::AST_TYPE_INT:
            return cc::CC_FORMAT_TYPE_POINTER_INT;
        case cc::AST_TYPE_LONG:
            return cc::CC_FORMAT_TYPE_POINTER_LONG;
        case cc::AST_TYPE_LONG_LONG:
            return cc::CC_FORMAT_TYPE_POINTER_LONG_LONG;
        case cc::AST_TYPE_SHORT:
            return cc::CC_FORMAT_TYPE_POINTER_SHORT;
        case cc::AST_TYPE_UNSIGNED_INT:
            return cc::CC_FORMAT_TYPE_POINTER_UNSIGNED_INT;
        }
        return -1;
    }
    }
    return -1;
}

struct FormatCheckState {
    cc::Context *c;
    uint32_t node;     /* the AST_NODE_STRING */
    pp::diag_span all; /* the format string expression */
    const char *s;
    uint32_t n;
    pp::diag_span
        via; /* the format argument when the string is a const variable's initializer */
    bool isvia;
};

/* the source location of byte i of the format string, 0 if it cannot be mapped */
static uint32_t format_check_location_end(cc::FormatCheckState *x, uint32_t i,
                                          uint32_t *endp);
static uint32_t format_check_location(cc::FormatCheckState *x, uint32_t i)
{
    return cc::format_check_location_end(x, i, nullptr);
}

static uint32_t format_check_location_end(cc::FormatCheckState *x, uint32_t i,
                                          uint32_t *endp)
{
    uint32_t b = x->all.b, e = x->all.e;
    size_t len;
    const char *src = pp::source_text(x->c->p, b, e, &len), *p, *end;
    uint32_t k = 0;

    if (!src)
        return 0;
    p = src, end = src + len;
    while (p < end) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
            p++;
        if (p >= end)
            break;
        if (p + 2 < end && p[0] == 'u' && p[1] == '8')
            p += 2;
        if (*p != '"')
            return 0;
        for (p++; p < end && *p != '"';) {
            const char *q = p;

            if (*p == '\n')
                return 0;
            if (*p == '\\') {
                p++;
                if (p >= end)
                    return 0;
                if (*p == 'x') {
                    for (p++;
                         p < end && isxdigit(static_cast<unsigned char>(*p));
                         p++)
                        ;
                } else if (*p >= '0' && *p <= '7') {
                    for (int d = 0; d < 3 && p < end && *p >= '0' && *p <= '7';
                         d++, p++)
                        ;
                } else if (*p == 'u' || *p == 'U') {
                    return 0; /* (several bytes for one escape) */
                } else {
                    p++;
                }
            } else {
                if (static_cast<unsigned char>(*p) >= 0x80)
                    return 0;
                p++;
            }
            if (k == i) {
                if (endp)
                    *endp = b + static_cast<uint32_t>(p - src);
                return b + static_cast<uint32_t>(q - src);
            }
            k++;
        }
        if (p >= end) {
            if (k == i) {
                return 0;
            } else {
                return 0;
            }
        }
        p++;
    }
    return 0;
}

/* one conversion specification */
struct FormatSpecification {
    uint32_t start, end; /* bytes [start, end) of the string */
    int32_t pos;         /* n$: n - 1, -1 none */
    uint32_t fminus, fplus, fspace, fhash, fzero, fquote; /* flag byte + 1 */
    uint32_t wb, we; /* width bytes [wb, we), wb == we: none */
    int wstar;       /* width '*' at byte wstar, -1 */
    uint32_t pb, pe; /* precision: '.' at pb .. pe, pb == pe: none */
    int pstar;
    int32_t wpos, ppos; /* *n$: n - 1, -1 none */
    uint32_t lb, le;    /* length modifier */
    uint32_t conv;      /* the conversion byte */
};

static bool format_check_report(cc::FormatCheckState *x, const char *flag,
                                uint32_t loc, const pp::diag_span *r, int nr,
                                const pp::diag_fixit *fx, int nfx,
                                const char *fmt, ...)
    __attribute__((format(printf, 8, 9)));
static bool format_check_report(cc::FormatCheckState *x, const char *flag,
                                uint32_t loc, const pp::diag_span *r, int nr,
                                const pp::diag_fixit *fx, int nfx,
                                const char *fmt, ...)
{
    std::array<char, 512> buf;
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf.data(), sizeof(buf), fmt, ap);
    va_end(ap);
    bool on;

    pp::diag_next_id =
        pp::diag_format_id_find(fmt); /* (the message is formatted here) */
    if (x->isvia) {
        /* clang: the warning at the argument (or the format argument), the specifier in a note */
        pp::diag_span vr[2] = {x->via, nr >= 2 ? r[1] : x->via};

        int selected;
        if (nr >= 2) {
            selected = 2;
        } else {
            selected = 1;
        }
        uint32_t selected_2;
        if (nr >= 2) {
            selected_2 = loc;
        } else {
            selected_2 = x->via.b;
        }
        on = cc::report_warning(x->c, flag, true, nullptr, selected_2, vr,
                                selected, nullptr, 0, "%s", buf.data());
        pp::diag_next_id = nullptr;
        if (on)
            cc::report(x->c, "note",
                       nr && nr < 2 ? loc
                       : nr         ? r[0].b
                                    : loc,
                       r, nr ? 1 : 0, fx, nfx, "format string is defined here");
        return on;
    }
    on = cc::report_warning(x->c, flag, true, nullptr, loc, r, nr, fx, nfx,
                            "%s", buf.data());
    pp::diag_next_id = nullptr;
    return on;
}

/* the range of bytes [b, e) */
static bool format_check_span(cc::FormatCheckState *x, uint32_t b, uint32_t e,
                              pp::diag_span *r)
{
    uint32_t end = 0, lb = cc::format_check_location(x, b),
             le = e ? cc::format_check_location_end(x, e - 1, &end) : 0;

    if (!lb || !le)
        return false;
    (void)end;
    r->b = lb;
    r->e = le + 1; /* (clang: the last byte's first character) */
    return true;
}

/*
 * The fix-it's text, clang's fixType then toString: the flags in C99 order
 * (never '\''), width, precision, the new length modifier and conversion.
 * Only the length modifier changed (the conversion is the same or its
 * signed/unsigned twin): every flag stays; else c drops the precision, '#',
 * '0' and '+', s drops '#' and '0', d drops '#', u drops '#' and '+'.
 */
static void format_check_fix_text(cc::FormatCheckState *x,
                                  const cc::FormatSpecification *f,
                                  const char *lc, bool charp, char *out,
                                  size_t cap)
{
    char oc = x->s[f->conv], nc = lc[strlen(lc) - 1];
    bool same = oc == nc || (strchr("diu", oc) && strchr("du", nc));
    bool minus = f->fminus, plus = f->fplus, space = f->fspace, hash = f->fhash,
         zero = f->fzero, prec = true;
    size_t n = 0;
    char nlc[6];

    if (plus && (oc == 'd' || oc == 'i') && nc == 'u') {
        /* clang: d/i turns u for an unsigned argument only without '+' */
        snprintf(nlc, sizeof(nlc), "%s", lc);
        nlc[strlen(nlc) - 1] = oc;
        lc = nlc, nc = oc;
    }
    if (charp)
        hash = zero = false; /* (a char pointer: %s before anything else) */
    else if (!same) {
        if (nc == 'c')
            prec = hash = zero = plus = false;
        else if (nc == 's')
            hash = zero = false;
        else if (nc == 'd')
            hash = false;
        else if (nc == 'u')
            hash = plus = false;
    }
    n = static_cast<size_t>(snprintf(out, cap, "%%"));
    if (f->pos >= 0)
        n += static_cast<size_t>(snprintf(out + n, cap - n, "%d$", f->pos + 1));
    const char *selected;
    if (minus) {
        selected = "-";
    } else {
        selected = "";
    }
    const char *selected_2;
    if (plus) {
        selected_2 = "+";
    } else {
        selected_2 = "";
    }
    const char *selected_3;
    if (space) {
        selected_3 = " ";
    } else {
        selected_3 = "";
    }
    const char *selected_4;
    if (hash) {
        selected_4 = "#";
    } else {
        selected_4 = "";
    }
    const char *selected_5;
    if (zero) {
        selected_5 = "0";
    } else {
        selected_5 = "";
    }
    n += static_cast<size_t>(snprintf(out + n, cap - n, "%s%s%s%s%s", selected,
                                      selected_2, selected_3, selected_4,
                                      selected_5));
    if (f->wstar >= 0 && f->wpos >= 0)
        n += static_cast<size_t>(
            snprintf(out + n, cap - n, "*%d$", f->wpos + 1));
    else if (f->wstar >= 0)
        n += static_cast<size_t>(snprintf(out + n, cap - n, "*"));
    else if (f->we > f->wb)
        n += static_cast<size_t>(snprintf(
            out + n, cap - n, "%u",
            static_cast<unsigned>(strtoul(x->s + f->wb, nullptr, 10))));
    if (prec && f->pstar >= 0 && f->ppos >= 0)
        n += static_cast<size_t>(
            snprintf(out + n, cap - n, ".*%d$", f->ppos + 1));
    else if (prec && f->pstar >= 0)
        n += static_cast<size_t>(snprintf(out + n, cap - n, ".*"));
    else if (prec && f->pe > f->pb + 1)
        n += static_cast<size_t>(snprintf(
            out + n, cap - n, ".%u",
            static_cast<unsigned>(strtoul(x->s + f->pb + 1, nullptr, 10))));
    if (n < cap)
        snprintf(out + n, cap - n, "%s", lc);
}

static std::array<const char *const, 6> format_valid_flags = {
    /* '-' '+' ' ' '#' '0' '\'' */
    "diouxXbBcspfFeEgGaADOU", "difFeEgGaAD", "difFeEgGaAD", "oxXbBaAeEfFgGO",
    "diouxXbBaAeEfFgGDOU",    "diufFgGDU", /* (DOU: Darwin) */
};

/*
 * The checks of one AST_NODE_STRING format string, in clang's order: per specification
 * its flags, width and precision, length modifier, then (first != 0) the
 * argument; at the end the first data argument no specification used.
 */
/* the typedef an expression's type is spelled with, as clang keeps the sugar: candidates from
   declarations and explicit casts, through calls, indexing, arithmetic, ?:, comma and assignment */
static uint32_t typedef_sugar_expression_walk(cc::Context *c, uint32_t n,
                                              int depth)
{
    cc::node *x;

    if (!n || depth > 32)
        return 0;
    x = AST_NODE(n);
    switch (x->op) {
    case cc::AST_NODE_VARIABLE:
        return c->syms[x->a].tdef;
    case cc::AST_NODE_MEMBER: {
        if (x->flags & cc::AST_NODE_FLAG_BITFIELD) {
            return 0;
        } else {
            return cc::node_member_field(c, x)->tdef;
        }
    }
    case cc::AST_NODE_CAST:
        if (x->b) /* (an explicit cast's typedef) */
            return x->b;
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_DEREFERENCE:
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AST_NODE_CALL:
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AST_NODE_COMMA:
        return cc::typedef_sugar_expression_walk(c, x->b, depth + 1);
    case cc::AST_NODE_ASSIGN:
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
    case cc::AST_NODE_UNARY:
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AST_NODE_BINARY: {
        uint32_t l = cc::typedef_sugar_expression_walk(c, x->a, depth + 1);

        if (l && AST_QUALIFIED_TYPE_UNQUALIFIED(cc::canon(c, c->syms[l].ty)) ==
                     AST_QUALIFIED_TYPE_UNQUALIFIED(cc::canon(c, x->ty)))
            return l;
        return cc::typedef_sugar_expression_walk(c, x->b, depth + 1);
    }
    case cc::AST_NODE_CONDITIONAL: {
        uint32_t selected;
        if (x->b) {
            selected = x->b;
        } else {
            selected = x->a;
        }
        uint32_t l = cc::typedef_sugar_expression_walk(c, selected, depth + 1);

        if (l == cc::typedef_sugar_expression_walk(c, x->c, depth + 1)) {
            return l;
        } else {
            return 0;
        }
    }
    default:
        return 0;
    }
}

CC_PRIVATE uint32_t typedef_sugar_expression(cc::Context *c, uint32_t n)
{
    uint32_t td = cc::typedef_sugar_expression_walk(c, n, 0);

    if (td &&
        AST_QUALIFIED_TYPE_UNQUALIFIED(cc::canon(c, c->syms[td].ty)) ==
            AST_QUALIFIED_TYPE_UNQUALIFIED(cc::canon(c, AST_NODE(n)->ty))) {
        return td;
    } else {
        return 0;
    }
}

/* format(printf, i, j) of fs: its attribute, or what clang gives a library builtin of the printf
   family declared with the builtin's type (not with -ffreestanding / -fno-builtin) */
CC_PRIVATE uint32_t format_check_attribute(cc::Context *c, uint32_t fs)
{
    static const struct {
        const char *n;
        uint8_t fi, first;
    } lib[] = {
        {.n = "printf", .fi = 1, .first = 2},
        {.n = "sprintf", .fi = 2, .first = 3},
        {.n = "snprintf", .fi = 3, .first = 4},
        {.n = "asprintf", .fi = 2, .first = 3},
        {.n = "fprintf", .fi = 2, .first = 3},
        {.n = "vprintf", .fi = 1, .first = 0},
        {.n = "vsprintf", .fi = 2, .first = 0},
        {.n = "vsnprintf", .fi = 3, .first = 0},
        {.n = "vasprintf", .fi = 2, .first = 0},
        {.n = "vfprintf", .fi = 2, .first = 0},
    };
    const cc::sym *y = &c->syms[fs];
    const cc::ctype *f;
    uint32_t len;
    const char *nm;

    if (y->attrs && c->attr[y->attrs].fmt)
        return c->attr[y->attrs].fmt;
    if (c->o->no_builtin || y->kind != cc::AST_SYMBOL_FUNCTION ||
        y->sc == cc::AST_STORAGE_STATIC || !y->name)
        return 0;
    nm = cc::identifier_string(y->name),
    len = static_cast<uint32_t>(cc::identifier_length(y->name));
    if (cc::library_builtin_is_disabled(c->o, nm, len))
        return 0;
    if (len < 6 || len > 9 || !strchr("psafv", nm[0]))
        return 0;
    for (auto entry : lib) {
        cc::ast_qualified_type pt;

        if (strlen(entry.n) != len || memcmp(entry.n, nm, len))
            continue;
        f = AST_TYPE(c, cc::canon(c, y->ty));
        if ((f->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE) ||
            AST_TYPE_KIND(c, cc::canon(c, f->base)) != cc::AST_TYPE_INT ||
            f->n != entry.fi + (entry.first ? 0 : 1) ||
            !(f->flags & cc::AST_TYPE_FLAG_VARIADIC) != !entry.first)
            return 0;
        /* the format: const char * */
        pt = cc::canon(c, c->params[f->aux + entry.fi - 1]);
        if (AST_TYPE_KIND(c, pt) != cc::AST_TYPE_POINTER ||
            AST_TYPE_KIND(c, cc::canon(c, AST_TYPE(c, pt)->base)) !=
                cc::AST_TYPE_CHAR ||
            !(AST_QUALIFIED_TYPE_QUALIFIERS(AST_TYPE(c, pt)->base) &
              cc::AST_QUALIFIER_CONST))
            return 0;
        /* before it: pointers (char *, char **, FILE *), snprintf's size */
        for (uint32_t k = 0; k + 1 < entry.fi; k++) {
            cc::ast_qualified_type a = cc::canon(c, c->params[f->aux + k]);

            if (AST_TYPE_KIND(c, a) != cc::AST_TYPE_POINTER &&
                !(k == 1 && entry.fi == 3 && cc::type_is_integer(c, a)))
                return 0;
            /* fprintf/vfprintf: FILE *, a struct */
            if ((entry.n[0] == 'f' || !strcmp(entry.n, "vfprintf")) &&
                AST_TYPE_KIND(c, cc::canon(c, AST_TYPE(c, a)->base)) !=
                    cc::AST_TYPE_STRUCT)
                return 0;
        }
        return 1u << 16 | static_cast<uint32_t>(entry.fi) << 8 | entry.first;
    }
    return 0;
}

CC_PRIVATE void format_check(cc::Context *c, uint32_t fs, const uint32_t *args,
                             const cc::ast_qualified_type *aty,
                             const uint32_t *atd, uint32_t nargs)
{
    uint32_t fa = cc::format_check_attribute(c, fs), fi, first, ndata, n;
    const cc::FormatTableEntry *tab;
    cc::FormatCheckState x;
    uint32_t s;
    std::array<uint64_t, 4> covered = {0};
    int positional = -1, argi = 0;
    bool stopped = false;

    if (!fa || fa >> 16 != 1 || c->o->short_wchar)
        return;
    if (c->o->target == pp::PP_DARWIN)
        tab = cc_format_table_darwin;
    else if (c->o->target == pp::PP_LINUX_AARCH64)
        tab = cc_format_table_linux;
    else
        return;
    fi = (fa >> 8 & 255) - 1, first = fa & 255;
    if (fi >= nargs)
        return;
    if (first) {
        if (first - 1 > nargs)
            return;
        ndata = nargs - (first - 1);
    } else {
        ndata = 0;
    }
    if (ndata > 256)
        return;
    s = args[fi];
    for (;;) {
        uint32_t cal;

        while (AST_NODE(s)->op == cc::AST_NODE_CAST)
            s = AST_NODE(s)->a;
        /* a call of a format_arg function: its format argument (gettext) */
        if (AST_NODE(s)->op != cc::AST_NODE_CALL)
            break;
        cal = AST_NODE(s)->a;
        while (AST_NODE(cal)->op == cc::AST_NODE_CAST)
            cal = AST_NODE(cal)->a;
        if (AST_NODE(cal)->op != cc::AST_NODE_VARIABLE ||
            c->syms[AST_NODE(cal)->a].kind != cc::AST_SYMBOL_FUNCTION ||
            !c->syms[AST_NODE(cal)->a].attrs)
            break;
        {
            uint32_t k = c->attr[c->syms[AST_NODE(cal)->a].attrs].fmtarg;

            if (!k || k > AST_NODE(s)->c)
                break;
            s = c->lists[AST_NODE(s)->b + k - 1];
        }
    }
    if (first && first - 1 == nargs &&
        (AST_NODE(s)->op == cc::AST_NODE_VARIABLE ||
         AST_NODE(s)->op == cc::AST_NODE_MEMBER)) {
        /* -Wformat-security: a format that is no literal and no data arguments */
        cc::ast_qualified_type t = AST_NODE(s)->ty;
        bool cst;
        if (cc::type_is_array(c, t)) {
            cst = static_cast<bool>(
                (AST_QUALIFIED_TYPE_QUALIFIERS(AST_TYPE(c, t)->base) &
                 cc::AST_QUALIFIER_CONST));
        } else {
            cst = static_cast<bool>(
                (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_CONST));
        }
        uint32_t v =
            AST_NODE(s)->op == cc::AST_NODE_VARIABLE ? AST_NODE(s)->a : 0;

        if (v && (c->syms[v].flags & cc::AST_SYMBOL_FLAG_PARAMETER) && c->fn &&
            c->syms[c->fn].attrs && c->attr[c->syms[c->fn].attrs].fmt)
            return; /* the format parameter of a format function */
        if (!cst && (cc::type_is_pointer(c, t) || cc::type_is_array(c, t))) {
            pp::diag_span r = cc::node_range(c, args[fi]);
            pp::diag_fixit fx = {.b = r.b, .e = r.b, .s = "\"%s\", ", .app = 0};

            if (cc::report_warning(c, "format-security", true, nullptr, r.b, &r,
                                   1, nullptr, 0,
                                   "format string is not a string literal "
                                   "(potentially insecure)"))
                cc::report(c, "note", r.b, &r, 1, &fx, 1,
                           "treat the string as an argument to avoid this");
        }
        return;
    }
    x.isvia = false;
    if (AST_NODE(s)->op == cc::AST_NODE_VARIABLE &&
        c->syms[AST_NODE(s)->a].kind == cc::AST_SYMBOL_VARIABLE &&
        c->syms[AST_NODE(s)->a].body) {
        /* a const char array (or const pointer) initialized with a literal (clang's checkFormatStringExpr) */
        const cc::sym *v = &c->syms[AST_NODE(s)->a];
        cc::ast_qualified_type t = v->ty;
        bool cst;
        if (cc::type_is_array(c, t)) {
            cst = static_cast<bool>(
                (AST_QUALIFIED_TYPE_QUALIFIERS(AST_TYPE(c, t)->base) &
                 cc::AST_QUALIFIER_CONST));
        } else {
            cst = cc::type_is_pointer(c, t) &&
                  (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_CONST);
        }
        uint32_t b = v->body;

        while (AST_NODE(b)->op == cc::AST_NODE_CAST)
            b = AST_NODE(b)->a;
        if (cst && AST_NODE(b)->op == cc::AST_NODE_STRING) {
            x.via = cc::node_range(c, args[fi]), x.isvia = true;
            s = b;
        }
    }
    if (AST_NODE(s)->op != cc::AST_NODE_STRING ||
        (AST_NODE(s)->flags & cc::AST_NODE_FLAG_PARENTHESIZED) ||
        c->strs[AST_NODE(s)->a].esz != 1)
        return;
    x.c = c, x.node = s;
    x.all = cc::node_range(c, s);
    x.s = c->strs[AST_NODE(s)->a].s;
    x.n = c->strs[AST_NODE(s)->a].n - 1;
    n = x.n;
    for (uint32_t i = 0; i < n && !stopped;) {
        cc::FormatSpecification f;
        uint32_t p;
        char lc[6];
        const cc::FormatTableEntry *row = nullptr;
        pp::diag_span sr;
        bool havesr;
        uint32_t cv;

        if (x.s[i] != '%') {
            i++;
            continue;
        }
        memset(&f, 0, sizeof(f));
        f.start = i, f.pos = -1, f.wstar = f.pstar = -1, f.wpos = f.ppos = -1;
        p = i + 1;
        if (p >= n) {
            pp::diag_span r;

            if (cc::format_check_span(&x, i, n, &r))
                cc::format_check_report(&x, "format", r.b, &r, 1, nullptr, 0,
                                        "incomplete format specifier");
            return;
        }
        { /* n$ */
            uint32_t q = p, v = 0;

            while (q < n && x.s[q] >= '0' && x.s[q] <= '9' && v < 100000)
                v = v * 10 + static_cast<uint32_t>(x.s[q++] - '0');
            if (q > p && q < n && x.s[q] == '$') {
                if (v == 0)
                    return;
                f.pos = static_cast<int32_t>(v) - 1;
                p = q + 1;
            }
        }
        for (; p < n; p++) {
            char ch = x.s[p];

            if (ch == '-')
                f.fminus = p + 1;
            else if (ch == '+')
                f.fplus = p + 1;
            else if (ch == ' ')
                f.fspace = p + 1;
            else if (ch == '#')
                f.fhash = p + 1;
            else if (ch == '0')
                f.fzero = p + 1;
            else if (ch == '\'')
                f.fquote = p + 1;
            else
                break;
        }
        f.wb = f.we = p;
        if (p < n && x.s[p] == '*') {
            f.wstar = static_cast<int>(p++);
            if (p < n && x.s[p] >= '0' && x.s[p] <= '9') { /* *n$ */
                uint32_t v = 0;

                while (p < n && x.s[p] >= '0' && x.s[p] <= '9' && v < 100000)
                    v = v * 10 + static_cast<uint32_t>(x.s[p++] - '0');
                if (p >= n || x.s[p] != '$' || !v)
                    return;
                p++, f.wpos = static_cast<int32_t>(v) - 1;
            }
        } else {
            while (p < n && x.s[p] >= '0' && x.s[p] <= '9')
                p++;
        }
        f.we = p;
        f.pb = f.pe = p;
        if (p < n && x.s[p] == '.') {
            p++;
            if (p < n && x.s[p] == '*') {
                f.pstar = static_cast<int>(p++);
                if (p < n && x.s[p] >= '0' && x.s[p] <= '9') {
                    uint32_t v = 0;

                    while (p < n && x.s[p] >= '0' && x.s[p] <= '9' &&
                           v < 100000)
                        v = v * 10 + static_cast<uint32_t>(x.s[p++] - '0');
                    if (p >= n || x.s[p] != '$' || !v)
                        return;
                    p++, f.ppos = static_cast<int32_t>(v) - 1;
                }
            } else {
                while (p < n && x.s[p] >= '0' && x.s[p] <= '9')
                    p++;
            }
            f.pe = p;
        }
        f.lb = p;
        if (p < n && (x.s[p] == 'q' || x.s[p] == 'w')) {
            p++; /* BSD quad (clang: long long); w (C23 wN: clang takes 'w' alone) */
        } else if (p < n && x.s[p] == 'I') {
            p++; /* MS: I, I32, I64 */
            if (p + 1 < n && ((x.s[p] == '3' && x.s[p + 1] == '2') ||
                              (x.s[p] == '6' && x.s[p + 1] == '4')))
                p += 2;
        } else if (p < n && (x.s[p] == 'h' || x.s[p] == 'l')) {
            p++;
            if (p < n && x.s[p] == x.s[p - 1])
                p++;
        } else if (p < n && strchr("jztL", x.s[p]) && x.s[p]) {
            p++;
        }
        f.le = p;
        if (p >= n) {
            pp::diag_span r;

            if (cc::format_check_span(&x, i, n, &r))
                cc::format_check_report(&x, "format", r.b, &r, 1, nullptr, 0,
                                        "incomplete format specifier");
            return;
        }
        f.conv = p;
        f.end = p + 1;
        i = f.end;
        cv = static_cast<unsigned char>(x.s[p]);
        /* what this checker does not model leaves the rest of the call alone */
        if (cv == 0)
            return;
        havesr = cc::format_check_span(&x, f.start, f.end, &sr);
        if (!havesr)
            return;
        if (cv == '%' || cv == 'm')
            continue; /* (consume no argument) */
        if (!strchr("diouxXbBcspfFeEgGaAnCSDOU", static_cast<int>(cv)) ||
            (c->o->target != pp::PP_DARWIN &&
             strchr("DOU", static_cast<int>(cv)))) {
            /* an invalid conversion: covers its argument (none left: stop) */
            uint32_t l = cc::format_check_location(&x, f.conv);
            uint32_t ai;

            std::array<char, 8> sp;

            if (cv >= 0x7f || f.wstar >= 0 || f.pstar >= 0)
                return;
            if (cv < 0x20)
                snprintf(sp.data(), sizeof(sp), "\\x%02x", cv);
            else
                sp[0] = static_cast<char>(cv), sp[1] = 0;
            if (f.pos >= 0) {
                ai = static_cast<uint32_t>(f.pos);
            } else {
                ai = 0;
            } /* (clang: a fresh specifier's index, 0) */
            if (l)
                cc::format_check_report(
                    &x, "format-invalid-specifier", l, &sr, 1, nullptr, 0,
                    "invalid conversion specifier '%s'", sp.data());
            if (first && ai < ndata)
                covered[ai >> 6] |= 1ull << (ai & 63);
            else
                return;
            continue;
        }
        /* positional and not: they may not mix */
        if (positional < 0) {
            positional = f.pos >= 0;
        } else if (positional != (f.pos >= 0)) {
            uint32_t l = cc::format_check_location(&x, f.conv);

            if (l)
                cc::format_check_report(
                    &x, "format", l, &sr, 1, nullptr, 0,
                    "cannot mix positional and non-positional arguments in "
                    "format string");
            return;
        }
        /* the amounts: '*' takes an int argument */
        for (int k = 0; k < 2; k++) {
            int star;
            if (k) {
                star = f.pstar;
            } else {
                star = f.wstar;
            }
            uint32_t ai, l;
            cc::ast_qualified_type t;
            int cl;

            if (star < 0)
                continue;
            int32_t sp;
            if (k) {
                sp = f.ppos;
            } else {
                sp = f.wpos;
            }

            if (positional != (sp >= 0))
                return;
            if (!first)
                continue;
            if (positional) {
                ai = static_cast<uint32_t>(sp);
            } else {
                ai = static_cast<uint32_t>(argi++);
            }
            uint32_t selected;
            if (sp >= 0) {
                selected = static_cast<uint32_t>(star) - (k ? 1 : 0);
            } else {
                selected = static_cast<uint32_t>(star) + (k ? 0 : 1);
            }
            l = cc::format_check_location(
                &x, selected); /* (clang: *n$ at '*' or '.') */
            if (ai >= ndata) {
                if (l)
                    cc::format_check_report(
                        &x, "format", l, &sr, 1, nullptr, 0,
                        "'%s' specified field %s is missing "
                        "a matching 'int' argument",
                        k ? ".*" : "*", k ? "precision" : "width");
                return;
            }
            covered[ai >> 6] |= 1ull << (ai & 63);
            t = aty[first - 1 + ai];
            if (!t || (cl = cc::format_check_class(c, t)) < 0)
                return;
            if (tab[0].fix[cl] != 0 &&
                tab[0].fix[cl] != 255) { /* tab[0]: "d", int */
                std::array<pp::diag_span, 2> r = {
                    sr, cc::node_range(c, args[first - 1 + ai])};

                uint32_t td = atd[first - 1 + ai];
                std::array<char, 256> tn;

                if (td && AST_TYPE_KIND(c, t) != cc::AST_TYPE_FLOAT)
                    snprintf(tn.data(), sizeof(tn), "'%.*s' (aka '%s')",
                             CC_IDENTIFIER(c->syms[td].name), cc::tyname(c, t));
                else
                    snprintf(tn.data(), sizeof(tn), "'%s'",
                             AST_TYPE_KIND(c, t) == cc::AST_TYPE_FLOAT
                                 ? "double"
                                 : cc::tyname(c, t));
                if (l)
                    cc::format_check_report(
                        &x, "format", l, r.data(), 2, nullptr, 0,
                        "field %s should have type 'int', "
                        "but argument has type %s",
                        k ? "precision" : "width", tn.data());
                return;
            }
        }
        /* the conversion */
        {
            uint32_t ll = f.le - f.lb;
            char conv = static_cast<char>(cv);

            memcpy(lc, x.s + f.lb, ll);
            lc[ll] = conv, lc[ll + 1] = 0;
            for (size_t k = 0; k < sizeof(cc_format_table_linux) /
                                       sizeof(cc_format_table_linux[0]);
                 k++)
                if (!strcmp(tab[k].spec, lc)) {
                    row = &tab[k];
                    break;
                }
            if (!row)
                return;
            /* flags valid with the conversion, in clang's order: ' 0 + space # - */
            {
                static std::array<const int, 6> order = {5, 4, 1, 2, 3, 0};
                static std::array<const char, 6> fl = {'-', '+', ' ',
                                                       '#', '0', '\''};
                char cc0;
                if (conv == 'C') {
                    cc0 = 'c';
                } else if (conv == 'S') {
                    cc0 = 's';
                } else {
                    cc0 = conv;
                }
                bool prec = f.pb != f.pe &&
                            (f.pstar >= 0 ||
                             f.pe > f.pb + 1); /* ('.' alone: not specified) */

                if (f.wb != f.we && cc0 == 'n') {
                    uint32_t selected_2;
                    if (f.wstar >= 0) {
                        selected_2 = f.wb + 1;
                    } else {
                        selected_2 = f.wb;
                    }
                    uint32_t l = cc::format_check_location(&x, selected_2);

                    if (l)
                        cc::format_check_report(
                            &x, "format", l, &sr, 1, nullptr, 0,
                            "field width used with 'n' conversion specifier, "
                            "resulting in undefined behavior");
                }
                if (prec && !strchr("diouxXbBaAeEfFgGsDOU", conv)) {
                    uint32_t selected_3;
                    if (f.pstar >= 0) {
                        selected_3 = static_cast<uint32_t>(f.pstar);
                    } else {
                        selected_3 = f.pb;
                    }
                    uint32_t l = cc::format_check_location(&x, selected_3);

                    if (l)
                        cc::format_check_report(
                            &x, "format", l, &sr, 1, nullptr, 0,
                            "precision used with '%c' conversion specifier, "
                            "resulting in undefined behavior",
                            conv);
                }
                for (int entry : order) {
                    uint32_t at;
                    if (entry == 0) {
                        at = f.fminus;
                    } else if (entry == 1) {
                        at = f.fplus;
                    } else if (entry == 2) {
                        at = f.fspace;
                    } else if (entry == 3) {
                        at = f.fhash;
                    } else if (entry == 4) {
                        at = f.fzero;
                    } else {
                        at = f.fquote;
                    }

                    if (at &&
                        !strchr(
                            cc::format_valid_flags[static_cast<size_t>(entry)],
                            cc0)) {
                        uint32_t l = cc::format_check_location(&x, at - 1);

                        if (l)
                            cc::format_check_report(
                                &x, "format", l, &sr, 1, nullptr, 0,
                                "flag '%c' results in undefined behavior with "
                                "'%c' conversion specifier",
                                fl[static_cast<size_t>(entry)], conv);
                    }
                }
                if (f.fspace && f.fplus) {
                    uint32_t l = cc::format_check_location(&x, f.fspace - 1);

                    if (l)
                        cc::format_check_report(
                            &x, "format", l, &sr, 1, nullptr, 0,
                            "flag ' ' is ignored when flag '+' is present");
                }
                if (f.fzero && f.fminus) {
                    uint32_t l = cc::format_check_location(&x, f.fzero - 1);

                    if (l)
                        cc::format_check_report(
                            &x, "format", l, &sr, 1, nullptr, 0,
                            "flag '0' is ignored when flag '-' is present");
                }
            }
            if (row->badlen) {
                uint32_t l = cc::format_check_location(&x, f.lb);
                std::array<char, 4> lm = {0};

                memcpy(lm.data(), x.s + f.lb, ll);
                if (l &&
                    cc::format_check_report(
                        &x, "format", l, &sr, 1, nullptr, 0,
                        "length modifier '%s' results in undefined behavior or "
                        "no effect with '%c' conversion specifier",
                        lm.data(), conv) &&
                    (lm[0] == 'L' || lm[0] == 'q') &&
                    strchr("diouxXbBnDOU", conv)) {
                    pp::diag_fixit fx = {
                        .b = l, .e = l + 1, .s = "ll", .app = 0};

                    cc::report(c, "note", l, nullptr, 0, &fx, 1,
                               "did you mean to use 'll'?");
                }
            }
        }
        if (!first)
            continue;
        {
            uint32_t ai;
            if (positional) {
                ai = static_cast<uint32_t>(f.pos);
            } else {
                ai = static_cast<uint32_t>(argi++);
            }
            uint32_t an, code;
            cc::ast_qualified_type t;
            int cl;
            std::array<pp::diag_span, 2> r;

            if (ai >= ndata) {
                uint32_t l = cc::format_check_location(&x, f.conv);

                if (!positional && l)
                    cc::format_check_report(
                        &x, "format-insufficient-args", l, &sr, 1, nullptr, 0,
                        "more '%%' conversions than data arguments");
                return;
            }
            covered[ai >> 6] |= 1ull << (ai & 63);
            an = args[first - 1 + ai];
            t = aty[first - 1 + ai];
            if (!t || (cl = cc::format_check_class(c, t)) < 0)
                continue;
            code = row->fix[cl];
            if (!code)
                continue;
            r[0] = sr, r[1] = cc::node_range(c, an);
            if (code == 255) {
                cc::format_check_report(
                    &x, "format", r[1].b, r.data(), 1, nullptr, 0,
                    "using '%.*s' format specifier, but "
                    "argument has boolean value",
                    static_cast<int>(f.end - f.start), x.s + f.start);
                continue;
            }
            {
                std::array<char, 64> ft;
                pp::diag_fixit fx;
                bool en = AST_TYPE_KIND(c, t) == cc::AST_TYPE_ENUM;

                std::array<char, 8> lcb;
                std::array<char, 256> tn;
                const char *fl;
                if (code > 1) {
                    fl = cc_format_table_fix[code - 1];
                } else {
                    fl = nullptr;
                }
                uint32_t td = atd[first - 1 + ai];

                if (td && fl) {
                    /* clang: a typedef's arguments: size_t, ssize_t -> z, [u]intmax_t -> j, ptrdiff_t -> t;
					 * one to a char is an integer (%hhd, not %c) */
                    char nc = fl[strlen(fl) - 1], lm = 0;

                    for (uint32_t q = td; q && !lm; q = c->syms[q].tdef) {
                        auto l = static_cast<size_t>(
                            cc::identifier_length(c->syms[q].name));
                        const char *nm = cc::identifier_string(c->syms[q].name);

                        if ((l == 6 && !memcmp(nm, "size_t", 6)) ||
                            (l == 7 && !memcmp(nm, "ssize_t", 7)))
                            lm = 'z';
                        else if ((l == 8 && !memcmp(nm, "intmax_t", 8)) ||
                                 (l == 9 && !memcmp(nm, "uintmax_t", 9)))
                            lm = 'j';
                        else if (l == 9 && !memcmp(nm, "ptrdiff_t", 9))
                            lm = 't';
                    }
                    if (nc == 'c' && cl <= cc::CC_FORMAT_TYPE_UCHAR) {
                        snprintf(lcb.data(), sizeof(lcb), "hh%c",
                                 cc::type_is_signed(c, t) ? 'd' : 'u');
                        fl = lcb.data();
                    } else if (lm && strchr("diouxXbB", nc)) {
                        snprintf(lcb.data(), sizeof(lcb), "%c%c", lm, nc);
                        fl = lcb.data();
                    }
                }
                if (td)
                    snprintf(tn.data(), sizeof(tn), "'%.*s' (aka '%s')",
                             CC_IDENTIFIER(c->syms[td].name), cc::tyname(c, t));
                else
                    snprintf(tn.data(), sizeof(tn), "'%s'",
                             en ? cc::tyname(c, AST_TYPE(c, t)->base)
                                : cc::tyname(c, t));
                if (code > 1) {
                    cc::format_check_fix_text(
                        &x, &f, fl,
                        cl >= cc::CC_FORMAT_TYPE_POINTER_CHAR &&
                            cl <= cc::CC_FORMAT_TYPE_POINTER_UNSIGNED_CHAR,
                        ft.data(), sizeof(ft));
                    fx = VCC_LITERAL(pp::diag_fixit, sr.b, sr.e, ft.data(), 0);
                }
                const char *selected_4;
                if (en && !td) {
                    selected_4 = "underlying ";
                } else {
                    selected_4 = "";
                }
                pp::diag_fixit *selected_5;
                if (code > 1) {
                    selected_5 = &fx;
                } else {
                    selected_5 = nullptr;
                }
                cc::format_check_report(
                    &x, "format", r[1].b, r.data(), 2, selected_5, code > 1,
                    "format specifies type %s but the argument has %stype %s",
                    row->exp, selected_4, tn.data());
            }
        }
    }
    if (stopped || !first)
        return;
    for (uint32_t ai = 0; ai < ndata; ai++)
        if (!(covered[ai >> 6] >> (ai & 63) & 1)) {
            pp::diag_span r = x.all;

            if (x.isvia) /* (clang: the literal's range, no note) */
                cc::report_warning(c, "format-extra-args", true, nullptr,
                                   cc::node_range(c, args[first - 1 + ai]).b,
                                   &r, 1, nullptr, 0,
                                   "data argument not used by format string");
            else
                cc::format_check_report(
                    &x, "format-extra-args",
                    cc::node_range(c, args[first - 1 + ai]).b, &r, 1, nullptr,
                    0, "data argument not used by format string");
            return;
        }
}

} // namespace cc
