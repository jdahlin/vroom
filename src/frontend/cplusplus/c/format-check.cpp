/* vcc front end: -Wformat, printf format strings against their arguments (clang's CheckFormatHandler) */
module;

#include <array>
#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"
#include "fmttab.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* argument classes, the columns of the table (TYPES in gen-fmttab.py) */
enum {
    CcFormatTypeChar,
    CcFormatTypeSchar,
    CcFormatTypeUchar,
    CcFormatTypeShort,
    CcFormatTypeUshort,
    CcFormatTypeInt,
    CcFormatTypeUint,
    CcFormatTypeLong,
    CcFormatTypeUlong,
    CcFormatTypeLlong,
    CcFormatTypeUllong,
    CcFormatTypeFloat,
    CcFormatTypeDouble,
    CcFormatTypeLdouble,
    CcFormatTypePointerChar,
    CcFormatTypePointerConstChar,
    CcFormatTypePointerSignedChar,
    CcFormatTypePointerUnsignedChar,
    CcFormatTypePointerVoid,
    CcFormatTypePointerConstVoid,
    CcFormatTypePointerInt,
    CcFormatTypePointerLong,
    CcFormatTypeBool,
    CcFormatTypeI128,
    CcFormatTypePointerShort,
    CcFormatTypePointerUnsignedInt,
    CcFormatTypePointerObject,
    CcFormatTypeEnumUnsigned,
    CcFormatTypeEnumInt,
    CcFormatTypeU128,
    CcFormatTypePointerLongLong,
    CcFormatTypePointerPointer
};
static_assert(cc::FormatTableTypeCount == CcFormatTypePointerPointer + 1,
              "fmttab.h columns");
static_assert(cc::format_table_linux.size() == cc::format_table_darwin.size());

/* t's class, -1 if the table has none for it */
static int format_check_class(cc::Context *c, cc::AstQualifiedType t)
{
    int k = cc::type_kind(c, t);

    switch (k) {
    case cc::AstTypeBool:
        return cc::CcFormatTypeBool;
    case cc::AstTypeChar:
        return cc::CcFormatTypeChar;
    case cc::AstTypeSignedChar:
        return cc::CcFormatTypeSchar;
    case cc::AstTypeUnsignedChar:
        return cc::CcFormatTypeUchar;
    case cc::AstTypeShort:
        return cc::CcFormatTypeShort;
    case cc::AstTypeUnsignedShort:
        return cc::CcFormatTypeUshort;
    case cc::AstTypeInt:
        return cc::CcFormatTypeInt;
    case cc::AstTypeUnsignedInt:
        return cc::CcFormatTypeUint;
    case cc::AstTypeLong:
        return cc::CcFormatTypeLong;
    case cc::AstTypeUnsignedLong:
        return cc::CcFormatTypeUlong;
    case cc::AstTypeLongLong:
        return cc::CcFormatTypeLlong;
    case cc::AstTypeUnsignedLongLong:
        return cc::CcFormatTypeUllong;
    case cc::AstTypeInt128:
        return cc::CcFormatTypeI128;
    case cc::AstTypeUint128:
        return cc::CcFormatTypeU128;
    case cc::AstTypeFloat:
        return cc::CcFormatTypeFloat;
    case cc::AstTypeDouble:
        return cc::CcFormatTypeDouble;
    case cc::AstTypeLongDouble:
        return cc::CcFormatTypeLdouble;
    case cc::AstTypeEnum: {
        int b = cc::type_kind(c, cc::type_at(c, t)->base);

        if (b == cc::AstTypeUnsignedInt) {
            return cc::CcFormatTypeEnumUnsigned;
        }
        if (b == cc::AstTypeInt) {
            return cc::CcFormatTypeEnumInt;
        }
        return -1;
    }
    case cc::AstTypePointer: {
        cc::AstQualifiedType p = cc::type_at(c, t)->base;
        int pk = cc::type_kind(c, p), q = cc::ast_type_qualifiers(p);

        if (cc::type_at(c, t)->flags & cc::AstTypeFlagBlock)
            return -1;
        if (pk == cc::AstTypePointer)
            return cc::CcFormatTypePointerPointer;
        if (pk == cc::AstTypeStruct || pk == cc::AstTypeUnion ||
            pk == cc::AstTypeFunction || pk == cc::AstTypeFloat ||
            pk == cc::AstTypeDouble)
            return cc::CcFormatTypePointerObject;
        if (q == cc::AstQualifierConst) {
            if (pk == cc::AstTypeChar) {
                return cc::CcFormatTypePointerConstChar;
            }
            if (pk == cc::AstTypeVoid) {
                return cc::CcFormatTypePointerConstVoid;
            }
            return -1;
        }
        if (q)
            return -1;
        switch (pk) {
        case cc::AstTypeChar:
            return cc::CcFormatTypePointerChar;
        case cc::AstTypeSignedChar:
            return cc::CcFormatTypePointerSignedChar;
        case cc::AstTypeUnsignedChar:
            return cc::CcFormatTypePointerUnsignedChar;
        case cc::AstTypeVoid:
            return cc::CcFormatTypePointerVoid;
        case cc::AstTypeInt:
            return cc::CcFormatTypePointerInt;
        case cc::AstTypeLong:
            return cc::CcFormatTypePointerLong;
        case cc::AstTypeLongLong:
            return cc::CcFormatTypePointerLongLong;
        case cc::AstTypeShort:
            return cc::CcFormatTypePointerShort;
        case cc::AstTypeUnsignedInt:
            return cc::CcFormatTypePointerUnsignedInt;
        }
        return -1;
    }
    }
    return -1;
}

struct FormatCheckState {
    cc::Context *c;
    uint32_t node;  /* the AST_NODE_STRING */
    diag::Span all; /* the format string expression */
    const char *s;
    uint32_t n;
    diag::Span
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
    size_t len = 0;
    const char *src = pp::source_text(x->c->p, b, e, &len), *p = nullptr,
               *end = nullptr;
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
            }
            return 0;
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
                                uint32_t loc, const diag::Span *r, int nr,
                                const diag::Fixit *fx, int nfx, const char *fmt,
                                ...) VFORMAT(8, 9);
static bool format_check_report(cc::FormatCheckState *x, const char *flag,
                                uint32_t loc, const diag::Span *r, int nr,
                                const diag::Fixit *fx, int nfx, const char *fmt,
                                ...)
{
    std::array<char, 512> buf;
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf.data(), sizeof(buf), fmt, ap);
    va_end(ap);
    bool on = false;

    diag::next_id =
        diag::format_id_find(fmt); /* (the message is formatted here) */
    if (x->isvia) {
        /* clang: the warning at the argument (or the format argument), the specifier in a note */
        diag::Span vr[2] = {x->via, nr >= 2 ? r[1] : x->via};

        int selected = 0;
        if (nr >= 2) {
            selected = 2;
        } else {
            selected = 1;
        }
        uint32_t selected_2 = 0;
        if (nr >= 2) {
            selected_2 = loc;
        } else {
            selected_2 = x->via.b;
        }
        on = cc::report_warning(x->c, flag, true, nullptr, selected_2, vr,
                                selected, nullptr, 0, "%s", buf.data());
        diag::next_id = nullptr;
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
    diag::next_id = nullptr;
    return on;
}

/* the range of bytes [b, e) */
static bool format_check_span(cc::FormatCheckState *x, uint32_t b, uint32_t e,
                              diag::Span *r)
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
    const char *selected = nullptr;
    if (minus) {
        selected = "-";
    } else {
        selected = "";
    }
    const char *selected_2 = nullptr;
    if (plus) {
        selected_2 = "+";
    } else {
        selected_2 = "";
    }
    const char *selected_3 = nullptr;
    if (space) {
        selected_3 = " ";
    } else {
        selected_3 = "";
    }
    const char *selected_4 = nullptr;
    if (hash) {
        selected_4 = "#";
    } else {
        selected_4 = "";
    }
    const char *selected_5 = nullptr;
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
    cc::Node *x = nullptr;

    if (!n || depth > 32)
        return 0;
    x = cc::node_at(c, n);
    switch (x->op) {
    case cc::AstNodeVariable:
        return c->syms[x->a].tdef;
    case cc::AstNodeMember: {
        if (x->flags & cc::AstNodeFlagBitfield) {
            return 0;
        }
        return cc::node_member_field(c, x)->tdef;
    }
    case cc::AstNodeCast:
        if (x->b) /* (an explicit cast's typedef) */
            return x->b;
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AstNodeIndex:
    case cc::AstNodeDereference:
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AstNodeCall:
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AstNodeComma:
        return cc::typedef_sugar_expression_walk(c, x->b, depth + 1);
    case cc::AstNodeAssign:
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
    case cc::AstNodeUnary:
        return cc::typedef_sugar_expression_walk(c, x->a, depth + 1);
    case cc::AstNodeBinary: {
        uint32_t l = cc::typedef_sugar_expression_walk(c, x->a, depth + 1);

        if (l && cc::ast_type_unqualified(cc::canon(c, c->syms[l].ty)) ==
                     cc::ast_type_unqualified(cc::canon(c, x->ty)))
            return l;
        return cc::typedef_sugar_expression_walk(c, x->b, depth + 1);
    }
    case cc::AstNodeConditional: {
        uint32_t selected = 0;
        if (x->b) {
            selected = x->b;
        } else {
            selected = x->a;
        }
        uint32_t l = cc::typedef_sugar_expression_walk(c, selected, depth + 1);

        if (l == cc::typedef_sugar_expression_walk(c, x->c, depth + 1)) {
            return l;
        }
        return 0;
    }
    default:
        return 0;
    }
}

uint32_t typedef_sugar_expression(cc::Context *c, uint32_t n)
{
    uint32_t td = cc::typedef_sugar_expression_walk(c, n, 0);

    if (td &&
        cc::ast_type_unqualified(cc::canon(c, c->syms[td].ty)) ==
            cc::ast_type_unqualified(cc::canon(c, cc::node_at(c, n)->ty))) {
        return td;
    }
    return 0;
}

/* format(printf, i, j) of fs: its attribute, or what clang gives a library builtin of the printf
   family declared with the builtin's type (not with -ffreestanding / -fno-builtin) */
uint32_t format_check_attribute(cc::Context *c, uint32_t fs)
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
    const cc::Sym *y = &c->syms[fs];
    const cc::Ctype *f = nullptr;
    uint32_t len = 0;
    const char *nm = nullptr;

    if (y->attrs && c->attr[y->attrs].fmt)
        return c->attr[y->attrs].fmt;
    if (c->o->no_builtin || y->kind != cc::AstSymbolFunction ||
        y->sc == cc::AstStorageStatic || !y->name)
        return 0;
    nm = cc::identifier_string(y->name),
    len = static_cast<uint32_t>(cc::identifier_length(y->name));
    if (cc::library_builtin_is_disabled(c->o, nm, len))
        return 0;
    if (len < 6 || len > 9 || !strchr("psafv", nm[0]))
        return 0;
    for (auto entry : lib) {
        cc::AstQualifiedType pt = 0;

        if (strlen(entry.n) != len || memcmp(entry.n, nm, len))
            continue;
        f = cc::type_at(c, cc::canon(c, y->ty));
        if ((f->flags & cc::AstTypeFlagNoPrototype) ||
            cc::type_kind(c, cc::canon(c, f->base)) != cc::AstTypeInt ||
            f->n != static_cast<uint32_t>(entry.fi + (entry.first ? 0 : 1)) ||
            !(f->flags & cc::AstTypeFlagVariadic) != !entry.first)
            return 0;
        /* the format: const char * */
        pt = cc::canon(c, c->types.params[f->aux + entry.fi - 1]);
        if (cc::type_kind(c, pt) != cc::AstTypePointer ||
            cc::type_kind(c, cc::canon(c, cc::type_at(c, pt)->base)) !=
                cc::AstTypeChar ||
            !(cc::ast_type_qualifiers(cc::type_at(c, pt)->base) &
              cc::AstQualifierConst))
            return 0;
        /* before it: pointers (char *, char **, FILE *), snprintf's size */
        for (uint32_t k = 0; k + 1 < entry.fi; k++) {
            cc::AstQualifiedType a = cc::canon(c, c->types.params[f->aux + k]);

            if (cc::type_kind(c, a) != cc::AstTypePointer &&
                !(k == 1 && entry.fi == 3 && cc::type_is_integer(c, a)))
                return 0;
            /* fprintf/vfprintf: FILE *, a struct */
            if ((entry.n[0] == 'f' || !strcmp(entry.n, "vfprintf")) &&
                cc::type_kind(c, cc::canon(c, cc::type_at(c, a)->base)) !=
                    cc::AstTypeStruct)
                return 0;
        }
        return 1u << 16 | static_cast<uint32_t>(entry.fi) << 8 | entry.first;
    }
    return 0;
}

// TODO: #1872 gives no warning on x86-64
void format_check(cc::Context *c, uint32_t fs, const uint32_t *args,
                  const cc::AstQualifiedType *aty, const uint32_t *atd,
                  uint32_t nargs)
{
    uint32_t fa = cc::format_check_attribute(c, fs), fi = 0, first = 0,
             ndata = 0, n = 0;
    const cc::FormatTableEntry *tab = nullptr;
    cc::FormatCheckState x{};
    uint32_t s = 0;
    std::array<uint64_t, 4> covered = {0};
    int positional = -1, argi = 0;
    bool stopped = false;

    if (!fa || fa >> 16 != 1 || c->o->short_wchar)
        return;
    if (c->o->target == pp::PpDarwin)
        tab = cc::format_table_darwin.data();
    else if (c->o->target == pp::PpLinuxAarch64)
        tab = cc::format_table_linux.data();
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
        uint32_t cal = 0;

        while (cc::node_at(c, s)->op == cc::AstNodeCast)
            s = cc::node_at(c, s)->a;
        /* a call of a format_arg function: its format argument (gettext) */
        if (cc::node_at(c, s)->op != cc::AstNodeCall)
            break;
        cal = cc::node_at(c, s)->a;
        while (cc::node_at(c, cal)->op == cc::AstNodeCast)
            cal = cc::node_at(c, cal)->a;
        if (cc::node_at(c, cal)->op != cc::AstNodeVariable ||
            c->syms[cc::node_at(c, cal)->a].kind != cc::AstSymbolFunction ||
            !c->syms[cc::node_at(c, cal)->a].attrs)
            break;
        {
            uint32_t k = c->attr[c->syms[cc::node_at(c, cal)->a].attrs].fmtarg;

            if (!k || k > cc::node_at(c, s)->c)
                break;
            s = c->lists[cc::node_at(c, s)->b + k - 1];
        }
    }
    if (first && first - 1 == nargs &&
        (cc::node_at(c, s)->op == cc::AstNodeVariable ||
         cc::node_at(c, s)->op == cc::AstNodeMember)) {
        /* -Wformat-security: a format that is no literal and no data arguments */
        cc::AstQualifiedType t = cc::node_at(c, s)->ty;
        bool cst = false;
        if (cc::type_is_array(c, t)) {
            cst = static_cast<bool>(
                (cc::ast_type_qualifiers(cc::type_at(c, t)->base) &
                 cc::AstQualifierConst));
        } else {
            cst = static_cast<bool>(
                (cc::ast_type_qualifiers(t) & cc::AstQualifierConst));
        }
        uint32_t v = cc::node_at(c, s)->op == cc::AstNodeVariable
                         ? cc::node_at(c, s)->a
                         : 0;

        if (v && (c->syms[v].flags & cc::AstSymbolFlagParameter) && c->fn &&
            c->syms[c->fn].attrs && c->attr[c->syms[c->fn].attrs].fmt)
            return; /* the format parameter of a format function */
        if (!cst && (cc::type_is_pointer(c, t) || cc::type_is_array(c, t))) {
            diag::Span r = cc::node_range(c, args[fi]);
            diag::Fixit fx = {.b = r.b, .e = r.b, .s = "\"%s\", ", .app = 0};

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
    if (cc::node_at(c, s)->op == cc::AstNodeVariable &&
        c->syms[cc::node_at(c, s)->a].kind == cc::AstSymbolVariable &&
        c->syms[cc::node_at(c, s)->a].body) {
        /* a const char array (or const pointer) initialized with a literal (clang's checkFormatStringExpr) */
        const cc::Sym *v = &c->syms[cc::node_at(c, s)->a];
        cc::AstQualifiedType t = v->ty;
        bool cst = false;
        if (cc::type_is_array(c, t)) {
            cst = static_cast<bool>(
                (cc::ast_type_qualifiers(cc::type_at(c, t)->base) &
                 cc::AstQualifierConst));
        } else {
            cst = cc::type_is_pointer(c, t) &&
                  (cc::ast_type_qualifiers(t) & cc::AstQualifierConst);
        }
        uint32_t b = v->body;

        while (cc::node_at(c, b)->op == cc::AstNodeCast)
            b = cc::node_at(c, b)->a;
        if (cst && cc::node_at(c, b)->op == cc::AstNodeString) {
            x.via = cc::node_range(c, args[fi]), x.isvia = true;
            s = b;
        }
    }
    if (cc::node_at(c, s)->op != cc::AstNodeString ||
        (cc::node_at(c, s)->flags & cc::AstNodeFlagParenthesized) ||
        c->strs[cc::node_at(c, s)->a].esz != 1)
        return;
    x.c = c, x.node = s;
    x.all = cc::node_range(c, s);
    x.s = c->strs[cc::node_at(c, s)->a].s;
    x.n = c->strs[cc::node_at(c, s)->a].n - 1;
    n = x.n;
    for (uint32_t i = 0; i < n && !stopped;) {
        cc::FormatSpecification f{};
        uint32_t p = 0;
        char lc[6];
        const cc::FormatTableEntry *row = nullptr;
        diag::Span sr{};
        bool havesr = false;
        uint32_t cv = 0;

        if (x.s[i] != '%') {
            i++;
            continue;
        }
        memset(&f, 0, sizeof(f));
        f.start = i, f.pos = -1, f.wstar = f.pstar = -1, f.wpos = f.ppos = -1;
        p = i + 1;
        if (p >= n) {
            diag::Span r{};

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
            diag::Span r{};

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
            (c->o->target != pp::PpDarwin &&
             strchr("DOU", static_cast<int>(cv)))) {
            /* an invalid conversion: covers its argument (none left: stop) */
            uint32_t l = cc::format_check_location(&x, f.conv);
            uint32_t ai = 0;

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
            int star = 0;
            if (k) {
                star = f.pstar;
            } else {
                star = f.wstar;
            }
            uint32_t ai = 0, l = 0;
            cc::AstQualifiedType t = 0;
            int cl = 0;

            if (star < 0)
                continue;
            int32_t sp = 0;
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
            uint32_t selected = 0;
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
            if (tab[0].fix[static_cast<size_t>(cl)] != 0 &&
                tab[0].fix[static_cast<size_t>(cl)] !=
                    255) { /* tab[0]: "d", int */
                std::array<diag::Span, 2> r = {
                    sr, cc::node_range(c, args[first - 1 + ai])};

                uint32_t td = atd[first - 1 + ai];
                std::array<char, 256> tn;

                if (td && cc::type_kind(c, t) != cc::AstTypeFloat)
                    snprintf(tn.data(), sizeof(tn), "'%.*s' (aka '%s')",
                             cc::identifier_length(c->syms[td].name),
                             cc::identifier_string(c->syms[td].name),
                             cc::tyname(c, t));
                else
                    snprintf(tn.data(), sizeof(tn), "'%s'",
                             cc::type_kind(c, t) == cc::AstTypeFloat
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
            for (size_t k = 0; k < cc::format_table_linux.size(); k++)
                if (!strcmp(tab[k].spec.data(), lc)) {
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
                char cc0 = 0;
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
                    uint32_t selected_2 = 0;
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
                    uint32_t selected_3 = 0;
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
                    uint32_t at = 0;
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
                    diag::Fixit fx = {.b = l, .e = l + 1, .s = "ll", .app = 0};

                    cc::report(c, "note", l, nullptr, 0, &fx, 1,
                               "did you mean to use 'll'?");
                }
            }
        }
        if (!first)
            continue;
        {
            uint32_t ai = 0;
            if (positional) {
                ai = static_cast<uint32_t>(f.pos);
            } else {
                ai = static_cast<uint32_t>(argi++);
            }
            uint32_t an = 0, code = 0;
            cc::AstQualifiedType t = 0;
            int cl = 0;
            std::array<diag::Span, 2> r;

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
            code = row->fix[static_cast<size_t>(cl)];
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
                diag::Fixit fx{};
                bool en = cc::type_kind(c, t) == cc::AstTypeEnum;

                std::array<char, 8> lcb;
                std::array<char, 256> tn;
                const char *fl = nullptr;
                if (code > 1) {
                    fl = cc::format_table_fix[code - 1];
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
                    if (nc == 'c' && cl <= cc::CcFormatTypeUchar) {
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
                             cc::identifier_length(c->syms[td].name),
                             cc::identifier_string(c->syms[td].name),
                             cc::tyname(c, t));
                else
                    snprintf(tn.data(), sizeof(tn), "'%s'",
                             en ? cc::tyname(c, cc::type_at(c, t)->base)
                                : cc::tyname(c, t));
                if (code > 1) {
                    cc::format_check_fix_text(
                        &x, &f, fl,
                        cl >= cc::CcFormatTypePointerChar &&
                            cl <= cc::CcFormatTypePointerUnsignedChar,
                        ft.data(), sizeof(ft));
                    fx = VCC_LITERAL(diag::Fixit, sr.b, sr.e, ft.data(), 0);
                }
                const char *selected_4 = nullptr;
                if (en && !td) {
                    selected_4 = "underlying ";
                } else {
                    selected_4 = "";
                }
                diag::Fixit *selected_5 = nullptr;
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
            diag::Span r = x.all;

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

} // extern "C++"
