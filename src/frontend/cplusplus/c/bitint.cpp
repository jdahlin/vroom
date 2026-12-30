/* Wide constant values are constructed only while parsing. Published AST words
 * are immutable, including while emitters concurrently evaluate initializers. */
module;

#include <algorithm>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

static bool bitint_value_is_valid(Context *c, const Value *v)
{
    return v->kind == ValueKind::Bitint && v->nbig && v->big <= c->nlist &&
           v->nbig <= c->nlist - v->big;
}
bool bitint_value_is_nonzero(Context *c, const Value *v)
{
    return bitint_value_is_valid(c, v) &&
           common::vbi_nz(c->lists + v->big, v->nbig);
}
static uint32_t bitint_words_store(Context *c, const uint32_t *a, size_t n)
{
    uint32_t at = c->nlist;
    memcpy(c->lists + at, a, n * 4);
    c->nlist += static_cast<uint32_t>(n);
    return at;
}
using BitintWords = LocalArray<uint32_t, 64>;

/* the magnitude of v, a value of type from; whether v is negative */
static bool bitint_magnitude(Context *c, const Value *v, AstQualifiedType from,
                             BitintWords *words)
{
    const uint32_t *value = c->lists + v->big;
    const size_t n = v->nbig;
    words->resize(n);
    if (type_is_signed(c, from) && (value[n - 1] >> 31)) {
        common::vbi_neg(words->data(), value, n);
        return true;
    }
    memcpy(words->data(), value, n * sizeof(uint32_t));
    return false;
}

/* the bits of words up to the highest one that is set */
static unsigned bitint_bit_width(const BitintWords &words)
{
    for (uint32_t n = words.size(); n; n--)
        if (words[n - 1])
            return n * 32 -
                   static_cast<unsigned>(std::countl_zero(words[n - 1]));
    return 0;
}

uint32_t bitint_node_new_words(Context *c, const uint32_t *a,
                               AstQualifiedType t, uint32_t loc)
{
    uint32_t n = node_new(c, AstNodeKind::BitintNumber, t, loc);
    node_at(c, n)->b = static_cast<uint32_t>(type_size(c, t) / 4);
    node_at(c, n)->a = bitint_words_store(c, a, node_at(c, n)->b);
    return n;
}
uint32_t bitint_node_new_integer(Context *c, I128 value, AstQualifiedType t,
                                 uint32_t loc)
{
    auto n = static_cast<size_t>(type_size(c, t) / 4);
    BitintWords words;
    words.resize(n);
    uint32_t *a = words.data();
    for (size_t i = 0; i < n; i++) {
        if (i < 4) {
            a[i] = static_cast<uint32_t>(static_cast<U128>(value) >> (i * 32));
        } else if (value < 0) {
            a[i] = UINT32_MAX;
        } else {
            a[i] = 0;
        }
    }
    common::vbi_norm(a, n, type_integer_bits(c, t), type_is_signed(c, t));
    return bitint_node_new_words(c, a, t, loc);
}
uint32_t bitint_literal_parse(Context *c, const char *s, size_t len,
                              unsigned base, bool unsign, uint32_t loc)
{
    common::vector<uint32_t> a;
    a.resize(static_cast<uint32_t>(len / 8 + 4));
    size_t used = 1;
    size_t start = base == 16 || base == 2 ? 2 : 0;
    for (size_t i = start; i < len; i++) {
        if (s[i] == '\'')
            continue;
        const int d = common::hex_digit_value(s[i]);
        if (d < 0)
            break;
        auto carry = static_cast<uint64_t>(d);
        for (auto &entry : common::vspan(a.data(), used)) {
            carry += static_cast<uint64_t>(entry) * base;
            entry = static_cast<uint32_t>(carry);
            carry >>= 32;
        }
        if (carry)
            a[used++] = static_cast<uint32_t>(carry);
    }
    while (used > 1 && !a[used - 1])
        used--;
    unsigned bits = 0;
    if (a[used - 1]) {
        bits = static_cast<unsigned>((used - 1) * 32 + 32 -
                                     static_cast<size_t>(std::countl_zero(
                                         static_cast<unsigned>(a[used - 1]))));
    } else {
        bits = 1;
    }
    bits += !unsign;
    if (bits > 8388608) {
        a.release();
        report_fatal(
            c, loc,
            "bit-precise integer literal exceeds maximum supported width");
    }
    AstQualifiedType t = type_bitint(c, bits, unsign);
    auto n = static_cast<size_t>(type_size(c, t) / 4);
    if (n > a.size())
        a.resize(static_cast<uint32_t>(n));
    common::vbi_norm(a.data(), n, bits, !unsign);
    uint32_t out = bitint_node_new_words(c, a.data(), t, loc);
    a.release();
    return out;
}
static void bitint_operand_load(Context *c, uint32_t *out, size_t n,
                                const Value *v, AstQualifiedType t)
{
    if (v->kind == ValueKind::Bitint) {
        bool neg = type_is_signed(c, t) &&
                   ((c->lists[v->big + v->nbig - 1] >> 31) != 0);
        common::vbi_copy(out, n, c->lists + v->big, v->nbig, neg);
    } else {
        bool neg = type_is_signed(c, t) && v->i < 0;
        for (size_t i = 0; i < n; i++) {
            if (i < 4) {
                out[i] =
                    static_cast<uint32_t>(static_cast<U128>(v->i) >> (i * 32));
            } else if (neg) {
                out[i] = UINT32_MAX;
            } else {
                out[i] = 0;
            }
        }
    }
}
static void bitint_result_store(Context *c, Value *v, uint32_t *a, size_t n,
                                AstQualifiedType t, bool ice)
{
    common::vbi_norm(a, n, type_integer_bits(c, t), type_is_signed(c, t));
    memset(v, 0, sizeof(*v));
    v->kind = ValueKind::Bitint;
    v->ice = ice;
    v->big = bitint_words_store(c, a, n);
    v->nbig = static_cast<uint32_t>(n);
    for (size_t i = 0; i < n && i < 4; i++)
        v->i = static_cast<I128>(static_cast<U128>(v->i) |
                                 (static_cast<U128>(a[i]) << (32 * i)));
}
/* Integer magnitude to floating point, rounded once in the destination
 * format. The low retained bit represents every discarded bit. */
static bool bitint_to_float(Context *c, const Value *a, AstQualifiedType from,
                            AstQualifiedType to, Value *v)
{
    if (!bitint_value_is_valid(c, a))
        return false;
    BitintWords words;
    const bool neg = bitint_magnitude(c, a, from, &words);
    const unsigned bits = bitint_bit_width(words);
    U128 m = 0;
    if (bits) {
        int shift = static_cast<int>(bits) - 116;
        for (unsigned j = 0; j < 116; j++) {
            int bit = static_cast<int>(j) + shift;
            if (bit >= 0 && static_cast<unsigned>(bit) < bits)
                m |= static_cast<U128>((words[bit / 32] >> (bit % 32)) & 1)
                     << j;
        }
        for (int bit = 0; bit < shift; bit++)
            if ((words[bit / 32] >> (bit % 32)) & 1) {
                m |= 1;
                break;
            }
    }
    memset(v, 0, sizeof(*v));
    v->kind = ValueKind::Float;
    if (type_is_float128(c, to)) {
        v->ld = true;
        v->q = common::softfloat_round_with_precision(
            neg, 16383 + static_cast<int>(bits) - 1, m,
            float_precision_bits(c, to));
        v->f = common::softfloat_to_double(v->q);
        return true;
    }
    const AstTypeKind k = type_kind(c, to);
    int p = k == AstTypeKind::Float      ? 23
            : k == AstTypeKind::Float16  ? 10
            : k == AstTypeKind::Bfloat16 ? 7
                                         : 52;
    int bias = k == AstTypeKind::Float16                               ? 15
               : k == AstTypeKind::Float || k == AstTypeKind::Bfloat16 ? 127
                                                                       : 1023;
    auto raw = static_cast<uint64_t>(common::softfloat_round_to_integral(
        neg, bias + static_cast<int>(bits) - 1 - (112 - p), m, p,
        2 * bias + 1));
    if (k == AstTypeKind::Float) {
        auto u = static_cast<uint32_t>(raw);
        float f = 0.0;
        memcpy(&f, &u, 4);
        v->f = f;
    } else if (k == AstTypeKind::Float16)
        v->f = common::h_to_d(static_cast<uint16_t>(raw));
    else if (k == AstTypeKind::Bfloat16)
        v->f = common::bf_to_d(static_cast<uint16_t>(raw));
    else
        memcpy(&v->f, &raw, 8);
    return true;
}
/* Truncate binary floating input into a wide integer. Undefined conversions
 * use the existing scalar evaluator's saturating convention, but never gain
 * constexpr/ICE provenance. */
static bool bitint_from_float(uint32_t *out, size_t n, unsigned bits, bool sign,
                              U128 q)
{
    int neg = 0, e = 0;
    U128 m = 0;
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
                       m == (static_cast<U128>(1) << 112);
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
bool bitint_conversion_is_exact(Context *c, const Value *v,
                                AstQualifiedType from, AstQualifiedType to)
{
    if (!bitint_value_is_valid(c, v))
        return false;
    BitintWords a;
    const bool neg = bitint_magnitude(c, v, from, &a);
    const unsigned bits = bitint_bit_width(a);
    bool exact = true;
    if (type_is_integer(c, to)) {
        unsigned limit = type_integer_bits(c, to);
        bool sign = type_is_signed(c, to);
        if (type_kind(c, to) == AstTypeKind::Bool)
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
    } else if (type_is_float(c, to)) {
        AstTypeKind k = type_kind(c, to);
        unsigned precision = 0;
        if (k == AstTypeKind::Float16) {
            precision = 11;
        } else if (k == AstTypeKind::Bfloat16) {
            precision = 8;
        } else if (k == AstTypeKind::Float) {
            precision = 24;
        } else if (k == AstTypeKind::Double) {
            precision = 53;
        } else {
            precision = static_cast<unsigned>(float_precision_bits(c, to)) + 1;
        }
        unsigned maximum = 0;
        if (k == AstTypeKind::Float16) {
            maximum = 16;
        } else if (k == AstTypeKind::Bfloat16 || k == AstTypeKind::Float) {
            maximum = 128;
        } else if (k == AstTypeKind::Double ||
                   (k == AstTypeKind::LongDouble && type_size(c, to) == 8)) {
            maximum = 1024;
        } else {
            maximum = 16384;
        }
        exact = bits <= maximum;
        for (unsigned i = 0; exact && i + precision < bits; i++)
            if ((a[i / 32] >> (i % 32)) & 1)
                exact = false;
    }
    return exact;
}
/* v in hexadecimal, for a diagnostic */
void bitint_value_format(Context *c, const Value *v, AstQualifiedType from,
                         common::Buffer *out)
{
    if (!bitint_value_is_valid(c, v)) {
        common::print(out, "<wide integer>");
        return;
    }
    BitintWords words;
    if (bitint_magnitude(c, v, from, &words))
        common::print(out, '-');
    common::print(out, "0x");
    for (unsigned digit = std::max((bitint_bit_width(words) + 3) / 4, 1u);
         digit--;)
        common::print(
            out,
            "0123456789abcdef"[(words[digit / 8] >> (4 * (digit % 8))) & 15]);
}

/* Read-only cases: these may run in parallel data emitters. Arithmetic that
 * needs new words is folded by cc_bitint_node_fold during parser construction. */
bool bitint_read_eval(Context *c, uint32_t n, Value *v)
{
    const Node *x = node_at(c, n);
    Value a{}, b{};
    if (x->op == AstNodeKind::BitintNumber) {
        if (!x->b || x->a > c->nlist || x->b > c->nlist - x->a)
            return false;
        memset(v, 0, sizeof(*v));
        v->kind = ValueKind::Bitint;
        v->ice = !(x->aux & AstNumberNotIce);
        v->big = x->a;
        v->nbig = x->b;
        for (uint32_t i = 0; i < x->b && i < 4; i++)
            v->i = static_cast<I128>(
                static_cast<U128>(v->i) |
                (static_cast<U128>(c->lists[x->a + i]) << (i * 32)));
        return true;
    }
    if (x->op == AstNodeKind::Cast && constant_eval(c, x->a, &a) &&
        a.kind == ValueKind::Bitint) {
        if (x->cast_kind() == AstCastKind::Nop && type_is_bitint(c, x->ty) &&
            node_at(c, x->a)->ty == x->ty) {
            *v = a;
            return true;
        }
        if (x->cast_kind() == AstCastKind::IntegerToFloat &&
            type_is_float(c, x->ty))
            return bitint_to_float(c, &a, node_at(c, x->a)->ty, x->ty, v);
        if (x->cast_kind() == AstCastKind::Bool) {
            *v = VCC_LITERAL(Value, .kind = ValueKind::Integer, .ice = a.ice,
                             .i = bitint_value_is_nonzero(c, &a));
            return true;
        }
        if (type_is_integer(c, x->ty) && !type_is_bitint(c, x->ty)) {
            *v = VCC_LITERAL(Value, .kind = ValueKind::Integer, .ice = a.ice,
                             .i = constant_truncate(c, a.i, x->ty));
            return true;
        }
    }
    if (x->op == AstNodeKind::Unary && x->aux == lex::LexTokenExclamation &&
        constant_eval(c, x->a, &a) && a.kind == ValueKind::Bitint) {
        *v = VCC_LITERAL(Value, .kind = ValueKind::Integer, .ice = a.ice,
                         .i = !bitint_value_is_nonzero(c, &a));
        return true;
    }
    if (x->op == AstNodeKind::Binary && !type_is_bitint(c, x->ty) &&
        constant_eval(c, x->a, &a) && constant_eval(c, x->b, &b) &&
        a.kind == ValueKind::Bitint && b.kind == ValueKind::Bitint &&
        a.nbig == b.nbig) {
        bool sa = type_is_signed(c, node_at(c, x->a)->ty),
             na = sa && (c->lists[a.big + a.nbig - 1] >> 31),
             nb = sa && (c->lists[b.big + b.nbig - 1] >> 31);
        int cmp = 0;
        if (na != nb) {
            if (na) {
                cmp = -1;
            } else {
                cmp = 1;
            }
        } else {
            cmp = common::vbi_cmp(c->lists + a.big, c->lists + b.big, a.nbig);
        }
        I128 out = 0;
        switch (x->aux) {
        case lex::LexTokenEqualEqual:
            out = cmp == 0;
            break;
        case lex::LexTokenExclamationEqual:
            out = cmp != 0;
            break;
        case lex::LexTokenLess:
            out = cmp < 0;
            break;
        case lex::LexTokenLessEqual:
            out = cmp <= 0;
            break;
        case lex::LexTokenGreater:
            out = cmp > 0;
            break;
        case lex::LexTokenGreaterEqual:
            out = cmp >= 0;
            break;
        default:
            return false;
        }
        *v = VCC_LITERAL(Value, .kind = ValueKind::Integer,
                         .ice = a.ice && b.ice, .i = out);
        return true;
    }
    return false;
}
uint32_t bitint_node_fold(Context *c, uint32_t node_index)
{
    const Node *x = node_at(c, node_index);
    AstQualifiedType to = x->ty;
    bool large = type_is_bitint(c, to);
    Value a{}, b{}, v{};
    if (x->op != AstNodeKind::Cast && x->op != AstNodeKind::Unary &&
        x->op != AstNodeKind::Binary)
        return node_index;
    if (!large && !type_is_bitint(c, node_at(c, x->a)->ty) &&
        (x->op != AstNodeKind::Binary ||
         !type_is_bitint(c, node_at(c, x->b)->ty)))
        return node_index;
    bool grammar =
        constexpr_initializer_is_ok(c, x->a) &&
        (x->op != AstNodeKind::Binary || constexpr_initializer_is_ok(c, x->b));
    if (bitint_read_eval(c, node_index, &v) && v.kind == ValueKind::Integer) {
        uint32_t result = node_integer_new(c, v.i, to, x->loc);
        node_at(c, result)->aux |= (!v.ice ? AstNumberNotIce : 0) |
                                   (!grammar ? AstNumberNotConstexpr : 0);
        return result;
    }
    if (!large || !constant_eval(c, x->a, &a) ||
        (a.kind != ValueKind::Integer && a.kind != ValueKind::Bitint &&
         !(x->op == AstNodeKind::Cast && a.kind == ValueKind::Float)))
        return node_index;
    auto n = static_cast<size_t>(type_size(c, to) / 4);
    BitintWords operands;
    operands.resize(n * 3);
    uint32_t *l = operands.data(), *r = l + n, *out = r + n;
    if (a.kind != ValueKind::Float)
        bitint_operand_load(c, l, n, &a, node_at(c, x->a)->ty);
    bool ok = true, ice = a.ice;
    if (x->op == AstNodeKind::Cast && a.kind == ValueKind::Float) {
        bool valid = bitint_from_float(
            out, n, type_integer_bits(c, to), type_is_signed(c, to),
            a.ld ? a.q : common::softfloat_of_double(a.f));
        ice = node_at(c, x->a)->op == AstNodeKind::FloatNumber && valid;
        grammar &= valid;
    } else if (x->op == AstNodeKind::Cast)
        memcpy(out, l, n * 4);
    else if (x->op == AstNodeKind::Unary) {
        switch (x->aux) {
        case lex::LexTokenPlus:
            memcpy(out, l, n * 4);
            break;
        case lex::LexTokenMinus:
            common::vbi_neg(out, l, n);
            break;
        case lex::LexTokenTilde:
            for (size_t i = 0; i < n; i++)
                out[i] = ~l[i];
            break;
        default:
            ok = false;
        }
    } else if (!constant_eval(c, x->b, &b) ||
               (b.kind != ValueKind::Integer && b.kind != ValueKind::Bitint))
        ok = false;
    else {
        bitint_operand_load(c, r, n, &b, node_at(c, x->b)->ty);
        ice &= b.ice;
        switch (x->aux) {
        case lex::LexTokenPlus:
            common::vbi_add(out, l, r, n);
            break;
        case lex::LexTokenMinus:
            common::vbi_sub(out, l, r, n);
            break;
        case lex::LexTokenStar:
            common::vbi_mul(out, l, r, n);
            break;
        case lex::LexTokenAmpersand:
        case lex::LexTokenPipe:
        case lex::LexTokenCaret:
            for (size_t i = 0; i < n; i++) {
                if (x->aux == lex::LexTokenAmpersand) {
                    out[i] = l[i] & r[i];
                } else if (x->aux == lex::LexTokenPipe) {
                    out[i] = l[i] | r[i];
                } else {
                    out[i] = l[i] ^ r[i];
                }
            }
            break;
        case lex::LexTokenLessLess:
        case lex::LexTokenGreaterGreater: {
            bool high = false;
            for (size_t i = 2; i < n; i++)
                high |= r[i] != 0;
            uint64_t shift =
                r[0] | (n > 1 ? static_cast<uint64_t>(r[1]) << 32 : 0);
            if (high || shift >= type_integer_bits(c, to)) {
                ok = false;
                break;
            }
            common::vbi_shift(out, l, n, shift,
                              x->aux == lex::LexTokenGreaterGreater,
                              type_is_signed(c, to) && (l[n - 1] >> 31));
            break;
        }
        case lex::LexTokenSlash:
        case lex::LexTokenPercent: {
            bool neg = type_is_signed(c, to) && (l[n - 1] >> 31),
                 neg2 = type_is_signed(c, to) && (r[n - 1] >> 31);
            if (!common::vbi_nz(r, n)) {
                ok = false;
                break;
            }
            if (neg)
                common::vbi_neg(l, l, n);
            if (neg2)
                common::vbi_neg(r, r, n);
            BitintWords division;
            division.resize(n * 2 + 2);
            common::vbi_div(out, division.data(), l, r, n,
                            division.data() + n + 1);
            if (x->aux == lex::LexTokenPercent)
                memcpy(out, division.data(), n * 4);
            if (x->aux == lex::LexTokenSlash ? neg != neg2 : neg)
                common::vbi_neg(out, out, n);
            break;
        }
        default:
            ok = false;
        }
    }
    bool overflow = false;
    if (ok && type_is_signed(c, to) && x->op != AstNodeKind::Cast) {
        unsigned bits = type_integer_bits(c, to), at = bits - 1;
        bool sa = (l[at / 32] >> (at % 32)) & 1,
             sb = (r[at / 32] >> (at % 32)) & 1,
             so = (out[at / 32] >> (at % 32)) & 1;
        if (x->op == AstNodeKind::Unary && x->aux == lex::LexTokenMinus)
            overflow = sa && so;
        else if (x->op == AstNodeKind::Binary && x->aux == lex::LexTokenPlus)
            overflow = sa == sb && so != sa;
        else if (x->op == AstNodeKind::Binary && x->aux == lex::LexTokenMinus)
            overflow = sa != sb && so != sa;
        else if (x->op == AstNodeKind::Binary && x->aux == lex::LexTokenStar) {
            BitintWords products;
            products.resize(n * 6);
            uint32_t *full = products.data();
            common::vbi_copy(full, n * 2, l, n, sa);
            common::vbi_copy(full + n * 2, n * 2, r, n, sb);
            common::vbi_mul(full + n * 4, full, full + n * 2, n * 2);
            common::vbi_copy(full, n * 2, out, n, so);
            common::vbi_norm(full, n * 2, bits, true);
            overflow = memcmp(full, full + n * 4, n * 8) != 0;
        } else if (x->op == AstNodeKind::Binary &&
                   x->aux == lex::LexTokenSlash) {
            /* Division above uses magnitudes; a positive result with the sign bit
      set is the signed-minimum / -1 overflow. */
            overflow = type_is_signed(c, node_at(c, x->a)->ty) &&
                       a.kind == ValueKind::Bitint &&
                       (c->lists[a.big + a.nbig - 1] >> 31) &&
                       b.kind == ValueKind::Bitint &&
                       (c->lists[b.big + b.nbig - 1] >> 31) && so;
        }
    }
    if (overflow) {
        ice = false;
        grammar = false;
    }
    uint32_t result = node_index;
    if (ok) {
        bitint_result_store(c, &v, out, n, to, ice);
        result = node_new(c, AstNodeKind::BitintNumber, to, x->loc);
        node_at(c, result)->a = v.big;
        node_at(c, result)->b = v.nbig;
        node_at(c, result)->aux = (!ice ? AstNumberNotIce : 0) |
                                  (!grammar ? AstNumberNotConstexpr : 0);
        if (overflow) {
            node_at(c, result)->flags |= AstNodeFlagOverflowReported;
            if (!c->dead && !c->unevaluated &&
                !(node_at(c, x->a)->flags & AstNodeFlagOverflowReported) &&
                (x->op != AstNodeKind::Binary ||
                 !(node_at(c, x->b)->flags & AstNodeFlagOverflowReported))) {
                common::OwnedBuffer value;
                bitint_value_format(c, &v, to, value.get());
                report_warning(
                    c, "integer-overflow", true, {}, x->loc, {}, {},
                    "overflow in expression; result is %s with type '%s'",
                    value.data(), tyname(c, to));
            }
        }
    }
    return result;
}

} // namespace cc

} // extern "C++"
