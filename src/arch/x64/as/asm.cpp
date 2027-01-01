/*
 * x86-64 instructions in AT&T syntax: the parser and the encoder, choosing
 * the encodings LLVM MC chooses (clang -c), so an object is byte-identical
 * with clang's for the same text.  Jumps to labels are variable items the
 * assembler relaxes (as/variable-items.cpp: as_variable_item_branch_add).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/bytes.h"
#include "common/fail.h"

module as;

import :internal;
import :x64;

extern "C++" {

namespace as
{

/* ---------------------------------------------------------------- operands */

/* The first eight GPRs have a two-letter word name, reused by the
 * 32/64-bit forms. Their byte names are AL..BH and SPL..DIL. */
static int x64_legacy_gpr(const char *b, size_t n, as::XOp *o)
{
    if (n < 2 || n > 3)
        return -1;
    int size = 2;
    if (n == 3 && (*b == 'r' || *b == 'e')) {
        if (*b++ == 'r') {
            size = 8;
        } else {
            size = 4;
        }
    } else if (n == 3) {
        if (b[2] != 'l')
            return -1;
        size = 1;
    }
    unsigned reg = 0;
    switch (b[0]) {
    case 'a':
        reg = 0;
        break;
    case 'c':
        reg = 1;
        break;
    case 'd': {
        if (b[1] == 'i') {
            reg = 7;
        } else {
            reg = 2;
        }
    } break;
    case 'b': {
        if (b[1] == 'p') {
            reg = 5;
        } else {
            reg = 3;
        }
    } break;
    case 's': {
        if (b[1] == 'i') {
            reg = 6;
        } else {
            reg = 4;
        }
    } break;
    default:
        return -1;
    }
    if (reg < 4) {
        if (n == 2 && (b[1] == 'h' || b[1] == 'l')) {
            size = 1;
            if (b[1] == 'h') {
                reg += 4;
                o->hi8 = 1;
            }
        } else if (b[1] != 'x' || size == 1)
            return -1;
    } else {
        int selected = 0;
        if (reg < 6) {
            selected = 'p';
        } else {
            selected = 'i';
        }
        if (b[1] != selected)
            return -1;
        o->needrex = size == 1;
    }
    o->reg = static_cast<uint8_t>(reg);
    o->size = static_cast<uint8_t>(size);
    return 0;
}

int x64_regname(const char *s, size_t n, as::XOp *o)
{
    std::array<char, 16> b;

    if (n >= sizeof b)
        return -1;
    for (size_t i = 0; i < n; i++)
        b[i] = static_cast<char>(
            as::char_to_lower(static_cast<unsigned char>(s[i])));
    b[n] = 0;
    o->cls = as::XrGpr;
    o->hi8 = 0;
    o->needrex = 0;
    if (!x64_legacy_gpr(b.data(), n, o))
        return 0;
    if (b[0] == 'r' && as::char_is_digit(static_cast<unsigned char>(b[1]))) {
        int r = atoi(b.data() + 1);
        const char *t = b.data() + 1;

        while (as::char_is_digit(static_cast<unsigned char>(*t)))
            t++;
        if (r < 8 || r > 15)
            return -1;
        o->reg = static_cast<uint8_t>(r);
        if (!*t) {
            o->size = 8;
        } else if (!strcmp(t, "d")) {
            o->size = 4;
        } else if (!strcmp(t, "w")) {
            o->size = 2;
        } else if (!strcmp(t, "b")) {
            o->size = 1;
        } else {
            o->size = 0;
        }
        if (o->size) {
            return 0;
        }
        return -1;
    }
    if (n == 3 && b[0] == 'm' && b[1] == 'm' && b[2] >= '0' && b[2] <= '7') {
        o->cls = as::XrMm, o->reg = static_cast<uint8_t>(b[2] - '0'),
        o->size = 8;
        return 0;
    }
    if ((!strncmp(b.data(), "xmm", 3) || !strncmp(b.data(), "ymm", 3)) &&
        as::char_is_digit(static_cast<unsigned char>(b[3]))) {
        int r = atoi(b.data() + 3);

        if (r > 31)
            return -1;
        o->cls = as::XrXmm, o->reg = static_cast<uint8_t>(r),
        o->size = b[0] == 'y' ? 32 : 16;
        return 0;
    }
    if (n == 4 && !strncmp(b.data(), "tmm", 3) && b[3] >= '0' && b[3] <= '7') {
        o->cls = as::XrTile, o->reg = static_cast<uint8_t>(b[3] - '0');
        o->size = 0;
        return 0;
    }
    if (b[0] == 'k' && b[1] >= '0' && b[1] <= '7' && !b[2]) {
        o->cls = as::XrMask, o->reg = static_cast<uint8_t>(b[1] - '0'),
        o->size = 8;
        return 0;
    }
    if (!strncmp(b.data(), "zmm", 3) &&
        as::char_is_digit(static_cast<unsigned char>(b[3]))) {
        char *end = nullptr;
        long r = strtol(b.data() + 3, &end, 10);
        if (*end || r > 31)
            return -1;
        o->cls = as::XrZmm, o->reg = static_cast<uint8_t>(r), o->size = 64;
        return 0;
    }
    if (!strcmp(b.data(), "rip")) {
        o->cls = as::XrRip;
        return 0;
    }
    if ((!strncmp(b.data(), "cr", 2) || !strncmp(b.data(), "db", 2) ||
         !strncmp(b.data(), "dr", 2)) &&
        as::char_is_digit(static_cast<unsigned char>(b[2]))) {
        int r = atoi(b.data() + 2);
        const char *t = b.data() + 2;

        while (as::char_is_digit(static_cast<unsigned char>(*t)))
            t++;
        if (r > 15 || *t)
            return -1;
        o->cls = b[0] == 'c' ? as::XrCr : as::XrDr,
        o->reg = static_cast<uint8_t>(r), o->size = 8;
        return 0;
    }
    if (!strcmp(b.data(), "fs")) {
        o->cls = as::XrSeg, o->reg = 0x64;
        return 0;
    }
    if (!strcmp(b.data(), "es")) {
        o->cls = as::XrSeg, o->reg = 0x26;
        return 0;
    }
    if (!strcmp(b.data(), "ds")) {
        o->cls = as::XrSeg, o->reg = 0x3e;
        return 0;
    }
    if (!strcmp(b.data(), "cs")) {
        o->cls = as::XrSeg, o->reg = 0x2e;
        return 0;
    }
    if (!strcmp(b.data(), "ss")) {
        o->cls = as::XrSeg, o->reg = 0x36;
        return 0;
    }
    if (!strcmp(b.data(), "gs")) {
        o->cls = as::XrSeg, o->reg = 0x65;
        return 0;
    }
    if (!strcmp(b.data(), "st")) {
        o->cls = as::XrSt, o->reg = 0;
        return 0;
    }
    return -1;
}

/* one decoration's text, between its braces: a writemask k1..k7 (with % in
   AT&T syntax), z (zeroing) or 1toN (an embedded broadcast of N elements) */
static int x64_decoration(as::Context *a, const char *p, const char *e,
                          as::XOp *o)
{
    p = as::whitespace_skip(p, e);
    while (e > p && (e[-1] == ' ' || e[-1] == '\t'))
        e--;
    if (e - p == 1 && *p == 'z') {
        if (o->kind != as::XkReg)
            return as::error_report(a, "invalid writemask");
        o->zero = 1;
        return 0;
    }
    if (e - p > 3 && !memcmp(p, "1to", 3)) {
        int lanes = 0;

        for (const char *q = p + 3; q < e; q++) {
            if (!as::char_is_digit(static_cast<unsigned char>(*q)) ||
                lanes > 64)
                return as::error_report(a, "invalid broadcast");
            lanes = lanes * 10 + (*q - '0');
        }
        if ((lanes != 2 && lanes != 4 && lanes != 8 && lanes != 16) ||
            (o->kind != as::XkMem && o->kind != as::XkExpr) || o->broadcast)
            return as::error_report(a, "invalid broadcast");
        o->broadcast = static_cast<uint8_t>(lanes);
        return 0;
    }
    as::XOp k = {};

    if (p < e && *p == '%' && !a->x64_intel_syntax)
        p++;
    else if (!a->x64_intel_syntax)
        return as::error_report(a, "invalid writemask");
    if (o->kind == as::XkImm ||
        (o->kind == as::XkReg && o->cls != as::XrZmm && o->cls != as::XrXmm &&
         o->cls != as::XrMask) ||
        p == e || as::x64_regname(p, static_cast<size_t>(e - p), &k) ||
        k.cls != as::XrMask || !k.reg || o->mask)
        return as::error_report(a, "invalid writemask");
    o->mask = k.reg;
    return 0;
}

const char *x64_decorations_start(const char *p, const char *e)
{
    while (e > p && (e[-1] == ' ' || e[-1] == '\t'))
        e--;
    const char *first = e;

    while (first > p && first[-1] == '}') {
        const char *open = first - 1;

        while (open > p && *open != '{')
            open--;
        if (*open != '{')
            break;
        first = open;
        while (first > p && (first[-1] == ' ' || first[-1] == '\t'))
            first--;
    }
    return first;
}

int x64_decorations(as::Context *a, const char *p, const char *e, as::XOp *o)
{
    /* left to right, so that {k1} is read before {z} */
    for (p = as::whitespace_skip(p, e); p < e; p = as::whitespace_skip(p, e)) {
        const char *close = p;

        while (close < e && *close != '}')
            close++;
        if (*p != '{' || close == e)
            return as::error_report(a, "invalid writemask");
        if (x64_decoration(a, p + 1, close, o))
            return -1;
        p = close + 1;
    }
    if (o->zero && !o->mask)
        return as::error_report(a, "invalid writemask");
    return 0;
}

/* a register at p (after %): its name's end */
const char *x64_reg(as::Context *a, const char *p, const char *e, as::XOp *o)
{
    const char *q = p;

    while (q < e && (as::char_is_identifier(static_cast<unsigned char>(*q)) ||
                     as::char_is_digit(static_cast<unsigned char>(*q))))
        q++;
    if (q == p || as::x64_regname(p, static_cast<size_t>(q - p), o)) {
        as::error_report(a, "invalid register name");
        return nullptr;
    }
    if (o->cls == as::XrSt) {
        const char *r = as::whitespace_skip(q, e);

        if (r < e && *r == '(') {
            r = as::whitespace_skip(r + 1, e);
            if (r >= e || *r < '0' || *r > '7') {
                as::error_report(a, "invalid st register");
                return nullptr;
            }
            o->reg = static_cast<uint8_t>(*r++ - '0');
            r = as::whitespace_skip(r, e);
            if (r >= e || *r != ')') {
                as::error_report(a, "invalid st register");
                return nullptr;
            }
            q = r + 1;
        }
    }
    return q;
}

/* an expression with an optional @MOD: [p, e) up to a top-level ( or , */
int x64_expr(as::Context *a, const char **pp, const char *e, as::Value *v,
             uint8_t *mod)
{
    const char *p = *pp, *q = p, *at = nullptr;
    int depth = 0;

    *mod = as::XmNone;
    /* the expression's extent: a '(' that starts a base/index list ends it */
    while (q < e) {
        if (*q == '"') {
            q++;
            while (q < e && *q != '"')
                q++;
        } else if (*q == '(') {
            const char *r = as::whitespace_skip(q + 1, e);

            if (depth == 0 && (r >= e || *r == '%' || *r == ','))
                break;
            depth++;
        } else if (*q == ')') {
            depth--;
        } else if (*q == ',' && depth == 0) {
            break;
        } else if (*q == '@' && depth == 0 && !at &&
                   (!as::names_have_at(a) || as::at_is_specifier(q + 1, e))) {
            at = q;
        }
        q++;
    }
    if (at) {
        struct Mod {
            const char *n;
            uint8_t m;
        };
        static const auto mods = std::to_array<Mod>({
            {.n = "plt", .m = as::XmPlt},
            {.n = "gotpcrel", .m = as::XmGotpcrel},
            {.n = "tpoff", .m = as::XmTpoff},
            {.n = "gottpoff", .m = as::XmGottpoff},
            {.n = "tlsgd", .m = as::XmTlsgd},
            {.n = "tlsld", .m = as::XmTlsld},
            {.n = "dtpoff", .m = as::XmDtpoff},
            {.n = "gotoff", .m = as::XmGotoff},
            {.n = "got", .m = as::XmGot},
            {.n = "imgrel", .m = as::XmImgrel},
            {.n = "secrel32", .m = as::XmSecrel},
        });
        const char *m = at + 1, *me = m;
        const char *x = p;

        while (me < q &&
               as::char_is_identifier(static_cast<unsigned char>(*me)))
            me++;
        /* (MC's variant names are case-insensitive: sym@tpoff as GCC's
           inline asm writes it, sym@TPOFF) */
        for (auto entry : mods)
            if (as::text_equals_ignore_case(m, static_cast<size_t>(me - m),
                                            entry.n))
                *mod = entry.m;
        if (*mod == as::XmNone ||
            ((*mod == as::XmImgrel || *mod == as::XmSecrel) &&
             a->object->format != obj::ObjCoff))
            return as::error_report(a, "invalid variant '%.*s'",
                                    static_cast<int>(me - m), m);
        if (as::expression_value_parse(a, &x, at, v))
            return -1;
        /* sym@MOD+k */
        if (as::whitespace_skip(me, q) < q) {
            int64_t k = 0;
            const char *y = me;

            if (as::expression_absolute_parse(a, &y, q, &k))
                return -1;
            v->c += k;
        }
        *pp = q;
        return 0;
    }
    if (as::expression_value_parse(a, &p, q, v))
        return -1;
    *pp = p;
    return 0;
}

static int x64_operand(as::Context *a, const char **pp, const char *e,
                       as::XOp *o)
{
    const char *p = as::whitespace_skip(*pp, e);

    memset(o, 0, sizeof *o);
    o->base = o->index = -1;
    if (p < e && *p == '*') {
        o->star = 1;
        p = as::whitespace_skip(p + 1, e);
    }
    if (p < e && *p == '$') {
        o->kind = as::XkImm;
        p++;
        if (x64_expr(a, &p, e, &o->v, &o->mod))
            return -1;
        o->hasv = 1;
        *pp = p;
        return 0;
    }
    if (p < e && *p == '%') {
        as::XOp r = {.kind = 0};
        const char *q = x64_reg(a, p + 1, e, &r);

        if (!q)
            return -1;
        if (r.cls == as::XrSeg && as::whitespace_skip(q, e) < e &&
            *as::whitespace_skip(q, e) == ':') {
            o->seg = r.reg;
            p = as::whitespace_skip(as::whitespace_skip(q, e) + 1, e);
            goto mem;
        }
        {
            int star = o->star;

            *o = r;
            o->star = static_cast<uint8_t>(star);
        }
        o->kind = as::XkReg;
        o->base = o->index = -1;
        *pp = q;
        return 0;
    }
mem:
    /* a displacement may start with a parenthesis: (2f)(%rip), (a+b)*4(%rax) */
    if (p < e && (*p != '(' || (as::whitespace_skip(p + 1, e) < e &&
                                *as::whitespace_skip(p + 1, e) != '%' &&
                                *as::whitespace_skip(p + 1, e) != ','))) {
        if (x64_expr(a, &p, e, &o->v, &o->mod))
            return -1;
        o->hasv = 1;
    }
    p = as::whitespace_skip(p, e);
    if (p < e && *p == '(') {
        as::XOp r = {};

        o->kind = as::XkMem;
        p = as::whitespace_skip(p + 1, e);
        if (p < e && *p == '%') {
            const char *q = x64_reg(a, p + 1, e, &r);

            if (!q)
                return -1;
            if (r.cls == as::XrGpr && r.size == 2 && r.reg == 2 && !o->hasv &&
                as::whitespace_skip(q, e) < e &&
                *as::whitespace_skip(q, e) == ')') {
                /* in/out (%dx): the port register */
                *o = r;
                o->kind = as::XkReg, o->base = o->index = -1;
                o->port = true;
                *pp = as::whitespace_skip(q, e) + 1;
                return 0;
            }
            int8_t selected = 0;
            if (r.cls == as::XrRip) {
                selected = 16;
            } else {
                selected = static_cast<int8_t>(r.reg);
            }
            o->base = selected;
            o->addr32 = r.cls == as::XrGpr && r.size == 4;
            if (r.cls != as::XrRip &&
                (r.cls != as::XrGpr || (r.size != 8 && r.size != 4)))
                return as::error_report(a, "invalid base register");
            p = as::whitespace_skip(q, e);
        }
        if (p < e && *p == ',') {
            p = as::whitespace_skip(p + 1, e);
            if (p < e && *p == '%') {
                const char *q = x64_reg(a, p + 1, e, &r);

                if (!q)
                    return -1;
                if (r.cls == as::XrXmm || r.cls == as::XrZmm) {
                    /* a vector index: the gathers' VSIB */
                    o->vsib = r.size;
                    o->index = static_cast<int8_t>(r.reg);
                    p = as::whitespace_skip(q, e);
                } else {
                    if (r.cls != as::XrGpr || (r.size != 8 && r.size != 4) ||
                        r.reg == 4 ||
                        (o->base >= 0 && (r.size == 4) != o->addr32))
                        return as::error_report(a, "invalid index register");
                    o->addr32 = r.size == 4;
                    o->index = static_cast<int8_t>(r.reg);
                }
                p = as::whitespace_skip(q, e);
            }
            o->scale = 1;
            if (p < e && *p == ',') {
                int64_t s = 0;

                p = as::whitespace_skip(p + 1, e);
                if (as::expression_absolute_parse(a, &p, e, &s))
                    return -1;
                if (s != 1 && s != 2 && s != 4 && s != 8)
                    return as::error_report(
                        a, "scale factor in address must be 1, 2, 4 or 8");
                o->scale = static_cast<uint8_t>(s);
                p = as::whitespace_skip(p, e);
            }
        }
        if (p >= e || *p != ')')
            return as::error_report(a, "unexpected token in memory operand");
        p++;
    } else {
        if (o->seg) {
            o->kind = as::XkMem;
        } else {
            o->kind = as::XkExpr;
        } /* a bare expression: a branch target or an absolute address */
    }
    *pp = p;
    return 0;
}

/* ---------------------------------------------------------------- encoding */

/* The immediate and displacement widths accepted by the instruction forms. */
static void x64_field_store(uint8_t *dst, uint64_t value, int width)
{
    switch (width) {
    case 1:
        *dst = static_cast<uint8_t>(value);
        break;
    case 2:
        common::vbytes_store_u16(dst, static_cast<uint16_t>(value));
        break;
    case 4:
        common::vbytes_store_u32(dst, static_cast<uint32_t>(value));
        break;
    case 8:
        common::vbytes_store_u64(dst, value);
        break;
    default:
        VBUG("unhandled operand size");
    }
}

int fits8(int64_t v)
{
    return v >= -128 && v <= 127;
}
int fits32(int64_t v)
{
    return v >= INT32_MIN && v <= INT32_MAX;
}

/* whether an immediate is one its field holds: a byte of a wider operation is
 * written signed or unsigned, 4 bytes of a 64-bit one are sign-extended.  An
 * operation's own size takes any value (x64_imm cuts it there), as MC. */
static bool x64_immediate_fits(const as::Context *a, const as::XForm *f)
{
    if (f->isz == 1 && a->x64_operand_size != 1)
        return f->imm >= -128 && f->imm <= 255;
    if (f->isz == 4 && a->x64_operand_size != 4)
        return as::fits32(f->imm);
    return true;
}

/* a constant Val (no symbol): its value */
int isconst(as::Context *a, as::Value *v, int64_t *c)
{
    as::value_fold(a, v);
    if (v->add || v->sub)
        return 0;
    *c = v->c;
    return 1;
}

/* the relocation type of a displacement or immediate with modifier mod */
int x64_rtype(int mod, int pcrel, int size, int sgn, int rexw, int gotx)
{
    switch (mod) {
    case as::XmPlt:
        return RX8664Plt32;
    case as::XmGotpcrel: {
        if (gotx == 2) {
            if (rexw) {
                return RX8664RexGotpcrelx;
            }
            return RX8664Gotpcrelx;
        }
        return RX8664Gotpcrel;
    }
    case as::XmTpoff: {
        if (size == 8) {
            return RX8664Tpoff64;
        }
        return RX8664Tpoff32;
    }
    case as::XmGottpoff:
        return RX8664Gottpoff;
    case as::XmTlsgd:
        return RX8664Tlsgd;
    case as::XmTlsld:
        return RX8664Tlsld;
    case as::XmDtpoff: {
        if (size == 8) {
            return RX8664Dtpoff64;
        }
        return RX8664Dtpoff32;
    }
    case as::XmGotoff:
        return RX8664Gotoff64;
    case as::XmGot:
        return RX8664Got32;
    case as::XmImgrel:
    case as::
        XmSecrel: /* COFF: a 4-byte field (rip-relative: REL32; an 8-byte one: ADDR64, MC) */
        if (pcrel)
            return RX8664Pc32;
        if (size == 4) {
            if (mod == as::XmImgrel) {
                return RVccCoffImgrel32;
            }
            return RVccCoffSecrel32;
        }
        if (size == 8) {
            return RX866464;
        }
        if (size == 2) {
            return RX866416;
        }
        return RX86648;
    }
    if (pcrel) {
        if (size == 8) {
            return RX8664Pc64;
        }
        if (size == 2) {
            return RX8664Pc16;
        }
        if (size == 1) {
            return RX8664Pc8;
        }
        return RX8664Pc32;
    }
    if (size == 8) {
        return RX866464;
    }
    if (size == 2) {
        return RX866416;
    }
    if (size == 1) {
        return RX86648;
    }
    if (sgn) {
        return RX866432s;
    }
    return RX866432;
}

/* whether the two sources of the 0f-map VEX instruction f may trade places,
 * as LLVM takes them (integer and bit operations, and the packed float ones
 * but min, max and and-not) */
static bool x64_vex_commutes(const as::XForm *f)
{
    static const auto integer = std::to_array<const uint8_t>(
        {0x74, 0x75, 0x76, 0xd4, 0xd5, 0xda, 0xdb, 0xdc, 0xdd,
         0xde, 0xe0, 0xe3, 0xe4, 0xe5, 0xea, 0xeb, 0xec, 0xed,
         0xee, 0xef, 0xf4, 0xf5, 0xf6, 0xfc, 0xfd, 0xfe});
    static const auto floats =
        std::to_array<const uint8_t>({0x54, 0x56, 0x57, 0x58, 0x59, 0xc2});
    bool p66 = f->opsz16 || f->rep == 0x66;
    bool scalar = f->rep == 0xf3 || f->rep == 0xf2;
    uint8_t opcode = f->op[1];

    if (p66)
        for (uint8_t o : integer)
            if (o == opcode)
                return true;
    if (scalar)
        return false;
    /* a compare commutes when its predicate does: eq, unord, neq, ord */
    if (opcode == 0xc2 && (f->imm & 3) != 0 && (f->imm & 3) != 3)
        return false;
    for (uint8_t o : floats)
        if (o == opcode)
            return true;
    return false;
}

int x64_emit(as::Context *a, as::XForm *f)
{
    as::XForm derived{};

    if (a->x64_vex_derived) {
        derived = *f;
        derived.vex = 1;
        derived.vl = a->x64_vex_derived_256;
        derived.vvvv = a->x64_vex_derived - 1;
        if (derived.rep == 0x66)
            derived.rep = 0, derived.opsz16 = 1;
        f = &derived;
    }
    /* as LLVM MC: a register above 7 in r/m needs the three-byte prefix, so
     * where the instruction allows it the register goes elsewhere */
    as::XForm shorter{};
    as::XOp swapped{};
    std::array<uint8_t, 2> reversed = {0x0f, 0};

    if (f->vex && !f->tuple && f->nop == 2 && !f->w && f->rm &&
        f->rm->kind == as::XkReg && f->rm->reg >= 8) {
        uint8_t opcode = f->op[1];
        bool move = (opcode == 0x10 && (f->rep == 0xf3 || f->rep == 0xf2)) ||
                    (opcode == 0x7e && f->rep == 0xf3);
        bool commutes = f->vvvv < 8 && x64_vex_commutes(f);

        if (commutes || (move && f->reg < 8)) {
            shorter = *f;
            swapped = *f->rm;
            if (commutes) {
                swapped.reg = static_cast<uint8_t>(f->vvvv);
                shorter.vvvv = f->rm->reg;
            } else { /* the store direction of the same move */
                swapped.reg = static_cast<uint8_t>(f->reg);
                shorter.reg = f->rm->reg;
                reversed[1] = 0x11;
                if (opcode == 0x7e) {
                    reversed[1] = 0xd6;
                    shorter.rep = 0;
                    shorter.opsz16 = 1;
                }
                shorter.op = reversed.data();
            }
            shorter.rm = &swapped;
            f = &shorter;
        }
    }

    std::array<uint8_t, 24> bytes;
    const as::XOp *rm = f->rm;
    if (rm && rm->kind == as::XkImm)
        return as::x64_operands_refused(a);
    int rex = 0x40 | (f->w ? 8 : 0) | (f->reg & 8 ? 4 : 0) |
              (f->oreg && (f->oreg - 1) & 8 ? 1 : 0);
    int seg = 0;
    if (f->isz && !f->immsym && !x64_immediate_fits(a, f))
        return as::error_report(a, "invalid operand for instruction");
    if (rm && rm->kind != as::XkReg) {
        seg = static_cast<int>(rm->seg);
    } else {
        seg = f->segment;
    }
    uint8_t modrm = 0, sib = 0;
    int dispsz = 0, ripfix = 0;
    int64_t disp = 0;
    as::Value dv{};
    int dsym = 0;

    if (rm && rm->kind == as::XkReg) {
        if (rm->reg & 8)
            rex |= 1;
        modrm = static_cast<uint8_t>(0xc0 | (f->reg & 7) << 3 | (rm->reg & 7));
    } else if (rm) {
        int base = rm->base, index = rm->index;

        if (rm->hasv) {
            if (rm->v.add || rm->v.sub) {
                dv = rm->v;
                dsym = !as::isconst(a, &dv, &disp);
            } else {
                disp = rm->v.c;
            }
        }
        /* (a 32-bit address wraps; an absolute one is taken at 32 bits, MC) */
        if (!rm->addr32 && (base >= 0 || index >= 0) && !as::fits32(disp))
            return as::error_report(a,
                                    "displacement %lld is not within "
                                    "[-2147483648, 2147483647]",
                                    static_cast<long long>(disp));
        if (base == 16) { /* rip-relative */
            modrm = static_cast<uint8_t>((f->reg & 7) << 3 | 5);
            dispsz = 4, ripfix = 1;
        } else if (base < 0 &&
                   index < 0) { /* absolute: SIB with no base, no index */
            modrm = static_cast<uint8_t>((f->reg & 7) << 3 | 4);
            sib = 0x25;
            dispsz = 4;
        } else {
            int md = 0;

            if (base >= 0 && base & 8)
                rex |= 1;
            if (index >= 0 && index & 8)
                rex |= 2;
            int64_t disp8 = disp;
            if (f->tuple) {
                /* EVEX disp8 is in units of the memory tuple. */
                if (disp % f->tuple) {
                    disp8 = 128;
                } else {
                    disp8 = disp / f->tuple;
                }
            }
            if (!dsym && (base < 0 || (disp == 0 && (base & 7) != 5))) {
                md = 0;
            } else if (!dsym && as::fits8(disp8)) {
                md = 1;
            } else {
                md = 2;
            }
            if (md == 1)
                disp = disp8;
            if (base < 0) {
                /* no base: SIB base 101 with mod 00 means disp32 */
                modrm = static_cast<uint8_t>((f->reg & 7) << 3 | 4);
                sib = static_cast<uint8_t>((rm->scale == 8   ? 3
                                            : rm->scale == 4 ? 2
                                            : rm->scale == 2 ? 1
                                                             : 0)
                                               << 6 |
                                           (index & 7) << 3 | 5);
                dispsz = 4;
            } else if (index >= 0 || (base & 7) == 4 || f->needs_sib) {
                int sc = 0;
                if (index >= 0) {
                    sc = static_cast<int>(rm->scale);
                } else {
                    sc = 1;
                }

                modrm = static_cast<uint8_t>(md << 6 | (f->reg & 7) << 3 | 4);
                sib = static_cast<uint8_t>((sc == 8   ? 3
                                            : sc == 4 ? 2
                                            : sc == 2 ? 1
                                                      : 0)
                                               << 6 |
                                           (index >= 0 ? index & 7 : 4) << 3 |
                                           (base & 7));
                if (md == 1) {
                    dispsz = 1;
                } else if (md == 2) {
                    dispsz = 4;
                } else {
                    dispsz = 0;
                }
            } else {
                modrm = static_cast<uint8_t>(md << 6 | (f->reg & 7) << 3 |
                                             (base & 7));
                if (md == 1) {
                    dispsz = 1;
                } else if (md == 2) {
                    dispsz = 4;
                } else {
                    dispsz = 0;
                }
            }
        }
    }
    /* Most instructions fit in the current chunk. Encode there and commit
	 * only the bytes used. At a chunk boundary grow by the exact length. */
    uint32_t fr = a->fragment_current;
    obj::elf_code(a->object, fr);
    obj::ElfFrag *frag = obj::elf_frag(a->object, fr);
    obj::ElfChunk *chunk = frag->tail;
    uint64_t off = frag->size;
    bool direct = chunk && chunk->cap - chunk->used >= sizeof bytes + 4 + 8;
    uint8_t *p = nullptr;
    if (direct) {
        p = obj::elf_chunk_data(chunk) + chunk->used;
    } else {
        p = bytes.data();
    }
    uint8_t *out = p;
    if (seg)
        *out++ = static_cast<uint8_t>(seg);
    if (rm && rm->kind == as::XkMem && rm->addr32)
        *out++ = 0x67;
    if (f->opsz16 && !f->vex)
        *out++ = 0x66;
    if (a->x64_lock_prefix) {
        *out++ = 0xf0;
        a->x64_lock_prefix = 0;
    }
    if (f->vex) {
        /* VEX: R X B (inverted) and W from REX, mmmmm from the map, pp from the prefix */
        int r = !(rex & 4), x = !(rex & 2), b = !(rex & 1), w = !!(rex & 8);
        int mm = 0;
        if (f->nop == 3) {
            if (f->op[1] == 0x38) {
                mm = 2;
            } else {
                mm = 3;
            }
        } else {
            mm = 1;
        }
        int pp = 0;
        if (f->opsz16) {
            pp = 1;
        } else if (f->rep == 0xf3) {
            pp = 2;
        } else if (f->rep == 0xf2) {
            pp = 3;
        } else {
            pp = 0;
        }
        int tail = (~f->vvvv & 15) << 3 | (f->vl ? 4 : 0) | pp;

        if (f->tuple) {
            /* EVEX.512: register r/m bit 4 uses X; memory uses the SIB index. */
            if (rm->kind == as::XkReg)
                x = !(rm->reg & 16);
            *out++ = 0x62;
            *out++ = static_cast<uint8_t>(r << 7 | x << 6 | b << 5 |
                                          !(f->reg & 16) << 4 | mm);
            *out++ =
                static_cast<uint8_t>(w << 7 | (~f->vvvv & 15) << 3 | 4 | pp);
            int high = f->vvvv & 16;

            if (rm->kind == as::XkMem && rm->vsib)
                high = rm->index & 16; /* the vector index's bit 4 (V') */
            *out++ =
                static_cast<uint8_t>(f->zero << 7 | f->evex_length << 5 |
                                     f->broadcast << 4 | !high << 3 | f->mask);
        } else if (x && b && !w && mm == 1) {
            *out++ = 0xc5;
            *out++ = static_cast<uint8_t>(r << 7 | tail);
        } else {
            *out++ = 0xc4;
            *out++ = static_cast<uint8_t>(r << 7 | x << 6 | b << 5 | mm);
            *out++ = static_cast<uint8_t>(w << 7 | tail);
        }
        *out++ = f->op[f->nop - 1];
    } else {
        if (f->rep)
            *out++ = static_cast<uint8_t>(f->rep);
        /* with a REX prefix the encodings of ah..bh mean spl..dil */
        /* (this instruction's only: the code generator encodes the next one
           without setting it) */
        const int high_byte = std::exchange(a->x64_high_byte, 0);
        if (high_byte && (rex != 0x40 || f->rex8)) {
            static std::array<const char *const, 4> names = {"ah", "ch", "dh",
                                                             "bh"};
            return as::error_report(a,
                                    "can't encode '%s' in an instruction "
                                    "requiring a REX prefix",
                                    names[static_cast<size_t>(high_byte - 4)]);
        }
        if (rex != 0x40 || f->rex8)
            *out++ = static_cast<uint8_t>(rex);
        for (auto entry : common::vspan(f->op, f->nop))
            *out++ = entry;
        if (f->oreg)
            out[-1] += (f->oreg - 1) & 7;
    }
    if (rm) {
        *out++ = modrm;
        if ((modrm & 0xc0) != 0xc0 && (modrm & 7) == 4)
            *out++ = sib;
    }

    /* All lengths are now known. Write the displacement and immediate straight
	 * into the fragment, at the same offsets used by the relocations. */
    auto head = static_cast<size_t>(out - p);
    size_t length =
        head + static_cast<size_t>(dispsz) + static_cast<size_t>(f->isz);
    if (direct) {
        chunk->used += static_cast<uint32_t>(length);
        frag->size += length;
    } else {
        p = obj::elf_grow(a->object, fr, length);
        memcpy(p, bytes.data(), head);
    }
    if (dispsz) {
        uint64_t value = 0;
        if (dsym) {
            value = 0;
        } else {
            value = static_cast<uint64_t>(disp);
        }
        x64_field_store(p + head, value, dispsz);
        if (dsym) {
            int relaxes = f->gotx;

            /* sym@GOTPCREL+4 reads beside the GOT entry, and without %rip it is
               no address of one: no relaxation */
            if (dv.c || !ripfix)
                relaxes = 0;
            int type = as::x64_rtype(rm->mod, ripfix, 4, 1, f->w, relaxes);
            if (ripfix)
                dv.c = static_cast<int64_t>(static_cast<uint64_t>(dv.c) -
                                            static_cast<uint64_t>(4 + f->isz));
            obj::elf_fixup_value(a->object, fr, off + head, p + head,
                                 static_cast<uint32_t>(type), &dv);
        }
    }
    if (f->isz) {
        size_t at = head + static_cast<size_t>(dispsz);
        uint64_t value_2 = 0;
        if (f->immsym) {
            value_2 = 0;
        } else {
            value_2 = static_cast<uint64_t>(f->imm);
        }
        x64_field_store(p + at, value_2, f->isz);
        if (f->immsym) {
            int type = as::x64_rtype(f->immmod, 0, f->isz, f->immsgn, f->w, 0);
            obj::elf_fixup_value(a->object, fr, off + at, p + at,
                                 static_cast<uint32_t>(type), &f->immv);
        }
    }
    return 0;
}

/* raw bytes (no operands) */
int x64_raw(as::Context *a, const uint8_t *b, int n)
{
    uint32_t fr = a->fragment_current;

    obj::elf_code(a->object, fr);
    memcpy(obj::elf_grow(a->object, fr, static_cast<size_t>(n)), b,
           static_cast<size_t>(n));
    return 0;
}

/* ---------------------------------------------------------------- mnemonics */

static constexpr std::array<std::array<const char *, 3>, 16> ccn = {
    {{"o"},
     {"no"},
     {"b", "c", "nae"},
     {"ae", "nb", "nc"},
     {"e", "z"},
     {"ne", "nz"},
     {"be", "na"},
     {"a", "nbe"},
     {"s"},
     {"ns"},
     {"p", "pe"},
     {"np", "po"},
     {"l", "nge"},
     {"ge", "nl"},
     {"le", "ng"},
     {"g", "nle"}}};

/* the condition a suffix names, -1 for none */
int x64_cc(const char *s)
{
    for (int i = 0; i < 16; i++)
        for (int k = 0;
             k < 3 && ccn[static_cast<size_t>(i)][static_cast<size_t>(k)]; k++)
            if (!strcmp(s, ccn[static_cast<size_t>(i)][static_cast<size_t>(k)]))
                return i;
    return -1;
}

int sfxsize(char c)
{
    if (c == 'b') {
        return 1;
    }
    if (c == 'w') {
        return 2;
    }
    if (c == 'l') {
        return 4;
    }
    if (c == 'q') {
        return 8;
    }
    return 0;
}

/* an operand's size from its register, 0 for none */
int opsize(const as::XOp *o)
{
    if (o->kind == as::XkReg && o->cls == as::XrGpr) {
        return static_cast<int>(o->size);
    }
    return 0;
}

int x64_operands_refused(as::Context *a)
{
    return as::error_report(a, "invalid operand for instruction");
}

bool x64_is_general(const as::XOp *o, int size)
{
    return o->kind == as::XkReg && o->cls == as::XrGpr && o->size == size;
}

bool x64_general_or_memory(as::XOp *o, int size)
{
    if (o->kind == as::XkExpr)
        o->kind = as::XkMem;
    return o->kind == as::XkMem || x64_is_general(o, size);
}

bool x64_is_sse_register(const as::Context *a, const as::XOp *o, int cls)
{
    if (o->kind != as::XkReg || o->cls != cls)
        return false;
    return cls == as::XrMm || o->size == 16 || a->x64_vex_derived;
}

bool x64_sse_or_memory(const as::Context *a, as::XOp *o, int cls)
{
    if (o->kind == as::XkExpr)
        o->kind = as::XkMem;
    return o->kind == as::XkMem || as::x64_is_sse_register(a, o, cls);
}

int x64_imm(as::Context *a, const as::XOp *o, as::XForm *f, int64_t *k)
{
    as::Value v = o->v;

    if (as::isconst(a, &v, k) && !o->mod) {
        if (a->x64_operand_size == 1)
            *k = static_cast<int8_t>(*k);
        else if (a->x64_operand_size == 2)
            *k = static_cast<int16_t>(*k);
        else if (a->x64_operand_size == 4)
            *k = static_cast<int32_t>(*k);
        return 0;
    }
    f->immsym = 1;
    f->immv = o->v;
    f->immmod = o->mod;
    return 1;
}

/* the size of a two-operand instruction: its suffix, else a register operand's */
int x64_size(as::Context *a, int sfx, const as::XOp *s, const as::XOp *d)
{
    int sz = 0;
    if (sfx) {
        sz = sfx;
    } else if (as::opsize(d)) {
        sz = as::opsize(d);
    } else {
        sz = as::opsize(s);
    }

    if (!sz)
        as::error_report(a, "cannot infer the operand size");
    return sz;
}

int rex8(const as::XOp *o)
{
    return o->kind == as::XkReg && o->cls == as::XrGpr && o->size == 1 &&
           o->needrex;
}

/* a mnemonic stem and its size suffix: "addq" -> "add", 8 (tried when the full name is unknown) */
int split_sfx(const char *mn, char *stem, int *sz)
{
    size_t n = strlen(mn);

    if (n < 2 || !as::sfxsize(mn[n - 1]))
        return 0;
    memcpy(stem, mn, n - 1);
    stem[n - 1] = 0;
    *sz = as::sfxsize(mn[n - 1]);
    return 1;
}

int x64_alu(as::Context *a, int n, int sz, as::XOp *o, int nops)
{
    as::XOp *s = &o[0], *d = &o[1];
    int w = sz == 8, p16 = sz == 2, b = sz == 1;

    a->x64_operand_size = sz;
    if (nops != 2)
        return as::error_report(a, "invalid operand count");
    if (s->kind == as::XkImm) {
        int64_t k = 0;
        auto f = as::XForm{.w = w,
                           .opsz16 = p16,
                           .reg = n,
                           .rm = d,
                           .rex8 = as::rex8(d),
                           .immsgn = 1};
        int sym = as::x64_imm(a, s, &f, &k);

        if (!b && !sym && as::fits8(k)) {
            f.op = common::text_bytes("\x83"), f.nop = 1, f.isz = 1, f.imm = k;
        } else if (d->kind == as::XkReg && d->reg == 0 && !d->hi8) {
            /* the accumulator's short form */
            auto g = as::XForm{.w = w,
                               .opsz16 = p16,
                               .nop = 1,
                               .imm = k,
                               .isz = b         ? 1
                                      : sz == 2 ? 2
                                                : 4,
                               .immv = f.immv,
                               .immsym = f.immsym,
                               .immsgn = 1,
                               .immmod = f.immmod};
            auto op = static_cast<uint8_t>(n * 8 + (b ? 4 : 5));

            g.op = &op;
            return as::x64_emit(a, &g);
        } else {
            f.op = b ? common::text_bytes("\x80") : common::text_bytes("\x81"),
            f.nop = 1,
            f.isz = b         ? 1
                    : sz == 2 ? 2
                              : 4,
            f.imm = k;
        }
        return as::x64_emit(a, &f);
    }
    if (s->kind == as::XkReg) {
        auto op = static_cast<uint8_t>(n * 8 + (b ? 0 : 1));

        return as::x64_emit_form(a,
                                 as::XForm{.w = w,
                                           .opsz16 = p16,
                                           .op = &op,
                                           .nop = 1,
                                           .reg = s->reg,
                                           .rm = d,
                                           .rex8 = as::rex8(s) || as::rex8(d)});
    }
    if (d->kind == as::XkReg) {
        auto op = static_cast<uint8_t>(n * 8 + (b ? 2 : 3));

        /* (a load form relaxes GOTPCRELX, MC's list: adc add and cmp or sbb sub xor) */
        return as::x64_emit_form(a, as::XForm{.w = w,
                                              .opsz16 = p16,
                                              .op = &op,
                                              .nop = 1,
                                              .reg = d->reg,
                                              .rm = s,
                                              .rex8 = as::rex8(d),
                                              .gotx = 2});
    }
    return as::error_report(a, "invalid operand for instruction");
}

/* a jump or call to a target expression: jumps relax (as.c), calls are rel32 */
int x64_branch(as::Context *a, int cc, obj::ElfVal target, int mod)
{
    if (cc < 0) {
        uint32_t fr = a->fragment_current;
        uint64_t off = 0;
        uint8_t *p = nullptr;

        obj::elf_code(a->object, fr);
        off = obj::elf_frag(a->object, fr)->size;
        p = obj::elf_grow(a->object, fr, 5);
        p[0] = 0xe8;
        common::vbytes_store_u32(p + 1, 0);
        target.c -= 4;
        obj::elf_fixup(a->object, fr, off + 1, p + 1, RX8664Plt32, target);
        if (mod == as::XmPlt)
            common::object_at<obj::ElfFix>(
                a->object->fixes.base)[a->object->nfix - 1]
                .pad = 1; /* sym@PLT: never resolved in place (MC) */
        return 0;
    }
    return as::variable_item_branch_add(a, cc, target, mod);
}

/* SSE: [prefix] [REX] 0f op ModRM */
int x64_sse(as::Context *a, int pfx, int op, int w, int reg, const as::XOp *rm)
{
    std::array<uint8_t, 2> ops = {0x0f, static_cast<uint8_t>(op)};

    return as::x64_emit_form(a, as::XForm{.w = w,
                                          .opsz16 = pfx == 0x66,
                                          .rep = pfx == 0x66 ? 0 : pfx,
                                          .op = ops.data(),
                                          .nop = 2,
                                          .reg = reg,
                                          .rm = rm});
}

/* x87 with a memory operand: op /digit */
int x64_x87m(as::Context *a, int op, int digit, const as::XOp *m)
{
    auto b = static_cast<uint8_t>(op);

    return as::x64_emit_form(
        a, as::XForm{.op = &b, .nop = 1, .reg = digit, .rm = m});
}

int x64_x87r(as::Context *a, int op, int base, int i)
{
    std::array<uint8_t, 2> b = {static_cast<uint8_t>(op),
                                static_cast<uint8_t>(base + i)};

    return as::x64_raw(a, b.data(), 2);
}

/* whether o is what a string instruction addresses by reg, %rsi (6) or %rdi
 * (7): that register alone, %rdi's in %es */
static bool x64_is_string_memory(const as::XOp *o, int reg)
{
    return o->kind == as::XkMem && o->base == reg && o->index < 0 && !o->hasv &&
           (reg == 6 || !o->seg || o->seg == 0x26);
}

/* a string instruction with its implicit operands written out: the bytes it has
 * without them, behind the prefixes of its addresses; X64Next for operands that
 * are not a string instruction's (movsb is also a sign extension's name) */
static int x64_string_operands(as::Context *a, std::string_view mn,
                               common::VspanRange<const as::XOp> o)
{
    static constexpr int accumulator = 0, source = 6, destination = 7;
    struct String {
        std::string_view name;
        uint8_t opcode;
        std::array<int, 2> operands;
    };
    static constexpr auto strings = std::to_array<String>(
        {{.name = "movs", .opcode = 0xa4, .operands = {source, destination}},
         {.name = "cmps", .opcode = 0xa6, .operands = {destination, source}},
         {.name = "stos",
          .opcode = 0xaa,
          .operands = {accumulator, destination}},
         {.name = "lods", .opcode = 0xac, .operands = {source, accumulator}},
         {.name = "scas",
          .opcode = 0xae,
          .operands = {destination, accumulator}}});

    if (mn.size() != 5)
        return as::X64Next;
    const int size = as::sfxsize(mn[4]);
    for (const String &string : strings) {
        if (!size || !mn.starts_with(string.name))
            continue;
        const as::XOp *memory = nullptr, *segmented = nullptr;
        size_t at = 0;
        bool elsewhere = false;
        for (const int operand : string.operands) {
            if (operand == accumulator) {
                /* (may be left out) */
                if (at < o.size() && o[at].kind == as::XkReg) {
                    if (!as::x64_is_general(&o[at], size) || o[at].reg)
                        return as::x64_operands_refused(a);
                    at++;
                }
                continue;
            }
            if (at >= o.size() || o[at].kind != as::XkMem)
                return as::X64Next;
            if (memory && memory->addr32 != o[at].addr32)
                return as::x64_operands_refused(a);
            elsewhere = elsewhere || !x64_is_string_memory(&o[at], operand);
            memory = &o[at++];
            if (operand == source)
                segmented = memory;
        }
        if (at != o.size())
            return as::X64Next;
        /* another address only gives the segment and the address size, where
         * the accumulator is not written (MC warns) */
        if (elsewhere)
            for (const auto &xop : o)
                if (xop.kind == as::XkReg)
                    return as::x64_operands_refused(a);
        std::array<uint8_t, 4> bytes = {};
        int n = 0;
        /* (%ds is where %rsi points without a prefix) */
        if (segmented && segmented->seg && segmented->seg != 0x3e)
            bytes[static_cast<size_t>(n++)] = segmented->seg;
        if (memory->addr32)
            bytes[static_cast<size_t>(n++)] = 0x67;
        if (size == 2)
            bytes[static_cast<size_t>(n++)] = 0x66;
        if (size == 8)
            bytes[static_cast<size_t>(n++)] = 0x48;
        bytes[static_cast<size_t>(n++)] =
            static_cast<uint8_t>(string.opcode + (size != 1));
        return as::x64_raw(a, bytes.data(), n);
    }
    return as::X64Next;
}

int x64_as_instruction_assemble(as::Context *a, const char *p, const char *e,
                                size_t wn)
{
    std::array<char, 32> mn;
    std::array<as::XOp, 4> o;
    int nops = 0;

    if (wn >= sizeof mn)
        return as::error_report(a, "invalid instruction mnemonic");
    a->x64_operand_size = 0;
    for (size_t i = 0; i < wn; i++)
        mn[i] = static_cast<char>(
            as::char_to_lower(static_cast<unsigned char>(p[i])));
    mn[wn] = 0;
    p = as::whitespace_skip(p + wn, e);
    /* prefixes written as their own word: lock, rep, data16, rex64 */
    if (!strcmp(mn.data(), "lock") || !strcmp(mn.data(), "rep") ||
        !strcmp(mn.data(), "repz") || !strcmp(mn.data(), "repe") ||
        !strcmp(mn.data(), "repnz") || !strcmp(mn.data(), "repne") ||
        !strcmp(mn.data(), "data16") || !strcmp(mn.data(), "rex64") ||
        !strcmp(mn.data(), "cs") || !strcmp(mn.data(), "notrack") ||
        !strcmp(mn.data(), "ds") || !strcmp(mn.data(), "ss") ||
        !strcmp(mn.data(), "es") || !strcmp(mn.data(), "fs") ||
        !strcmp(mn.data(), "gs")) {
        uint8_t b = 0;
        if (!strcmp(mn.data(), "lock")) {
            b = 0xf0;
        } else if (!strcmp(mn.data(), "data16")) {
            b = 0x66;
        } else if (!strcmp(mn.data(), "rex64")) {
            b = 0x48;
        } else if (!strcmp(mn.data(), "cs")) {
            b = 0x2e;
        } else if (!strcmp(mn.data(), "notrack") || !strcmp(mn.data(), "ds")) {
            b = 0x3e;
        } else if (!strcmp(mn.data(), "ss")) {
            b = 0x36;
        } else if (!strcmp(mn.data(), "es")) {
            b = 0x26;
        } else if (!strcmp(mn.data(), "fs")) {
            b = 0x64;
        } else if (!strcmp(mn.data(), "gs")) {
            b = 0x65;
        } else if (mn[3] == 'n') {
            b = 0xf2;
        } else {
            b = 0xf3;
        }

        if (p < e && b == 0xf0) {
            const char *q = p;
            int r = 0;

            while (q < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*q)))
                q++;
            a->x64_lock_prefix = 1;
            r = as::x64_as_instruction_assemble(a, p, e,
                                                static_cast<size_t>(q - p));
            if (a->x64_lock_prefix) { /* (an instruction without x64_emit: the prefix first) */
                a->x64_lock_prefix = 0;
            }
            return r;
        }
        if (as::x64_raw(a, &b, 1))
            return -1;
        if (p < e) {
            const char *q = p;

            while (q < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*q)))
                q++;
            return as::x64_as_instruction_assemble(a, p, e,
                                                   static_cast<size_t>(q - p));
        }
        return 0;
    }
    if (!a->register_aliases.empty()) {
        /* register aliases (name = %reg) written out as their registers */
        static thread_local std::array<char, 4096> rb;
        size_t n = 0;
        int sub = 0;

        for (const char *q = p; q < e && n < sizeof rb - 16;) {
            if (as::char_is_identifier_start(static_cast<unsigned char>(*q)) &&
                (q == p ||
                 (!as::char_is_identifier(static_cast<unsigned char>(q[-1])) &&
                  q[-1] != '%' && q[-1] != '$' && q[-1] != '.'))) {
                const char *t = q;
                const char *rn = nullptr;

                while (t < e &&
                       as::char_is_identifier(static_cast<unsigned char>(*t)))
                    t++;
                rn = as::register_alias_find(
                    a, obj::elf_sym_lookup(a->object, q,
                                           static_cast<uint32_t>(t - q)));
                if (rn && n + 10 < sizeof rb) {
                    rb[n++] = '%';
                    for (; *rn; rn++)
                        rb[n++] = *rn;
                    sub = 1;
                } else {
                    size_t selected = 0;
                    if (static_cast<size_t>(t - q) < sizeof rb - 16 - n) {
                        selected = static_cast<size_t>(t - q);
                    } else {
                        selected = 0;
                    }
                    memcpy(rb.data() + n, q, selected);
                    n += static_cast<size_t>(t - q);
                }
                q = t;
                continue;
            }
            rb[n++] = *q++;
        }
        if (sub)
            p = rb.data(), e = rb.data() + n;
    }
    int memory_size = 0;

    while (p < e) {
        if (nops == 4)
            return as::error_report(a, "too many operands");
        if (a->x64_intel_syntax) {
            if (as::x64_intel_operand(a, &p, e, &o[static_cast<size_t>(nops)],
                                      &memory_size))
                return -1;
        } else if (x64_operand(a, &p, e, &o[static_cast<size_t>(nops)]))
            return -1;
        as::XOp *op = &o[static_cast<size_t>(nops++)];
        p = as::whitespace_skip(p, e);
        if (p < e && *p == '{') {
            const char *q = p;

            while (q < e && *q != ',')
                q++;
            if (as::x64_decorations_start(p, q) != p)
                return as::error_report(a, "invalid writemask");
            if (as::x64_decorations(a, p, q, op))
                return -1;
            p = q;
        }
        if (p < e && *p == ',')
            p = as::whitespace_skip(p + 1, e);
        else if (p < e)
            return as::error_report(a, "unexpected token in argument list");
    }
    if (a->x64_intel_syntax &&
        as::x64_intel_convert(a, mn.data(), sizeof mn, o.data(), nops,
                              memory_size))
        return -1;
    if (nops) {
        int string =
            x64_string_operands(a, mn.data(), common::vspan(o.data(), nops));
        if (string != as::X64Next)
            return string;
    }
    return as::x64_insn(a, mn.data(), o.data(), nops);
}

using X64Family = int(as::Context *, char *, as::XOp *, int);
static constexpr auto x64_families = std::to_array<X64Family *>({
    as::x64_i_crdr,
    as::x64_i_zero,
    as::x64_i_jump,
    as::x64_i_setcc,
    as::x64_i_x87,
    as::x64_i_sse,
    as::x64_i_avx,
    as::x64_i_sse4,
    as::x64_i_ssepk,
    as::x64_i_bits,
    as::x64_i_sys,
    as::x64_i_x87ar,
    as::x64_i_tile,
    as::x64_i_bmi,
    as::x64_i_int,
    as::x64_i_movx,
});

static int x64_vex_derive(as::Context *a, char *mn, as::XOp *o, int nops);

static int x64_family_assemble(as::Context *a, char *mn, as::XOp *o, int nops)
{
    size_t count = x64_families.size();

    for (size_t i = 0; i < count; i++) {
        /* the last reports what none knew: derived VEX forms come first */
        if (i == count - 1 && *mn == 'v') {
            int d = x64_vex_derive(a, mn, o, nops);

            if (d != as::X64Next)
                return d;
        }
        int r = x64_families[i](a, mn, o, nops);

        if (r != as::X64Next)
            return r;
    }
    return as::X64Next;
}

/* v<sse> with no row of its own: the SSE instruction's encoding under a VEX
 * prefix.  The extra register operand goes to VEX.vvvv; a shift by an
 * immediate names its destination there. */
/* whether the vector registers of v<name> have the widths of a VEX form: all of
 * them xmm, or for an instruction on whole vectors all ymm, but for the sources
 * that widen into a ymm register */
static bool x64_vex_derived_widths(std::string_view name,
                                   common::VspanRange<const as::XOp> o)
{
    static constexpr auto narrow = std::to_array<std::string_view>(
        {"cvtdq2pd", "cvtps2pd", "pmovsx", "pmovzx"});
    /* the 128-bit ones whose names do not end in ss or sd */
    static constexpr auto xmm_only = std::to_array<std::string_view>(
        {"aesimc", "aeskeygenassist", "comis", "cvtpd2", "cvtsi2", "cvttpd2",
         "dppd", "insertps", "movd", "movhlps", "movhp", "movlhps", "movlp",
         "movq", "pcmpestr", "pcmpistr", "phminposuw", "pinsr"});
    bool widens = false;
    /* (the doublewords of pabsd and pmaxsd are whole vectors) */
    bool only = !name.starts_with('p') &&
                (name.ends_with("ss") || name.ends_with("sd"));

    for (std::string_view stem : narrow)
        widens = widens || name.starts_with(stem);
    for (std::string_view stem : xmm_only)
        only = only || (name.starts_with(stem) && !name.starts_with("movdq") &&
                        !name.starts_with("movddup"));
    int width = 0;
    for (const auto &xop : o)
        if (xop.kind == as::XkReg && xop.cls == as::XrXmm)
            width = xop.size; /* the last one's: the destination's */
    for (size_t i = 0; i < o.size(); i++) {
        if (o[i].kind != as::XkReg || o[i].cls != as::XrXmm)
            continue;
        int expected = width;
        if (only || (widens && i + 1 < o.size()))
            expected = 16;
        if (o[i].size != expected)
            return false;
    }
    return true;
}

static int x64_vex_derive(as::Context *a, char *mn, as::XOp *o, int nops)
{
    struct Form {
        const char *name;
        bool three, merge;
    };
    static const auto forms = std::to_array<Form>({
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the list that is included has one for each row
#define VEX_SAME(n) {n, false, false},
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the list that is included has one for each row
#define VEX_THREE(n) {n, true, false},
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the list that is included has one for each row
#define VEX_MERGE(n) {n, false, true},
#include "arch/x64/vexforms.h"
#include "common/fail.h"
#undef VEX_SAME
#undef VEX_THREE
#undef VEX_MERGE
    });
    const char *name = mn + 1;
    size_t k = 0, count = forms.size();

    if (*mn != 'v')
        return as::X64Next;
    while (k < count && strcmp(forms[k].name, name))
        k++;
    if (k == count)
        return as::X64Next;
    int immediate = nops && o[0].kind == as::XkImm;
    int registers = nops - immediate;
    bool shift = immediate && !strncmp(name, "ps", 2) &&
                 (name[2] == 'l' || name[2] == 'r') &&
                 strncmp(name, "pshuf", 5);
    std::array<as::XOp, 4> legacy;
    int n = 0, source = 0;
    bool extra = registers == 3 || (shift && registers == 2);
    bool wide = false;

    if (forms[k].three && !extra)
        return as::X64Next;
    if (registers > 2 && !forms[k].three && !forms[k].merge)
        return as::x64_operands_refused(a);
    if (!x64_vex_derived_widths(name, common::vspan(o, nops)))
        return as::x64_operands_refused(a);
    /* vmovss and vmovsd merge two registers into a third, or move to or from
     * memory */
    if (!strcmp(name, "movss") || !strcmp(name, "movsd")) {
        bool memory = false;
        for (const auto &xop : common::vspan(o, nops))
            memory = memory || xop.kind != as::XkReg;
        if (memory == extra)
            return as::x64_operands_refused(a);
    } else if (forms[k].merge && (o[0].kind != as::XkReg) != extra) {
        /* vmovlps and its like load half of a register beside the other half of
         * a second one; the store has no such */
        return as::x64_operands_refused(a);
    }
    for (int i = 0; i < nops; i++) {
        if (o[i].kind == as::XkReg && o[i].cls == as::XrXmm && o[i].size == 32)
            wide = true;
        /* the extra operand: the one before the last, or the last (a shift's
         * destination) */
        if (extra && i == nops - 2 + shift) {
            if (o[i].kind != as::XkReg || o[i].cls != as::XrXmm)
                return as::X64Next;
            source = o[i].reg;
            continue;
        }
        if (o[i].kind == as::XkReg && o[i].cls != as::XrXmm &&
            o[i].cls != as::XrGpr)
            return as::X64Next;
        legacy[static_cast<size_t>(n++)] = o[i];
    }
    std::array<char, 32> plain;

    snprintf(plain.data(), sizeof plain, "%s", name);
    a->x64_vex_derived = source + 1;
    a->x64_vex_derived_256 = wide;
    int r = x64_family_assemble(a, plain.data(), legacy.data(), n);

    a->x64_vex_derived = 0;
    a->x64_vex_derived_256 = false;
    return r;
}

/* an AVX-512 register or writemask, or a mnemonic that has no VEX form or has
   it only where {vex} asks for it */
static bool x64_needs_evex(const char *mn, common::VspanRange<const as::XOp> o,
                           bool vex_asked)
{
    static const auto evex_only = std::to_array<const char *const>({
        "vcvtudq2pd",      "vcvtudq2ps",      "vcvttpd2udq",
        "vcvttps2udq",     "vpternlogd",      "vpternlogq",
        "vpandd",          "vpandq",          "vpandnd",
        "vpandnq",         "vpord",           "vporq",
        "vpxord",          "vpxorq",          "vmovdqu8",
        "vmovdqu16",       "vmovdqu32",       "vmovdqu64",
        "vmovdqa32",       "vmovdqa64",       "vprold",
        "vprolq",          "vprord",          "vprorq",
        "vpsraq",          "valignd",         "valignq",
        "vshufi32x4",      "vshufi64x2",      "vshuff32x4",
        "vshuff64x2",      "vinserti32x4",    "vinserti64x2",
        "vinserti32x8",    "vinserti64x4",    "vinsertf32x4",
        "vinsertf64x2",    "vinsertf32x8",    "vinsertf64x4",
        "vextracti32x4",   "vextracti64x2",   "vextracti32x8",
        "vextracti64x4",   "vextractf32x4",   "vextractf64x2",
        "vextractf32x8",   "vextractf64x4",   "vbroadcasti32x4",
        "vbroadcasti64x2", "vbroadcastf32x4", "vbroadcastf64x2",
        "vbroadcasti32x8", "vbroadcasti64x4", "vpopcntb",
        "vpopcntw",        "vpopcntd",        "vpopcntq",
        "vpmovwb",         "vpmovdb",         "vpmovqb",
        "vpmovdw",         "vpmovqw",         "vpmovqd",
        "vpmovswb",        "vpmovsdb",        "vpmovsqb",
        "vpmovsdw",        "vpmovsqw",        "vpmovsqd",
        "vpmovuswb",       "vpmovusdb",       "vpmovusqb",
        "vpmovusdw",       "vpmovusqw",       "vpmovusqd",
        "vpermi2b",        "vpermi2w",        "vpermi2d",
        "vpermi2q",        "vpermi2ps",       "vpermi2pd",
        "vpermt2b",        "vpermt2w",        "vpermt2d",
        "vpermt2q",        "vpermt2ps",       "vpermt2pd",
        "vpblendmb",       "vpblendmw",       "vpblendmd",
        "vpblendmq",       "vblendmps",       "vblendmpd",
        "vpcompressb",     "vpcompressw",     "vpcompressd",
        "vpcompressq",     "vpexpandb",       "vpexpandw",
        "vpexpandd",       "vpexpandq",       "vpmultishiftqb",
        "vpshldw",         "vpshldd",         "vpshldq",
        "vpshrdw",         "vpshrdd",         "vpshrdq",
    });

    /* AVX-512 IFMA and VNNI */
    static const auto vex_where_asked = std::to_array<const char *const>({
        "vpmadd52luq",
        "vpmadd52huq",
        "vpdpbusd",
        "vpdpbusds",
        "vpdpwssd",
        "vpdpwssds",
    });

    for (const auto &xop : o) {
        if (xop.mask || xop.broadcast)
            return true;
        if (xop.kind != as::XkReg)
            continue;
        if (xop.cls == as::XrZmm || xop.cls == as::XrMask)
            return true;
        if (xop.cls == as::XrXmm && xop.reg > 15)
            return true;
        /* vpbroadcastd %edx, %ymm14: only EVEX broadcasts a general register */
        if (xop.cls == as::XrGpr && !strncmp(mn, "vpbroadcast", 11))
            return true;
    }
    if (*mn != 'v')
        return false;
    for (const char *name : evex_only)
        if (!strcmp(mn, name))
            return true;
    if (vex_asked)
        return false;
    for (const char *name : vex_where_asked)
        if (!strcmp(mn, name))
            return true;
    return false;
}

/* MC's aliases vcmp{eq,lt,...,true_us}{ps,pd,ss,sd}: vcmp{ps,pd,ss,sd} with
   the predicate, by its number in the SDM's table, as the immediate; X64Next
   for a mnemonic that is none of these */
static int x64_float_compare_alias(as::Context *a, const char *mn, as::XOp *o,
                                   int nops)
{
    static const auto predicates = std::to_array<const char *const>(
        {"eq",     "lt",     "le",    "unord",  "neq",    "nlt",     "nle",
         "ord",    "eq_uq",  "nge",   "ngt",    "false",  "neq_oq",  "ge",
         "gt",     "true",   "eq_os", "lt_oq",  "le_oq",  "unord_s", "neq_us",
         "nlt_uq", "nle_uq", "ord_s", "eq_us",  "nge_uq", "ngt_uq",  "false_os",
         "neq_os", "ge_oq",  "gt_oq", "true_us"});
    const size_t n = strlen(mn);
    /* (its operands are vcmpps's without the immediate) */
    if (nops != 3 || o[0].kind == as::XkImm || strncmp(mn, "vcmp", 4) || n <= 6)
        return as::X64Next;
    const char *element = mn + n - 2;
    if ((element[0] != 'p' && element[0] != 's') ||
        (element[1] != 's' && element[1] != 'd'))
        return as::X64Next;
    for (size_t p = 0; p < predicates.size(); p++) {
        if (strlen(predicates[p]) != n - 6 ||
            memcmp(mn + 4, predicates[p], n - 6))
            continue;
        std::array<char, 7> name = {'v',        'c',        'm', 'p',
                                    element[0], element[1], 0};
        std::array<as::XOp, 4> operands = {};
        operands[0].kind = as::XkImm;
        operands[0].v.c = static_cast<int64_t>(p);
        for (size_t i = 0; i < 3; i++)
            operands[i + 1] = o[i];
        return x64_insn(a, name.data(), operands.data(), 4);
    }
    return as::X64Next;
}

/* MC's aliases pclmul{l,h}q{l,h}qdq and vpclmul...: (v)pclmulqdq with the
   quadwords in the immediate, the first operand's in bit 0 and the second's in
   bit 4 (SDM order: %xmm2 is pclmulqdq %xmm1, %xmm2's first); X64Next for
   another mnemonic */
static int x64_carryless_alias(as::Context *a, const char *mn, as::XOp *o,
                               int nops)
{
    std::string_view name = mn;
    bool vex = name.starts_with('v');
    if (vex)
        name.remove_prefix(1);
    if (name.size() != 12 || !name.starts_with("pclmul") ||
        !name.ends_with("qdq") || name[7] != 'q' ||
        (name[6] != 'l' && name[6] != 'h') ||
        (name[8] != 'l' && name[8] != 'h') || nops != 2 + int{vex} ||
        o[0].kind == as::XkImm)
        return as::X64Next;
    std::array<as::XOp, 4> operands = {};
    operands[0].kind = as::XkImm;
    operands[0].v.c = int{name[6] == 'h'} | int{name[8] == 'h'} << 4;
    for (int i = 0; i < nops; i++)
        operands[static_cast<size_t>(i + 1)] = o[i];
    std::array<char, 11> whole = {"vpclmulqdq"};
    return x64_insn(a, whole.data() + int{!vex}, operands.data(), nops + 1);
}

/* in and out, with or without a size */
static bool x64_takes_port(const char *mn)
{
    std::string_view name = mn;
    if (name.starts_with("in"))
        name.remove_prefix(2);
    else if (name.starts_with("out"))
        name.remove_prefix(3);
    else
        return false;
    return name.empty() || (name.size() == 1 && as::sfxsize(name[0]));
}

int x64_insn(as::Context *a, char *mn, as::XOp *o, int nops)
{
    const int carryless = x64_carryless_alias(a, mn, o, nops);
    if (carryless != as::X64Next)
        return carryless;
    const int compared = x64_float_compare_alias(a, mn, o, nops);
    if (compared != as::X64Next)
        return compared;
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    a->x64_operand_size = 0;
    a->x64_high_byte = 0;
    const bool port_operand = x64_takes_port(mn);
    for (auto &xop : common::vspan(o, nops)) {
        if (xop.kind != as::XkReg)
            continue;
        if (xop.cls == as::XrGpr && xop.hi8)
            a->x64_high_byte = xop.reg;
        /* a ymm register is an operand of v... only */
        const bool wide = xop.cls == as::XrXmm && xop.size == 32;
        if ((xop.port && !port_operand) || (wide && *mn != 'v'))
            return as::x64_operands_refused(a);
    }
    int scalar = as::x64_scalar_sized(a, mn, o, nops);
    if (scalar != as::X64Next)
        return scalar;
    const bool vex_asked = a->x64_encoding == 1;
    const bool evex = a->x64_encoding == 2 ||
                      x64_needs_evex(mn, common::vspan(o, nops), vex_asked);
    /* (kmovw and the other mask instructions are VEX ones) */
    if (evex && vex_asked && *mn == 'v')
        return as::x64_operands_refused(a);
    if (evex)
        return as::x64_i_avx512(a, mn, o, nops);
    int r = x64_family_assemble(a, mn, o, nops);

    if (r != as::X64Next)
        return r;
    return as::error_report(a, "invalid instruction mnemonic '%s'", mn);
}

} // namespace as

} // extern "C++"
