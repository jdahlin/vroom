/* vcc front end: initializers */
#include <array>
#include "common/literal.h"
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

/* at '{': "{}" before C23 (clang -pedantic) */
static inline void initializer_empty_extension_check(cc::Context *c)
{
    if ((cc::extension_is_enabled(c, "c23-extensions",
                                  cc::warning_group_pedantic)) &&
        c->o->std != 23 &&
        cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_RIGHT_BRACE) [[unlikely]]
        cc::report_extension(c, "c23-extensions", cc::warning_group_pedantic,
                             cc::tok(c)->loc,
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
    cc::ast_qualified_type ty;
    bool array, isunion, unknown;
    bool shared;    /* range elements share this list until a later write */
    uint64_t n;     /* fields, or array length (unknown: grows) */
    uint64_t max;   /* array: highest index initialized + 1 */
    uint32_t *slot; /* struct/union: value per field */
    cc::InitializerList **sub; /* struct/union: sub-list per field */
    cc::InitializerRun
        *runs; /* array: in order, later runs override earlier ones */
    uint32_t nrun, caprun;
    uint32_t ufield; /* union: the initialized field */
    bool uset;
    bool excess; /* -Wexcess-initializers reported for this list */
    uint32_t
        ubase; /* union expanded from this value (cc_initializer_list_expand), 0: none */

    /* the nrun elements at runs */
    auto runs_range() const
    {
        return common::vspan(runs, nrun);
    }
};

static cc::InitializerList *initializer_list_new(cc::Context *c,
                                                 cc::ast_qualified_type ty)
{
    auto *l = static_cast<cc::InitializerList *>(
        cc::heap_allocate(c, sizeof(cc::InitializerList)));

    memset(l, 0, sizeof(*l));
    l->ty = ty;
    if (cc::type_is_vector(c, ty)) {
        l->array = true;
        l->n = AST_TYPE(c, ty)->n;
    } else if (cc::type_is_array(c, ty)) {
        l->array = true;
        l->unknown =
            (AST_TYPE(c, ty)->flags & cc::AST_TYPE_FLAG_INCOMPLETE) != 0;
        if (l->unknown) {
            l->n = 0;
        } else {
            l->n = cc::type_array_length(c, ty);
        }
    } else {
        const cc::tag *r = &c->tags[AST_TYPE(c, ty)->aux];

        l->isunion = (r->flags & cc::AST_RECORD_FLAG_UNION) != 0;
        l->n = r->nfield;
        l->slot = static_cast<uint32_t *>(
            cc::heap_allocate(c, (r->nfield + 1) * sizeof(uint32_t)));
        l->sub = static_cast<cc::InitializerList **>(cc::heap_allocate(
            c, (r->nfield + 1) * sizeof(cc::InitializerList *)));
        memset(l->slot, 0, (r->nfield + 1) * sizeof(uint32_t));
        memset(l->sub, 0, (r->nfield + 1) * sizeof(cc::InitializerList *));
    }
    return l;
}

/* Copy only the mutable level being entered. Descendants remain shared until
   a designator reaches them, so a large range does not duplicate its tree. */
static cc::InitializerList *
initializer_list_copy(cc::Context *c, const cc::InitializerList *from)
{
    auto *s = static_cast<cc::InitializerList *>(
        cc::heap_allocate(c, sizeof(cc::InitializerList)));
    *s = *from;
    s->shared = false;
    if (s->array) {
        s->runs = static_cast<cc::InitializerRun *>(
            cc::heap_allocate(c, s->caprun * sizeof(cc::InitializerRun)));
        if (s->nrun)
            memcpy(s->runs, from->runs, s->nrun * sizeof(cc::InitializerRun));
        for (const auto &run : s->runs_range())
            if (run.sub)
                run.sub->shared = true;
    } else {
        s->slot = static_cast<uint32_t *>(
            cc::heap_allocate(c, (s->n + 1) * sizeof(uint32_t)));
        s->sub = static_cast<cc::InitializerList **>(
            cc::heap_allocate(c, (s->n + 1) * sizeof(cc::InitializerList *)));
        memcpy(s->slot, from->slot, (s->n + 1) * sizeof(uint32_t));
        memcpy(s->sub, from->sub, (s->n + 1) * sizeof(cc::InitializerList *));
        for (auto entry : common::vspan(s->sub, s->n))
            if (entry)
                entry->shared = true;
    }
    return s;
}

static cc::ast_qualified_type
initializer_list_element_type(cc::Context *c, const cc::InitializerList *l,
                              uint64_t i)
{
    if (l->array)
        return AST_TYPE(c, l->ty)->base;
    return c->tags[AST_TYPE(c, l->ty)->aux].f[i].ty;
}

static void initializer_list_run_set(cc::Context *c, cc::InitializerList *l,
                                     uint64_t lo, uint64_t hi, uint32_t node,
                                     cc::InitializerList *sub)
{
    if (l->nrun == l->caprun) {
        uint32_t ncap;
        if (l->caprun) {
            ncap = l->caprun * 2;
        } else {
            ncap = 8;
        }
        auto *nr = static_cast<cc::InitializerRun *>(
            cc::heap_allocate(c, ncap * sizeof(cc::InitializerRun)));

        if (l->nrun)
            memcpy(nr, l->runs, l->nrun * sizeof(cc::InitializerRun));
        l->runs = nr;
        l->caprun = ncap;
    }
    /* earlier runs this one covers are dropped, never evaluated (clang);
	   none can be when the run starts past all of them (the usual in-order
	   case: no scan, so a long list stays linear) */
    if (lo < l->max) {
        uint32_t k = 0;

        for (const auto &run : l->runs_range())
            if (!(run.lo >= lo && run.hi <= hi))
                l->runs[k++] = run;
        l->nrun = k;
    }
    if (sub && lo != hi)
        sub->shared = true;
    l->runs[l->nrun++] =
        VCC_LITERAL(cc::InitializerRun, (uint32_t)lo, (uint32_t)hi, node, sub);
    if (hi + 1 > l->max)
        l->max = hi + 1;
}

static void initializer_list_set(cc::Context *c, cc::InitializerList *l,
                                 uint64_t i, uint32_t node,
                                 cc::InitializerList *sub)
{
    if (l->array) {
        cc::initializer_list_run_set(c, l, i, i, node, sub);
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
static void initializer_list_expand(cc::Context *c, cc::InitializerList *s,
                                    uint32_t v);

static void initializer_list_put(cc::Context *c, cc::InitializerList *s,
                                 uint64_t k, uint32_t m)
{
    cc::ast_qualified_type ft = AST_NODE(m)->ty;

    if (cc::type_is_array(c, ft) && AST_NODE(m)->op != cc::AST_NODE_STRING) {
        cc::InitializerList *t =
            cc::initializer_list_new(c, AST_QUALIFIED_TYPE_UNQUALIFIED(ft));

        cc::initializer_list_expand(c, t, m);
        cc::initializer_list_set(c, s, k, 0, t);
    } else {
        cc::initializer_list_set(c, s, k, m, nullptr);
    }
}

static void initializer_list_expand(cc::Context *c, cc::InitializerList *s,
                                    uint32_t v)
{
    uint32_t loc = AST_NODE(v)->loc;

    if (s->array && AST_NODE(v)->op == cc::AST_NODE_STRING) {
        const cstr *str = &c->strs[AST_NODE(v)->a];
        cc::ast_qualified_type et = AST_TYPE(c, s->ty)->base;

        for (uint32_t k = 0; k < str->n && (s->unknown || k < s->n); k++) {
            i128 x = 0;

            memcpy(&x, str->s + static_cast<size_t>(k) * str->esz, str->esz);
            if (cc::type_is_signed(c, et)) {
                if (str->esz == 1) {
                    x = static_cast<int8_t>(x);
                } else if (str->esz == 2) {
                    x = static_cast<int16_t>(x);
                } else {
                    x = static_cast<int32_t>(x);
                }
            }
            cc::initializer_list_run_set(
                c, s, k, k, cc::node_integer_new(c, x, et, loc), nullptr);
        }
        return;
    }
    if (cc::expression_has_side_effects(c, v)) {
        cc::report_error(c, loc,
                         "unsupported: a designator overrides part of an "
                         "initializer with side effects");
        return;
    }
    if (s->array) {
        cc::ast_qualified_type et = AST_TYPE(c, s->ty)->base;

        if (s->unknown || cc::type_is_vector(c, s->ty)) {
            cc::report_error(
                c, loc,
                "unsupported: a designator overrides part of this initializer");
            return;
        }
        for (uint64_t k = 0; k < s->n; k++) {
            uint32_t e = cc::node_new_operands(
                c, cc::AST_NODE_INDEX, et, loc, cc::node_rvalue(c, v),
                cc::node_integer_new(c, static_cast<i128>(k), c->t_ptrdiff,
                                     loc));

            AST_NODE(e)->flags = cc::AST_NODE_FLAG_LVALUE;
            cc::initializer_list_put(c, s, k, e);
        }
        return;
    }
    {
        cc::ast_qualified_type bt = AST_NODE(v)->ty;
        const cc::tag *r = &c->tags[AST_TYPE(c, bt)->aux];

        for (uint32_t k = 0; k < r->nfield; k++) {
            const cc::field *f = &r->f[k];
            uint32_t m;

            if (f->bitfield && !f->name)
                continue;
            m = cc::node_new(
                c, cc::AST_NODE_MEMBER,
                cc::type_qualify(c, f->ty, AST_QUALIFIED_TYPE_QUALIFIERS(bt)),
                loc);
            AST_NODE(m)->a = v, AST_NODE(m)->b = AST_TYPE(c, bt)->aux,
            AST_NODE(m)->c = k;
            AST_NODE(m)->flags = static_cast<uint8_t>(
                (AST_NODE(v)->flags & cc::AST_NODE_FLAG_LVALUE) |
                (f->bitfield ? cc::AST_NODE_FLAG_BITFIELD : 0));
            cc::initializer_list_put(c, s, k, m);
            if (s->isunion)
                break; /* (its first member; cc_initializer_list_child reads another through v) */
        }
        if (s->isunion)
            s->ubase = v;
    }
}

/* the sub-list at i, created (replacing a plain value) if needed */
static cc::InitializerList *
initializer_list_child(cc::Context *c, cc::InitializerList *l, uint64_t i)
{
    cc::ast_qualified_type et = cc::initializer_list_element_type(c, l, i);
    uint32_t old = 0;

    if (l->array) {
        for (uint32_t k = i < l->max ? l->nrun : 0; k-- > 0;)
            if (l->runs[k].lo <= i && i <= l->runs[k].hi) {
                if (l->runs[k].sub) {
                    cc::InitializerList *s = l->runs[k].sub;
                    if (!s->shared)
                        return s;
                    s = cc::initializer_list_copy(c, s);
                    cc::initializer_list_set(c, l, i, 0, s);
                    return s;
                }
                if (!l->runs[k].sub)
                    old = l->runs[k].node;
                break;
            }
    } else if (l->sub[i] && (!l->isunion || l->ufield == i)) {
        cc::InitializerList *s = l->sub[i];
        if (s->shared) {
            s = cc::initializer_list_copy(c, s);
            cc::initializer_list_set(c, l, i, 0, s);
        }
        return s;
    } else if (!l->isunion || (l->uset && l->ufield == i)) {
        old = l->slot[i];
    } else if (
        l->ubase) { /* the same bytes through the member the designator picks */
        uint32_t v = l->ubase;
        cc::ast_qualified_type bt = AST_NODE(v)->ty;

        old = cc::node_new(
            c, cc::AST_NODE_MEMBER,
            cc::type_qualify(c, c->tags[AST_TYPE(c, bt)->aux].f[i].ty,
                             AST_QUALIFIED_TYPE_QUALIFIERS(bt)),
            AST_NODE(v)->loc);
        AST_NODE(old)->a = v, AST_NODE(old)->b = AST_TYPE(c, bt)->aux,
        AST_NODE(old)->c = static_cast<uint32_t>(i);
        AST_NODE(old)->flags =
            static_cast<uint8_t>(AST_NODE(v)->flags & cc::AST_NODE_FLAG_LVALUE);
    }
    {
        cc::InitializerList *s = cc::initializer_list_new(c, et);

        if (old && cc::type_is_initializer_aggregate(c, et))
            cc::initializer_list_expand(c, s, old);
        cc::initializer_list_set(c, l, i, 0, s);
        return s;
    }
}

static bool initializer_list_is_full(const cc::InitializerList *l, uint64_t pos)
{
    if (l->array)
        return !l->unknown && pos >= l->n;
    /* Unnamed bit-fields can precede the first initializable union member. */
    if (l->isunion)
        return pos >= l->n || l->uset;
    return pos >= l->n;
}

/* skip unnamed bit-fields (they take no initializer) */
static uint64_t initializer_list_next_position(cc::Context *c,
                                               const cc::InitializerList *l,
                                               uint64_t pos)
{
    if (!l->array) {
        const cc::tag *r = &c->tags[AST_TYPE(c, l->ty)->aux];

        while (pos < r->nfield && r->f[pos].bitfield && !r->f[pos].name)
            pos++;
    }
    return pos;
}

static uint32_t initializer_list_finish(cc::Context *c, cc::InitializerList *l,
                                        uint32_t loc);
static void initializer_list_continue(cc::Context *c, cc::InitializerList *l,
                                      uint64_t pos, bool st);
static void initializer_list_fill(cc::Context *c, cc::InitializerList *l,
                                  uint64_t pos, bool braced, uint32_t first,
                                  bool st);
static uint32_t initializer_braced_scalar_parse(cc::Context *c,
                                                cc::ast_qualified_type ty,
                                                bool st);

/* a braced initializer skipped (excess elements): its range */
static pp::diag_span initializer_braces_skip(cc::Context *c)
{
    int depth = 0;
    pp::diag_span r = {.b = cc::tok(c)->loc, .e = 0};

    do {
        r.e = cc::tok(c)->loc;
        if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE))
            depth++;
        else if (cc::token_is(c, lex::LEX_TOKEN_RIGHT_BRACE))
            depth--;
        else if (cc::token_is(c, lex::LEX_TOKEN_EOF))
            cc::report_fatal(c, cc::tok(c)->loc, "expected '}'");
        cc::next(c);
    } while (depth > 0);
    r.e = pp::token_end_find(c->p, r.e);
    return r;
}

/* a string literal for a char array of known size: longer than it (the terminator may go) */
static void initializer_string_fit_check(cc::Context *c,
                                         cc::ast_qualified_type arr, uint32_t s)
{
    if (c->constexpr_init && cc::type_is_array(c, arr) &&
        AST_NODE(s)->op == cc::AST_NODE_STRING) [[unlikely]] {
        const cstr *str = &c->strs[AST_NODE(s)->a];
        cc::ast_qualified_type from = AST_TYPE(c, AST_NODE(s)->ty)->base,
                               to = AST_TYPE(c, arr)->base;
        uint64_t count = str->n;

        if (!(AST_TYPE(c, arr)->flags & cc::AST_TYPE_FLAG_INCOMPLETE) &&
            count > cc::type_array_length(c, arr))
            count = cc::type_array_length(c, arr);
        for (uint64_t i = 0; i < count; i++) {
            i128 value = 0;

            for (unsigned k = 0; k < str->esz; k++)
                value |= static_cast<i128>(static_cast<unsigned char>(
                             str->s[i * str->esz + k]))
                         << (8 * k);
            value = cc::constant_truncate(c, value, from);
            if (cc::constant_truncate(c, value, to) != value) {
                std::array<char, 48> text;

                cc::format_i128(text.data(), sizeof text, value);
                cc::report_error(c, AST_NODE(s)->loc,
                                 "constexpr initializer evaluates to %s which "
                                 "is not exactly representable in type '%s'",
                                 text.data(), cc::tyname(c, to));
                break;
            }
        }
    }
    if (cc::type_is_array(c, arr) &&
        !(AST_TYPE(c, arr)->flags &
          (cc::AST_TYPE_FLAG_INCOMPLETE | cc::AST_TYPE_FLAG_VLA)) &&
        AST_NODE(s)->op == cc::AST_NODE_STRING &&
        c->strs[AST_NODE(s)->a].esz == 1 &&
        c->strs[AST_NODE(s)->a].n - 1 > AST_TYPE(c, arr)->n) {
        pp::diag_span r = cc::node_range(c, s);

        cc::report_warning(c, "excess-initializers", true, nullptr, r.b, &r, 1,
                           nullptr, 0,
                           "initializer-string for char array is too long");
    }
}

/* clang's -Wexcess-initializers, once per list: at the first excess element */
static void initializer_excess_warn(cc::Context *c, cc::ast_qualified_type ty,
                                    bool *done, pp::diag_span r)
{
    const char *k;
    if (cc::type_is_array(c, ty)) {
        k = "array";
    } else if (cc::type_is_vector(c, ty)) {
        k = "vector";
    } else if (AST_TYPE_KIND(c, ty) == cc::AST_TYPE_UNION) {
        k = "union";
    } else if (cc::type_is_record(c, ty)) {
        k = "struct";
    } else {
        k = "scalar";
    }

    if (*done)
        return;
    *done = true;
    cc::report_warning(c, "excess-initializers", true, nullptr, r.b, &r, 1,
                       nullptr, 0, "excess elements in %s initializer", k);
}

static bool type_is_char_array(cc::Context *c, cc::ast_qualified_type t)
{
    if (!cc::type_is_array(c, t))
        return false;
    t = AST_TYPE(c, t)->base;
    return cc::type_is_integer(c, t) &&
           (cc::type_size(c, t) == 1 || cc::type_size(c, t) == 2 ||
            cc::type_size(c, t) == 4) &&
           AST_TYPE_KIND(c, t) != cc::AST_TYPE_BOOL;
}

static bool initializer_string_initializes(cc::Context *c,
                                           cc::ast_qualified_type arr,
                                           uint32_t v)
{
    uint32_t s = v;

    while (AST_NODE(s)->flags & cc::AST_NODE_FLAG_PARENTHESIZED &&
           AST_NODE(s)->op != cc::AST_NODE_STRING)
        break;
    return AST_NODE(s)->op == cc::AST_NODE_STRING &&
           cc::type_is_char_array(c, arr) &&
           c->strs[AST_NODE(s)->a].esz ==
               cc::type_size(c, AST_TYPE(c, arr)->base);
}

/*
 * at '{': { "str" } follows, not { "q"[0] } (an element of it).  The token
 * queue holds 4: concatenated strings ("a" "b") are taken as the string.
 */
static bool initializer_is_braced_string(cc::Context *c)
{
    int k;

    if (!cc::token_kind_is_string(cc::token_peek(c, 1)->kind))
        return false;
    k = cc::token_peek(c, 2)->kind;
    if (cc::token_kind_is_string(k) || k == lex::LEX_TOKEN_RIGHT_BRACE)
        return true;
    return k == lex::LEX_TOKEN_COMMA &&
           cc::token_peek(c, 3)->kind == lex::LEX_TOKEN_RIGHT_BRACE;
}

/* one element at pos: braces, a value, or brace elision into a sub-aggregate */
static void initializer_list_element_parse(cc::Context *c,
                                           cc::InitializerList *l, uint64_t pos,
                                           uint32_t v, bool st)
{
    cc::ast_qualified_type et = cc::initializer_list_element_type(c, l, pos);

    if (!v && cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE)) {
        if (cc::type_is_char_array(c, et) &&
            cc::initializer_is_braced_string(c)) { /* { "string" } */
            uint32_t sv;

            cc::next(c), c->ibr++;
            sv = cc::literal_string_parse(c);
            cc::token_accept(c, lex::LEX_TOKEN_COMMA);
            cc::token_expect(c, lex::LEX_TOKEN_RIGHT_BRACE, "'}'"), c->ibr--;
            cc::initializer_string_fit_check(c, et, sv);
            cc::initializer_list_set(c, l, pos, sv, nullptr);
            return;
        }
        if (cc::type_is_initializer_aggregate(c, et)) {
            cc::InitializerList *s = cc::initializer_list_new(c, et);

            uint32_t ob = cc::tok(c)->loc;

            cc::initializer_empty_extension_check(c);
            cc::next(c), c->ibr++;
            cc::initializer_list_fill(c, s, 0, true, 0, st);
            cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_BRACE, ob), c->ibr--;
            cc::initializer_list_set(c, l, pos, 0, s);
        } else {
            cc::initializer_list_set(
                c, l, pos, cc::initializer_braced_scalar_parse(c, et, st),
                nullptr);
        }
        return;
    }
    if (!v)
        v = cc::assignment_parse(c);
    if ((cc::type_is_initializer_aggregate(c, et)) &&
        !cc::initializer_string_initializes(c, et, v) &&
        !((cc::type_is_record(c, et) || cc::type_is_vector(c, et)) &&
          cc::type_is_compatible(c, cc::type_unatomic(c, AST_NODE(v)->ty),
                                 cc::type_unatomic(c, et)))) {
        /* Brace elision writes the first subobjects; unlike an explicit
		 * braced initializer it does not discard earlier sibling values. */
        cc::InitializerList *s = cc::initializer_list_child(c, l, pos);

        cc::initializer_list_fill(c, s, 0, false, v, st);
        return;
    }
    if (cc::type_is_array(c, et)) {
        cc::initializer_string_fit_check(c, et, v);
        cc::initializer_list_set(c, l, pos, v, nullptr); /* string literal */
        return;
    }
    if (!l->array && cc::type_is_record(c, l->ty) &&
        c->tags[AST_TYPE(c, l->ty)->aux].f[pos].bitfield)
        cc::conversion_bitfield_constant_check(
            c, &c->tags[AST_TYPE(c, l->ty)->aux].f[pos],
            cc::conversion_decay(c, v), 0);
    if (c->constexpr_init) [[unlikely]]
        cc::constexpr_conversion_check(c, cc::conversion_decay(c, v), et);
    cc::initializer_list_set(
        c, l, pos,
        cc::type_is_record(c, et) && !cc::type_is_complex(c, et)
            ? cc::conversion_decay(c, v)
            : cc::conversion_apply(c, cc::conversion_decay(c, v), et),
        nullptr);
}

/* a designation starts here: ".f", "[i]" or the old GNU "f:" */
static bool token_at_designator(cc::Context *c, int k)
{
    int t = cc::token_peek(c, k)->kind;

    return t == lex::LEX_TOKEN_PERIOD || t == lex::LEX_TOKEN_LEFT_SQUARE ||
           (t == lex::LEX_TOKEN_IDENTIFIER &&
            cc::token_peek(c, k + 1)->kind == lex::LEX_TOKEN_COLON);
}

/* after an element of an unbraced (elided) list: go on with the next one if it belongs here */
static void initializer_list_continue(cc::Context *c, cc::InitializerList *l,
                                      uint64_t pos, bool st)
{
    pos = cc::initializer_list_next_position(c, l, pos);
    if (cc::initializer_list_is_full(l, pos) ||
        !cc::token_is(c, lex::LEX_TOKEN_COMMA))
        return;
    {
        if (cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_RIGHT_BRACE ||
            cc::token_at_designator(c, 1))
            return;
    }
    cc::next(c);
    cc::initializer_list_fill(c, l, pos, false, 0, st);
}

/* a designation; returns the position after the top-level designated element */
static uint64_t initializer_list_designation_path(cc::Context *c,
                                                  cc::InitializerList *l,
                                                  bool st, cc::IdList *cursor)
{
    uint64_t lo, hi;
    std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;
    int depth = 1;

    if (cc::token_accept(c, lex::LEX_TOKEN_PERIOD) ||
        (cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER) &&
         cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_COLON)) {
        uint32_t name;
        int d;

        if (!cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
            cc::report_fatal(
                c, cc::tok(c)->loc,
                "expected a field designator, such as '.field = 4'");
        name = cc::tok(c)->id;
        if (l->array) {
            cc::report_error(c, cc::tok(c)->loc,
                             "field designator cannot initialize a non-struct, "
                             "non-union type '%s'",
                             cc::tyname(c, l->ty));
            cc::next(c);
            return 0;
        }
        d = cc::member_find(c, AST_TYPE(c, l->ty)->aux, name, path.data(), 0);
        if (d < 0) {
            cc::report_error(c, cc::tok(c)->loc,
                             "field designator '%.*s' does not refer to any "
                             "field in type '%s'",
                             CC_IDENTIFIER(name), cc::tyname(c, l->ty));
            cc::next(c);
            cc::token_skip_balanced(c);
            return l->n;
        }
        if (c->field_uses) [[unlikely]]
            cc::field_uses_path_record(c, cc::FU_DESIGNATOR,
                                       AST_TYPE(c, l->ty)->aux, path.data(), d);
        cc::next(c);
        depth = d;
        lo = hi = path[0];
    } else {
        i128 a, b;

        cc::token_expect(c, lex::LEX_TOKEN_LEFT_SQUARE, "'['");
        cc::constant_expression_parse(c, &a, nullptr);
        b = a;
        if (cc::token_accept(c, lex::LEX_TOKEN_ELLIPSIS))
            cc::constant_expression_parse(c, &b, nullptr);
        cc::token_expect(c, lex::LEX_TOKEN_RIGHT_SQUARE, "']'");
        if (!l->array) {
            cc::report_error(
                c, cc::tok(c)->loc,
                "array designator cannot initialize non-array type '%s'",
                cc::tyname(c, l->ty));
            return 0;
        }
        if (a < 0 || b < a ||
            (!l->unknown && static_cast<uint64_t>(b) >= l->n)) {
            if (a < 0)
                cc::report_error(c, cc::tok(c)->loc,
                                 "array designator value '%lld' is negative",
                                 static_cast<long long>(a));
            else
                cc::report_error(
                    c, cc::tok(c)->loc,
                    "array designator index (%lld) exceeds array bounds (%llu)",
                    static_cast<long long>(b < a ? a : b),
                    static_cast<unsigned long long>(l->n));
            uint64_t selected_2;
            if (b < 0) {
                selected_2 = 0;
            } else {
                selected_2 = static_cast<uint64_t>(b);
            }
            return static_cast<uint64_t>(selected_2) + 1;
        }
        lo = static_cast<uint64_t>(a), hi = static_cast<uint64_t>(b);
    }
    /* Remember the final selected element at every level. Undesignated
	 * elements resume there after the entire range has been installed. */
    if (depth > 1) {
        for (auto entry : common::vspan(path.data(), depth))
            cc::id_list_append(c, cursor, entry);
    } else {
        cc::id_list_append(c, cursor, static_cast<uint32_t>(hi));
    }
    /* path through anonymous members acts as nested designators */
    if (depth > 1) {
        cc::InitializerList *s = l;

        for (int i = 0; i < depth - 1; i++)
            s = cc::initializer_list_child(c, s, path[static_cast<size_t>(i)]);
        {
            uint64_t last = path[static_cast<size_t>(depth - 1)];

            if (cc::token_is(c, lex::LEX_TOKEN_PERIOD) ||
                cc::token_is(c, lex::LEX_TOKEN_LEFT_SQUARE)) {
                cc::InitializerList *t = cc::initializer_list_child(c, s, last);
                cc::initializer_list_designation_path(c, t, st, cursor);
            } else {
                if (!cc::token_accept(c, lex::LEX_TOKEN_EQUAL))
                    cc::token_accept(c, lex::LEX_TOKEN_COLON);
                cc::initializer_list_element_parse(c, s, last, 0, st);
            }
        }
        return lo + 1;
    }
    if (cc::token_is(c, lex::LEX_TOKEN_PERIOD) ||
        cc::token_is(c, lex::LEX_TOKEN_LEFT_SQUARE)) {
        cc::InitializerList *t = cc::initializer_list_child(c, l, lo);
        cc::initializer_list_designation_path(c, t, st, cursor);
        if (lo != hi)
            t->shared = true;
        for (uint64_t i = lo + 1; i <= hi; i++)
            cc::initializer_list_set(c, l, i, 0,
                                     t); /* range of the same sub-object */
        return hi + 1;
    }
    if (!cc::token_accept(c, lex::LEX_TOKEN_EQUAL))
        cc::token_accept(c, lex::LEX_TOKEN_COLON); /* old GNU "field: value" */
    if (lo == hi) {
        cc::initializer_list_element_parse(c, l, lo, 0, st);
    } else {
        /* [lo ... hi] = v: one value for the whole range */
        cc::ast_qualified_type et = cc::initializer_list_element_type(c, l, lo);
        uint32_t v;

        if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE)) {
            if (cc::type_is_initializer_aggregate(c, et)) {
                cc::InitializerList *s = cc::initializer_list_new(c, et);

                uint32_t ob = cc::tok(c)->loc;

                cc::initializer_empty_extension_check(c);
                cc::next(c), c->ibr++;
                cc::initializer_list_fill(c, s, 0, true, 0, st);
                cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_BRACE, ob),
                    c->ibr--;
                cc::initializer_list_run_set(c, l, lo, hi, 0, s);
            } else {
                cc::initializer_list_run_set(
                    c, l, lo, hi,
                    cc::initializer_braced_scalar_parse(c, et, st), nullptr);
            }
        } else {
            v = cc::assignment_parse(c);
            if ((cc::type_is_initializer_aggregate(c, et)) &&
                !cc::initializer_string_initializes(c, et, v) &&
                !((cc::type_is_record(c, et) || cc::type_is_vector(c, et)) &&
                  cc::type_is_compatible(c,
                                         cc::type_unatomic(c, AST_NODE(v)->ty),
                                         cc::type_unatomic(c, et)))) {
                cc::InitializerList *s = cc::initializer_list_new(c, et);

                cc::initializer_list_fill(c, s, 0, false, v, st);
                cc::initializer_list_run_set(c, l, lo, hi, 0, s);
            } else {
                if (!(cc::type_is_array(c, et) || cc::type_is_record(c, et) ||
                      cc::type_is_vector(c, et))) {
                    if (c->constexpr_init) [[unlikely]]
                        cc::constexpr_conversion_check(
                            c, cc::conversion_decay(c, v), et);
                    v = cc::conversion_apply(c, cc::conversion_decay(c, v), et);
                }
                cc::initializer_list_run_set(
                    c, l, lo, hi,
                    (AST_TYPE(c, AST_NODE(v)->ty)->flags &
                     cc::AST_TYPE_FLAG_ATOMIC)
                        ? cc::conversion_decay(c, v)
                        : v,
                    nullptr);
            }
        }
    }
    return hi + 1;
}

/* Continue inside only the last element selected by a designator chain.
   Copy shared ancestors before writing any positional continuation. */
static uint64_t initializer_list_designation(cc::Context *c,
                                             cc::InitializerList *l, bool st)
{
    cc::IdList cursor;
    cc::id_list_init(&cursor);
    uint64_t pos = cc::initializer_list_designation_path(c, l, st, &cursor);
    if (cursor.n > 1) {
        cc::InitializerList *small[16],
            **parents = static_cast<cc::InitializerList **>(
                cursor.n <= 16
                    ? small
                    : cc::heap_allocate(c, cursor.n *
                                               sizeof(cc::InitializerList *)));
        parents[0] = l;
        for (uint32_t i = 1; i < cursor.n; i++)
            parents[i] =
                cc::initializer_list_child(c, parents[i - 1], cursor.v[i - 1]);
        for (uint32_t i = cursor.n; --i > 0;)
            cc::initializer_list_continue(
                c, parents[i], static_cast<uint64_t>(cursor.v[i]) + 1, st);
    }
    return pos;
}

/* clang's -Wexcess-initializers, once per list; the elements are dropped */
static void initializer_list_excess(cc::Context *c, cc::InitializerList *l,
                                    uint32_t loc)
{
    const char *k;
    if (l->array) {
        if (cc::type_is_vector(c, l->ty)) {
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
    cc::report_warning(c, "excess-initializers", true, nullptr, loc, nullptr, 0,
                       nullptr, 0, "excess elements in %s initializer", k);
}

static void initializer_list_fill(cc::Context *c, cc::InitializerList *l,
                                  uint64_t pos, bool braced, uint32_t first,
                                  bool st)
{
    bool excess = false;

    pos = cc::initializer_list_next_position(c, l, pos);
    if (first) {
        if (cc::initializer_list_is_full(l, pos)) {
            cc::initializer_list_excess(c, l, AST_NODE(first)->loc);
            return;
        }
        cc::initializer_list_element_parse(c, l, pos, first, st);
        pos = cc::initializer_list_next_position(c, l, pos + 1);
        if (!braced) {
            if (cc::initializer_list_is_full(l, pos) ||
                !cc::token_is(c, lex::LEX_TOKEN_COMMA) ||
                cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_RIGHT_BRACE ||
                cc::token_at_designator(c, 1))
                return;
            cc::next(c);
        } else if (!cc::token_accept(c, lex::LEX_TOKEN_COMMA)) {
            return;
        }
    }
    for (;;) {
        if (cc::token_is(c, lex::LEX_TOKEN_RIGHT_BRACE))
            return;
        if (cc::token_at_designator(c, 0)) {
            if (!braced)
                return;
            pos = cc::initializer_list_designation(c, l, st);
        } else {
            if (!braced && cc::initializer_list_is_full(l, pos))
                return;
            if (cc::initializer_list_is_full(l, pos)) {
                /* excess elements: clang warns and drops them */
                if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE)) {
                    cc::initializer_excess_warn(c, l->ty, &excess,
                                                cc::initializer_braces_skip(c));
                } else {
                    uint32_t v = cc::assignment_parse(c);

                    cc::initializer_excess_warn(c, l->ty, &excess,
                                                cc::node_range(c, v));
                }
            } else {
                cc::initializer_list_element_parse(c, l, pos, 0, st);
                pos++;
            }
        }
        pos = cc::initializer_list_next_position(c, l, pos);
        if (!braced) {
            if (cc::initializer_list_is_full(l, pos) ||
                !cc::token_is(c, lex::LEX_TOKEN_COMMA) ||
                cc::token_peek(c, 1)->kind == lex::LEX_TOKEN_RIGHT_BRACE ||
                cc::token_at_designator(c, 1))
                return;
            cc::next(c);
            continue;
        }
        if (!cc::token_accept(c, lex::LEX_TOKEN_COMMA))
            return;
    }
}

/* AST_NODE_INITIALIZER: struct/union: aux 0, list of nfield values; array: aux 1, list of (lo, hi, value) */
static uint32_t initializer_list_finish(cc::Context *c, cc::InitializerList *l,
                                        uint32_t loc)
{
    uint32_t n;
    cc::ast_qualified_type ty = l->ty;
    cc::IdList v;

    cc::id_list_init(&v);
    if (l->array && l->unknown)
        ty = cc::type_array(c, AST_TYPE(c, ty)->base, l->max, 0);
    n = cc::node_new(c, cc::AST_NODE_INITIALIZER, ty, loc);
    if (l->array) {
        for (auto &run : l->runs_range()) {
            cc::InitializerRun *r = &run;
            uint32_t x;
            if (r->sub) {
                x = cc::initializer_list_finish(c, r->sub, loc);
            } else {
                x = r->node;
            }

            cc::id_list_append(c, &v, r->lo);
            cc::id_list_append(c, &v, r->hi);
            cc::id_list_append(c, &v, x);
        }
        AST_NODE(n)->aux = 1;
        AST_NODE(n)->c = v.n / 3;
    } else {
        for (uint64_t i = 0; i < l->n; i++)
            cc::id_list_append(
                c, &v,
                l->sub[i] ? cc::initializer_list_finish(c, l->sub[i], loc)
                          : l->slot[i]);
        AST_NODE(n)->aux = l->isunion ? 2 : 0;
        AST_NODE(n)->c = v.n;
        AST_NODE(n)->a = l->ufield;
    }
    AST_NODE(n)->b = cc::id_list_freeze(c, &v);
    return n;
}

/* { ... } for a scalar: the first element */
static uint32_t initializer_braced_scalar_parse(cc::Context *c,
                                                cc::ast_qualified_type ty,
                                                bool st)
{
    uint32_t v = 0, loc = cc::tok(c)->loc;

    cc::initializer_empty_extension_check(c);
    cc::token_expect(c, lex::LEX_TOKEN_LEFT_BRACE, "'{'");
    if (cc::token_is(c, lex::LEX_TOKEN_RIGHT_BRACE)) {
        cc::next(c);
        return cc::node_new(c, cc::AST_NODE_ZERO,
                            AST_QUALIFIED_TYPE_UNQUALIFIED(ty), loc);
    }
    c->ibr++;
    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE))
        v = cc::initializer_braced_scalar_parse(c, ty, st);
    else
        v = cc::conversion_apply_as(
            c, cc::conversion_decay(c, cc::assignment_parse(c)), ty,
            c->cv_what == cc::CC_CONVERSION_CONTEXT_INITIALIZER
                ? cc::CC_CONVERSION_CONTEXT_INITIALIZER
                : 0,
            c->cv_loc);
    {
        bool excess = false;

        while (cc::token_accept(c, lex::LEX_TOKEN_COMMA)) {
            if (cc::token_is(c, lex::LEX_TOKEN_RIGHT_BRACE))
                break;
            if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE))
                cc::initializer_excess_warn(c, ty, &excess,
                                            cc::initializer_braces_skip(c));
            else
                cc::initializer_excess_warn(
                    c, ty, &excess, cc::node_range(c, cc::assignment_parse(c)));
        }
    }
    cc::token_expect(c, lex::LEX_TOKEN_RIGHT_BRACE, "'}'"), c->ibr--;
    return v;
}

/* Clang's GNU array-copy extension accepts nonconstant reads, but not
   observable effects in the compound literal (including volatile reads). */
static bool initializer_array_copy_has_effects(cc::Context *c, uint32_t n,
                                               bool load, unsigned depth)
{
    if (!n)
        return false;
    if (depth > 128)
        return true;
    const cc::node *x = AST_NODE(n);
    if (load && (x->flags & cc::AST_NODE_FLAG_LVALUE) &&
        (AST_QUALIFIED_TYPE_QUALIFIERS(x->ty) & cc::AST_QUALIFIER_VOLATILE))
        return true;
    switch (x->op) {
    case cc::AST_NODE_INITIALIZER:
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::initializer_array_copy_has_effects(
                    c, c->lists[x->b + (x->aux == 1 ? 3 * i + 2 : i)], true,
                    depth + 1))
                return true;
        return false;
    case cc::AST_NODE_COMPOUND_LITERAL:
    case cc::AST_NODE_UNARY:
    case cc::AST_NODE_DEREFERENCE:
        return cc::initializer_array_copy_has_effects(c, x->a, true, depth + 1);
    case cc::AST_NODE_ADDRESS:
    case cc::AST_NODE_MEMBER:
        return cc::initializer_array_copy_has_effects(c, x->a, false,
                                                      depth + 1);
    case cc::AST_NODE_CAST:
        return cc::initializer_array_copy_has_effects(
            c, x->a,
            x->aux != cc::AST_CAST_ARRAY_DECAY &&
                x->aux != cc::AST_CAST_FUNCTION_DECAY,
            depth + 1);
    case cc::AST_NODE_CALL: {
        uint32_t fn = x->a;
        while (AST_NODE(fn)->op == cc::AST_NODE_CAST)
            fn = AST_NODE(fn)->a;
        if (AST_NODE(fn)->op != cc::AST_NODE_VARIABLE)
            return true;
        const cc::sym *f = &c->syms[AST_NODE(fn)->a];
        if (!f->attrs || !c->attr[f->attrs].pure)
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (cc::initializer_array_copy_has_effects(c, c->lists[x->b + i],
                                                       true, depth + 1))
                return true;
        return false;
    }
    case cc::AST_NODE_BUILTIN: {
        cc::Value v;
        return !cc::constant_eval(c, n, &v);
    }
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_COMMA:
    case cc::AST_NODE_COMPLEX:
        return cc::initializer_array_copy_has_effects(c, x->a, true,
                                                      depth + 1) ||
               cc::initializer_array_copy_has_effects(c, x->b, true, depth + 1);
    case cc::AST_NODE_CONDITIONAL:
        return cc::initializer_array_copy_has_effects(c, x->a, true,
                                                      depth + 1) ||
               cc::initializer_array_copy_has_effects(c, x->b, true,
                                                      depth + 1) ||
               cc::initializer_array_copy_has_effects(c, x->c, true, depth + 1);
    default:
        return cc::expression_has_side_effects(c, n);
    }
}

CC_PRIVATE uint32_t initializer_parse(cc::Context *c,
                                      cc::ast_qualified_type *ty, bool st)
{
    uint32_t loc = cc::tok(c)->loc;
    cc::ast_qualified_type t = *ty;

    if (cc::token_is(c, lex::LEX_TOKEN_LEFT_BRACE)) {
        if (cc::type_is_char_array(c, t) &&
            cc::initializer_is_braced_string(c)) {
            uint32_t s;

            cc::next(c), c->ibr++;
            s = cc::literal_string_parse(c);
            cc::token_accept(c, lex::LEX_TOKEN_COMMA);
            cc::token_expect(c, lex::LEX_TOKEN_RIGHT_BRACE, "'}'"), c->ibr--;
            cc::initializer_string_fit_check(c, t, s);
            if (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_INCOMPLETE)
                *ty = AST_QUALIFIED_TYPE(
                    AST_QUALIFIED_TYPE_INDEX(cc::type_array(
                        c, AST_TYPE(c, t)->base, c->strs[AST_NODE(s)->a].n, 0)),
                    AST_QUALIFIED_TYPE_QUALIFIERS(t));
            return s;
        }
        if (cc::type_is_initializer_aggregate(c, t)) {
            cc::InitializerList *l;
            uint32_t n;

            if (cc::type_is_record(c, t) && !cc::type_complete(c, t)) {
                cc::report_error(
                    c,
                    c->cv_what == cc::CC_CONVERSION_CONTEXT_INITIALIZER
                        ? c->cv_loc
                        : loc,
                    "variable has incomplete type '%s'", cc::tyname(c, t));
                cc::report_forward_note(c, t);
                cc::token_skip_balanced(c);
                return cc::node_new(c, cc::AST_NODE_ZERO, t, loc);
            }
            l = cc::initializer_list_new(c, AST_QUALIFIED_TYPE_UNQUALIFIED(t));
            uint32_t ob = cc::tok(c)->loc;

            cc::initializer_empty_extension_check(c);
            cc::next(c), c->ibr++;
            cc::initializer_list_fill(c, l, 0, true, 0, st);
            cc::token_expect_match(c, lex::LEX_TOKEN_RIGHT_BRACE, ob), c->ibr--;
            n = cc::initializer_list_finish(c, l, loc);
            *ty = AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(AST_NODE(n)->ty),
                                     AST_QUALIFIED_TYPE_QUALIFIERS(t));
            return n;
        }
        return cc::initializer_braced_scalar_parse(c, t, st);
    }
    {
        uint32_t v = cc::assignment_parse(c);

        if (cc::type_is_array(c, t)) {
            if (AST_NODE(v)->op == cc::AST_NODE_COMPOUND_LITERAL &&
                cc::type_is_array(c, AST_NODE(v)->ty)) {
                uint32_t at;
                if (c->cv_what == cc::CC_CONVERSION_CONTEXT_INITIALIZER) {
                    at = c->cv_loc;
                } else {
                    at = loc;
                }
                if (!cc::type_is_compatible(c, t, AST_NODE(v)->ty)) {
                    cc::report_error(
                        c, at,
                        "cannot initialize array of type '%s' with "
                        "array of type '%s'",
                        cc::tyname(c, t), cc::tyname(c, AST_NODE(v)->ty));
                    return v;
                }
                if (cc::initializer_array_copy_has_effects(c, AST_NODE(v)->a,
                                                           true, 0)) {
                    cc::report_error(
                        c, at,
                        "cannot initialize array of type '%s' with "
                        "non-constant array of type '%s'",
                        cc::tyname(c, t), cc::tyname(c, AST_NODE(v)->ty));
                    return v;
                }
                CC_REPORT_EXTENSION(
                    c, "gnu-compound-literal-initializer",
                    cc::warning_group_gnu, at,
                    "initialization of an array of type '%s' from a compound "
                    "literal of type '%s' is a GNU extension",
                    cc::tyname(c, t), cc::tyname(c, AST_NODE(v)->ty));
                if (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_INCOMPLETE)
                    *ty = AST_QUALIFIED_TYPE(
                        AST_QUALIFIED_TYPE_INDEX(AST_NODE(v)->ty),
                        AST_QUALIFIED_TYPE_QUALIFIERS(t));
                return v;
            }
            if (!cc::initializer_string_initializes(c, t, v)) {
                uint32_t selected;
                if (c->cv_what == cc::CC_CONVERSION_CONTEXT_INITIALIZER) {
                    selected = c->cv_loc;
                } else {
                    selected = loc;
                }
                cc::report_error(
                    c, selected,
                    "array initializer must be an initializer list");
                return v;
            }
            cc::initializer_string_fit_check(c, t, v);
            if (AST_TYPE(c, t)->flags & cc::AST_TYPE_FLAG_INCOMPLETE)
                *ty = AST_QUALIFIED_TYPE(
                    AST_QUALIFIED_TYPE_INDEX(cc::type_array(
                        c, AST_TYPE(c, t)->base, c->strs[AST_NODE(v)->a].n, 0)),
                    AST_QUALIFIED_TYPE_QUALIFIERS(t));
            return v;
        }
        if (cc::type_is_record(c, t) && !cc::type_is_complex(c, t)) {
            if (!cc::type_is_compatible(c,
                                        cc::type_unatomic(c, AST_NODE(v)->ty),
                                        cc::type_unatomic(c, t)))
                cc::report_error(
                    c, loc,
                    "initializing with an expression of incompatible type");
            return cc::conversion_decay(c, v);
        }
        return cc::conversion_apply_as(
            c, cc::conversion_decay(c, v), t,
            c->cv_what == cc::CC_CONVERSION_CONTEXT_INITIALIZER
                ? cc::CC_CONVERSION_CONTEXT_INITIALIZER
                : 0,
            c->cv_loc);
    }
}

/* clang's location for a diagnostic about expression n (getExprLoc: a call's callee) */
CC_PRIVATE uint32_t expression_location(cc::Context *c, uint32_t n)
{
    while (AST_NODE(n)->op == cc::AST_NODE_CAST && AST_NODE(n)->a &&
           !c->span[n].e)
        n = AST_NODE(n)->a;
    if (AST_NODE(n)->op == cc::AST_NODE_CALL && AST_NODE(n)->a)
        return cc::node_range(c, AST_NODE(n)->a).b;
    return AST_NODE(n)->loc;
}

/*
 * Whether init can initialise an object of static storage of type ty: the
 * walk of the emitter's data_init (codegen/data-objects.cpp) without writing, so the error
 * comes from the front end, also for an object never emitted (clang Sema).
 * *bad: the first element that is not a constant.
 */
CC_PRIVATE bool initializer_static_is_ok(cc::Context *c,
                                         cc::ast_qualified_type ty,
                                         uint32_t init, uint32_t *bad)
{
    const cc::node *x;
    cc::Value cv;

    if (!init)
        return true;
    x = AST_NODE(init);
    if (x->op == cc::AST_NODE_ZERO ||
        ((x->flags & cc::AST_NODE_FLAG_ERROR) && !c->sie))
        return true;
    if (x->op == cc::AST_NODE_INITIALIZER) {
        const uint32_t *v = &c->lists[x->b];

        if (x->aux == 1) {
            for (uint32_t i = 0; i < x->c; i++)
                if (!cc::initializer_static_is_ok(c, AST_TYPE(c, ty)->base,
                                                  v[3 * i + 2], bad))
                    return false;
            return true;
        }
        const cc::tag *r = &c->tags[AST_TYPE(c, ty)->aux];

        for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
            const cc::field *f = &r->f[i];

            if ((x->aux == 2 && i != x->a) || !v[i])
                continue;
            if (f->bitfield) {
                if (!cc::constant_eval(c, v[i], &cv) ||
                    (cv.kind != cc::CC_VALUE_INTEGER &&
                     cv.kind != cc::CC_VALUE_BITINT)) {
                    *bad = v[i];
                    return false;
                }
                continue;
            }
            if (!cc::initializer_static_is_ok(c, f->ty, v[i], bad))
                return false;
        }
        return true;
    }
    if (x->op == cc::AST_NODE_COMMA) {
        if (cc::initializer_static_is_ok(c, AST_NODE(x->a)->ty, x->a, bad) &&
            cc::initializer_static_is_ok(c, ty, x->b, bad))
            return true;
        *bad = init;
        return false;
    }
    {
        uint32_t selected;

        if (cc::initializer_subobject_find(c, init, &selected))
            return cc::initializer_static_is_ok(c, ty, selected, bad);
    }
    if (x->op == cc::AST_NODE_STRING && cc::type_is_array(c, ty))
        return true;
    if (x->op == cc::AST_NODE_COMPOUND_LITERAL)
        return cc::initializer_static_is_ok(c, ty, x->a, bad);
    if (x->op == cc::AST_NODE_COMPLEX) {
        cc::ast_qualified_type et = c->tags[AST_TYPE(c, x->ty)->aux].f[0].ty;

        return cc::initializer_static_is_ok(c, et, x->a, bad) &&
               cc::initializer_static_is_ok(c, et, x->b, bad);
    }
    if (x->op == cc::AST_NODE_CAST && x->aux == cc::AST_CAST_NOP &&
        (cc::type_is_record(c, ty) || cc::type_is_array(c, ty) ||
         cc::type_is_vector(c, ty)))
        return cc::initializer_static_is_ok(c, ty, x->a, bad);
    if ((cc::type_is_record(c, ty) || cc::type_is_array(c, ty) ||
         cc::type_is_vector(c, ty))) {
        uint32_t m = init;

        while (AST_NODE(m)->op == cc::AST_NODE_CAST)
            m = AST_NODE(m)->a;
        if (AST_NODE(m)->op == cc::AST_NODE_VARIABLE &&
            c->syms[AST_NODE(m)->a].body)
            return true;
        *bad = init;
        return false;
    }
    if (!cc::constant_eval(c, init, &cv) ||
        (cv.kind != cc::CC_VALUE_INTEGER && cv.kind != cc::CC_VALUE_BITINT &&
         cv.kind != cc::CC_VALUE_FLOAT && cv.kind != cc::CC_VALUE_ADDRESS)) {
        *bad = init;
        return false;
    }
    return true;
}

} // namespace cc
