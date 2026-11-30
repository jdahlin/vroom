/* Wide constant values are constructed only while parsing. Published AST words
 * are immutable, including while emitters concurrently evaluate initializers. */
#include "common/literal.h"
#include "cc-internal.h"
#include "common/bigint.h"
#include "common/span.h"

static bool cc_bitint_value_is_valid(cc *c, const cc_value *v)
{
    return v->kind == CC_VALUE_BITINT && v->nbig && v->big <= c->nlist &&
           v->nbig <= c->nlist - v->big;
}
CC_PRIVATE bool cc_bitint_value_is_nonzero(cc *c, const cc_value *v)
{
    return cc_bitint_value_is_valid(c, v) &&
           common::vbi_nz(c->lists + v->big, v->nbig);
}
static uint32_t cc_bitint_words_store(cc *c, const uint32_t *a, size_t n)
{
    uint32_t at = c->nlist;
    memcpy(c->lists + at, a, n * 4);
    c->nlist += static_cast<uint32_t>(n);
    return at;
}
CC_PRIVATE uint32_t cc_bitint_node_new_words(cc *c, const uint32_t *a,
                                             ast_qualified_type t, uint32_t loc)
{
    uint32_t n = cc_node_new(c, AST_NODE_BITINT_NUMBER, t, loc);
    AST_NODE(n)->b = static_cast<uint32_t>(cc_type_size(c, t) / 4);
    AST_NODE(n)->a = cc_bitint_words_store(c, a, AST_NODE(n)->b);
    return n;
}
CC_PRIVATE uint32_t cc_bitint_node_new_integer(cc *c, i128 value,
                                               ast_qualified_type t,
                                               uint32_t loc)
{
    size_t n = static_cast<size_t>(cc_type_size(c, t) / 4);
    uint32_t *a = static_cast<uint32_t *>(calloc(n, 4));
    if (!a)
        cc_report_fatal(c, loc, "out of memory");
    for (size_t i = 0; i < n; i++)
        a[i] = i < 4
                   ? static_cast<uint32_t>(static_cast<u128>(value) >> (i * 32))
               : value < 0 ? UINT32_MAX
                           : 0;
    common::vbi_norm(a, n, cc_type_integer_bits(c, t), cc_type_is_signed(c, t));
    uint32_t out = cc_bitint_node_new_words(c, a, t, loc);
    free(a);
    return out;
}
CC_PRIVATE uint32_t cc_bitint_literal_parse(cc *c, const char *s, size_t len,
                                            unsigned base, bool unsign,
                                            uint32_t loc)
{
    size_t cap = len / 8 + 4;
    uint32_t *a = static_cast<uint32_t *>(calloc(cap, 4));
    if (!a)
        cc_report_fatal(c, loc, "out of memory");
    size_t used = 1;
    size_t start = base == 16 || base == 2 ? 2 : 0;
    for (size_t i = start; i < len; i++) {
        unsigned d;
        unsigned char ch = static_cast<unsigned char>(s[i]);
        if (ch == '\'')
            continue;
        if (ch >= '0' && ch <= '9')
            d = ch - '0';
        else if ((ch | 32) >= 'a' && (ch | 32) <= 'f')
            d = (ch | 32) - 'a' + 10;
        else
            break;
        uint64_t carry = d;
        for (auto &entry : common::vspan(a, used)) {
            carry += static_cast<uint64_t>(entry) * base;
            entry = static_cast<uint32_t>(carry);
            carry >>= 32;
        }
        if (carry)
            a[used++] = static_cast<uint32_t>(carry);
    }
    while (used > 1 && !a[used - 1])
        used--;
    unsigned bits = a[used - 1]
                        ? static_cast<unsigned>(
                              (used - 1) * 32 + 32 -
                              static_cast<size_t>(__builtin_clz(a[used - 1])))
                        : 1;
    bits += !unsign;
    if (bits > 8388608) {
        free(a);
        cc_report_fatal(
            c, loc,
            "bit-precise integer literal exceeds maximum supported width");
    }
    ast_qualified_type t = cc_type_bitint(c, bits, unsign);
    size_t n = static_cast<size_t>(cc_type_size(c, t) / 4);
    if (n > cap) {
        uint32_t *p = static_cast<uint32_t *>(realloc(a, n * 4));
        if (!p) {
            free(a);
            cc_report_fatal(c, loc, "out of memory");
        }
        a = p;
        memset(a + cap, 0, (n - cap) * 4);
    }
    common::vbi_norm(a, n, bits, !unsign);
    uint32_t out = cc_bitint_node_new_words(c, a, t, loc);
    free(a);
    return out;
}
static void cc_bitint_operand_load(cc *c, uint32_t *out, size_t n,
                                   const cc_value *v, ast_qualified_type t)
{
    if (v->kind == CC_VALUE_BITINT) {
        bool neg = cc_type_is_signed(c, t) &&
                   ((c->lists[v->big + v->nbig - 1] >> 31) != 0);
        common::vbi_copy(out, n, c->lists + v->big, v->nbig, neg);
    } else {
        bool neg = cc_type_is_signed(c, t) && v->i < 0;
        for (size_t i = 0; i < n; i++)
            out[i] =
                i < 4
                    ? static_cast<uint32_t>(static_cast<u128>(v->i) >> (i * 32))
                : neg ? UINT32_MAX
                      : 0;
    }
}
static void cc_bitint_result_store(cc *c, cc_value *v, uint32_t *a, size_t n,
                                   ast_qualified_type t, bool ice)
{
    common::vbi_norm(a, n, cc_type_integer_bits(c, t), cc_type_is_signed(c, t));
    memset(v, 0, sizeof(*v));
    v->kind = CC_VALUE_BITINT;
    v->ice = ice;
    v->big = cc_bitint_words_store(c, a, n);
    v->nbig = static_cast<uint32_t>(n);
    for (size_t i = 0; i < n && i < 4; i++)
        v->i = static_cast<i128>(static_cast<u128>(v->i) |
                                 (static_cast<u128>(a[i]) << (32 * i)));
}
/* Integer magnitude to floating point, rounded once in the destination
 * format. The low retained bit represents every discarded bit. */
static bool cc_bitint_to_float(cc *c, const cc_value *a,
                               ast_qualified_type from, ast_qualified_type to,
                               cc_value *v)
{
    if (!cc_bitint_value_is_valid(c, a))
        return false;
    size_t n = a->nbig;
    uint32_t *words = static_cast<uint32_t *>(malloc(n * 4));
    if (!words)
        return false;
    bool neg = cc_type_is_signed(c, from) && (c->lists[a->big + n - 1] >> 31);
    if (neg)
        common::vbi_neg(words, c->lists + a->big, n);
    else
        memcpy(words, c->lists + a->big, n * 4);
    size_t used = n;
    while (used && !words[used - 1])
        used--;
    unsigned bits =
        used ? static_cast<unsigned>(
                   (used - 1) * 32 + 32 -
                   static_cast<size_t>(__builtin_clz(words[used - 1])))
             : 0;
    u128 m = 0;
    if (bits) {
        int shift = static_cast<int>(bits) - 116;
        for (unsigned j = 0; j < 116; j++) {
            int bit = static_cast<int>(j) + shift;
            if (bit >= 0 && static_cast<unsigned>(bit) < bits)
                m |= static_cast<u128>((words[bit / 32] >> (bit % 32)) & 1)
                     << j;
        }
        for (int bit = 0; bit < shift; bit++)
            if ((words[bit / 32] >> (bit % 32)) & 1) {
                m |= 1;
                break;
            }
    }
    free(words);
    memset(v, 0, sizeof(*v));
    v->kind = CC_VALUE_FLOAT;
    if (cc_type_is_float128(c, to)) {
        v->ld = true;
        v->q = common::softfloat_round_with_precision(
            neg, 16383 + static_cast<int>(bits) - 1, m,
            cc_float_precision_bits(c, to));
        v->f = common::softfloat_to_double(v->q);
        return true;
    }
    int k = AST_TYPE_KIND(c, to), p = k == AST_TYPE_FLOAT      ? 23
                                      : k == AST_TYPE_FLOAT16  ? 10
                                      : k == AST_TYPE_BFLOAT16 ? 7
                                                               : 52;
    int bias = k == AST_TYPE_FLOAT16                           ? 15
               : k == AST_TYPE_FLOAT || k == AST_TYPE_BFLOAT16 ? 127
                                                               : 1023;
    uint64_t raw = static_cast<uint64_t>(common::softfloat_round_to_integral(
        neg, bias + static_cast<int>(bits) - 1 - (112 - p), m, p,
        2 * bias + 1));
    if (k == AST_TYPE_FLOAT) {
        uint32_t u = static_cast<uint32_t>(raw);
        float f;
        memcpy(&f, &u, 4);
        v->f = f;
    } else if (k == AST_TYPE_FLOAT16)
        v->f = common::h_to_d(static_cast<uint16_t>(raw));
    else if (k == AST_TYPE_BFLOAT16)
        v->f = common::bf_to_d(static_cast<uint16_t>(raw));
    else
        memcpy(&v->f, &raw, 8);
    return true;
}
/* Truncate binary floating input into a wide integer. Undefined conversions
 * use the existing scalar evaluator's saturating convention, but never gain
 * constexpr/ICE provenance. */
static bool cc_bitint_from_float(uint32_t *out, size_t n, unsigned bits,
                                 bool sign, u128 q)
{
    int neg, e;
    u128 m;
    common::softfloat_unpack(q, &neg, &e, &m);
    e -= 16383;
    bool range =
        !common::softfloat_is_nan(q) && !common::softfloat_is_infinity(q);
    memset(out, 0, n * 4);
    if (common::softfloat_is_nan(q) || e < 0)
        return range;
    if (neg && !sign)
        range = false;
    if (e >= static_cast<int>(bits) - (sign ? 1 : 0)) {
        bool minimum = sign && neg && e == static_cast<int>(bits) - 1 &&
                       m == (static_cast<u128>(1) << 112);
        if (!minimum)
            range = false;
    }
    if (range) {
        for (unsigned j = 0; j < 113; j++)
            if ((m >> j) & 1) {
                int bit = static_cast<int>(j) + e - 112;
                if (bit >= 0 && static_cast<unsigned>(bit) < bits)
                    out[bit / 32] |= 1u << (bit % 32);
            }
        if (neg)
            common::vbi_neg(out, out, n);
    } else if (!(neg && !sign)) {
        unsigned top = bits - (sign ? 1 : 0);
        for (unsigned bit = 0; bit < top; bit++)
            out[bit / 32] |= 1u << (bit % 32);
        if (sign && neg) {
            memset(out, 0, n * 4);
            out[(bits - 1) / 32] = 1u << ((bits - 1) % 32);
        }
    }
    common::vbi_norm(out, n, bits, sign);
    return range;
}

/* Exactness constraints are checked before implicit constexpr conversion. */
CC_PRIVATE bool cc_bitint_conversion_is_exact(cc *c, const cc_value *v,
                                              ast_qualified_type from,
                                              ast_qualified_type to)
{
    if (!cc_bitint_value_is_valid(c, v))
        return false;
    size_t n = v->nbig;
    uint32_t *a = static_cast<uint32_t *>(malloc(n * 4));
    if (!a)
        return false;
    bool neg = cc_type_is_signed(c, from) && (c->lists[v->big + n - 1] >> 31);
    if (neg)
        common::vbi_neg(a, c->lists + v->big, n);
    else
        memcpy(a, c->lists + v->big, n * 4);
    size_t used = n;
    while (used && !a[used - 1])
        used--;
    unsigned bits = used ? static_cast<unsigned>(
                               (used - 1) * 32 + 32 -
                               static_cast<size_t>(__builtin_clz(a[used - 1])))
                         : 0;
    bool exact = true;
    if (cc_type_is_integer(c, to)) {
        unsigned limit = cc_type_integer_bits(c, to);
        bool sign = cc_type_is_signed(c, to);
        if (AST_TYPE_KIND(c, to) == AST_TYPE_BOOL)
            exact = bits <= 1;
        else if (neg && !sign)
            exact = false;
        else if (sign) {
            if (bits > limit - 1) {
                exact = neg && bits == limit;
                for (unsigned i = 0; exact && i + 1 < bits; i++)
                    if ((a[i / 32] >> (i % 32)) & 1)
                        exact = false;
            }
        } else
            exact = bits <= limit;
    } else if (cc_type_is_float(c, to)) {
        int k = AST_TYPE_KIND(c, to);
        unsigned precision =
            k == AST_TYPE_FLOAT16    ? 11
            : k == AST_TYPE_BFLOAT16 ? 8
            : k == AST_TYPE_FLOAT    ? 24
            : k == AST_TYPE_DOUBLE
                ? 53
                : static_cast<unsigned>(cc_float_precision_bits(c, to)) + 1;
        unsigned maximum = k == AST_TYPE_FLOAT16                           ? 16
                           : k == AST_TYPE_BFLOAT16 || k == AST_TYPE_FLOAT ? 128
                           : k == AST_TYPE_DOUBLE ? 1024
                                                  : 16384;
        exact = bits <= maximum;
        for (unsigned i = 0; exact && i + precision < bits; i++)
            if ((a[i / 32] >> (i % 32)) & 1)
                exact = false;
    }
    free(a);
    return exact;
}
CC_PRIVATE char *cc_bitint_value_format(cc *c, const cc_value *v,
                                        ast_qualified_type from)
{
    if (!cc_bitint_value_is_valid(c, v))
        return nullptr;
    size_t n = v->nbig;
    uint32_t *a = static_cast<uint32_t *>(malloc(n * 4));
    if (!a)
        return nullptr;
    bool neg = cc_type_is_signed(c, from) && (c->lists[v->big + n - 1] >> 31);
    if (neg)
        common::vbi_neg(a, c->lists + v->big, n);
    else
        memcpy(a, c->lists + v->big, n * 4);
    while (n > 1 && !a[n - 1])
        n--;
    char *text = static_cast<char *>(malloc(n * 8 + 4));
    if (!text) {
        free(a);
        return nullptr;
    }
    char *p = text;
    if (neg)
        *p++ = '-';
    *p++ = '0';
    *p++ = 'x';
    bool started = false;
    for (size_t i = n * 8; i--;) {
        unsigned digit = (a[i / 8] >> (4 * (i % 8))) & 15;
        if (digit || started || !i) {
            *p++ = "0123456789abcdef"[digit];
            started = true;
        }
    }
    *p = 0;
    free(a);
    return text;
}

/* Read-only cases: these may run in parallel data emitters. Arithmetic that
 * needs new words is folded by cc_bitint_node_fold during parser construction. */
CC_PRIVATE bool cc_bitint_read_eval(cc *c, uint32_t n, cc_value *v)
{
    const node *x = AST_NODE(n);
    cc_value a, b;
    if (x->op == AST_NODE_BITINT_NUMBER) {
        if (!x->b || x->a > c->nlist || x->b > c->nlist - x->a)
            return false;
        memset(v, 0, sizeof(*v));
        v->kind = CC_VALUE_BITINT;
        v->ice = !(x->aux & AST_NUMBER_NOT_ICE);
        v->big = x->a;
        v->nbig = x->b;
        for (uint32_t i = 0; i < x->b && i < 4; i++)
            v->i = static_cast<i128>(
                static_cast<u128>(v->i) |
                (static_cast<u128>(c->lists[x->a + i]) << (i * 32)));
        return true;
    }
    if (x->op == AST_NODE_CAST && cc_constant_eval(c, x->a, &a) &&
        a.kind == CC_VALUE_BITINT) {
        if (x->aux == AST_CAST_NOP && cc_type_is_bitint(c, x->ty) &&
            AST_NODE(x->a)->ty == x->ty) {
            *v = a;
            return true;
        }
        if (x->aux == AST_CAST_INTEGER_TO_FLOAT && cc_type_is_float(c, x->ty))
            return cc_bitint_to_float(c, &a, AST_NODE(x->a)->ty, x->ty, v);
        if (x->aux == AST_CAST_BOOL) {
            *v = VCC_LITERAL(cc_value, .kind = CC_VALUE_INTEGER, .ice = a.ice,
                             .i = cc_bitint_value_is_nonzero(c, &a));
            return true;
        }
        if (cc_type_is_integer(c, x->ty) && !cc_type_is_bitint(c, x->ty)) {
            *v = VCC_LITERAL(cc_value, .kind = CC_VALUE_INTEGER, .ice = a.ice,
                             .i = cc_constant_truncate(c, a.i, x->ty));
            return true;
        }
    }
    if (x->op == AST_NODE_UNARY && x->aux == lex::LEX_TOKEN_EXCLAMATION &&
        cc_constant_eval(c, x->a, &a) && a.kind == CC_VALUE_BITINT) {
        *v = VCC_LITERAL(cc_value, .kind = CC_VALUE_INTEGER, .ice = a.ice,
                         .i = !cc_bitint_value_is_nonzero(c, &a));
        return true;
    }
    if (x->op == AST_NODE_BINARY && !cc_type_is_bitint(c, x->ty) &&
        cc_constant_eval(c, x->a, &a) && cc_constant_eval(c, x->b, &b) &&
        a.kind == CC_VALUE_BITINT && b.kind == CC_VALUE_BITINT &&
        a.nbig == b.nbig) {
        bool sa = cc_type_is_signed(c, AST_NODE(x->a)->ty),
             na = sa && (c->lists[a.big + a.nbig - 1] >> 31),
             nb = sa && (c->lists[b.big + b.nbig - 1] >> 31);
        int cmp = na != nb ? (na ? -1 : 1)
                           : common::vbi_cmp(c->lists + a.big, c->lists + b.big,
                                             a.nbig);
        i128 out;
        switch (x->aux) {
        case lex::LEX_TOKEN_EQUAL_EQUAL:
            out = cmp == 0;
            break;
        case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
            out = cmp != 0;
            break;
        case lex::LEX_TOKEN_LESS:
            out = cmp < 0;
            break;
        case lex::LEX_TOKEN_LESS_EQUAL:
            out = cmp <= 0;
            break;
        case lex::LEX_TOKEN_GREATER:
            out = cmp > 0;
            break;
        case lex::LEX_TOKEN_GREATER_EQUAL:
            out = cmp >= 0;
            break;
        default:
            return false;
        }
        *v = VCC_LITERAL(cc_value, .kind = CC_VALUE_INTEGER,
                         .ice = a.ice && b.ice, .i = out);
        return true;
    }
    return false;
}
CC_PRIVATE uint32_t cc_bitint_node_fold(cc *c, uint32_t node_index)
{
    const node *x = AST_NODE(node_index);
    ast_qualified_type to = x->ty;
    bool large = cc_type_is_bitint(c, to);
    cc_value a, b, v;
    if (x->op != AST_NODE_CAST && x->op != AST_NODE_UNARY &&
        x->op != AST_NODE_BINARY)
        return node_index;
    if (!large && !cc_type_is_bitint(c, AST_NODE(x->a)->ty) &&
        (x->op != AST_NODE_BINARY || !cc_type_is_bitint(c, AST_NODE(x->b)->ty)))
        return node_index;
    bool grammar =
        cc_constexpr_initializer_is_ok(c, x->a) &&
        (x->op != AST_NODE_BINARY || cc_constexpr_initializer_is_ok(c, x->b));
    if (cc_bitint_read_eval(c, node_index, &v) && v.kind == CC_VALUE_INTEGER) {
        uint32_t result = cc_node_integer_new(c, v.i, to, x->loc);
        AST_NODE(result)->aux |= (!v.ice ? AST_NUMBER_NOT_ICE : 0) |
                                 (!grammar ? AST_NUMBER_NOT_CONSTEXPR : 0);
        return result;
    }
    if (!large || !cc_constant_eval(c, x->a, &a) ||
        (a.kind != CC_VALUE_INTEGER && a.kind != CC_VALUE_BITINT &&
         !(x->op == AST_NODE_CAST && a.kind == CC_VALUE_FLOAT)))
        return node_index;
    size_t n = static_cast<size_t>(cc_type_size(c, to) / 4);
    uint32_t *buf = static_cast<uint32_t *>(calloc(n * 4 + 2, 4));
    if (!buf)
        cc_report_fatal(c, x->loc, "out of memory");
    uint32_t *l = buf, *r = l + n, *out = r + n, *scratch = out + n;
    if (a.kind != CC_VALUE_FLOAT)
        cc_bitint_operand_load(c, l, n, &a, AST_NODE(x->a)->ty);
    bool ok = true, ice = a.ice;
    if (x->op == AST_NODE_CAST && a.kind == CC_VALUE_FLOAT) {
        bool valid = cc_bitint_from_float(
            out, n, cc_type_integer_bits(c, to), cc_type_is_signed(c, to),
            a.ld ? a.q : common::softfloat_of_double(a.f));
        ice = AST_NODE(x->a)->op == AST_NODE_FLOAT_NUMBER && valid;
        grammar &= valid;
    } else if (x->op == AST_NODE_CAST)
        memcpy(out, l, n * 4);
    else if (x->op == AST_NODE_UNARY) {
        switch (x->aux) {
        case lex::LEX_TOKEN_PLUS:
            memcpy(out, l, n * 4);
            break;
        case lex::LEX_TOKEN_MINUS:
            common::vbi_neg(out, l, n);
            break;
        case lex::LEX_TOKEN_TILDE:
            for (size_t i = 0; i < n; i++)
                out[i] = ~l[i];
            break;
        default:
            ok = false;
        }
    } else if (!cc_constant_eval(c, x->b, &b) ||
               (b.kind != CC_VALUE_INTEGER && b.kind != CC_VALUE_BITINT))
        ok = false;
    else {
        cc_bitint_operand_load(c, r, n, &b, AST_NODE(x->b)->ty);
        ice &= b.ice;
        switch (x->aux) {
        case lex::LEX_TOKEN_PLUS:
            common::vbi_add(out, l, r, n);
            break;
        case lex::LEX_TOKEN_MINUS:
            common::vbi_sub(out, l, r, n);
            break;
        case lex::LEX_TOKEN_STAR:
            common::vbi_mul(out, l, r, n);
            break;
        case lex::LEX_TOKEN_AMPERSAND:
        case lex::LEX_TOKEN_PIPE:
        case lex::LEX_TOKEN_CARET:
            for (size_t i = 0; i < n; i++)
                out[i] = x->aux == lex::LEX_TOKEN_AMPERSAND ? l[i] & r[i]
                         : x->aux == lex::LEX_TOKEN_PIPE    ? l[i] | r[i]
                                                            : l[i] ^ r[i];
            break;
        case lex::LEX_TOKEN_LESS_LESS:
        case lex::LEX_TOKEN_GREATER_GREATER: {
            bool high = false;
            for (size_t i = 2; i < n; i++)
                high |= r[i] != 0;
            uint64_t shift =
                r[0] | (n > 1 ? static_cast<uint64_t>(r[1]) << 32 : 0);
            if (high || shift >= cc_type_integer_bits(c, to)) {
                ok = false;
                break;
            }
            common::vbi_shift(out, l, n, shift,
                              x->aux == lex::LEX_TOKEN_GREATER_GREATER,
                              cc_type_is_signed(c, to) && (l[n - 1] >> 31));
            break;
        }
        case lex::LEX_TOKEN_SLASH:
        case lex::LEX_TOKEN_PERCENT: {
            bool neg = cc_type_is_signed(c, to) && (l[n - 1] >> 31),
                 neg2 = cc_type_is_signed(c, to) && (r[n - 1] >> 31);
            if (!common::vbi_nz(r, n)) {
                ok = false;
                break;
            }
            if (neg)
                common::vbi_neg(l, l, n);
            if (neg2)
                common::vbi_neg(r, r, n);
            uint32_t *division = static_cast<uint32_t *>(calloc(n * 2 + 2, 4));
            if (!division)
                cc_report_fatal(c, x->loc, "out of memory");
            common::vbi_div(out, division, l, r, n, division + n + 1);
            if (x->aux == lex::LEX_TOKEN_PERCENT)
                memcpy(out, division, n * 4);
            if (x->aux == lex::LEX_TOKEN_SLASH ? neg != neg2 : neg)
                common::vbi_neg(out, out, n);
            free(division);
            break;
        }
        default:
            ok = false;
        }
    }
    bool overflow = false;
    if (ok && cc_type_is_signed(c, to) && x->op != AST_NODE_CAST) {
        unsigned bits = cc_type_integer_bits(c, to), at = bits - 1;
        bool sa = (l[at / 32] >> (at % 32)) & 1,
             sb = (r[at / 32] >> (at % 32)) & 1,
             so = (out[at / 32] >> (at % 32)) & 1;
        if (x->op == AST_NODE_UNARY && x->aux == lex::LEX_TOKEN_MINUS)
            overflow = sa && so;
        else if (x->op == AST_NODE_BINARY && x->aux == lex::LEX_TOKEN_PLUS)
            overflow = sa == sb && so != sa;
        else if (x->op == AST_NODE_BINARY && x->aux == lex::LEX_TOKEN_MINUS)
            overflow = sa != sb && so != sa;
        else if (x->op == AST_NODE_BINARY && x->aux == lex::LEX_TOKEN_STAR) {
            uint32_t *full = static_cast<uint32_t *>(calloc(n * 6, 4));
            if (!full)
                cc_report_fatal(c, x->loc, "out of memory");
            common::vbi_copy(full, n * 2, l, n, sa);
            common::vbi_copy(full + n * 2, n * 2, r, n, sb);
            common::vbi_mul(full + n * 4, full, full + n * 2, n * 2);
            common::vbi_copy(full, n * 2, out, n, so);
            common::vbi_norm(full, n * 2, bits, true);
            overflow = memcmp(full, full + n * 4, n * 8) != 0;
            free(full);
        } else if (x->op == AST_NODE_BINARY && x->aux == lex::LEX_TOKEN_SLASH) {
            /* Division above uses magnitudes; a positive result with the sign bit
      set is the signed-minimum / -1 overflow. */
            overflow = cc_type_is_signed(c, AST_NODE(x->a)->ty) &&
                       a.kind == CC_VALUE_BITINT &&
                       (c->lists[a.big + a.nbig - 1] >> 31) &&
                       b.kind == CC_VALUE_BITINT &&
                       (c->lists[b.big + b.nbig - 1] >> 31) && so;
        }
    }
    if (overflow) {
        ice = false;
        grammar = false;
    }
    (void)scratch;
    uint32_t result = node_index;
    if (ok) {
        cc_bitint_result_store(c, &v, out, n, to, ice);
        result = cc_node_new(c, AST_NODE_BITINT_NUMBER, to, x->loc);
        AST_NODE(result)->a = v.big;
        AST_NODE(result)->b = v.nbig;
        AST_NODE(result)->aux = (!ice ? AST_NUMBER_NOT_ICE : 0) |
                                (!grammar ? AST_NUMBER_NOT_CONSTEXPR : 0);
        if (overflow) {
            AST_NODE(result)->flags |= AST_NODE_FLAG_OVERFLOW_REPORTED;
            if (!c->dead && !c->unevaluated &&
                !(AST_NODE(x->a)->flags & AST_NODE_FLAG_OVERFLOW_REPORTED) &&
                (x->op != AST_NODE_BINARY ||
                 !(AST_NODE(x->b)->flags & AST_NODE_FLAG_OVERFLOW_REPORTED))) {
                char *value = cc_bitint_value_format(c, &v, to);
                cc_report_warning(
                    c, "integer-overflow", true, nullptr, x->loc, nullptr, 0,
                    nullptr, 0,
                    "overflow in expression; result is %s with type '%s'",
                    value ? value : "<wide integer>", tyname(c, to));
                free(value);
            }
        }
    }
    free(buf);
    return result;
}
