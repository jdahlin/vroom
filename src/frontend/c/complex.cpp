/* vcc front end: _Complex arithmetic */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/complex-arithmetic.h"
#include "common/softfloat.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

cc::AstQualifiedType complex_element_type(cc::Context *c,
                                          cc::AstQualifiedType t)
{
    return c->types.tags[cc::type_at(c, t)->aux].f[0].ty;
}

cc::AstQualifiedType type_complex(cc::Context *c, cc::AstQualifiedType et)
{
    int k = 0;

    et = cc::ast_type_unqualified(cc::canon(c, et));
    if (cc::type_kind(c, et) == cc::AstTypeEnum)
        et = cc::ast_type_unqualified(cc::type_at(c, et)->base);
    k = cc::type_kind(c, et);
    if (!c->cplx[k]) {
        uint32_t ti = cc::tag_new(c, cc::AstTypeStruct, 0, 0);
        cc::Tag *r = &c->types.tags[ti];

        r->nfield = 2;
        r->f = static_cast<cc::Field *>(
            cc::heap_allocate(c, 2 * sizeof(cc::Field)));
        memset(r->f, 0, 2 * sizeof(cc::Field));
        r->f[0].ty = r->f[1].ty = cc::type_basic(k);
        r->f[1].off = 8 * cc::type_size(c, cc::type_basic(k));
        r->flags |= cc::AstRecordFlagComplete | cc::AstRecordFlagComplex;
        cc::layout_record(c, r, nullptr, nullptr);
        c->cplx[k] = r->ty;
    }
    return cc::ast_qualified_type(c->cplx[k], 0);
}

uint32_t complex_node_new(cc::Context *c, cc::AstQualifiedType t, uint32_t re,
                          uint32_t im, uint32_t loc)
{
    return cc::node_new_operands(c, cc::AstNodeComplex,
                                 cc::ast_type_unqualified(t), loc, re, im);
}

/* part k (0 real, 1 imaginary) of complex n */
uint32_t complex_part(cc::Context *c, uint32_t n, int k)
{
    cc::AstQualifiedType t = cc::node_at(c, n)->ty;
    uint32_t m = 0;

    if (cc::node_at(c, n)->op == cc::AstNodeComplex) {
        if (k) {
            return cc::node_at(c, n)->b;
        }
        return cc::node_at(c, n)->a;
    }
    m = cc::node_new(c, cc::AstNodeMember,
                     cc::type_qualify(c, cc::complex_element_type(c, t),
                                      cc::ast_type_qualifiers(t)),
                     cc::node_at(c, n)->loc);
    cc::node_at(c, m)->a = n;
    cc::node_at(c, m)->b = cc::type_at(c, t)->aux;
    cc::node_at(c, m)->c = static_cast<uint32_t>(k);
    cc::node_at(c, m)->flags = cc::node_at(c, n)->flags & cc::AstNodeFlagLvalue;
    return m;
}

/* both parts of complex n, each usable more than once */
static void complex_parts(cc::Context *c, uint32_t n, uint32_t *re,
                          uint32_t *im, uint32_t *pre)
{
    /* (e, f): e first, then f's parts (a product's NaN recovery ends in the complex of two
       scalars), not the pair stored to a temporary and read back */
    if (cc::node_at(c, n)->op == cc::AstNodeComma) {
        uint32_t first = cc::node_at(c, n)->a, rest = 0;

        complex_parts(c, cc::node_at(c, n)->b, re, im, &rest);
        if (rest)
            first = cc::node_new_operands(c, cc::AstNodeComma,
                                          cc::node_at(c, rest)->ty,
                                          cc::node_at(c, n)->loc, first, rest);
        *pre = first;
        return;
    }
    if (cc::node_at(c, n)->op == cc::AstNodeComplex &&
        !cc::lowering_is_pure(c, n, 0)) {
        uint32_t p1 = 0, p2 = 0;

        *re = cc::lowering_once(c, cc::node_at(c, n)->a, &p1);
        *im = cc::lowering_once(c, cc::node_at(c, n)->b, &p2);
        if (p1 && p2) {
            *pre = cc::node_new_operands(c, cc::AstNodeComma,
                                         cc::node_at(c, *im)->ty,
                                         cc::node_at(c, n)->loc, p1, p2);
        } else if (p1) {
            *pre = p1;
        } else {
            *pre = p2;
        }
        return;
    }
    n = cc::lowering_once(c, n, pre);
    *re = cc::complex_part(c, n, 0);
    *im = cc::complex_part(c, n, 1);
}

/* complex_parts, or when once (each part read a single time) and n is a variable, its parts
   read from it directly; a volatile one only in place (l op= r, both parts used): elsewhere a
   consumer may take one part (__real__ (v + w)), and clang still reads both */
static void complex_parts_for(cc::Context *c, uint32_t n, uint32_t *re,
                              uint32_t *im, uint32_t *pre, bool once,
                              bool in_place)
{
    if (once && cc::node_at(c, n)->op == cc::AstNodeVariable &&
        (in_place || !(cc::ast_type_qualifiers(cc::node_at(c, n)->ty) &
                       cc::AstQualifierVolatile))) {
        *pre = 0;
        *re = cc::complex_part(c, n, 0);
        *im = cc::complex_part(c, n, 1);
        return;
    }
    cc::complex_parts(c, n, re, im, pre);
}

/* an arithmetic or complex rvalue as complex type t */
uint32_t complex_convert(cc::Context *c, uint32_t n, cc::AstQualifiedType t)
{
    cc::AstQualifiedType et = cc::complex_element_type(c, t);
    uint32_t loc = cc::node_at(c, n)->loc;

    if (cc::type_is_complex(c, cc::node_at(c, n)->ty)) {
        uint32_t re = 0, im = 0, pre = 0;

        if (cc::ast_type_index(cc::canon(c, cc::node_at(c, n)->ty)) ==
            cc::ast_type_index(cc::canon(c, t)))
            return n;
        if (cc::node_at(c, n)->op == cc::AstNodeComplex) {
            re = cc::node_at(c, n)->a, im = cc::node_at(c, n)->b;
        } else {
            n = cc::lowering_once(c, n, &pre);
            re = cc::complex_part(c, n, 0), im = cc::complex_part(c, n, 1);
        }
        return cc::lowering_sequence(
            c, pre,
            cc::complex_node_new(
                c, t, cc::conversion_apply(c, cc::node_rvalue(c, re), et),
                cc::conversion_apply(c, cc::node_rvalue(c, im), et), loc));
    }
    return cc::complex_node_new(c, t, cc::conversion_apply(c, n, et),
                                cc::lowering_zero(c, et, loc), loc);
}

/* complex n != 0 */
uint32_t complex_to_bool(cc::Context *c, uint32_t n)
{
    uint32_t re = 0, im = 0, pre = 0, loc = cc::node_at(c, n)->loc;
    cc::AstQualifiedType et =
        cc::complex_element_type(c, cc::node_at(c, n)->ty);

    cc::complex_parts(c, n, &re, &im, &pre);
    re = cc::node_binary_new(c, lex::LexTokenExclamationEqual,
                             cc::type_basic(cc::AstTypeInt), re,
                             cc::lowering_zero(c, et, loc), loc);
    im = cc::node_binary_new(c, lex::LexTokenExclamationEqual,
                             cc::type_basic(cc::AstTypeInt), im,
                             cc::lowering_zero(c, et, loc), loc);
    return cc::lowering_sequence(
        c, pre,
        cc::node_new_operands(c, cc::AstNodeLogicalOr,
                              cc::type_basic(cc::AstTypeInt), loc, re, im));
}

/* a * b or a / b (op) of the constant parts args: a's real and imaginary one,
   then b's, all of type et; 0 when one is not constant */
static uint32_t complex_constant(cc::Context *c, int op,
                                 cc::AstQualifiedType ct,
                                 cc::AstQualifiedType et, const uint32_t *args,
                                 uint32_t loc)
{
    std::array<U128, 4> q;
    for (size_t i = 0; i < q.size(); i++) {
        cc::Value v{};
        if (!cc::eval(c, args[i], &v) || v.kind != cc::CcValueFloat)
            return 0;
        if (v.ld)
            q[i] = v.q;
        else
            q[i] = common::softfloat_of_double(v.f);
    }
    common::ComplexArithmetic in_format(cc::constant_float_format(c, et));
    const common::ComplexArithmetic::Value a{.real = q[0], .imag = q[1]};
    const common::ComplexArithmetic::Value b{.real = q[2], .imag = q[3]};
    common::ComplexArithmetic::Value made{};
    if (op == lex::LexTokenSlash)
        made = in_format.quotient(a, b);
    else
        made = in_format.product(a, b);
    if (cc::type_is_float128(c, et))
        return cc::complex_node_new(
            c, ct, cc::node_float128_new(c, made.real, et, loc),
            cc::node_float128_new(c, made.imag, et, loc), loc);
    return cc::complex_node_new(
        c, ct,
        cc::node_float_new(c, common::softfloat_to_double(made.real), et, loc),
        cc::node_float_new(c, common::softfloat_to_double(made.imag), et, loc),
        loc);
}

/* The runtime helper owns overflow/underflow scaling and IEEE special cases.
 * It returns the real complex ABI type, rather than an ordinary two-field struct. */
static uint32_t complex_helper_call(cc::Context *c, int op,
                                    cc::AstQualifiedType ct,
                                    cc::AstQualifiedType et, uint32_t *a,
                                    uint32_t loc)
{
    cc::AstQualifiedType result_ty = ct;
    if (cc::type_kind(c, et) == cc::AstTypeFloat16) {
        et = cc::type_basic(cc::AstTypeFloat);
        ct = cc::type_complex(c, et);
    }
    /* by operation, then float, double, x87 long double, binary128 */
    static constexpr const char *const names[2][4] = {
        {"__mulsc3", "__muldc3", "__mulxc3", "__multc3"},
        {"__divsc3", "__divdc3", "__divxc3", "__divtc3"}};
    int format = 3;
    if (cc::type_kind(c, et) == cc::AstTypeFloat)
        format = 0;
    else if (!cc::type_is_float128(c, et))
        format = 1;
    else if (cc::float_precision_bits(c, et) == VSOFTFLOAT_X87_80)
        format = 2;
    const char *name = names[op == lex::LexTokenSlash][format];
    uint32_t id = port::intern_cstr(name), s = 0, fn = 0, n = 0;
    std::array<cc::AstQualifiedType, 4> params = {et, et, et, et};
    cc::AstQualifiedType ft = cc::type_function(c, ct, params.data(), 4, 0);
    cc::IdList args;

    s = cc::symbol_new(c, cc::AstSymbolFunction, id, ft, loc);
    c->syms[s].sc = cc::AstStorageExtern;
    c->syms[s].flags |= cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed;
    fn = cc::node_new(c, cc::AstNodeVariable, ft, loc);
    cc::node_at(c, fn)->a = s;
    cc::id_list_init(c, &args);
    for (auto entry : common::vspan(a, 4))
        cc::id_list_append(
            &args, cc::conversion_apply(c, cc::node_rvalue(c, entry), et));
    n = cc::node_new(c, cc::AstNodeCall, ct, loc);
    cc::node_at(c, n)->a = cc::conversion_decay(c, fn);
    cc::node_at(c, n)->b = cc::id_list_freeze(c, &args);
    cc::node_at(c, n)->c = 4;
    return cc::complex_convert(c, n, result_ty);
}

/* (a + b*i) * (cr + d*i) in a floating type: the plain formula inline, and
 * the runtime helper when both parts come out NaN (Annex G: an infinite
 * operand gives an infinite product), as clang does.  The four products are
 * values of their own: clang fuses none of them with the sum behind it, so
 * that z * z and |z| share their squares. */
static uint32_t complex_multiply(cc::Context *c, cc::AstQualifiedType ct,
                                 cc::AstQualifiedType et, uint32_t *args,
                                 uint32_t loc)
{
    if (uint32_t constant =
            cc::complex_constant(c, lex::LexTokenStar, ct, et, args, loc))
        return constant;

    static constexpr std::array<uint8_t, 8> factors = {0, 2, 1, 3, 0, 3, 1, 2};
    std::array<uint32_t, 4> products = {}, saves = {};
    for (size_t i = 0; i < 4; i++)
        products[i] = cc::lowering_save(
            c,
            cc::node_binary_new(c, lex::LexTokenStar, et, args[factors[2 * i]],
                                args[factors[2 * i + 1]], loc),
            &saves[i]);
    uint32_t save_x = 0, save_y = 0;
    const uint32_t x = cc::lowering_save(
        c,
        cc::node_binary_new(c, lex::LexTokenMinus, et,
                            cc::node_rvalue(c, products[0]),
                            cc::node_rvalue(c, products[1]), loc),
        &save_x);
    const uint32_t y = cc::lowering_save(
        c,
        cc::node_binary_new(c, lex::LexTokenPlus, et,
                            cc::node_rvalue(c, products[2]),
                            cc::node_rvalue(c, products[3]), loc),
        &save_y);
    uint32_t x_nan =
        cc::node_binary_new(c, lex::LexTokenExclamationEqual,
                            cc::type_basic(cc::AstTypeInt), x, x, loc);
    uint32_t y_nan =
        cc::node_binary_new(c, lex::LexTokenExclamationEqual,
                            cc::type_basic(cc::AstTypeInt), y, y, loc);
    /* (x_nan && y_nan ? (t = helper, x = real t, y = imag t) : 0), then the complex of x
       and y: the parts stay scalars, as clang's, where a conditional of the complex type
       picked one of two temporaries by address and copied it */
    uint32_t save_t = 0;
    uint32_t t = cc::lowering_save(
        c, cc::complex_helper_call(c, lex::LexTokenStar, ct, et, args, loc),
        &save_t);
    uint32_t real =
        cc::node_new_operands(c, cc::AstNodeAssign, cc::node_at(c, x)->ty, loc,
                              x, cc::node_rvalue(c, cc::complex_part(c, t, 0)));
    uint32_t imaginary =
        cc::node_new_operands(c, cc::AstNodeAssign, cc::node_at(c, y)->ty, loc,
                              y, cc::node_rvalue(c, cc::complex_part(c, t, 1)));
    cc::AstQualifiedType void_type = cc::type_basic(cc::AstTypeVoid);
    uint32_t n = cc::node_new(c, cc::AstNodeConditional, void_type, loc);
    cc::node_at(c, n)->a = cc::node_new_operands(c, cc::AstNodeLogicalAnd,
                                                 cc::type_basic(cc::AstTypeInt),
                                                 loc, x_nan, y_nan);
    cc::node_at(c, n)->b = cc::lowering_sequence(
        c, save_t, cc::lowering_sequence(c, real, imaginary));
    cc::node_at(c, n)->c =
        cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    uint32_t result =
        cc::node_new_operands(c, cc::AstNodeComma, ct, loc, n,
                              cc::complex_node_new(c, ct, x, y, loc));
    result = cc::lowering_sequence(c, save_x,
                                   cc::lowering_sequence(c, save_y, result));
    for (size_t i = 4; i--;)
        result = cc::lowering_sequence(c, saves[i], result);
    return result;
}

/* l * r, a part of a complex product: a floating one is a value of its own, which *pre makes and a
   sum behind it is not fused with (as clang's); one of constants stays a constant */
static uint32_t complex_product(cc::Context *c, cc::AstQualifiedType et,
                                uint32_t l, uint32_t r, uint32_t loc,
                                uint32_t *pre)
{
    const uint32_t product =
        cc::node_binary_new(c, lex::LexTokenStar, et, l, r, loc);
    cc::Value left{}, right{};

    if (!cc::type_is_float(c, et) ||
        (cc::eval(c, l, &left) && cc::eval(c, r, &right)))
        return product;
    uint32_t save = 0;
    const uint32_t value =
        cc::node_rvalue(c, cc::lowering_save(c, product, &save));
    *pre = cc::lowering_sequence(c, *pre, save);
    return value;
}

/* l op r with a complex operand: + - * / == != on the parts */
uint32_t complex_binary(cc::Context *c, int op, uint32_t l, uint32_t r,
                        uint32_t loc, bool in_place)
{
    cc::AstQualifiedType lt = cc::node_at(c, l)->ty, rt = cc::node_at(c, r)->ty;
    bool lc = cc::type_is_complex(c, lt), rc = cc::type_is_complex(c, rt);
    cc::AstQualifiedType le = lc ? cc::complex_element_type(c, lt) : lt,
                         re_ = rc ? cc::complex_element_type(c, rt) : rt,
                         et = 0, ct = 0;
    uint32_t a = 0, b = 0, cr = 0, d = 0, p1 = 0, p2 = 0, x = 0, y = 0;

    if (!cc::type_is_arithmetic(c, le) || !cc::type_is_arithmetic(c, re_) ||
        !(op == lex::LexTokenPlus || op == lex::LexTokenMinus ||
          op == lex::LexTokenStar || op == lex::LexTokenSlash ||
          op == lex::LexTokenEqualEqual ||
          op == lex::LexTokenExclamationEqual)) {
        cc::operands_invalid_report(c, op, l, r, loc);
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    et = cc::type_arithmetic_conversion(
        c, cc::type_promote(c, cc::ast_type_unqualified(le)),
        cc::type_promote(c, cc::ast_type_unqualified(re_)));
    ct = cc::type_complex(c, et);
    /* + and - read each part once: a variable's parts straight from it, as clang (a volatile
       one is then one access a part, not a copy of the pair read back: mandel's accum += z) */
    bool once = op == lex::LexTokenPlus || op == lex::LexTokenMinus;
    if (lc)
        cc::complex_parts_for(c, cc::complex_convert(c, l, ct), &a, &b, &p1,
                              once, in_place);
    else
        a = cc::lowering_once(c, cc::conversion_apply(c, l, et), &p1);
    if (rc)
        cc::complex_parts_for(c, cc::complex_convert(c, r, ct), &cr, &d, &p2,
                              once, in_place);
    else
        cr = cc::lowering_once(c, cc::conversion_apply(c, r, et), &p2);
#define CC_COMPLEX_BINARY(o, u, v) cc::node_binary_new(c, o, et, u, v, loc)
    switch (op) {
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
        x = CC_COMPLEX_BINARY(op, a, cr);
        y = !lc   ? (op == lex::LexTokenMinus ? cc::neg(c, d) : d)
            : !rc ? b
                  : CC_COMPLEX_BINARY(op, b, d);
        break;
    case lex::LexTokenStar:
        /* _Float16 products are exact enough in the plain formula's wider
         * evaluation and have no helper here */
        if (lc && rc && cc::type_is_float(c, et) && !c->o->fast_math &&
            cc::type_kind(c, et) != cc::AstTypeFloat16) {
            std::array<uint32_t, 4> args = {a, b, cr, d};
            uint32_t result = cc::complex_multiply(c, ct, et, args.data(), loc);

            return cc::lowering_sequence(c, p1,
                                         cc::lowering_sequence(c, p2, result));
        }
        if (!lc)
            x = complex_product(c, et, a, cr, loc, &p2),
            y = complex_product(c, et, a, d, loc, &p2);
        else if (!rc)
            x = complex_product(c, et, a, cr, loc, &p2),
            y = complex_product(c, et, b, cr, loc, &p2);
        else
            x = CC_COMPLEX_BINARY(lex::LexTokenMinus,
                                  CC_COMPLEX_BINARY(lex::LexTokenStar, a, cr),
                                  CC_COMPLEX_BINARY(lex::LexTokenStar, b, d)),
            y = CC_COMPLEX_BINARY(lex::LexTokenPlus,
                                  CC_COMPLEX_BINARY(lex::LexTokenStar, a, d),
                                  CC_COMPLEX_BINARY(lex::LexTokenStar, b, cr));
        break;
    case lex::LexTokenSlash:
        if (!rc) {
            x = CC_COMPLEX_BINARY(lex::LexTokenSlash, a, cr),
            y = CC_COMPLEX_BINARY(lex::LexTokenSlash, b, cr);
        } else {
            if (cc::type_is_float(c, et)) {
                std::array<uint32_t, 4> args = {
                    a, lc ? b : cc::lowering_zero(c, et, loc), cr, d};
                uint32_t result =
                    cc::complex_constant(c, op, ct, et, args.data(), loc);

                if (!result)
                    result = cc::complex_helper_call(c, op, ct, et, args.data(),
                                                     loc);
                return cc::lowering_sequence(
                    c, p1, cc::lowering_sequence(c, p2, result));
            }
            uint32_t den = CC_COMPLEX_BINARY(
                lex::LexTokenPlus, CC_COMPLEX_BINARY(lex::LexTokenStar, cr, cr),
                CC_COMPLEX_BINARY(lex::LexTokenStar, d, d));

            if (!lc) {
                x = CC_COMPLEX_BINARY(
                    lex::LexTokenSlash,
                    CC_COMPLEX_BINARY(lex::LexTokenStar, a, cr), den);
                y = CC_COMPLEX_BINARY(
                    lex::LexTokenSlash,
                    cc::neg(c, CC_COMPLEX_BINARY(lex::LexTokenStar, a, d)),
                    den);
            } else {
                x = CC_COMPLEX_BINARY(
                    lex::LexTokenSlash,
                    CC_COMPLEX_BINARY(
                        lex::LexTokenPlus,
                        CC_COMPLEX_BINARY(lex::LexTokenStar, a, cr),
                        CC_COMPLEX_BINARY(lex::LexTokenStar, b, d)),
                    den);
                y = CC_COMPLEX_BINARY(
                    lex::LexTokenSlash,
                    CC_COMPLEX_BINARY(
                        lex::LexTokenMinus,
                        CC_COMPLEX_BINARY(lex::LexTokenStar, b, cr),
                        CC_COMPLEX_BINARY(lex::LexTokenStar, a, d)),
                    den);
            }
        }
        break;
    default: { /* == != */
        int lop = 0;
        if (op == lex::LexTokenEqualEqual) {
            lop = cc::AstNodeLogicalAnd;
        } else {
            lop = cc::AstNodeLogicalOr;
        }
        uint32_t z = cc::lowering_zero(c, et, loc);

        x = cc::node_binary_new(c, op, cc::type_basic(cc::AstTypeInt), a, cr,
                                loc);
        y = cc::node_binary_new(c, op, cc::type_basic(cc::AstTypeInt),
                                lc ? b : z, rc ? d : z, loc);
        return cc::lowering_sequence(
            c, p1,
            cc::lowering_sequence(
                c, p2,
                cc::node_new_operands(c, lop, cc::type_basic(cc::AstTypeInt),
                                      loc, x, y)));
    }
    }
#undef CC_COMPLEX_BINARY
    return cc::lowering_sequence(
        c, p1,
        cc::lowering_sequence(c, p2, cc::complex_node_new(c, ct, x, y, loc)));
}

/* -x, ~x (conjugate), +x of a complex x */
uint32_t complex_unary(cc::Context *c, int op, uint32_t n, uint32_t loc)
{
    uint32_t re = 0, im = 0, pre = 0;
    cc::AstQualifiedType t = cc::ast_type_unqualified(cc::node_at(c, n)->ty);

    if (op == lex::LexTokenPlus)
        return n;
    cc::complex_parts(c, n, &re, &im, &pre);
    return cc::lowering_sequence(
        c, pre,
        cc::complex_node_new(c, t,
                             op == lex::LexTokenMinus ? cc::neg(c, re) : re,
                             cc::neg(c, im), loc));
}

/* Atomically update both components with a compare-exchange retry loop.
 * The expected value is refreshed by each failed CAS, including the imaginary
 * payload; only the successful old/new snapshot becomes the expression value. */
static uint32_t complex_atomic_increment(cc::Context *c, uint32_t n, int op,
                                         uint32_t loc)
{
    cc::AstQualifiedType t = cc::ast_type_unqualified(
                             cc::type_unatomic(c, cc::node_at(c, n)->ty)),
                         et = cc::complex_element_type(c, t);
    bool inc = op == cc::AstNodePreIncrement || op == cc::AstNodePostIncrement,
         post =
             op == cc::AstNodePostIncrement || op == cc::AstNodePostDecrement;
    uint32_t vars[2], pointers[2], pre = 0;
    uint32_t address = cc::node_new(
        c, cc::AstNodeAddress, cc::type_pointer(c, cc::node_at(c, n)->ty), loc);
    cc::node_at(c, address)->a = n;
    address = cc::lowering_once(c, address, &pre);
    for (int i = 0; i < 2; i++) {
        uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
        c->syms[sym].sc = cc::AstStorageAuto;
        vars[static_cast<size_t>(i)] =
            cc::node_new(c, cc::AstNodeVariable, t, loc);
        cc::node_at(c, vars[static_cast<size_t>(i)])->a = sym;
        cc::node_at(c, vars[static_cast<size_t>(i)])->flags =
            cc::AstNodeFlagLvalue;
        pointers[static_cast<size_t>(i)] =
            cc::node_new(c, cc::AstNodeAddress, cc::type_pointer(c, t), loc);
        cc::node_at(c, pointers[static_cast<size_t>(i)])->a = vars[i];
    }
    cc::IdList args, body;
    cc::id_list_init(c, &args);
    cc::id_list_init(c, &body);
    if (pre) {
        cc::id_list_append(&body,
                           cc::node_new_operands(
                               c, cc::AstNodeDeclaration,
                               cc::type_basic(cc::AstTypeVoid), loc,
                               cc::node_at(c, cc::node_at(c, pre)->a)->a, 0));
        cc::id_list_append(
            &body, cc::statement_new(c, cc::AstNodeExpression, loc, pre, 0, 0));
    }
    for (auto var : vars)
        cc::id_list_append(
            &body, cc::node_new_operands(c, cc::AstNodeDeclaration,
                                         cc::type_basic(cc::AstTypeVoid), loc,
                                         cc::node_at(c, var)->a, 0));
    cc::id_list_append(&args, address);
    cc::id_list_append(&args, pointers[0]);
    cc::id_list_append(
        &args, cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    uint32_t load =
        cc::builtin_node_new(c, cc::CcBuiltinAtomicLoad,
                             cc::type_basic(cc::AstTypeVoid), loc, &args);
    cc::id_list_append(
        &body, cc::statement_new(c, cc::AstNodeExpression, loc, load, 0, 0));
    uint32_t re = cc::binary_build(
        c, inc ? lex::LexTokenPlus : lex::LexTokenMinus,
        cc::node_rvalue(c, cc::complex_part(c, vars[0], 0)),
        cc::node_integer_new(c, 1, cc::type_basic(cc::AstTypeInt), loc), loc);
    uint32_t desired = cc::complex_node_new(
        c, t, cc::conversion_apply(c, re, et),
        cc::node_rvalue(c, cc::complex_part(c, vars[0], 1)), loc);
    uint32_t update = cc::assignment_build(c, 0, vars[1], desired, loc);
    args.clear();
    cc::id_list_append(&args, address);
    cc::id_list_append(&args, pointers[0]);
    cc::id_list_append(&args, pointers[1]);
    cc::id_list_append(
        &args, cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc));
    cc::id_list_append(
        &args, cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    cc::id_list_append(
        &args, cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    uint32_t cas =
        cc::builtin_node_new(c, cc::CcBuiltinAtomicCmpxchg,
                             cc::type_basic(cc::AstTypeBool), loc, &args);
    uint32_t retry = cc::node_binary_new(
        c, lex::LexTokenEqualEqual, cc::type_basic(cc::AstTypeInt), cas,
        cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc), loc);
    cc::id_list_append(
        &body,
        cc::statement_new(
            c, cc::AstNodeDo, loc, retry,
            cc::statement_new(c, cc::AstNodeExpression, loc, update, 0, 0), 0));
    int selected = 0;
    if (post) {
        selected = 0;
    } else {
        selected = 1;
    }
    cc::id_list_append(
        &body,
        cc::statement_new(
            c, cc::AstNodeExpression, loc,
            cc::node_rvalue(c, vars[static_cast<size_t>(selected)]), 0, 0));
    uint32_t block = cc::statement_new(
        c, cc::AstNodeBlock, loc, 0, cc::id_list_freeze(c, &body), body.size());
    uint32_t out = cc::node_new(c, cc::AstNodeStatementExpression, t, loc);
    cc::node_at(c, out)->a = block;
    cc::node_at(c, out)->aux = static_cast<uint16_t>(op);
    return out;
}

/* Increment/decrement only the real component, retaining the original
 * imaginary representation and evaluating the operand's location once. */
uint32_t complex_increment(cc::Context *c, uint32_t n, int op, uint32_t loc)
{
    bool inc = op == cc::AstNodePreIncrement || op == cc::AstNodePostIncrement;
    bool post =
        op == cc::AstNodePostIncrement || op == cc::AstNodePostDecrement;
    cc::AstQualifiedType t = cc::ast_type_unqualified(
                             cc::type_unatomic(c, cc::node_at(c, n)->ty)),
                         et = cc::complex_element_type(c, t);
    uint32_t pre = 0, save = 0, tmp = 0, value = 0, put = 0;
    if (!c->o->c2y) {
        static constexpr const char *const g[] = {"pedantic", nullptr};
        cc::report_extension(
            cc::at_token(c, inc ? "++" : "--"), "c2y-extensions", g, loc,
            "'%s' on an object of complex type is a C2y extension",
            inc ? "++" : "--");
    }
    if (cc::type_at(c, cc::node_at(c, n)->ty)->flags & cc::AstTypeFlagAtomic) {
        if (cc::atomic_wide_type_is_wide(c, cc::node_at(c, n)->ty)) {
            int selected = 0;
            if (inc) {
                selected = lex::LexTokenPlus;
            } else {
                selected = lex::LexTokenMinus;
            }
            return cc::atomic_wide_assignment_build(c, n, 0, selected, post,
                                                    loc);
        }
        if (cc::type_size(c, t) <= 8)
            return cc::complex_atomic_increment(c, n, op, loc);
        cc::report_error(
            c, loc,
            "atomic complex increment and decrement are not supported yet");
        return cc::node_error_new(c, loc);
    }
    if (cc::node_at(c, n)->op != cc::AstNodeVariable) {
        /* This is an internal address, also valid for a register aggregate. */
        uint32_t address =
            cc::node_new(c, cc::AstNodeAddress,
                         cc::type_pointer(c, cc::node_at(c, n)->ty), loc);
        cc::node_at(c, address)->a = n;
        address = cc::lowering_once(c, address, &pre);
        n = cc::dereference_build(c, address, loc);
    }
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    tmp = cc::node_new(c, cc::AstNodeVariable, t, loc);
    cc::node_at(c, tmp)->a = sym;
    cc::node_at(c, tmp)->flags = cc::AstNodeFlagLvalue;
    save = cc::node_new_operands(c, cc::AstNodeAssign, t, loc, tmp,
                                 cc::node_rvalue(c, n));
    value = cc::binary_build(
        c, inc ? lex::LexTokenPlus : lex::LexTokenMinus,
        cc::node_rvalue(c, cc::complex_part(c, tmp, 0)),
        cc::node_integer_new(c, 1, cc::type_basic(cc::AstTypeInt), loc), loc);
    value = cc::conversion_apply(c, value, et);
    /* Materialize the arithmetic once: storing the updated real component
	 * and producing a prefix result must not repeat a trapping FP operation. */
    uint32_t desired_sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, et, loc);
    c->syms[desired_sym].sc = cc::AstStorageAuto;
    uint32_t desired = cc::node_new(c, cc::AstNodeVariable, et, loc);
    cc::node_at(c, desired)->a = desired_sym;
    cc::node_at(c, desired)->flags = cc::AstNodeFlagLvalue;
    uint32_t compute =
        cc::node_new_operands(c, cc::AstNodeAssign, et, loc, desired, value);
    value = cc::node_rvalue(c, desired);
    put = cc::assignment_build(c, 0, cc::complex_part(c, n, 0), value, loc);
    uint32_t result = 0;
    if (post) {
        result = cc::node_rvalue(c, tmp);
    } else {
        result = cc::complex_node_new(
            c, t, value, cc::node_rvalue(c, cc::complex_part(c, tmp, 1)), loc);
    }
    uint32_t out = cc::lowering_sequence(
        c, pre,
        cc::lowering_sequence(
            c, save,
            cc::lowering_sequence(c, compute,
                                  cc::lowering_sequence(c, put, result))));
    cc::node_at(c, out)->aux = static_cast<uint16_t>(
        op); /* retain the source operation for unused-value diagnostics */
    return out;
}

} // namespace cc

} // extern "C++"
