/* vcc front end: expression semantic actions (operators, members) and primary and postfix parsing */
#include <array>
#include <string_view>
#include "common/format.h"
#include "common/attributes.h"
#include "common/literal.h"
#include <ctype.h>

#include "cc-internal.h"
#include "port/cpu.h"

namespace cc
{

/* ---------------- expressions: operators ---------------- */

/* clang -pedantic: arithmetic on void * (GNU: element size 1) */
static inline void pointer_void_arithmetic_check(cc::Context *c,
                                                 cc::AstQualifiedType pt,
                                                 uint32_t loc, bool two)
{
    static constexpr const char *const g[] = {"pointer-arith", "gnu",
                                              "pedantic", nullptr};

    if (cc::type_kind(c, cc::type_at(c, pt)->base) == cc::AstTypeSveBuiltin)
        [[unlikely]] {
        cc::report_error(c, loc,
                         "arithmetic on a pointer to sizeless type '%s'",
                         cc::tyname(c, cc::type_at(c, pt)->base));
        return;
    }
    if (cc::type_kind(c, cc::type_at(c, pt)->base) == cc::AstTypeVoid)
        [[unlikely]]
        cc::report_extension(
            c, "gnu-pointer-arith", g, loc,
            two ? "arithmetic on pointers to void is a GNU extension"
                : "arithmetic on a pointer to void is a GNU extension");
}

/* clang (GCC vector splat): the scalar s may become the element type et without truncation */
static bool vector_scalar_is_ok(cc::Context *c, uint32_t s,
                                cc::AstQualifiedType et)
{
    cc::AstQualifiedType st = cc::ast_type_unqualified(cc::node_at(c, s)->ty);
    if (cc::type_kind(c, et) == cc::AstTypeBool)
        return cc::type_is_integer(c, st);
    cc::Value v{};
    bool k = false;

    /* (the type before the integer promotion: short, char) */
    if (cc::node_at(c, s)->op == cc::AstNodeCast &&
        cc::node_at(c, s)->aux == cc::AstCastInteger && !c->span[s].e &&
        cc::type_is_integer(c, cc::node_at(c, cc::node_at(c, s)->a)->ty))
        st = cc::ast_type_unqualified(cc::node_at(c, cc::node_at(c, s)->a)->ty);
    if (cc::type_kind(c, st) == cc::AstTypeEnum)
        st = cc::type_at(c, st)->base;
    memset(&v, 0, sizeof v);
    k = cc::constant_eval(c, s, &v) &&
        (v.kind == cc::CcValueInteger || v.kind == cc::CcValueFloat);
    if (cc::type_is_integer(c, et)) {
        unsigned b = static_cast<unsigned>(cc::type_size(c, et)) * 8;

        if (cc::type_is_float(c, st))
            return false;
        if (k && v.kind == cc::CcValueInteger) {
            if (b >= 128)
                return true; /* (clang: whatever the signedness) */
            if (cc::type_is_signed(c, et))
                return v.i >= -(static_cast<I128>(1) << (b - 1)) &&
                       v.i < (static_cast<I128>(1) << (b - 1));
            /* (clang: -18 into unsigned lanes) */
            return v.i >= -(static_cast<I128>(1) << (b - 1)) &&
                   v.i < (static_cast<I128>(1) << b);
        }
        /* Signed-to-unsigned at the same width preserves every source bit.
		 * The reverse conversion can lose the unsigned scalar's top bit. */
        return cc::type_size(c, st) < cc::type_size(c, et) ||
               (cc::type_size(c, st) == cc::type_size(c, et) &&
                (!cc::type_is_signed(c, et) || cc::type_is_signed(c, st)));
    }
    if (k && v.kind == cc::CcValueInteger) {
        if (cc::type_size(c, et) == 4) {
            return static_cast<I128>(static_cast<float>(v.i)) == v.i;
        }
        return static_cast<I128>(static_cast<double>(v.i)) == v.i;
    }
    if (k && v.kind == cc::CcValueFloat && !v.ld)
        return cc::type_size(c, et) != 4 ||
               static_cast<double>(static_cast<float>(v.f)) == v.f;
    if (cc::type_is_float(c, st))
        return cc::type_size(c, st) <= cc::type_size(c, et);
    return cc::type_size(c, st) * 8 <= (cc::type_size(c, et) == 4 ? 24u : 53u);
}

/* the scalar operand s of a GNU vector operation (vt) at the operator loc: false after the error */
static bool vector_scalar_check(cc::Context *c, uint32_t s,
                                cc::AstQualifiedType vt, uint32_t loc)
{
    if ((cc::type_at(c, vt)->ext && !cc::type_is_bool_vector(c, vt)) ||
        !cc::type_is_arithmetic(c, cc::node_at(c, s)->ty) ||
        cc::vector_scalar_is_ok(c, s, cc::type_at(c, vt)->base))
        return true;
    cc::report_error(
        c, loc,
        "cannot convert between scalar type '%s' and vector type "
        "'%s' as implicit conversion would cause truncation",
        cc::tyname(c, cc::ast_type_unqualified(cc::node_at(c, s)->ty)),
        cc::tyname(c, vt));
    return false;
}

/* ext_vector_type swizzles: v.x, v.xyz, v.s01, v.hi/.lo/.even/.odd (clang's OpenCL components) */
static int swizzle_index(char ch, int set)
{
    static std::array<const char *const, 2> sets = {"xyzw", "rgba"};
    const char *q = strchr(sets[static_cast<size_t>(set)], ch);

    if (ch && q) {
        return static_cast<int>(q - sets[static_cast<size_t>(set)]);
    }
    return -1;
}

static void swizzle_range_error(cc::Context *c, uint32_t loc,
                                cc::AstQualifiedType vt)
{
    diag::Span r = {
        .b = loc,
        .e = pp::token_end_find(
            c->p, c->prevloc)}; /* (loc: the '.', the name just consumed) */

    cc::report(c, "error", loc, &r, 1, nullptr, 0,
               "vector component access exceeds type '%s'", cc::tyname(c, vt));
}

static uint32_t vector_swizzle_build(cc::Context *c, uint32_t n, uint32_t id,
                                     uint32_t loc)
{
    cc::AstQualifiedType vt = cc::ast_type_unqualified(cc::node_at(c, n)->ty),
                         et = cc::type_at(c, vt)->base;
    int ne = cc::type_at(c, vt)->ext;
    int k = 0;
    std::array<int, 16> ix;
    const char *s = cc::identifier_string(id);
    int len = cc::identifier_length(id);

    if (cc::type_is_bool_vector(c, vt)) {
        cc::report_error(c, loc, "illegal vector component name '%.*s'", len,
                         s);
        return cc::node_integer_new(c, 0, et, loc);
    }

    if (len == 2 && !memcmp(s, "hi", 2)) {
        for (int i = 0; i < (ne + 1) / 2; i++) {
            if ((ne + 1) / 2 + i < ne) {
                ix[static_cast<size_t>(k++)] = (ne + 1) / 2 + i;
            } else {
                ix[static_cast<size_t>(k++)] = -1;
            }
        }
    } else if (len == 2 && !memcmp(s, "lo", 2)) {
        for (int i = 0; i < (ne + 1) / 2; i++)
            ix[static_cast<size_t>(k++)] = i;
    } else if ((len == 4 && !memcmp(s, "even", 4)) ||
               (len == 3 && !memcmp(s, "odd", 3))) {
        for (int i = len == 3; i < ne && k < 16; i += 2)
            ix[static_cast<size_t>(k++)] = i;
    } else if ((s[0] == 's' || s[0] == 'S') && len > 1) {
        for (int i = 1; i < len && k < 16; i++) {
            int d = common::hex_digit_value(s[i]);
            if (d < 0)
                d = 99;

            if (d >= ne) {
                cc::swizzle_range_error(c, loc, vt);
                return cc::node_integer_new(c, 0, et, loc);
            }
            ix[static_cast<size_t>(k++)] = d;
        }
    } else {
        int set = 0;
        if (cc::swizzle_index(s[0], 0) >= 0) {
            set = 0;
        } else {
            set = 1;
        }

        for (int i = 0; i < len && k < 16; i++) {
            int d = cc::swizzle_index(s[i], set);

            if (d < 0) {
                cc::report_error(c, loc, "illegal vector component name '%c'",
                                 s[i]);
                return cc::node_integer_new(c, 0, et, loc);
            }
            if (d >= ne) {
                cc::swizzle_range_error(c, loc, vt);
                return cc::node_integer_new(c, 0, et, loc);
            }
            ix[static_cast<size_t>(k++)] = d;
        }
    }
    if (k == 1) { /* one lane: v[i] (an lvalue when v is one) */
        uint32_t b = 0;

        if (ix[0] < 0)
            return cc::node_integer_new(c, 0, et, loc);
        if (cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue)
            b = cc::cast_insert(
                c, cc::address_of_build(c, n, loc),
                cc::type_pointer(
                    c, cc::ast_qualified_type(
                           cc::ast_type_index(et),
                           cc::ast_type_qualifiers(cc::node_at(c, n)->ty))),
                cc::AstCastPointerToPointer);
        else
            b = cc::cast_insert(c, cc::node_rvalue(c, n),
                                cc::type_pointer(c, et),
                                cc::AstCastVectorAddress);
        b = cc::node_new_operands(
            c, cc::AstNodeIndex, cc::type_at(c, cc::node_at(c, b)->ty)->base,
            loc, cc::node_rvalue(c, b),
            cc::node_integer_new(c, ix[0], c->t_ptrdiff, loc));
        cc::node_at(c, b)->flags = cc::AstNodeFlagLvalue;
        cc::node_at(c, b)->c = vt;
        return b;
    }
    { /* several: a shuffle into an ext vector of k lanes (an rvalue; vcc: not assignable) */
        uint64_t es = cc::type_size(c, et), p = 1;
        cc::Ctype rv{};
        cc::IdList args;
        uint32_t a = cc::node_rvalue(c, n);
        cc::AstQualifiedType rt = 0;

        while (p < static_cast<uint64_t>(k) * es)
            p <<= 1;
        rv = *cc::type_at(c, cc::type_vector(c, et, static_cast<uint32_t>(p)));
        rv.ext = static_cast<uint16_t>(k);
        rt = cc::ast_qualified_type(cc::type_intern(c, &rv), 0);
        cc::id_list_init(c, &args);
        cc::id_list_append(&args, a);
        cc::id_list_append(&args, a);
        for (uint64_t i = 0; i < p / es; i++)
            cc::id_list_append(&args,
                               cc::node_integer_new(
                                   c, i < static_cast<uint64_t>(k) ? ix[i] : -1,
                                   cc::type_basic(cc::AstTypeInt), loc));
        return cc::builtin_node_new(c, cc::CcBuiltinShufflevector, rt, loc,
                                    &args);
    }
}

CC_PRIVATE uint32_t binary_build(cc::Context *c, int op, uint32_t l, uint32_t r,
                                 uint32_t loc)
{
    cc::AstQualifiedType lt = 0, rt = 0;

    if (op == lex::LexTokenAmpersandAmpersand || op == lex::LexTokenPipePipe) {
        l = cc::condition_scalar(c, cc::conversion_decay(c, l),
                                 "logical operator");
        r = cc::condition_scalar(c, cc::conversion_decay(c, r),
                                 "logical operator");
        return cc::node_new_operands(c,
                                     op == lex::LexTokenAmpersandAmpersand
                                         ? cc::AstNodeLogicalAnd
                                         : cc::AstNodeLogicalOr,
                                     cc::type_basic(cc::AstTypeInt), loc, l, r);
    }
    l = cc::node_rvalue(c, l), r = cc::node_rvalue(c, r);
    lt = cc::node_at(c, l)->ty, rt = cc::node_at(c, r)->ty;
    if (cc::type_is_complex(c, lt) || cc::type_is_complex(c, rt))
        return cc::complex_binary(c, op, l, r, loc);
    if (cc::type_is_vector(c, lt) || cc::type_is_vector(c, rt)) {
        /* lane-wise: two vectors of one size, or a vector and a scalar (each lane against it);
		 * comparisons give the signed integer vector of the same lanes (-1 / 0) */
        cc::AstQualifiedType vt = cc::ast_type_unqualified(
                                 cc::type_is_vector(c, lt) ? lt : rt),
                             et = cc::type_at(c, vt)->base;
        bool both = cc::type_is_vector(c, lt) && cc::type_is_vector(c, rt);
        bool shift =
            op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater;
        cc::AstQualifiedType res = vt;

        if (cc::type_is_bool_vector(c, vt) &&
            !(op == lex::LexTokenAmpersand || op == lex::LexTokenPipe ||
              op == lex::LexTokenCaret || lex::token_is_comparison(op)))
            cc::operands_invalid_report(c, op, l, r, loc);

        if ((both && cc::type_at(c, lt)->size != cc::type_at(c, rt)->size) ||
            (!both &&
             !cc::type_is_arithmetic(c, cc::type_is_vector(c, lt) ? rt : lt)) ||
            ((op == lex::LexTokenPercent || op == lex::LexTokenAmpersand ||
              op == lex::LexTokenPipe || op == lex::LexTokenCaret || shift) &&
             !cc::type_is_integer(c, et)))
            cc::operands_invalid_report(c, op, l, r, loc);
        else if (!both && !shift &&
                 !cc::vector_scalar_check(c, cc::type_is_vector(c, lt) ? r : l,
                                          vt, loc))
            return cc::node_binary_new(
                c, op,
                lex::token_is_comparison(op) ? cc::type_vector_mask(c, vt) : vt,
                l, l, loc); /* (stands in; diagnosed) */
        if (both) {
            l = cc::conversion_apply(c, l, vt);
            cc::AstQualifiedType selected = 0;
            if (both && shift) {
                selected = cc::ast_type_unqualified(rt);
            } else {
                selected = vt;
            }
            r = cc::conversion_apply(c, r, selected);
        } else if (cc::type_is_vector(c, lt)) {
            r = cc::conversion_apply(c, r, et);
        } else {
            l = cc::conversion_apply(c, l, et);
        }
        if (lex::token_is_comparison(op))
            res = cc::type_vector_mask(c, vt);
        return cc::node_binary_new(c, op, res, l, r, loc);
    }
    if (cc::type_is_arithmetic(c, lt) && cc::type_is_arithmetic(c, rt)) {
        cc::AstQualifiedType ct = 0;

        if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) {
            if (!cc::type_is_integer(c, lt) || !cc::type_is_integer(c, rt))
                cc::operands_invalid_report(c, op, l, r, loc);
            return cc::node_binary_new(c, op, lt, l, r, loc);
        }
        if ((op == lex::LexTokenPercent || op == lex::LexTokenAmpersand ||
             op == lex::LexTokenPipe || op == lex::LexTokenCaret) &&
            (!cc::type_is_integer(c, lt) || !cc::type_is_integer(c, rt)))
            cc::operands_invalid_report(c, op, l, r, loc);
        ct = cc::type_arithmetic_conversion(c, lt, rt);
        l = cc::conversion_apply(c, l, ct), r = cc::conversion_apply(c, r, ct);
        return cc::node_binary_new(
            c, op,
            lex::token_is_comparison(op) ? cc::type_basic(cc::AstTypeInt) : ct,
            l, r, loc);
    }
    if (op == lex::LexTokenPlus && cc::type_is_pointer(c, rt) &&
        cc::type_is_integer(c, lt)) {
        uint32_t t = l;

        l = r, r = t;
        lt = cc::node_at(c, l)->ty, rt = cc::node_at(c, r)->ty;
    }
    if ((op == lex::LexTokenPlus || op == lex::LexTokenMinus) &&
        cc::type_is_pointer(c, lt) && cc::type_is_integer(c, rt)) {
        cc::pointer_void_arithmetic_check(c, lt, loc, false);
        r = cc::conversion_apply(c, r, c->t_ptrdiff);
        return cc::node_binary_new(c, op, lt, l, r, loc);
    }
    if (op == lex::LexTokenMinus && cc::type_is_pointer(c, lt) &&
        cc::type_is_pointer(c, rt)) {
        cc::pointer_void_arithmetic_check(c, lt, loc, true);
        return cc::node_binary_new(c, op, c->t_ptrdiff, l, r, loc);
    }
    if (lex::token_is_comparison(op) &&
        (cc::type_is_pointer(c, lt) || cc::type_is_pointer(c, rt))) {
        cc::AstQualifiedType ot = 0;
        if (cc::type_is_pointer(c, lt)) {
            ot = rt;
        } else {
            ot = lt;
        }

        if (!cc::type_is_pointer(c, ot) && !cc::type_is_integer(c, ot) &&
            cc::type_kind(c, ot) != cc::AstTypeEnum) { /* (p == 0.5) */
            cc::operands_invalid_report(c, op, l, r, loc);
            return cc::node_error_new(c, loc);
        }
        if (!cc::type_is_pointer(c, lt))
            l = cc::conversion_apply(c, l, rt);
        else if (!cc::type_is_pointer(c, rt))
            r = cc::conversion_apply(c, r, lt);
        return cc::node_binary_new(c, op, cc::type_basic(cc::AstTypeInt), l, r,
                                   loc);
    }
    cc::operands_invalid_report(c, op, l, r, loc);
    return cc::node_error_new(c, loc);
}

CC_PRIVATE uint32_t assignment_build(cc::Context *c, int op, uint32_t l,
                                     uint32_t r, uint32_t loc)
{
    cc::AstQualifiedType lt =
        cc::ast_type_unqualified(cc::type_unatomic(c, cc::node_at(c, l)->ty));
    uint32_t n = 0;

    if (!cc::node_require_lvalue(c, l, loc)) [[unlikely]]
        return cc::node_error_new(c,
                                  loc); /* clang: the assignment is invalid */
    cc::array_bounds_warn(c, l, false);
    r = cc::conversion_decay(c, r);
    if ((cc::type_at(c, cc::node_at(c, l)->ty)->flags &
         cc::AstTypeFlagAtomic) &&
        (cc::atomic_wide_type_is_wide(c, cc::node_at(c, l)->ty) ||
         (op && cc::type_is_complex(c, lt))))
        return cc::atomic_wide_assignment_build(c, l, r, op, false, loc);
    if (op &&
        (cc::type_is_complex(c, lt) ||
         cc::type_is_complex(
             c, cc::node_at(c, r)->ty))) /* l = l op r (l evaluated twice) */
        return cc::assignment_build(
            c, 0, l,
            cc::complex_binary(c, op, cc::node_rvalue(c, l),
                               cc::node_rvalue(c, r), loc,
                               cc::type_is_complex(c, lt)),
            loc);
    if (!op) {
        const cc::Field *bf = cc::node_bitfield(c, l);

        if (bf)
            cc::conversion_bitfield_constant_check(c, bf, r, loc);
        r = cc::conversion_apply_as(c, r, lt, cc::CcConversionContextAssignment,
                                    loc);
        n = cc::node_new_operands(c, cc::AstNodeAssign, lt, loc, l, r);
        return n;
    }
    {
        cc::AstQualifiedType pt = cc::node_promoted_type(c, l), rt = 0;

        r = cc::node_rvalue(c, r);
        rt = cc::node_at(c, r)->ty;
        if (cc::type_is_pointer(c, lt) &&
            (op == lex::LexTokenPlus || op == lex::LexTokenMinus)) {
            cc::pointer_void_arithmetic_check(c, lt, loc, false);
            r = cc::conversion_apply(c, r, c->t_ptrdiff);
            pt = lt;
        } else if (cc::type_is_vector(c, lt)) {
            if (cc::type_is_bool_vector(c, lt) &&
                op != lex::LexTokenAmpersand && op != lex::LexTokenPipe &&
                op != lex::LexTokenCaret)
                cc::report_error(c, loc,
                                 "invalid operands to compound assignment");
            if (cc::type_is_vector(c, rt)
                    ? cc::type_at(c, lt)->size != cc::type_at(c, rt)->size
                    : !cc::type_is_arithmetic(c, rt))
                cc::report_error(c, loc,
                                 "invalid operands to compound assignment");
            else if (!cc::type_is_vector(c, rt) &&
                     op != lex::LexTokenLessLess &&
                     op != lex::LexTokenGreaterGreater)
                cc::vector_scalar_check(c, r, cc::ast_type_unqualified(lt),
                                        loc);
            r = cc::conversion_apply(c, r,
                                     cc::type_is_vector(c, rt)
                                         ? cc::ast_type_unqualified(lt)
                                         : cc::type_at(c, lt)->base);
            pt = cc::ast_type_unqualified(lt);
        } else if (op == lex::LexTokenLessLess ||
                   op == lex::LexTokenGreaterGreater) {
            /* computation type is the promoted lhs */
        } else if (cc::type_is_arithmetic(c, pt) &&
                   cc::type_is_arithmetic(c, rt)) {
            pt = cc::type_arithmetic_conversion(c, pt, rt);
            r = cc::conversion_apply(c, r, pt);
        } else {
            cc::report_error(c, loc, "invalid operands to compound assignment");
            return cc::node_error_new(c, loc);
        }
        n = cc::node_new_operands(c, cc::AstNodeAssign, lt, loc, l, r);
        cc::node_at(c, n)->aux = static_cast<uint16_t>(op);
        cc::node_at(c, n)->c = pt; /* computation type */
        return n;
    }
}

/* the type of a ?: with these (decayed) arms */
CC_PRIVATE uint32_t conditional_build(cc::Context *c, uint32_t cond, uint32_t a,
                                      uint32_t b, uint32_t loc)
{
    uint32_t ra = 0, rb = 0, n = 0;
    cc::AstQualifiedType at = 0, bt = 0, t = 0;

    if (a) {
        ra = cc::node_rvalue(c, a);
    } else {
        ra = cc::node_rvalue(c, cond);
    }
    rb = cc::node_rvalue(c, b);
    at = cc::node_at(c, ra)->ty, bt = cc::node_at(c, rb)->ty;
    if (cc::type_is_bool_vector(c, cc::node_at(c, cond)->ty)) {
        cc::AstQualifiedType vt = cc::node_at(c, cond)->ty;
        if ((!cc::type_is_bool_vector(c, at) &&
             !cc::type_is_bool_vector(c, bt)) ||
            (cc::type_is_vector(c, at) && !cc::type_is_compatible(c, at, vt)) ||
            (cc::type_is_vector(c, bt) && !cc::type_is_compatible(c, bt, vt))) {
            cc::report_error(c, loc,
                             "incompatible vector condition and result types");
            return cc::node_error_new(c, loc);
        }
        uint32_t pre = 0;
        cond = cc::lowering_once(c, cc::node_rvalue(c, cond), &pre);
        uint32_t neg = cc::node_new(c, cc::AstNodeUnary, vt, loc);
        cc::node_at(c, neg)->aux = lex::LexTokenTilde,
                       cc::node_at(c, neg)->a = cond;
        uint32_t result = cc::binary_build(
            c, lex::LexTokenPipe,
            cc::binary_build(c, lex::LexTokenAmpersand, cond,
                             cc::conversion_apply(c, ra, vt), loc),
            cc::binary_build(c, lex::LexTokenAmpersand, neg,
                             cc::conversion_apply(c, rb, vt), loc),
            loc);
        return cc::lowering_sequence(c, pre, result);
    }
    if ((cc::type_is_complex(c, at) || cc::type_is_complex(c, bt)) &&
        (cc::type_is_arithmetic(c, at) || cc::type_is_complex(c, at)) &&
        (cc::type_is_arithmetic(c, bt) || cc::type_is_complex(c, bt))) {
        t = cc::type_complex(
            c, cc::type_arithmetic_conversion(
                   c,
                   cc::type_is_complex(c, at) ? cc::complex_element_type(c, at)
                                              : at,
                   cc::type_is_complex(c, bt) ? cc::complex_element_type(c, bt)
                                              : bt));
        ra = cc::conversion_apply(c, ra, t),
        rb = cc::conversion_apply(c, rb, t);
    } else if (cc::type_is_arithmetic(c, at) && cc::type_is_arithmetic(c, bt)) {
        t = cc::type_arithmetic_conversion(c, at, bt);
        ra = cc::conversion_apply(c, ra, t),
        rb = cc::conversion_apply(c, rb, t);
    } else if (cc::type_is_void(c, at) || cc::type_is_void(c, bt)) {
        t = cc::type_basic(cc::AstTypeVoid);
    } else if (cc::type_is_pointer(c, at) && cc::type_is_pointer(c, bt)) {
        cc::AstQualifiedType pa = cc::type_at(c, at)->base,
                             pb = cc::type_at(c, bt)->base;
        int q = cc::ast_type_qualifiers(pa) | cc::ast_type_qualifiers(pb);

        if (cc::expression_is_null_pointer_constant(c, rb) &&
            !cc::expression_is_null_pointer_constant(c, ra))
            t = at;
        else if (cc::expression_is_null_pointer_constant(c, ra) &&
                 !cc::expression_is_null_pointer_constant(c, rb))
            t = bt;
        else if (cc::type_is_void(c, pa) || cc::type_is_void(c, pb))
            t = cc::type_pointer(c, cc::ast_qualified_type(cc::AstTypeVoid, q));
        else if (cc::type_is_compatible(c, pa, pb))
            t = cc::type_pointer(
                c, cc::ast_qualified_type(
                       cc::ast_type_index(cc::type_composite(c, pa, pb)), q));
        else
            t = cc::type_pointer(
                c, cc::ast_qualified_type(cc::AstTypeVoid,
                                          q)); /* clang: warning, void * */
        ra = cc::conversion_apply(c, ra, t),
        rb = cc::conversion_apply(c, rb, t);
    } else if ((cc::type_is_pointer(c, at) && cc::type_is_integer(c, bt)) ||
               (cc::type_is_pointer(c, bt) && cc::type_is_integer(c, at))) {
        bool pa = cc::type_is_pointer(c, at);

        uint32_t selected = 0;
        if (pa) {
            selected = rb;
        } else {
            selected = ra;
        }
        if (!cc::expression_is_null_pointer_constant(
                c, selected)) { /* (clang: not for a null pointer constant) */
            std::array<diag::Span, 2> r = {cc::node_range(c, ra),
                                           cc::node_range(c, rb)};
            std::array<char, 256> an;

            snprintf(an.data(), sizeof an, "%s", cc::tyname(c, at));
            cc::report_warning(c, "conditional-type-mismatch", true, nullptr,
                               loc, r.data(), 2, nullptr, 0,
                               "pointer/integer type mismatch in conditional "
                               "expression ('%s' and '%s')",
                               an.data(), cc::tyname(c, bt));
        }
        if (pa) {
            t = at;
        } else {
            t = bt;
        }
        if (pa)
            rb = cc::conversion_apply(c, rb, t);
        else
            ra = cc::conversion_apply(c, ra, t);
    } else if ((cc::type_is_record(c, at) || cc::type_is_vector(c, at) ||
                cc::type_kind(c, at) == cc::AstTypeSveBuiltin) &&
               cc::type_is_compatible(c, at, bt)) {
        t = cc::ast_type_unqualified(at);
    } else {
        cc::report_error(
            c, loc, "incompatible operand types in conditional expression");
        return cc::node_error_new(c, loc);
    }
    n = cc::node_new(c, cc::AstNodeConditional, t, loc);
    cc::node_at(c, n)->a = cc::conversion_decay(c, cond);
    cc::node_at(c, n)->b = a ? ra : 0;
    cc::node_at(c, n)->c = rb;
    if (!a)
        cc::node_at(c, n)->a =
            ra; /* GNU ?: evaluates the condition once, as the value */
    return n;
}

/* ---------------- expressions: members ---------------- */

CC_PRIVATE int member_find(cc::Context *c, uint32_t ti, uint32_t name,
                           uint32_t *path, int depth)
{
    const cc::Tag *r = &c->types.tags[ti];

    if (depth >= CC_MEMBER_FIND_DEPTH_MAX)
        return -1;
    for (uint32_t i = 0; i < r->nfield; i++) {
        const cc::Field *f = &r->f[i];

        if (f->name == name) {
            path[depth] = i;
            return depth + 1;
        }
        if (!f->name && !f->bitfield && cc::type_is_record(c, f->ty)) {
            int d = cc::member_find(c, cc::type_at(c, f->ty)->aux, name, path,
                                    depth + 1);

            if (d > 0) {
                path[depth] = i;
                return d;
            }
        }
    }
    return -1;
}

static VNOINLINE uint32_t member_build_slow(cc::Context *c, uint32_t base,
                                            uint32_t name, uint32_t loc)
{
    cc::AstQualifiedType bt = cc::node_at(c, base)->ty;
    std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;
    uint32_t ti = 0;
    int d = 0;

    if (!cc::type_is_record(c, bt)) {
        std::array<diag::Span, 2> r = {
            cc::node_range(c, base),
            {.b = loc, .e = pp::token_end_find(c->p, c->prevloc)}};

        cc::report(
            c, "error", loc, r.data(), 2, nullptr, 0,
            "member reference base type '%s' is not a structure or union",
            cc::tyname(c, bt));
        return cc::node_error_new(c, loc);
    }
    ti = cc::type_at(c, bt)->aux;
    if (!(c->types.tags[ti].flags & cc::AstRecordFlagComplete)) {
        if (cc::node_at(c, base)->op == cc::AstNodeVariable &&
            (c->syms[cc::node_at(c, base)->a].flags & cc::AstSymbolFlagInvalid))
            return cc::node_error_new(c, loc); /* (already reported) */
        {
            diag::Span r = cc::node_range(c, base);

            cc::report(c, "error", loc, &r, 1, nullptr, 0,
                       "incomplete definition of type '%s'", cc::tyname(c, bt));
        }
        cc::report_forward_note(c, bt);
        return cc::node_error_new(c, loc);
    }
    d = cc::member_find(c, ti, name, path.data(), 0);
    if (d < 0) {
        diag::Span r = cc::node_range(c, base);

        cc::report(c, "error", c->prevloc, &r, 1, nullptr, 0,
                   "no member named '%.*s' in '%s'",
                   cc::identifier_length(name), cc::identifier_string(name),
                   cc::tyname(c, bt));
        return cc::node_error_new(c, loc);
    }
    for (int i = 0; i < d; i++) {
        const cc::Field *f = &c->types.tags[ti].f[path[static_cast<size_t>(i)]];
        uint32_t m = cc::node_new(
            c, cc::AstNodeMember,
            cc::type_qualify(c, f->ty, cc::ast_type_qualifiers(bt)), loc);

        if (f->invalid) [[unlikely]]
            return cc::node_error_new(c, loc);

        cc::node_at(c, m)->a = base;
        cc::node_at(c, m)->b = ti;
        cc::node_at(c, m)->c = path[static_cast<size_t>(i)];
        cc::node_at(c, m)->flags = static_cast<uint8_t>(
            (cc::node_at(c, base)->flags & cc::AstNodeFlagLvalue) |
            (f->bitfield ? cc::AstNodeFlagBitfield : 0));
        base = m;
        bt = cc::node_at(c, m)->ty;
        if (f->depr && i == d - 1) [[unlikely]]
            cc::deprecated_use_report(c, c->prevloc, f->name, &c->attr[f->depr],
                                      f->loc);
        if (cc::type_is_record(c, bt))
            ti = cc::type_at(c, bt)->aux;
    }
    return base;
}

/* base.name: a direct member found before any anonymous one is the common case */
CC_PRIVATE uint32_t member(cc::Context *c, uint32_t base, uint32_t name,
                           uint32_t loc)
{
    cc::AstQualifiedType bt = cc::node_at(c, base)->ty;
    const cc::Ctype *t = cc::type_at(c, bt);

    if ((t->kind == cc::AstTypeStruct || t->kind == cc::AstTypeUnion) &&
        (c->types.tags[t->aux].flags & cc::AstRecordFlagComplete)) [[likely]] {
        const cc::Tag *r = &c->types.tags[t->aux];

        for (uint32_t i = 0; i < r->nfield; i++) {
            const cc::Field *f = &r->f[i];

            if (f->name == name) {
                uint32_t m = 0;

                if (f->invalid) [[unlikely]]
                    return cc::node_error_new(c, loc);
                if (f->depr) [[unlikely]]
                    cc::deprecated_use_report(c, c->prevloc, f->name,
                                              &c->attr[f->depr], f->loc);
                m = cc::node_new(
                    c, cc::AstNodeMember,
                    cc::type_qualify(c, f->ty, cc::ast_type_qualifiers(bt)),
                    loc);

                cc::node_at(c, m)->a = base;
                cc::node_at(c, m)->b = t->aux;
                cc::node_at(c, m)->c = i;
                cc::node_at(c, m)->flags = static_cast<uint8_t>(
                    (cc::node_at(c, base)->flags & cc::AstNodeFlagLvalue) |
                    (f->bitfield ? cc::AstNodeFlagBitfield : 0));
                return m;
            }
            if (!f->name && !f->bitfield && cc::type_is_record(c, f->ty))
                break; /* the name may be in an anonymous member: full search */
        }
    }
    return cc::member_build_slow(c, base, name, loc);
}

CC_PRIVATE uint32_t dereference_build(cc::Context *c, uint32_t p, uint32_t loc)
{
    uint32_t n = 0;
    cc::AstQualifiedType t = 0;

    p = cc::node_rvalue(c, p);
    if (!cc::type_is_pointer(c, cc::node_at(c, p)->ty)) {
        diag::Span r = cc::node_range(c, p);

        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "indirection requires pointer operand ('%s' invalid)",
                   cc::tyname(c, cc::node_at(c, p)->ty));
        return cc::node_error_new(c, loc);
    }
    t = cc::type_at(c, cc::node_at(c, p)->ty)->base;
    n = cc::node_new(c, cc::AstNodeDereference, t, loc);
    cc::node_at(c, n)->a = p;
    cc::node_at(c, n)->flags =
        cc::type_kind(c, t) == cc::AstTypeFunction ? 0 : cc::AstNodeFlagLvalue;
    return n;
}

static void symbol_mark_address_taken(cc::Context *c, uint32_t n)
{
    while (cc::node_at(c, n)->op == cc::AstNodeMember)
        n = cc::node_at(c, n)->a;
    if (cc::node_at(c, n)->op == cc::AstNodeVariable)
        c->syms[cc::node_at(c, n)->a].flags |= cc::AstSymbolFlagAddressTaken;
}

CC_PRIVATE uint32_t address_of_build(cc::Context *c, uint32_t n, uint32_t loc)
{
    uint32_t r = 0;
    cc::AstQualifiedType t = cc::node_at(c, n)->ty;

    if (cc::node_at(c, n)->op == cc::AstNodeIndex &&
        cc::node_at(c, n)->aux == 1)
        cc::report_error(c, loc, "address of vector element requested");
    if (cc::node_bitfield(c, n))
        cc::report_error(c, loc, "address of bit-field requested");
    if (cc::type_is_externref(c, t))
        cc::report_error(c, loc,
                         "cannot take address of WebAssembly reference");
    if (!(cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue) &&
        cc::type_kind(c, t) != cc::AstTypeFunction &&
        cc::node_at(c, n)->op != cc::AstNodeCompoundLiteral) {
        diag::Span sp = cc::node_range(c, n);

        cc::report(c, "error", loc, &sp, 1, nullptr, 0,
                   "cannot take the address of an rvalue of type '%s'",
                   cc::tyname(c, t));
    }
    {
        uint32_t b = n;

        while (cc::node_at(c, b)->op == cc::AstNodeMember)
            b = cc::node_at(c, b)->a;
        if (cc::node_at(c, b)->op == cc::AstNodeVariable &&
            c->syms[cc::node_at(c, b)->a].sc == cc::AstStorageRegister &&
            c->syms[cc::node_at(c, b)->a].kind == cc::AstSymbolVariable) {
            diag::Span sp = cc::node_range(c, n);

            cc::report(c, "error", loc, &sp, 1, nullptr, 0,
                       "address of register variable requested");
        }
    }
    cc::symbol_mark_address_taken(c, n);
    r = cc::node_new(c, cc::AstNodeAddress, cc::type_pointer(c, t), loc);
    cc::node_at(c, r)->a = n;
    return r;
}

/* ---------------- expressions: primary and postfix ---------------- */

/* a generic association that is only a builtin's name (_Generic(x, int: __builtin_bswap32, ...)(x)): clang
   accepts it when the selected one is called, the call being built then; consumed, nullptr when it is not one */
static const cc::Builtin *generic_builtin_name_take(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    const cc::Builtin *b = nullptr;

    if (t->kind != lex::LexTokenIdentifier || cc::symbol_lookup(c, t->id))
        return nullptr;
    int next = cc::token_peek(c, 1)->kind;
    if (next != lex::LexTokenComma && next != lex::LexTokenRightParen)
        return nullptr;
    b = cc::builtin_lookup(t->id);
    if (b && !cc::target_is_x86_64(c) &&
        !strncmp(b->name, "__builtin_ia32_", 15))
        b = nullptr;
    if (b && cc::target_is_x86_64(c) && !strncmp(b->name, "__builtin_arm_", 14))
        b = nullptr;
    if (b)
        cc::next(c);
    return b;
}

static uint32_t generic_selection_parse(cc::Context *c, uint32_t loc)
{
    uint32_t ctl = 0, chosen = 0, def = 0;
    const cc::Builtin *chosen_builtin = nullptr, *def_builtin = nullptr;
    cc::AstQualifiedType ct = 0;
    uint32_t open = cc::token_expect_left_paren(c);

    c->unevaluated++;
    ctl = cc::conversion_decay(c, cc::assignment_parse(c));
    c->unevaluated--;
    ct = cc::ast_type_unqualified(
        cc::node_at(c, ctl)
            ->ty); /* lvalue conversion: no qualifiers, no promotion */
    while (cc::token_accept(c, lex::LexTokenComma)) {
        uint32_t e = 0;

        if (cc::token_is_keyword(c, cc::KW_default)) {
            cc::next(c);
            cc::token_expect(c, lex::LexTokenColon, "':'");
            def_builtin = cc::generic_builtin_name_take(c);
            if (def_builtin) {
                e = cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt),
                                         loc);
            } else {
                e = cc::assignment_parse(c);
            }
            def = e;
        } else {
            cc::AstQualifiedType t = cc::type_name_parse(c);

            cc::token_expect(c, lex::LexTokenColon, "':'");
            const cc::Builtin *named = cc::generic_builtin_name_take(c);
            if (named) {
                e = cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt),
                                         loc);
            } else {
                e = cc::assignment_parse(c);
            }
            if (!chosen &&
                cc::type_is_compatible(c, cc::ast_type_unqualified(t), ct) &&
                cc::ast_type_qualifiers(t) == 0) {
                chosen = e;
                chosen_builtin = named;
            }
        }
    }
    cc::token_expect_match(c, lex::LexTokenRightParen, open);
    if (!chosen) {
        chosen = def;
        chosen_builtin = def_builtin;
    }
    if (chosen_builtin) {
        if (cc::token_is(c, lex::LexTokenLeftParen))
            return cc::builtin_call_build(c, chosen_builtin, loc);
        cc::report_error(c, loc, "builtin functions must be directly called");
        return cc::node_error_new(c, loc);
    }
    if (!chosen) {
        diag::Span r = cc::node_range(c, ctl);

        if (!cc::node_is_error(
                c,
                ctl)) /* (clang: nothing more for an invalid operand; the result is invalid) */
            cc::report(
                c, "error", cc::node_at(c, ctl)->loc, &r, 1, nullptr, 0,
                "controlling expression type '%s' not compatible with any "
                "generic association type",
                cc::tyname(c, ct));
        return cc::node_error_new(c, loc);
    }
    return chosen;
}

static uint32_t function_name_build(cc::Context *c, uint32_t loc)
{
    const cc::Sym *f = nullptr;
    if (c->fn) {
        f = &c->syms[c->fn];
    } else {
        f = nullptr;
    }
    int len = 0;
    const char *s = nullptr;
    if (f) {
        s = cc::identifier_name(f->name, &len);
    } else {
        s = "";
    }
    char *buf =
        static_cast<char *>(cc::heap_allocate(c, static_cast<size_t>(len) + 1));
    uint32_t si = c->nstr++, n = 0;

    memcpy(buf, s, static_cast<size_t>(len));
    buf[len] = 0;
    c->strs[si] =
        VCC_LITERAL(Cstr, buf, (uint32_t)len + 1, 1, lex::LexTokenString);
    n = cc::node_new(
        c, cc::AstNodeString,
        cc::type_array(
            c, cc::ast_qualified_type(cc::AstTypeChar, cc::AstQualifierConst),
            static_cast<uint64_t>(len) + 1, 0),
        loc);
    cc::node_at(c, n)->a = si;
    cc::node_at(c, n)->flags = cc::AstNodeFlagLvalue;
    return n;
}

static VNOINLINE VCOLD VNORETURN void primary_invalid_report(cc::Context *c,
                                                             const pp::Ptok *t)
{
    cc::report_fatal(c, t->loc, "expected expression");
}

/* a name bound to s (already consumed) */
static inline VALWAYS_INLINE uint32_t primary_symbol_build(cc::Context *c,
                                                           uint32_t s,
                                                           uint32_t id,
                                                           uint32_t loc)
{
    cc::Sym *y = &c->syms[s];

    if ((y->flags & cc::AstSymbolFlagDeprecated) &&
        !(y->flags & cc::AstSymbolFlagOverload))
        [[unlikely]] { /* an overload set: the member a call picks */
        cc::deprecated_use_report(c, loc, id, &c->attr[y->attrs], y->loc);
        y = &c->syms[s];
    }
    if (y->kind == cc::AstSymbolEnumerator) {
        uint32_t n = cc::node_integer_new(
            c, cc::constant_truncate(c, y->val, y->ty), y->ty, loc);

        if (cc::node_at(c, n)->op == cc::AstNodeNumber)
            cc::node_at(c, n)->aux |= cc::AstNumberEnumerator;
        return n;
    }
    if (y->kind == cc::AstSymbolBodyArgument) [[unlikely]] {
        /* a builtin body's parameter: a copy of the argument's node */
        uint32_t n = cc::node_new(c, cc::AstNodeNone, y->ty, loc);

        *cc::node_at(c, n) = *cc::node_at(c, y->body);
        return n;
    }
    if (y->kind == cc::AstSymbolTypedef) [[unlikely]]
        cc::report_fatal(c, loc,
                         "unexpected type name '%.*s': expected expression",
                         cc::identifier_length(id), cc::identifier_string(id));
    {
        uint32_t n = cc::node_new(c, cc::AstNodeVariable, y->ty, loc);

        cc::node_at(c, n)->a = s;
        cc::node_at(c, n)->flags =
            y->kind == cc::AstSymbolVariable ? cc::AstNodeFlagLvalue : 0;
        if (y->flags & cc::AstSymbolFlagInvalid) [[unlikely]]
            cc::node_at(c, n)->flags |= cc::AstNodeFlagError;
        /* (clang: a function's references from its own body do not use it) */
        if ((!c->unevaluated || c->bcp) &&
            !((y->flags & cc::AstSymbolFlagOverload) &&
              cc::token_is(c, lex::LexTokenLeftParen)) &&
            s != c->fn)
            y->flags |= cc::AstSymbolFlagUsed;
        if (y->flags & cc::AstSymbolFlagUninitializedPending) [[unlikely]] {
            if (cc::tok(c)->kind == lex::LexTokenPeriod)
                y->flags &= static_cast<uint32_t>(
                    ~cc::
                        AstSymbolFlagUninitializedPending); /* s.m: initializes it for the analysis */
            else if (cc::tok(c)->kind != lex::LexTokenEqual) {
                y->flags &= static_cast<uint32_t>(
                    ~cc::AstSymbolFlagUninitializedPending);
                c->uv_any |=
                    4; /* read (or &) before any assignment: run the analysis */
            } else if (!cc::uninitialized_is_assigned_deeper(c, s))
                c->uv_asg = s;
            /* cleared after the right side */ /* (an assignment in a nested branch keeps it: -Wsometimes-uninitialized) */
        }
        y->flags |= cc::AstSymbolFlagReferenced;
        y->nref += y->nref != 0xffff;
        if (y->next && y->depth) [[unlikely]]
            c->syms[y->next].flags |= cc::
                AstSymbolFlagReferenced; /* a block-scope extern: the global */
        return n;
    }
}

/* keywords that start a primary expression (the current token) */
static VNOINLINE uint32_t primary_keyword_parse(cc::Context *c, int kw,
                                                uint32_t loc)
{
    if (kw == cc::KW___builtin_bit_cast) {
        cc::next(c);
        return cc::bit_cast_build(c, loc);
    }
    if (kw == cc::KW__Generic) {
        cc::next(c);
        return cc::generic_selection_parse(c, loc);
    }
    if (kw == cc::KW___builtin_va_arg) {
        static const cc::Builtin va = {.name = "__builtin_va_arg",
                                       .id = cc::CcBuiltinVaArg,
                                       .flags = 0,
                                       .sig = "v"};

        cc::next(c);
        return cc::builtin_call_build(c, &va, loc);
    }
    if (kw == cc::KW___builtin_offsetof) {
        cc::next(c);
        return cc::builtin_offsetof_build(c, loc);
    }
    if (kw == cc::KW___builtin_types_compatible_p) {
        static const cc::Builtin tc = {.name = "",
                                       .id = cc::CcBuiltinTypesCompatible,
                                       .flags = 1,
                                       .sig = "i"};

        cc::next(c);
        return cc::builtin_call_build(c, &tc, loc);
    }
    if (kw == cc::KW_true ||
        kw == cc::KW_false) { /* C23: constants of type bool */
        cc::next(c);
        return cc::node_integer_new(c, kw == cc::KW_true,
                                    cc::type_basic(cc::AstTypeBool), loc);
    }
    if (kw ==
        cc::KW_nullptr) { /* C23: a null pointer constant (nullptr_t is void * here) */
        cc::next(c);
        return cc::cast_insert(
            c, cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc),
            cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid)),
            cc::AstCastNullPointer);
    }
    if (kw == cc::KW___builtin_shufflevector ||
        kw == cc::KW___builtin_convertvector) {
        cc::next(c);
        return cc::builtin_vector_build(c, kw == cc::KW___builtin_shufflevector,
                                        loc);
    }
    if (kw == cc::KW___builtin_choose_expr) {
        static const cc::Builtin ch = {
            .name = "", .id = cc::CcBuiltinChooseExpr, .flags = 1, .sig = "i"};

        cc::next(c);
        return cc::builtin_call_build(c, &ch, loc);
    }
    cc::primary_invalid_report(c, cc::tok(c));
}

/* C99: a call to an undeclared function; for one a standard header declares (POSIX's write,
   open, ...) vcc adds where it is, as help with the #include fix-it */
static VCOLD VNOINLINE void
primary_implicit_call_report(cc::Context *c, uint32_t id, uint32_t loc)
{
    const char *h = cc::library_header(c, id);
    diag::Record *d = nullptr;

    diag::report_site_pc = port::return_address();
    cc::report_error_limit(c), c->errors++, c->ndiag++;
    d = diag::record_begin(
        pp::diagnostics(c->p), diag::LevelError, loc,
        "call to undeclared function '%.*s'; ISO C99 and later do not support "
        "implicit function declarations",
        cc::identifier_length(id), cc::identifier_string(id));
    diag::record_flag_set(d, "implicit-function-declaration");
    cc::typo_c23_word_help(c, d, id);
    if (h) {
        diag::record_help_set(
            pp::diagnostics(c->p), d, "'%.*s' is declared in <%s>",
            cc::identifier_length(id), cc::identifier_string(id), h);
        cc::library_include_fixit(c, d, loc, h);
    }
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* WebAssembly's __float128 is a long double here: __builtin_NAMEf128 is
   __builtin_NAMEl */
static uint32_t float128_builtin_name(cc::Context *c, uint32_t id)
{
    constexpr std::string_view prefix = "__builtin_";
    constexpr std::string_view suffix = "f128";
    const std::string_view name(cc::identifier_string(id),
                                static_cast<size_t>(cc::identifier_length(id)));
    std::array<char, 64> renamed{};

    if (!cc::target_is_wasm(c) || !name.starts_with(prefix) ||
        !name.ends_with(suffix) || name.size() >= renamed.size())
        return id;
    const size_t stem = name.size() - suffix.size();
    memcpy(renamed.data(), name.data(), stem);
    renamed[stem] = 'l';
    return port::intern_cstr(renamed.data());
}

/* an identifier without a binding (already consumed): builtins, __func__, errors */
static VNOINLINE uint32_t primary_unbound_parse(cc::Context *c, uint32_t id,
                                                uint32_t loc)
{
    id = float128_builtin_name(c, id);
    {
        const cc::Builtin *b = cc::builtin_lookup(id);

        if (cc::is_microsoft_alloca(c, id))
            b = cc::builtin_lookup(port::intern_cstr("__builtin_alloca"));
        /* (an x86 builtin elsewhere: unknown, as clang) */
        if (b && !cc::target_is_x86_64(c) &&
            !strncmp(b->name, "__builtin_ia32_", 15))
            b = nullptr;
        /* (an arm builtin on x86-64 too) */
        if (b && cc::target_is_x86_64(c) &&
            !strncmp(b->name, "__builtin_arm_", 14))
            b = nullptr;
        if (b && cc::token_is(c, lex::LexTokenLeftParen))
            return cc::builtin_call_build(c, b, loc);
    }
    if (id == c->id_func || id == c->id_function || id == c->id_pretty)
        return cc::function_name_build(c, loc);
    {
        uint32_t s = 0;
        if (cc::token_is(c, lex::LexTokenLeftParen)) {
            s = cc::library_builtin_declare(c, id, loc);
        } else {
            s = 0;
        }

        if (s)
            return cc::primary_symbol_build(c, s, id, loc);
    }
    if (cc::token_is(c, lex::LexTokenLeftParen)) {
        uint32_t ls = cc::library_function_declare(c, id, loc);
        cc::AstQualifiedType lt = 0;

        if (ls) {
            uint32_t n =
                cc::node_new(c, cc::AstNodeVariable, c->syms[ls].ty, loc);

            cc::node_at(c, n)->a = ls;
            c->syms[ls].flags |= cc::AstSymbolFlagUsed;
            return n;
        }
        /* x86-64: clang declares __rdtsc itself, with no header */
        if (cc::target_is_x86_64(c) && cc::identifier_length(id) == 7 &&
            !memcmp(cc::identifier_string(id), "__rdtsc", 7)) {
            cc::DeclarationSpecifiers ds = {
                .ty = cc::builtin_signature_type(c, 'W'),
                .sc = cc::AstStorageExtern,
                .loc = loc};
            cc::Declarator d = {.name = id, .loc = loc};
            uint32_t fs = cc::declaration_bind(
                c, &ds, &d, cc::builtin_signature_function_type(c, "W"),
                c->depth == 0);
            uint32_t n =
                cc::node_new(c, cc::AstNodeVariable, c->syms[fs].ty, loc);

            cc::node_at(c, n)->a = fs;
            c->syms[fs].flags |= cc::AstSymbolFlagUsed;
            return n;
        }
        if (cc::builtin_stub_known(c, id)) {
            cc::IdList args;
            cc::report_error(c, loc, "builtin '%.*s' is not implemented",
                             cc::identifier_length(id),
                             cc::identifier_string(id));
            cc::builtin_arguments_parse(c, &args);
            return cc::node_error_new(c, loc);
        }
        lt = cc::library_implicit_type(c, id);
        if (!c->o->implicit_fn && lt)
            cc::report_error(
                c, loc,
                "call to undeclared library function '%.*s' with type '%s'; "
                "ISO C99 and later do not support implicit function "
                "declarations [-Wimplicit-function-declaration]",
                cc::identifier_length(id), cc::identifier_string(id),
                cc::tyname(c, lt));
        else if (!c->o->implicit_fn)
            cc::primary_implicit_call_report(c, id, loc);
        if (cc::identifier_length(id) == 6 &&
            !memcmp(cc::identifier_string(id), "alloca", 6) &&
            !c->o->strict_std && !c->o->no_builtin &&
            !cc::library_builtin_is_disabled(c->o, "alloca", 6)) {
            /* clang: an implicitly declared library builtin is the builtin */
            uint32_t bid =
                port::intern_find("__builtin_alloca", 16,
                                  port::intern_hash("__builtin_alloca", 16));
            const cc::Builtin *b = nullptr;
            if (bid) {
                b = cc::builtin_lookup(bid);
            } else {
                b = nullptr;
            }

            if (b)
                return cc::builtin_call_build(c, b, loc);
        }
        {
            /* clang: a library function gets its library type (asin(x) is a double) */
            uint32_t fs = 0;
            if (lt) {
                fs = cc::library_implicit_declare(c, id, loc, lt);
            } else {
                fs = cc::implicit_function_declare(c, id, loc);
            }
            uint32_t n =
                cc::node_new(c, cc::AstNodeVariable, c->syms[fs].ty, loc);

            cc::node_at(c, n)->a = fs;
            c->syms[fs].flags |= cc::AstSymbolFlagUsed;
            return n;
        }
    }
    {
        uint32_t s = cc::undeclared_report(c, "use of undeclared identifier",
                                           id, loc, false, 0, nullptr);

        if (s)
            return cc::primary_symbol_build(
                c, s, id, loc); /* clang recovers with the correction */
    }
    {
        uint32_t n =
            cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);

        cc::node_at(c, n)->flags |=
            cc::AstNodeFlagError | cc::AstNodeFlagLvalue;
        return n;
    }
}

static VNOINLINE uint32_t statement_expression_parse(cc::Context *c,
                                                     uint32_t loc)
{
    cc::AstQualifiedType last = cc::type_basic(cc::AstTypeVoid);
    uint32_t b = 0, n = 0;

    if (!c->fn)
        cc::report_error(c, loc,
                         "statement expression not allowed at file scope");
    c->in_stmtexpr++;
    bool fh = c->for_head;

    c->for_head = false;
    b = cc::compound_statement_parse(c, &last);
    c->for_head = fh;
    c->in_stmtexpr--;
    cc::token_expect_match(c, lex::LexTokenRightParen, loc);
    n = cc::node_new(c, cc::AstNodeStatementExpression, last, loc);
    cc::node_at(c, n)->a = b;
    if (!c->in_stmtexpr)
        cc::unused_result_check(c, n,
                                false); /* the statements before the value */
    return n;
}

/* ( expression ) or a GNU statement expression; '(' (at loc) is consumed */
CC_PRIVATE uint32_t parenthesized_parse(cc::Context *c, uint32_t loc)
{
    uint32_t n = 0;

    if (cc::token_is(c, lex::LexTokenLeftBrace)) {
        static constexpr const char *const g[] = {"gnu-statement-expression",
                                                  "gnu", "pedantic", nullptr};
        bool mac = cc::tok(c)->flags & pp::PpTokenFlagFromMacro;

        if (c->in_body) [[unlikely]] {
            /* (a builtin's body is vcc's own text: no extension to report) */
        } else if (!(c->prevflags & pp::PpTokenFlagFromMacro))
            cc::report_extension(c, "gnu-statement-expression",
                                 cc::warning_group_gnu, cc::tok(c)->loc,
                                 "use of GNU statement expression extension");
        else if (cc::extension_is_enabled(
                     c, "gnu-statement-expression-from-macro-expansion", g))
            [[unlikely]] {
            c->dms =
                "{"; /* (clang: the '(' from a macro; the caret at the invocation) */
            cc::report_extension(
                c, "gnu-statement-expression-from-macro-expansion", g,
                cc::tok(c)->loc,
                "use of GNU statement expression extension "
                "from macro expansion");
        }
        n = cc::statement_expression_parse(c, loc);
        if (mac)
            cc::node_at(c, n)->flags |=
                cc::AstNodeFlagFromMacro; /* (no -Wunused-value) */
        return n;
    }
    n = cc::expr(c);
    if (cc::token_is(c, lex::LexTokenRightParen) && !cc::node_is_error(c, n))
        [[likely]] {
        /* the parentheses around it, as distances (no location fix-up in the caches) */
        uint32_t b = c->span[n].e ? c->span[n].b : cc::node_at(c, n)->loc,
                 e = c->span[n].e ? c->span[n].e : cc::node_at(c, n)->loc,
                 rp = cc::tok(c)->loc;

        if (b >= loc && b - loc < 65536 && rp >= e && rp - e < 65536)
            c->paren[n] = VCC_LITERAL(struct cc::NodeParentheses,
                                      (uint16_t)(b - loc), (uint16_t)(rp - e));
    }
    cc::token_expect_close(c, lex::LexTokenRightParen, loc, n);
    cc::node_at(c, n)->flags |= cc::AstNodeFlagParenthesized;
    return n;
}
static uint32_t primary_parse(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    uint32_t loc = t->loc;

    switch (t->kind) {
    case lex::LexTokenNumber: {
        uint32_t n = cc::literal_number_parse(c, t);

        cc::next(c);
        return n;
    }
    case lex::LexTokenCharacter:
    case lex::LexTokenWideCharacter:
    case lex::LexTokenUtf8Character:
    case lex::LexTokenUtf16Character:
    case lex::LexTokenUtf32Character:
        return cc::literal_character_build(c);
    case lex::LexTokenString:
    case lex::LexTokenWideString:
    case lex::LexTokenUtf8String:
    case lex::LexTokenUtf16String:
    case lex::LexTokenUtf32String:
        return cc::literal_string_parse(c);
    case lex::LexTokenLeftParen:
        cc::next(c);
        return cc::parenthesized_parse(c, loc);
    case lex::LexTokenIdentifier: {
        uint32_t id = t->id, s = 0;
        int kw = cc::token_keyword(t);

        if (kw) [[unlikely]]
            return cc::primary_keyword_parse(c, kw, loc);
        if (c->o->std == 23 && cc::identifier_length(id) == 2 &&
            !memcmp(cc::identifier_string(id), "u8", 2)) [[unlikely]] {
            /* C23 u8'a': the lexer gives u8 and 'a' (C17 tokens) */
            pp::Ptok *q = cc::token_peek(c, 1);

            if (q->kind == lex::LexTokenCharacter && q->loc == loc + 2) {
                cc::next(c);
                cc::tok(c)->kind = lex::LexTokenUtf8Character,
                cc::tok(c)->loc = loc;
                return cc::literal_character_build(c);
            }
        }
        s = cc::symbol_lookup(c, id);
        cc::next(c);
        /* MSVC's __va_start(&ap, last): the builtin, though vadefs.h declares a function of that name */
        if (s && id == c->id_ms_va_start && c->o->microsoft_abi &&
            cc::token_is(c, lex::LexTokenLeftParen)) [[unlikely]]
            s = 0;
        if (s) [[likely]]
            return cc::primary_symbol_build(c, s, id, loc);
        return cc::primary_unbound_parse(c, id, loc);
    }
    default:
        cc::primary_invalid_report(c, t);
    }
}

CC_PRIVATE uint32_t primary_postfix_parse(cc::Context *c, uint32_t begin)
{
    uint32_t n = cc::primary_parse(c);

    cc::node_span_set(c, n, begin);
    if (cc::token_starts_postfix(cc::tok(c)->kind)) {
        n = cc::postfix_operators_parse(c, n);
        cc::node_span_set(c, n, begin);
    }
    return n;
}

/* overloadable: how well argument n converts to parameter type p (clang's C ranks:
   0 exact, 1 qualification, 2 promotion, 3 conversion, 4 incompatible pointer, 5 ellipsis;
   -1 not viable) */
static int overload_rank(cc::Context *c, uint32_t n, cc::AstQualifiedType p)
{
    cc::AstQualifiedType a =
        cc::ast_type_unqualified(cc::canon(c, cc::node_at(c, n)->ty));
    int ak = 0, pk = 0;

    p = cc::ast_type_unqualified(cc::canon(c, p));
    if (cc::type_is_array(c, a))
        a = cc::type_pointer(c, cc::type_at(c, a)->base);
    else if (cc::type_is_function(c, a))
        a = cc::type_pointer(c, a);
    if (cc::type_is_compatible(c, a, p))
        return 0;
    ak = cc::type_kind(c, a), pk = cc::type_kind(c, p);
    if (ak == cc::AstTypePointer && pk == cc::AstTypePointer) {
        cc::AstQualifiedType ea = cc::type_at(c, a)->base,
                             ep = cc::type_at(c, p)->base;

        if (cc::type_is_compatible(c, cc::ast_type_unqualified(ea),
                                   cc::ast_type_unqualified(ep))) {
            if ((cc::ast_type_qualifiers(ep) & cc::ast_type_qualifiers(ea)) ==
                cc::ast_type_qualifiers(ea)) {
                return 1;
            }
            return 4;
        }
        if ((cc::type_is_void(c, ea) || cc::type_is_void(c, ep)) &&
            (cc::ast_type_qualifiers(ep) & cc::ast_type_qualifiers(ea)) ==
                cc::ast_type_qualifiers(ea))
            return 3;
        return 4;
    }
    if (cc::type_is_arithmetic(c, a) && cc::type_is_arithmetic(c, p)) {
        if (cc::ast_type_unqualified(cc::type_promote(c, a)) == p ||
            (ak == cc::AstTypeFloat && pk == cc::AstTypeDouble))
            return 2;
        return 3;
    }
    if (pk == cc::AstTypePointer &&
        cc::expression_is_null_pointer_constant(c, n))
        return 3;
    if (pk == cc::AstTypeBool && ak == cc::AstTypePointer)
        return 3;
    return -1;
}

/* the member of fn's overload set that a call with args selects */
CC_PRIVATE VNOINLINE uint32_t overload_pick(cc::Context *c, uint32_t head,
                                            const cc::IdList *args,
                                            uint32_t loc)
{
    uint32_t best = 0, nbest = 0;
    std::array<int, 64> br;

    for (uint32_t s = head; s; s = c->syms[s].ovl) {
        const cc::Ctype *f = cc::type_at(c, c->syms[s].ty);
        std::array<int, 64> r;
        bool ok =
            args->size() <= 64 &&
            (args->size() == f->n ||
             (args->size() > f->n && (f->flags & cc::AstTypeFlagVariadic)));
        bool better = false, worse = false;

        for (uint32_t i = 0; ok && i < args->size(); i++) {
            if (i < f->n) {
                r[i] = cc::overload_rank(c, (*args)[i],
                                         c->types.params[f->aux + i]);
            } else {
                r[i] = 5;
            }
            ok = r[i] >= 0;
        }
        if (!ok)
            continue;
        if (!best) {
            best = s, nbest = 1;
            memcpy(br.data(), r.data(), args->size() * sizeof(int));
            continue;
        }
        for (uint32_t i = 0; i < args->size(); i++)
            better |= r[i]<br[i], worse |= r[i]> br[i];
        if (better && !worse) {
            best = s, nbest = 1;
            memcpy(br.data(), r.data(), args->size() * sizeof(int));
        } else if (better == worse) {
            /* clang: equal conversions, the one with more enable_if attributes wins (glibc's "prefer this overload") */
            int have = c->attr[c->syms[s].attrs].enable_if,
                held = c->attr[c->syms[best].attrs].enable_if;

            if (!better && have > held) {
                best = s, nbest = 1;
                memcpy(br.data(), r.data(), args->size() * sizeof(int));
            } else if (have == held) {
                nbest++;
            }
        }
    }
    if (!best) {
        cc::report_error(c, loc, "no matching function for call to '%.*s'",
                         cc::identifier_length(c->syms[head].name),
                         cc::identifier_string(c->syms[head].name));
        return head;
    }
    if (nbest > 1)
        cc::report_error(c, loc, "call to '%.*s' is ambiguous",
                         cc::identifier_length(c->syms[head].name),
                         cc::identifier_string(c->syms[head].name));
    return best;
}

/* the postfix operators after an error node: parsed, nothing more said */
static VNOINLINE VCOLD uint32_t postfix_error_parse(cc::Context *c, uint32_t n)
{
    for (;;) {
        switch (cc::tok(c)->kind) {
        case lex::LexTokenLeftSquare:
            cc::next(c);
            cc::expr(c);
            cc::token_expect(c, lex::LexTokenRightSquare, "']'");
            break;
        case lex::LexTokenLeftParen: {
            cc::IdList args;

            cc::builtin_arguments_parse(c, &args);
            break;
        }
        case lex::LexTokenPeriod:
        case lex::LexTokenArrow:
            cc::next(c);
            if (!cc::token_is(c, lex::LexTokenIdentifier))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            cc::next(c);
            break;
        case lex::LexTokenPlusPlus:
        case lex::LexTokenMinusMinus:
            cc::next(c);
            break;
        default: /* an error node of no type a conversion would look at (decay drops the flag) */
            return cc::node_error_new(c, cc::node_at(c, n)->loc);
        }
    }
}

CC_PRIVATE VNOINLINE uint32_t postfix_operators_parse(cc::Context *c,
                                                      uint32_t n)
{
    uint32_t b0 = 0;
    if (c->span[n].e) {
        b0 = c->span[n].b;
    } else {
        b0 = cc::node_at(c, n)->loc;
    }

    for (;; cc::node_span_set(c, n, b0)) {
        uint32_t loc = cc::tok(c)->loc;

        if (cc::node_is_error(c, n)) [[unlikely]]
            return cc::postfix_error_parse(c, n);
        switch (cc::tok(c)->kind) {
        case lex::LexTokenLeftSquare: {
            uint32_t ix = 0, r = 0;
            cc::AstQualifiedType at = 0, it = 0;
            cc::AstQualifiedType vector_type = 0;
            if (cc::type_is_vector(c, cc::node_at(c, n)->ty)) {
                vector_type = cc::node_at(c, n)->ty;
            } else {
                vector_type = 0;
            }

            cc::next(c);
            ix = cc::expr(c);
            cc::token_expect(c, lex::LexTokenRightSquare, "']'");
            if (cc::node_is_error(c, ix)) [[unlikely]] {
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (cc::type_is_vector(c, cc::node_at(c, n)->ty) &&
                (cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue)) {
                /* v[i]: lane i of the vector object */
                cc::AstQualifiedType et = cc::ast_qualified_type(
                    cc::ast_type_index(
                        cc::type_at(c, cc::node_at(c, n)->ty)->base),
                    cc::ast_type_qualifiers(cc::node_at(c, n)->ty));

                n = cc::cast_insert(c, cc::address_of_build(c, n, loc),
                                    cc::type_pointer(c, et),
                                    cc::AstCastPointerToPointer);
            } else if (cc::type_is_vector(c, cc::node_at(c, n)->ty)) {
                n = cc::cast_insert(
                    c, cc::node_rvalue(c, n),
                    cc::type_pointer(
                        c, cc::type_at(c, cc::node_at(c, n)->ty)->base),
                    cc::AstCastVectorAddress);
            }
            n = cc::node_rvalue(c, n), ix = cc::node_rvalue(c, ix);
            at = cc::node_at(c, n)->ty, it = cc::node_at(c, ix)->ty;
            if (!cc::type_is_pointer(c, at) && cc::type_is_pointer(c, it)) {
                uint32_t t = n;

                n = ix, ix = t;
                at = cc::node_at(c, n)->ty, it = cc::node_at(c, ix)->ty;
            }
            if (!cc::type_is_pointer(c, at) || !cc::type_is_integer(c, it)) {
                std::array<diag::Span, 2> r4 = {cc::node_range(c, n),
                                                cc::node_range(c, ix)};

                if (!cc::type_is_pointer(c, at))
                    cc::report(c, "error", loc, r4.data(), 2, nullptr, 0,
                               "subscripted value is not an array, pointer, or "
                               "vector");
                else
                    cc::report(c, "error", loc, r4.data(), 2, nullptr, 0,
                               "array subscript is not an integer");
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (cc::type_is_function(c, cc::type_at(c, at)->base)) {
                diag::Span r3 = cc::node_range(c, n);

                cc::report(c, "error", r3.b, &r3, 1, nullptr, 0,
                           "subscript of pointer to function type '%s'",
                           cc::tyname(c, cc::type_at(c, at)->base));
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (!cc::type_is_void(c, cc::type_at(c, at)->base) &&
                !cc::type_complete(c, cc::type_at(c, at)->base)) {
                diag::Span r2 = cc::node_range(c, n);

                cc::report(c, "error", loc, &r2, 1, nullptr, 0,
                           "subscript of pointer to incomplete type '%s'",
                           cc::tyname(c, cc::type_at(c, at)->base));
                cc::report_forward_note(c, cc::type_at(c, at)->base);
                n = cc::node_error_new(c, loc);
                continue;
            }
            if (cc::type_kind(c, cc::type_at(c, at)->base) ==
                cc::AstTypeSveBuiltin)
                cc::pointer_void_arithmetic_check(c, at, loc, false);
            r = cc::node_new_operands(
                c, cc::AstNodeIndex, cc::type_at(c, at)->base, loc, n,
                cc::conversion_apply(c, ix, c->t_ptrdiff));
            cc::node_at(c, r)->flags = cc::AstNodeFlagLvalue;
            cc::node_at(c, r)->c = vector_type;
            if (vector_type && cc::type_is_bool_vector(c, vector_type))
                cc::node_at(c, r)->aux = 1;
            n = r;
            continue;
        }
        case lex::LexTokenLeftParen:
            n = cc::call(c, n, loc);
            continue;
        case lex::LexTokenPeriod:
            cc::next(c);
            if (!cc::token_is(c, lex::LexTokenIdentifier))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            {
                uint32_t id = cc::tok(c)->id, nloc = cc::tok(c)->loc;

                cc::next(c);
                if (cc::type_is_vector(c, cc::node_at(c, n)->ty) &&
                    cc::type_at(c, cc::node_at(c, n)->ty)->ext) {
                    uint32_t b = 0;
                    if (c->span[n].e) {
                        b = c->span[n].b;
                    } else {
                        b = cc::node_at(c, n)->loc;
                    }

                    n = cc::vector_swizzle_build(c, n, id, loc);
                    (void)nloc;
                    cc::node_span_set(c, n, b);
                    continue;
                }
                if (cc::type_is_pointer(c, cc::node_at(c, n)->ty) &&
                    cc::type_is_record(
                        c, cc::type_at(c, cc::node_at(c, n)->ty)->base)) {
                    /* clang: fix-it '->', then go on as if it were there */
                    diag::Span r = cc::node_range(c, n);
                    diag::Fixit fx = {.b = loc,
                                      .e = loc + 1,
                                      .s = "->",
                                      .app = diag::ApplicabilityMachine};
                    diag::Span b = c->span[n];

                    c->dms = ".";
                    cc::report(
                        c, "error", loc, &r, 1, &fx, 1,
                        "member reference type '%s' is a pointer; did you "
                        "mean to use '->'?",
                        cc::tyname(c, cc::node_at(c, n)->ty));
                    n = cc::dereference_build(c, n, loc);
                    if (b.e && !c->span[n].e)
                        c->span[n] = b;
                }
                n = cc::member(c, n, id, loc);
            }
            continue;
        case lex::LexTokenArrow:
            cc::next(c);
            if (!cc::token_is(c, lex::LexTokenIdentifier))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            {
                uint32_t id = cc::tok(c)->id;

                cc::next(c);
                if (cc::type_is_record(c, cc::node_at(c, n)->ty)) {
                    /* clang: fix-it '.', then go on as if it were there */
                    std::array<diag::Span, 2> r = {cc::node_range(c, n),
                                                   {.b = loc, .e = loc + 2}};
                    diag::Fixit fx = {.b = loc,
                                      .e = loc + 2,
                                      .s = ".",
                                      .app = diag::ApplicabilityMachine};

                    c->dms = "->";
                    cc::report(
                        c, "error", loc, r.data(), 2, &fx, 1,
                        "member reference type '%s' is not a pointer; did "
                        "you mean to use '.'?",
                        cc::tyname(c, cc::node_at(c, n)->ty));
                    n = cc::member(c, n, id, loc);
                } else {
                    diag::Span b = c->span[n];

                    n = cc::dereference_build(c, n, loc);
                    if (b.e && !c->span[n].e)
                        c->span[n] = b;
                    n = cc::member(c, n, id, loc);
                }
            }
            continue;
        case lex::LexTokenPlusPlus:
        case lex::LexTokenMinusMinus: {
            int op = 0;
            if (cc::tok(c)->kind == lex::LexTokenPlusPlus) {
                op = cc::AstNodePostIncrement;
            } else {
                op = cc::AstNodePostDecrement;
            }
            uint32_t r = 0;

            cc::next(c);
            cc::node_require_lvalue(c, n, loc);
            if (cc::type_is_complex(c, cc::node_at(c, n)->ty)) {
                n = cc::complex_increment(c, n, op, loc);
                continue;
            }
            if ((cc::type_at(c, cc::node_at(c, n)->ty)->flags &
                 cc::AstTypeFlagAtomic) &&
                cc::atomic_wide_type_is_wide(c, cc::node_at(c, n)->ty)) {
                int selected = 0;
                if (op == cc::AstNodePostIncrement) {
                    selected = lex::LexTokenPlus;
                } else {
                    selected = lex::LexTokenMinus;
                }
                n = cc::atomic_wide_assignment_build(c, n, 0, selected, true,
                                                     loc);
                continue;
            }
            cc::node_require_scalar(c, n, "increment");
            if (cc::type_is_pointer(c, cc::node_at(c, n)->ty) &&
                cc::type_kind(c, cc::type_at(c, cc::node_at(c, n)->ty)->base) ==
                    cc::AstTypeSveBuiltin)
                cc::pointer_void_arithmetic_check(c, cc::node_at(c, n)->ty, loc,
                                                  false);
            r = cc::node_new(c, op,
                             cc::ast_type_unqualified(
                                 cc::type_unatomic(c, cc::node_at(c, n)->ty)),
                             loc);
            cc::node_at(c, r)->a = n;
            n = r;
            continue;
        }
        default:
            return n;
        }
    }
}

} // namespace cc
