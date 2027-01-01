/* parse.c: arm64 instructions in GNU as syntax, the front half of the assembler's arm64 side: registers
 * and .req aliases, operands (registers with arrangements, immediates, memory, shifts and extends),
 * literal pools for ldr =value, and a64_as_instruction_assemble, which parses one statement into
 * A64Op records and hands them to the encoder in enc.c.
 *
 * Called by as.c's statement loop for every non-directive statement when the object's machine is arm64.
 * A symbol or label operand becomes a fixup recorded in the ElfObj (never a number here), so
 * relaxation and relocation stay in the object.  Pending literal pools live in the context
 * (a->literal_pools) and are written by .ltorg (a64_as_pools_ltorg) or at as_end (a64_as_pools_flush).  A malformed statement fails the assembly through as_error_report. */
module;

#include <string_view>
#include <stdlib.h>

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/literal.h"

module as;

import :internal;

extern "C++" {

namespace as
{

/* ---------------------------------------------------------------- instructions */

uint32_t alias_find(const as::Context *a, const char *s, size_t n)
{
    return a->alias_index.find(
        common::hash_spelling_caseless(s, n), [&](uint32_t i) {
            const as::Text &name = a->aliases[i].name;
            return name.length == n && !strncasecmp(name.text, s, n);
        });
}

static int reg_alias(as::Context *a, const char *s, size_t n, as::Text *out)
{
    if (a->alias_index.empty())
        return 0;
    uint32_t i = as::alias_find(a, s, n);
    if (i == common::no_index)
        return 0;
    *out = a->aliases[i].register_name;
    return 1;
}

static int parse_regnum(const char *s, size_t n, int max)
{
    if (!n || n > 2)
        return -1;
    int v = 0;
    for (auto entry : common::vspan(s, n)) {
        if (!as::char_is_digit(static_cast<unsigned char>(entry)))
            return -1;
        v = v * 10 + entry - '0';
    }
    if (n == 2 && s[0] == '0')
        return -1;
    if (v <= max) {
        return v;
    }
    return -1;
}

static int arrangement(const char *s, size_t n)
{
    std::array<char, 8> b;
    if (n >= sizeof b)
        return -1;
    for (size_t i = 0; i < n; i++)
        b[i] = static_cast<char>(
            as::char_to_lower(static_cast<unsigned char>(s[i])));
    b[n] = 0;
    static auto t = std::to_array<const char *>(
        {"", "8b", "16b", "4h", "8h", "2s", "4s", "1d", "2d", "1q", "b", "h",
         "s", "d", "q", "4b", "2h"});
    for (int i = 1; i < static_cast<int>(t.size()); i++)
        if (!strcmp(b.data(), t[static_cast<size_t>(i)]))
            return i;
    return -1;
}

/* a name of two or three letters as one number, for a switch */
static constexpr uint32_t letters_3(char x, char y, char z)
{
    return static_cast<uint32_t>(x) << 16 | static_cast<uint32_t>(y) << 8 |
           static_cast<uint32_t>(z);
}

/* Try to parse a register at p (identifier [s, s+n)); fill op. */
static int parse_reg(as::Context *a, const char *s, size_t n, A64Op *op,
                     int depth)
{
    as::Text al{};
    const char *dot = nullptr;
    for (size_t i = 0; i < n; i++)
        if (s[i] == '.') {
            dot = s + i;
            break;
        }
    size_t bn = 0;
    if (dot) {
        bn = static_cast<size_t>(dot - s);
    } else {
        bn = n;
    }
    if (depth < 4 && reg_alias(a, s, bn, &al)) {
        std::array<char, 64> buf;
        if (al.length + (n - bn) >= sizeof buf)
            return 0;
        memcpy(buf.data(), al.text, al.length);
        memcpy(buf.data() + al.length, s + bn, n - bn);
        return parse_reg(a, buf.data(), al.length + (n - bn), op, depth + 1);
    }
    char c =
        static_cast<char>(as::char_to_lower(static_cast<unsigned char>(s[0])));
    memset(op, 0, sizeof *op);
    if (!dot) {
        int r = 0, cl = 0;
        switch (c) { /* x0, w12, q1, v3 ... */
        case 'x':
        case 'w':
            if ((r = parse_regnum(s + 1, n - 1, 30)) >= 0) {
                op->kind = A64oReg;
                if (c == 'x') {
                    op->cls = A64X;
                } else {
                    op->cls = A64W;
                }
                op->reg = static_cast<uint8_t>(r);
                return 1;
            }
            break;
        case 'q':
            cl = A64Q;
            goto fpr;
        case 'd':
            cl = A64D;
            goto fpr;
        case 's':
            cl = A64S;
            goto fpr;
        case 'h':
            cl = A64H;
            goto fpr;
        case 'b':
            cl = A64B;
        fpr:
            if ((r = parse_regnum(s + 1, n - 1, 31)) >= 0) {
                op->kind = A64oReg;
                op->cls = static_cast<uint8_t>(cl);
                op->reg = static_cast<uint8_t>(r);
                return 1;
            }
            break;
        case 'v':
            if ((r = parse_regnum(s + 1, n - 1, 31)) >= 0) {
                op->kind = A64oVreg;
                op->cls = A64V;
                op->reg = static_cast<uint8_t>(r);
                op->arr = A64ArrNone;
                return 1;
            }
            break;
        case 'z':
        case 'p':
            if ((r = parse_regnum(s + 1, n - 1, c == 'z' ? 31 : 15)) >= 0) {
                op->kind = A64oReg;
                op->cls = c == 'z' ? A64Z : A64P;
                op->reg = static_cast<uint8_t>(r);
                return 1;
            }
            break;
        }
        if (n == 2 || n == 3) { /* sp wsp xzr wzr fp lr */
            uint32_t k = static_cast<uint32_t>(c) << 16 |
                         static_cast<uint32_t>(as::char_to_lower(
                             static_cast<unsigned char>(s[1])))
                             << 8 |
                         (n == 3 ? static_cast<uint32_t>(as::char_to_lower(
                                       static_cast<unsigned char>(s[2])))
                                 : 0);
            switch (k) {
            case letters_3('s', 'p', 0):
                op->kind = A64oReg;
                op->cls = A64X;
                op->reg = 31;
                op->sp = 1;
                return 1;
            case letters_3('w', 's', 'p'):
                op->kind = A64oReg;
                op->cls = A64W;
                op->reg = 31;
                op->sp = 1;
                return 1;
            case letters_3('x', 'z', 'r'):
                op->kind = A64oReg;
                op->cls = A64X;
                op->reg = 31;
                return 1;
            case letters_3('w', 'z', 'r'):
                op->kind = A64oReg;
                op->cls = A64W;
                op->reg = 31;
                return 1;
            case letters_3('f', 'p', 0):
                op->kind = A64oReg;
                op->cls = A64X;
                op->reg = 29;
                return 1;
            case letters_3('l', 'r', 0):
                op->kind = A64oReg;
                op->cls = A64X;
                op->reg = 30;
                return 1;
            }
        }
        return 0;
    }
    if (c == 'p' || c == 'z') { /* SVE: p0.b, z1.d */
        int selected_2 = 0;
        if (c == 'z') {
            selected_2 = 31;
        } else {
            selected_2 = 15;
        }
        int r = parse_regnum(s + 1, bn - 1, selected_2);
        int ar = 0;
        if (r < 0) {
            ar = -1;
        } else {
            ar = arrangement(dot + 1, n - bn - 1);
        }
        if (ar < A64Elb || ar > A64Elq)
            return 0;
        op->kind = A64oReg;
        if (c == 'z') {
            op->cls = A64Z;
        } else {
            op->cls = A64P;
        }
        op->reg = static_cast<uint8_t>(r);
        op->arr = static_cast<uint8_t>(ar);
        return 1;
    }
    if (c != 'v')
        return 0;
    int r = parse_regnum(s + 1, bn - 1, 31);
    if (r < 0)
        return 0;
    int ar = arrangement(dot + 1, n - bn - 1);
    if (ar < 0)
        return 0;
    op->kind = A64oVreg;
    op->cls = A64V;
    op->reg = static_cast<uint8_t>(r);
    op->arr = static_cast<uint8_t>(ar);
    return 1;
}

static constexpr uint32_t letters_4(char a, char b, char c, char d)
{
    return static_cast<uint32_t>(a) | static_cast<uint32_t>(b) << 8 |
           static_cast<uint32_t>(c) << 16 | static_cast<uint32_t>(d) << 24;
}

static int shift_kind(const char *s, size_t n)
{
    if (n != 3 && n != 4)
        return -1;
    uint32_t k = 0;
    for (size_t i = 0; i < n; i++)
        k |= static_cast<uint32_t>(
                 as::char_to_lower(static_cast<unsigned char>(s[i])))
             << (8 * i);
    switch (k) { /* the order of A64_LSL ... A64_SXTX */
    case letters_4('l', 's', 'l', 0):
        return 0;
    case letters_4('l', 's', 'r', 0):
        return 1;
    case letters_4('a', 's', 'r', 0):
        return 2;
    case letters_4('r', 'o', 'r', 0):
        return 3;
    case letters_4('m', 's', 'l', 0):
        return 4;
    case letters_4('u', 'x', 't', 'b'):
        return 5;
    case letters_4('u', 'x', 't', 'h'):
        return 6;
    case letters_4('u', 'x', 't', 'w'):
        return 7;
    case letters_4('u', 'x', 't', 'x'):
        return 8;
    case letters_4('s', 'x', 't', 'b'):
        return 9;
    case letters_4('s', 'x', 't', 'h'):
        return 10;
    case letters_4('s', 'x', 't', 'w'):
        return 11;
    case letters_4('s', 'x', 't', 'x'):
        return 12;
    }
    return -1;
}

static int mod_kind(const char *s, size_t n)
{
    struct Row {
        const char *n;
        int k;
    };
    static const auto t = std::to_array<Row>({
        {.n = "lo12", .k = A64ModLo12},
        {.n = "pg_hi21", .k = A64ModPgHi21},
        {.n = "pg_hi21_nc", .k = A64ModPgHi21Nc},
        {.n = "abs_g0", .k = A64ModAbsG0},
        {.n = "abs_g0_nc", .k = A64ModAbsG0Nc},
        {.n = "abs_g1", .k = A64ModAbsG1},
        {.n = "abs_g1_nc", .k = A64ModAbsG1Nc},
        {.n = "abs_g2", .k = A64ModAbsG2},
        {.n = "abs_g2_nc", .k = A64ModAbsG2Nc},
        {.n = "abs_g3", .k = A64ModAbsG3},
        {.n = "got", .k = A64ModGot},
        {.n = "got_lo12", .k = A64ModGotLo12},
        {.n = "abs_g0_s", .k = A64ModAbsG0S},
        {.n = "abs_g1_s", .k = A64ModAbsG1S},
        {.n = "abs_g2_s", .k = A64ModAbsG2S},
        {.n = "tlsdesc", .k = A64ModTlsdesc},
        {.n = "tlsdesc_lo12", .k = A64ModTlsdescLo12},
        {.n = "gottprel", .k = A64ModGottprel},
        {.n = "gottprel_lo12", .k = A64ModGottprelLo12Nc},
        {.n = "gottprel_g1", .k = A64ModGottprelG1},
        {.n = "gottprel_g0_nc", .k = A64ModGottprelG0Nc},
        {.n = "tprel_g2", .k = A64ModTprelG2},
        {.n = "tprel_g1", .k = A64ModTprelG1},
        {.n = "tprel_g1_nc", .k = A64ModTprelG1Nc},
        {.n = "tprel_g0", .k = A64ModTprelG0},
        {.n = "tprel_g0_nc", .k = A64ModTprelG0Nc},
        {.n = "tprel_hi12", .k = A64ModTprelHi12},
        /* (COFF: a TLS offset is one in .tls, the writer's relocation) */
        {.n = "secrel_hi12", .k = A64ModTprelHi12},
        {.n = "secrel_lo12", .k = A64ModTprelLo12Nc},
        {.n = "tprel_lo12", .k = A64ModTprelLo12},
        {.n = "tprel_lo12_nc", .k = A64ModTprelLo12Nc},
        {.n = "dtprel_g2", .k = A64ModDtprelG2},
        {.n = "dtprel_g1", .k = A64ModDtprelG1},
        {.n = "dtprel_g1_nc", .k = A64ModDtprelG1Nc},
        {.n = "dtprel_g0", .k = A64ModDtprelG0},
        {.n = "dtprel_g0_nc", .k = A64ModDtprelG0Nc},
        {.n = "dtprel_hi12", .k = A64ModDtprelHi12},
        {.n = "dtprel_lo12", .k = A64ModDtprelLo12},
        {.n = "dtprel_lo12_nc", .k = A64ModDtprelLo12Nc},
        {.n = "prel_g3", .k = A64ModPrelG3},
        {.n = "prel_g2", .k = A64ModPrelG2},
        {.n = "prel_g2_nc", .k = A64ModPrelG2Nc},
        {.n = "prel_g1", .k = A64ModPrelG1},
        {.n = "prel_g1_nc", .k = A64ModPrelG1Nc},
        {.n = "prel_g0", .k = A64ModPrelG0},
        {.n = "prel_g0_nc", .k = A64ModPrelG0Nc},
        {.n = "vcc_tlvp", .k = A64ModTlvp},
        {.n = "vcc_tlvp_lo12", .k = A64ModTlvpLo12},
    });
    for (auto entry : t)
        if (as::text_equals_ignore_case(s, n, entry.n))
            return entry.k;
    return -1;
}

/* immediate / expression operand, optionally with :mod: */
static int parse_imm(as::Context *a, const char **pp, const char *e, A64Op *op)
{
    const char *p = as::whitespace_skip(*pp, e);
    op->kind = A64oImm;
    if (p < e && *p == '#') {
        op->hash = 1;
        p = as::whitespace_skip(p + 1, e);
    }
    if (p < e && *p == ':') {
        const char *s = ++p;
        while (p < e && *p != ':')
            p++;
        int m = mod_kind(s, static_cast<size_t>(p - s));
        if (m < 0 || p >= e)
            return as::error_report(a, "invalid relocation specifier");
        op->mod = static_cast<uint8_t>(m);
        p++;
    }
    /* floating-point immediate */
    {
        const char *q = p;
        if (q < e && (*q == '-' || *q == '+'))
            q++;
        const char *d = q;
        while (q < e && as::char_is_digit(static_cast<unsigned char>(*q)))
            q++;
        if (q > d && q < e &&
            (*q == '.' ||
             ((*q == 'e' || *q == 'E') && !(d[0] == '0' && q - d == 1)))) {
            if (*q == '.' || *q == 'e' || *q == 'E') {
                std::array<char, 64> tmp;
                size_t k = 0;
                if (static_cast<size_t>(e - p) < 63) {
                    k = static_cast<size_t>(e - p);
                } else {
                    k = 63;
                }
                memcpy(tmp.data(), p, k);
                tmp[k] = 0;
                char *end = nullptr;
                op->fimm = strtod(tmp.data(), &end);
                op->kind = A64oFimm;
                *pp = p + (end - tmp.data());
                return 0;
            }
        }
        /* a plain decimal number on its own: what expr() would fold it to */
        const char *r = as::whitespace_skip(q, e);
        if (d == p && q > d && q - d <= 18 && !(d[0] == '0' && q - d > 1) &&
            (r == e || *r == ',' || *r == ']')) {
            int64_t x = 0;
            for (const char *t = d; t < q; t++)
                x = x * 10 + (*t - '0');
            op->v = VCC_LITERAL(as::Value, 0, 0, x);
            op->imm = x;
            op->hassym = 0;
            *pp = q;
            return 0;
        }
    }
    as::Value v;
    if (as::expression_value_parse(a, &p, e, &v))
        return -1;
    as::value_fold(a, &v);
    op->v = v;
    op->imm = v.c;
    op->hassym = v.add || v.sub;
    *pp = p;
    return 0;
}

static int parse_mem(as::Context *a, const char **pp, const char *e, A64Op *op)
{
    const char *p = as::whitespace_skip(*pp + 1, e);
    const char *s = p;
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
        p++;
    A64Op r{};
    if (!parse_reg(a, s, static_cast<size_t>(p - s), &r, 0) ||
        r.kind != A64oReg || (r.cls != A64X && !(r.cls == A64Z && r.arr)))
        return as::error_report(a, "invalid operand for instruction");
    memset(op, 0, sizeof *op);
    op->kind = A64oMem;
    op->reg = r.reg;
    op->mode = A64mOff;
    if (r.cls == A64Z) {
        op->cls = A64Z;
        op->arr = r.arr;
    } /* SVE [Zn.T{, #imm}] */
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p = as::whitespace_skip(p + 1, e);
        s = p;
        while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
            p++;
        if (p > s && parse_reg(a, s, static_cast<size_t>(p - s), &r, 0) &&
            r.kind == A64oReg) {
            op->mode = A64mReg;
            op->index = r.reg;
            op->idxcls = r.cls;
            op->shift = A64Lsl;
            if (r.cls == A64Z)
                op->idx = r.arr; /* SVE [Xn, Zm.T{, ext}] */
            p = as::whitespace_skip(p, e);
            if (p < e && *p == ',') {
                p = as::whitespace_skip(p + 1, e);
                s = p;
                while (p < e &&
                       as::char_is_identifier(static_cast<unsigned char>(*p)))
                    p++;
                int k = shift_kind(s, static_cast<size_t>(p - s));
                if (k < 0)
                    return as::error_report(a, "expected extend or shift");
                op->shift = static_cast<uint8_t>(k);
                op->hasamt = 2; /* extend given */
                p = as::whitespace_skip(p, e);
                if (p < e && *p == '#') {
                    int64_t amt = 0;
                    p++;
                    if (as::expression_absolute_parse(a, &p, e, &amt))
                        return -1;
                    op->imm = amt;
                    op->hasamt = 3;
                }
            }
        } else {
            p = s;
            A64Op im{};
            memset(&im, 0, sizeof im);
            if (parse_imm(a, &p, e, &im))
                return -1;
            op->imm = im.imm;
            op->v = im.v;
            op->hassym = im.hassym;
            op->mod = im.mod;
            op->hasamt = 1;
            p = as::whitespace_skip(p, e);
            if (p < e && *p == ',') { /* SVE: #imm, mul vl */
                const char *q = as::whitespace_skip(p + 1, e);
                if (e - q >= 3 && as::text_equals_ignore_case(q, 3, "mul")) {
                    q = as::whitespace_skip(q + 3, e);
                    if (e - q >= 2 && as::text_equals_ignore_case(q, 2, "vl")) {
                        op->mulvl = 1;
                        p = q + 2;
                    }
                }
            }
        }
    }
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ']')
        return as::error_report(a, "expected ']'");
    p = as::whitespace_skip(p + 1, e);
    if (p < e && *p == '!') {
        op->mode = A64mPre;
        p++;
    }
    *pp = p;
    return 0;
}

/* operand nop of mnemonic mn (lowercase) can only be a label or address */
static int label_pos(const char *mn, size_t n, int nop)
{
    if (nop == 2 && ((n == 3 && !memcmp(mn, "adr", 3)) ||
                     (n == 4 && !memcmp(mn, "adrp", 4)) ||
                     (n == 3 && !memcmp(mn, "ldr", 3)) ||
                     (n == 5 && !memcmp(mn, "ldrsw", 5))))
        return 1;
    if (nop == 1 &&
        ((n == 1 && mn[0] == 'b') || (n == 2 && !memcmp(mn, "bl", 2)) ||
         (n >= 3 && mn[0] == 'b' && mn[1] == '.')))
        return 1;
    if (nop == 2 && ((n == 3 && !memcmp(mn, "cbz", 3)) ||
                     (n == 4 && !memcmp(mn, "cbnz", 4))))
        return 1;
    if (nop == 3 && ((n == 3 && !memcmp(mn, "tbz", 3)) ||
                     (n == 4 && !memcmp(mn, "tbnz", 4))))
        return 1;
    return 0;
}

/* mnemonics whose operands can be names (sysregs, barriers, conditions...);
 * m is lowercase */
static int names_ops(const char *m, size_t n)
{
    const std::string_view name(m, n);
    switch (m[0]) {
    case 'a':
        return name == "at";
    case 'b':
        return name == "bti";
    case 'c':
        return name == "csel" || name == "csinc" || name == "csinv" ||
               name == "csneg" || name == "cset" || name == "csetm" ||
               name == "cinc" || name == "cinv" || name == "cneg" ||
               name == "ccmp" || name == "ccmn" || name == "clrex";
    case 'd':
        return name == "dmb" || name == "dsb" || name == "dc";
    case 'f':
        return name == "fcsel" || name == "fccmp" || name == "fccmpe";
    case 'h':
        return name == "hint";
    case 'i':
        return name == "isb" || name == "ic";
    case 'm':
        return name == "msr" || name == "mrs";
    case 'p':
        return name == "prfm" || name == "prfum" || name == "psb" ||
               name == "prfb" || name == "prfh" || name == "prfw" ||
               name == "prfd";
    case 's':
        return name == "sys" || name == "sysl" || name == "sb";
    case 't':
        return name == "tlbi" || name == "tsb";
    }
    return 0;
}

using Pool = struct PoolS {
    uint32_t sec, label;
    as::Value v;
    uint32_t size;
};

static uint32_t pool_entry(as::Context *a, as::Value v, uint32_t size)
{
    uint32_t sec = obj::elf_frag(a->object, a->fragment_current)->sec;
    int plain = (v.add && !v.sub && !v.c) || (!v.add && !v.sub);
    if (plain)
        for (auto &literal_pool : a->literal_pools) {
            Pool *q = &literal_pool;
            if (q->sec == sec && q->size == size && q->v.add == v.add &&
                q->v.sub == v.sub && q->v.c == v.c)
                return q->label;
        }
    Pool *q = &a->literal_pools.emplace_back();
    q->sec = sec;
    q->label = as::symbol_temporary(a);
    q->v = v;
    q->size = size;
    return q->label;
}

/* emitAll: per section in first-use order, align naturally, label, value */
int a64_as_pools_flush(as::Context *a)
{
    for (uint32_t i = 0; i < a->literal_pools.size(); i++) {
        uint32_t sec = a->literal_pools[i].sec;
        int seen = 0;
        for (const auto &literal_pool :
             common::vspan(a->literal_pools.data(), i))
            if (literal_pool.sec == sec)
                seen = 1;
        if (seen)
            continue;
        a->fragment_current = sec;
        for (uint32_t j = i; j < a->literal_pools.size(); j++) {
            Pool *q = &a->literal_pools[j];
            if (q->sec != sec)
                continue;
            unsigned int selected = 0;
            if (q->size == 8) {
                selected = 3;
            } else {
                selected = 2;
            }
            obj::elf_align(a->object, sec, selected, 0, 0, 0);
            obj::elf_define(a->object, q->label, sec,
                            obj::elf_frag(a->object, sec)->size);
            as::Value v = q->v;
            if (as::value_emit(a, static_cast<int>(q->size), &v))
                return -1;
        }
    }
    a->literal_pools.clear();
    return 0;
}

/* .ltorg: the current section's literal pool, here */
int a64_as_pools_ltorg(as::Context *a)
{
    uint32_t sec = obj::elf_frag(a->object, a->fragment_current)->sec, k = 0;
    for (uint32_t j = 0; j < a->literal_pools.size(); j++) {
        Pool *q = &a->literal_pools[j];
        if (q->sec != sec) {
            a->literal_pools[k++] = *q;
            continue;
        }
        unsigned int selected = 0;
        if (q->size == 8) {
            selected = 3;
        } else {
            selected = 2;
        }
        obj::elf_align(a->object, a->fragment_current, selected, 0, 0, 0);
        obj::elf_define(a->object, q->label, a->fragment_current,
                        obj::elf_frag(a->object, a->fragment_current)->size);
        as::Value v = q->v;
        if (as::value_emit(a, static_cast<int>(q->size), &v))
            return -1;
    }
    a->literal_pools.resize(k);
    return 0;
}

int trace_level; /* print each instruction statement and its encoding (testing) */

/* p: the statement from its mnemonic, which is wn bytes long */
int a64_as_instruction_assemble(as::Context *a, const char *p, const char *e,
                                size_t wn)
{
    const char *p0 = p;
    const char *s = p;
    p += wn;
    std::array<char, 32> mn;
    size_t mlen = wn;
    if (mlen >= sizeof mn)
        return as::error_report(a, "invalid instruction mnemonic");
    for (size_t i = 0; i < mlen; i++)
        mn[i] = static_cast<char>(
            as::char_to_lower(static_cast<unsigned char>(s[i])));
    mn[mlen] = 0;
    int names = names_ops(mn.data(), mlen);
    std::array<A64Op, AS_OPERANDS_MAX> ops;
    int nop = 0;
    uint32_t w = 0;
    const char *msg = nullptr;
    A64Fix fx{};
    fx.type = 0;
    p = as::whitespace_skip(p, e);
    /* SME ldr/str za[Wv, #imm], [Xn{, #imm, mul vl}] */
    if (mlen == 3 &&
        (!memcmp(mn.data(), "ldr", 3) || !memcmp(mn.data(), "str", 3)) &&
        e - p > 3 && (p[0] | 32) == 'z' && (p[1] | 32) == 'a' && p[2] == '[') {
        std::array<char, 96> buf;
        std::array<char, 16> tail{};
        unsigned v = 0, i1 = 0, n = 0, i2 = 0;
        size_t l = 0;
        if (static_cast<size_t>(e - p) < sizeof buf - 1) {
            l = static_cast<size_t>(e - p);
        } else {
            l = sizeof buf - 1;
        }
        memcpy(buf.data(), p, l);
        buf[l] = 0;
        for (char *q = buf.data(); *q; q++)
            *q = static_cast<char>(
                as::char_to_lower(static_cast<unsigned char>(*q)));
        int k = sscanf(buf.data(), "za[w%u , #%u ] , [x%u , #%u , mul vl%15s",
                       &v, &i1, &n, &i2, tail.data());
        if (k < 3 &&
            sscanf(buf.data(), "za[w%u , %u ] , [x%u", &v, &i1, &n) == 3)
            k = 3;
        if (k < 3 || v < 12 || v > 15 || i1 > 15 || n > 30 ||
            (k >= 4 && i2 != i1))
            return as::error_report(a, "invalid za operand");
        w = (mn[0] == 'l' ? 0xe1000000u : 0xe1200000u) | (v - 12) << 13 |
            n << 5 | i1;
        goto put;
    }
    while (p < e) {
        if (nop >= AS_OPERANDS_MAX)
            return as::error_report(a, "too many operands");
        A64Op *op = &ops[static_cast<size_t>(nop++)];
        memset(op, 0, sizeof *op);
        char c = *p;
        if (c == '[') {
            if (parse_mem(a, &p, e, op))
                return -1;
        } else if (c == '{') {
            p = as::whitespace_skip(p + 1, e);
            op->kind = A64oList;
            int first = 1;
            for (;;) {
                const char *t = p;
                while (p < e &&
                       as::char_is_identifier(static_cast<unsigned char>(*p)))
                    p++;
                A64Op r{};
                if (!parse_reg(a, t, static_cast<size_t>(p - t), &r, 0) ||
                    !(r.kind == A64oVreg ||
                      (r.kind == A64oReg && r.cls == A64Z && r.arr)))
                    return as::error_report(a, "vector register expected");
                if (first) {
                    op->reg = r.reg;
                    op->arr = r.arr;
                    if (r.kind == A64oReg) {
                        op->cls = A64Z;
                    } else {
                        op->cls = A64V;
                    }
                    op->nregs = 1;
                    first = 0;
                } else
                    op->nregs++;
                p = as::whitespace_skip(p, e);
                if (p < e && *p == '-') {
                    p = as::whitespace_skip(p + 1, e);
                    t = p;
                    while (p < e && as::char_is_identifier(
                                        static_cast<unsigned char>(*p)))
                        p++;
                    A64Op r2{};
                    if (!parse_reg(a, t, static_cast<size_t>(p - t), &r2, 0) ||
                        r2.kind != (op->cls == A64Z ? A64oReg : A64oVreg))
                        return as::error_report(a, "vector register expected");
                    op->nregs =
                        static_cast<uint8_t>(((r2.reg - op->reg) & 31) + 1);
                    p = as::whitespace_skip(p, e);
                }
                if (p < e && *p == ',') {
                    p = as::whitespace_skip(p + 1, e);
                    continue;
                }
                break;
            }
            if (p >= e || *p != '}')
                return as::error_report(a, "'}' expected");
            p = as::whitespace_skip(p + 1, e);
            if (p < e && *p == '[') {
                int64_t ix = 0;
                p++;
                if (as::expression_absolute_parse(a, &p, e, &ix))
                    return -1;
                p = as::whitespace_skip(p, e);
                if (p >= e || *p != ']')
                    return as::error_report(a, "']' expected");
                p++;
                op->idx = static_cast<uint8_t>(ix);
                op->hasidx = 1;
            }
        } else if (
            as::char_class[static_cast<uint8_t>(c)] &
            // NOLINTNEXTLINE(bugprone-branch-clone): the order they are tried
            as::AsCharOperandStart) { /* # : ( - + ~ digit */
            if (parse_imm(a, &p, e, op))
                return -1;
        } else if (as::char_is_identifier_start(
                       static_cast<unsigned char>(c))) {
            const char *t = p;
            while (p < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*p)))
                p++;
            auto tn = static_cast<size_t>(p - t);
            int k = 0;
            const char *q = as::whitespace_skip(p, e);
            parse_reg(a, t, tn, op, 0);
            if (label_pos(mn.data(), mlen, nop)) {
                /* only a symbol stands here, whatever it is named: a
				 * register (v1, x1, q0: beyond LLVM for branches, which take
				 * an SVE name z3 or p1) or an operand's keyword (all, lsl) */
                memset(op, 0, sizeof *op);
                p = t;
                if (parse_imm(a, &p, e, op))
                    return -1;
            } else if (op->kind) {
                if (op->kind == A64oReg && q < e && *q == '!') {
                    op->wb = 1;
                    p = q + 1;
                } else if (op->kind == A64oReg && op->cls == A64P &&
                           q + 1 < e && *q == '/' &&
                           ((q[1] | 32) == 'z' || (q[1] | 32) == 'm')) {
                    if ((q[1] | 32) == 'z') {
                        op->pq = 1;
                    } else {
                        op->pq = 2;
                    }
                    p = q + 2;
                } else if (op->kind == A64oReg && op->cls == A64Z && op->arr &&
                           q < e && *q == '[') { /* SVE Zn.T[i] */
                    int64_t ix = 0;
                    q++;
                    if (as::expression_absolute_parse(a, &q, e, &ix))
                        return -1;
                    q = as::whitespace_skip(q, e);
                    if (q >= e || *q != ']' || ix < 0 || ix > 63)
                        return as::error_report(a, "']' expected");
                    op->idx = static_cast<uint8_t>(ix);
                    op->hasidx = 1;
                    p = q + 1;
                } else if (op->kind == A64oVreg && q < e && *q == '[') {
                    int64_t ix = 0;
                    q++;
                    if (as::expression_absolute_parse(a, &q, e, &ix))
                        return -1;
                    q = as::whitespace_skip(q, e);
                    if (q >= e || *q != ']')
                        return as::error_report(a, "']' expected");
                    op->kind = A64oVelem;
                    op->idx = static_cast<uint8_t>(ix);
                    op->hasidx = 1;
                    p = q + 1;
                }
            } else if ((k = shift_kind(t, tn)) >= 0 &&
                       (q >= e || *q == '#' || *q == ',' || *q == '(' ||
                        as::char_is_digit(static_cast<unsigned char>(*q)))) {
                op->kind = A64oShift;
                op->shift = static_cast<uint8_t>(k);
                p = q;
                if (p < e && *p != ',') {
                    int64_t amt = 0;
                    if (*p == '#')
                        p++;
                    if (as::expression_absolute_parse(a, &p, e, &amt))
                        return -1;
                    op->imm = amt;
                    op->hasamt = 1;
                }
            } else if (tn == 3 && as::text_equals_ignore_case(t, 3, "mul") &&
                       q < e && *q == '#') { /* SVE: mul #imm */
                int64_t amt = 0;
                p = q + 1;
                if (as::expression_absolute_parse(a, &p, e, &amt))
                    return -1;
                op->kind = A64oShift;
                op->shift = A64Mul;
                op->imm = amt;
                op->hasamt = 1;
            } else if ((names || (nop >= 2 && as::sve_pattern(t, tn) >= 0)) &&
                       (q >= e || *q == ',')) {
                op->kind = A64oName;
                op->name = t;
                op->nlen = static_cast<uint32_t>(tn);
            } else {
                p = t;
                if (parse_imm(a, &p, e, op))
                    return -1;
            }
        } else if (c == '=') {
            p++;
            if (parse_imm(a, &p, e, op))
                return -1;
            op->kind = A64oImm;
            op->hash = 2; /* =expr */
        } else if (c == '"' || c == '.') {
            if (parse_imm(a, &p, e, op))
                return -1;
        } else
            return as::error_report(a, "unexpected token in operand");
        p = as::whitespace_skip(p, e);
        if (p >= e)
            break;
        if (*p != ',')
            return as::error_report(a, "unexpected token in argument list");
        p = as::whitespace_skip(p + 1, e);
    }
    /* ldr Rt, =expr: movz if it fits, else a constant-pool entry */
    if (nop == 2 && ops[1].kind == A64oImm && ops[1].hash == 2 &&
        !strcmp(mn.data(), "ldr") && ops[0].kind == A64oReg) {
        int x = ops[0].cls == A64X;
        if (!ops[1].hassym) {
            auto imm = static_cast<uint64_t>(ops[1].imm);
            unsigned sh = 0, maxsh = x ? 48 : 16;
            while (imm > 0xffff && std::countr_zero(imm) >= 16) {
                sh += 16;
                imm >>= 16;
            }
            if (sh <= maxsh && imm <= 0xffff) {
                memcpy(mn.data(), "movz", 5);
                mlen = 4;
                ops[1].imm = static_cast<int64_t>(imm);
                ops[1].v.c = static_cast<int64_t>(imm);
                ops[1].hash = 1;
                if (sh) {
                    memset(&ops[2], 0, sizeof ops[2]);
                    ops[2].kind = A64oShift;
                    ops[2].shift = A64Lsl;
                    ops[2].imm = sh;
                    ops[2].hasamt = 1;
                    nop = 3;
                }
                goto enc;
            }
        }
        uint32_t size_2 = 0;
        if (x) {
            size_2 = 8;
        } else {
            size_2 = 4;
        }
        uint32_t lab = pool_entry(a, ops[1].v, size_2);
        ops[1].v = VCC_LITERAL(as::Value, lab, 0, 0);
        ops[1].hassym = 1;
        ops[1].hash = 0;
        ops[1].imm = 0;
    }
enc:;
    if (a64_asm(mn.data(), mlen, ops.data(), nop, &w, &fx, &msg)) {
        if (as::trace_level != 2) {
            const char *selected = nullptr;
            if (msg) {
                selected = msg;
            } else {
                selected = "invalid instruction";
            }
            return as::error_report(a, "%s: %s", mn.data(), selected);
        }
        /* --trace-all: report and go on (finding every unsupported form at once) */
        const char *selected_2 = nullptr;
        if (msg) {
            selected_2 = msg;
        } else {
            selected_2 = "invalid";
        }
        printf("FAIL %s\t%.*s\n", selected_2, static_cast<int>(e - p0), p0);
        w = 0, fx.type = 0;
    }
put:;
    obj::ElfObj *o = a->object;
    obj::elf_code(o, a->fragment_current);
    uint64_t off = obj::elf_frag(o, a->fragment_current)->size;
    uint8_t *q = obj::elf_grow(o, a->fragment_current, 4);
    common::vbytes_store_u32(q, w);
    if (fx.type)
        obj::elf_fixup(o, a->fragment_current, off, q, fx.type, fx.v);
    if (as::trace_level)
        printf("%08x %d\t%.*s\n", w, fx.type != 0, static_cast<int>(e - p0),
               p0);
    return 0;
}

} // namespace as

} // extern "C++"
