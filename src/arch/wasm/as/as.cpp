/*
 * The WebAssembly assembler: LLVM's wasm `.s` text to the model of was.h,
 * which platform/wasm/wasm.cpp writes as an object.  Instructions are encoded
 * as they are read; operands that name symbols leave fixed-width LEB fields
 * and relocations, resolved when the object is laid out (as LLVM MC does:
 * a relocatable field is always 5 or 10 bytes).
 */
#include "common/literal.h"
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "was.h"
#include "common/fail.h"

/* ---------------- errors, buffers ---------------- */

int was_error(Wmod *m, const char *fmt, ...)
{
    va_list ap;
    int k = 0;

    if (m->err[0])
        return -1;
    if (m->line)
        k = snprintf(m->err, m->errcap, "line %u: ", m->line);
    if (k < 0 || (size_t)k >= m->errcap)
        k = 0;
    va_start(ap, fmt);
    vsnprintf(m->err + k, m->errcap - k, fmt, ap);
    va_end(ap);
    return -1;
}

#define GROW(p, n, c)                                                          \
    do {                                                                       \
        if ((n) >= (c)) {                                                      \
            (c) = (c) ? (c) * 2 : 16;                                          \
            (p) = (__typeof__(p))realloc((p), (size_t)(c) * sizeof(*(p)));     \
            if (!(p))                                                          \
                common::out_of_memory();                                       \
        }                                                                      \
    } while (0)

static void put8(vbuffer *b, uint8_t v)
{
    vbuffer_append(b, &v, 1);
}

static void uleb(vbuffer *b, uint64_t v)
{
    do {
        uint8_t c = v & 0x7f;

        v >>= 7;
        put8(b, c | (v ? 0x80 : 0));
    } while (v);
}

static void sleb(vbuffer *b, int64_t v)
{
    for (;;) {
        uint8_t c = v & 0x7f;

        v >>= 7;
        if ((v == 0 && !(c & 0x40)) || (v == -1 && (c & 0x40))) {
            put8(b, c);
            return;
        }
        put8(b, c | 0x80);
    }
}

/* n zero bytes of a padded LEB, filled in when laid out */
static void hole(vbuffer *b, int n)
{
    static const uint8_t z[10] = {0};

    vbuffer_append(b, z, n);
}

/* ---------------- symbols, signatures ---------------- */

static uint32_t hname(const char *s, size_t n)
{
    uint32_t h = 2166136261u;

    for (size_t i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

static void rehash(Wmod *m)
{
    uint32_t cap = m->htcap ? m->htcap * 2 : 1024;

    free(m->ht);
    m->ht = (uint32_t *)calloc(cap, sizeof(uint32_t));
    if (!m->ht)
        common::out_of_memory();
    m->htcap = cap;
    for (uint32_t i = 0; i < m->nsym; i++) {
        uint32_t j = hname(m->sym[i].name, m->sym[i].nlen) & (cap - 1);

        while (m->ht[j])
            j = (j + 1) & (cap - 1);
        m->ht[j] = i + 1;
    }
}

uint32_t was_sym(Wmod *m, const char *s, size_t n)
{
    uint32_t j;
    Wsym *y;

    if (2 * (m->nsym + 1) > m->htcap)
        rehash(m);
    for (j = hname(s, n) & (m->htcap - 1); m->ht[j];
         j = (j + 1) & (m->htcap - 1)) {
        y = &m->sym[m->ht[j] - 1];
        if (y->nlen == n && !memcmp(y->name, s, n))
            return m->ht[j] - 1;
    }
    GROW(m->sym, m->nsym, m->csym);
    y = &m->sym[m->nsym];
    memset(y, 0, sizeof *y);
    y->name = (char *)malloc(n + 1);
    memcpy(y->name, s, n);
    y->name[n] = 0;
    y->nlen = (uint32_t)n;
    y->kind = WsNone;
    y->sig = y->alias = y->seg = -1;
    y->temp = n >= 2 && s[0] == '.' && s[1] == 'L';
    m->ht[j] = ++m->nsym;
    return m->nsym - 1;
}

/* the order LLVM's MCAssembler sees symbols in: definitions, attribute
 * directives and uses in instructions and data */
void was_reg(Wmod *m, uint32_t s)
{
    if (m->sym[s].reg)
        return;
    m->sym[s].reg = true;
    GROW(m->reg, m->nreg, m->creg);
    m->reg[m->nreg++] = s;
}

uint32_t was_sig_intern(Wmod *m, const Wsig *s)
{
    for (uint32_t i = 0; i < m->nsig; i++)
        if (m->sig[i].np == s->np && m->sig[i].nr == s->nr &&
            !memcmp(m->sig[i].t, s->t, s->np + s->nr))
            return i;
    GROW(m->sig, m->nsig, m->csig);
    m->sig[m->nsig] = *s;
    return m->nsig++;
}

/* ---------------- the lexer ---------------- */

typedef struct Lx {
    const char *p, *e;
} Lx;

static void ws(Lx *l)
{
    while (l->p < l->e && (*l->p == ' ' || *l->p == '\t'))
        l->p++;
}

static bool idch(char c)
{
    return isalnum((unsigned char)c) || c == '_' || c == '.' || c == '$' ||
           c == '@';
}

/* an identifier (a symbol, mnemonic or type) */
static size_t ident(Lx *l, const char **s)
{
    ws(l);
    *s = l->p;
    if (l->p < l->e && *l->p == '"') {
        /* a quoted name */
        const char *q = ++l->p;

        while (l->p < l->e && *l->p != '"')
            l->p++;
        *s = q;
        if (l->p < l->e)
            l->p++;
        return (size_t)(l->p - q - 1);
    }
    while (l->p < l->e && idch(*l->p))
        l->p++;
    return (size_t)(l->p - *s);
}

static bool accept(Lx *l, char c)
{
    ws(l);
    if (l->p < l->e && *l->p == c) {
        l->p++;
        return true;
    }
    return false;
}

static bool at_end(Lx *l)
{
    ws(l);
    return l->p >= l->e || *l->p == '#';
}

static bool number(Lx *l, int64_t *v)
{
    const char *s;
    char buf[80];
    char *end;
    size_t n;
    bool neg = false;

    ws(l);
    s = l->p;
    if (s < l->e && (*s == '-' || *s == '+')) {
        neg = *s == '-';
        s++;
    }
    if (s >= l->e || !isdigit((unsigned char)*s))
        return false;
    n = 0;
    while (s + n < l->e && isalnum((unsigned char)s[n]) && n < sizeof buf - 1)
        n++;
    memcpy(buf, s, n);
    buf[n] = 0;
    errno = 0;
    *v = (int64_t)strtoull(buf, &end, 0);
    if (*end)
        return false;
    if (neg)
        *v = (int64_t)(0 - (uint64_t)*v);
    l->p = s + n;
    return true;
}

/* expr: number | sym [(+|-) number] | number + sym */
static bool expr(Wmod *m, Lx *l, int64_t *v, int32_t *sym)
{
    const char *s;
    size_t n;
    int64_t k;

    *v = 0;
    *sym = -1;
    if (number(l, v)) {
        if (accept(l, '+')) {
            n = ident(l, &s);
            if (!n)
                return false;
            *sym = (int32_t)was_sym(m, s, n);
        }
        return true;
    }
    n = ident(l, &s);
    if (!n)
        return false;
    *sym = (int32_t)was_sym(m, s, n);
    ws(l);
    if (l->p < l->e && (*l->p == '+' || *l->p == '-')) {
        bool neg = *l->p == '-';

        l->p++;
        if (!number(l, &k))
            return false;
        *v = neg ? -k : k;
    }
    return true;
}

static int valtype(const char *s, size_t n)
{
    if (n == 3 && !memcmp(s, "i32", 3))
        return WvI32;
    if (n == 3 && !memcmp(s, "i64", 3))
        return WvI64;
    if (n == 3 && !memcmp(s, "f32", 3))
        return WvF32;
    if (n == 3 && !memcmp(s, "f64", 3))
        return WvF64;
    if (n == 7 && !memcmp(s, "funcref", 7))
        return WvFuncref;
    return -1;
}

/* (t, ...) -> (t, ...) */
static int sigparse(Wmod *m, Lx *l, Wsig *g)
{
    memset(g, 0, sizeof *g);
    for (int part = 0; part < 2; part++) {
        if (part && !(accept(l, '-') && accept(l, '>')))
            return was_error(m, "expected -> in a signature");
        if (!accept(l, '('))
            return was_error(m, "expected ( in a signature");
        if (!accept(l, ')')) {
            do {
                const char *s;
                size_t n = ident(l, &s);
                int t = valtype(s, n);

                if (t < 0 || t == WvFuncref)
                    return was_error(m, "unknown value type '%.*s'", (int)n, s);
                if (g->np + g->nr >= sizeof g->t)
                    return was_error(m, "signature too long");
                g->t[g->np + g->nr] = (uint8_t)t;
                if (part)
                    g->nr++;
                else
                    g->np++;
            } while (accept(l, ','));
            if (!accept(l, ')'))
                return was_error(m, "expected ) in a signature");
        }
    }
    return 0;
}

/* ---------------- instructions ---------------- */

enum {
    INone,
    IBlock,
    ILabel,
    IBrtable,
    ICall,
    ICallind,
    ILocal,
    IGlobal,
    II32,
    II64,
    IF32,
    IF64,
    IMem,
    IMemidx,
    IMemidx2,
    IEnd,
    IEndfn,
    ITag,
};

typedef struct Winsn {
    const char *name;
    uint16_t op; /* 0xfcNN: the 0xfc prefix */
    uint8_t imm;
    uint8_t align; /* memory: natural alignment (log2) */
} Winsn;

static const Winsn insns[] = {
    {"unreachable", 0x00, INone, 0},
    {"nop", 0x01, INone, 0},
    {"block", 0x02, IBlock, 0},
    {"loop", 0x03, IBlock, 0},
    {"if", 0x04, IBlock, 0},
    {"else", 0x05, INone, 0},
    {"end_block", 0x0b, IEnd, 0},
    {"end_loop", 0x0b, IEnd, 0},
    {"end_if", 0x0b, IEnd, 0},
    {"end", 0x0b, IEnd, 0},
    {"end_function", 0x0b, IEndfn, 0},
    {"try", 0x06, IBlock, 0},
    {"catch", 0x07, ITag, 0},
    {"throw", 0x08, ITag, 0},
    {"rethrow", 0x09, ILabel, 0},
    {"end_try", 0x0b, IEnd, 0},
    {"delegate", 0x18, ILabel, 0},
    {"catch_all", 0x19, INone, 0},
    {"br", 0x0c, ILabel, 0},
    {"br_if", 0x0d, ILabel, 0},
    {"br_table", 0x0e, IBrtable, 0},
    {"return", 0x0f, INone, 0},
    {"call", 0x10, ICall, 0},
    {"call_indirect", 0x11, ICallind, 0},
    {"drop", 0x1a, INone, 0},
    {"select", 0x1b, INone, 0},
    {"i32.select", 0x1b, INone, 0},
    {"i64.select", 0x1b, INone, 0},
    {"f32.select", 0x1b, INone, 0},
    {"f64.select", 0x1b, INone, 0},
    {"local.get", 0x20, ILocal, 0},
    {"local.set", 0x21, ILocal, 0},
    {"local.tee", 0x22, ILocal, 0},
    {"global.get", 0x23, IGlobal, 0},
    {"global.set", 0x24, IGlobal, 0},
    {"i32.load", 0x28, IMem, 2},
    {"i64.load", 0x29, IMem, 3},
    {"f32.load", 0x2a, IMem, 2},
    {"f64.load", 0x2b, IMem, 3},
    {"i32.load8_s", 0x2c, IMem, 0},
    {"i32.load8_u", 0x2d, IMem, 0},
    {"i32.load16_s", 0x2e, IMem, 1},
    {"i32.load16_u", 0x2f, IMem, 1},
    {"i64.load8_s", 0x30, IMem, 0},
    {"i64.load8_u", 0x31, IMem, 0},
    {"i64.load16_s", 0x32, IMem, 1},
    {"i64.load16_u", 0x33, IMem, 1},
    {"i64.load32_s", 0x34, IMem, 2},
    {"i64.load32_u", 0x35, IMem, 2},
    {"i32.store", 0x36, IMem, 2},
    {"i64.store", 0x37, IMem, 3},
    {"f32.store", 0x38, IMem, 2},
    {"f64.store", 0x39, IMem, 3},
    {"i32.store8", 0x3a, IMem, 0},
    {"i32.store16", 0x3b, IMem, 1},
    {"i64.store8", 0x3c, IMem, 0},
    {"i64.store16", 0x3d, IMem, 1},
    {"i64.store32", 0x3e, IMem, 2},
    {"memory.size", 0x3f, IMemidx, 0},
    {"memory.grow", 0x40, IMemidx, 0},
    {"i32.const", 0x41, II32, 0},
    {"i64.const", 0x42, II64, 0},
    {"f32.const", 0x43, IF32, 0},
    {"f64.const", 0x44, IF64, 0},
    {"i32.eqz", 0x45, INone, 0},
    {"i32.eq", 0x46, INone, 0},
    {"i32.ne", 0x47, INone, 0},
    {"i32.lt_s", 0x48, INone, 0},
    {"i32.lt_u", 0x49, INone, 0},
    {"i32.gt_s", 0x4a, INone, 0},
    {"i32.gt_u", 0x4b, INone, 0},
    {"i32.le_s", 0x4c, INone, 0},
    {"i32.le_u", 0x4d, INone, 0},
    {"i32.ge_s", 0x4e, INone, 0},
    {"i32.ge_u", 0x4f, INone, 0},
    {"i64.eqz", 0x50, INone, 0},
    {"i64.eq", 0x51, INone, 0},
    {"i64.ne", 0x52, INone, 0},
    {"i64.lt_s", 0x53, INone, 0},
    {"i64.lt_u", 0x54, INone, 0},
    {"i64.gt_s", 0x55, INone, 0},
    {"i64.gt_u", 0x56, INone, 0},
    {"i64.le_s", 0x57, INone, 0},
    {"i64.le_u", 0x58, INone, 0},
    {"i64.ge_s", 0x59, INone, 0},
    {"i64.ge_u", 0x5a, INone, 0},
    {"f32.eq", 0x5b, INone, 0},
    {"f32.ne", 0x5c, INone, 0},
    {"f32.lt", 0x5d, INone, 0},
    {"f32.gt", 0x5e, INone, 0},
    {"f32.le", 0x5f, INone, 0},
    {"f32.ge", 0x60, INone, 0},
    {"f64.eq", 0x61, INone, 0},
    {"f64.ne", 0x62, INone, 0},
    {"f64.lt", 0x63, INone, 0},
    {"f64.gt", 0x64, INone, 0},
    {"f64.le", 0x65, INone, 0},
    {"f64.ge", 0x66, INone, 0},
    {"i32.clz", 0x67, INone, 0},
    {"i32.ctz", 0x68, INone, 0},
    {"i32.popcnt", 0x69, INone, 0},
    {"i32.add", 0x6a, INone, 0},
    {"i32.sub", 0x6b, INone, 0},
    {"i32.mul", 0x6c, INone, 0},
    {"i32.div_s", 0x6d, INone, 0},
    {"i32.div_u", 0x6e, INone, 0},
    {"i32.rem_s", 0x6f, INone, 0},
    {"i32.rem_u", 0x70, INone, 0},
    {"i32.and", 0x71, INone, 0},
    {"i32.or", 0x72, INone, 0},
    {"i32.xor", 0x73, INone, 0},
    {"i32.shl", 0x74, INone, 0},
    {"i32.shr_s", 0x75, INone, 0},
    {"i32.shr_u", 0x76, INone, 0},
    {"i32.rotl", 0x77, INone, 0},
    {"i32.rotr", 0x78, INone, 0},
    {"i64.clz", 0x79, INone, 0},
    {"i64.ctz", 0x7a, INone, 0},
    {"i64.popcnt", 0x7b, INone, 0},
    {"i64.add", 0x7c, INone, 0},
    {"i64.sub", 0x7d, INone, 0},
    {"i64.mul", 0x7e, INone, 0},
    {"i64.div_s", 0x7f, INone, 0},
    {"i64.div_u", 0x80, INone, 0},
    {"i64.rem_s", 0x81, INone, 0},
    {"i64.rem_u", 0x82, INone, 0},
    {"i64.and", 0x83, INone, 0},
    {"i64.or", 0x84, INone, 0},
    {"i64.xor", 0x85, INone, 0},
    {"i64.shl", 0x86, INone, 0},
    {"i64.shr_s", 0x87, INone, 0},
    {"i64.shr_u", 0x88, INone, 0},
    {"i64.rotl", 0x89, INone, 0},
    {"i64.rotr", 0x8a, INone, 0},
    {"f32.abs", 0x8b, INone, 0},
    {"f32.neg", 0x8c, INone, 0},
    {"f32.ceil", 0x8d, INone, 0},
    {"f32.floor", 0x8e, INone, 0},
    {"f32.trunc", 0x8f, INone, 0},
    {"f32.nearest", 0x90, INone, 0},
    {"f32.sqrt", 0x91, INone, 0},
    {"f32.add", 0x92, INone, 0},
    {"f32.sub", 0x93, INone, 0},
    {"f32.mul", 0x94, INone, 0},
    {"f32.div", 0x95, INone, 0},
    {"f32.min", 0x96, INone, 0},
    {"f32.max", 0x97, INone, 0},
    {"f32.copysign", 0x98, INone, 0},
    {"f64.abs", 0x99, INone, 0},
    {"f64.neg", 0x9a, INone, 0},
    {"f64.ceil", 0x9b, INone, 0},
    {"f64.floor", 0x9c, INone, 0},
    {"f64.trunc", 0x9d, INone, 0},
    {"f64.nearest", 0x9e, INone, 0},
    {"f64.sqrt", 0x9f, INone, 0},
    {"f64.add", 0xa0, INone, 0},
    {"f64.sub", 0xa1, INone, 0},
    {"f64.mul", 0xa2, INone, 0},
    {"f64.div", 0xa3, INone, 0},
    {"f64.min", 0xa4, INone, 0},
    {"f64.max", 0xa5, INone, 0},
    {"f64.copysign", 0xa6, INone, 0},
    {"i32.wrap_i64", 0xa7, INone, 0},
    {"i32.trunc_f32_s", 0xa8, INone, 0},
    {"i32.trunc_f32_u", 0xa9, INone, 0},
    {"i32.trunc_f64_s", 0xaa, INone, 0},
    {"i32.trunc_f64_u", 0xab, INone, 0},
    {"i64.extend_i32_s", 0xac, INone, 0},
    {"i64.extend_i32_u", 0xad, INone, 0},
    {"i64.trunc_f32_s", 0xae, INone, 0},
    {"i64.trunc_f32_u", 0xaf, INone, 0},
    {"i64.trunc_f64_s", 0xb0, INone, 0},
    {"i64.trunc_f64_u", 0xb1, INone, 0},
    {"f32.convert_i32_s", 0xb2, INone, 0},
    {"f32.convert_i32_u", 0xb3, INone, 0},
    {"f32.convert_i64_s", 0xb4, INone, 0},
    {"f32.convert_i64_u", 0xb5, INone, 0},
    {"f32.demote_f64", 0xb6, INone, 0},
    {"f64.convert_i32_s", 0xb7, INone, 0},
    {"f64.convert_i32_u", 0xb8, INone, 0},
    {"f64.convert_i64_s", 0xb9, INone, 0},
    {"f64.convert_i64_u", 0xba, INone, 0},
    {"f64.promote_f32", 0xbb, INone, 0},
    {"i32.reinterpret_f32", 0xbc, INone, 0},
    {"i64.reinterpret_f64", 0xbd, INone, 0},
    {"f32.reinterpret_i32", 0xbe, INone, 0},
    {"f64.reinterpret_i64", 0xbf, INone, 0},
    {"i32.extend8_s", 0xc0, INone, 0},
    {"i32.extend16_s", 0xc1, INone, 0},
    {"i64.extend8_s", 0xc2, INone, 0},
    {"i64.extend16_s", 0xc3, INone, 0},
    {"i64.extend32_s", 0xc4, INone, 0},
    {"i32.trunc_sat_f32_s", 0xfc00, INone, 0},
    {"i32.trunc_sat_f32_u", 0xfc01, INone, 0},
    {"i32.trunc_sat_f64_s", 0xfc02, INone, 0},
    {"i32.trunc_sat_f64_u", 0xfc03, INone, 0},
    {"i64.trunc_sat_f32_s", 0xfc04, INone, 0},
    {"i64.trunc_sat_f32_u", 0xfc05, INone, 0},
    {"i64.trunc_sat_f64_s", 0xfc06, INone, 0},
    {"i64.trunc_sat_f64_u", 0xfc07, INone, 0},
    {"memory.copy", 0xfc0a, IMemidx2, 0},
    {"memory.fill", 0xfc0b, IMemidx, 0},
};

static const Winsn *insn_find(const char *s, size_t n)
{
    static uint16_t *
        ht; /* name hash -> insn + 1 (built once; races write the same values) */
    static uint32_t cap = 1024;
    static int built;
    uint32_t j;

    if (!__atomic_load_n(&built, __ATOMIC_ACQUIRE)) {
        uint16_t *t = (uint16_t *)calloc(cap, sizeof *t);

        if (!t)
            common::out_of_memory();
        for (uint32_t i = 0; i < sizeof insns / sizeof insns[0]; i++) {
            const char *nm = insns[i].name;

            for (j = hname(nm, strlen(nm)) & (cap - 1); t[j];
                 j = (j + 1) & (cap - 1))
                ;
            t[j] = (uint16_t)(i + 1);
        }
        ht = t;
        __atomic_store_n(&built, 1, __ATOMIC_RELEASE);
    }
    for (j = hname(s, n) & (cap - 1); ht[j]; j = (j + 1) & (cap - 1)) {
        const Winsn *w = &insns[ht[j] - 1];

        if (strlen(w->name) == n && !memcmp(w->name, s, n))
            return w;
    }
    return NULL;
}

/* ---------------- the assembler state ---------------- */

typedef struct Was {
    Wmod *m;
    int cur; /* 0 none, 1 a text section, 2 a data segment, 3 .init_array */
    uint32_t prio; /* .init_array's priority */
    bool custom;   /* the data segment is a custom section (m->cust) */
    int32_t seg;   /* the data segment */
    int32_t fn;    /* the function being assembled, -1 */
    int32_t label; /* the last label in the text section */
} Was;

static void rel_add(Wrel **r, uint32_t *n, uint32_t *c, uint8_t type,
                    uint32_t off, uint32_t sym, int64_t addend)
{
    GROW(*r, *n, *c);
    (*r)[(*n)++] = VCC_LITERAL(Wrel, type, off, sym, addend);
}

static void fn_rel(Was *a, uint8_t type, uint32_t sym, int64_t addend)
{
    Wfunc *f = &a->m->fn[a->fn];

    rel_add(&f->rel, &f->nrel, &f->crel, type, (uint32_t)f->body.n, sym,
            addend);
}

static uint32_t sym_use(Was *a, uint32_t s, int kind)
{
    Wsym *y = &a->m->sym[s];

    was_reg(a->m, s);
    y->used_reloc = true;
    if (kind != WsNone && y->kind == WsNone)
        y->kind = (uint8_t)kind;
    return s;
}

static int instruction(Was *a, const Winsn *w, Lx *l)
{
    Wmod *m = a->m;
    Wfunc *f = &m->fn[a->fn];
    vbuffer *b = &f->body;
    int64_t v;
    int32_t s;
    const char *t;
    size_t n;

    if (w->op >= 0xfc00) {
        put8(b, 0xfc);
        uleb(b, w->op & 0xff);
    } else {
        put8(b, (uint8_t)w->op);
    }
    switch (w->imm) {
    case INone:
    case IEnd:
        break;
    case IEndfn:
        f->done = true;
        a->fn = -1;
        break;
    case IBlock: {
        int vt = -1;

        n = ident(l, &t);
        if (n) {
            vt = valtype(t, n);
            if (vt < 0 || vt == WvFuncref)
                return was_error(m, "unknown block type '%.*s'", (int)n, t);
        }
        put8(b, vt < 0 ? 0x40 : (uint8_t)vt);
        break;
    }
    case ILabel:
    case ILocal:
        if (!number(l, &v) || v < 0)
            return was_error(m, "%s: expected a number", w->name);
        uleb(b, (uint64_t)v);
        break;
    case IBrtable: {
        /* {a, b, ..., default} */
        int64_t d[1024];
        vbuffer tmp = {0};
        uint32_t k = 0;

        if (!accept(l, '{'))
            return was_error(m, "br_table: expected {");
        do {
            if (!number(l, &v) || v < 0)
                return was_error(m, "br_table: expected a depth");
            if (k < 1024)
                d[k] = v;
            else
                uleb(&tmp, (uint64_t)v);
            k++;
        } while (accept(l, ','));
        if (!accept(l, '}'))
            return was_error(m, "br_table: expected }");
        uleb(b, k - 1);
        for (uint32_t i = 0; i < k && i < 1024; i++)
            uleb(b, (uint64_t)d[i]);
        if (k > 1024) {
            vbuffer_append(b, tmp.p, tmp.n);
            free(tmp.p);
        }
        break;
    }
    case ICall:
        n = ident(l, &t);
        if (!n)
            return was_error(m, "call: expected a function");
        s = (int32_t)sym_use(a, was_sym(m, t, n), WsFunction);
        fn_rel(a, RFunctionIndexLeb, (uint32_t)s, 0);
        hole(b, 5);
        break;
    case ICallind: {
        Wsig g;
        uint32_t tab;

        ws(l);
        if (l->p < l->e && *l->p != '(') {
            n = ident(l, &t);
            if (!n || !accept(l, ','))
                return was_error(
                    m, "call_indirect: expected a table and a signature");
        } else {
            t = "__indirect_function_table";
            n = strlen(t);
        }
        tab = was_sym(m, t, n);
        if (sigparse(m, l, &g))
            return -1;
        {
            /* LLVM registers the signature (a temporary symbol) here, among the symbols */
            uint32_t si = was_sig_intern(m, &g);

            if (m->nci >= m->cci) {
                m->cci = m->cci ? 2 * m->cci : 16;
                m->ci_at =
                    (uint32_t *)realloc(m->ci_at, m->cci * sizeof(uint32_t));
                m->ci_sig =
                    (uint32_t *)realloc(m->ci_sig, m->cci * sizeof(uint32_t));
                if (!m->ci_at || !m->ci_sig)
                    common::out_of_memory();
            }
            m->ci_at[m->nci] = m->nreg;
            m->ci_sig[m->nci++] = si;
            fn_rel(a, RTypeIndexLeb, si, 0);
        }
        hole(b, 5);
        sym_use(a, tab, WsTable);
        fn_rel(a, RTableNumberLeb, tab, 0);
        hole(b, 5);
        break;
    }
    case ITag:
        n = ident(l, &t);
        if (!n)
            return was_error(m, "%s: expected a tag", w->name);
        s = (int32_t)sym_use(a, was_sym(m, t, n), WsTag);
        fn_rel(a, RTagIndexLeb, (uint32_t)s, 0);
        hole(b, 5);
        break;
    case IGlobal:
        n = ident(l, &t);
        if (!n)
            return was_error(m, "%s: expected a global", w->name);
        s = (int32_t)sym_use(a, was_sym(m, t, n), WsGlobal);
        fn_rel(a, RGlobalIndexLeb, (uint32_t)s, 0);
        hole(b, 5);
        break;
    case II32:
    case II64:
        if (!expr(m, l, &v, &s))
            return was_error(m, "%s: expected a number or a symbol", w->name);
        if (s < 0) {
            sleb(b, w->imm == II32 ? (int64_t)(int32_t)v : v);
            break;
        }
        sym_use(a, (uint32_t)s, WsNone);
        fn_rel(a, w->imm == II32 ? RAddrSleb : RAddrSleb64, (uint32_t)s, v);
        hole(b, w->imm == II32 ? 5 : 10);
        break;
    case IF32:
    case IF64: {
        const char *p;
        char buf[128];
        size_t k = 0;
        double d;

        ws(l);
        p = l->p;
        while (l->p < l->e && *l->p != ' ' && *l->p != '\t' && *l->p != '#' &&
               k < sizeof buf - 1)
            buf[k++] = *l->p++;
        buf[k] = 0;
        d = strtod(buf, NULL);
        (void)p;
        if (w->imm == IF32) {
            float x = (float)d;

            vbuffer_append(b, &x, 4);
        } else {
            vbuffer_append(b, &d, 8);
        }
        break;
    }
    case IMem: {
        int64_t off = 0, al = w->align;
        int32_t os = -1;

        if (!at_end(l)) {
            if (!expr(m, l, &off, &os))
                return was_error(m, "%s: expected an offset", w->name);
            if (accept(l, ':')) {
                n = ident(l, &t);
                if (n != 7 || memcmp(t, "p2align", 7) || !accept(l, '=') ||
                    !number(l, &al))
                    return was_error(m, "%s: expected :p2align=N", w->name);
            }
        }
        uleb(b, (uint64_t)al);
        if (os >= 0) {
            /* a symbol's address as the offset (clang -O0) */
            sym_use(a, (uint32_t)os, WsNone);
            fn_rel(a, m->w32 ? RMemoryAddrLeb : RMemoryAddrLeb64, (uint32_t)os,
                   off);
            hole(b, m->w32 ? 5 : 10);
        } else {
            uleb(b, (uint64_t)off);
        }
        break;
    }
    case IMemidx:
    case IMemidx2:
        for (int i = 0; i < (w->imm == IMemidx2 ? 2 : 1); i++) {
            v = 0;
            if (i)
                accept(l, ',');
            if (!at_end(l) && !number(l, &v))
                return was_error(m, "%s: expected a memory index", w->name);
            uleb(b, (uint64_t)v);
        }
        break;
    }
    if (!at_end(l))
        return was_error(m, "%s: unexpected '%.*s'", w->name,
                         (int)(l->e - l->p), l->p);
    return 0;
}

/* ---------------- data ---------------- */

static Wseg *curseg(Was *a)
{
    return a->custom ? &a->m->cust[a->seg] : &a->m->seg[a->seg];
}

static int data_value(Was *a, Lx *l, int size)
{
    Wmod *m = a->m;
    Wseg *g = curseg(a);

    do {
        int64_t v;
        int32_t s;

        if (!expr(m, l, &v, &s))
            return was_error(m, "expected a value");
        if (s >= 0) {
            if (a->custom)
                return was_error(m, "a symbol in a custom section");
            if (size != 8 && size != 4)
                return was_error(m, "a symbol in a %d-byte value", size);
            sym_use(a, (uint32_t)s, WsNone);
            rel_add(&g->rel, &g->nrel, &g->crel,
                    size == 8 ? RAddrI64 : RAddrI32, (uint32_t)g->data.n,
                    (uint32_t)s, v);
            v = 0;
        }
        vbuffer_append(&g->data, &v, (size_t)size); /* (little-endian host) */
    } while (accept(l, ','));
    return 0;
}

static int data_string(Was *a, Lx *l, bool nul)
{
    Wmod *m = a->m;
    vbuffer *b = &curseg(a)->data;

    do {
        if (!accept(l, '"'))
            return was_error(m, "expected a string");
        while (l->p < l->e && *l->p != '"') {
            int c = (unsigned char)*l->p++;

            if (c == '\\' && l->p < l->e) {
                c = (unsigned char)*l->p++;
                switch (c) {
                case 'n':
                    c = '\n';
                    break;
                case 't':
                    c = '\t';
                    break;
                case 'r':
                    c = '\r';
                    break;
                case 'b':
                    c = '\b';
                    break;
                case 'f':
                    c = '\f';
                    break;
                case 'v':
                    c = '\v';
                    break;
                case 'a':
                    c = '\a';
                    break;
                case 'x': {
                    int k = 0;

                    c = 0;
                    while (l->p < l->e && isxdigit((unsigned char)*l->p) &&
                           k++ < 2) {
                        int d = *l->p++;

                        c = c * 16 +
                            (isdigit(d) ? d - '0' : (tolower(d) - 'a' + 10));
                    }
                    break;
                }
                default:
                    if (c >= '0' && c <= '7') {
                        int k = 1;

                        c -= '0';
                        while (l->p < l->e && *l->p >= '0' && *l->p <= '7' &&
                               k++ < 3)
                            c = c * 8 + (*l->p++ - '0');
                    }
                    break;
                }
            }
            put8(b, (uint8_t)c);
        }
        if (!accept(l, '"'))
            return was_error(m, "unterminated string");
        if (nul)
            put8(b, 0);
    } while (accept(l, ','));
    return 0;
}

/* ---------------- directives ---------------- */

static int section(Was *a, const char *s, size_t n)
{
    Wmod *m = a->m;

    a->fn = -1;
    a->custom = false;
    if ((n >= 5 && !memcmp(s, ".text", 5) && (n == 5 || s[5] == '.'))) {
        a->cur = 1;
        a->label = -1;
        return 0;
    }
    if (n >= 11 && !memcmp(s, ".init_array", 11) && (n == 11 || s[11] == '.')) {
        /* not a segment: its pointers become the linking section's init functions */
        a->cur = 3;
        a->prio = 65535;
        if (n > 12) {
            a->prio = 0;
            for (size_t i = 12; i < n; i++) {
                if (s[i] < '0' || s[i] > '9' || a->prio > 6553500)
                    return was_error(m, "bad .init_array priority");
                a->prio = a->prio * 10 + (uint32_t)(s[i] - '0');
            }
        }
        return 0;
    }
    if (n > 16 && !memcmp(s, ".custom_section.", 16)) {
        uint32_t i;

        s += 16, n -= 16;
        for (i = 0; i < m->ncust; i++)
            if (strlen(m->cust[i].name) == n && !memcmp(m->cust[i].name, s, n))
                break;
        if (i == m->ncust) {
            GROW(m->cust, m->ncust, m->ccust);
            memset(&m->cust[i], 0, sizeof(Wseg));
            m->cust[i].name = (char *)malloc(n + 1);
            memcpy(m->cust[i].name, s, n);
            m->cust[i].name[n] = 0;
            m->ncust++;
        }
        a->cur = 2;
        a->custom = true;
        a->seg = (int32_t)i;
        return 0;
    }
    if (n >= 6 && (!memcmp(s, ".tdata", 6) || !memcmp(s, ".tbss", 5)))
        return was_error(m, "thread-local data is not supported yet");
    for (uint32_t i = 0; i < m->nseg; i++)
        if (strlen(m->seg[i].name) == n && !memcmp(m->seg[i].name, s, n)) {
            a->cur = 2;
            a->seg = (int32_t)i;
            return 0;
        }
    GROW(m->seg, m->nseg, m->cseg);
    memset(&m->seg[m->nseg], 0, sizeof(Wseg));
    m->seg[m->nseg].name = (char *)malloc(n + 1);
    memcpy(m->seg[m->nseg].name, s, n);
    m->seg[m->nseg].name[n] = 0;
    a->cur = 2;
    a->seg = (int32_t)m->nseg++;
    return 0;
}

static int sym_list(Was *a, Lx *l, void (*f)(Wsym *))
{
    do {
        const char *s;
        size_t n = ident(l, &s);
        uint32_t k;

        if (!n)
            return was_error(a->m, "expected a symbol");
        k = was_sym(a->m, s, n);
        was_reg(a->m, k);
        f(&a->m->sym[k]);
    } while (accept(l, ','));
    return 0;
}

static void set_global(Wsym *y)
{
    y->global = true;
}
static void set_weak(Wsym *y)
{
    y->weak = true;
}
static void set_hidden(Wsym *y)
{
    y->hidden = true;
}

static int directive(Was *a, const char *d, size_t dn, Lx *l)
{
    Wmod *m = a->m;
    const char *s;
    size_t n;
    int64_t v;
    int32_t sy;

#define IS(x) (dn == sizeof(x) - 1 && !memcmp(d, x, dn))
    if (IS(".section")) {
        ws(l);
        s = l->p;
        if (l->p < l->e && *l->p == '"') {
            n = ident(l, &s); /* a quoted name */
        } else {
            while (l->p < l->e && *l->p != ',' && *l->p != ' ' && *l->p != '\t')
                l->p++;
            n = (size_t)(l->p - s);
        }
        if (section(a, s, n))
            return -1;
        /* flags: S, a segment of strings */
        if (accept(l, ',') && accept(l, '"'))
            while (l->p < l->e && *l->p != '"')
                if (*l->p++ == 'S' && a->cur == 2 && !a->custom)
                    curseg(a)->flags |= 1;
        return 0;
    }
    if (IS(".text"))
        return section(a, ".text", 5);
    if (IS(".data"))
        return section(a, ".data", 5);
    if (IS(".bss"))
        return section(a, ".bss", 4);
    if (IS(".globl") || IS(".global"))
        return sym_list(a, l, set_global);
    if (IS(".weak"))
        return sym_list(a, l, set_weak);
    if (IS(".hidden"))
        return sym_list(a, l, set_hidden);
    if (IS(".type")) {
        n = ident(l, &s);
        if (!n || !accept(l, ','))
            return was_error(m, ".type: expected a symbol");
        sy = (int32_t)was_sym(m, s, n);
        was_reg(m, (uint32_t)sy);
        accept(l, '@');
        accept(l, '%');
        n = ident(l, &s);
        if (n == 8 && !memcmp(s, "function", 8))
            m->sym[sy].kind = WsFunction;
        else if (n == 6 && !memcmp(s, "object", 6) && m->sym[sy].kind == WsNone)
            m->sym[sy].kind = WsData;
        return 0;
    }
    if (IS(".functype")) {
        Wsig g;

        n = ident(l, &s);
        if (!n)
            return was_error(m, ".functype: expected a symbol");
        sy = (int32_t)was_sym(m, s, n);
        if (sigparse(m, l, &g))
            return -1;
        m->sym[sy].sig = (int32_t)was_sig_intern(m, &g);
        m->sym[sy].kind = WsFunction;
        if (a->cur == 1 && a->fn < 0 && a->label == sy) {
            /* the start of the function at the label */
            Wfunc *f;

            if (m->sym[sy].seg >= 0)
                return was_error(m, "function '%s' defined twice",
                                 m->sym[sy].name);
            GROW(m->fn, m->nfn, m->cfn);
            f = &m->fn[m->nfn];
            memset(f, 0, sizeof *f);
            f->sym = (uint32_t)sy;
            f->sig = m->sym[sy].sig;
            m->sym[sy].seg = (int32_t)m->nfn;
            a->fn = (int32_t)m->nfn++;
        }
        return 0;
    }
    if (IS(".local")) {
        if (a->fn < 0)
            return was_error(m, ".local outside a function");
        if (at_end(l))
            return 0;
        do {
            int t;

            n = ident(l, &s);
            t = valtype(s, n);
            if (t < 0 || t == WvFuncref)
                return was_error(m, ".local: unknown type '%.*s'", (int)n, s);
            put8(&m->fn[a->fn].locals, (uint8_t)t);
        } while (accept(l, ','));
        return 0;
    }
    if (IS(".globaltype")) {
        int t;

        n = ident(l, &s);
        if (!n || !accept(l, ','))
            return was_error(m, ".globaltype: expected a symbol and a type");
        sy = (int32_t)was_sym(m, s, n);
        n = ident(l, &s);
        t = valtype(s, n);
        if (t < 0 || t == WvFuncref)
            return was_error(m, ".globaltype: unknown type");
        m->sym[sy].kind = WsGlobal;
        m->sym[sy].gtype = (uint8_t)t;
        m->sym[sy].gmut = true;
        if (accept(l, ',')) {
            n = ident(l, &s);
            if (n == 9 && !memcmp(s, "immutable", 9))
                m->sym[sy].gmut = false;
        }
        return 0;
    }
    if (IS(".tagtype")) {
        Wsig g = {0};

        n = ident(l, &s);
        if (!n)
            return was_error(m, ".tagtype: expected a symbol");
        sy = (int32_t)was_sym(m, s, n);
        while (!at_end(l)) {
            int t;

            n = ident(l, &s);
            t = valtype(s, n);
            if (t < 0 || t == WvFuncref || g.np >= sizeof g.t)
                return was_error(m, ".tagtype: unknown type '%.*s'", (int)n, s);
            g.t[g.np++] = (uint8_t)t;
            accept(l, ',');
        }
        m->sym[sy].kind = WsTag;
        m->sym[sy].sig = (int32_t)was_sig_intern(m, &g);
        return 0;
    }
    if (IS(".tabletype")) {
        n = ident(l, &s);
        if (!n)
            return was_error(m, ".tabletype: expected a symbol");
        sy = (int32_t)was_sym(m, s, n);
        m->sym[sy].kind = WsTable;
        l->p = l->e;
        return 0;
    }
    if (IS(".size")) {
        n = ident(l, &s);
        if (!n || !accept(l, ','))
            return was_error(m, ".size: expected a symbol");
        sy = (int32_t)was_sym(m, s, n);
        if (!number(l, &v))
            return was_error(m, ".size: expected a number");
        m->sym[sy].size = (uint64_t)v;
        return 0;
    }
    if (IS(".set")) {
        int32_t t;

        n = ident(l, &s);
        if (!n || !accept(l, ','))
            return was_error(m, ".set: expected a symbol");
        sy = (int32_t)was_sym(m, s, n);
        n = ident(l, &s);
        if (!n)
            return was_error(m, ".set: expected a symbol");
        t = (int32_t)was_sym(m, s, n);
        m->sym[sy].alias = t;
        m->sym[sy].set = true;
        return 0;
    }
    if (IS(".p2align") || IS(".balign") || IS(".align")) {
        if (!number(l, &v) || v < 0)
            return was_error(m, "%.*s: expected a number", (int)dn, d);
        if (IS(".balign")) {
            int k = 0;

            while ((1ll << k) < v)
                k++;
            v = k;
        }
        if (a->cur == 2) {
            Wseg *g = curseg(a);

            if ((uint32_t)v > g->p2align)
                g->p2align = (uint32_t)v;
            while (g->data.n & (((size_t)1 << v) - 1))
                put8(&g->data, 0);
        }
        return 0;
    }
    if (IS(".no_dead_strip")) {
        /* kept by the linker: NO_STRIP (and EXPORTED, for emscripten) */
        const char *t;
        size_t tn = ident(l, &t);
        uint32_t k;

        if (!tn)
            return was_error(m, ".no_dead_strip: expected a symbol");
        k = was_sym(m, t, tn);
        was_reg(m, k);
        m->sym[k].nostrip = true;
        if (tn == 25 && !memcmp(t, "__indirect_function_table", 25))
            m->sym[k].kind = WsTable;
        return 0;
    }
    if (IS(".file") || IS(".ident") || IS(".addrsig") || IS(".addrsig_sym"))
        return 0;
    if (a->cur == 3) {
        /* .init_array: function pointers */
        if (!(IS(".quad") || IS(".int64") || IS(".long") || IS(".int32") ||
              IS(".int")))
            return was_error(m, "%.*s in .init_array", (int)dn, d);
        do {
            if (!expr(m, l, &v, &sy) || sy < 0 || v)
                return was_error(m, ".init_array: expected a function");
            sym_use(a, (uint32_t)sy, WsFunction);
            m->sym[sy].used_reloc = true;
            GROW(m->init, m->ninit, m->cinit);
            m->init[m->ninit++] =
                VCC_LITERAL(struct Winit, a->prio, (uint32_t)sy);
        } while (accept(l, ','));
        return 0;
    }
    /* data */
    if (a->cur != 2)
        return was_error(m, "%.*s outside a data section", (int)dn, d);
    if (IS(".byte") || IS(".int8"))
        return data_value(a, l, 1);
    if (IS(".short") || IS(".int16") || IS(".hword"))
        return data_value(a, l, 2);
    if (IS(".long") || IS(".int32") || IS(".int"))
        return data_value(a, l, 4);
    if (IS(".quad") || IS(".int64"))
        return data_value(a, l, 8);
    if (IS(".zero") || IS(".skip") || IS(".space")) {
        int64_t fill = 0;
        vbuffer *b = &curseg(a)->data;

        if (!number(l, &v) || v < 0)
            return was_error(m, "%.*s: expected a size", (int)dn, d);
        if (accept(l, ',') && !number(l, &fill))
            return was_error(m, "%.*s: expected a fill byte", (int)dn, d);
        for (int64_t i = 0; i < v; i++)
            put8(b, (uint8_t)fill);
        return 0;
    }
    if (IS(".ascii"))
        return data_string(a, l, false);
    if (IS(".asciz") || IS(".string"))
        return data_string(a, l, true);
#undef IS
    return was_error(m, "unknown directive '%.*s'", (int)dn, d);
}

/* ---------------- statements ---------------- */

static int label(Was *a, uint32_t s)
{
    Wmod *m = a->m;
    Wsym *y = &m->sym[s];

    if (y->defined)
        return was_error(m, "symbol '%s' defined twice", y->name);
    was_reg(m, s);
    y->defined = true;
    if (a->cur == 1) {
        if (a->fn >= 0)
            return was_error(m, "a label inside a function ('%s')", y->name);
        y->kind = WsFunction;
        a->label = (int32_t)s;
    } else if (a->cur == 2) {
        if (a->custom)
            return was_error(m, "a label in a custom section ('%s')", y->name);
        y->kind = WsData;
        y->seg = a->seg;
        y->off = curseg(a)->data.n;
    } else {
        return was_error(m, "a label outside a section ('%s')", y->name);
    }
    return 0;
}

static int statement(Was *a, const char *p, const char *e)
{
    Wmod *m = a->m;
    Lx l = {p, e};
    const char *s;
    size_t n;

    if (at_end(&l))
        return 0;
    n = ident(&l, &s);
    if (!n)
        return was_error(m, "syntax error: '%.*s'", (int)(e - p), p);
    ws(&l);
    if (l.p < l.e && *l.p == ':') {
        int r;

        l.p++;
        r = label(a, was_sym(m, s, n));
        if (r)
            return r;
        return statement(a, l.p, e);
    }
    if (l.p < l.e && *l.p == '=') {
        /* a = b */
        uint32_t x = was_sym(m, s, n);

        l.p++;
        n = ident(&l, &s);
        if (!n)
            return was_error(m, "expected a symbol after =");
        m->sym[x].alias = (int32_t)was_sym(m, s, n);
        was_reg(m, x);
        return 0;
    }
    if (s[0] == '.')
        return directive(a, s, n, &l);
    {
        const Winsn *w = insn_find(s, n);

        if (!w)
            return was_error(m, "unknown instruction '%.*s'", (int)n, s);
        if (a->fn < 0)
            return was_error(m, "instruction '%.*s' outside a function", (int)n,
                             s);
        return instruction(a, w, &l);
    }
}

static void mod_free(Wmod *m)
{
    for (uint32_t i = 0; i < m->nsym; i++)
        free(m->sym[i].name);
    for (uint32_t i = 0; i < m->nseg; i++) {
        free(m->seg[i].name);
        free(m->seg[i].data.p);
        free(m->seg[i].rel);
    }
    for (uint32_t i = 0; i < m->nfn; i++) {
        free(m->fn[i].locals.p);
        free(m->fn[i].body.p);
        free(m->fn[i].rel);
    }
    free(m->sym);
    free(m->ht);
    free(m->reg);
    free(m->ci_at);
    free(m->ci_sig);
    free(m->sig);
    free(m->seg);
    free(m->init);
    for (uint32_t i = 0; i < m->ncust; i++) {
        free(m->cust[i].name);
        free(m->cust[i].data.p);
    }
    free(m->cust);
    free(m->fn);
}

int wasm_assemble(const char *text, size_t len, int w32, uint8_t **out,
                  size_t *outlen, char *err, size_t errcap)
{
    Wmod m = {.err = err, .errcap = errcap, .w32 = w32 != 0};
    Was a = {.m = &m, .seg = -1, .fn = -1, .label = -1};
    const char *p = text, *e = text + len;
    vbuffer o = {0};
    int r = 0;

    err[0] = 0;
    while (p < e && !r) {
        const char *q = (const char *)memchr(p, '\n', (size_t)(e - p));
        const char *le = q ? q : e;

        m.line++;
        /* statements separated by ';' (outside strings) */
        {
            const char *st = p;
            bool str = false;

            for (const char *c = p; c < le && !r; c++) {
                if (*c == '"' && (c == p || c[-1] != '\\'))
                    str = !str;
                else if (!str && *c == '#')
                    break;
                else if (!str && *c == ';') {
                    r = statement(&a, st, c);
                    st = c + 1;
                }
            }
            if (!r) {
                const char *ce = st;

                str = false;
                while (ce < le) {
                    if (*ce == '"' && (ce == st || ce[-1] != '\\'))
                        str = !str;
                    else if (!str && *ce == '#')
                        break;
                    ce++;
                }
                r = statement(&a, st, ce);
            }
        }
        p = q ? q + 1 : e;
    }
    m.line = 0;
    if (!r && a.fn >= 0)
        r = was_error(&m, "function '%s' has no end_function",
                      m.sym[m.fn[a.fn].sym].name);
    if (!r)
        r = wasm_write(&m, &o);
    mod_free(&m);
    if (r) {
        free(o.p);
        return -1;
    }
    *out = (uint8_t *)o.p;
    *outlen = o.n;
    return 0;
}
