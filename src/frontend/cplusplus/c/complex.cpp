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

AstQualifiedType complex_element_type(Context *c, AstQualifiedType t)
{
    return c->types.tags[type_at(c, t)->aux].f[0].ty;
}

AstQualifiedType type_complex(Context *c, AstQualifiedType et)
{

    et = ast_type_unqualified(canon(c, et));
    if (type_kind(c, et) == AstTypeKind::Enum)
        et = ast_type_unqualified(type_at(c, et)->base);
    AstTypeKind k = type_kind(c, et);
    AstQualifiedType &made = c->cplx[static_cast<size_t>(k)];
    if (!made) {
        uint32_t ti = tag_new(c, AstTypeKind::Struct, 0, 0);
        Tag *r = &c->types.tags[ti];

        r->nfield = 2;
        r->f = static_cast<Field *>(heap_allocate(c, 2 * sizeof(Field)));
        memset(r->f, 0, 2 * sizeof(Field));
        r->f[0].ty = r->f[1].ty = type_basic(k);
        r->f[1].off = 8 * type_size(c, type_basic(k));
        r->flags |= AstRecordFlagComplete | AstRecordFlagComplex;
        layout_record(c, r);
        made = r->ty;
    }
    return ast_qualified_type(made, 0);
}

uint32_t complex_node_new(Context *c, AstQualifiedType t, uint32_t re,
                          uint32_t im, uint32_t loc)
{
    return node_new_operands(c, AstNodeKind::Complex, ast_type_unqualified(t),
                             loc, re, im);
}

/* part k (0 real, 1 imaginary) of complex n */
uint32_t complex_part(Context *c, uint32_t n, int k)
{
    AstQualifiedType t = node_at(c, n)->ty;

    if (node_at(c, n)->op == AstNodeKind::Complex) {
        if (k) {
            return node_at(c, n)->b;
        }
        return node_at(c, n)->a;
    }
    uint32_t m = node_new(
        c, AstNodeKind::Member,
        type_qualify(c, complex_element_type(c, t), ast_type_qualifiers(t)),
        node_at(c, n)->loc);
    node_at(c, m)->a = n;
    node_at(c, m)->b = type_at(c, t)->aux;
    node_at(c, m)->c = static_cast<uint32_t>(k);
    node_at(c, m)->flags = node_at(c, n)->flags & AstNodeFlagLvalue;
    return m;
}

/* both parts of complex n, each usable more than once */
static void complex_parts(Context *c, uint32_t n, uint32_t *re, uint32_t *im,
                          uint32_t *pre)
{
    /* (e, f): e first, then f's parts (a product's NaN recovery ends in the complex of two
       scalars), not the pair stored to a temporary and read back */
    if (node_at(c, n)->op == AstNodeKind::Comma) {
        uint32_t first = node_at(c, n)->a, rest = 0;

        complex_parts(c, node_at(c, n)->b, re, im, &rest);
        if (rest)
            first =
                node_new_operands(c, AstNodeKind::Comma, node_at(c, rest)->ty,
                                  node_at(c, n)->loc, first, rest);
        *pre = first;
        return;
    }
    if (node_at(c, n)->op == AstNodeKind::Complex &&
        !lowering_is_pure(c, n, 0)) {
        uint32_t p1 = 0, p2 = 0;

        *re = lowering_once(c, node_at(c, n)->a, &p1);
        *im = lowering_once(c, node_at(c, n)->b, &p2);
        if (p1 && p2) {
            *pre = node_new_operands(c, AstNodeKind::Comma, node_at(c, *im)->ty,
                                     node_at(c, n)->loc, p1, p2);
        } else if (p1) {
            *pre = p1;
        } else {
            *pre = p2;
        }
        return;
    }
    n = lowering_once(c, n, pre);
    *re = complex_part(c, n, 0);
    *im = complex_part(c, n, 1);
}

/* complex_parts, or when once (each part read a single time) and n is a variable, its parts
   read from it directly; a volatile one only in place (l op= r, both parts used): elsewhere a
   consumer may take one part (__real__ (v + w)), and clang still reads both */
static void complex_parts_for(Context *c, uint32_t n, uint32_t *re,
                              uint32_t *im, uint32_t *pre, bool once,
                              bool in_place)
{
    if (once && node_at(c, n)->op == AstNodeKind::Variable &&
        (in_place ||
         !(ast_type_qualifiers(node_at(c, n)->ty) & AstQualifierVolatile))) {
        *pre = 0;
        *re = complex_part(c, n, 0);
        *im = complex_part(c, n, 1);
        return;
    }
    complex_parts(c, n, re, im, pre);
}

/* an arithmetic or complex rvalue as complex type t */
uint32_t complex_convert(Context *c, uint32_t n, AstQualifiedType t)
{
    AstQualifiedType et = complex_element_type(c, t);
    uint32_t loc = node_at(c, n)->loc;

    if (type_is_complex(c, node_at(c, n)->ty)) {
        uint32_t re = 0, im = 0, pre = 0;

        if (ast_type_index(canon(c, node_at(c, n)->ty)) ==
            ast_type_index(canon(c, t)))
            return n;
        if (node_at(c, n)->op == AstNodeKind::Complex) {
            re = node_at(c, n)->a, im = node_at(c, n)->b;
        } else {
            n = lowering_once(c, n, &pre);
            re = complex_part(c, n, 0), im = complex_part(c, n, 1);
        }
        return lowering_sequence(
            c, pre,
            complex_node_new(c, t, conversion_apply(c, node_rvalue(c, re), et),
                             conversion_apply(c, node_rvalue(c, im), et), loc));
    }
    return complex_node_new(c, t, conversion_apply(c, n, et),
                            lowering_zero(c, et, loc), loc);
}

/* complex n != 0 */
uint32_t complex_to_bool(Context *c, uint32_t n)
{
    uint32_t re = 0, im = 0, pre = 0, loc = node_at(c, n)->loc;
    AstQualifiedType et = complex_element_type(c, node_at(c, n)->ty);

    complex_parts(c, n, &re, &im, &pre);
    re = node_binary_new(c, lex::LexTokenExclamationEqual,
                         type_basic(AstTypeKind::Int), re,
                         lowering_zero(c, et, loc), loc);
    im = node_binary_new(c, lex::LexTokenExclamationEqual,
                         type_basic(AstTypeKind::Int), im,
                         lowering_zero(c, et, loc), loc);
    return lowering_sequence(c, pre,
                             node_new_operands(c, AstNodeKind::LogicalOr,
                                               type_basic(AstTypeKind::Int),
                                               loc, re, im));
}

/* a * b or a / b (op) of the constant parts args: a's real and imaginary one,
   then b's, all of type et; 0 when one is not constant */
static uint32_t complex_constant(Context *c, int op, AstQualifiedType ct,
                                 AstQualifiedType et, const uint32_t *args,
                                 uint32_t loc)
{
    std::array<U128, 4> q;
    for (size_t i = 0; i < q.size(); i++) {
        Value v{};
        if (!eval(c, args[i], &v) || v.kind != ValueKind::Float)
            return 0;
        if (v.ld)
            q[i] = v.q;
        else
            q[i] = common::softfloat_of_double(v.f);
    }
    common::ComplexArithmetic in_format(constant_float_format(c, et));
    const common::ComplexArithmetic::Value a{.real = q[0], .imag = q[1]};
    const common::ComplexArithmetic::Value b{.real = q[2], .imag = q[3]};
    common::ComplexArithmetic::Value made = op == lex::LexTokenSlash
                                                ? in_format.quotient(a, b)
                                                : in_format.product(a, b);
    if (type_is_float128(c, et))
        return complex_node_new(c, ct, node_float128_new(c, made.real, et, loc),
                                node_float128_new(c, made.imag, et, loc), loc);
    return complex_node_new(
        c, ct,
        node_float_new(c, common::softfloat_to_double(made.real), et, loc),
        node_float_new(c, common::softfloat_to_double(made.imag), et, loc),
        loc);
}

/* The runtime helper owns overflow/underflow scaling and IEEE special cases.
 * It returns the real complex ABI type, rather than an ordinary two-field struct. */
static uint32_t complex_helper_call(Context *c, int op, AstQualifiedType ct,
                                    AstQualifiedType et, uint32_t *a,
                                    uint32_t loc)
{
    AstQualifiedType result_ty = ct;
    if (type_kind(c, et) == AstTypeKind::Float16) {
        et = type_basic(AstTypeKind::Float);
        ct = type_complex(c, et);
    }
    /* by operation, then float, double, x87 long double, binary128 */
    static constexpr std::array<std::array<const char *, 4>, 2> names = {
        {{"__mulsc3", "__muldc3", "__mulxc3", "__multc3"},
         {"__divsc3", "__divdc3", "__divxc3", "__divtc3"}}};
    int format = 3;
    if (type_kind(c, et) == AstTypeKind::Float)
        format = 0;
    else if (!type_is_float128(c, et))
        format = 1;
    else if (float_precision_bits(c, et) == VSOFTFLOAT_X87_80)
        format = 2;
    const char *name =
        names[op == lex::LexTokenSlash][static_cast<size_t>(format)];
    uint32_t id = port::intern_cstr(name), s = 0, fn = 0, n = 0;
    std::array<AstQualifiedType, 4> params = {et, et, et, et};
    AstQualifiedType ft = type_function(c, ct, params.data(), 4, 0);
    IdList args;

    s = symbol_new(c, AstSymbolKind::Function, id, ft, loc);
    c->syms[s].sc = AstStorageClass::Extern;
    c->syms[s].flags |= AstSymbolFlagGlobal | AstSymbolFlagUsed;
    fn = node_new(c, AstNodeKind::Variable, ft, loc);
    node_at(c, fn)->a = s;
    id_list_init(c, &args);
    for (auto entry : common::vspan(a, 4))
        id_list_append(&args, conversion_apply(c, node_rvalue(c, entry), et));
    n = node_new(c, AstNodeKind::Call, ct, loc);
    node_at(c, n)->a = conversion_decay(c, fn);
    node_at(c, n)->b = id_list_freeze(c, &args);
    node_at(c, n)->c = 4;
    return complex_convert(c, n, result_ty);
}

/* (a + b*i) * (cr + d*i) in a floating type: the plain formula inline, and
 * the runtime helper when both parts come out NaN (Annex G: an infinite
 * operand gives an infinite product), as clang does.  The four products are
 * values of their own: clang fuses none of them with the sum behind it, so
 * that z * z and |z| share their squares. */
static uint32_t complex_multiply(Context *c, AstQualifiedType ct,
                                 AstQualifiedType et, uint32_t *args,
                                 uint32_t loc)
{
    if (uint32_t constant =
            complex_constant(c, lex::LexTokenStar, ct, et, args, loc))
        return constant;

    static constexpr std::array<uint8_t, 8> factors = {0, 2, 1, 3, 0, 3, 1, 2};
    std::array<uint32_t, 4> products = {}, saves = {};
    for (size_t i = 0; i < 4; i++)
        products[i] = lowering_save(
            c,
            node_binary_new(c, lex::LexTokenStar, et, args[factors[2 * i]],
                            args[factors[2 * i + 1]], loc),
            &saves[i]);
    uint32_t save_x = 0, save_y = 0;
    const uint32_t x = lowering_save(
        c,
        node_binary_new(c, lex::LexTokenMinus, et, node_rvalue(c, products[0]),
                        node_rvalue(c, products[1]), loc),
        &save_x);
    const uint32_t y = lowering_save(
        c,
        node_binary_new(c, lex::LexTokenPlus, et, node_rvalue(c, products[2]),
                        node_rvalue(c, products[3]), loc),
        &save_y);
    uint32_t x_nan = node_binary_new(c, lex::LexTokenExclamationEqual,
                                     type_basic(AstTypeKind::Int), x, x, loc);
    uint32_t y_nan = node_binary_new(c, lex::LexTokenExclamationEqual,
                                     type_basic(AstTypeKind::Int), y, y, loc);
    /* (x_nan && y_nan ? (t = helper, x = real t, y = imag t) : 0), then the complex of x
       and y: the parts stay scalars, as clang's, where a conditional of the complex type
       picked one of two temporaries by address and copied it */
    uint32_t save_t = 0;
    uint32_t t = lowering_save(
        c, complex_helper_call(c, lex::LexTokenStar, ct, et, args, loc),
        &save_t);
    uint32_t real =
        node_new_operands(c, AstNodeKind::Assign, node_at(c, x)->ty, loc, x,
                          node_rvalue(c, complex_part(c, t, 0)));
    uint32_t imaginary =
        node_new_operands(c, AstNodeKind::Assign, node_at(c, y)->ty, loc, y,
                          node_rvalue(c, complex_part(c, t, 1)));
    AstQualifiedType void_type = type_basic(AstTypeKind::Void);
    uint32_t n = node_new(c, AstNodeKind::Conditional, void_type, loc);
    node_at(c, n)->a =
        node_new_operands(c, AstNodeKind::LogicalAnd,
                          type_basic(AstTypeKind::Int), loc, x_nan, y_nan);
    node_at(c, n)->b =
        lowering_sequence(c, save_t, lowering_sequence(c, real, imaginary));
    node_at(c, n)->c =
        node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    uint32_t result = node_new_operands(c, AstNodeKind::Comma, ct, loc, n,
                                        complex_node_new(c, ct, x, y, loc));
    result = lowering_sequence(c, save_x, lowering_sequence(c, save_y, result));
    for (size_t i = 4; i--;)
        result = lowering_sequence(c, saves[i], result);
    return result;
}

/* l * r, a part of a complex product: a floating one is a value of its own, which *pre makes and a
   sum behind it is not fused with (as clang's); one of constants stays a constant */
static uint32_t complex_product(Context *c, AstQualifiedType et, uint32_t l,
                                uint32_t r, uint32_t loc, uint32_t *pre)
{
    const uint32_t product =
        node_binary_new(c, lex::LexTokenStar, et, l, r, loc);
    Value left{}, right{};

    if (!type_is_float(c, et) || (eval(c, l, &left) && eval(c, r, &right)))
        return product;
    uint32_t save = 0;
    const uint32_t value = node_rvalue(c, lowering_save(c, product, &save));
    *pre = lowering_sequence(c, *pre, save);
    return value;
}

/* l op r with a complex operand: + - * / == != on the parts */
uint32_t complex_binary(Context *c, int op, uint32_t l, uint32_t r,
                        uint32_t loc, bool in_place)
{
    AstQualifiedType lt = node_at(c, l)->ty, rt = node_at(c, r)->ty;
    bool lc = type_is_complex(c, lt), rc = type_is_complex(c, rt);
    AstQualifiedType le = lc ? complex_element_type(c, lt) : lt,
                     re_ = rc ? complex_element_type(c, rt) : rt, et = 0,
                     ct = 0;
    uint32_t a = 0, b = 0, cr = 0, d = 0, p1 = 0, p2 = 0, x = 0, y = 0;

    if (!type_is_arithmetic(c, le) || !type_is_arithmetic(c, re_) ||
        !(op == lex::LexTokenPlus || op == lex::LexTokenMinus ||
          op == lex::LexTokenStar || op == lex::LexTokenSlash ||
          op == lex::LexTokenEqualEqual ||
          op == lex::LexTokenExclamationEqual)) {
        operands_invalid_report(c, op, l, r, loc);
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    et =
        type_arithmetic_conversion(c, type_promote(c, ast_type_unqualified(le)),
                                   type_promote(c, ast_type_unqualified(re_)));
    ct = type_complex(c, et);
    /* + and - read each part once: a variable's parts straight from it, as clang (a volatile
       one is then one access a part, not a copy of the pair read back: mandel's accum += z) */
    bool once = op == lex::LexTokenPlus || op == lex::LexTokenMinus;
    if (lc)
        complex_parts_for(c, complex_convert(c, l, ct), &a, &b, &p1, once,
                          in_place);
    else
        a = lowering_once(c, conversion_apply(c, l, et), &p1);
    if (rc)
        complex_parts_for(c, complex_convert(c, r, ct), &cr, &d, &p2, once,
                          in_place);
    else
        cr = lowering_once(c, conversion_apply(c, r, et), &p2);
    switch (op) {
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
        x = node_binary_new(c, op, et, a, cr, loc);
        y = !lc   ? (op == lex::LexTokenMinus ? neg(c, d) : d)
            : !rc ? b
                  : node_binary_new(c, op, et, b, d, loc);
        break;
    case lex::LexTokenStar:
        /* _Float16 products are exact enough in the plain formula's wider
         * evaluation and have no helper here */
        if (lc && rc && type_is_float(c, et) && !c->o->fast_math &&
            type_kind(c, et) != AstTypeKind::Float16) {
            std::array<uint32_t, 4> args = {a, b, cr, d};
            uint32_t result = complex_multiply(c, ct, et, args.data(), loc);

            return lowering_sequence(c, p1, lowering_sequence(c, p2, result));
        }
        if (!lc)
            x = complex_product(c, et, a, cr, loc, &p2),
            y = complex_product(c, et, a, d, loc, &p2);
        else if (!rc)
            x = complex_product(c, et, a, cr, loc, &p2),
            y = complex_product(c, et, b, cr, loc, &p2);
        else
            x = node_binary_new(
                c, lex::LexTokenMinus, et,
                node_binary_new(c, lex::LexTokenStar, et, a, cr, loc),
                node_binary_new(c, lex::LexTokenStar, et, b, d, loc), loc),
            y = node_binary_new(
                c, lex::LexTokenPlus, et,
                node_binary_new(c, lex::LexTokenStar, et, a, d, loc),
                node_binary_new(c, lex::LexTokenStar, et, b, cr, loc), loc);
        break;
    case lex::LexTokenSlash:
        if (!rc) {
            x = node_binary_new(c, lex::LexTokenSlash, et, a, cr, loc),
            y = node_binary_new(c, lex::LexTokenSlash, et, b, cr, loc);
        } else {
            if (type_is_float(c, et)) {
                std::array<uint32_t, 4> args = {
                    a, lc ? b : lowering_zero(c, et, loc), cr, d};
                uint32_t result =
                    complex_constant(c, op, ct, et, args.data(), loc);

                if (!result)
                    result =
                        complex_helper_call(c, op, ct, et, args.data(), loc);
                return lowering_sequence(c, p1,
                                         lowering_sequence(c, p2, result));
            }
            uint32_t den = node_binary_new(
                c, lex::LexTokenPlus, et,
                node_binary_new(c, lex::LexTokenStar, et, cr, cr, loc),
                node_binary_new(c, lex::LexTokenStar, et, d, d, loc), loc);

            if (!lc) {
                x = node_binary_new(
                    c, lex::LexTokenSlash, et,
                    node_binary_new(c, lex::LexTokenStar, et, a, cr, loc), den,
                    loc);
                y = node_binary_new(c, lex::LexTokenSlash, et,
                                    neg(c, node_binary_new(c, lex::LexTokenStar,
                                                           et, a, d, loc)),
                                    den, loc);
            } else {
                x = node_binary_new(
                    c, lex::LexTokenSlash, et,
                    node_binary_new(
                        c, lex::LexTokenPlus, et,
                        node_binary_new(c, lex::LexTokenStar, et, a, cr, loc),
                        node_binary_new(c, lex::LexTokenStar, et, b, d, loc),
                        loc),
                    den, loc);
                y = node_binary_new(
                    c, lex::LexTokenSlash, et,
                    node_binary_new(
                        c, lex::LexTokenMinus, et,
                        node_binary_new(c, lex::LexTokenStar, et, b, cr, loc),
                        node_binary_new(c, lex::LexTokenStar, et, a, d, loc),
                        loc),
                    den, loc);
            }
        }
        break;
    default: { /* == != */
        const AstNodeKind lop = op == lex::LexTokenEqualEqual
                                    ? AstNodeKind::LogicalAnd
                                    : AstNodeKind::LogicalOr;
        uint32_t z = lowering_zero(c, et, loc);

        x = node_binary_new(c, op, type_basic(AstTypeKind::Int), a, cr, loc);
        y = node_binary_new(c, op, type_basic(AstTypeKind::Int), lc ? b : z,
                            rc ? d : z, loc);
        return lowering_sequence(
            c, p1,
            lowering_sequence(c, p2,
                              node_new_operands(c, lop,
                                                type_basic(AstTypeKind::Int),
                                                loc, x, y)));
    }
    }
    return lowering_sequence(
        c, p1, lowering_sequence(c, p2, complex_node_new(c, ct, x, y, loc)));
}

/* -x, ~x (conjugate), +x of a complex x */
uint32_t complex_unary(Context *c, int op, uint32_t n, uint32_t loc)
{
    uint32_t re = 0, im = 0, pre = 0;
    AstQualifiedType t = ast_type_unqualified(node_at(c, n)->ty);

    if (op == lex::LexTokenPlus)
        return n;
    complex_parts(c, n, &re, &im, &pre);
    return lowering_sequence(
        c, pre,
        complex_node_new(c, t, op == lex::LexTokenMinus ? neg(c, re) : re,
                         neg(c, im), loc));
}

/* Atomically update both components with a compare-exchange retry loop.
 * The expected value is refreshed by each failed CAS, including the imaginary
 * payload; only the successful old/new snapshot becomes the expression value. */
static uint32_t complex_atomic_increment(Context *c, uint32_t n, AstNodeKind op,
                                         uint32_t loc)
{
    AstQualifiedType t = ast_type_unqualified(
                         type_unatomic(c, node_at(c, n)->ty)),
                     et = complex_element_type(c, t);
    bool inc = op == AstNodeKind::PreIncrement ||
               op == AstNodeKind::PostIncrement,
         post = op == AstNodeKind::PostIncrement ||
                op == AstNodeKind::PostDecrement;
    std::array<uint32_t, 2> vars;
    std::array<uint32_t, 2> pointers;
    uint32_t pre = 0;
    uint32_t address = node_new(c, AstNodeKind::Address,
                                type_pointer(c, node_at(c, n)->ty), loc);
    node_at(c, address)->a = n;
    address = lowering_once(c, address, &pre);
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
        c->syms[sym].sc = AstStorageClass::Auto;
        vars[static_cast<size_t>(i)] =
            node_new(c, AstNodeKind::Variable, t, loc);
        node_at(c, vars[static_cast<size_t>(i)])->a = sym;
        node_at(c, vars[static_cast<size_t>(i)])->flags = AstNodeFlagLvalue;
        pointers[static_cast<size_t>(i)] =
            node_new(c, AstNodeKind::Address, type_pointer(c, t), loc);
        node_at(c, pointers[static_cast<size_t>(i)])->a = vars[i];
    }
    IdList args, body;
    id_list_init(c, &args);
    id_list_init(c, &body);
    if (pre) {
        id_list_append(&body,
                       node_new_operands(c, AstNodeKind::Declaration,
                                         type_basic(AstTypeKind::Void), loc,
                                         node_at(c, node_at(c, pre)->a)->a, 0));
        id_list_append(
            &body, statement_new(c, AstNodeKind::Expression, loc, pre, 0, 0));
    }
    for (auto var : vars)
        id_list_append(&body, node_new_operands(c, AstNodeKind::Declaration,
                                                type_basic(AstTypeKind::Void),
                                                loc, node_at(c, var)->a, 0));
    id_list_append(&args, address);
    id_list_append(&args, pointers[0]);
    id_list_append(&args,
                   node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
    uint32_t load = builtin_node_new(c, BuiltinId::AtomicLoad,
                                     type_basic(AstTypeKind::Void), loc, &args);
    id_list_append(&body,
                   statement_new(c, AstNodeKind::Expression, loc, load, 0, 0));
    uint32_t re = binary_build(
        c, inc ? lex::LexTokenPlus : lex::LexTokenMinus,
        node_rvalue(c, complex_part(c, vars[0], 0)),
        node_integer_new(c, 1, type_basic(AstTypeKind::Int), loc), loc);
    uint32_t desired =
        complex_node_new(c, t, conversion_apply(c, re, et),
                         node_rvalue(c, complex_part(c, vars[0], 1)), loc);
    uint32_t update = assignment_build(c, 0, vars[1], desired, loc);
    args.clear();
    id_list_append(&args, address);
    id_list_append(&args, pointers[0]);
    id_list_append(&args, pointers[1]);
    id_list_append(&args,
                   node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc));
    id_list_append(&args,
                   node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
    id_list_append(&args,
                   node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
    uint32_t cas = builtin_node_new(c, BuiltinId::AtomicCmpxchg,
                                    type_basic(AstTypeKind::Bool), loc, &args);
    uint32_t retry = node_binary_new(
        c, lex::LexTokenEqualEqual, type_basic(AstTypeKind::Int), cas,
        node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc), loc);
    id_list_append(&body,
                   statement_new(c, AstNodeKind::Do, loc, retry,
                                 statement_new(c, AstNodeKind::Expression, loc,
                                               update, 0, 0),
                                 0));
    id_list_append(
        &body,
        statement_new(c, AstNodeKind::Expression, loc,
                      node_rvalue(c, vars[static_cast<size_t>(post ? 0 : 1)]),
                      0, 0));
    uint32_t block = statement_new(c, AstNodeKind::Block, loc, 0,
                                   id_list_freeze(c, &body), body.size());
    uint32_t out = node_new(c, AstNodeKind::StatementExpression, t, loc);
    node_at(c, out)->a = block;
    node_at(c, out)->aux = static_cast<uint16_t>(op);
    return out;
}

/* Increment/decrement only the real component, retaining the original
 * imaginary representation and evaluating the operand's location once. */
uint32_t complex_increment(Context *c, uint32_t n, AstNodeKind op, uint32_t loc)
{
    bool inc =
        op == AstNodeKind::PreIncrement || op == AstNodeKind::PostIncrement;
    bool post =
        op == AstNodeKind::PostIncrement || op == AstNodeKind::PostDecrement;
    AstQualifiedType t = ast_type_unqualified(
                         type_unatomic(c, node_at(c, n)->ty)),
                     et = complex_element_type(c, t);
    uint32_t pre = 0, save = 0, tmp = 0, value = 0, put = 0;
    if (!c->o->c2y) {
        static constexpr std::array g = {"pedantic"};
        report_extension(at_token(c, inc ? "++" : "--"), "c2y-extensions", g,
                         loc,
                         "'%s' on an object of complex type is a C2y extension",
                         inc ? "++" : "--");
    }
    if (type_at(c, node_at(c, n)->ty)->flags & AstTypeFlagAtomic) {
        if (atomic_wide_type_is_wide(c, node_at(c, n)->ty)) {
            return atomic_wide_assignment_build(
                c, n, 0, inc ? lex::LexTokenPlus : lex::LexTokenMinus, post,
                loc);
        }
        if (type_size(c, t) <= 8)
            return complex_atomic_increment(c, n, op, loc);
        report_error(
            c, loc,
            "atomic complex increment and decrement are not supported yet");
        return node_error_new(c, loc);
    }
    if (node_at(c, n)->op != AstNodeKind::Variable) {
        /* This is an internal address, also valid for a register aggregate. */
        uint32_t address = node_new(c, AstNodeKind::Address,
                                    type_pointer(c, node_at(c, n)->ty), loc);
        node_at(c, address)->a = n;
        address = lowering_once(c, address, &pre);
        n = dereference_build(c, address, loc);
    }
    uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    tmp = node_new(c, AstNodeKind::Variable, t, loc);
    node_at(c, tmp)->a = sym;
    node_at(c, tmp)->flags = AstNodeFlagLvalue;
    save = node_new_operands(c, AstNodeKind::Assign, t, loc, tmp,
                             node_rvalue(c, n));
    value = binary_build(
        c, inc ? lex::LexTokenPlus : lex::LexTokenMinus,
        node_rvalue(c, complex_part(c, tmp, 0)),
        node_integer_new(c, 1, type_basic(AstTypeKind::Int), loc), loc);
    value = conversion_apply(c, value, et);
    /* Materialize the arithmetic once: storing the updated real component
	 * and producing a prefix result must not repeat a trapping FP operation. */
    uint32_t desired_sym = symbol_new(c, AstSymbolKind::Variable, 0, et, loc);
    c->syms[desired_sym].sc = AstStorageClass::Auto;
    uint32_t desired = node_new(c, AstNodeKind::Variable, et, loc);
    node_at(c, desired)->a = desired_sym;
    node_at(c, desired)->flags = AstNodeFlagLvalue;
    uint32_t compute =
        node_new_operands(c, AstNodeKind::Assign, et, loc, desired, value);
    value = node_rvalue(c, desired);
    put = assignment_build(c, 0, complex_part(c, n, 0), value, loc);
    /* (of a volatile object both parts are written, as they were read) */
    if (ast_type_qualifiers(node_at(c, n)->ty) & AstQualifierVolatile)
        put = lowering_sequence(
            c, put,
            assignment_build(c, 0, complex_part(c, n, 1),
                             node_rvalue(c, complex_part(c, tmp, 1)), loc));
    uint32_t result =
        post ? node_rvalue(c, tmp)
             : complex_node_new(c, t, value,
                                node_rvalue(c, complex_part(c, tmp, 1)), loc);
    uint32_t out = lowering_sequence(
        c, pre,
        lowering_sequence(
            c, save,
            lowering_sequence(c, compute, lowering_sequence(c, put, result))));
    node_at(c, out)->aux = static_cast<uint16_t>(
        op); /* retain the source operation for unused-value diagnostics */
    return out;
}

} // namespace cc

} // extern "C++"
