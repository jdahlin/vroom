/* __builtin_bit_cast: object representations, without numeric conversions.
 * Constant reads use bounded 128-bit windows. Padding remains unknown rather
 * than becoming a fabricated zero; no buffer proportional to an object size. */
module;

#include <array>
#include <stdint.h>
#include <string.h>
#include "common/softfloat.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

static U128 bit_cast_mask(unsigned n)
{
    if (n >= 128) {
        return ~static_cast<U128>(0);
    }
    if (n) {
        return (static_cast<U128>(1) << n) - 1;
    }
    return 0;
}

uint32_t bit_cast_build(Context *c, uint32_t loc)
{
    token_expect(c, lex::LexTokenLeftParen, "'('");
    AstQualifiedType to = type_name_parse(c);
    token_expect(c, lex::LexTokenComma, "','");
    uint32_t a = assignment_parse(c);
    token_expect_here(c, lex::LexTokenRightParen, "')'");
    AstQualifiedType from = node_at(c, a)->ty;
    if (!type_complete(c, to) || !type_complete(c, from) ||
        type_kind(c, to) == AstTypeKind::Void ||
        type_kind(c, from) == AstTypeKind::Function ||
        type_kind(c, to) == AstTypeKind::Function ||
        type_kind(c, to) == AstTypeKind::SveBuiltin ||
        type_kind(c, from) == AstTypeKind::SveBuiltin ||
        (type_at(c, to)->flags & AstTypeFlagVla) ||
        (type_at(c, from)->flags & AstTypeFlagVla)) {
        report_error(c, loc,
                     "__builtin_bit_cast requires complete object types of "
                     "constant size");
        return node_error_new(c, loc);
    }
    if (type_at(c, from)->flags & AstTypeFlagAtomic) {
        report_error(
            c, loc,
            "__builtin_bit_cast source type must be trivially copyable");
        return node_error_new(c, loc);
    }
    if (type_size(c, to) != type_size(c, from)) {
        report_error(c, loc,
                     "__builtin_bit_cast source and destination have "
                     "different sizes (%llu and %llu bytes)",
                     static_cast<unsigned long long>(type_size(c, from)),
                     static_cast<unsigned long long>(type_size(c, to)));
        return node_error_new(c, loc);
    }
    return cast_insert(c, a, ast_type_unqualified(to), AstCastKind::BitCast);
}

/* A whole bit_cast must be eligible even if only one target member is read. */
static bool bit_cast_type_is_eligible(Context *c, AstQualifiedType t,
                                      unsigned depth)
{
    if (depth > 128 || (ast_type_qualifiers(t) & AstQualifierVolatile))
        return false;
    AstTypeKind k = type_kind(c, t);
    if (k == AstTypeKind::Pointer || k == AstTypeKind::Union ||
        k == AstTypeKind::Function || k == AstTypeKind::SveBuiltin ||
        k == AstTypeKind::Void)
        return false;
    if (k == AstTypeKind::Array || k == AstTypeKind::Vector)
        return bit_cast_type_is_eligible(c, type_at(c, t)->base, depth + 1);
    if (k == AstTypeKind::Struct) {
        const Tag *g = &c->types.tags[type_at(c, t)->aux];
        for (const auto &entry : g->fields_range())
            if (!bit_cast_type_is_eligible(c, entry.ty, depth + 1))
                return false;
    }
    return true;
}

static uint32_t bit_cast_index_base(Context *c, const Node *index)
{
    uint32_t n = index->a;
    for (unsigned i = 0; i < 512; i++) {
        const Node *x = node_at(c, n);
        if (x->op == AstNodeKind::Cast &&
            x->cast_kind() == AstCastKind::PointerToPointer) {
            AstQualifiedType from = node_at(c, x->a)->ty;
            bool same = type_is_pointer(c, from) && type_is_pointer(c, x->ty) &&
                        type_is_compatible(
                            c, ast_type_unqualified(type_at(c, from)->base),
                            ast_type_unqualified(type_at(c, x->ty)->base));
            bool lane =
                index->c && type_is_vector(c, index->c) &&
                node_at(c, x->a)->op == AstNodeKind::Address &&
                type_is_vector(c, node_at(c, node_at(c, x->a)->a)->ty) &&
                type_is_compatible(
                    c, ast_type_unqualified(type_at(c, index->c)->base),
                    ast_type_unqualified(type_at(c, x->ty)->base));
            if (!same && !lane)
                break;
            n = x->a;
        } else if (x->op == AstNodeKind::Cast &&
                   (x->cast_kind() == AstCastKind::ArrayDecay ||
                    x->cast_kind() == AstCastKind::VectorAddress ||
                    x->cast_kind() == AstCastKind::Nop))
            n = x->a;
        else if (x->op == AstNodeKind::Address &&
                 (type_is_array(c, node_at(c, x->a)->ty) ||
                  type_is_vector(c, node_at(c, x->a)->ty)))
            n = x->a;
        else
            break;
    }
    return n;
}

/* Resolve initializer identity without synthesizing AST nodes. Union member
 * access must refer to the active initializer, even when its bytes overlap. */
static bool bit_cast_initializer_find(Context *c, uint32_t n, uint32_t *out,
                                      unsigned depth)
{
    if (!n) {
        *out = 0;
        return true;
    }
    if (depth > 512 || port::stack_guard_low())
        return false;
    const Node *x = node_at(c, n);
    if (x->op == AstNodeKind::Variable)
        return bit_cast_initializer_find(c, c->syms[x->a].body, out, depth + 1);
    if (x->op == AstNodeKind::CompoundLiteral ||
        (x->op == AstNodeKind::Cast && x->cast_kind() == AstCastKind::Nop))
        return bit_cast_initializer_find(c, x->a, out, depth + 1);
    if (x->op == AstNodeKind::Initializer || x->op == AstNodeKind::Zero) {
        if (x->op == AstNodeKind::Zero) {
            *out = 0;
        } else {
            *out = n;
        }
        return true;
    }
    if (x->op == AstNodeKind::Member) {
        uint32_t init = 0;
        if (!bit_cast_initializer_find(c, x->a, &init, depth + 1))
            return false;
        if (type_kind(c, node_at(c, x->a)->ty) == AstTypeKind::Union &&
            x->c != (init ? node_at(c, init)->a : 0))
            return false;
        return bit_cast_initializer_find(
            c,
            init && x->c < node_at(c, init)->c
                ? c->lists[node_at(c, init)->b + x->c]
                : 0,
            out, depth + 1);
    }
    if (x->op == AstNodeKind::Index) {
        uint32_t base = bit_cast_index_base(c, x), init = 0;
        Value ix{};
        if (!type_is_array(c, node_at(c, base)->ty) ||
            !constant_eval(c, x->b, &ix) || ix.kind != ValueKind::Integer ||
            ix.i < 0 ||
            static_cast<U128>(ix.i) >=
                type_array_length(c, node_at(c, base)->ty) ||
            !bit_cast_initializer_find(c, base, &init, depth + 1))
            return false;
        if (!init) {
            *out = 0;
            return true;
        }
        const Node *a = node_at(c, init);
        if (a->aux == 1) {
            for (uint32_t i = 0; i < a->c; i++) {
                const uint32_t *entry = &c->lists[a->b + i * 3];
                if (static_cast<U128>(ix.i) >= entry[0] &&
                    static_cast<U128>(ix.i) <= entry[1])
                    return bit_cast_initializer_find(c, entry[2], out,
                                                     depth + 1);
            }
            *out = 0;
            return true;
        }
        return bit_cast_initializer_find(
            c,
            static_cast<U128>(ix.i) < a->c
                ? c->lists[a->b + static_cast<uint32_t>(ix.i)]
                : 0,
            out, depth + 1);
    }
    return false;
}

static bool bit_cast_active_member(Context *c, const Node *x)
{
    if (type_kind(c, node_at(c, x->a)->ty) != AstTypeKind::Union)
        return true;
    uint32_t init = 0;
    return bit_cast_initializer_find(c, x->a, &init, 0) &&
           x->c == (init ? node_at(c, init)->a : 0);
}

/* Intermediate unsigned-byte objects may carry padding through a nested
 * bit_cast. A constexpr definition still requires every destination value bit
 * initialized; merely reading one known member does not read the padding. */
static bool bit_cast_grammar_check(Context *c, uint32_t n, unsigned depth,
                                   bool strict)
{
    if (!n)
        return true;
    if (depth > 512 || port::stack_guard_low())
        return false;
    const Node *x = node_at(c, n);
    if (x->op == AstNodeKind::Zero || x->op == AstNodeKind::Number ||
        x->op == AstNodeKind::FloatNumber)
        return true;
    if (x->op == AstNodeKind::String)
        return false;
    if (x->op == AstNodeKind::Variable) {
        const Sym *sym = &c->syms[x->a];
        if (!sym->body || (sym->flags & AstSymbolFlagInvalid))
            return false;
        if (!(sym->flags & AstSymbolFlagConstexpr) &&
            (strict ||
             (ast_type_qualifiers(sym->ty) &
              (AstQualifierConst | AstQualifierVolatile)) != AstQualifierConst))
            return false;
        if (node_at(c, sym->body)->op == AstNodeKind::String)
            return true;
        return bit_cast_grammar_check(c, sym->body, depth + 1, strict);
    }
    if (x->op == AstNodeKind::CompoundLiteral)
        return node_at(c, x->a)->op == AstNodeKind::String ||
               bit_cast_grammar_check(c, x->a, depth + 1, strict);
    if (x->op == AstNodeKind::Initializer) {
        for (uint32_t i = 0; i < x->c; i++) {
            if (x->aux == 2 && i != x->a)
                continue;
            uint32_t child = c->lists[x->b + (x->aux == 1 ? 3 * i + 2 : i)];
            if (child && node_at(c, child)->op == AstNodeKind::String)
                continue; /* initializer storage */
            if (!bit_cast_grammar_check(c, child, depth + 1, strict))
                return false;
        }
        return true;
    }
    if (x->op == AstNodeKind::Cast) {
        if (x->cast_kind() == AstCastKind::BitCast &&
            (!bit_cast_type_is_eligible(c, x->ty, 0) ||
             !bit_cast_type_is_eligible(c, node_at(c, x->a)->ty, 0)))
            return false;
        return bit_cast_grammar_check(c, x->a, depth + 1, strict);
    }
    if (x->op == AstNodeKind::LogicalAnd || x->op == AstNodeKind::LogicalOr) {
        Value test{};
        if (!bit_cast_grammar_check(c, x->a, depth + 1, strict) ||
            !constant_eval(c, x->a, &test))
            return false;
        bool yes = false;
        if (test.kind == ValueKind::Integer) {
            yes = test.i != 0;
        } else if (test.kind == ValueKind::Float) {
            if (test.ld) {
                yes = common::softfloat_is_nonzero(test.q);
            } else {
                yes = test.f != 0;
            }
        } else {
            yes = false;
        }
        return (x->op == AstNodeKind::LogicalAnd ? !yes : yes) ||
               bit_cast_grammar_check(c, x->b, depth + 1, strict);
    }
    if (x->op == AstNodeKind::Binary || x->op == AstNodeKind::Complex)
        return bit_cast_grammar_check(c, x->a, depth + 1, strict) &&
               bit_cast_grammar_check(c, x->b, depth + 1, strict);
    if (x->op == AstNodeKind::Conditional) {
        Value test{};
        if (!bit_cast_grammar_check(c, x->a, depth + 1, strict) ||
            !constant_eval(c, x->a, &test))
            return false;
        bool yes = false;
        if (test.kind == ValueKind::Integer) {
            yes = test.i != 0;
        } else if (test.kind == ValueKind::Float) {
            if (test.ld) {
                yes = common::softfloat_is_nonzero(test.q);
            } else {
                yes = test.f != 0;
            }
        } else {
            yes = false;
        }
        uint32_t selected = 0;
        if (yes) {
            if (x->b) {
                selected = x->b;
            } else {
                selected = x->a;
            }
        } else {
            selected = x->c;
        }
        return bit_cast_grammar_check(c, selected, depth + 1, strict);
    }
    if (x->op == AstNodeKind::Member && !bit_cast_active_member(c, x))
        return false;
    if (x->op == AstNodeKind::Unary || x->op == AstNodeKind::Member)
        return bit_cast_grammar_check(c, x->a, depth + 1, strict);
    if (x->op == AstNodeKind::Index)
        return bit_cast_grammar_check(c, bit_cast_index_base(c, x), depth + 1,
                                      strict) &&
               bit_cast_grammar_check(c, x->b, depth + 1, strict);
    if (x->op == AstNodeKind::Builtin &&
        (x->builtin_id() == BuiltinId::Convertvector ||
         x->builtin_id() == BuiltinId::Shufflevector)) {
        for (uint32_t i = 0; i < x->c; i++)
            if (!bit_cast_grammar_check(c, c->lists[x->b + i], depth + 1,
                                        strict))
                return false;
        return true;
    }
    if (type_is_vector(c, x->ty) && x->op != AstNodeKind::Zero)
        return false;
    return constexpr_initializer_is_ok(c, n);
}

static bool bit_cast_source_is_ok(Context *c, uint32_t n, unsigned depth)
{
    return bit_cast_grammar_check(c, n, depth, false);
}

/* Per-read validation memo: nested casts reuse the proof for each intermediate
 * representation. It is local to this invocation, never shared by emitters. */
struct BitCastState {
    common::Owned<common::unordered_set<uint32_t>> valid;
};

static bool bit_cast_read(BitCastState *, Context *, uint32_t, AstQualifiedType,
                          uint64_t, unsigned, U128 *, U128 *, unsigned);
static bool bit_cast_check(BitCastState *, Context *, uint32_t,
                           AstQualifiedType, uint64_t, unsigned, bool);
static bool bit_cast_lane_read(BitCastState *, Context *, uint32_t, uint64_t,
                               Value *, unsigned);

/* Put an overlapping part of a child object into the requested window. */
static bool bit_cast_part_copy(BitCastState *state, Context *c, uint32_t n,
                               AstQualifiedType t, uint64_t pos, uint64_t size,
                               uint64_t off, unsigned count, U128 *v,
                               U128 *known, unsigned depth)
{
    if (pos >= off + count || off >= pos + size)
        return true;
    uint64_t lo = pos > off ? pos : off,
             hi = pos + size < off + count ? pos + size : off + count;
    U128 a = 0, b = 0;
    if (!bit_cast_read(state, c, n, t, lo - pos, static_cast<unsigned>(hi - lo),
                       &a, &b, depth + 1))
        return false;
    auto shift = static_cast<unsigned>(lo - off);
    *v |= a << shift;
    *known |= b << shift;
    return true;
}

static bool bit_cast_encode(Context *c, AstQualifiedType t, Value cv, U128 *v,
                            unsigned *valid)
{
    *valid = static_cast<unsigned>(type_size(c, t) * 8);
    if (type_is_integer(c, t)) {
        if (cv.kind != ValueKind::Integer)
            return false;
        *valid = type_integer_bits(c, t);
        /* _Bool occupies a byte; representations other than 0 and 1 are invalid. */
        if (type_kind(c, t) == AstTypeKind::Bool)
            *valid = 8;
        *v = static_cast<U128>(cv.i) & bit_cast_mask(*valid);
        return true;
    }
    if (!type_is_float(c, t) || cv.kind != ValueKind::Float)
        return false;
    U128 q = cv.ld ? cv.q : common::softfloat_of_double(cv.f);
    if (cv.ld && common::softfloat_is_nan(q) && *valid <= 64) {
        *v = common::softfloat_nan_storage(
            q,
            type_kind(c, t) == AstTypeKind::Bfloat16 ? 7
            : *valid == 16                           ? 10
            : *valid == 32                           ? 23
                                                     : 52,
            type_kind(c, t) == AstTypeKind::Bfloat16 ? 8
            : *valid == 16                           ? 5
            : *valid == 32                           ? 8
                                                     : 11);
        return true;
    }
    if (type_kind(c, t) == AstTypeKind::Float16)
        *v = common::softfloat_to_half(q);
    else if (type_kind(c, t) == AstTypeKind::Bfloat16)
        *v = common::softfloat_to_bfloat16(q);
    else if (*valid == 32) {
        auto f = static_cast<float>(cv.f);
        uint32_t bits = 0;
        memcpy(&bits, &f, 4);
        *v = bits;
    } else if (*valid == 64) {
        uint64_t bits = 0;
        memcpy(&bits, &cv.f, 8);
        *v = bits;
    } else if (target_is_x86_64(c) && !c->o->microsoft_abi &&
               type_kind(c, t) == AstTypeKind::LongDouble) {
        std::array<uint8_t, 10> b;
        common::softfloat_to_x87(q, b.data());
        *v = 0;
        for (unsigned i = 0; i < 10; i++)
            *v |= static_cast<U128>(b[i]) << (i * 8);
        *valid = 80;
    } else
        *v = q;
    return true;
}

static bool bit_cast_scalar_read(BitCastState *state, Context *c, uint32_t n,
                                 AstQualifiedType t, U128 *v, unsigned *valid)
{
    Value cv{};
    if (n && !constant_eval(c, n, &cv) &&
        !bit_cast_lane_read(state, c, n, 0, &cv, 0))
        return false;
    if (!n) {
        if (type_is_float(c, t)) {
            cv.kind = ValueKind::Float;
        } else {
            cv.kind = ValueKind::Integer;
        }
    }
    return bit_cast_encode(c, t, cv, v, valid);
}

static bool bit_cast_read(BitCastState *state, Context *c, uint32_t n,
                          AstQualifiedType t, uint64_t off, unsigned count,
                          U128 *v, U128 *known, unsigned depth)
{
    *v = *known = 0;
    if (depth > 512 || port::stack_guard_low() || count > 128 ||
        off > type_size(c, t) * 8 || count > type_size(c, t) * 8 - off)
        return false;
    const Node *x{};
    if (n)
        x = node_at(c, n);
    if (x && x->op == AstNodeKind::Cast &&
        x->cast_kind() == AstCastKind::BitCast) {
        if (!bit_cast_type_is_eligible(c, x->ty, 0) ||
            !bit_cast_type_is_eligible(c, node_at(c, x->a)->ty, 0) ||
            !bit_cast_source_is_ok(c, x->a, depth + 1))
            return false;
        /* A byte may carry indeterminate padding, but an invalid bool or an
		 * indeterminate non-byte scalar cannot be hidden by another cast. */
        if (!state->valid.contains(n)) {
            if (!bit_cast_check(state, c, x->a, x->ty, 0, depth + 1, true))
                return false;
            state->valid.insert(n);
        }
        if (!bit_cast_read(state, c, x->a, node_at(c, x->a)->ty, off, count, v,
                           known, depth + 1))
            return false;
        U128 ignored = 0, value_bits = 0;
        if (!bit_cast_read(state, c, 0, x->ty, off, count, &ignored,
                           &value_bits, depth + 1))
            return false;
        *known &= value_bits;
        *v &= value_bits;
        return true;
    }
    if (x && x->op == AstNodeKind::Cast &&
        (x->cast_kind() == AstCastKind::Nop ||
         x->cast_kind() == AstCastKind::ArrayDecay))
        return bit_cast_read(state, c, x->a, node_at(c, x->a)->ty, off, count,
                             v, known, depth + 1);
    if (x && x->op == AstNodeKind::Variable) {
        const Sym *s = &c->syms[x->a];
        if (((s->flags & AstSymbolFlagConstexpr) == 0 &&
             (ast_type_qualifiers(s->ty) &
              (AstQualifierConst | AstQualifierVolatile)) !=
                 AstQualifierConst) ||
            !s->body || (s->flags & AstSymbolFlagInvalid))
            return false;
        /* The depth bound also bounds mutually recursive invalid initializers. */
        return bit_cast_read(state, c, s->body, s->ty, off, count, v, known,
                             depth + 1);
    }
    if (x && x->op == AstNodeKind::CompoundLiteral)
        return bit_cast_read(state, c, x->a, t, off, count, v, known,
                             depth + 1);
    if (x && x->op == AstNodeKind::Member) {
        if (!bit_cast_active_member(c, x))
            return false;
        const Field *f = node_member_field(c, x);
        if (!f->bitfield)
            return bit_cast_read(state, c, x->a, node_at(c, x->a)->ty,
                                 f->off + off, count, v, known, depth + 1);
        unsigned take = 0;
        if (off >= f->width) {
            take = 0;
        } else if (count < f->width - off) {
            take = count;
        } else {
            take = static_cast<unsigned>(f->width - off);
        }
        if (take && !bit_cast_read(state, c, x->a, node_at(c, x->a)->ty,
                                   f->off + off, take, v, known, depth + 1))
            return false;
        if (take < count) {
            U128 high = bit_cast_mask(count) & ~bit_cast_mask(take);
            if (!type_is_signed(c, f->ty))
                *known |= high;
            else {
                U128 sign = 0, sk = 0;
                if (!bit_cast_read(state, c, x->a, node_at(c, x->a)->ty,
                                   f->off + f->width - 1, 1, &sign, &sk,
                                   depth + 1))
                    return false;
                if (sk) {
                    *known |= high;
                    if (sign)
                        *v |= high;
                }
            }
        }
        return true;
    }
    if (x && x->op == AstNodeKind::Index) {
        Value ix{};
        uint32_t base = bit_cast_index_base(c, x);
        AstQualifiedType bt = node_at(c, base)->ty;
        if ((!type_is_array(c, bt) && !type_is_vector(c, bt)) ||
            !constant_eval(c, x->b, &ix) || ix.kind != ValueKind::Integer ||
            ix.i < 0)
            return false;
        uint64_t num = type_is_array(c, bt)  ? type_array_length(c, bt)
                       : type_at(c, bt)->ext ? type_at(c, bt)->ext
                                             : type_at(c, bt)->n;
        if (static_cast<U128>(ix.i) >= num)
            return false;
        bool packed = type_is_vector(c, bt) &&
                      type_kind(c, type_at(c, bt)->base) == AstTypeKind::Bool;
        if (packed) {
            if (off) {
                *known = bit_cast_mask(count);
                return true;
            }
            if (!bit_cast_read(state, c, base, bt, static_cast<uint64_t>(ix.i),
                               1, v, known, depth + 1))
                return false;
            *known |= bit_cast_mask(count) & ~static_cast<U128>(1);
            return true;
        }
        return bit_cast_read(state, c, base, bt,
                             static_cast<uint64_t>(ix.i) * type_size(c, t) * 8 +
                                 off,
                             count, v, known, depth + 1);
    }
    if (x && x->op == AstNodeKind::String) {
        const Cstr *s = &c->strs[x->a];
        for (unsigned i = 0; i < count; i++) {
            uint64_t b = off + i;
            if (b / 8 < static_cast<uint64_t>(s->n) * s->esz)
                *v |= static_cast<U128>(
                          (static_cast<unsigned char>(s->s[b / 8]) >> (b % 8)) &
                          1)
                      << i;
        }
        *known = bit_cast_mask(count);
        return true;
    }
    if (x && x->op == AstNodeKind::Zero)
        n = 0, x = {};
    AstTypeKind k = type_kind(c, t);
    if (k == AstTypeKind::Array || k == AstTypeKind::Vector) {
        AstQualifiedType et = type_at(c, t)->base;
        uint64_t es = type_size(c, et) * 8;
        bool packed =
            k == AstTypeKind::Vector && type_kind(c, et) == AstTypeKind::Bool;
        if (packed)
            es = 1;
        if (!es)
            return true;
        uint64_t num = k == AstTypeKind::Array ? type_array_length(c, t)
                       : type_at(c, t)->ext    ? type_at(c, t)->ext
                                               : type_at(c, t)->n;
        if (x && x->op == AstNodeKind::Cast &&
            x->cast_kind() == AstCastKind::Splat) {
            for (uint64_t i = off / es;
                 i < (off + count + es - 1) / es && i < num; i++)
                if (!bit_cast_part_copy(state, c, x->a, et, i * es, es, off,
                                        count, v, known, depth))
                    return false;
            return true;
        }
        if (x && x->op != AstNodeKind::Initializer) {
            for (uint64_t i = off / es;
                 i < (off + count + es - 1) / es && i < num; i++) {
                Value lane{};
                U128 raw = 0;
                unsigned valid = 0;
                if (!bit_cast_lane_read(state, c, n, i, &lane, depth + 1) ||
                    !bit_cast_encode(c, et, lane, &raw, &valid))
                    return false;
                uint64_t lo = i * es > off ? i * es : off,
                         hi = (i + 1) * es < off + count ? (i + 1) * es
                                                         : off + count;
                auto shift = static_cast<unsigned>(lo - off),
                     skip = static_cast<unsigned>(lo - i * es),
                     take = static_cast<unsigned>(hi - lo);
                *v |= ((raw >> skip) & bit_cast_mask(take)) << shift;
                *known |= ((bit_cast_mask(valid) >> skip) & bit_cast_mask(take))
                          << shift;
            }
            return true;
        }
        for (uint64_t i = off / es; i < (off + count + es - 1) / es && i < num;
             i++) {
            uint32_t child = 0;
            if (x)
                for (uint32_t j = 0; j < x->c; j++) {
                    if (x->aux == 1) {
                        const uint32_t *a = &c->lists[x->b + 3 * j];
                        if (a[0] <= i && i <= a[1])
                            child = a[2];
                    } else if (i == j)
                        child = c->lists[x->b + j];
                }
            if (!bit_cast_part_copy(state, c, child, et, i * es, es, off, count,
                                    v, known, depth))
                return false;
        }
        return true;
    }
    if (k == AstTypeKind::Struct || k == AstTypeKind::Union) {
        if (x && x->op != AstNodeKind::Initializer &&
            x->op != AstNodeKind::Complex)
            return false;
        const Tag *g = &c->types.tags[type_at(c, t)->aux];
        for (uint32_t i = 0; i < g->nfield; i++) {
            const Field *f = &g->f[i];
            if (f->bitfield && !f->name)
                continue;
            if (k == AstTypeKind::Union && i != (x ? x->a : 0))
                continue;
            uint32_t child = 0;
            if (x && x->op == AstNodeKind::Initializer && i < x->c)
                child = c->lists[x->b + i];
            if (x && x->op == AstNodeKind::Complex && i < 2) {
                if (i) {
                    child = x->b;
                } else {
                    child = x->a;
                }
            }
            if (!bit_cast_part_copy(state, c, child, f->ty, f->off,
                                    f->bitfield ? f->width
                                                : type_size(c, f->ty) * 8,
                                    off, count, v, known, depth))
                return false;
        }
        return true;
    }
    U128 bits = 0;
    unsigned valid = 0;
    if (!bit_cast_scalar_read(state, c, n, t, &bits, &valid))
        return false;
    if (off < 128) {
        *v = (bits >> off) & bit_cast_mask(count);
        *known = (bit_cast_mask(valid) >> off) & bit_cast_mask(count);
    }
    return true;
}

static bool bit_cast_bytes_read(BitCastState *state, Context *c, uint32_t n,
                                uint64_t off, unsigned len, unsigned char *data,
                                unsigned char *known)
{
    U128 v = 0, k = 0;
    if (len > 16 || !bit_cast_read(state, c, n, node_at(c, n)->ty, off * 8,
                                   len * 8, &v, &k, 0))
        return false;
    for (unsigned i = 0; i < len; i++)
        data[i] = static_cast<unsigned char>(v >> (8 * i)),
        known[i] = static_cast<unsigned char>(k >> (8 * i));
    return true;
}

static bool bit_cast_decode(Context *c, AstQualifiedType t, U128 raw, Value *v)
{
    unsigned bits = static_cast<unsigned>(type_size(c, t) * 8),
             valid = type_is_integer(c, t) ? type_integer_bits(c, t) : bits;
    if (target_is_x86_64(c) && !c->o->microsoft_abi &&
        type_kind(c, t) == AstTypeKind::LongDouble)
        valid = 80;
    memset(v, 0, sizeof(*v));
    v->ice = true;
    if (type_is_integer(c, t)) {
        if (type_kind(c, t) == AstTypeKind::Bool && raw > 1)
            return false;
        v->kind = ValueKind::Integer;
        v->i = constant_truncate(c, static_cast<I128>(raw), t);
        return true;
    }
    v->kind = ValueKind::Float;
    if (bits <= 64) {
        unsigned p = type_kind(c, t) == AstTypeKind::Bfloat16 ? 7
                     : bits == 16                             ? 10
                     : bits == 32                             ? 23
                                                              : 52;
        unsigned eb = type_kind(c, t) == AstTypeKind::Bfloat16 ? 8
                      : bits == 16                             ? 5
                      : bits == 32                             ? 8
                                                               : 11;
        U128 frac = raw & bit_cast_mask(p);
        if (((raw >> p) & bit_cast_mask(eb)) == bit_cast_mask(eb) && frac) {
            v->ld = true;
            v->q = ((raw >> (p + eb)) & 1) << 127 |
                   static_cast<U128>(0x7fff) << 112 | frac << (112 - p);
            v->f = common::softfloat_to_double(v->q);
            return true;
        }
    }
    if (type_kind(c, t) == AstTypeKind::Float16)
        v->f = common::h_to_d(static_cast<uint16_t>(raw));
    else if (type_kind(c, t) == AstTypeKind::Bfloat16)
        v->f = common::bf_to_d(static_cast<uint16_t>(raw));
    else if (bits == 32) {
        auto b = static_cast<uint32_t>(raw);
        float f = 0.0;
        memcpy(&f, &b, 4);
        v->f = f;
    } else if (bits == 64) {
        auto b = static_cast<uint64_t>(raw);
        memcpy(&v->f, &b, 8);
    } else {
        v->ld = true;
        if (valid == 80) {
            unsigned exp = static_cast<unsigned>(raw >> 64) & 0x7fff;
            auto sig = static_cast<uint64_t>(raw);
            if ((exp != 0) != ((sig >> 63) != 0))
                return false; /* unsupported x87 encoding */
            v->q = ((raw >> 79) & 1) << 127 | static_cast<U128>(exp) << 112 |
                   (static_cast<U128>(sig & 0x7fffffffffffffffULL) << 49);
        } else
            v->q = raw;
        v->f = common::softfloat_to_double(v->q);
    }
    return true;
}

static bool bit_cast_value_read(BitCastState *state, Context *c, uint32_t n,
                                Value *v)
{
    /* This fallback must not turn ordinary const aggregate reads into ICEs.
	 * Explicit bit_cast operands have their own relaxed-fold/strict grammar. */
    if (node_at(c, n)->op == AstNodeKind::Member ||
        node_at(c, n)->op == AstNodeKind::Index) {
        uint32_t root = n;
        for (unsigned depth = 0; depth < 512; depth++) {
            const Node *x = node_at(c, root);
            if (x->op == AstNodeKind::Member)
                root = x->a;
            else if (x->op == AstNodeKind::Index)
                root = bit_cast_index_base(c, x);
            else if (x->op == AstNodeKind::Cast &&
                     (x->cast_kind() == AstCastKind::Nop ||
                      x->cast_kind() == AstCastKind::ArrayDecay))
                root = x->a;
            else {
                if (x->op == AstNodeKind::Variable &&
                    !(c->syms[x->a].flags & AstSymbolFlagConstexpr))
                    return false;
                break;
            }
        }
    }
    AstQualifiedType t = node_at(c, n)->ty;
    if (!type_is_integer(c, t) && !type_is_float(c, t))
        return false;
    unsigned bits = static_cast<unsigned>(type_size(c, t) * 8),
             valid = type_is_integer(c, t) ? type_integer_bits(c, t) : bits;
    if (bits > 128)
        return false;
    if (type_kind(c, t) == AstTypeKind::Bool)
        valid = 8;
    if (target_is_x86_64(c) && !c->o->microsoft_abi &&
        type_kind(c, t) == AstTypeKind::LongDouble)
        valid = 80;
    U128 raw = 0, known = 0;
    if (!bit_cast_read(state, c, n, t, 0, bits, &raw, &known, 0) ||
        (known & bit_cast_mask(valid)) != bit_cast_mask(valid))
        return false;
    return bit_cast_decode(c, t, raw, v);
}

static bool bit_cast_check(BitCastState *state, Context *c, uint32_t n,
                           AstQualifiedType t, uint64_t off, unsigned depth,
                           bool carry)
{
    if (depth > 128)
        return false;
    AstTypeKind k = type_kind(c, t);
    if (k == AstTypeKind::Array || k == AstTypeKind::Vector) {
        AstQualifiedType et = type_at(c, t)->base;
        uint64_t sz = type_size(c, et) * 8;
        if (k == AstTypeKind::Vector && type_kind(c, et) == AstTypeKind::Bool)
            sz = 1;
        uint64_t num = k == AstTypeKind::Array ? type_array_length(c, t)
                       : type_at(c, t)->ext    ? type_at(c, t)->ext
                                               : type_at(c, t)->n;
        for (uint64_t i = 0; i < num; i++) {
            if (k == AstTypeKind::Vector &&
                type_kind(c, et) == AstTypeKind::Bool) {
                U128 raw = 0, known = 0;
                if (!bit_cast_read(state, c, n, node_at(c, n)->ty, off + i, 1,
                                   &raw, &known, depth + 1) ||
                    known != 1)
                    return false;
            } else if (!bit_cast_check(state, c, n, et, off + i * sz, depth + 1,
                                       carry))
                return false;
        }
        return true;
    }
    if (k == AstTypeKind::Struct) {
        const Tag *g = &c->types.tags[type_at(c, t)->aux];
        for (const auto &entry : g->fields_range()) {
            const Field *f = &entry;
            if (f->bitfield && !f->name)
                continue;
            U128 v = 0, known = 0;
            if (f->bitfield) {
                if (!bit_cast_read(state, c, n, node_at(c, n)->ty, off + f->off,
                                   f->width, &v, &known, 0) ||
                    known != bit_cast_mask(f->width))
                    return false;
            } else if (!bit_cast_check(state, c, n, f->ty, off + f->off,
                                       depth + 1, carry))
                return false;
        }
        return true;
    }
    unsigned bits = static_cast<unsigned>(type_size(c, t)) * 8;
    if (type_is_integer(c, t) && type_kind(c, t) != AstTypeKind::Bool)
        bits = type_integer_bits(c, t);
    if (target_is_x86_64(c) && !c->o->microsoft_abi &&
        k == AstTypeKind::LongDouble)
        bits = 80;
    U128 v = 0, known = 0;
    if (bits > 128 || !bit_cast_read(state, c, n, node_at(c, n)->ty, off, bits,
                                     &v, &known, 0))
        return false;
    if (known != bit_cast_mask(bits))
        return carry && (k == AstTypeKind::UnsignedChar ||
                         (k == AstTypeKind::Char && !type_is_signed(c, t)));
    if (target_is_x86_64(c) && !c->o->microsoft_abi &&
        k == AstTypeKind::LongDouble) {
        unsigned exp = static_cast<unsigned>(v >> 64) & 0x7fff;
        if ((exp != 0) != ((static_cast<uint64_t>(v) >> 63) != 0))
            return false;
    }
    return k != AstTypeKind::Bool || v <= 1;
}

static bool bit_cast_constant_read(BitCastState *state, Context *c, uint32_t n)
{
    /* Restrict this fallback to a view rooted in a bit_cast; ordinary constexpr
	 * expressions continue through their existing language-specific checks. */
    uint32_t root = n;
    for (unsigned d = 0; d < 512; d++) {
        const Node *x = node_at(c, root);
        if (x->op == AstNodeKind::Cast &&
            x->cast_kind() == AstCastKind::BitCast)
            return bit_cast_type_is_eligible(c, x->ty, 0) &&
                   bit_cast_type_is_eligible(c, node_at(c, x->a)->ty, 0) &&
                   bit_cast_grammar_check(c, x->a, 0, true) &&
                   bit_cast_check(state, c, n, node_at(c, n)->ty, 0, 0, false);
        if (x->op == AstNodeKind::Member || x->op == AstNodeKind::Index ||
            (x->op == AstNodeKind::Cast &&
             (x->cast_kind() == AstCastKind::Nop ||
              x->cast_kind() == AstCastKind::ArrayDecay)))
            root = x->a;
        else if (x->op == AstNodeKind::Variable &&
                 (c->syms[x->a].flags & AstSymbolFlagConstexpr) &&
                 c->syms[x->a].body)
            root = c->syms[x->a].body;
        else
            break;
    }
    return false;
}

/* Constant vector expressions are evaluated lane by lane without allocating
 * AST nodes: this reader is also used by parallel static-data emitters. */
static U128 bit_cast_float128_bits(const Value *v, bool sign)
{
    if (v->kind == ValueKind::Float) {
        if (v->ld) {
            return v->q;
        }
        return common::softfloat_of_double(v->f);
    }
    return common::softfloat_of_integer(v->i, sign);
}

static bool bit_cast_value_convert(Context *c, Value *v, AstQualifiedType from,
                                   AstQualifiedType to)
{
    if (ast_type_unqualified(from) == ast_type_unqualified(to))
        return true;
    if (type_is_integer(c, to)) {
        I128 i = v->kind == ValueKind::Integer
                     ? v->i
                     : common::softfloat_to_integer_saturating(
                           bit_cast_float128_bits(v, true),
                           static_cast<int>(type_integer_bits(c, to)),
                           type_is_signed(c, to));
        if (type_kind(c, to) == AstTypeKind::Bool) {
            if (v->kind == ValueKind::Integer) {
                i = static_cast<I128>(v->i != 0);
            } else {
                i = static_cast<I128>(common::softfloat_is_nonzero(
                    bit_cast_float128_bits(v, true)));
            }
        }
        memset(v, 0, sizeof(*v));
        v->kind = ValueKind::Integer;
        v->i = constant_truncate(c, i, to);
        return true;
    }
    if (!type_is_float(c, to))
        return false;
    U128 q = bit_cast_float128_bits(v, type_is_signed(c, from));
    memset(v, 0, sizeof(*v));
    v->kind = ValueKind::Float;
    if (type_kind(c, to) == AstTypeKind::Float16)
        v->f = common::h_to_d(common::softfloat_to_half(q));
    else if (type_kind(c, to) == AstTypeKind::Bfloat16)
        v->f = common::bf_to_d(common::softfloat_to_bfloat16(q));
    else if (type_kind(c, to) == AstTypeKind::Float)
        v->f = common::softfloat_to_float(q);
    else if (type_kind(c, to) == AstTypeKind::Double ||
             (type_kind(c, to) == AstTypeKind::LongDouble &&
              type_size(c, to) == 8))
        v->f = common::softfloat_to_double(q);
    else {
        v->ld = true;
        v->q = common::softfloat_to_precision(q, float_precision_bits(c, to));
        v->f = common::softfloat_to_double(v->q);
    }
    return true;
}

static bool bit_cast_lane_read(BitCastState *state, Context *c, uint32_t n,
                               uint64_t lane, Value *v, unsigned depth)
{
    if (depth > 512 || port::stack_guard_low())
        return false;
    const Node *x = node_at(c, n);
    AstQualifiedType t = x->ty;
    bool vector = type_is_vector(c, t);
    if (!vector && constant_eval(c, n, v))
        return true;
    AstQualifiedType et = vector ? type_at(c, t)->base : t;
    if (x->op == AstNodeKind::Variable) {
        const Sym *s = &c->syms[x->a];
        if (!s->body || (s->flags & AstSymbolFlagInvalid))
            return false;
        return bit_cast_lane_read(state, c, s->body, lane, v, depth + 1);
    }
    if (x->op == AstNodeKind::Cast && x->cast_kind() == AstCastKind::BitCast)
        return false; /* failed representation evaluation above */
    if (x->op == AstNodeKind::CompoundLiteral ||
        (x->op == AstNodeKind::Cast && x->cast_kind() == AstCastKind::Nop))
        return bit_cast_lane_read(state, c, x->a, lane, v, depth + 1);
    if (x->op == AstNodeKind::Cast &&
        (x->cast_kind() == AstCastKind::Splat || !vector))
        return bit_cast_lane_read(state, c, x->a, lane, v, depth + 1) &&
               bit_cast_value_convert(c, v, node_at(c, x->a)->ty, et);
    if (x->op == AstNodeKind::Builtin &&
        (x->builtin_id() == BuiltinId::Convertvector ||
         x->builtin_id() == BuiltinId::Shufflevector)) {
        const uint32_t *args = &c->lists[x->b];
        uint32_t source = args[0];
        uint64_t index = lane;
        if (x->builtin_id() == BuiltinId::Shufflevector) {
            Value ix{};
            if (lane + 2 >= x->c || !constant_eval(c, args[lane + 2], &ix) ||
                ix.kind != ValueKind::Integer || ix.i < 0)
                return false;
            uint64_t count = type_at(c, node_at(c, source)->ty)->ext
                                 ? type_at(c, node_at(c, source)->ty)->ext
                                 : type_at(c, node_at(c, source)->ty)->n;
            index = static_cast<uint64_t>(ix.i);
            if (index >= count)
                source = args[1], index -= count;
        }
        if (!bit_cast_lane_read(state, c, source, index, v, depth + 1))
            return false;
        return x->builtin_id() == BuiltinId::Shufflevector ||
               bit_cast_value_convert(
                   c, v, type_at(c, node_at(c, source)->ty)->base, et);
    }
    if (x->op == AstNodeKind::Conditional) {
        Value test{};
        if (!bit_cast_lane_read(state, c, x->a, lane, &test, depth + 1))
            return false;
        bool yes = false;
        if (test.kind == ValueKind::Integer) {
            yes = test.i != 0;
        } else if (test.kind == ValueKind::Float) {
            if (test.ld) {
                yes = common::softfloat_is_nonzero(test.q);
            } else {
                yes = test.f != 0;
            }
        } else {
            yes = false;
        }
        uint32_t selected = 0;
        if (yes) {
            if (x->b) {
                selected = x->b;
            } else {
                selected = x->a;
            }
        } else {
            selected = x->c;
        }
        return bit_cast_lane_read(state, c, selected, lane, v, depth + 1);
    }
    if (x->op == AstNodeKind::Unary) {
        if (!bit_cast_lane_read(state, c, x->a, lane, v, depth + 1))
            return false;
        if (v->kind == ValueKind::Float) {
            if (x->aux == lex::LexTokenMinus)
                v->f = -v->f, v->q ^= Q_SIGN;
            else if (x->aux != lex::LexTokenPlus)
                return false;
        } else {
            if (x->aux == lex::LexTokenMinus)
                v->i = static_cast<I128>(-static_cast<U128>(v->i));
            else if (x->aux == lex::LexTokenTilde)
                v->i = type_kind(c, et) == AstTypeKind::Bool ? !v->i : ~v->i;
            else if (x->aux == lex::LexTokenExclamation)
                v->i = (vector ? -1 : 1) * (v->i == 0);
            else if (x->aux != lex::LexTokenPlus)
                return false;
            v->i = constant_truncate(c, v->i, et);
        }
        return true;
    }
    if (x->op == AstNodeKind::Binary) {
        Value a{}, b{};
        if (!bit_cast_lane_read(state, c, x->a, lane, &a, depth + 1) ||
            !bit_cast_lane_read(state, c, x->b, lane, &b, depth + 1))
            return false;
        int op = x->aux;
        bool compare =
            op == lex::LexTokenLess || op == lex::LexTokenLessEqual ||
            op == lex::LexTokenGreater || op == lex::LexTokenGreaterEqual ||
            op == lex::LexTokenEqualEqual ||
            op == lex::LexTokenExclamationEqual;
        AstQualifiedType at = type_is_vector(c, node_at(c, x->a)->ty)
                                  ? type_at(c, node_at(c, x->a)->ty)->base
                                  : node_at(c, x->a)->ty;
        memset(v, 0, sizeof(*v));
        if (a.kind == ValueKind::Float || b.kind == ValueKind::Float) {
            U128 l = bit_cast_float128_bits(&a, type_is_signed(c, at)),
                 r = bit_cast_float128_bits(&b, type_is_signed(c, at)), q = 0;
            int cmp = common::softfloat_compare(l, r),
                p = float_precision_bits(c, at);
            if (compare) {
                bool yes = false;
                if (op == lex::LexTokenLess) {
                    yes = cmp == -1;
                } else if (op == lex::LexTokenLessEqual) {
                    yes = cmp == -1 || cmp == 0;
                } else if (op == lex::LexTokenGreater) {
                    yes = cmp == 1;
                } else if (op == lex::LexTokenGreaterEqual) {
                    yes = cmp == 1 || cmp == 0;
                } else if (op == lex::LexTokenEqualEqual) {
                    yes = cmp == 0;
                } else {
                    yes = cmp != 0;
                }
                v->kind = ValueKind::Integer;
                if (yes) {
                    if (vector) {
                        v->i = -1;
                    } else {
                        v->i = 1;
                    }
                } else {
                    v->i = 0;
                }
                return true;
            }
            if (op == lex::LexTokenPlus)
                q = common::softfloat_add_with_precision(l, r, p);
            else if (op == lex::LexTokenMinus)
                q = common::softfloat_subtract_with_precision(l, r, p);
            else if (op == lex::LexTokenStar)
                q = common::softfloat_multiply_with_precision(l, r, p);
            else if (op == lex::LexTokenSlash)
                q = common::softfloat_divide_with_precision(l, r, p);
            else
                return false;
            v->kind = ValueKind::Float;
            v->ld = true;
            v->q = q;
            v->f = common::softfloat_to_double(q);
            return bit_cast_value_convert(c, v, at, et);
        }
        U128 l = static_cast<U128>(a.i), r = static_cast<U128>(b.i), result = 0;
        bool sg = type_is_signed(c, at);
        v->kind = ValueKind::Integer;
        switch (op) {
        case lex::LexTokenPlus:
            result = l + r;
            break;
        case lex::LexTokenMinus:
            result = l - r;
            break;
        case lex::LexTokenStar:
            result = l * r;
            break;
        case lex::LexTokenAmpersand:
            result = l & r;
            break;
        case lex::LexTokenPipe:
            result = l | r;
            break;
        case lex::LexTokenCaret:
            result = l ^ r;
            break;
        case lex::LexTokenLessLess:
        case lex::LexTokenGreaterGreater:
            if (b.i < 0 || r >= type_integer_bits(c, at))
                return false;
            if (op == lex::LexTokenLessLess) {
                result = l << static_cast<unsigned>(r);
            } else if (sg) {
                result = static_cast<U128>(a.i >> static_cast<unsigned>(r));
            } else {
                result = l >> static_cast<unsigned>(r);
            }
            break;
        case lex::LexTokenSlash:
        case lex::LexTokenPercent:
            if (!r ||
                (sg &&
                 a.i == (static_cast<I128>(static_cast<U128>(1) << 127)) &&
                 b.i == -1))
                return false;
            if (sg) {
                result = static_cast<U128>(
                    op == lex::LexTokenSlash ? a.i / b.i : a.i % b.i);
            } else if (op == lex::LexTokenSlash) {
                result = l / r;
            } else {
                result = l % r;
            }
            break;
        case lex::LexTokenEqualEqual:
            result = static_cast<U128>(-static_cast<int>(l == r));
            break;
        case lex::LexTokenExclamationEqual:
            result = static_cast<U128>(-(l != r));
            break;
        case lex::LexTokenLess:
            result =
                static_cast<U128>(-static_cast<int>(sg ? a.i < b.i : l < r));
            break;
        case lex::LexTokenLessEqual:
            result =
                static_cast<U128>(-static_cast<int>(sg ? a.i <= b.i : l <= r));
            break;
        case lex::LexTokenGreater:
            result =
                static_cast<U128>(-static_cast<int>(sg ? a.i > b.i : l > r));
            break;
        case lex::LexTokenGreaterEqual:
            result =
                static_cast<U128>(-static_cast<int>(sg ? a.i >= b.i : l >= r));
            break;
        default:
            return false;
        }
        if (compare && !vector)
            result = static_cast<U128>(result != 0);
        v->i = constant_truncate(c, static_cast<I128>(result), et);
        return true;
    }
    if (!vector)
        return false;
    unsigned stride = type_kind(c, et) == AstTypeKind::Bool
                          ? 1
                          : static_cast<unsigned>(type_size(c, et)) * 8;
    U128 raw = 0, known = 0;
    if (!bit_cast_read(state, c, n, t, lane * stride, stride, &raw, &known,
                       depth + 1) ||
        known != bit_cast_mask(stride))
        return false;
    return bit_cast_decode(c, et, raw, v);
}

/* Vector initializer validity and indexed constants use the same object reader
 * as bit_cast. This keeps packed boolean lanes as bits, including expressions
 * formed by splats and lane operations rather than initializer lists. */
static bool bit_cast_vector_constant_read(BitCastState *state, Context *c,
                                          uint32_t n)
{
    if (!n)
        return false;
    const Node *x = node_at(c, n);
    if (!type_is_vector(c, x->ty) &&
        !(x->op == AstNodeKind::Index &&
          type_is_vector(c, node_at(c, bit_cast_index_base(c, x))->ty)))
        return false;
    return bit_cast_grammar_check(c, n, 0, true) &&
           bit_cast_check(state, c, n, x->ty, 0, 0, false);
}

bool bit_cast_value(Context *c, uint32_t n, Value *v)
{
    BitCastState state;
    bool ok = bit_cast_value_read(&state, c, n, v);
    return ok;
}
bool bit_cast_is_constant(Context *c, uint32_t n)
{
    BitCastState state;
    bool ok = bit_cast_constant_read(&state, c, n);
    return ok;
}
bool bit_cast_vector_is_constant(Context *c, uint32_t n)
{
    BitCastState state;
    bool ok = bit_cast_vector_constant_read(&state, c, n);
    return ok;
}
bool bit_cast_object_read(Unit *unit, uint32_t n, uint64_t off, unsigned len,
                          unsigned char *data, unsigned char *known)
{
    Context *c = context_of(unit);
    BitCastState state;
    bool ok = bit_cast_bytes_read(&state, c, n, off, len, data, known);
    return ok;
}

} // namespace cc

} // extern "C++"
