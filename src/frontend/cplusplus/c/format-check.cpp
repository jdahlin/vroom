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
enum class FormatArgument : uint8_t {
    Char,
    Schar,
    Uchar,
    Short,
    Ushort,
    Int,
    Uint,
    Long,
    Ulong,
    Llong,
    Ullong,
    Float,
    Double,
    Ldouble,
    PointerChar,
    PointerConstChar,
    PointerSignedChar,
    PointerUnsignedChar,
    PointerVoid,
    PointerConstVoid,
    PointerInt,
    PointerLong,
    Bool,
    I128,
    PointerShort,
    PointerUnsignedInt,
    PointerObject,
    EnumUnsigned,
    EnumInt,
    U128,
    PointerLongLong,
    PointerPointer,
    None, /* not a column */
};
static_assert(FormatTableTypeCount == static_cast<int>(FormatArgument::None),
              "fmttab.h columns");
static_assert(format_table_linux.size() == format_table_darwin.size());

/* t's class, None if the table has none for it */
static FormatArgument format_check_class(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, t);

    switch (k) {
    case AstTypeKind::Bool:
        return FormatArgument::Bool;
    case AstTypeKind::Char:
        return FormatArgument::Char;
    case AstTypeKind::SignedChar:
        return FormatArgument::Schar;
    case AstTypeKind::UnsignedChar:
        return FormatArgument::Uchar;
    case AstTypeKind::Short:
        return FormatArgument::Short;
    case AstTypeKind::UnsignedShort:
        return FormatArgument::Ushort;
    case AstTypeKind::Int:
        return FormatArgument::Int;
    case AstTypeKind::UnsignedInt:
        return FormatArgument::Uint;
    case AstTypeKind::Long:
        return FormatArgument::Long;
    case AstTypeKind::UnsignedLong:
        return FormatArgument::Ulong;
    case AstTypeKind::LongLong:
        return FormatArgument::Llong;
    case AstTypeKind::UnsignedLongLong:
        return FormatArgument::Ullong;
    case AstTypeKind::Int128:
        return FormatArgument::I128;
    case AstTypeKind::Uint128:
        return FormatArgument::U128;
    case AstTypeKind::Float:
        return FormatArgument::Float;
    case AstTypeKind::Double:
        return FormatArgument::Double;
    case AstTypeKind::LongDouble:
        return FormatArgument::Ldouble;
    case AstTypeKind::Enum: {
        AstTypeKind b = type_kind(c, type_at(c, t)->base);

        if (b == AstTypeKind::UnsignedInt) {
            return FormatArgument::EnumUnsigned;
        }
        if (b == AstTypeKind::Int) {
            return FormatArgument::EnumInt;
        }
        return FormatArgument::None;
    }
    case AstTypeKind::Pointer: {
        AstQualifiedType p = type_at(c, t)->base;
        const AstTypeKind pk = type_kind(c, p);
        const int q = ast_type_qualifiers(p);

        if (type_at(c, t)->flags & AstTypeFlagBlock)
            return FormatArgument::None;
        if (pk == AstTypeKind::Pointer)
            return FormatArgument::PointerPointer;
        if (pk == AstTypeKind::Struct || pk == AstTypeKind::Union ||
            pk == AstTypeKind::Function || pk == AstTypeKind::Float ||
            pk == AstTypeKind::Double)
            return FormatArgument::PointerObject;
        if (q == AstQualifierConst) {
            if (pk == AstTypeKind::Char) {
                return FormatArgument::PointerConstChar;
            }
            if (pk == AstTypeKind::Void) {
                return FormatArgument::PointerConstVoid;
            }
            return FormatArgument::None;
        }
        if (q)
            return FormatArgument::None;
        switch (pk) {
        case AstTypeKind::Char:
            return FormatArgument::PointerChar;
        case AstTypeKind::SignedChar:
            return FormatArgument::PointerSignedChar;
        case AstTypeKind::UnsignedChar:
            return FormatArgument::PointerUnsignedChar;
        case AstTypeKind::Void:
            return FormatArgument::PointerVoid;
        case AstTypeKind::Int:
            return FormatArgument::PointerInt;
        case AstTypeKind::Long:
            return FormatArgument::PointerLong;
        case AstTypeKind::LongLong:
            return FormatArgument::PointerLongLong;
        case AstTypeKind::Short:
            return FormatArgument::PointerShort;
        case AstTypeKind::UnsignedInt:
            return FormatArgument::PointerUnsignedInt;
        default:
            return FormatArgument::None;
        }
    }
    default:
        break;
    }
    return FormatArgument::None;
}

struct FormatCheckState {
    Context *c;
    uint32_t node;  /* the AST_NODE_STRING */
    diag::Span all; /* the format string expression */
    const char *s;
    uint32_t n;
    diag::Span
        via; /* the format argument when the string is a const variable's initializer */
    bool isvia;
};

/* the source location of byte i of the format string, 0 if it cannot be mapped */
static uint32_t format_check_location_end(FormatCheckState *x, uint32_t i,
                                          uint32_t *endp = {});
static uint32_t format_check_location(FormatCheckState *x, uint32_t i)
{
    return format_check_location_end(x, i);
}

static uint32_t format_check_location_end(FormatCheckState *x, uint32_t i,
                                          uint32_t *endp)
{
    uint32_t b = x->all.b, e = x->all.e;
    size_t len = 0;
    const char *src = pp::source_text(x->c->p, b, e, &len), *p = {}, *end = {};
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

static bool format_check_report(FormatCheckState *x, const char *flag,
                                uint32_t loc, diag::Spans r, diag::Fixits fx,
                                const char *fmt, ...) VFORMAT(6, 7);
static bool format_check_report(FormatCheckState *x, const char *flag,
                                uint32_t loc, diag::Spans r, diag::Fixits fx,
                                const char *fmt, ...)
{
    std::array<char, 512> buf;
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf.data(), sizeof(buf), fmt, ap);
    va_end(ap);

    diag::next_id =
        diag::format_id_find(fmt); /* (the message is formatted here) */
    if (x->isvia) {
        /* clang: the warning at the argument (or the format argument), the specifier in a note */
        diag::Span vr[2] = {x->via, x->via};
        uint32_t at = x->via.b, note_at = loc;
        if (r.size() >= 2)
            vr[1] = r[1], at = loc, note_at = r[0].b;
        const bool on = report_warning(x->c, flag, true, {}, at,
                                       common::vspan(vr, r.size() >= 2 ? 2 : 1),
                                       {}, "%s", buf.data());
        diag::next_id = {};
        if (on)
            report(x->c, "note", note_at,
                   common::vspan(r.begin(), r.empty() ? 0 : 1), fx,
                   "format string is defined here");
        return on;
    }
    const bool on =
        report_warning(x->c, flag, true, {}, loc, r, fx, "%s", buf.data());
    diag::next_id = {};
    return on;
}

/* the range of bytes [b, e) */
static bool format_check_span(FormatCheckState *x, uint32_t b, uint32_t e,
                              diag::Span *r)
{
    uint32_t end = 0, lb = format_check_location(x, b),
             le = e ? format_check_location_end(x, e - 1, &end) : 0;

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
static void format_check_fix_text(FormatCheckState *x,
                                  const FormatSpecification *f, const char *lc,
                                  bool charp, char *out, size_t cap)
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
    const char *selected = minus ? "-" : "";
    const char *selected_2 = plus ? "+" : "";
    const char *selected_3 = space ? " " : "";
    const char *selected_4 = hash ? "#" : "";
    n += static_cast<size_t>(snprintf(out + n, cap - n, "%s%s%s%s%s", selected,
                                      selected_2, selected_3, selected_4,
                                      zero ? "0" : ""));
    if (f->wstar >= 0 && f->wpos >= 0)
        n += static_cast<size_t>(
            snprintf(out + n, cap - n, "*%d$", f->wpos + 1));
    else if (f->wstar >= 0)
        n += static_cast<size_t>(snprintf(out + n, cap - n, "*"));
    else if (f->we > f->wb)
        n += static_cast<size_t>(
            snprintf(out + n, cap - n, "%u",
                     static_cast<unsigned>(strtoul(x->s + f->wb, {}, 10))));
    if (prec && f->pstar >= 0 && f->ppos >= 0)
        n += static_cast<size_t>(
            snprintf(out + n, cap - n, ".*%d$", f->ppos + 1));
    else if (prec && f->pstar >= 0)
        n += static_cast<size_t>(snprintf(out + n, cap - n, ".*"));
    else if (prec && f->pe > f->pb + 1)
        n += static_cast<size_t>(
            snprintf(out + n, cap - n, ".%u",
                     static_cast<unsigned>(strtoul(x->s + f->pb + 1, {}, 10))));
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
static uint32_t typedef_sugar_expression_walk(Context *c, uint32_t n, int depth)
{

    if (!n || depth > 32)
        return 0;
    Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Variable:
        return c->syms[x->a].tdef;
    case AstNodeKind::Member: {
        if (x->flags & AstNodeFlagBitfield) {
            return 0;
        }
        return node_member_field(c, x)->tdef;
    }
    case AstNodeKind::Cast:
        if (x->b) /* (an explicit cast's typedef) */
            return x->b;
        return typedef_sugar_expression_walk(c, x->a, depth + 1);
    case AstNodeKind::Index:
    case AstNodeKind::Dereference:
        return typedef_sugar_expression_walk(c, x->a, depth + 1);
    case AstNodeKind::Call:
        return typedef_sugar_expression_walk(c, x->a, depth + 1);
    case AstNodeKind::Comma:
        return typedef_sugar_expression_walk(c, x->b, depth + 1);
    case AstNodeKind::Assign:
    case AstNodeKind::PreIncrement:
    case AstNodeKind::PreDecrement:
    case AstNodeKind::PostIncrement:
    case AstNodeKind::PostDecrement:
    case AstNodeKind::Unary:
        return typedef_sugar_expression_walk(c, x->a, depth + 1);
    case AstNodeKind::Binary: {
        uint32_t l = typedef_sugar_expression_walk(c, x->a, depth + 1);

        if (l && ast_type_unqualified(canon(c, c->syms[l].ty)) ==
                     ast_type_unqualified(canon(c, x->ty)))
            return l;
        return typedef_sugar_expression_walk(c, x->b, depth + 1);
    }
    case AstNodeKind::Conditional: {
        uint32_t l =
            typedef_sugar_expression_walk(c, x->b ? x->b : x->a, depth + 1);

        if (l == typedef_sugar_expression_walk(c, x->c, depth + 1)) {
            return l;
        }
        return 0;
    }
    default:
        return 0;
    }
}

uint32_t typedef_sugar_expression(Context *c, uint32_t n)
{
    uint32_t td = typedef_sugar_expression_walk(c, n, 0);

    if (td && ast_type_unqualified(canon(c, c->syms[td].ty)) ==
                  ast_type_unqualified(canon(c, node_at(c, n)->ty))) {
        return td;
    }
    return 0;
}

/* format(printf, i, j) of fs: its attribute, or what clang gives a library builtin of the printf
   family declared with the builtin's type (not with -ffreestanding / -fno-builtin) */
uint32_t format_check_attribute(Context *c, uint32_t fs)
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
    const Sym *y = &c->syms[fs];
    const Ctype *f = {};
    uint32_t len = 0;

    if (y->attrs && c->attr[y->attrs].fmt)
        return c->attr[y->attrs].fmt;
    if (c->o->no_builtin || y->kind != AstSymbolKind::Function ||
        y->sc == AstStorageClass::Static || !y->name)
        return 0;
    const char *nm = identifier_string(y->name);
    len = static_cast<uint32_t>(identifier_length(y->name));
    if (library_builtin_is_disabled(c->o, nm, len))
        return 0;
    if (len < 6 || len > 9 || !strchr("psafv", nm[0]))
        return 0;
    for (auto entry : lib) {
        AstQualifiedType pt = 0;

        if (strlen(entry.n) != len || memcmp(entry.n, nm, len))
            continue;
        f = type_at(c, canon(c, y->ty));
        if ((f->flags & AstTypeFlagNoPrototype) ||
            type_kind(c, canon(c, f->base)) != AstTypeKind::Int ||
            f->n != static_cast<uint32_t>(entry.fi + (entry.first ? 0 : 1)) ||
            !(f->flags & AstTypeFlagVariadic) != !entry.first)
            return 0;
        /* the format: const char * */
        pt = canon(c, c->types.params[f->aux + entry.fi - 1]);
        if (type_kind(c, pt) != AstTypeKind::Pointer ||
            type_kind(c, canon(c, type_at(c, pt)->base)) != AstTypeKind::Char ||
            !(ast_type_qualifiers(type_at(c, pt)->base) & AstQualifierConst))
            return 0;
        /* before it: pointers (char *, char **, FILE *), snprintf's size */
        for (uint32_t k = 0; k + 1 < entry.fi; k++) {
            AstQualifiedType a = canon(c, c->types.params[f->aux + k]);

            if (type_kind(c, a) != AstTypeKind::Pointer &&
                !(k == 1 && entry.fi == 3 && type_is_integer(c, a)))
                return 0;
            /* fprintf/vfprintf: FILE *, a struct */
            if ((entry.n[0] == 'f' || !strcmp(entry.n, "vfprintf")) &&
                type_kind(c, canon(c, type_at(c, a)->base)) !=
                    AstTypeKind::Struct)
                return 0;
        }
        return 1u << 16 | static_cast<uint32_t>(entry.fi) << 8 | entry.first;
    }
    return 0;
}

// TODO: #1872 gives no warning on x86-64
void format_check(Context *c, uint32_t fs, const uint32_t *args,
                  const AstQualifiedType *aty, const uint32_t *atd,
                  uint32_t nargs)
{
    uint32_t fa = format_check_attribute(c, fs), fi = 0, first = 0, ndata = 0,
             n = 0;
    const FormatTableEntry *tab = {};
    FormatCheckState x{};
    std::array<uint64_t, 4> covered = {0};
    int positional = -1, argi = 0;
    bool stopped = false;

    if (!fa || fa >> 16 != 1 || c->o->short_wchar)
        return;
    if (c->o->target == pp::PpDarwin)
        tab = format_table_darwin.data();
    else if (c->o->target == pp::PpLinuxAarch64)
        tab = format_table_linux.data();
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
    uint32_t s = args[fi];
    for (;;) {
        uint32_t cal = 0;

        while (node_at(c, s)->op == AstNodeKind::Cast)
            s = node_at(c, s)->a;
        /* a call of a format_arg function: its format argument (gettext) */
        if (node_at(c, s)->op != AstNodeKind::Call)
            break;
        cal = node_at(c, s)->a;
        while (node_at(c, cal)->op == AstNodeKind::Cast)
            cal = node_at(c, cal)->a;
        if (node_at(c, cal)->op != AstNodeKind::Variable ||
            c->syms[node_at(c, cal)->a].kind != AstSymbolKind::Function ||
            !c->syms[node_at(c, cal)->a].attrs)
            break;
        {
            uint32_t k = c->attr[c->syms[node_at(c, cal)->a].attrs].fmtarg;

            if (!k || k > node_at(c, s)->c)
                break;
            s = c->lists[node_at(c, s)->b + k - 1];
        }
    }
    if (first && first - 1 == nargs &&
        (node_at(c, s)->op == AstNodeKind::Variable ||
         node_at(c, s)->op == AstNodeKind::Member)) {
        /* -Wformat-security: a format that is no literal and no data arguments */
        AstQualifiedType t = node_at(c, s)->ty;
        bool cst =
            type_is_array(c, t)
                ? static_cast<bool>((ast_type_qualifiers(type_at(c, t)->base) &
                                     AstQualifierConst))
                : static_cast<bool>(
                      (ast_type_qualifiers(t) & AstQualifierConst));
        uint32_t v =
            node_at(c, s)->op == AstNodeKind::Variable ? node_at(c, s)->a : 0;

        if (v && (c->syms[v].flags & AstSymbolFlagParameter) && c->fn &&
            c->syms[c->fn].attrs && c->attr[c->syms[c->fn].attrs].fmt)
            return; /* the format parameter of a format function */
        if (!cst && (type_is_pointer(c, t) || type_is_array(c, t))) {
            diag::Span r = node_range(c, args[fi]);
            diag::Fixit fx = {.b = r.b, .e = r.b, .s = "\"%s\", ", .app = 0};

            if (report_warning(c, "format-security", true, {}, r.b,
                               common::vspan(&r, 1), {},
                               "format string is not a string literal "
                               "(potentially insecure)"))
                report(c, "note", r.b, common::vspan(&r, 1),
                       common::vspan(&fx, 1),
                       "treat the string as an argument to avoid this");
        }
        return;
    }
    x.isvia = false;
    if (node_at(c, s)->op == AstNodeKind::Variable &&
        c->syms[node_at(c, s)->a].kind == AstSymbolKind::Variable &&
        c->syms[node_at(c, s)->a].body) {
        /* a const char array (or const pointer) initialized with a literal (clang's checkFormatStringExpr) */
        const Sym *v = &c->syms[node_at(c, s)->a];
        AstQualifiedType t = v->ty;
        bool cst =
            type_is_array(c, t)
                ? static_cast<bool>((ast_type_qualifiers(type_at(c, t)->base) &
                                     AstQualifierConst))
                : type_is_pointer(c, t) &&
                      (ast_type_qualifiers(t) & AstQualifierConst);
        uint32_t b = v->body;

        while (node_at(c, b)->op == AstNodeKind::Cast)
            b = node_at(c, b)->a;
        if (cst && node_at(c, b)->op == AstNodeKind::String) {
            x.via = node_range(c, args[fi]), x.isvia = true;
            s = b;
        }
    }
    if (node_at(c, s)->op != AstNodeKind::String ||
        (node_at(c, s)->flags & AstNodeFlagParenthesized) ||
        c->strs[node_at(c, s)->a].esz != 1)
        return;
    x.c = c, x.node = s;
    x.all = node_range(c, s);
    x.s = c->strs[node_at(c, s)->a].s;
    x.n = c->strs[node_at(c, s)->a].n - 1;
    n = x.n;
    for (uint32_t i = 0; i < n && !stopped;) {
        FormatSpecification f{};
        char lc[6];
        const FormatTableEntry *row = {};
        diag::Span sr{};

        if (x.s[i] != '%') {
            i++;
            continue;
        }
        memset(&f, 0, sizeof(f));
        f.start = i, f.pos = -1, f.wstar = f.pstar = -1, f.wpos = f.ppos = -1;
        uint32_t p = i + 1;
        if (p >= n) {
            diag::Span r{};

            if (format_check_span(&x, i, n, &r))
                format_check_report(&x, "format", r.b, common::vspan(&r, 1), {},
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

            if (format_check_span(&x, i, n, &r))
                format_check_report(&x, "format", r.b, common::vspan(&r, 1), {},
                                    "incomplete format specifier");
            return;
        }
        f.conv = p;
        f.end = p + 1;
        i = f.end;
        uint32_t cv = static_cast<unsigned char>(x.s[p]);
        /* what this checker does not model leaves the rest of the call alone */
        if (cv == 0)
            return;
        bool havesr = format_check_span(&x, f.start, f.end, &sr);
        if (!havesr)
            return;
        if (cv == '%' || cv == 'm')
            continue; /* (consume no argument) */
        if (!strchr("diouxXbBcspfFeEgGaAnCSDOU", static_cast<int>(cv)) ||
            (c->o->target != pp::PpDarwin &&
             strchr("DOU", static_cast<int>(cv)))) {
            /* an invalid conversion: covers its argument (none left: stop) */
            uint32_t l = format_check_location(&x, f.conv);

            std::array<char, 8> sp;

            if (cv >= 0x7f || f.wstar >= 0 || f.pstar >= 0)
                return;
            if (cv < 0x20)
                snprintf(sp.data(), sizeof(sp), "\\x%02x", cv);
            else
                sp[0] = static_cast<char>(cv), sp[1] = 0;
            uint32_t ai = f.pos >= 0
                              ? static_cast<uint32_t>(f.pos)
                              : 0; /* (clang: a fresh specifier's index, 0) */
            if (l)
                format_check_report(
                    &x, "format-invalid-specifier", l, common::vspan(&sr, 1),
                    {}, "invalid conversion specifier '%s'", sp.data());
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
            uint32_t l = format_check_location(&x, f.conv);

            if (l)
                format_check_report(
                    &x, "format", l, common::vspan(&sr, 1), {},
                    "cannot mix positional and non-positional arguments in "
                    "format string");
            return;
        }
        /* the amounts: '*' takes an int argument */
        for (int k = 0; k < 2; k++) {
            int star = k ? f.pstar : f.wstar;
            uint32_t ai = 0, l = 0;
            AstQualifiedType t = 0;
            FormatArgument cl{};

            if (star < 0)
                continue;
            int32_t sp = k ? f.ppos : f.wpos;

            if (positional != (sp >= 0))
                return;
            if (!first)
                continue;
            if (positional) {
                ai = static_cast<uint32_t>(sp);
            } else {
                ai = static_cast<uint32_t>(argi++);
            }
            l = format_check_location(
                &x, sp >= 0 ? static_cast<uint32_t>(star) - (k ? 1 : 0)
                            : static_cast<uint32_t>(star) +
                                  (k ? 0 : 1)); /* (clang: *n$ at '*' or '.') */
            if (ai >= ndata) {
                if (l)
                    format_check_report(
                        &x, "format", l, common::vspan(&sr, 1), {},
                        "'%s' specified field %s is missing "
                        "a matching 'int' argument",
                        k ? ".*" : "*", k ? "precision" : "width");
                return;
            }
            covered[ai >> 6] |= 1ull << (ai & 63);
            t = aty[first - 1 + ai];
            if (!t || (cl = format_check_class(c, t)) == FormatArgument::None)
                return;
            if (tab[0].fix[static_cast<size_t>(cl)] != 0 &&
                tab[0].fix[static_cast<size_t>(cl)] !=
                    255) { /* tab[0]: "d", int */
                std::array<diag::Span, 2> r = {
                    sr, node_range(c, args[first - 1 + ai])};

                uint32_t td = atd[first - 1 + ai];
                std::array<char, 256> tn;

                if (td && type_kind(c, t) != AstTypeKind::Float)
                    snprintf(tn.data(), sizeof(tn), "'%.*s' (aka '%s')",
                             identifier_length(c->syms[td].name),
                             identifier_string(c->syms[td].name), tyname(c, t));
                else
                    snprintf(tn.data(), sizeof(tn), "'%s'",
                             type_kind(c, t) == AstTypeKind::Float
                                 ? "double"
                                 : tyname(c, t));
                if (l)
                    format_check_report(&x, "format", l, r, {},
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
            for (size_t k = 0; k < format_table_linux.size(); k++)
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
                char cc0 = conv == 'C' ? 'c' : conv == 'S' ? 's' : conv;
                bool prec = f.pb != f.pe &&
                            (f.pstar >= 0 ||
                             f.pe > f.pb + 1); /* ('.' alone: not specified) */

                if (f.wb != f.we && cc0 == 'n') {
                    uint32_t l = format_check_location(
                        &x, f.wstar >= 0 ? f.wb + 1 : f.wb);

                    if (l)
                        format_check_report(
                            &x, "format", l, common::vspan(&sr, 1), {},
                            "field width used with 'n' conversion specifier, "
                            "resulting in undefined behavior");
                }
                if (prec && !strchr("diouxXbBaAeEfFgGsDOU", conv)) {
                    uint32_t l = format_check_location(
                        &x,
                        f.pstar >= 0 ? static_cast<uint32_t>(f.pstar) : f.pb);

                    if (l)
                        format_check_report(
                            &x, "format", l, common::vspan(&sr, 1), {},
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
                        !strchr(format_valid_flags[static_cast<size_t>(entry)],
                                cc0)) {
                        uint32_t l = format_check_location(&x, at - 1);

                        if (l)
                            format_check_report(
                                &x, "format", l, common::vspan(&sr, 1), {},
                                "flag '%c' results in undefined behavior with "
                                "'%c' conversion specifier",
                                fl[static_cast<size_t>(entry)], conv);
                    }
                }
                if (f.fspace && f.fplus) {
                    uint32_t l = format_check_location(&x, f.fspace - 1);

                    if (l)
                        format_check_report(
                            &x, "format", l, common::vspan(&sr, 1), {},
                            "flag ' ' is ignored when flag '+' is present");
                }
                if (f.fzero && f.fminus) {
                    uint32_t l = format_check_location(&x, f.fzero - 1);

                    if (l)
                        format_check_report(
                            &x, "format", l, common::vspan(&sr, 1), {},
                            "flag '0' is ignored when flag '-' is present");
                }
            }
            if (row->badlen) {
                uint32_t l = format_check_location(&x, f.lb);
                std::array<char, 4> lm = {0};

                memcpy(lm.data(), x.s + f.lb, ll);
                if (l &&
                    format_check_report(
                        &x, "format", l, common::vspan(&sr, 1), {},
                        "length modifier '%s' results in undefined behavior or "
                        "no effect with '%c' conversion specifier",
                        lm.data(), conv) &&
                    (lm[0] == 'L' || lm[0] == 'q') &&
                    strchr("diouxXbBnDOU", conv)) {
                    diag::Fixit fx = {.b = l, .e = l + 1, .s = "ll", .app = 0};

                    report(c, "note", l, {}, common::vspan(&fx, 1),
                           "did you mean to use 'll'?");
                }
            }
        }
        if (!first)
            continue;
        {
            uint32_t ai = positional ? static_cast<uint32_t>(f.pos)
                                     : static_cast<uint32_t>(argi++);
            uint32_t an = 0, code = 0;
            FormatArgument cl{};
            std::array<diag::Span, 2> r;

            if (ai >= ndata) {
                uint32_t l = format_check_location(&x, f.conv);

                if (!positional && l)
                    format_check_report(
                        &x, "format-insufficient-args", l,
                        common::vspan(&sr, 1), {},
                        "more '%%' conversions than data arguments");
                return;
            }
            covered[ai >> 6] |= 1ull << (ai & 63);
            an = args[first - 1 + ai];
            AstQualifiedType t = aty[first - 1 + ai];
            if (!t || (cl = format_check_class(c, t)) == FormatArgument::None)
                continue;
            code = row->fix[static_cast<size_t>(cl)];
            if (!code)
                continue;
            r[0] = sr, r[1] = node_range(c, an);
            if (code == 255) {
                format_check_report(
                    &x, "format", r[1].b, common::vspan(r.data(), 1), {},
                    "using '%.*s' format specifier, but "
                    "argument has boolean value",
                    static_cast<int>(f.end - f.start), x.s + f.start);
                continue;
            }
            {
                std::array<char, 64> ft;
                diag::Fixit fx{};
                bool en = type_kind(c, t) == AstTypeKind::Enum;

                std::array<char, 8> lcb;
                std::array<char, 256> tn;
                const char *fl{};
                if (code > 1)
                    fl = format_table_fix[code - 1];
                uint32_t td = atd[first - 1 + ai];

                if (td && fl) {
                    /* clang: a typedef's arguments: size_t, ssize_t -> z, [u]intmax_t -> j, ptrdiff_t -> t;
					 * one to a char is an integer (%hhd, not %c) */
                    char nc = fl[strlen(fl) - 1], lm = 0;

                    for (uint32_t q = td; q && !lm; q = c->syms[q].tdef) {
                        auto l = static_cast<size_t>(
                            identifier_length(c->syms[q].name));
                        const char *nm = identifier_string(c->syms[q].name);

                        if ((l == 6 && !memcmp(nm, "size_t", 6)) ||
                            (l == 7 && !memcmp(nm, "ssize_t", 7)))
                            lm = 'z';
                        else if ((l == 8 && !memcmp(nm, "intmax_t", 8)) ||
                                 (l == 9 && !memcmp(nm, "uintmax_t", 9)))
                            lm = 'j';
                        else if (l == 9 && !memcmp(nm, "ptrdiff_t", 9))
                            lm = 't';
                    }
                    if (nc == 'c' && cl <= FormatArgument::Uchar) {
                        snprintf(lcb.data(), sizeof(lcb), "hh%c",
                                 type_is_signed(c, t) ? 'd' : 'u');
                        fl = lcb.data();
                    } else if (lm && strchr("diouxXbB", nc)) {
                        snprintf(lcb.data(), sizeof(lcb), "%c%c", lm, nc);
                        fl = lcb.data();
                    }
                }
                if (td)
                    snprintf(tn.data(), sizeof(tn), "'%.*s' (aka '%s')",
                             identifier_length(c->syms[td].name),
                             identifier_string(c->syms[td].name), tyname(c, t));
                else
                    snprintf(tn.data(), sizeof(tn), "'%s'",
                             en ? tyname(c, type_at(c, t)->base)
                                : tyname(c, t));
                if (code > 1) {
                    format_check_fix_text(
                        &x, &f, fl,
                        cl >= FormatArgument::PointerChar &&
                            cl <= FormatArgument::PointerUnsignedChar,
                        ft.data(), sizeof(ft));
                    fx = VCC_LITERAL(diag::Fixit, sr.b, sr.e, ft.data(), 0);
                }
                const char *selected_4 = en && !td ? "underlying " : "";
                format_check_report(
                    &x, "format", r[1].b, r,
                    common::vspan(&fx, code > 1 ? 1 : 0),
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
                report_warning(c, "format-extra-args", true, {},
                               node_range(c, args[first - 1 + ai]).b,
                               common::vspan(&r, 1), {},
                               "data argument not used by format string");
            else
                format_check_report(&x, "format-extra-args",
                                    node_range(c, args[first - 1 + ai]).b,
                                    common::vspan(&r, 1), {},
                                    "data argument not used by format string");
            return;
        }
}

} // namespace cc

} // extern "C++"
