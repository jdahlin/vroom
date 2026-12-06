/* __builtin_bit_cast: object representations, without numeric conversions.
 * Constant reads use bounded 128-bit windows. Padding remains unknown rather
 * than becoming a fabricated zero; no buffer proportional to an object size. */
#include <array>
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

static u128 bit_cast_mask(unsigned n)
{
    if (n >= 128) {
        return ~static_cast<u128>(0);
    } else if (n) {
        return (static_cast<u128>(1) << n) - 1;
    } else {
        return 0;
    }
}

CC_PRIVATE uint32_t bit_cast_build(cc::Context *c, uint32_t loc)
{
    cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
    cc::ast_qualified_type to = cc::type_name_parse(c);
    cc::token_expect(c, lex::LEX_TOKEN_COMMA, "','");
    uint32_t a = cc::assignment_parse(c);
    cc::token_expect_here(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
    cc::ast_qualified_type from = AST_NODE(a)->ty;
    if (!cc::type_complete(c, to) || !cc::type_complete(c, from) ||
        AST_TYPE_KIND(c, to) == cc::AST_TYPE_VOID ||
        AST_TYPE_KIND(c, from) == cc::AST_TYPE_FUNCTION ||
        AST_TYPE_KIND(c, to) == cc::AST_TYPE_FUNCTION ||
        AST_TYPE_KIND(c, to) == cc::AST_TYPE_SVE_BUILTIN ||
        AST_TYPE_KIND(c, from) == cc::AST_TYPE_SVE_BUILTIN ||
        (AST_TYPE(c, to)->flags & cc::AST_TYPE_FLAG_VLA) ||
        (AST_TYPE(c, from)->flags & cc::AST_TYPE_FLAG_VLA)) {
        cc::report_error(c, loc,
                         "__builtin_bit_cast requires complete object types of "
                         "constant size");
        return cc::node_error_new(c, loc);
    }
    if (AST_TYPE(c, from)->flags & cc::AST_TYPE_FLAG_ATOMIC) {
        cc::report_error(
            c, loc,
            "__builtin_bit_cast source type must be trivially copyable");
        return cc::node_error_new(c, loc);
    }
    if (cc::type_size(c, to) != cc::type_size(c, from)) {
        cc::report_error(
            c, loc,
            "__builtin_bit_cast source and destination have "
            "different sizes (%llu and %llu bytes)",
            static_cast<unsigned long long>(cc::type_size(c, from)),
            static_cast<unsigned long long>(cc::type_size(c, to)));
        return cc::node_error_new(c, loc);
    }
    return cc::cast_insert(c, a, AST_QUALIFIED_TYPE_UNQUALIFIED(to),
                           cc::AST_CAST_BIT_CAST);
}

/* A whole bit_cast must be eligible even if only one target member is read. */
static bool bit_cast_type_is_eligible(cc::Context *c, cc::ast_qualified_type t,
                                      unsigned depth)
{
    if (depth > 128 ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE))
        return false;
    int k = AST_TYPE_KIND(c, t);
    if (k == cc::AST_TYPE_POINTER || k == cc::AST_TYPE_UNION ||
        k == cc::AST_TYPE_FUNCTION || k == cc::AST_TYPE_SVE_BUILTIN ||
        k == cc::AST_TYPE_VOID)
        return false;
    if (k == cc::AST_TYPE_ARRAY || k == cc::AST_TYPE_VECTOR)
        return cc::bit_cast_type_is_eligible(c, AST_TYPE(c, t)->base,
                                             depth + 1);
    if (k == cc::AST_TYPE_STRUCT) {
        const cc::tag *g = &c->tags[AST_TYPE(c, t)->aux];
        for (const auto &entry : g->fields_range())
            if (!cc::bit_cast_type_is_eligible(c, entry.ty, depth + 1))
                return false;
    }
    return true;
}

static uint32_t bit_cast_index_base(cc::Context *c, const cc::node *index)
{
    uint32_t n = index->a;
    for (unsigned i = 0; i < 512; i++) {
        const cc::node *x = AST_NODE(n);
        if (x->op == cc::AST_NODE_CAST &&
            x->aux == cc::AST_CAST_POINTER_TO_POINTER) {
            cc::ast_qualified_type from = AST_NODE(x->a)->ty;
            bool same =
                cc::type_is_pointer(c, from) && cc::type_is_pointer(c, x->ty) &&
                cc::type_is_compatible(
                    c, AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, from)->base),
                    AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, x->ty)->base));
            bool lane =
                index->c && cc::type_is_vector(c, index->c) &&
                AST_NODE(x->a)->op == cc::AST_NODE_ADDRESS &&
                cc::type_is_vector(c, AST_NODE(AST_NODE(x->a)->a)->ty) &&
                cc::type_is_compatible(
                    c,
                    AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, index->c)->base),
                    AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, x->ty)->base));
            if (!same && !lane)
                break;
            n = x->a;
        } else if (x->op == cc::AST_NODE_CAST &&
                   (x->aux == cc::AST_CAST_ARRAY_DECAY ||
                    x->aux == cc::AST_CAST_VECTOR_ADDRESS ||
                    x->aux == cc::AST_CAST_NOP))
            n = x->a;
        else if (x->op == cc::AST_NODE_ADDRESS &&
                 (cc::type_is_array(c, AST_NODE(x->a)->ty) ||
                  cc::type_is_vector(c, AST_NODE(x->a)->ty)))
            n = x->a;
        else
            break;
    }
    return n;
}

/* Resolve initializer identity without synthesizing AST nodes. Union member
 * access must refer to the active initializer, even when its bytes overlap. */
static bool bit_cast_initializer_find(cc::Context *c, uint32_t n, uint32_t *out,
                                      unsigned depth)
{
    if (!n) {
        *out = 0;
        return true;
    }
    if (depth > 512 || port::stack_guard_low())
        return false;
    const cc::node *x = AST_NODE(n);
    if (x->op == cc::AST_NODE_VARIABLE)
        return cc::bit_cast_initializer_find(c, c->syms[x->a].body, out,
                                             depth + 1);
    if (x->op == cc::AST_NODE_COMPOUND_LITERAL ||
        (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_NOP))
        return cc::bit_cast_initializer_find(c, x->a, out, depth + 1);
    if (x->op == cc::AST_NODE_INITIALIZER || x->op == cc::AST_NODE_ZERO) {
        if (x->op == cc::AST_NODE_ZERO) {
            *out = 0;
        } else {
            *out = n;
        }
        return true;
    }
    if (x->op == cc::AST_NODE_MEMBER) {
        uint32_t init;
        if (!cc::bit_cast_initializer_find(c, x->a, &init, depth + 1))
            return false;
        if (AST_TYPE_KIND(c, AST_NODE(x->a)->ty) == cc::AST_TYPE_UNION &&
            x->c != (init ? AST_NODE(init)->a : 0))
            return false;
        uint32_t selected;
        if (init && x->c < AST_NODE(init)->c) {
            selected = c->lists[AST_NODE(init)->b + x->c];
        } else {
            selected = 0;
        }
        return cc::bit_cast_initializer_find(c, selected, out, depth + 1);
    }
    if (x->op == cc::AST_NODE_INDEX) {
        uint32_t base = cc::bit_cast_index_base(c, x), init;
        cc::Value ix;
        if (!cc::type_is_array(c, AST_NODE(base)->ty) ||
            !cc::constant_eval(c, x->b, &ix) ||
            ix.kind != cc::CC_VALUE_INTEGER || ix.i < 0 ||
            static_cast<u128>(ix.i) >=
                cc::type_array_length(c, AST_NODE(base)->ty) ||
            !cc::bit_cast_initializer_find(c, base, &init, depth + 1))
            return false;
        if (!init) {
            *out = 0;
            return true;
        }
        const cc::node *a = AST_NODE(init);
        if (a->aux == 1) {
            for (uint32_t i = 0; i < a->c; i++) {
                const uint32_t *entry = &c->lists[a->b + i * 3];
                if (static_cast<u128>(ix.i) >= entry[0] &&
                    static_cast<u128>(ix.i) <= entry[1])
                    return cc::bit_cast_initializer_find(c, entry[2], out,
                                                         depth + 1);
            }
            *out = 0;
            return true;
        }
        uint32_t selected_2;
        if (static_cast<u128>(ix.i) < a->c) {
            selected_2 = c->lists[a->b + static_cast<uint32_t>(ix.i)];
        } else {
            selected_2 = 0;
        }
        return cc::bit_cast_initializer_find(c, selected_2, out, depth + 1);
    }
    return false;
}

static bool bit_cast_active_member(cc::Context *c, const cc::node *x)
{
    if (AST_TYPE_KIND(c, AST_NODE(x->a)->ty) != cc::AST_TYPE_UNION)
        return true;
    uint32_t init;
    return cc::bit_cast_initializer_find(c, x->a, &init, 0) &&
           x->c == (init ? AST_NODE(init)->a : 0);
}

/* Intermediate unsigned-byte objects may carry padding through a nested
 * bit_cast. A constexpr definition still requires every destination value bit
 * initialized; merely reading one known member does not read the padding. */
static bool bit_cast_grammar_check(cc::Context *c, uint32_t n, unsigned depth,
                                   bool strict)
{
    if (!n)
        return true;
    if (depth > 512 || port::stack_guard_low())
        return false;
    const cc::node *x = AST_NODE(n);
    if (x->op == cc::AST_NODE_ZERO || x->op == cc::AST_NODE_NUMBER ||
        x->op == cc::AST_NODE_FLOAT_NUMBER)
        return true;
    if (x->op == cc::AST_NODE_STRING)
        return false;
    if (x->op == cc::AST_NODE_VARIABLE) {
        const cc::sym *sym = &c->syms[x->a];
        if (!sym->body || (sym->flags & cc::AST_SYMBOL_FLAG_INVALID))
            return false;
        if (!(sym->flags & cc::AST_SYMBOL_FLAG_CONSTEXPR) &&
            (strict ||
             (AST_QUALIFIED_TYPE_QUALIFIERS(sym->ty) &
              (cc::AST_QUALIFIER_CONST | cc::AST_QUALIFIER_VOLATILE)) !=
                 cc::AST_QUALIFIER_CONST))
            return false;
        if (AST_NODE(sym->body)->op == cc::AST_NODE_STRING)
            return true;
        return cc::bit_cast_grammar_check(c, sym->body, depth + 1, strict);
    }
    if (x->op == cc::AST_NODE_COMPOUND_LITERAL)
        return AST_NODE(x->a)->op == cc::AST_NODE_STRING ||
               cc::bit_cast_grammar_check(c, x->a, depth + 1, strict);
    if (x->op == cc::AST_NODE_INITIALIZER) {
        for (uint32_t i = 0; i < x->c; i++) {
            if (x->aux == 2 && i != x->a)
                continue;
            uint32_t child = c->lists[x->b + (x->aux == 1 ? 3 * i + 2 : i)];
            if (child && AST_NODE(child)->op == cc::AST_NODE_STRING)
                continue; /* initializer storage */
            if (!cc::bit_cast_grammar_check(c, child, depth + 1, strict))
                return false;
        }
        return true;
    }
    if (x->op == cc::AST_NODE_CAST) {
        if (x->aux == cc::AST_CAST_BIT_CAST &&
            (!cc::bit_cast_type_is_eligible(c, x->ty, 0) ||
             !cc::bit_cast_type_is_eligible(c, AST_NODE(x->a)->ty, 0)))
            return false;
        return cc::bit_cast_grammar_check(c, x->a, depth + 1, strict);
    }
    if (x->op == cc::AST_NODE_LOGICAL_AND || x->op == cc::AST_NODE_LOGICAL_OR) {
        cc::Value test;
        if (!cc::bit_cast_grammar_check(c, x->a, depth + 1, strict) ||
            !cc::constant_eval(c, x->a, &test))
            return false;
        bool yes;
        if (test.kind == cc::CC_VALUE_INTEGER) {
            yes = test.i != 0;
        } else if (test.kind == cc::CC_VALUE_FLOAT) {
            if (test.ld) {
                yes = common::softfloat_is_nonzero(test.q);
            } else {
                yes = test.f != 0;
            }
        } else {
            yes = false;
        }
        return (x->op == cc::AST_NODE_LOGICAL_AND ? !yes : yes) ||
               cc::bit_cast_grammar_check(c, x->b, depth + 1, strict);
    }
    if (x->op == cc::AST_NODE_BINARY || x->op == cc::AST_NODE_COMPLEX)
        return cc::bit_cast_grammar_check(c, x->a, depth + 1, strict) &&
               cc::bit_cast_grammar_check(c, x->b, depth + 1, strict);
    if (x->op == cc::AST_NODE_CONDITIONAL) {
        cc::Value test;
        if (!cc::bit_cast_grammar_check(c, x->a, depth + 1, strict) ||
            !cc::constant_eval(c, x->a, &test))
            return false;
        bool yes;
        if (test.kind == cc::CC_VALUE_INTEGER) {
            yes = test.i != 0;
        } else if (test.kind == cc::CC_VALUE_FLOAT) {
            if (test.ld) {
                yes = common::softfloat_is_nonzero(test.q);
            } else {
                yes = test.f != 0;
            }
        } else {
            yes = false;
        }
        uint32_t selected;
        if (yes) {
            if (x->b) {
                selected = x->b;
            } else {
                selected = x->a;
            }
        } else {
            selected = x->c;
        }
        return cc::bit_cast_grammar_check(c, selected, depth + 1, strict);
    }
    if (x->op == cc::AST_NODE_MEMBER && !cc::bit_cast_active_member(c, x))
        return false;
    if (x->op == cc::AST_NODE_UNARY || x->op == cc::AST_NODE_MEMBER)
        return cc::bit_cast_grammar_check(c, x->a, depth + 1, strict);
    if (x->op == cc::AST_NODE_INDEX)
        return cc::bit_cast_grammar_check(c, cc::bit_cast_index_base(c, x),
                                          depth + 1, strict) &&
               cc::bit_cast_grammar_check(c, x->b, depth + 1, strict);
    if (x->op == cc::AST_NODE_BUILTIN &&
        (x->aux == cc::CC_BUILTIN_CONVERTVECTOR ||
         x->aux == cc::CC_BUILTIN_SHUFFLEVECTOR)) {
        for (uint32_t i = 0; i < x->c; i++)
            if (!cc::bit_cast_grammar_check(c, c->lists[x->b + i], depth + 1,
                                            strict))
                return false;
        return true;
    }
    if (cc::type_is_vector(c, x->ty) && x->op != cc::AST_NODE_ZERO)
        return false;
    return cc::constexpr_initializer_is_ok(c, n);
}

static bool bit_cast_source_is_ok(cc::Context *c, uint32_t n, unsigned depth)
{
    return cc::bit_cast_grammar_check(c, n, depth, false);
}

/* Per-read validation memo: nested casts reuse the proof for each intermediate
 * representation. It is local to this invocation, never shared by emitters. */
struct BitCastState {
    uint32_t *valid;
    size_t capacity, used;
};

static bool bit_cast_memo_has(const cc::BitCastState *state, uint32_t n)
{
    if (!state->capacity)
        return false;
    size_t slot =
        (static_cast<uint64_t>(n) * 2654435761u) & (state->capacity - 1);
    while (state->valid[slot] && state->valid[slot] != n)
        slot = (slot + 1) & (state->capacity - 1);
    return state->valid[slot] == n;
}

static bool bit_cast_memo_add(cc::BitCastState *state, uint32_t n)
{
    /* Keep a free slot even after recursive validation inserts many children.
	 * A fixed cache that silently saturates restores exponential traversal. */
    if (!state->capacity || state->used >= state->capacity / 2) {
        if (state->capacity > SIZE_MAX / (2 * sizeof(*state->valid)))
            return false;
        size_t capacity;
        if (state->capacity) {
            capacity = state->capacity * 2;
        } else {
            capacity = 32;
        }
        auto *valid =
            static_cast<uint32_t *>(calloc(capacity, sizeof(uint32_t)));
        if (!valid)
            return false;
        for (auto entry : common::vspan(state->valid, state->capacity)) {
            uint32_t key = entry;
            if (!key)
                continue;
            size_t slot =
                (static_cast<uint64_t>(key) * 2654435761u) & (capacity - 1);
            while (valid[slot])
                slot = (slot + 1) & (capacity - 1);
            valid[slot] = key;
        }
        free(state->valid);
        state->valid = valid;
        state->capacity = capacity;
    }
    size_t slot =
        (static_cast<uint64_t>(n) * 2654435761u) & (state->capacity - 1);
    while (state->valid[slot] && state->valid[slot] != n)
        slot = (slot + 1) & (state->capacity - 1);
    if (!state->valid[slot])
        state->valid[slot] = n, state->used++;
    return true;
}

static bool bit_cast_read(cc::BitCastState *, cc::Context *, uint32_t,
                          cc::ast_qualified_type, uint64_t, unsigned, u128 *,
                          u128 *, unsigned);
static bool bit_cast_check(cc::BitCastState *, cc::Context *, uint32_t,
                           cc::ast_qualified_type, uint64_t, unsigned, bool);
static bool bit_cast_lane_read(cc::BitCastState *, cc::Context *, uint32_t,
                               uint64_t, cc::Value *, unsigned);

/* Put an overlapping part of a child object into the requested window. */
static bool bit_cast_part_copy(cc::BitCastState *state, cc::Context *c,
                               uint32_t n, cc::ast_qualified_type t,
                               uint64_t pos, uint64_t size, uint64_t off,
                               unsigned count, u128 *v, u128 *known,
                               unsigned depth)
{
    if (pos >= off + count || off >= pos + size)
        return true;
    uint64_t lo = pos > off ? pos : off,
             hi = pos + size < off + count ? pos + size : off + count;
    u128 a, b;
    if (!cc::bit_cast_read(state, c, n, t, lo - pos,
                           static_cast<unsigned>(hi - lo), &a, &b, depth + 1))
        return false;
    auto shift = static_cast<unsigned>(lo - off);
    *v |= a << shift;
    *known |= b << shift;
    return true;
}

static bool bit_cast_encode(cc::Context *c, cc::ast_qualified_type t,
                            cc::Value cv, u128 *v, unsigned *valid)
{
    *valid = static_cast<unsigned>(cc::type_size(c, t) * 8);
    if (cc::type_is_integer(c, t)) {
        if (cv.kind != cc::CC_VALUE_INTEGER)
            return false;
        *valid = cc::type_integer_bits(c, t);
        /* _Bool occupies a byte; representations other than 0 and 1 are invalid. */
        if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_BOOL)
            *valid = 8;
        *v = static_cast<u128>(cv.i) & cc::bit_cast_mask(*valid);
        return true;
    }
    if (!cc::type_is_float(c, t) || cv.kind != cc::CC_VALUE_FLOAT)
        return false;
    u128 q;
    if (cv.ld) {
        q = cv.q;
    } else {
        q = common::softfloat_of_double(cv.f);
    }
    if (cv.ld && common::softfloat_is_nan(q) && *valid <= 64) {
        *v = common::softfloat_nan_storage(
            q,
            AST_TYPE_KIND(c, t) == cc::AST_TYPE_BFLOAT16 ? 7
            : *valid == 16                               ? 10
            : *valid == 32                               ? 23
                                                         : 52,
            AST_TYPE_KIND(c, t) == cc::AST_TYPE_BFLOAT16 ? 8
            : *valid == 16                               ? 5
            : *valid == 32                               ? 8
                                                         : 11);
        return true;
    }
    if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_FLOAT16)
        *v = common::softfloat_to_half(q);
    else if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_BFLOAT16)
        *v = common::softfloat_to_bfloat16(q);
    else if (*valid == 32) {
        auto f = static_cast<float>(cv.f);
        uint32_t bits;
        memcpy(&bits, &f, 4);
        *v = bits;
    } else if (*valid == 64) {
        uint64_t bits;
        memcpy(&bits, &cv.f, 8);
        *v = bits;
    } else if (CC_X86_64(c) &&
               AST_TYPE_KIND(c, t) == cc::AST_TYPE_LONG_DOUBLE) {
        std::array<uint8_t, 10> b;
        common::softfloat_to_x87(q, b.data());
        *v = 0;
        for (unsigned i = 0; i < 10; i++)
            *v |= static_cast<u128>(b[i]) << (i * 8);
        *valid = 80;
    } else
        *v = q;
    return true;
}

static bool bit_cast_scalar_read(cc::BitCastState *state, cc::Context *c,
                                 uint32_t n, cc::ast_qualified_type t, u128 *v,
                                 unsigned *valid)
{
    cc::Value cv = {.kind = 0};
    if (n && !cc::constant_eval(c, n, &cv) &&
        !cc::bit_cast_lane_read(state, c, n, 0, &cv, 0))
        return false;
    if (!n) {
        if (cc::type_is_float(c, t)) {
            cv.kind = cc::CC_VALUE_FLOAT;
        } else {
            cv.kind = cc::CC_VALUE_INTEGER;
        }
    }
    return cc::bit_cast_encode(c, t, cv, v, valid);
}

static bool bit_cast_read(cc::BitCastState *state, cc::Context *c, uint32_t n,
                          cc::ast_qualified_type t, uint64_t off,
                          unsigned count, u128 *v, u128 *known, unsigned depth)
{
    *v = *known = 0;
    if (depth > 512 || port::stack_guard_low() || count > 128 ||
        off > cc::type_size(c, t) * 8 || count > cc::type_size(c, t) * 8 - off)
        return false;
    const cc::node *x;
    if (n) {
        x = AST_NODE(n);
    } else {
        x = nullptr;
    }
    if (x && x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_BIT_CAST) {
        if (!cc::bit_cast_type_is_eligible(c, x->ty, 0) ||
            !cc::bit_cast_type_is_eligible(c, AST_NODE(x->a)->ty, 0) ||
            !cc::bit_cast_source_is_ok(c, x->a, depth + 1))
            return false;
        /* A byte may carry indeterminate padding, but an invalid bool or an
		 * indeterminate non-byte scalar cannot be hidden by another cast. */
        if (!cc::bit_cast_memo_has(state, n)) {
            if (!cc::bit_cast_check(state, c, x->a, x->ty, 0, depth + 1,
                                    true) ||
                !cc::bit_cast_memo_add(state, n))
                return false;
        }
        if (!cc::bit_cast_read(state, c, x->a, AST_NODE(x->a)->ty, off, count,
                               v, known, depth + 1))
            return false;
        u128 ignored, value_bits;
        if (!cc::bit_cast_read(state, c, 0, x->ty, off, count, &ignored,
                               &value_bits, depth + 1))
            return false;
        *known &= value_bits;
        *v &= value_bits;
        return true;
    }
    if (x && x->op == cc::AST_NODE_CAST &&
        (x->aux == cc::AST_CAST_NOP || x->aux == cc::AST_CAST_ARRAY_DECAY))
        return cc::bit_cast_read(state, c, x->a, AST_NODE(x->a)->ty, off, count,
                                 v, known, depth + 1);
    if (x && x->op == cc::AST_NODE_VARIABLE) {
        const cc::sym *s = &c->syms[x->a];
        if (((s->flags & cc::AST_SYMBOL_FLAG_CONSTEXPR) == 0 &&
             (AST_QUALIFIED_TYPE_QUALIFIERS(s->ty) &
              (cc::AST_QUALIFIER_CONST | cc::AST_QUALIFIER_VOLATILE)) !=
                 cc::AST_QUALIFIER_CONST) ||
            !s->body || (s->flags & cc::AST_SYMBOL_FLAG_INVALID))
            return false;
        /* The depth bound also bounds mutually recursive invalid initializers. */
        return cc::bit_cast_read(state, c, s->body, s->ty, off, count, v, known,
                                 depth + 1);
    }
    if (x && x->op == cc::AST_NODE_COMPOUND_LITERAL)
        return cc::bit_cast_read(state, c, x->a, t, off, count, v, known,
                                 depth + 1);
    if (x && x->op == cc::AST_NODE_MEMBER) {
        if (!cc::bit_cast_active_member(c, x))
            return false;
        const cc::field *f = cc::node_member_field(c, x);
        if (!f->bitfield)
            return cc::bit_cast_read(state, c, x->a, AST_NODE(x->a)->ty,
                                     f->off + off, count, v, known, depth + 1);
        unsigned take;
        if (off >= f->width) {
            take = 0;
        } else if (count < f->width - off) {
            take = count;
        } else {
            take = static_cast<unsigned>(f->width - off);
        }
        if (take && !cc::bit_cast_read(state, c, x->a, AST_NODE(x->a)->ty,
                                       f->off + off, take, v, known, depth + 1))
            return false;
        if (take < count) {
            u128 high = cc::bit_cast_mask(count) & ~cc::bit_cast_mask(take);
            if (!cc::type_is_signed(c, f->ty))
                *known |= high;
            else {
                u128 sign, sk;
                if (!cc::bit_cast_read(state, c, x->a, AST_NODE(x->a)->ty,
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
    if (x && x->op == cc::AST_NODE_INDEX) {
        cc::Value ix;
        uint32_t base = cc::bit_cast_index_base(c, x);
        cc::ast_qualified_type bt = AST_NODE(base)->ty;
        if ((!cc::type_is_array(c, bt) && !cc::type_is_vector(c, bt)) ||
            !cc::constant_eval(c, x->b, &ix) ||
            ix.kind != cc::CC_VALUE_INTEGER || ix.i < 0)
            return false;
        uint64_t num;
        if (cc::type_is_array(c, bt)) {
            num = cc::type_array_length(c, bt);
        } else if (AST_TYPE(c, bt)->ext) {
            num = AST_TYPE(c, bt)->ext;
        } else {
            num = AST_TYPE(c, bt)->n;
        }
        if (static_cast<u128>(ix.i) >= num)
            return false;
        bool packed =
            cc::type_is_vector(c, bt) &&
            AST_TYPE_KIND(c, AST_TYPE(c, bt)->base) == cc::AST_TYPE_BOOL;
        if (packed) {
            if (off) {
                *known = cc::bit_cast_mask(count);
                return true;
            }
            if (!cc::bit_cast_read(state, c, base, bt,
                                   static_cast<uint64_t>(ix.i), 1, v, known,
                                   depth + 1))
                return false;
            *known |= cc::bit_cast_mask(count) & ~static_cast<u128>(1);
            return true;
        }
        return cc::bit_cast_read(
            state, c, base, bt,
            static_cast<uint64_t>(ix.i) * cc::type_size(c, t) * 8 + off, count,
            v, known, depth + 1);
    }
    if (x && x->op == cc::AST_NODE_STRING) {
        const cstr *s = &c->strs[x->a];
        for (unsigned i = 0; i < count; i++) {
            uint64_t b = off + i;
            if (b / 8 < static_cast<uint64_t>(s->n) * s->esz)
                *v |= static_cast<u128>(
                          (static_cast<unsigned char>(s->s[b / 8]) >> (b % 8)) &
                          1)
                      << i;
        }
        *known = cc::bit_cast_mask(count);
        return true;
    }
    if (x && x->op == cc::AST_NODE_ZERO)
        n = 0, x = nullptr;
    int k = AST_TYPE_KIND(c, t);
    if (k == cc::AST_TYPE_ARRAY || k == cc::AST_TYPE_VECTOR) {
        cc::ast_qualified_type et = AST_TYPE(c, t)->base;
        uint64_t es = cc::type_size(c, et) * 8;
        bool packed = k == cc::AST_TYPE_VECTOR &&
                      AST_TYPE_KIND(c, et) == cc::AST_TYPE_BOOL;
        if (packed)
            es = 1;
        if (!es)
            return true;
        uint64_t num;
        if (k == cc::AST_TYPE_ARRAY) {
            num = cc::type_array_length(c, t);
        } else if (AST_TYPE(c, t)->ext) {
            num = AST_TYPE(c, t)->ext;
        } else {
            num = AST_TYPE(c, t)->n;
        }
        if (x && x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_SPLAT) {
            for (uint64_t i = off / es;
                 i < (off + count + es - 1) / es && i < num; i++)
                if (!cc::bit_cast_part_copy(state, c, x->a, et, i * es, es, off,
                                            count, v, known, depth))
                    return false;
            return true;
        }
        if (x && x->op != cc::AST_NODE_INITIALIZER) {
            for (uint64_t i = off / es;
                 i < (off + count + es - 1) / es && i < num; i++) {
                cc::Value lane;
                u128 raw;
                unsigned valid;
                if (!cc::bit_cast_lane_read(state, c, n, i, &lane, depth + 1) ||
                    !cc::bit_cast_encode(c, et, lane, &raw, &valid))
                    return false;
                uint64_t lo = i * es > off ? i * es : off,
                         hi = (i + 1) * es < off + count ? (i + 1) * es
                                                         : off + count;
                auto shift = static_cast<unsigned>(lo - off),
                     skip = static_cast<unsigned>(lo - i * es),
                     take = static_cast<unsigned>(hi - lo);
                *v |= ((raw >> skip) & cc::bit_cast_mask(take)) << shift;
                *known |= ((cc::bit_cast_mask(valid) >> skip) &
                           cc::bit_cast_mask(take))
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
            if (!cc::bit_cast_part_copy(state, c, child, et, i * es, es, off,
                                        count, v, known, depth))
                return false;
        }
        return true;
    }
    if (k == cc::AST_TYPE_STRUCT || k == cc::AST_TYPE_UNION) {
        if (x && x->op != cc::AST_NODE_INITIALIZER &&
            x->op != cc::AST_NODE_COMPLEX)
            return false;
        const cc::tag *g = &c->tags[AST_TYPE(c, t)->aux];
        for (uint32_t i = 0; i < g->nfield; i++) {
            const cc::field *f = &g->f[i];
            if (f->bitfield && !f->name)
                continue;
            if (k == cc::AST_TYPE_UNION && i != (x ? x->a : 0))
                continue;
            uint32_t child = 0;
            if (x && x->op == cc::AST_NODE_INITIALIZER && i < x->c)
                child = c->lists[x->b + i];
            if (x && x->op == cc::AST_NODE_COMPLEX && i < 2) {
                if (i) {
                    child = x->b;
                } else {
                    child = x->a;
                }
            }
            if (!cc::bit_cast_part_copy(
                    state, c, child, f->ty, f->off,
                    f->bitfield ? f->width : cc::type_size(c, f->ty) * 8, off,
                    count, v, known, depth))
                return false;
        }
        return true;
    }
    u128 bits;
    unsigned valid;
    if (!cc::bit_cast_scalar_read(state, c, n, t, &bits, &valid))
        return false;
    if (off < 128) {
        *v = (bits >> off) & cc::bit_cast_mask(count);
        *known = (cc::bit_cast_mask(valid) >> off) & cc::bit_cast_mask(count);
    }
    return true;
}

static bool bit_cast_bytes_read(cc::BitCastState *state, cc::Context *c,
                                uint32_t n, uint64_t off, unsigned len,
                                unsigned char *data, unsigned char *known)
{
    u128 v, k;
    if (len > 16 || !cc::bit_cast_read(state, c, n, AST_NODE(n)->ty, off * 8,
                                       len * 8, &v, &k, 0))
        return false;
    for (unsigned i = 0; i < len; i++)
        data[i] = static_cast<unsigned char>(v >> (8 * i)),
        known[i] = static_cast<unsigned char>(k >> (8 * i));
    return true;
}

static bool bit_cast_decode(cc::Context *c, cc::ast_qualified_type t, u128 raw,
                            cc::Value *v)
{
    unsigned bits = static_cast<unsigned>(cc::type_size(c, t) * 8),
             valid =
                 cc::type_is_integer(c, t) ? cc::type_integer_bits(c, t) : bits;
    if (CC_X86_64(c) && AST_TYPE_KIND(c, t) == cc::AST_TYPE_LONG_DOUBLE)
        valid = 80;
    memset(v, 0, sizeof(*v));
    v->ice = true;
    if (cc::type_is_integer(c, t)) {
        if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_BOOL && raw > 1)
            return false;
        v->kind = cc::CC_VALUE_INTEGER;
        v->i = cc::constant_truncate(c, static_cast<i128>(raw), t);
        return true;
    }
    v->kind = cc::CC_VALUE_FLOAT;
    if (bits <= 64) {
        unsigned p = AST_TYPE_KIND(c, t) == cc::AST_TYPE_BFLOAT16 ? 7
                     : bits == 16                                 ? 10
                     : bits == 32                                 ? 23
                                                                  : 52;
        unsigned eb = AST_TYPE_KIND(c, t) == cc::AST_TYPE_BFLOAT16 ? 8
                      : bits == 16                                 ? 5
                      : bits == 32                                 ? 8
                                                                   : 11;
        u128 frac = raw & cc::bit_cast_mask(p);
        if (((raw >> p) & cc::bit_cast_mask(eb)) == cc::bit_cast_mask(eb) &&
            frac) {
            v->ld = true;
            v->q = ((raw >> (p + eb)) & 1) << 127 |
                   static_cast<u128>(0x7fff) << 112 | frac << (112 - p);
            v->f = common::softfloat_to_double(v->q);
            return true;
        }
    }
    if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_FLOAT16)
        v->f = common::h_to_d(static_cast<uint16_t>(raw));
    else if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_BFLOAT16)
        v->f = common::bf_to_d(static_cast<uint16_t>(raw));
    else if (bits == 32) {
        auto b = static_cast<uint32_t>(raw);
        float f;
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
            v->q = ((raw >> 79) & 1) << 127 | static_cast<u128>(exp) << 112 |
                   (static_cast<u128>(sig & 0x7fffffffffffffffULL) << 49);
        } else
            v->q = raw;
        v->f = common::softfloat_to_double(v->q);
    }
    return true;
}

static bool bit_cast_value_read(cc::BitCastState *state, cc::Context *c,
                                uint32_t n, cc::Value *v)
{
    /* This fallback must not turn ordinary const aggregate reads into ICEs.
	 * Explicit bit_cast operands have their own relaxed-fold/strict grammar. */
    if (AST_NODE(n)->op == cc::AST_NODE_MEMBER ||
        AST_NODE(n)->op == cc::AST_NODE_INDEX) {
        uint32_t root = n;
        for (unsigned depth = 0; depth < 512; depth++) {
            const cc::node *x = AST_NODE(root);
            if (x->op == cc::AST_NODE_MEMBER)
                root = x->a;
            else if (x->op == cc::AST_NODE_INDEX)
                root = cc::bit_cast_index_base(c, x);
            else if (x->op == cc::AST_NODE_CAST &&
                     (x->aux == cc::AST_CAST_NOP ||
                      x->aux == cc::AST_CAST_ARRAY_DECAY))
                root = x->a;
            else {
                if (x->op == cc::AST_NODE_VARIABLE &&
                    !(c->syms[x->a].flags & cc::AST_SYMBOL_FLAG_CONSTEXPR))
                    return false;
                break;
            }
        }
    }
    cc::ast_qualified_type t = AST_NODE(n)->ty;
    if (!cc::type_is_integer(c, t) && !cc::type_is_float(c, t))
        return false;
    unsigned bits = static_cast<unsigned>(cc::type_size(c, t) * 8),
             valid =
                 cc::type_is_integer(c, t) ? cc::type_integer_bits(c, t) : bits;
    if (bits > 128)
        return false;
    if (AST_TYPE_KIND(c, t) == cc::AST_TYPE_BOOL)
        valid = 8;
    if (CC_X86_64(c) && AST_TYPE_KIND(c, t) == cc::AST_TYPE_LONG_DOUBLE)
        valid = 80;
    u128 raw, known;
    if (!cc::bit_cast_read(state, c, n, t, 0, bits, &raw, &known, 0) ||
        (known & cc::bit_cast_mask(valid)) != cc::bit_cast_mask(valid))
        return false;
    return cc::bit_cast_decode(c, t, raw, v);
}

static bool bit_cast_check(cc::BitCastState *state, cc::Context *c, uint32_t n,
                           cc::ast_qualified_type t, uint64_t off,
                           unsigned depth, bool carry)
{
    if (depth > 128)
        return false;
    int k = AST_TYPE_KIND(c, t);
    if (k == cc::AST_TYPE_ARRAY || k == cc::AST_TYPE_VECTOR) {
        cc::ast_qualified_type et = AST_TYPE(c, t)->base;
        uint64_t sz = cc::type_size(c, et) * 8;
        if (k == cc::AST_TYPE_VECTOR &&
            AST_TYPE_KIND(c, et) == cc::AST_TYPE_BOOL)
            sz = 1;
        uint64_t num;
        if (k == cc::AST_TYPE_ARRAY) {
            num = cc::type_array_length(c, t);
        } else if (AST_TYPE(c, t)->ext) {
            num = AST_TYPE(c, t)->ext;
        } else {
            num = AST_TYPE(c, t)->n;
        }
        for (uint64_t i = 0; i < num; i++) {
            if (k == cc::AST_TYPE_VECTOR &&
                AST_TYPE_KIND(c, et) == cc::AST_TYPE_BOOL) {
                u128 raw, known;
                if (!cc::bit_cast_read(state, c, n, AST_NODE(n)->ty, off + i, 1,
                                       &raw, &known, depth + 1) ||
                    known != 1)
                    return false;
            } else if (!cc::bit_cast_check(state, c, n, et, off + i * sz,
                                           depth + 1, carry))
                return false;
        }
        return true;
    }
    if (k == cc::AST_TYPE_STRUCT) {
        const cc::tag *g = &c->tags[AST_TYPE(c, t)->aux];
        for (const auto &entry : g->fields_range()) {
            const cc::field *f = &entry;
            if (f->bitfield && !f->name)
                continue;
            u128 v, known;
            if (f->bitfield) {
                if (!cc::bit_cast_read(state, c, n, AST_NODE(n)->ty,
                                       off + f->off, f->width, &v, &known, 0) ||
                    known != cc::bit_cast_mask(f->width))
                    return false;
            } else if (!cc::bit_cast_check(state, c, n, f->ty, off + f->off,
                                           depth + 1, carry))
                return false;
        }
        return true;
    }
    unsigned bits = static_cast<unsigned>(cc::type_size(c, t)) * 8;
    if (cc::type_is_integer(c, t) && AST_TYPE_KIND(c, t) != cc::AST_TYPE_BOOL)
        bits = cc::type_integer_bits(c, t);
    if (CC_X86_64(c) && k == cc::AST_TYPE_LONG_DOUBLE)
        bits = 80;
    u128 v, known;
    if (bits > 128 || !cc::bit_cast_read(state, c, n, AST_NODE(n)->ty, off,
                                         bits, &v, &known, 0))
        return false;
    if (known != cc::bit_cast_mask(bits))
        return carry && (k == cc::AST_TYPE_UNSIGNED_CHAR ||
                         (k == cc::AST_TYPE_CHAR && !cc::type_is_signed(c, t)));
    if (CC_X86_64(c) && k == cc::AST_TYPE_LONG_DOUBLE) {
        unsigned exp = static_cast<unsigned>(v >> 64) & 0x7fff;
        if ((exp != 0) != ((static_cast<uint64_t>(v) >> 63) != 0))
            return false;
    }
    return k != cc::AST_TYPE_BOOL || v <= 1;
}

static bool bit_cast_constant_read(cc::BitCastState *state, cc::Context *c,
                                   uint32_t n)
{
    /* Restrict this fallback to a view rooted in a bit_cast; ordinary constexpr
	 * expressions continue through their existing language-specific checks. */
    uint32_t root = n;
    for (unsigned d = 0; d < 512; d++) {
        const cc::node *x = AST_NODE(root);
        if (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_BIT_CAST)
            return cc::bit_cast_type_is_eligible(c, x->ty, 0) &&
                   cc::bit_cast_type_is_eligible(c, AST_NODE(x->a)->ty, 0) &&
                   cc::bit_cast_grammar_check(c, x->a, 0, true) &&
                   cc::bit_cast_check(state, c, n, AST_NODE(n)->ty, 0, 0,
                                      false);
        if (x->op == cc::AST_NODE_MEMBER || x->op == cc::AST_NODE_INDEX ||
            (x->op == cc::AST_NODE_CAST &&
             (x->aux == cc::AST_CAST_NOP ||
              x->aux == cc::AST_CAST_ARRAY_DECAY)))
            root = x->a;
        else if (x->op == cc::AST_NODE_VARIABLE &&
                 (c->syms[x->a].flags & cc::AST_SYMBOL_FLAG_CONSTEXPR) &&
                 c->syms[x->a].body)
            root = c->syms[x->a].body;
        else
            break;
    }
    return false;
}

/* Constant vector expressions are evaluated lane by lane without allocating
 * AST nodes: this reader is also used by parallel static-data emitters. */
static u128 bit_cast_float128_bits(const cc::Value *v, bool sign)
{
    if (v->kind == cc::CC_VALUE_FLOAT) {
        if (v->ld) {
            return v->q;
        } else {
            return common::softfloat_of_double(v->f);
        }
    } else {
        return common::softfloat_of_integer(v->i, sign);
    }
}

static bool bit_cast_value_convert(cc::Context *c, cc::Value *v,
                                   cc::ast_qualified_type from,
                                   cc::ast_qualified_type to)
{
    if (AST_QUALIFIED_TYPE_UNQUALIFIED(from) ==
        AST_QUALIFIED_TYPE_UNQUALIFIED(to))
        return true;
    if (cc::type_is_integer(c, to)) {
        i128 i;
        if (v->kind == cc::CC_VALUE_INTEGER) {
            i = v->i;
        } else {
            i = common::softfloat_to_integer_saturating(
                cc::bit_cast_float128_bits(v, true),
                static_cast<int>(cc::type_integer_bits(c, to)),
                cc::type_is_signed(c, to));
        }
        if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_BOOL) {
            if (v->kind == cc::CC_VALUE_INTEGER) {
                i = static_cast<i128>(v->i != 0);
            } else {
                i = static_cast<i128>(common::softfloat_is_nonzero(
                    cc::bit_cast_float128_bits(v, true)));
            }
        }
        memset(v, 0, sizeof(*v));
        v->kind = cc::CC_VALUE_INTEGER;
        v->i = cc::constant_truncate(c, i, to);
        return true;
    }
    if (!cc::type_is_float(c, to))
        return false;
    u128 q = cc::bit_cast_float128_bits(v, cc::type_is_signed(c, from));
    memset(v, 0, sizeof(*v));
    v->kind = cc::CC_VALUE_FLOAT;
    if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT16)
        v->f = common::h_to_d(common::softfloat_to_half(q));
    else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_BFLOAT16)
        v->f = common::bf_to_d(common::softfloat_to_bfloat16(q));
    else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_FLOAT)
        v->f = common::softfloat_to_float(q);
    else if (AST_TYPE_KIND(c, to) == cc::AST_TYPE_DOUBLE)
        v->f = common::softfloat_to_double(q);
    else {
        v->ld = true;
        v->q =
            common::softfloat_to_precision(q, cc::float_precision_bits(c, to));
        v->f = common::softfloat_to_double(v->q);
    }
    return true;
}

static bool bit_cast_lane_read(cc::BitCastState *state, cc::Context *c,
                               uint32_t n, uint64_t lane, cc::Value *v,
                               unsigned depth)
{
    if (depth > 512 || port::stack_guard_low())
        return false;
    const cc::node *x = AST_NODE(n);
    cc::ast_qualified_type t = x->ty;
    bool vector = cc::type_is_vector(c, t);
    if (!vector && cc::constant_eval(c, n, v))
        return true;
    cc::ast_qualified_type et;
    if (vector) {
        et = AST_TYPE(c, t)->base;
    } else {
        et = t;
    }
    if (x->op == cc::AST_NODE_VARIABLE) {
        const cc::sym *s = &c->syms[x->a];
        if (!s->body || (s->flags & cc::AST_SYMBOL_FLAG_INVALID))
            return false;
        return cc::bit_cast_lane_read(state, c, s->body, lane, v, depth + 1);
    }
    if (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_BIT_CAST)
        return false; /* failed representation evaluation above */
    if (x->op == cc::AST_NODE_COMPOUND_LITERAL ||
        (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_NOP))
        return cc::bit_cast_lane_read(state, c, x->a, lane, v, depth + 1);
    if (x->op == cc::AST_NODE_CAST && (x->aux == cc::AST_CAST_SPLAT || !vector))
        return cc::bit_cast_lane_read(state, c, x->a, lane, v, depth + 1) &&
               cc::bit_cast_value_convert(c, v, AST_NODE(x->a)->ty, et);
    if (x->op == cc::AST_NODE_BUILTIN &&
        (x->aux == cc::CC_BUILTIN_CONVERTVECTOR ||
         x->aux == cc::CC_BUILTIN_SHUFFLEVECTOR)) {
        const uint32_t *args = &c->lists[x->b];
        uint32_t source = args[0];
        uint64_t index = lane;
        if (x->aux == cc::CC_BUILTIN_SHUFFLEVECTOR) {
            cc::Value ix;
            if (lane + 2 >= x->c ||
                !cc::constant_eval(c, args[lane + 2], &ix) ||
                ix.kind != cc::CC_VALUE_INTEGER || ix.i < 0)
                return false;
            uint64_t count = AST_TYPE(c, AST_NODE(source)->ty)->ext
                                 ? AST_TYPE(c, AST_NODE(source)->ty)->ext
                                 : AST_TYPE(c, AST_NODE(source)->ty)->n;
            index = static_cast<uint64_t>(ix.i);
            if (index >= count)
                source = args[1], index -= count;
        }
        if (!cc::bit_cast_lane_read(state, c, source, index, v, depth + 1))
            return false;
        return x->aux == cc::CC_BUILTIN_SHUFFLEVECTOR ||
               cc::bit_cast_value_convert(
                   c, v, AST_TYPE(c, AST_NODE(source)->ty)->base, et);
    }
    if (x->op == cc::AST_NODE_CONDITIONAL) {
        cc::Value test;
        if (!cc::bit_cast_lane_read(state, c, x->a, lane, &test, depth + 1))
            return false;
        bool yes;
        if (test.kind == cc::CC_VALUE_INTEGER) {
            yes = test.i != 0;
        } else if (test.kind == cc::CC_VALUE_FLOAT) {
            if (test.ld) {
                yes = common::softfloat_is_nonzero(test.q);
            } else {
                yes = test.f != 0;
            }
        } else {
            yes = false;
        }
        uint32_t selected;
        if (yes) {
            if (x->b) {
                selected = x->b;
            } else {
                selected = x->a;
            }
        } else {
            selected = x->c;
        }
        return cc::bit_cast_lane_read(state, c, selected, lane, v, depth + 1);
    }
    if (x->op == cc::AST_NODE_UNARY) {
        if (!cc::bit_cast_lane_read(state, c, x->a, lane, v, depth + 1))
            return false;
        if (v->kind == cc::CC_VALUE_FLOAT) {
            if (x->aux == lex::LEX_TOKEN_MINUS)
                v->f = -v->f, v->q ^= Q_SIGN;
            else if (x->aux != lex::LEX_TOKEN_PLUS)
                return false;
        } else {
            if (x->aux == lex::LEX_TOKEN_MINUS)
                v->i = static_cast<i128>(-static_cast<u128>(v->i));
            else if (x->aux == lex::LEX_TOKEN_TILDE)
                v->i =
                    AST_TYPE_KIND(c, et) == cc::AST_TYPE_BOOL ? !v->i : ~v->i;
            else if (x->aux == lex::LEX_TOKEN_EXCLAMATION)
                v->i = (vector ? -1 : 1) * (v->i == 0);
            else if (x->aux != lex::LEX_TOKEN_PLUS)
                return false;
            v->i = cc::constant_truncate(c, v->i, et);
        }
        return true;
    }
    if (x->op == cc::AST_NODE_BINARY) {
        cc::Value a, b;
        if (!cc::bit_cast_lane_read(state, c, x->a, lane, &a, depth + 1) ||
            !cc::bit_cast_lane_read(state, c, x->b, lane, &b, depth + 1))
            return false;
        int op = x->aux;
        bool compare = op == lex::LEX_TOKEN_LESS ||
                       op == lex::LEX_TOKEN_LESS_EQUAL ||
                       op == lex::LEX_TOKEN_GREATER ||
                       op == lex::LEX_TOKEN_GREATER_EQUAL ||
                       op == lex::LEX_TOKEN_EQUAL_EQUAL ||
                       op == lex::LEX_TOKEN_EXCLAMATION_EQUAL;
        cc::ast_qualified_type at;
        if (cc::type_is_vector(c, AST_NODE(x->a)->ty)) {
            at = AST_TYPE(c, AST_NODE(x->a)->ty)->base;
        } else {
            at = AST_NODE(x->a)->ty;
        }
        memset(v, 0, sizeof(*v));
        if (a.kind == cc::CC_VALUE_FLOAT || b.kind == cc::CC_VALUE_FLOAT) {
            u128 l = cc::bit_cast_float128_bits(&a, cc::type_is_signed(c, at)),
                 r = cc::bit_cast_float128_bits(&b, cc::type_is_signed(c, at)),
                 q;
            int cmp = common::softfloat_compare(l, r),
                p = cc::float_precision_bits(c, at);
            if (compare) {
                bool yes;
                if (op == lex::LEX_TOKEN_LESS) {
                    yes = cmp == -1;
                } else if (op == lex::LEX_TOKEN_LESS_EQUAL) {
                    yes = cmp == -1 || cmp == 0;
                } else if (op == lex::LEX_TOKEN_GREATER) {
                    yes = cmp == 1;
                } else if (op == lex::LEX_TOKEN_GREATER_EQUAL) {
                    yes = cmp == 1 || cmp == 0;
                } else if (op == lex::LEX_TOKEN_EQUAL_EQUAL) {
                    yes = cmp == 0;
                } else {
                    yes = cmp != 0;
                }
                v->kind = cc::CC_VALUE_INTEGER;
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
            if (op == lex::LEX_TOKEN_PLUS)
                q = common::softfloat_add_with_precision(l, r, p);
            else if (op == lex::LEX_TOKEN_MINUS)
                q = common::softfloat_subtract_with_precision(l, r, p);
            else if (op == lex::LEX_TOKEN_STAR)
                q = common::softfloat_multiply_with_precision(l, r, p);
            else if (op == lex::LEX_TOKEN_SLASH)
                q = common::softfloat_divide_with_precision(l, r, p);
            else
                return false;
            v->kind = cc::CC_VALUE_FLOAT;
            v->ld = true;
            v->q = q;
            v->f = common::softfloat_to_double(q);
            return cc::bit_cast_value_convert(c, v, at, et);
        }
        u128 l = static_cast<u128>(a.i), r = static_cast<u128>(b.i), result = 0;
        bool sg = cc::type_is_signed(c, at);
        v->kind = cc::CC_VALUE_INTEGER;
        switch (op) {
        case lex::LEX_TOKEN_PLUS:
            result = l + r;
            break;
        case lex::LEX_TOKEN_MINUS:
            result = l - r;
            break;
        case lex::LEX_TOKEN_STAR:
            result = l * r;
            break;
        case lex::LEX_TOKEN_AMPERSAND:
            result = l & r;
            break;
        case lex::LEX_TOKEN_PIPE:
            result = l | r;
            break;
        case lex::LEX_TOKEN_CARET:
            result = l ^ r;
            break;
        case lex::LEX_TOKEN_LESS_LESS:
        case lex::LEX_TOKEN_GREATER_GREATER:
            if (b.i < 0 || r >= cc::type_integer_bits(c, at))
                return false;
            if (op == lex::LEX_TOKEN_LESS_LESS) {
                result = l << static_cast<unsigned>(r);
            } else if (sg) {
                result = static_cast<u128>(a.i >> static_cast<unsigned>(r));
            } else {
                result = l >> static_cast<unsigned>(r);
            }
            break;
        case lex::LEX_TOKEN_SLASH:
        case lex::LEX_TOKEN_PERCENT:
            if (!r ||
                (sg &&
                 a.i == (static_cast<i128>(static_cast<u128>(1) << 127)) &&
                 b.i == -1))
                return false;
            if (sg) {
                result = static_cast<u128>(
                    op == lex::LEX_TOKEN_SLASH ? a.i / b.i : a.i % b.i);
            } else if (op == lex::LEX_TOKEN_SLASH) {
                result = l / r;
            } else {
                result = l % r;
            }
            break;
        case lex::LEX_TOKEN_EQUAL_EQUAL:
            result = static_cast<u128>(-(l == r));
            break;
        case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
            result = static_cast<u128>(-(l != r));
            break;
        case lex::LEX_TOKEN_LESS:
            result = static_cast<u128>(-(sg ? a.i < b.i : l < r));
            break;
        case lex::LEX_TOKEN_LESS_EQUAL:
            result = static_cast<u128>(-(sg ? a.i <= b.i : l <= r));
            break;
        case lex::LEX_TOKEN_GREATER:
            result = static_cast<u128>(-(sg ? a.i > b.i : l > r));
            break;
        case lex::LEX_TOKEN_GREATER_EQUAL:
            result = static_cast<u128>(-(sg ? a.i >= b.i : l >= r));
            break;
        default:
            return false;
        }
        if (compare && !vector)
            result = static_cast<u128>(result != 0);
        v->i = cc::constant_truncate(c, static_cast<i128>(result), et);
        return true;
    }
    if (!vector)
        return false;
    unsigned stride = AST_TYPE_KIND(c, et) == cc::AST_TYPE_BOOL
                          ? 1
                          : static_cast<unsigned>(cc::type_size(c, et)) * 8;
    u128 raw, known;
    if (!cc::bit_cast_read(state, c, n, t, lane * stride, stride, &raw, &known,
                           depth + 1) ||
        known != cc::bit_cast_mask(stride))
        return false;
    return cc::bit_cast_decode(c, et, raw, v);
}

/* Vector initializer validity and indexed constants use the same object reader
 * as bit_cast. This keeps packed boolean lanes as bits, including expressions
 * formed by splats and lane operations rather than initializer lists. */
static bool bit_cast_vector_constant_read(cc::BitCastState *state,
                                          cc::Context *c, uint32_t n)
{
    if (!n)
        return false;
    const cc::node *x = AST_NODE(n);
    if (!cc::type_is_vector(c, x->ty) &&
        !(x->op == cc::AST_NODE_INDEX &&
          cc::type_is_vector(c, AST_NODE(cc::bit_cast_index_base(c, x))->ty)))
        return false;
    return cc::bit_cast_grammar_check(c, n, 0, true) &&
           cc::bit_cast_check(state, c, n, x->ty, 0, 0, false);
}

CC_PRIVATE bool bit_cast_value(cc::Context *c, uint32_t n, cc::Value *v)
{
    cc::BitCastState state = {.valid = nullptr};
    bool ok = cc::bit_cast_value_read(&state, c, n, v);
    free(state.valid);
    return ok;
}
CC_PRIVATE bool bit_cast_is_constant(cc::Context *c, uint32_t n)
{
    cc::BitCastState state = {.valid = nullptr};
    bool ok = cc::bit_cast_constant_read(&state, c, n);
    free(state.valid);
    return ok;
}
CC_PRIVATE bool bit_cast_vector_is_constant(cc::Context *c, uint32_t n)
{
    cc::BitCastState state = {.valid = nullptr};
    bool ok = cc::bit_cast_vector_constant_read(&state, c, n);
    free(state.valid);
    return ok;
}
bool bit_cast_object_read(cc::Context *c, uint32_t n, uint64_t off,
                          unsigned len, unsigned char *data,
                          unsigned char *known)
{
    cc::BitCastState state = {.valid = nullptr};
    bool ok = cc::bit_cast_bytes_read(&state, c, n, off, len, data, known);
    free(state.valid);
    return ok;
}

} // namespace cc
