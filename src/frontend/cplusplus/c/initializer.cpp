/* vcc front end: initializers */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* at '{': "{}" before C23 (clang -pedantic) */
static inline void initializer_empty_extension_check(Context *c)
{
    if ((extension_is_enabled(c, "c23-extensions", warning_group_pedantic)) &&
        c->o->std != 23 && token_peek(c, 1)->kind == lex::LexTokenRightBrace)
        [[unlikely]]
        report_extension(c, "c23-extensions", warning_group_pedantic,
                         tok(c)->loc,
                         "use of an empty initializer is a C23 extension");
}

/* ---------------- initializers ---------------- */

struct InitializerList;
struct InitializerRun {
    uint32_t lo, hi; /* element range */
    uint32_t node;   /* value (0 while sub is being built) */
    struct InitializerList *sub;
};

struct InitializerList {
    AstQualifiedType ty = {};
    bool array = false, isunion = false, unknown = false;
    bool shared =
        false;        /* range elements share this list until a later write */
    uint64_t n = 0;   /* fields, or array length (unknown: grows) */
    uint64_t max = 0; /* array: highest index initialized + 1 */
    uint32_t *slot = nullptr;        /* struct/union: value per field */
    InitializerList **sub = nullptr; /* struct/union: sub-list per field */
    /* array: in order, later runs override earlier ones */
    common::vector<InitializerRun, HeapTableAllocator> runs;
    uint32_t ufield = 0; /* union: the initialized field */
    bool uset = false;
    bool excess = false; /* -Wexcess-initializers reported for this list */
    uint32_t ubase =
        0; /* union expanded from this value (cc_initializer_list_expand), 0: none */
};

static InitializerList *initializer_list_new(Context *c, AstQualifiedType ty)
{
    auto *l = static_cast<InitializerList *>(
        heap_allocate(c, sizeof(InitializerList)));

    *l = {.ty = ty, .runs = decltype(l->runs)(HeapTableAllocator{c})};
    if (type_is_vector(c, ty)) {
        l->array = true;
        l->n = type_at(c, ty)->n;
    } else if (type_is_array(c, ty)) {
        l->array = true;
        l->unknown = (type_at(c, ty)->flags & AstTypeFlagIncomplete) != 0;
        if (l->unknown) {
            l->n = 0;
        } else {
            l->n = type_array_length(c, ty);
        }
    } else {
        const Tag *r = &c->types.tags[type_at(c, ty)->aux];

        l->isunion = (r->flags & AstRecordFlagUnion) != 0;
        l->n = r->nfield;
        l->slot = static_cast<uint32_t *>(
            heap_allocate(c, (r->nfield + 1) * sizeof(uint32_t)));
        l->sub = static_cast<InitializerList **>(
            heap_allocate(c, (r->nfield + 1) * sizeof(InitializerList *)));
        memset(l->slot, 0, (r->nfield + 1) * sizeof(uint32_t));
        memset(l->sub, 0, (r->nfield + 1) * sizeof(InitializerList *));
    }
    return l;
}

/* Copy only the mutable level being entered. Descendants remain shared until
   a designator reaches them, so a large range does not duplicate its tree. */
static InitializerList *initializer_list_copy(Context *c,
                                              const InitializerList *from)
{
    auto *s = static_cast<InitializerList *>(
        heap_allocate(c, sizeof(InitializerList)));
    *s = *from;
    s->shared = false;
    if (s->array) {
        s->runs = decltype(s->runs)(HeapTableAllocator{c});
        s->runs.append_range(from->runs);
        for (const auto &run : s->runs)
            if (run.sub)
                run.sub->shared = true;
    } else {
        s->slot = static_cast<uint32_t *>(
            heap_allocate(c, (s->n + 1) * sizeof(uint32_t)));
        s->sub = static_cast<InitializerList **>(
            heap_allocate(c, (s->n + 1) * sizeof(InitializerList *)));
        memcpy(s->slot, from->slot, (s->n + 1) * sizeof(uint32_t));
        memcpy(s->sub, from->sub, (s->n + 1) * sizeof(InitializerList *));
        for (auto *entry : common::vspan(s->sub, s->n))
            if (entry)
                entry->shared = true;
    }
    return s;
}

static AstQualifiedType
initializer_list_element_type(Context *c, const InitializerList *l, uint64_t i)
{
    if (l->array)
        return type_at(c, l->ty)->base;
    return c->types.tags[type_at(c, l->ty)->aux].f[i].ty;
}

static void initializer_list_run_set(Context *c, InitializerList *l,
                                     uint64_t lo, uint64_t hi, uint32_t node,
                                     InitializerList *sub)
{
    /* earlier runs this one covers are dropped, never evaluated (clang);
	   none can be when the run starts past all of them (the usual in-order
	   case: no scan, so a long list stays linear) */
    if (lo < l->max) {
        uint32_t k = 0;

        for (const auto &run : l->runs)
            if (!(run.lo >= lo && run.hi <= hi))
                l->runs[k++] = run;
        l->runs.resize(k);
    }
    if (sub && lo != hi)
        sub->shared = true;
    l->runs.push_back({.lo = static_cast<uint32_t>(lo),
                       .hi = static_cast<uint32_t>(hi),
                       .node = node,
                       .sub = sub});
    common::keep_max(l->max, hi + 1);
}

static void initializer_list_set(Context *c, InitializerList *l, uint64_t i,
                                 uint32_t node, InitializerList *sub)
{
    if (l->array) {
        initializer_list_run_set(c, l, i, i, node, sub);
        return;
    }
    if (l->isunion) {
        l->ubase = 0;
        for (uint64_t k = 0; k < l->n; k++)
            l->slot[k] = 0, l->sub[k] = nullptr;
        l->ufield = static_cast<uint32_t>(i);
        l->uset = true;
    }
    l->slot[i] = node;
    l->sub[i] = sub;
}

/* a designator reaches into a sub-object initialized by one value: as
   clang, keep what the value gives the other parts.  A string literal becomes
   one element per character; any other array or struct/union value one
   element or member access per part (arrays inside expanded in turn), so the
   value is read once per part: only without side effects. */
static void initializer_list_expand(Context *c, InitializerList *s, uint32_t v);

static void initializer_list_put(Context *c, InitializerList *s, uint64_t k,
                                 uint32_t m)
{
    AstQualifiedType ft = node_at(c, m)->ty;

    if (type_is_array(c, ft) && node_at(c, m)->op != AstNodeString) {
        InitializerList *t = initializer_list_new(c, ast_type_unqualified(ft));

        initializer_list_expand(c, t, m);
        initializer_list_set(c, s, k, 0, t);
    } else {
        initializer_list_set(c, s, k, m, nullptr);
    }
}

static void initializer_list_expand(Context *c, InitializerList *s, uint32_t v)
{
    uint32_t loc = node_at(c, v)->loc;

    if (s->array && node_at(c, v)->op == AstNodeString) {
        const Cstr *str = &c->strs[node_at(c, v)->a];
        AstQualifiedType et = type_at(c, s->ty)->base;

        for (uint32_t k = 0; k < str->n && (s->unknown || k < s->n); k++) {
            I128 x = 0;

            memcpy(&x, str->s + static_cast<size_t>(k) * str->esz, str->esz);
            if (type_is_signed(c, et)) {
                if (str->esz == 1) {
                    x = static_cast<int8_t>(x);
                } else if (str->esz == 2) {
                    x = static_cast<int16_t>(x);
                } else {
                    x = static_cast<int32_t>(x);
                }
            }
            initializer_list_run_set(c, s, k, k,
                                     node_integer_new(c, x, et, loc), nullptr);
        }
        return;
    }
    if (expression_has_side_effects(c, v)) {
        report_error(c, loc,
                     "unsupported: a designator overrides part of an "
                     "initializer with side effects");
        return;
    }
    if (s->array) {
        AstQualifiedType et = type_at(c, s->ty)->base;

        if (s->unknown || type_is_vector(c, s->ty)) {
            report_error(
                c, loc,
                "unsupported: a designator overrides part of this initializer");
            return;
        }
        for (uint64_t k = 0; k < s->n; k++) {
            uint32_t e = node_new_operands(
                c, AstNodeIndex, et, loc, node_rvalue(c, v),
                node_integer_new(c, static_cast<I128>(k), c->t_ptrdiff, loc));

            node_at(c, e)->flags = AstNodeFlagLvalue;
            initializer_list_put(c, s, k, e);
        }
        return;
    }
    {
        AstQualifiedType bt = node_at(c, v)->ty;
        const Tag *r = &c->types.tags[type_at(c, bt)->aux];

        for (uint32_t k = 0; k < r->nfield; k++) {
            const Field *f = &r->f[k];
            uint32_t m = 0;

            if (f->bitfield && !f->name)
                continue;
            m = node_new(c, AstNodeMember,
                         type_qualify(c, f->ty, ast_type_qualifiers(bt)), loc);
            node_at(c, m)->a = v, node_at(c, m)->b = type_at(c, bt)->aux,
                       node_at(c, m)->c = k;
            node_at(c, m)->flags = static_cast<uint8_t>(
                (node_at(c, v)->flags & AstNodeFlagLvalue) |
                (f->bitfield ? AstNodeFlagBitfield : 0));
            initializer_list_put(c, s, k, m);
            if (s->isunion)
                break; /* (its first member; cc_initializer_list_child reads another through v) */
        }
        if (s->isunion)
            s->ubase = v;
    }
}

/* the sub-list at i, created (replacing a plain value) if needed */
static InitializerList *initializer_list_child(Context *c, InitializerList *l,
                                               uint64_t i)
{
    AstQualifiedType et = initializer_list_element_type(c, l, i);
    uint32_t old = 0;

    if (l->array) {
        for (uint32_t k = i < l->max ? l->runs.size() : 0; k-- > 0;)
            if (l->runs[k].lo <= i && i <= l->runs[k].hi) {
                if (l->runs[k].sub) {
                    InitializerList *s = l->runs[k].sub;
                    if (!s->shared)
                        return s;
                    s = initializer_list_copy(c, s);
                    initializer_list_set(c, l, i, 0, s);
                    return s;
                }
                if (!l->runs[k].sub)
                    old = l->runs[k].node;
                break;
            }
    } else if (l->sub[i] && (!l->isunion || l->ufield == i)) {
        InitializerList *s = l->sub[i];
        if (s->shared) {
            s = initializer_list_copy(c, s);
            initializer_list_set(c, l, i, 0, s);
        }
        return s;
    } else if (!l->isunion || (l->uset && l->ufield == i)) {
        old = l->slot[i];
    } else if (
        l->ubase) { /* the same bytes through the member the designator picks */
        uint32_t v = l->ubase;
        AstQualifiedType bt = node_at(c, v)->ty;

        old =
            node_new(c, AstNodeMember,
                     type_qualify(c, c->types.tags[type_at(c, bt)->aux].f[i].ty,
                                  ast_type_qualifiers(bt)),
                     node_at(c, v)->loc);
        node_at(c, old)->a = v, node_at(c, old)->b = type_at(c, bt)->aux,
                   node_at(c, old)->c = static_cast<uint32_t>(i);
        node_at(c, old)->flags =
            static_cast<uint8_t>(node_at(c, v)->flags & AstNodeFlagLvalue);
    }
    {
        InitializerList *s = initializer_list_new(c, et);

        if (old && type_is_initializer_aggregate(c, et))
            initializer_list_expand(c, s, old);
        initializer_list_set(c, l, i, 0, s);
        return s;
    }
}

static bool initializer_list_is_full(const InitializerList *l, uint64_t pos)
{
    if (l->array)
        return !l->unknown && pos >= l->n;
    /* Unnamed bit-fields can precede the first initializable union member. */
    if (l->isunion)
        return pos >= l->n || l->uset;
    return pos >= l->n;
}

/* skip unnamed bit-fields (they take no initializer) */
static uint64_t initializer_list_next_position(Context *c,
                                               const InitializerList *l,
                                               uint64_t pos)
{
    if (!l->array) {
        const Tag *r = &c->types.tags[type_at(c, l->ty)->aux];

        while (pos < r->nfield && r->f[pos].bitfield && !r->f[pos].name)
            pos++;
    }
    return pos;
}

static uint32_t initializer_list_finish(Context *c, InitializerList *l,
                                        uint32_t loc);
static void initializer_list_continue(Context *c, InitializerList *l,
                                      uint64_t pos, bool st);
static void initializer_list_fill(Context *c, InitializerList *l, uint64_t pos,
                                  bool braced, uint32_t first, bool st);
static uint32_t initializer_braced_scalar_parse(Context *c, AstQualifiedType ty,
                                                bool st);

/* a braced initializer skipped (excess elements): its range */
static diag::Span initializer_braces_skip(Context *c)
{
    int depth = 0;
    diag::Span r = {.b = tok(c)->loc, .e = 0};

    do {
        r.e = tok(c)->loc;
        if (token_is(c, lex::LexTokenLeftBrace))
            depth++;
        else if (token_is(c, lex::LexTokenRightBrace))
            depth--;
        else if (token_is(c, lex::LexTokenEof))
            report_fatal(c, tok(c)->loc, "expected '}'");
        next(c);
    } while (depth > 0);
    r.e = pp::token_end_find(c->p, r.e);
    return r;
}

/* a string literal for a char array of known size: longer than it (the terminator may go) */
static void initializer_string_fit_check(Context *c, AstQualifiedType arr,
                                         uint32_t s)
{
    if (c->constexpr_init && type_is_array(c, arr) &&
        node_at(c, s)->op == AstNodeString) [[unlikely]] {
        const Cstr *str = &c->strs[node_at(c, s)->a];
        AstQualifiedType from = type_at(c, node_at(c, s)->ty)->base,
                         to = type_at(c, arr)->base;
        uint64_t count = str->n;

        if (!(type_at(c, arr)->flags & AstTypeFlagIncomplete) &&
            count > type_array_length(c, arr))
            count = type_array_length(c, arr);
        for (uint64_t i = 0; i < count; i++) {
            I128 value = 0;

            for (unsigned k = 0; k < str->esz; k++)
                value |= static_cast<I128>(static_cast<unsigned char>(
                             str->s[i * str->esz + k]))
                         << (8 * k);
            value = constant_truncate(c, value, from);
            if (constant_truncate(c, value, to) != value) {
                std::array<char, 48> text;

                format_i128(text.data(), sizeof text, value);
                report_error(c, node_at(c, s)->loc,
                             "constexpr initializer evaluates to %s which "
                             "is not exactly representable in type '%s'",
                             text.data(), tyname(c, to));
                break;
            }
        }
    }
    if (type_is_array(c, arr) &&
        !(type_at(c, arr)->flags & (AstTypeFlagIncomplete | AstTypeFlagVla)) &&
        node_at(c, s)->op == AstNodeString &&
        c->strs[node_at(c, s)->a].esz == 1 &&
        c->strs[node_at(c, s)->a].n - 1 > type_at(c, arr)->n) {
        diag::Span r = node_range(c, s);

        report_warning(c, "excess-initializers", true, {}, r.b,
                       common::vspan(&r, 1), {},
                       "initializer-string for char array is too long");
    }
}

/* clang's -Wexcess-initializers, once per list: at the first excess element */
static void initializer_excess_warn(Context *c, AstQualifiedType ty, bool *done,
                                    diag::Span r)
{
    const char *k = nullptr;
    if (type_is_array(c, ty)) {
        k = "array";
    } else if (type_is_vector(c, ty)) {
        k = "vector";
    } else if (type_kind(c, ty) == AstTypeUnion) {
        k = "union";
    } else if (type_is_record(c, ty)) {
        k = "struct";
    } else {
        k = "scalar";
    }

    if (*done)
        return;
    *done = true;
    report_warning(c, "excess-initializers", true, {}, r.b,
                   common::vspan(&r, 1), {},
                   "excess elements in %s initializer", k);
}

static bool type_is_char_array(Context *c, AstQualifiedType t)
{
    if (!type_is_array(c, t))
        return false;
    t = type_at(c, t)->base;
    return type_is_integer(c, t) &&
           (type_size(c, t) == 1 || type_size(c, t) == 2 ||
            type_size(c, t) == 4) &&
           type_kind(c, t) != AstTypeBool;
}

static bool initializer_string_initializes(Context *c, AstQualifiedType arr,
                                           uint32_t v)
{
    uint32_t s = v;

    while (node_at(c, s)->flags & AstNodeFlagParenthesized &&
           node_at(c, s)->op != AstNodeString)
        break;
    return node_at(c, s)->op == AstNodeString && type_is_char_array(c, arr) &&
           c->strs[node_at(c, s)->a].esz == type_size(c, type_at(c, arr)->base);
}

/*
 * at '{': { "str" } follows, not { "q"[0] } (an element of it).  The token
 * queue holds 4: concatenated strings ("a" "b") are taken as the string.
 */
static bool initializer_is_braced_string(Context *c)
{
    int k = 0;

    if (!token_kind_is_string(token_peek(c, 1)->kind))
        return false;
    k = token_peek(c, 2)->kind;
    if (token_kind_is_string(k) || k == lex::LexTokenRightBrace)
        return true;
    return k == lex::LexTokenComma &&
           token_peek(c, 3)->kind == lex::LexTokenRightBrace;
}

/* one element at pos: braces, a value, or brace elision into a sub-aggregate */
static void initializer_list_element_parse(Context *c, InitializerList *l,
                                           uint64_t pos, uint32_t v, bool st)
{
    AstQualifiedType et = initializer_list_element_type(c, l, pos);

    if (!v && token_is(c, lex::LexTokenLeftBrace)) {
        if (type_is_char_array(c, et) &&
            initializer_is_braced_string(c)) { /* { "string" } */
            uint32_t sv = 0;

            next(c), c->ibr++;
            sv = literal_string_parse(c);
            token_accept(c, lex::LexTokenComma);
            token_expect(c, lex::LexTokenRightBrace, "'}'"), c->ibr--;
            initializer_string_fit_check(c, et, sv);
            initializer_list_set(c, l, pos, sv, nullptr);
            return;
        }
        if (type_is_initializer_aggregate(c, et)) {
            InitializerList *s = initializer_list_new(c, et);

            uint32_t ob = tok(c)->loc;

            initializer_empty_extension_check(c);
            next(c), c->ibr++;
            initializer_list_fill(c, s, 0, true, 0, st);
            token_expect_match(c, lex::LexTokenRightBrace, ob), c->ibr--;
            initializer_list_set(c, l, pos, 0, s);
        } else {
            initializer_list_set(
                c, l, pos, initializer_braced_scalar_parse(c, et, st), nullptr);
        }
        return;
    }
    if (!v)
        v = assignment_parse(c);
    if ((type_is_initializer_aggregate(c, et)) &&
        !initializer_string_initializes(c, et, v) &&
        !((type_is_record(c, et) || type_is_vector(c, et)) &&
          type_is_compatible(c, type_unatomic(c, node_at(c, v)->ty),
                             type_unatomic(c, et)))) {
        /* Brace elision writes the first subobjects; unlike an explicit
		 * braced initializer it does not discard earlier sibling values. */
        InitializerList *s = initializer_list_child(c, l, pos);

        initializer_list_fill(c, s, 0, false, v, st);
        return;
    }
    if (type_is_array(c, et)) {
        initializer_string_fit_check(c, et, v);
        initializer_list_set(c, l, pos, v, nullptr); /* string literal */
        return;
    }
    if (!l->array && type_is_record(c, l->ty) &&
        c->types.tags[type_at(c, l->ty)->aux].f[pos].bitfield)
        conversion_bitfield_constant_check(
            c, &c->types.tags[type_at(c, l->ty)->aux].f[pos],
            conversion_decay(c, v), 0);
    if (c->constexpr_init) [[unlikely]]
        constexpr_conversion_check(c, conversion_decay(c, v), et);
    initializer_list_set(c, l, pos,
                         type_is_record(c, et) && !type_is_complex(c, et)
                             ? conversion_decay(c, v)
                             : conversion_apply(c, conversion_decay(c, v), et),
                         nullptr);
}

/* a designation starts here: ".f", "[i]" or the old GNU "f:" */
static bool token_at_designator(Context *c, int k)
{
    int t = token_peek(c, k)->kind;

    return t == lex::LexTokenPeriod || t == lex::LexTokenLeftSquare ||
           (t == lex::LexTokenIdentifier &&
            token_peek(c, k + 1)->kind == lex::LexTokenColon);
}

/* after an element of an unbraced (elided) list: go on with the next one if it belongs here */
static void initializer_list_continue(Context *c, InitializerList *l,
                                      uint64_t pos, bool st)
{
    pos = initializer_list_next_position(c, l, pos);
    if (initializer_list_is_full(l, pos) || !token_is(c, lex::LexTokenComma))
        return;
    {
        if (token_peek(c, 1)->kind == lex::LexTokenRightBrace ||
            token_at_designator(c, 1))
            return;
    }
    next(c);
    initializer_list_fill(c, l, pos, false, 0, st);
}

/* a designation; returns the position after the top-level designated element */
static uint64_t initializer_list_designation_path(Context *c,
                                                  InitializerList *l, bool st,
                                                  IdList *cursor)
{
    uint64_t lo = 0, hi = 0;
    std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;
    int depth = 1;

    if (token_accept(c, lex::LexTokenPeriod) ||
        (token_is(c, lex::LexTokenIdentifier) &&
         token_peek(c, 1)->kind == lex::LexTokenColon)) {
        uint32_t name = 0;
        int d = 0;

        if (!token_is(c, lex::LexTokenIdentifier))
            report_fatal(c, tok(c)->loc,
                         "expected a field designator, such as '.field = 4'");
        name = tok(c)->id;
        if (l->array) {
            report_error(c, tok(c)->loc,
                         "field designator cannot initialize a non-struct, "
                         "non-union type '%s'",
                         tyname(c, l->ty));
            next(c);
            return 0;
        }
        d = member_find(c, type_at(c, l->ty)->aux, name, path.data(), 0);
        if (d < 0) {
            report_error(c, tok(c)->loc,
                         "field designator '%.*s' does not refer to any "
                         "field in type '%s'",
                         identifier_length(name), identifier_string(name),
                         tyname(c, l->ty));
            next(c);
            token_skip_balanced(c);
            return l->n;
        }
        next(c);
        depth = d;
        lo = hi = path[0];
    } else {
        I128 a = 0, b = 0;

        token_expect(c, lex::LexTokenLeftSquare, "'['");
        constant_expression_parse(c, &a, nullptr);
        b = a;
        if (token_accept(c, lex::LexTokenEllipsis))
            constant_expression_parse(c, &b, nullptr);
        token_expect(c, lex::LexTokenRightSquare, "']'");
        if (!l->array) {
            report_error(
                c, tok(c)->loc,
                "array designator cannot initialize non-array type '%s'",
                tyname(c, l->ty));
            return 0;
        }
        if (a < 0 || b < a ||
            (!l->unknown && static_cast<uint64_t>(b) >= l->n)) {
            if (a < 0)
                report_error(c, tok(c)->loc,
                             "array designator value '%lld' is negative",
                             static_cast<long long>(a));
            else
                report_error(
                    c, tok(c)->loc,
                    "array designator index (%lld) exceeds array bounds (%llu)",
                    static_cast<long long>(b < a ? a : b),
                    static_cast<unsigned long long>(l->n));
            uint64_t selected_2 = 0;
            if (b < 0) {
                selected_2 = 0;
            } else {
                selected_2 = static_cast<uint64_t>(b);
            }
            return selected_2 + 1;
        }
        lo = static_cast<uint64_t>(a), hi = static_cast<uint64_t>(b);
    }
    /* Remember the final selected element at every level. Undesignated
	 * elements resume there after the entire range has been installed. */
    if (depth > 1) {
        for (auto entry : common::vspan(path.data(), depth))
            id_list_append(cursor, entry);
    } else {
        id_list_append(cursor, static_cast<uint32_t>(hi));
    }
    /* path through anonymous members acts as nested designators */
    if (depth > 1) {
        InitializerList *s = l;

        for (int i = 0; i < depth - 1; i++)
            s = initializer_list_child(c, s, path[static_cast<size_t>(i)]);
        {
            uint64_t last = path[static_cast<size_t>(depth - 1)];

            if (token_is(c, lex::LexTokenPeriod) ||
                token_is(c, lex::LexTokenLeftSquare)) {
                InitializerList *t = initializer_list_child(c, s, last);
                initializer_list_designation_path(c, t, st, cursor);
            } else {
                if (!token_accept(c, lex::LexTokenEqual))
                    token_accept(c, lex::LexTokenColon);
                initializer_list_element_parse(c, s, last, 0, st);
            }
        }
        return lo + 1;
    }
    if (token_is(c, lex::LexTokenPeriod) ||
        token_is(c, lex::LexTokenLeftSquare)) {
        InitializerList *t = initializer_list_child(c, l, lo);
        initializer_list_designation_path(c, t, st, cursor);
        if (lo != hi)
            t->shared = true;
        for (uint64_t i = lo + 1; i <= hi; i++)
            initializer_list_set(c, l, i, 0,
                                 t); /* range of the same sub-object */
        return hi + 1;
    }
    if (!token_accept(c, lex::LexTokenEqual))
        token_accept(c, lex::LexTokenColon); /* old GNU "field: value" */
    if (lo == hi) {
        initializer_list_element_parse(c, l, lo, 0, st);
    } else {
        /* [lo ... hi] = v: one value for the whole range */
        AstQualifiedType et = initializer_list_element_type(c, l, lo);
        uint32_t v = 0;

        if (token_is(c, lex::LexTokenLeftBrace)) {
            if (type_is_initializer_aggregate(c, et)) {
                InitializerList *s = initializer_list_new(c, et);

                uint32_t ob = tok(c)->loc;

                initializer_empty_extension_check(c);
                next(c), c->ibr++;
                initializer_list_fill(c, s, 0, true, 0, st);
                token_expect_match(c, lex::LexTokenRightBrace, ob), c->ibr--;
                initializer_list_run_set(c, l, lo, hi, 0, s);
            } else {
                initializer_list_run_set(
                    c, l, lo, hi, initializer_braced_scalar_parse(c, et, st),
                    nullptr);
            }
        } else {
            v = assignment_parse(c);
            if ((type_is_initializer_aggregate(c, et)) &&
                !initializer_string_initializes(c, et, v) &&
                !((type_is_record(c, et) || type_is_vector(c, et)) &&
                  type_is_compatible(c, type_unatomic(c, node_at(c, v)->ty),
                                     type_unatomic(c, et)))) {
                InitializerList *s = initializer_list_new(c, et);

                initializer_list_fill(c, s, 0, false, v, st);
                initializer_list_run_set(c, l, lo, hi, 0, s);
            } else {
                if (!(type_is_array(c, et) || type_is_record(c, et) ||
                      type_is_vector(c, et))) {
                    if (c->constexpr_init) [[unlikely]]
                        constexpr_conversion_check(c, conversion_decay(c, v),
                                                   et);
                    v = conversion_apply(c, conversion_decay(c, v), et);
                }
                initializer_list_run_set(
                    c, l, lo, hi,
                    (type_at(c, node_at(c, v)->ty)->flags & AstTypeFlagAtomic)
                        ? conversion_decay(c, v)
                        : v,
                    nullptr);
            }
        }
    }
    return hi + 1;
}

/* Continue inside only the last element selected by a designator chain.
   Copy shared ancestors before writing any positional continuation. */
static uint64_t initializer_list_designation(Context *c, InitializerList *l,
                                             bool st)
{
    IdList cursor;
    id_list_init(c, &cursor);
    uint64_t pos = initializer_list_designation_path(c, l, st, &cursor);
    if (cursor.size() > 1) {
        InitializerList *small[16],
            **parents = static_cast<InitializerList **>(
                cursor.size() <= 16
                    ? small
                    : heap_allocate(c,
                                    cursor.size() * sizeof(InitializerList *)));
        parents[0] = l;
        for (uint32_t i = 1; i < cursor.size(); i++)
            parents[i] =
                initializer_list_child(c, parents[i - 1], cursor[i - 1]);
        for (uint32_t i = cursor.size(); --i > 0;)
            initializer_list_continue(c, parents[i],
                                      static_cast<uint64_t>(cursor[i]) + 1, st);
    }
    return pos;
}

/* clang's -Wexcess-initializers, once per list; the elements are dropped */
static void initializer_list_excess(Context *c, InitializerList *l,
                                    uint32_t loc)
{
    const char *k = nullptr;
    if (l->array) {
        if (type_is_vector(c, l->ty)) {
            k = "vector";
        } else {
            k = "array";
        }
    } else if (l->isunion) {
        k = "union";
    } else {
        k = "struct";
    }

    if (l->excess)
        return;
    l->excess = true;
    report_warning(c, "excess-initializers", true, {}, loc, {}, {},
                   "excess elements in %s initializer", k);
}

static void initializer_list_fill(Context *c, InitializerList *l, uint64_t pos,
                                  bool braced, uint32_t first, bool st)
{
    bool excess = false;

    pos = initializer_list_next_position(c, l, pos);
    if (first) {
        if (initializer_list_is_full(l, pos)) {
            initializer_list_excess(c, l, node_at(c, first)->loc);
            return;
        }
        initializer_list_element_parse(c, l, pos, first, st);
        pos = initializer_list_next_position(c, l, pos + 1);
        if (!braced) {
            if (initializer_list_is_full(l, pos) ||
                !token_is(c, lex::LexTokenComma) ||
                token_peek(c, 1)->kind == lex::LexTokenRightBrace ||
                token_at_designator(c, 1))
                return;
            next(c);
        } else if (!token_accept(c, lex::LexTokenComma)) {
            return;
        }
    }
    for (;;) {
        if (token_is(c, lex::LexTokenRightBrace))
            return;
        if (token_at_designator(c, 0)) {
            if (!braced)
                return;
            pos = initializer_list_designation(c, l, st);
        } else {
            if (!braced && initializer_list_is_full(l, pos))
                return;
            if (initializer_list_is_full(l, pos)) {
                /* excess elements: clang warns and drops them */
                if (token_is(c, lex::LexTokenLeftBrace)) {
                    initializer_excess_warn(c, l->ty, &excess,
                                            initializer_braces_skip(c));
                } else {
                    uint32_t v = assignment_parse(c);

                    initializer_excess_warn(c, l->ty, &excess,
                                            node_range(c, v));
                }
            } else {
                initializer_list_element_parse(c, l, pos, 0, st);
                pos++;
            }
        }
        pos = initializer_list_next_position(c, l, pos);
        if (!braced) {
            if (initializer_list_is_full(l, pos) ||
                !token_is(c, lex::LexTokenComma) ||
                token_peek(c, 1)->kind == lex::LexTokenRightBrace ||
                token_at_designator(c, 1))
                return;
            next(c);
            continue;
        }
        if (!token_accept(c, lex::LexTokenComma))
            return;
    }
}

/* AST_NODE_INITIALIZER: struct/union: aux 0, list of nfield values; array: aux 1, list of (lo, hi, value) */
static uint32_t initializer_list_finish(Context *c, InitializerList *l,
                                        uint32_t loc)
{
    uint32_t n = 0;
    AstQualifiedType ty = l->ty;
    IdList v;

    id_list_init(c, &v);
    if (l->array && l->unknown)
        ty = type_array(c, type_at(c, ty)->base, l->max, 0);
    n = node_new(c, AstNodeInitializer, ty, loc);
    if (l->array) {
        for (auto &run : l->runs) {
            InitializerRun *r = &run;
            uint32_t x = 0;
            if (r->sub) {
                x = initializer_list_finish(c, r->sub, loc);
            } else {
                x = r->node;
            }

            id_list_append(&v, r->lo);
            id_list_append(&v, r->hi);
            id_list_append(&v, x);
        }
        node_at(c, n)->aux = 1;
        node_at(c, n)->c = v.size() / 3;
    } else {
        for (uint64_t i = 0; i < l->n; i++)
            id_list_append(&v, l->sub[i]
                                   ? initializer_list_finish(c, l->sub[i], loc)
                                   : l->slot[i]);
        node_at(c, n)->aux = l->isunion ? 2 : 0;
        node_at(c, n)->c = v.size();
        node_at(c, n)->a = l->ufield;
    }
    node_at(c, n)->b = id_list_freeze(c, &v);
    return n;
}

/* { ... } for a scalar: the first element */
static uint32_t initializer_braced_scalar_parse(Context *c, AstQualifiedType ty,
                                                bool st)
{
    uint32_t v = 0, loc = tok(c)->loc;

    initializer_empty_extension_check(c);
    token_expect(c, lex::LexTokenLeftBrace, "'{'");
    if (token_is(c, lex::LexTokenRightBrace)) {
        next(c);
        return node_new(c, AstNodeZero, ast_type_unqualified(ty), loc);
    }
    c->ibr++;
    if (token_is(c, lex::LexTokenLeftBrace))
        v = initializer_braced_scalar_parse(c, ty, st);
    else
        v = conversion_apply_as(c, conversion_decay(c, assignment_parse(c)), ty,
                                c->cv_what == CcConversionContextInitializer
                                    ? CcConversionContextInitializer
                                    : 0,
                                c->cv_loc);
    {
        bool excess = false;

        while (token_accept(c, lex::LexTokenComma)) {
            if (token_is(c, lex::LexTokenRightBrace))
                break;
            if (token_is(c, lex::LexTokenLeftBrace))
                initializer_excess_warn(c, ty, &excess,
                                        initializer_braces_skip(c));
            else
                initializer_excess_warn(c, ty, &excess,
                                        node_range(c, assignment_parse(c)));
        }
    }
    token_expect(c, lex::LexTokenRightBrace, "'}'"), c->ibr--;
    return v;
}

/* Clang's GNU array-copy extension accepts nonconstant reads, but not
   observable effects in the compound literal (including volatile reads). */
static bool initializer_array_copy_has_effects(Context *c, uint32_t n,
                                               bool load, unsigned depth)
{
    if (!n)
        return false;
    if (depth > 128)
        return true;
    const Node *x = node_at(c, n);
    if (load && (x->flags & AstNodeFlagLvalue) &&
        (ast_type_qualifiers(x->ty) & AstQualifierVolatile))
        return true;
    switch (x->op) {
    case AstNodeInitializer:
        for (uint32_t i = 0; i < x->c; i++)
            if (initializer_array_copy_has_effects(
                    c, c->lists[x->b + (x->aux == 1 ? 3 * i + 2 : i)], true,
                    depth + 1))
                return true;
        return false;
    case AstNodeCompoundLiteral:
    case AstNodeUnary:
    case AstNodeDereference:
        return initializer_array_copy_has_effects(c, x->a, true, depth + 1);
    case AstNodeAddress:
    case AstNodeMember:
        return initializer_array_copy_has_effects(c, x->a, false, depth + 1);
    case AstNodeCast:
        return initializer_array_copy_has_effects(
            c, x->a,
            x->aux != AstCastArrayDecay && x->aux != AstCastFunctionDecay,
            depth + 1);
    case AstNodeCall: {
        uint32_t fn = x->a;
        while (node_at(c, fn)->op == AstNodeCast)
            fn = node_at(c, fn)->a;
        if (node_at(c, fn)->op != AstNodeVariable)
            return true;
        const Sym *f = &c->syms[node_at(c, fn)->a];
        if (!f->attrs || !c->attr[f->attrs].pure)
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (initializer_array_copy_has_effects(c, c->lists[x->b + i], true,
                                                   depth + 1))
                return true;
        return false;
    }
    case AstNodeBuiltin: {
        Value v{};
        return !constant_eval(c, n, &v);
    }
    case AstNodeIndex:
    case AstNodeBinary:
    case AstNodeLogicalAnd:
    case AstNodeLogicalOr:
    case AstNodeComma:
    case AstNodeComplex:
        return initializer_array_copy_has_effects(c, x->a, true, depth + 1) ||
               initializer_array_copy_has_effects(c, x->b, true, depth + 1);
    case AstNodeConditional:
        return initializer_array_copy_has_effects(c, x->a, true, depth + 1) ||
               initializer_array_copy_has_effects(c, x->b, true, depth + 1) ||
               initializer_array_copy_has_effects(c, x->c, true, depth + 1);
    default:
        return expression_has_side_effects(c, n);
    }
}

uint32_t initializer_parse(Context *c, AstQualifiedType *ty, bool st)
{
    uint32_t loc = tok(c)->loc;
    AstQualifiedType t = *ty;

    if (token_is(c, lex::LexTokenLeftBrace)) {
        if (type_is_char_array(c, t) && initializer_is_braced_string(c)) {
            uint32_t s = 0;

            next(c), c->ibr++;
            s = literal_string_parse(c);
            token_accept(c, lex::LexTokenComma);
            token_expect(c, lex::LexTokenRightBrace, "'}'"), c->ibr--;
            initializer_string_fit_check(c, t, s);
            if (type_at(c, t)->flags & AstTypeFlagIncomplete)
                *ty = ast_qualified_type(
                    ast_type_index(type_array(c, type_at(c, t)->base,
                                              c->strs[node_at(c, s)->a].n, 0)),
                    ast_type_qualifiers(t));
            return s;
        }
        if (type_is_initializer_aggregate(c, t)) {
            InitializerList *l = nullptr;
            uint32_t n = 0;

            if (type_is_record(c, t) && !type_complete(c, t)) {
                report_error(c,
                             c->cv_what == CcConversionContextInitializer
                                 ? c->cv_loc
                                 : loc,
                             "variable has incomplete type '%s'", tyname(c, t));
                report_forward_note(c, t);
                token_skip_balanced(c);
                return node_new(c, AstNodeZero, t, loc);
            }
            l = initializer_list_new(c, ast_type_unqualified(t));
            uint32_t ob = tok(c)->loc;

            initializer_empty_extension_check(c);
            next(c), c->ibr++;
            initializer_list_fill(c, l, 0, true, 0, st);
            token_expect_match(c, lex::LexTokenRightBrace, ob), c->ibr--;
            n = initializer_list_finish(c, l, loc);
            *ty = ast_qualified_type(ast_type_index(node_at(c, n)->ty),
                                     ast_type_qualifiers(t));
            return n;
        }
        return initializer_braced_scalar_parse(c, t, st);
    }
    {
        uint32_t v = assignment_parse(c);

        if (type_is_array(c, t)) {
            if (node_at(c, v)->op == AstNodeCompoundLiteral &&
                type_is_array(c, node_at(c, v)->ty)) {
                uint32_t at = 0;
                if (c->cv_what == CcConversionContextInitializer) {
                    at = c->cv_loc;
                } else {
                    at = loc;
                }
                if (!type_is_compatible(c, t, node_at(c, v)->ty)) {
                    report_error(c, at,
                                 "cannot initialize array of type '%s' with "
                                 "array of type '%s'",
                                 tyname(c, t), tyname(c, node_at(c, v)->ty));
                    return v;
                }
                if (initializer_array_copy_has_effects(c, node_at(c, v)->a,
                                                       true, 0)) {
                    report_error(c, at,
                                 "cannot initialize array of type '%s' with "
                                 "non-constant array of type '%s'",
                                 tyname(c, t), tyname(c, node_at(c, v)->ty));
                    return v;
                }
                report_extension(
                    c, "gnu-compound-literal-initializer", warning_group_gnu,
                    at,
                    "initialization of an array of type '%s' from a compound "
                    "literal of type '%s' is a GNU extension",
                    tyname(c, t), tyname(c, node_at(c, v)->ty));
                if (type_at(c, t)->flags & AstTypeFlagIncomplete)
                    *ty = ast_qualified_type(ast_type_index(node_at(c, v)->ty),
                                             ast_type_qualifiers(t));
                return v;
            }
            if (!initializer_string_initializes(c, t, v)) {
                uint32_t selected = 0;
                if (c->cv_what == CcConversionContextInitializer) {
                    selected = c->cv_loc;
                } else {
                    selected = loc;
                }
                report_error(c, selected,
                             "array initializer must be an initializer list");
                return v;
            }
            initializer_string_fit_check(c, t, v);
            if (type_at(c, t)->flags & AstTypeFlagIncomplete)
                *ty = ast_qualified_type(
                    ast_type_index(type_array(c, type_at(c, t)->base,
                                              c->strs[node_at(c, v)->a].n, 0)),
                    ast_type_qualifiers(t));
            return v;
        }
        if (type_is_record(c, t) && !type_is_complex(c, t)) {
            if (!type_is_compatible(c, type_unatomic(c, node_at(c, v)->ty),
                                    type_unatomic(c, t)))
                report_error(
                    c, loc,
                    "initializing with an expression of incompatible type");
            return conversion_decay(c, v);
        }
        return conversion_apply_as(c, conversion_decay(c, v), t,
                                   c->cv_what == CcConversionContextInitializer
                                       ? CcConversionContextInitializer
                                       : 0,
                                   c->cv_loc);
    }
}

/* clang's location for a diagnostic about expression n (getExprLoc: a call's callee) */
uint32_t expression_location(Context *c, uint32_t n)
{
    while (node_at(c, n)->op == AstNodeCast && node_at(c, n)->a &&
           !c->span[n].e)
        n = node_at(c, n)->a;
    if (node_at(c, n)->op == AstNodeCall && node_at(c, n)->a)
        return node_range(c, node_at(c, n)->a).b;
    return node_at(c, n)->loc;
}

/*
 * Whether init can initialise an object of static storage of type ty: the
 * walk of the emitter's data_init (codegen/data-objects.cpp) without writing, so the error
 * comes from the front end, also for an object never emitted (clang Sema).
 * *bad: the first element that is not a constant.
 */
bool initializer_static_is_ok(Context *c, AstQualifiedType ty, uint32_t init,
                              uint32_t *bad)
{
    const Node *x = nullptr;
    Value cv{};

    if (!init)
        return true;
    x = node_at(c, init);
    if (x->op == AstNodeZero || ((x->flags & AstNodeFlagError) && !c->sie))
        return true;
    if (x->op == AstNodeInitializer) {
        const uint32_t *v = &c->lists[x->b];

        if (x->aux == 1) {
            for (uint32_t i = 0; i < x->c; i++)
                if (!initializer_static_is_ok(c, type_at(c, ty)->base,
                                              v[3 * i + 2], bad))
                    return false;
            return true;
        }
        const Tag *r = &c->types.tags[type_at(c, ty)->aux];

        for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
            const Field *f = &r->f[i];

            if ((x->aux == 2 && i != x->a) || !v[i])
                continue;
            if (f->bitfield) {
                if (!constant_eval(c, v[i], &cv) ||
                    (cv.kind != CcValueInteger && cv.kind != CcValueBitint)) {
                    *bad = v[i];
                    return false;
                }
                continue;
            }
            if (!initializer_static_is_ok(c, f->ty, v[i], bad))
                return false;
        }
        return true;
    }
    if (x->op == AstNodeComma) {
        if (initializer_static_is_ok(c, node_at(c, x->a)->ty, x->a, bad) &&
            initializer_static_is_ok(c, ty, x->b, bad))
            return true;
        *bad = init;
        return false;
    }
    {
        uint32_t selected = 0;

        if (initializer_subobject_find(c, init, &selected))
            return initializer_static_is_ok(c, ty, selected, bad);
    }
    if (x->op == AstNodeString && type_is_array(c, ty))
        return true;
    if (x->op == AstNodeCompoundLiteral)
        return initializer_static_is_ok(c, ty, x->a, bad);
    if (x->op == AstNodeComplex) {
        AstQualifiedType et = c->types.tags[type_at(c, x->ty)->aux].f[0].ty;

        return initializer_static_is_ok(c, et, x->a, bad) &&
               initializer_static_is_ok(c, et, x->b, bad);
    }
    if (x->op == AstNodeCast && x->aux == AstCastNop &&
        (type_is_record(c, ty) || type_is_array(c, ty) ||
         type_is_vector(c, ty)))
        return initializer_static_is_ok(c, ty, x->a, bad);
    if ((type_is_record(c, ty) || type_is_array(c, ty) ||
         type_is_vector(c, ty))) {
        uint32_t m = init;

        while (node_at(c, m)->op == AstNodeCast)
            m = node_at(c, m)->a;
        if (node_at(c, m)->op == AstNodeVariable &&
            c->syms[node_at(c, m)->a].body)
            return true;
        *bad = init;
        return false;
    }
    if (!constant_eval(c, init, &cv) ||
        (cv.kind != CcValueInteger && cv.kind != CcValueBitint &&
         cv.kind != CcValueFloat && cv.kind != CcValueAddress)) {
        *bad = init;
        return false;
    }
    return true;
}

} // namespace cc

} // extern "C++"
